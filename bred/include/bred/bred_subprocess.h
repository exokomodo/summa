#ifndef BRED_BRED_SUBPROCESS_H
#define BRED_BRED_SUBPROCESS_H

/*
 * bred/bred_subprocess.h — shared argv-based child process helper (no shell, non-blocking close-on-exec pipes).
 */

#include <stddef.h>
#include <sys/types.h>

typedef struct {
    const char* const* argv;         /* null-terminated; argv[0] is looked up in PATH */
    const char*        cwd;          /* null or empty: inherit */
    const char* const* env;          /* null, or null-terminated "NAME=value" entries added to the inherited env */
    bool               pipe_stdin;   /* false: stdin is /dev/null */
    bool               merge_stderr; /* true: stderr is written to stdout_fd and stderr_fd stays -1 */
} BredSubprocessSpec;

typedef struct {
    pid_t pid; /* also the process group id; -1 once reaped */
    int   stdin_fd;
    int   stdout_fd;
    int   stderr_fd;
} BredSubprocess;

typedef struct {
    char*  data; /* NUL-terminated, or null when empty */
    size_t len;
    size_t cap;
} BredSubprocessBuf;

/* Starts a child in its own process group. On failure (including a missing binary or directory) nothing is left
 * running and `err` names what could not be used. */
bool bred_subprocess_spawn(const BredSubprocessSpec* spec, BredSubprocess* out, char* err, size_t err_cap);

/* Runs a child to completion. `max_bytes` caps what is kept of each stream (0: no cap). The buffers are appended to
 * and are owned by the caller; either may be null to discard that stream. */
bool bred_subprocess_run(const BredSubprocessSpec* spec,
                         const char*               stdin_data,
                         size_t                    stdin_len,
                         size_t                    max_bytes,
                         BredSubprocessBuf*        out_stdout,
                         BredSubprocessBuf*        out_stderr,
                         int*                      out_exit_code,
                         char*                     err,
                         size_t                    err_cap);

/* A pipe with no child: both ends non-blocking and never inherited by one. fds[0] is the read end. */
bool bred_subprocess_open_pipe(int fds[2]);

bool bred_subprocess_buf_append(BredSubprocessBuf* buf, const char* data, size_t len);
void bred_subprocess_buf_free(BredSubprocessBuf* buf);

/* > 0: bytes read. 0: nothing available now. < 0: end of stream, and *fd was closed and set to -1. */
ptrdiff_t bred_subprocess_read(int* fd, char* out, size_t cap);
/* Never raises SIGPIPE. >= 0: bytes accepted (0 when the pipe is full). < 0: the reader is gone and *fd was closed. */
ptrdiff_t bred_subprocess_write(int* fd, const char* data, size_t len);
void      bred_subprocess_close(int* fd);

/* 128 + signal number for a child killed by a signal. */
int bred_subprocess_exit_code(int wait_status);
/* Non-blocking. True once the child is gone; *pid becomes -1. */
bool bred_subprocess_reap(pid_t* pid, int* out_exit_code);
/* SIGTERM to the process group, SIGKILL if it is still there after a short grace period, then reap. */
void bred_subprocess_terminate(pid_t* pid, int* out_exit_code);

#endif /* BRED_BRED_SUBPROCESS_H */
