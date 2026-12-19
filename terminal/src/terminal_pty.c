#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <terminal/terminal_pty.h>
#include <termios.h>
#include <unistd.h>

struct SummaTermPty {
    int   master_fd;
    pid_t pid;
    bool  exited;
    int   exit_code;
};

static const char* pty_pick_shell(const char* override_shell) {
    if (override_shell && *override_shell && access(override_shell, X_OK) == 0)
        return override_shell;
    const char* env_sh = getenv("SHELL");
    if (env_sh && *env_sh && access(env_sh, X_OK) == 0)
        return env_sh;
    if (access("/bin/sh", X_OK) == 0)
        return "/bin/sh";
    return "/bin/sh";
}

SummaTermPty* summa_term_pty_spawn(uint32_t cols, uint32_t rows, const char* shell_or_null, const char* cwd_or_null) {
    int master = posix_openpt(O_RDWR | O_NOCTTY);
    if (master < 0)
        return nullptr;
    if (grantpt(master) != 0 || unlockpt(master) != 0) {
        close(master);
        return nullptr;
    }
    const char* slave_path = ptsname(master);
    if (!slave_path) {
        close(master);
        return nullptr;
    }
    char slave_buf[256];
    snprintf(slave_buf, sizeof(slave_buf), "%.255s", slave_path);

    int sync_pipe[2] = {-1, -1};
    if (pipe(sync_pipe) != 0) {
        close(master);
        return nullptr;
    }

    const char* sh  = pty_pick_shell(shell_or_null);
    pid_t       pid = fork();
    if (pid < 0) {
        close(sync_pipe[0]);
        close(sync_pipe[1]);
        close(master);
        return nullptr;
    }

    if (pid == 0) {
        close(sync_pipe[0]);
        close(master);
        setsid();
        int slave = open(slave_buf, O_RDWR);
        if (slave < 0) {
            close(sync_pipe[1]);
            _exit(127);
        }
#ifdef TIOCSCTTY
        ioctl(slave, TIOCSCTTY, 0);
#endif
        struct winsize ws = {
            .ws_row    = (unsigned short)(rows ? rows : 24u),
            .ws_col    = (unsigned short)(cols ? cols : 80u),
            .ws_xpixel = 0,
            .ws_ypixel = 0,
        };
        ioctl(slave, TIOCSWINSZ, &ws);
        dup2(slave, STDIN_FILENO);
        dup2(slave, STDOUT_FILENO);
        dup2(slave, STDERR_FILENO);
        if (slave > STDERR_FILENO)
            close(slave);
        if (cwd_or_null && *cwd_or_null) {
            if (chdir(cwd_or_null) != 0) {
                /* keep inherited cwd on failure */
            }
        }
        setenv("TERM", "xterm-256color", 1);
        setenv("COLORTERM", "truecolor", 1);
        const char* lang = getenv("LANG");
        if (!lang || !lang[0] || strcmp(lang, "C") == 0 || strcmp(lang, "POSIX") == 0) {
            setenv("LANG", "en_US.UTF-8", 1);
        }
#ifdef IUTF8
        {
            struct termios tio;
            if (tcgetattr(STDIN_FILENO, &tio) == 0) {
                tio.c_iflag |= (tcflag_t)IUTF8;
                tcsetattr(STDIN_FILENO, TCSANOW, &tio);
            }
        }
#endif
        char ready = 1;
        if (write(sync_pipe[1], &ready, 1u) < 0) {
            /* ignore */
        }
        close(sync_pipe[1]);
        char sh_copy[256];
        snprintf(sh_copy, sizeof(sh_copy), "%.255s", sh);
        char* const argv[] = {sh_copy, nullptr};
        execv(sh_copy, argv);
        _exit(127);
    }

    close(sync_pipe[1]);
    char    ready = 0;
    ssize_t sr    = read(sync_pipe[0], &ready, 1u);
    close(sync_pipe[0]);
    if (sr != 1 || ready != 1) {
        waitpid(pid, nullptr, 0);
        close(master);
        return nullptr;
    }

    int flags = fcntl(master, F_GETFL, 0);
    if (flags >= 0)
        fcntl(master, F_SETFL, flags | O_NONBLOCK);
    struct winsize ws = {
        .ws_row = (unsigned short)(rows ? rows : 24u),
        .ws_col = (unsigned short)(cols ? cols : 80u),
    };
    ioctl(master, TIOCSWINSZ, &ws);

    SummaTermPty* pty = calloc(1u, sizeof(*pty));
    if (!pty) {
        kill(pid, SIGHUP);
        waitpid(pid, nullptr, 0);
        close(master);
        return nullptr;
    }
    pty->master_fd = master;
    pty->pid       = pid;
    return pty;
}

void summa_term_pty_destroy(SummaTermPty* pty) {
    if (!pty)
        return;
    if (pty->master_fd >= 0)
        close(pty->master_fd);
    if (pty->pid > 0 && !pty->exited) {
        kill(pty->pid, SIGHUP);
        int status = 0;
        if (waitpid(pty->pid, &status, WNOHANG) == 0) {
            kill(pty->pid, SIGTERM);
            waitpid(pty->pid, &status, 0);
        }
    }
    free(pty);
}

bool summa_term_pty_resize(SummaTermPty* pty, uint32_t cols, uint32_t rows) {
    if (!pty || pty->master_fd < 0 || cols == 0u || rows == 0u)
        return false;
    struct winsize ws = {
        .ws_row = (unsigned short)rows,
        .ws_col = (unsigned short)cols,
    };
    return ioctl(pty->master_fd, TIOCSWINSZ, &ws) == 0;
}

ptrdiff_t summa_term_pty_write(SummaTermPty* pty, const void* data, size_t len) {
    if (!pty || pty->master_fd < 0 || !data || len == 0u)
        return -1;
    ssize_t n = write(pty->master_fd, data, len);
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
        return 0;
    return (ptrdiff_t)n;
}

ptrdiff_t summa_term_pty_read(SummaTermPty* pty, void* out, size_t cap) {
    if (!pty || pty->master_fd < 0 || !out || cap == 0u)
        return -1;
    ssize_t n = read(pty->master_fd, out, cap);
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
        return 0;
    return (ptrdiff_t)n;
}

bool summa_term_pty_is_alive(SummaTermPty* pty, int* out_exit_code) {
    if (!pty)
        return false;
    if (!pty->exited && pty->pid > 0) {
        int   st = 0;
        pid_t r  = waitpid(pty->pid, &st, WNOHANG);
        if (r == pty->pid) {
            pty->exited    = true;
            pty->exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
        }
    }
    if (out_exit_code)
        *out_exit_code = pty->exit_code;
    return !pty->exited;
}

int summa_term_pty_pid(const SummaTermPty* pty) {
    return pty ? (int)pty->pid : -1;
}
