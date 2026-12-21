#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_subprocess.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char** environ;

enum {
    BRED_SUBPROCESS_TERM_TRIES = 15,
    BRED_SUBPROCESS_POLL_MS    = 100,
};

/* What the child reports back when it fails before exec. */
typedef struct {
    bool at_chdir;
    int  error;
} BredSubprocessFailure;

/* Held from pipe creation to fork, so a child started on another thread cannot inherit a pipe end that is not
 * close-on-exec yet and keep it open. */
static pthread_mutex_t bred_subprocess_lock = PTHREAD_MUTEX_INITIALIZER;

void bred_subprocess_close(int* fd) {
    if (*fd >= 0)
        close(*fd);
    *fd = -1;
}

static void bred_subprocess_close_pair(int fds[2]) {
    bred_subprocess_close(&fds[0]);
    bred_subprocess_close(&fds[1]);
}

/* Moves `fd` above the stdio range, so dup2 in the child can neither overwrite it nor be a no-op. */
static int bred_subprocess_private_fd(int fd) {
    if (fd < 0)
        return -1;
    const int moved = fcntl(fd, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
    close(fd);
    return moved;
}

static bool bred_subprocess_pipe(int fds[2]) {
    if (pipe(fds) != 0) {
        fds[0] = -1;
        fds[1] = -1;
        return false;
    }
    fds[0] = bred_subprocess_private_fd(fds[0]);
    fds[1] = bred_subprocess_private_fd(fds[1]);
    return fds[0] >= 0 && fds[1] >= 0;
}

static void bred_subprocess_set_nonblock(int fd) {
    const int fl = fd >= 0 ? fcntl(fd, F_GETFL, 0) : -1;
    if (fl >= 0)
        (void)fcntl(fd, F_SETFL, fl | O_NONBLOCK);
}

bool bred_subprocess_open_pipe(int fds[2]) {
    pthread_mutex_lock(&bred_subprocess_lock);
    const bool ok = bred_subprocess_pipe(fds);
    pthread_mutex_unlock(&bred_subprocess_lock);
    if (!ok)
        bred_subprocess_close_pair(fds);
    bred_subprocess_set_nonblock(fds[0]);
    bred_subprocess_set_nonblock(fds[1]);
    return ok;
}

/* The inherited environment with `extra` entries replacing same-named ones. Only the array is allocated. */
static const char** bred_subprocess_build_env(const char* const* extra) {
    size_t inherited = 0u;
    size_t added     = 0u;
    while (environ && environ[inherited])
        inherited++;
    while (extra && extra[added])
        added++;
    const char** env = calloc(inherited + added + 1u, sizeof(char*));
    if (!env)
        return nullptr;
    size_t n = 0u;
    for (size_t i = 0u; i < inherited; ++i) {
        const size_t name_len = strcspn(environ[i], "=");
        bool         replaced = false;
        for (size_t j = 0u; j < added && !replaced; ++j)
            replaced = strncmp(environ[i], extra[j], name_len) == 0 && extra[j][name_len] == '=';
        if (!replaced)
            env[n++] = environ[i];
    }
    for (size_t j = 0u; j < added; ++j)
        env[n++] = extra[j];
    return env;
}

[[noreturn]] static void bred_subprocess_exec_child(
    const BredSubprocessSpec* spec, const char** env, bool own_group, int in, int out, int err, int status_fd) {
    if (own_group)
        (void)setpgid(0, 0);
    (void)signal(SIGPIPE, SIG_DFL);
    /* Ignored and blocked signals survive exec: a Bred started in the background (`bred &`) ignores these, and a
       runner may block them, so the child would never see an interrupt. */
    (void)signal(SIGINT, SIG_DFL);
    (void)signal(SIGQUIT, SIG_DFL);
    sigset_t none;
    (void)sigemptyset(&none);
    (void)pthread_sigmask(SIG_SETMASK, &none, nullptr);
    (void)dup2(in, STDIN_FILENO);
    (void)dup2(out, STDOUT_FILENO);
    (void)dup2(err, STDERR_FILENO);
    BredSubprocessFailure failure = {.at_chdir = true};
    if (!spec->cwd || !spec->cwd[0] || chdir(spec->cwd) == 0) {
        environ = (char**)env;
        execvp(spec->argv[0], (char* const*)spec->argv);
        failure.at_chdir = false;
    }
    failure.error = errno;
    (void)!write(status_fd, &failure, sizeof(failure));
    _exit(127);
}

static bool bred_subprocess_spawn_ex(
    const BredSubprocessSpec* spec, bool own_group, BredSubprocess* out, char* err, size_t err_cap) {
    *out = (BredSubprocess){.pid = -1, .stdin_fd = -1, .stdout_fd = -1, .stderr_fd = -1};
    if (!spec->argv || !spec->argv[0] || !spec->argv[0][0]) {
        snprintf(err, err_cap, "no program given");
        return false;
    }
    const char** env = bred_subprocess_build_env(spec->env);
    if (!env) {
        snprintf(err, err_cap, "cannot run \"%.120s\": out of memory", spec->argv[0]);
        return false;
    }

    int   in_pipe[2]     = {-1, -1};
    int   out_pipe[2]    = {-1, -1};
    int   err_pipe[2]    = {-1, -1};
    int   status_pipe[2] = {-1, -1};
    pid_t pid            = -1;

    pthread_mutex_lock(&bred_subprocess_lock);
    bool ok = bred_subprocess_pipe(out_pipe) && bred_subprocess_pipe(status_pipe) &&
              (spec->merge_stderr || bred_subprocess_pipe(err_pipe));
    if (ok && spec->pipe_stdin) {
        ok = bred_subprocess_pipe(in_pipe);
    } else if (ok) {
        in_pipe[0] = bred_subprocess_private_fd(open("/dev/null", O_RDONLY | O_CLOEXEC));
        ok         = in_pipe[0] >= 0;
    }
    if (ok) {
        pid = fork();
        if (pid == 0) {
            bred_subprocess_exec_child(spec,
                                       env,
                                       own_group,
                                       in_pipe[0],
                                       out_pipe[1],
                                       spec->merge_stderr ? out_pipe[1] : err_pipe[1],
                                       status_pipe[1]);
        }
    }
    const int start_errno = errno;
    pthread_mutex_unlock(&bred_subprocess_lock);
    free(env);

    bred_subprocess_close(&in_pipe[0]);
    bred_subprocess_close(&out_pipe[1]);
    bred_subprocess_close(&err_pipe[1]);
    bred_subprocess_close(&status_pipe[1]);

    BredSubprocessFailure failure = {.error = start_errno};
    if (pid > 0) {
        /* A successful exec closes the other end, so this returns 0 as soon as the program is running. */
        ssize_t n = -1;
        do {
            n = read(status_pipe[0], &failure, sizeof(failure));
        } while (n < 0 && errno == EINTR);
        if (n == (ssize_t)sizeof(failure)) {
            while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
            }
            pid = -1;
        }
    }
    bred_subprocess_close(&status_pipe[0]);
    if (pid <= 0) {
        bred_subprocess_close_pair(in_pipe);
        bred_subprocess_close_pair(out_pipe);
        bred_subprocess_close_pair(err_pipe);
        if (failure.at_chdir)
            snprintf(err, err_cap, "cannot enter directory \"%.120s\": %s", spec->cwd, strerror(failure.error));
        else
            snprintf(err, err_cap, "cannot run \"%.120s\": %s", spec->argv[0], strerror(failure.error));
        return false;
    }

    bred_subprocess_set_nonblock(in_pipe[1]);
    bred_subprocess_set_nonblock(out_pipe[0]);
    bred_subprocess_set_nonblock(err_pipe[0]);
    *out = (BredSubprocess){.pid = pid, .stdin_fd = in_pipe[1], .stdout_fd = out_pipe[0], .stderr_fd = err_pipe[0]};
    return true;
}

