#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_dbg.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static void bred_dbg_set_nonblock_cloexec(int fd) {
    if (fd < 0)
        return;
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) {
        (void)fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    }
    int fdfl = fcntl(fd, F_GETFD, 0);
    if (fdfl >= 0) {
        (void)fcntl(fd, F_SETFD, fdfl | FD_CLOEXEC);
    }
}

void bred_dbg_proc_init(BredDbgProc* proc) {
    if (!proc)
        return;
    memset(proc, 0, sizeof(*proc));
    proc->pid           = -1;
    proc->pgid          = -1;
    proc->stdin_fd      = -1;
    proc->stdout_fd     = -1;
    proc->stderr_fd     = -1;
    proc->pty_master_fd = -1;
}

static bool bred_dbg_open_pty(int* out_master, char* out_slave, size_t slave_cap) {
    if (!out_master || !out_slave || slave_cap == 0)
        return false;
    *out_master  = -1;
    out_slave[0] = '\0';
    int master   = posix_openpt(O_RDWR | O_NOCTTY);
    if (master < 0)
        return false;
    if (grantpt(master) != 0 || unlockpt(master) != 0) {
        close(master);
        return false;
    }
    char* name = ptsname(master);
    if (!name || !*name) {
        close(master);
        return false;
    }
    snprintf(out_slave, slave_cap, "%s", name);
    bred_dbg_set_nonblock_cloexec(master);
    *out_master = master;
    return true;
}

bool bred_dbg_proc_spawn(BredDbgProc* proc, const char* const* argv, const char* cwd, bool use_pty) {
    if (!proc || !argv || !argv[0] || !argv[0][0])
        return false;
    bred_dbg_proc_stop(proc);
    bred_dbg_proc_init(proc);

    int in_pipe[2]  = {-1, -1};
    int out_pipe[2] = {-1, -1};
    int err_pipe[2] = {-1, -1};
    if (pipe(in_pipe) != 0)
        return false;
    if (pipe(out_pipe) != 0) {
        close(in_pipe[0]);
        close(in_pipe[1]);
        return false;
    }
    if (pipe(err_pipe) != 0) {
        close(in_pipe[0]);
        close(in_pipe[1]);
        close(out_pipe[0]);
        close(out_pipe[1]);
        return false;
    }

    int  pty_master     = -1;
    char pty_slave[128] = {0};
    if (use_pty) {
        (void)bred_dbg_open_pty(&pty_master, pty_slave, sizeof(pty_slave));
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(in_pipe[0]);
        close(in_pipe[1]);
        close(out_pipe[0]);
        close(out_pipe[1]);
        close(err_pipe[0]);
        close(err_pipe[1]);
        if (pty_master >= 0)
            close(pty_master);
        return false;
    }

    if (pid == 0) {
        (void)setpgid(0, 0);
        if (cwd && cwd[0]) {
            if (chdir(cwd) != 0) {
                /* keep inherited cwd on failure */
            }
        }
        (void)dup2(in_pipe[0], STDIN_FILENO);
        (void)dup2(out_pipe[1], STDOUT_FILENO);
        (void)dup2(err_pipe[1], STDERR_FILENO);
        close(in_pipe[0]);
        close(in_pipe[1]);
        close(out_pipe[0]);
        close(out_pipe[1]);
        close(err_pipe[0]);
        close(err_pipe[1]);
        if (pty_master >= 0)
            close(pty_master);
        execvp(argv[0], (char* const*)argv);
        _exit(127);
    }

    (void)setpgid(pid, pid);
    close(in_pipe[0]);
    close(out_pipe[1]);
    close(err_pipe[1]);

    bred_dbg_set_nonblock_cloexec(in_pipe[1]);
    bred_dbg_set_nonblock_cloexec(out_pipe[0]);
    bred_dbg_set_nonblock_cloexec(err_pipe[0]);

    proc->pid           = (int)pid;
    proc->pgid          = (int)pid;
    proc->stdin_fd      = in_pipe[1];
    proc->stdout_fd     = out_pipe[0];
    proc->stderr_fd     = err_pipe[0];
    proc->pty_master_fd = pty_master;
    if (pty_slave[0]) {
        snprintf(proc->pty_slave_path, sizeof(proc->pty_slave_path), "%s", pty_slave);
    }
    proc->running   = true;
    proc->exit_code = 0;
    return true;
}

static ptrdiff_t bred_dbg_read_fd(int fd, char* out, size_t cap) {
    if (fd < 0 || !out || cap == 0)
        return 0;
    for (;;) {
        ssize_t n = read(fd, out, cap);
        if (n > 0)
            return (ptrdiff_t)n;
        if (n == 0)
            return -1; /* EOF */
        if (errno == EINTR)
            continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK)
            return 0;
        return -1;
    }
}

ptrdiff_t bred_dbg_proc_read_stdout(BredDbgProc* proc, char* out, size_t cap) {
    if (!proc)
        return 0;
    ptrdiff_t n = bred_dbg_read_fd(proc->stdout_fd, out, cap);
    if (n < 0 && proc->stdout_fd >= 0) {
        close(proc->stdout_fd);
        proc->stdout_fd = -1;
    }
    return n;
}

ptrdiff_t bred_dbg_proc_read_stderr(BredDbgProc* proc, char* out, size_t cap) {
    if (!proc)
        return 0;
    ptrdiff_t n = bred_dbg_read_fd(proc->stderr_fd, out, cap);
    if (n < 0 && proc->stderr_fd >= 0) {
        close(proc->stderr_fd);
        proc->stderr_fd = -1;
    }
    return n;
}

ptrdiff_t bred_dbg_proc_read_pty(BredDbgProc* proc, char* out, size_t cap) {
    if (!proc || proc->pty_master_fd < 0)
        return 0;
    ptrdiff_t n = bred_dbg_read_fd(proc->pty_master_fd, out, cap);
    if (n < 0) {
        /* macOS returns EIO on PTY master when slave closes. */
        return 0;
    }
    return n;
}

bool bred_dbg_proc_write_all(BredDbgProc* proc, const char* data, size_t len) {
    if (!proc || proc->stdin_fd < 0 || !data || len == 0)
        return false;

    struct sigaction ignore_sa = {0};
    struct sigaction prev_sa   = {0};
    ignore_sa.sa_handler       = SIG_IGN;
    sigemptyset(&ignore_sa.sa_mask);
    bool restored = (sigaction(SIGPIPE, &ignore_sa, &prev_sa) == 0);

    size_t sent  = 0;
    int    spins = 0;
    bool   ok    = true;
    while (sent < len) {
        ssize_t w = write(proc->stdin_fd, data + sent, len - sent);
        if (w > 0) {
            sent += (size_t)w;
            spins = 0;
            continue;
        }
        if (w < 0 && errno == EINTR)
            continue;
        if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK) && spins < 50) {
            struct pollfd pfd = {.fd = proc->stdin_fd, .events = POLLOUT};
            (void)poll(&pfd, 1, 20);
            spins++;
            continue;
        }
        ok = false;
        break;
    }

    if (restored) {
        (void)sigaction(SIGPIPE, &prev_sa, nullptr);
    }
    return ok;
}

bool bred_dbg_proc_interrupt(BredDbgProc* proc) {
    if (!proc || proc->pid <= 0 || !proc->running)
        return false;
    return kill(-proc->pgid, SIGINT) == 0;
}

bool bred_dbg_proc_is_alive(BredDbgProc* proc, int* out_exit_code) {
    if (!proc)
        return false;
    if (proc->pid <= 0) {
        if (out_exit_code)
            *out_exit_code = proc->exit_code;
        return false;
    }
    int   st = 0;
    pid_t r  = waitpid((pid_t)proc->pid, &st, WNOHANG);
    if (r == 0)
        return true;
    if (r == (pid_t)proc->pid) {
        if (WIFEXITED(st))
            proc->exit_code = WEXITSTATUS(st);
        else if (WIFSIGNALED(st))
            proc->exit_code = 128 + WTERMSIG(st);
        else
            proc->exit_code = -1;
        proc->pid     = -1;
        proc->pgid    = -1;
        proc->running = false;
        if (out_exit_code)
            *out_exit_code = proc->exit_code;
        return false;
    }
    proc->pid     = -1;
    proc->pgid    = -1;
    proc->running = false;
    if (out_exit_code)
        *out_exit_code = proc->exit_code;
    return false;
}

void bred_dbg_proc_stop(BredDbgProc* proc) {
    if (!proc)
        return;
    if (proc->stdin_fd >= 0) {
        close(proc->stdin_fd);
        proc->stdin_fd = -1;
    }
    if (proc->stdout_fd >= 0) {
        close(proc->stdout_fd);
        proc->stdout_fd = -1;
    }
    if (proc->stderr_fd >= 0) {
        close(proc->stderr_fd);
        proc->stderr_fd = -1;
    }
    if (proc->pty_master_fd >= 0) {
        close(proc->pty_master_fd);
        proc->pty_master_fd = -1;
    }
    if (proc->pid > 0) {
        (void)kill(-proc->pgid, SIGTERM);
        for (int i = 0; i < 15; ++i) {
            int   st = 0;
            pid_t r  = waitpid((pid_t)proc->pid, &st, WNOHANG);
            if (r == (pid_t)proc->pid || r < 0) {
                if (r == (pid_t)proc->pid) {
                    if (WIFEXITED(st))
                        proc->exit_code = WEXITSTATUS(st);
                    else if (WIFSIGNALED(st))
                        proc->exit_code = 128 + WTERMSIG(st);
                }
                proc->pid = -1;
                break;
            }
            struct timespec ts = {0, 10000000L};
            (void)nanosleep(&ts, nullptr);
        }
        if (proc->pid > 0) {
            (void)kill(-proc->pgid, SIGKILL);
            int   st = 0;
            pid_t r  = waitpid((pid_t)proc->pid, &st, 0);
            if (r == (pid_t)proc->pid) {
                if (WIFEXITED(st))
                    proc->exit_code = WEXITSTATUS(st);
                else if (WIFSIGNALED(st))
                    proc->exit_code = 128 + WTERMSIG(st);
            }
            proc->pid = -1;
        }
    }
    proc->pgid              = -1;
    proc->running           = false;
    proc->pty_slave_path[0] = '\0';
}