bool bred_subprocess_spawn(const BredSubprocessSpec* spec, BredSubprocess* out, char* err, size_t err_cap) {
    return bred_subprocess_spawn_ex(spec, true, out, err, err_cap);
}

ptrdiff_t bred_subprocess_read(int* fd, char* out, size_t cap) {
    while (*fd >= 0) {
        const ssize_t n = read(*fd, out, cap);
        if (n > 0)
            return (ptrdiff_t)n;
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
            return 0;
        bred_subprocess_close(fd);
    }
    return -1;
}

ptrdiff_t bred_subprocess_write(int* fd, const char* data, size_t len) {
    if (*fd < 0)
        return -1;
    struct sigaction ignore = {.sa_handler = SIG_IGN};
    struct sigaction prev   = {0};
    sigemptyset(&ignore.sa_mask);
    const bool changed = sigaction(SIGPIPE, &ignore, &prev) == 0;
    ptrdiff_t  sent    = 0;
    while ((size_t)sent < len) {
        const ssize_t w = write(*fd, data + sent, len - (size_t)sent);
        if (w > 0) {
            sent += w;
        } else if (w == 0 || errno == EAGAIN || errno == EWOULDBLOCK) {
            break;
        } else if (errno != EINTR) {
            bred_subprocess_close(fd);
            sent = -1;
            break;
        }
    }
    if (changed)
        (void)sigaction(SIGPIPE, &prev, nullptr);
    return sent;
}

int bred_subprocess_exit_code(int wait_status) {
    if (WIFEXITED(wait_status))
        return WEXITSTATUS(wait_status);
    return WIFSIGNALED(wait_status) ? 128 + WTERMSIG(wait_status) : -1;
}

static bool bred_subprocess_wait(pid_t* pid, int* out_exit_code, int flags) {
    if (*pid <= 0)
        return true;
    int   status = 0;
    pid_t r      = -1;
    do {
        r = waitpid(*pid, &status, flags);
    } while (r < 0 && errno == EINTR);
    if (r == 0)
        return false;
    if (r > 0 && out_exit_code)
        *out_exit_code = bred_subprocess_exit_code(status);
    *pid = -1;
    return true;
}