/* ── Tool Discovery Helpers ──────────────────────────────────────────────── */

static bool bred_dbg_is_executable(const char* path) {
    if (!path || !path[0])
        return false;
    struct stat st = {0};
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode))
        return false;
    return access(path, X_OK) == 0;
}

bool bred_dbg_find_in_path(const char* name, char* out, size_t cap) {
    if (!name || !name[0] || !out || cap == 0)
        return false;
    out[0] = '\0';
    if (strchr(name, '/')) {
        if (bred_dbg_is_executable(name)) {
            snprintf(out, cap, "%s", name);
            return true;
        }
        return false;
    }
    const char* path_env = getenv("PATH");
    if (!path_env || !path_env[0])
        return false;
    const char* p = path_env;
    while (*p) {
        const char* colon = strchr(p, ':');
        size_t      dlen  = colon ? (size_t)(colon - p) : strlen(p);
        if (dlen > 0 && dlen + strlen(name) + 2u < BRED_PATH_CAP) {
            char cand[BRED_PATH_CAP];
            memcpy(cand, p, dlen);
            cand[dlen] = '/';
            snprintf(cand + dlen + 1u, sizeof(cand) - dlen - 1u, "%s", name);
            if (bred_dbg_is_executable(cand)) {
                snprintf(out, cap, "%s", cand);
                return true;
            }
        }
        if (!colon)
            break;
        p = colon + 1;
    }
    return false;
}

bool bred_dbg_run_capture(const char* const* argv, char* out, size_t cap) {
    if (!argv || !argv[0] || !out || cap == 0)
        return false;
    out[0] = '\0';
    BredDbgProc proc;
    bred_dbg_proc_init(&proc);
    if (!bred_dbg_proc_spawn(&proc, argv, nullptr, false))
        return false;
    size_t pos   = 0;
    int    spins = 0;
    while (spins < 150) {
        char      chunk[512];
        ptrdiff_t n = bred_dbg_proc_read_stdout(&proc, chunk, sizeof(chunk));
        if (n > 0) {
            size_t avail = (cap - 1u > pos) ? (cap - 1u - pos) : 0u;
            size_t copy  = (size_t)n < avail ? (size_t)n : avail;
            if (copy > 0) {
                memcpy(out + pos, chunk, copy);
                pos += copy;
                out[pos] = '\0';
            }
            spins = 0;
            continue;
        }
        int code = 0;
        if (!bred_dbg_proc_is_alive(&proc, &code) && proc.stdout_fd < 0)
            break;
        struct timespec ts = {0, 10000000L};
        (void)nanosleep(&ts, nullptr);
        spins++;
    }
    int exit_code = 0;
    (void)bred_dbg_proc_is_alive(&proc, &exit_code);
    bred_dbg_proc_stop(&proc);
    while (pos > 0 && (out[pos - 1u] == '\n' || out[pos - 1u] == '\r' || isspace((unsigned char)out[pos - 1u]))) {
        out[--pos] = '\0';
    }
    return exit_code == 0 && pos > 0;
}

bool bred_dbg_discover_lldb_dap(char* out, size_t cap) {
    if (bred_dbg_find_in_path("lldb-dap", out, cap))
        return true;
    if (bred_dbg_find_in_path("lldb-vscode", out, cap))
        return true;
#if defined(__APPLE__)
    const char* const xc_argv[] = {"xcrun", "-f", "lldb-dap", nullptr};
    char              buf[BRED_PATH_CAP];
    if (bred_dbg_run_capture(xc_argv, buf, sizeof(buf)) && bred_dbg_is_executable(buf)) {
        snprintf(out, cap, "%s", buf);
        return true;
    }
#endif
    return false;
}

bool bred_dbg_discover_lldb_cli(char* out, size_t cap) {
    if (bred_dbg_find_in_path("lldb", out, cap))
        return true;
    if (bred_dbg_is_executable("/usr/bin/lldb")) {
        snprintf(out, cap, "%s", "/usr/bin/lldb");
        return true;
    }
    return false;
}

bool bred_dbg_discover_gdb(char* out, size_t cap, int* out_major_ver) {
    if (out_major_ver)
        *out_major_ver = 0;
    if (!bred_dbg_find_in_path("gdb", out, cap))
        return false;
    if (out_major_ver) {
        const char* const v_argv[] = {out, "--version", nullptr};
        char              buf[256];
        if (bred_dbg_run_capture(v_argv, buf, sizeof(buf))) {
            const char* p = buf;
            while (*p && !isdigit((unsigned char)*p))
                p++;
            if (isdigit((unsigned char)*p))
                *out_major_ver = atoi(p);
        }
    }
    return true;
}