bool bred_subprocess_reap(pid_t* pid, int* out_exit_code) {
    return bred_subprocess_wait(pid, out_exit_code, WNOHANG);
}

void bred_subprocess_terminate(pid_t* pid, int* out_exit_code) {
    if (*pid <= 0)
        return;
    const pid_t group = *pid;
    (void)kill(-group, SIGTERM);
    for (int i = 0; i < BRED_SUBPROCESS_TERM_TRIES; ++i) {
        if (bred_subprocess_reap(pid, out_exit_code))
            return;
        (void)nanosleep(&(struct timespec){.tv_nsec = 10000000L}, nullptr);
    }
    (void)kill(-group, SIGKILL);
    (void)bred_subprocess_wait(pid, out_exit_code, 0);
}

bool bred_subprocess_buf_append(BredSubprocessBuf* buf, const char* data, size_t len) {
    if (buf->len + len + 1u > buf->cap) {
        size_t cap = buf->cap ? buf->cap : 4096u;
        while (cap < buf->len + len + 1u)
            cap *= 2u;
        char* grown = realloc(buf->data, cap);
        if (!grown)
            return false;
        buf->data = grown;
        buf->cap  = cap;
    }
    if (len > 0u)
        memcpy(buf->data + buf->len, data, len);
    buf->len += len;
    buf->data[buf->len] = '\0';
    return true;
}

void bred_subprocess_buf_free(BredSubprocessBuf* buf) {
    free(buf->data);
    *buf = (BredSubprocessBuf){0};
}

static void bred_subprocess_collect(int* fd, BredSubprocessBuf* buf, size_t max_bytes) {
    char      chunk[16384];
    ptrdiff_t n = 0;
    while ((n = bred_subprocess_read(fd, chunk, sizeof(chunk))) > 0) {
        if (!buf)
            continue;
        const size_t room = max_bytes == 0u ? (size_t)n : (buf->len < max_bytes ? max_bytes - buf->len : 0u);
        (void)bred_subprocess_buf_append(buf, chunk, (size_t)n < room ? (size_t)n : room);
    }
}

bool bred_subprocess_run(const BredSubprocessSpec* spec,
                         const char*               stdin_data,
                         size_t                    stdin_len,
                         size_t                    max_bytes,
                         BredSubprocessBuf*        out_stdout,
                         BredSubprocessBuf*        out_stderr,
                         int*                      out_exit_code,
                         char*                     err,
                         size_t                    err_cap) {
    BredSubprocessSpec run_spec = *spec;
    run_spec.pipe_stdin         = stdin_data && stdin_len > 0u;
    BredSubprocess proc         = {0};
    /* Stays in our process group: nothing signals it, and a program that asks a question on the tty still can. */
    if (!bred_subprocess_spawn_ex(&run_spec, false, &proc, err, err_cap))
        return false;

    size_t sent = 0u;
    int    code = -1;
    while (proc.stdin_fd >= 0 || proc.stdout_fd >= 0 || proc.stderr_fd >= 0) {
        /* poll ignores entries whose fd is negative */
        struct pollfd fds[] = {
            {.fd = proc.stdin_fd, .events = POLLOUT},
            {.fd = proc.stdout_fd, .events = POLLIN},
            {.fd = proc.stderr_fd, .events = POLLIN},
        };
        const int ready = poll(fds, sizeof(fds) / sizeof(fds[0]), BRED_SUBPROCESS_POLL_MS);
        if (ready < 0 && errno != EINTR)
            break;
        /* Idle pipes after the child is gone are held open by something it left in the background. */
        if (ready == 0 && bred_subprocess_reap(&proc.pid, &code)) {
            bred_subprocess_collect(&proc.stdout_fd, out_stdout, max_bytes);
            bred_subprocess_collect(&proc.stderr_fd, out_stderr, max_bytes);
            break;
        }
        if (ready <= 0)
            continue;
        if (fds[0].revents) {
            const ptrdiff_t w = bred_subprocess_write(&proc.stdin_fd, stdin_data + sent, stdin_len - sent);
            if (w > 0)
                sent += (size_t)w;
            if (sent == stdin_len)
                bred_subprocess_close(&proc.stdin_fd);
        }
        if (fds[1].revents)
            bred_subprocess_collect(&proc.stdout_fd, out_stdout, max_bytes);
        if (fds[2].revents)
            bred_subprocess_collect(&proc.stderr_fd, out_stderr, max_bytes);
    }
    bred_subprocess_close(&proc.stdin_fd);
    bred_subprocess_close(&proc.stdout_fd);
    bred_subprocess_close(&proc.stderr_fd);
    (void)bred_subprocess_wait(&proc.pid, &code, 0);
    if (out_exit_code)
        *out_exit_code = code;
    return true;
}
