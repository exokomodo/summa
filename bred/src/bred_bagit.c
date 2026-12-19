#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_bagit.h>
#include <bred/bred_project.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum {
    BRED_BAGIT_MAX_OUTPUT_BYTES = 8 * 1024 * 1024,
    BRED_BAGIT_MAX_PROCESS_LOG  = 256 * 1024,
    BRED_BAGIT_RECENT_COUNT     = 15,
};

struct BredBagitProc {
    pid_t           pid;
    int             fd;
    int             stdin_fd;
    BredBagitStrBuf stdin_buf;
    size_t          stdin_off;
    bool            running;
    bool            refresh_on_done;
    char            cmd_desc[256];
    BredBagitStrBuf line_buf;
};

/* ── String Buffer Helpers ──────────────────────────────────────────────────── */

static bool bred_bagit_copy(char* dst, size_t cap, const char* src) {
    if (!dst || cap == 0u)
        return false;
    if (!src) {
        dst[0] = '\0';
        return true;
    }
    size_t n = strlen(src);
    if (n >= cap) {
        memcpy(dst, src, cap - 1u);
        dst[cap - 1u] = '\0';
        return false;
    }
    memcpy(dst, src, n + 1u);
    return true;
}

static char* bred_bagit_strdup_n(const char* s, size_t n) {
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (s && n > 0u)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static bool bred_bagit_sb_reserve(BredBagitStrBuf* sb, size_t extra) {
    if (!sb || extra > (size_t)PTRDIFF_MAX - sb->len - 1u)
        return false;
    size_t need = sb->len + extra + 1u;
    if (need <= sb->cap)
        return true;
    size_t next = sb->cap ? sb->cap : 256u;
    while (next < need) {
        if (next > (size_t)PTRDIFF_MAX / 2u) {
            next = need;
            break;
        }
        next *= 2u;
    }
    char* grown = realloc(sb->data, next);
    if (!grown)
        return false;
    sb->data = grown;
    sb->cap  = next;
    return true;
}

bool bred_bagit_strbuf_append_n(BredBagitStrBuf* sb, const char* s, size_t n) {
    if (!sb)
        return false;
    if (n == 0u) {
        if (!sb->data && !bred_bagit_sb_reserve(sb, 0u))
            return false;
        if (sb->data)
            sb->data[sb->len] = '\0';
        return true;
    }
    if (!s || !bred_bagit_sb_reserve(sb, n))
        return false;
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
    return true;
}

bool bred_bagit_strbuf_append_cstr(BredBagitStrBuf* sb, const char* s) {
    return s ? bred_bagit_strbuf_append_n(sb, s, strlen(s)) : true;
}

void bred_bagit_strbuf_free(BredBagitStrBuf* sb) {
    if (!sb)
        return;
    free(sb->data);
    sb->data = nullptr;
    sb->len  = 0u;
    sb->cap  = 0u;
}

/* ── Model Cleanup ──────────────────────────────────────────────────────────── */

static void bred_bagit_hunk_free(BredBagitHunk* hk) {
    if (!hk)
        return;
    for (size_t i = 0u; i < hk->line_count; ++i) {
        free(hk->lines[i].raw);
    }
    free(hk->lines);
    hk->lines      = nullptr;
    hk->line_count = 0u;
    hk->line_cap   = 0u;
}

static void bred_bagit_file_entry_free(BredBagitFileEntry* fe) {
    if (!fe)
        return;
    free(fe->diff_header);
    fe->diff_header = nullptr;
    for (size_t i = 0u; i < fe->hunk_count; ++i) {
        bred_bagit_hunk_free(&fe->hunks[i]);
    }
    free(fe->hunks);
    fe->hunks      = nullptr;
    fe->hunk_count = 0u;
    fe->hunk_cap   = 0u;
}

static void bred_bagit_clear_file_list(BredBagitFileEntry** arr, size_t* count, size_t* cap) {
    for (size_t i = 0u; i < *count; ++i) {
        bred_bagit_file_entry_free(&(*arr)[i]);
    }
    free(*arr);
    *arr   = nullptr;
    *count = 0u;
    *cap   = 0u;
}

static void bred_bagit_clear_entries(BredBagitState* bg) {
    if (!bg)
        return;
    bred_bagit_clear_file_list(&bg->untracked, &bg->untracked_count, &bg->untracked_cap);
    bred_bagit_clear_file_list(&bg->unstaged, &bg->unstaged_count, &bg->unstaged_cap);
    bred_bagit_clear_file_list(&bg->staged, &bg->staged_count, &bg->staged_cap);
    free(bg->stashes);
    bg->stashes     = nullptr;
    bg->stash_count = 0u;
    bg->stash_cap   = 0u;
    free(bg->recent);
    bg->recent       = nullptr;
    bg->recent_count = 0u;
    bg->recent_cap   = 0u;
}

static BredBagitFileEntry*
bred_bagit_push_file(BredBagitFileEntry** arr, size_t* count, size_t* cap, const char* path, const char* status) {
    if (*count >= *cap) {
        size_t              next  = *cap ? (*cap * 2u) : 16u;
        BredBagitFileEntry* grown = realloc(*arr, next * sizeof(BredBagitFileEntry));
        if (!grown)
            return nullptr;
        *arr = grown;
        *cap = next;
    }
    BredBagitFileEntry* fe = &(*arr)[(*count)++];
    memset(fe, 0, sizeof(*fe));
    bred_bagit_copy(fe->path, sizeof(fe->path), path);
    bred_bagit_copy(fe->status_code, sizeof(fe->status_code), status);
    return fe;
}

static BredBagitHunk* bred_bagit_push_hunk(BredBagitFileEntry* fe) {
    if (fe->hunk_count >= fe->hunk_cap) {
        size_t         next  = fe->hunk_cap ? (fe->hunk_cap * 2u) : 4u;
        BredBagitHunk* grown = realloc(fe->hunks, next * sizeof(BredBagitHunk));
        if (!grown)
            return nullptr;
        fe->hunks    = grown;
        fe->hunk_cap = next;
    }
    BredBagitHunk* hk = &fe->hunks[fe->hunk_count++];
    memset(hk, 0, sizeof(*hk));
    return hk;
}

static bool bred_bagit_push_diff_line(
    BredBagitHunk* hk, BredBagitDiffLineKind kind, size_t old_line, size_t new_line, const char* raw, size_t raw_len) {
    if (hk->line_count >= hk->line_cap) {
        size_t             next  = hk->line_cap ? (hk->line_cap * 2u) : 16u;
        BredBagitDiffLine* grown = realloc(hk->lines, next * sizeof(BredBagitDiffLine));
        if (!grown)
            return false;
        hk->lines    = grown;
        hk->line_cap = next;
    }
    char* copy = bred_bagit_strdup_n(raw, raw_len);
    if (!copy)
        return false;
    BredBagitDiffLine* dl = &hk->lines[hk->line_count++];
    dl->kind              = kind;
    dl->old_line          = old_line;
    dl->new_line          = new_line;
    dl->raw               = copy;
    return true;
}

const BredBagitFileEntry*
bred_bagit_section_files(const BredBagitState* bg, BredBagitSectionKind sec, size_t* out_count) {
    if (out_count)
        *out_count = 0u;
    if (!bg)
        return nullptr;
    switch (sec) {
    case BRED_BAGIT_SEC_UNTRACKED:
        if (out_count)
            *out_count = bg->untracked_count;
        return bg->untracked;
    case BRED_BAGIT_SEC_UNSTAGED:
        if (out_count)
            *out_count = bg->unstaged_count;
        return bg->unstaged;
    case BRED_BAGIT_SEC_STAGED:
        if (out_count)
            *out_count = bg->staged_count;
        return bg->staged;
    default:
        return nullptr;
    }
}

/* ── Process Log Helper ─────────────────────────────────────────────────────── */

static void bred_bagit_format_cmd(const char* const* argv, size_t argc, char* out, size_t cap) {
    if (!out || cap == 0u)
        return;
    out[0]     = '\0';
    size_t pos = 0u;
    for (size_t i = 0u; i < argc && pos + 2u < cap; ++i) {
        const char* a = argv[i] ? argv[i] : "";
        if (i > 0u)
            out[pos++] = ' ';
        bool quote = (strchr(a, ' ') != nullptr || strchr(a, '\t') != nullptr || a[0] == '\0');
        if (quote && pos + 1u < cap)
            out[pos++] = '"';
        for (const char* p = a; *p && pos + 2u < cap; ++p) {
            out[pos++] = *p;
        }
        if (quote && pos + 1u < cap)
            out[pos++] = '"';
    }
    out[pos] = '\0';
}

static void bred_bagit_process_log_append(BredEditor* ed, const char* text, size_t len) {
    if (!ed || !text || len == 0u)
        return;
    size_t idx = bred_editor_find_or_create_buffer(ed, "*bagit-process*");
    if (idx == BRED_INVALID_IDX)
        return;
    BredBuffer* buf = &ed->buffers[idx];
    buf->kind       = BRED_BUF_BAGIT_VIEW;
    buf->read_only  = true;
    buf->mode       = BRED_MODE_FUNDAMENTAL;

    if (buf->line_count == 1u && buf->lines[0].len == 0u) {
        bred_buffer_set_text(buf, "");
    }
    bred_buffer_move_eob(buf);
    bred_buffer_insert_text(buf, text, len, false);
    buf->dirty          = false;
    buf->saved_revision = buf->revision;

    /* Trim very old output lines so memory stays bounded. */
    if (buf->line_count > 4000u) {
        size_t drop = buf->line_count - 3000u;
        bred_buffer_delete_range(buf, 0u, 0u, drop, 0u, false);
        buf->dirty          = false;
        buf->saved_revision = buf->revision;
    }

    for (size_t i = 0u; i < ed->pane_count; ++i) {
        if (ed->panes[i].buffer_idx == idx) {
            ed->panes[i].cursor_line           = buf->line_count > 0u ? (buf->line_count - 1u) : 0u;
            ed->panes[i].cursor_col            = 0u;
            ed->panes[i].ensure_cursor_visible = true;
        }
    }
}

static void bred_bagit_log_cmd_result(
    BredEditor* ed, const char* const* argv, size_t argc, int exit_code, const char* stdout_s, const char* stderr_s) {
    char cmd[256] = {};
    bred_bagit_format_cmd(argv, argc, cmd, sizeof(cmd));
    BredBagitStrBuf sb = {};
    char            hdr[320];
    int             hn = snprintf(hdr, sizeof(hdr), "$ %.250s (exit %d)\n", cmd, exit_code);
    if (hn > 0)
        bred_bagit_strbuf_append_n(&sb, hdr, (size_t)hn);
    if (stdout_s && stdout_s[0]) {
        size_t slen = strlen(stdout_s);
        if (slen > 8192u)
            slen = 8192u;
        bred_bagit_strbuf_append_n(&sb, stdout_s, slen);
        if (stdout_s[slen - 1u] != '\n')
            bred_bagit_strbuf_append_n(&sb, "\n", 1u);
    }
    if (stderr_s && stderr_s[0]) {
        size_t elen = strlen(stderr_s);
        if (elen > 8192u)
            elen = 8192u;
        bred_bagit_strbuf_append_n(&sb, stderr_s, elen);
        if (stderr_s[elen - 1u] != '\n')
            bred_bagit_strbuf_append_n(&sb, "\n", 1u);
    }
    bred_bagit_strbuf_append_n(&sb, "\n", 1u);
    if (sb.data && sb.len > 0u)
        bred_bagit_process_log_append(ed, sb.data, sb.len);
    bred_bagit_strbuf_free(&sb);
}

/* ── Safe Subprocess Execution (fork/execvp, zero shell interpolation) ─────── */

static void bred_bagit_set_nonblock(int fd) {
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0)
        (void)fcntl(fd, F_SETFL, fl | O_NONBLOCK);
}

static bool bred_bagit_run_sync_in_dir(BredEditor*        ed,
                                       const char*        cwd,
                                       const char* const* argv,
                                       size_t             argc,
                                       const char*        stdin_data,
                                       size_t             stdin_len,
                                       BredBagitStrBuf*   out_stdout,
                                       BredBagitStrBuf*   out_stderr,
                                       int*               out_exit_code,
                                       bool               log_always) {
    if (out_exit_code)
        *out_exit_code = -1;
    if (!argv || argc == 0u)
        return false;

    int in_pipe[2]  = {-1, -1};
    int out_pipe[2] = {-1, -1};
    int err_pipe[2] = {-1, -1};
    if (pipe(out_pipe) != 0 || pipe(err_pipe) != 0) {
        if (out_pipe[0] >= 0) {
            close(out_pipe[0]);
            close(out_pipe[1]);
        }
        return false;
    }
    if (stdin_data && stdin_len > 0u && pipe(in_pipe) != 0) {
        close(out_pipe[0]);
        close(out_pipe[1]);
        close(err_pipe[0]);
        close(err_pipe[1]);
        return false;
    }

    char** child_argv = calloc(argc + 1u, sizeof(char*));
    if (!child_argv) {
        if (in_pipe[0] >= 0) {
            close(in_pipe[0]);
            close(in_pipe[1]);
        }
        close(out_pipe[0]);
        close(out_pipe[1]);
        close(err_pipe[0]);
        close(err_pipe[1]);
        return false;
    }
    for (size_t i = 0u; i < argc; ++i) {
        child_argv[i] = (char*)argv[i];
    }

    pid_t pid = fork();
    if (pid < 0) {
        free(child_argv);
        if (in_pipe[0] >= 0) {
            close(in_pipe[0]);
            close(in_pipe[1]);
        }
        close(out_pipe[0]);
        close(out_pipe[1]);
        close(err_pipe[0]);
        close(err_pipe[1]);
        return false;
    }

    if (pid == 0) {
        if (cwd && cwd[0]) {
            if (chdir(cwd) != 0)
                _exit(127);
        }
        if (in_pipe[0] >= 0) {
            dup2(in_pipe[0], STDIN_FILENO);
            close(in_pipe[0]);
            close(in_pipe[1]);
        } else {
            int devnull = open("/dev/null", O_RDONLY);
            if (devnull >= 0) {
                dup2(devnull, STDIN_FILENO);
                close(devnull);
            }
        }
        dup2(out_pipe[1], STDOUT_FILENO);
        dup2(err_pipe[1], STDERR_FILENO);
        close(out_pipe[0]);
        close(out_pipe[1]);
        close(err_pipe[0]);
        close(err_pipe[1]);
        (void)setenv("GIT_TERMINAL_PROMPT", "0", 1);
        (void)setenv("LC_ALL", "C", 1);
        execvp(child_argv[0], child_argv);
        _exit(127);
    }

    free(child_argv);
    if (in_pipe[0] >= 0)
        close(in_pipe[0]);
    close(out_pipe[1]);
    close(err_pipe[1]);

    if (in_pipe[1] >= 0)
        bred_bagit_set_nonblock(in_pipe[1]);
    bred_bagit_set_nonblock(out_pipe[0]);
    bred_bagit_set_nonblock(err_pipe[0]);

    BredBagitStrBuf  local_err = {};
    BredBagitStrBuf* err_dst   = out_stderr ? out_stderr : &local_err;

    size_t stdin_off = 0u;
    int    fd_in     = in_pipe[1];
    int    fd_out    = out_pipe[0];
    int    fd_err    = err_pipe[0];
    char   chunk[4096];

    while (fd_in >= 0 || fd_out >= 0 || fd_err >= 0) {
        struct pollfd pfds[3];
        nfds_t        np   = 0u;
        int           i_in = -1, i_out = -1, i_err = -1;
        if (fd_in >= 0) {
            i_in             = (int)np;
            pfds[np].fd      = fd_in;
            pfds[np].events  = POLLOUT;
            pfds[np].revents = 0;
            np++;
        }
        if (fd_out >= 0) {
            i_out            = (int)np;
            pfds[np].fd      = fd_out;
            pfds[np].events  = POLLIN;
            pfds[np].revents = 0;
            np++;
        }
        if (fd_err >= 0) {
            i_err            = (int)np;
            pfds[np].fd      = fd_err;
            pfds[np].events  = POLLIN;
            pfds[np].revents = 0;
            np++;
        }
        int pr = poll(pfds, np, 100);
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (i_in >= 0 && (pfds[i_in].revents & (POLLOUT | POLLERR | POLLHUP | POLLNVAL))) {
            if (pfds[i_in].revents & (POLLERR | POLLHUP | POLLNVAL)) {
                close(fd_in);
                fd_in = -1;
            } else {
                ssize_t w = write(fd_in, stdin_data + stdin_off, stdin_len - stdin_off);
                if (w > 0) {
                    stdin_off += (size_t)w;
                    if (stdin_off >= stdin_len) {
                        close(fd_in);
                        fd_in = -1;
                    }
                } else if (w < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                    close(fd_in);
                    fd_in = -1;
                }
            }
        }
        if (i_out >= 0 && (pfds[i_out].revents & (POLLIN | POLLHUP | POLLERR | POLLNVAL))) {
            for (;;) {
                ssize_t n = read(fd_out, chunk, sizeof(chunk));
                if (n > 0) {
                    if (out_stdout && out_stdout->len < (size_t)BRED_BAGIT_MAX_OUTPUT_BYTES) {
                        size_t take = (size_t)n;
                        if (out_stdout->len + take > (size_t)BRED_BAGIT_MAX_OUTPUT_BYTES)
                            take = (size_t)BRED_BAGIT_MAX_OUTPUT_BYTES - out_stdout->len;
                        bred_bagit_strbuf_append_n(out_stdout, chunk, take);
                    }
                } else if (n == 0) {
                    close(fd_out);
                    fd_out = -1;
                    break;
                } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    break;
                } else if (errno == EINTR) {
                    continue;
                } else {
                    close(fd_out);
                    fd_out = -1;
                    break;
                }
            }
        }
        if (i_err >= 0 && (pfds[i_err].revents & (POLLIN | POLLHUP | POLLERR | POLLNVAL))) {
            for (;;) {
                ssize_t n = read(fd_err, chunk, sizeof(chunk));
                if (n > 0) {
                    if (err_dst->len < (size_t)BRED_BAGIT_MAX_OUTPUT_BYTES) {
                        size_t take = (size_t)n;
                        if (err_dst->len + take > (size_t)BRED_BAGIT_MAX_OUTPUT_BYTES)
                            take = (size_t)BRED_BAGIT_MAX_OUTPUT_BYTES - err_dst->len;
                        bred_bagit_strbuf_append_n(err_dst, chunk, take);
                    }
                } else if (n == 0) {
                    close(fd_err);
                    fd_err = -1;
                    break;
                } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    break;
                } else if (errno == EINTR) {
                    continue;
                } else {
                    close(fd_err);
                    fd_err = -1;
                    break;
                }
            }
        }
    }
    if (fd_in >= 0)
        close(fd_in);
    if (fd_out >= 0)
        close(fd_out);
    if (fd_err >= 0)
        close(fd_err);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    int code = WIFEXITED(status) ? WEXITSTATUS(status) : (WIFSIGNALED(status) ? (128 + WTERMSIG(status)) : -1);
    if (out_exit_code)
        *out_exit_code = code;

    if (ed && (log_always || code != 0)) {
        bred_bagit_log_cmd_result(
            ed, argv, argc, code, (log_always && out_stdout) ? out_stdout->data : nullptr, err_dst->data);
    }
    bred_bagit_strbuf_free(&local_err);
    return code == 0;
}

bool bred_bagit_run_sync_pub(BredEditor*        ed,
                             const char* const* argv,
                             size_t             argc,
                             const char*        stdin_data,
                             size_t             stdin_len,
                             BredBagitStrBuf*   out_stdout,
                             BredBagitStrBuf*   out_stderr,
                             int*               out_exit_code,
                             bool               log_always) {
    BredBagitState* bg  = bred_bagit_ensure_state(ed);
    const char*     cwd = (bg && bg->repo_root[0]) ? bg->repo_root : nullptr;
    return bred_bagit_run_sync_in_dir(
        ed, cwd, argv, argc, stdin_data, stdin_len, out_stdout, out_stderr, out_exit_code, log_always);
}

static bool bred_bagit_run_async(BredEditor* ed, const char* const* argv, size_t argc, bool refresh_on_done) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || !argv || argc == 0u)
        return false;
    if (bg->proc && bg->proc->running) {
        snprintf(ed->echo, sizeof(ed->echo), "Bagit: a git command is already running");
        ed->bell_triggered = true;
        return false;
    }
    if (!bg->proc) {
        bg->proc = calloc(1u, sizeof(struct BredBagitProc));
        if (!bg->proc)
            return false;
        bg->proc->pid      = -1;
        bg->proc->fd       = -1;
        bg->proc->stdin_fd = -1;
    }
    struct BredBagitProc* pr = bg->proc;

    int out_pipe[2] = {-1, -1};
    if (pipe(out_pipe) != 0)
        return false;

    char** child_argv = calloc(argc + 1u, sizeof(char*));
    if (!child_argv) {
        close(out_pipe[0]);
        close(out_pipe[1]);
        return false;
    }
    for (size_t i = 0u; i < argc; ++i) {
        child_argv[i] = (char*)argv[i];
    }

    pid_t pid = fork();
    if (pid < 0) {
        free(child_argv);
        close(out_pipe[0]);
        close(out_pipe[1]);
        return false;
    }
    if (pid == 0) {
        (void)setpgid(0, 0);
        if (bg->repo_root[0]) {
            if (chdir(bg->repo_root) != 0)
                _exit(127);
        }
        int devnull = open("/dev/null", O_RDONLY);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            close(devnull);
        }
        dup2(out_pipe[1], STDOUT_FILENO);
        dup2(out_pipe[1], STDERR_FILENO);
        close(out_pipe[0]);
        close(out_pipe[1]);
        (void)setenv("GIT_TERMINAL_PROMPT", "0", 1);
        (void)setenv("LC_ALL", "C", 1);
        execvp(child_argv[0], child_argv);
        _exit(127);
    }

    free(child_argv);
    close(out_pipe[1]);
    bred_bagit_set_nonblock(out_pipe[0]);

    pr->pid             = pid;
    pr->fd              = out_pipe[0];
    pr->stdin_fd        = -1;
    pr->running         = true;
    pr->refresh_on_done = refresh_on_done;
    bred_bagit_format_cmd(argv, argc, pr->cmd_desc, sizeof(pr->cmd_desc));

    char hdr[320];
    int  hn = snprintf(hdr, sizeof(hdr), "$ %.250s\n", pr->cmd_desc);
    if (hn > 0)
        bred_bagit_process_log_append(ed, hdr, (size_t)hn);
    snprintf(ed->echo, sizeof(ed->echo), "Running: %.200s", pr->cmd_desc);
    return true;
}

/* ── Lifecycle & Polling ────────────────────────────────────────────────────── */

BredBagitState* bred_bagit_ensure_state(BredEditor* ed) {
    if (!ed)
        return nullptr;
    if (!ed->bagit) {
        ed->bagit = calloc(1u, sizeof(BredBagitState));
        if (!ed->bagit)
            return nullptr;
        ed->bagit->visibility_level      = 2;
        ed->bagit->status_prev_buf_idx   = BRED_INVALID_IDX;
        ed->bagit->commit_return_buf_idx = BRED_INVALID_IDX;
        ed->bagit->hover_toolbar_btn     = -1;
        ed->bagit->hover_row             = BRED_INVALID_IDX;
        ed->bagit->hover_row_action      = -1;
        ed->bagit->hover_popup_item      = -1;
        ed->bagit->flag_log_graph        = true;
        ed->bagit->flag_log_decorate     = true;
    }
    return ed->bagit;
}

bool bred_bagit_is_running(const BredEditor* ed) {
    return ed && ed->bagit && ed->bagit->proc && ed->bagit->proc->running;
}

static bool bred_bagit_drain_async_fd(BredEditor* ed, struct BredBagitProc* pr) {
    if (!pr || pr->fd < 0)
        return true;
    char buf[4096];
    for (int iter = 0; iter < 16; ++iter) {
        ssize_t n = read(pr->fd, buf, sizeof(buf));
        if (n > 0) {
            bred_bagit_process_log_append(ed, buf, (size_t)n);
        } else if (n == 0) {
            close(pr->fd);
            pr->fd = -1;
            return true;
        } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return false;
        } else if (errno == EINTR) {
            continue;
        } else {
            close(pr->fd);
            pr->fd = -1;
            return true;
        }
    }
    return false;
}

bool bred_bagit_poll(BredEditor* ed) {
    if (!ed || !ed->bagit || !ed->bagit->proc || !ed->bagit->proc->running)
        return false;
    BredBagitState*       bg = ed->bagit;
    struct BredBagitProc* pr = bg->proc;

    (void)bred_bagit_drain_async_fd(ed, pr);
    int   status = 0;
    pid_t res    = waitpid(pr->pid, &status, WNOHANG);
    if (res == 0)
        return false;
    if (res < 0 && errno != ECHILD)
        return false;

    /* Final drain after process exits. */
    while (pr->fd >= 0) {
        if (bred_bagit_drain_async_fd(ed, pr))
            break;
    }

    int code = 0;
    if (res > 0)
        code = WIFEXITED(status) ? WEXITSTATUS(status) : (WIFSIGNALED(status) ? (128 + WTERMSIG(status)) : -1);
    pr->pid            = -1;
    pr->running        = false;
    bg->last_exit_code = code;
    bg->last_cmd_ok    = (code == 0);

    char done[320];
    int  dn = snprintf(done, sizeof(done), "[exit %d]\n\n", code);
    if (dn > 0)
        bred_bagit_process_log_append(ed, done, (size_t)dn);

    if (code == 0) {
        snprintf(ed->echo, sizeof(ed->echo), "Bagit finished: %.200s", pr->cmd_desc);
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Bagit failed (exit %d): %.180s ($ log)", code, pr->cmd_desc);
        ed->bell_triggered = true;
    }
    if (pr->refresh_on_done && bg->repo_root[0]) {
        (void)bred_bagit_refresh(ed);
    }
    return true;
}

bool bred_bagit_wait(BredEditor* ed, uint32_t timeout_ms) {
    if (!bred_bagit_is_running(ed))
        return true;
    uint32_t waited = 0u;
    while (bred_bagit_is_running(ed) && waited < timeout_ms) {
        if (bred_bagit_poll(ed))
            return true;
        struct timespec ts = {.tv_sec = 0, .tv_nsec = 10 * 1000 * 1000L};
        nanosleep(&ts, nullptr);
        waited += 10u;
    }
    return !bred_bagit_is_running(ed);
}

bool bred_bagit_kill_proc(BredEditor* ed) {
    if (!ed || !ed->bagit || !ed->bagit->proc)
        return false;
    struct BredBagitProc* pr = ed->bagit->proc;
    if (pr->running && pr->pid > 0) {
        (void)kill(-pr->pid, SIGTERM);
        (void)kill(pr->pid, SIGTERM);
        for (int i = 0; i < 20; ++i) {
            int   st = 0;
            pid_t r  = waitpid(pr->pid, &st, WNOHANG);
            if (r > 0 || (r < 0 && errno == ECHILD)) {
                pr->pid = -1;
                break;
            }
            struct timespec ts = {.tv_sec = 0, .tv_nsec = 10 * 1000 * 1000L};
            nanosleep(&ts, nullptr);
        }
        if (pr->pid > 0) {
            (void)kill(-pr->pid, SIGKILL);
            (void)kill(pr->pid, SIGKILL);
            int st = 0;
            while (waitpid(pr->pid, &st, 0) < 0 && errno == EINTR) {
            }
            pr->pid = -1;
        }
    }
    if (pr->fd >= 0) {
        close(pr->fd);
        pr->fd = -1;
    }
    if (pr->stdin_fd >= 0) {
        close(pr->stdin_fd);
        pr->stdin_fd = -1;
    }
    bred_bagit_strbuf_free(&pr->stdin_buf);
    bred_bagit_strbuf_free(&pr->line_buf);
    pr->running = false;
    return true;
}

void bred_bagit_on_buffer_killed(BredEditor* ed, size_t killed_idx) {
    if (!ed || !ed->bagit)
        return;
    BredBagitState* bg = ed->bagit;
    if (bg->status_prev_buf_idx == killed_idx)
        bg->status_prev_buf_idx = BRED_INVALID_IDX;
    else if (bg->status_prev_buf_idx != BRED_INVALID_IDX && bg->status_prev_buf_idx > killed_idx)
        bg->status_prev_buf_idx--;

    if (bg->commit_return_buf_idx == killed_idx)
        bg->commit_return_buf_idx = BRED_INVALID_IDX;
    else if (bg->commit_return_buf_idx != BRED_INVALID_IDX && bg->commit_return_buf_idx > killed_idx)
        bg->commit_return_buf_idx--;
}

void bred_bagit_free(BredEditor* ed) {
    if (!ed || !ed->bagit)
        return;
    bred_bagit_kill_proc(ed);
    free(ed->bagit->proc);
    ed->bagit->proc = nullptr;
    bred_bagit_clear_entries(ed->bagit);
    free(ed->bagit->rows);
    free(ed->bagit);
    ed->bagit = nullptr;
}

/* ── Parsing Helpers ────────────────────────────────────────────────────────── */

static void bred_bagit_trim_trailing_ws(char* s) {
    size_t n = strlen(s);
    while (n > 0u && (s[n - 1u] == '\n' || s[n - 1u] == '\r' || s[n - 1u] == ' ' || s[n - 1u] == '\t')) {
        s[--n] = '\0';
    }
}

static const char* bred_bagit_xy_label(char c) {
    switch (c) {
    case 'M':
        return "modified";
    case 'T':
        return "typechange";
    case 'A':
        return "new file";
    case 'D':
        return "deleted";
    case 'R':
        return "renamed";
    case 'C':
        return "copied";
    case 'U':
        return "unmerged";
    default:
        return "changed";
    }
}

static bool bred_bagit_parse_hunk_header(const char* line, size_t* os, size_t* oc, size_t* ns, size_t* nc) {
    if (!line || strncmp(line, "@@ -", 4) != 0)
        return false;
    const char*   p    = line + 4;
    char*         end  = nullptr;
    unsigned long v_os = strtoul(p, &end, 10);
    if (end == p)
        return false;
    unsigned long v_oc = 1ul;
    p                  = end;
    if (*p == ',') {
        p++;
        v_oc = strtoul(p, &end, 10);
        if (end == p)
            return false;
        p = end;
    }
    if (strncmp(p, " +", 2) != 0)
        return false;
    p += 2;
    unsigned long v_ns = strtoul(p, &end, 10);
    if (end == p)
        return false;
    unsigned long v_nc = 1ul;
    p                  = end;
    if (*p == ',') {
        p++;
        v_nc = strtoul(p, &end, 10);
        if (end == p)
            return false;
    }
    *os = (size_t)v_os;
    *oc = (size_t)v_oc;
    *ns = (size_t)v_ns;
    *nc = (size_t)v_nc;
    return true;
}

static BredBagitFileEntry*
bred_bagit_find_file_entry(BredBagitFileEntry* list, size_t count, const char* new_p, const char* old_p) {
    if (new_p && new_p[0]) {
        for (size_t i = 0u; i < count; ++i) {
            if (strcmp(list[i].path, new_p) == 0)
                return &list[i];
        }
    }
    if (old_p && old_p[0]) {
        for (size_t i = 0u; i < count; ++i) {
            if (strcmp(list[i].path, old_p) == 0 || (list[i].orig_path[0] && strcmp(list[i].orig_path, old_p) == 0))
                return &list[i];
        }
    }
    return nullptr;
}

static void bred_bagit_attach_diff(BredBagitFileEntry* list, size_t count, const char* diff_text) {
    if (!list || count == 0u || !diff_text || !diff_text[0])
        return;

    const char*         p                    = diff_text;
    BredBagitStrBuf     hdr_buf              = {};
    char                old_p[BRED_PATH_CAP] = {};
    char                new_p[BRED_PATH_CAP] = {};
    bool                in_block             = false;
    bool                in_hdr               = false;
    bool                is_bin               = false;
    BredBagitFileEntry* cur_fe               = nullptr;
    BredBagitHunk*      cur_hk               = nullptr;
    size_t              cur_old              = 0u;
    size_t              cur_new              = 0u;

    while (*p) {
        const char* nl   = strchr(p, '\n');
        size_t      llen = nl ? (size_t)(nl - p) : strlen(p);
        size_t      tlen = llen;
        if (tlen > 0u && p[tlen - 1u] == '\r')
            tlen--;

        if (tlen >= 11u && strncmp(p, "diff --git ", 11) == 0) {
            if (in_block && cur_fe && !cur_fe->diff_header && hdr_buf.data) {
                cur_fe->diff_header = bred_bagit_strdup_n(hdr_buf.data, hdr_buf.len);
                cur_fe->is_binary   = is_bin;
            }
            hdr_buf.len = 0u;
            if (hdr_buf.data)
                hdr_buf.data[0] = '\0';
            old_p[0] = '\0';
            new_p[0] = '\0';
            in_block = true;
            in_hdr   = true;
            is_bin   = false;
            cur_fe   = nullptr;
            cur_hk   = nullptr;

            bred_bagit_strbuf_append_n(&hdr_buf, p, tlen);
            bred_bagit_strbuf_append_n(&hdr_buf, "\n", 1u);

            /* Fallback parse of "diff --git a/X b/Y". */
            if (tlen > 13u && strncmp(p + 11, "a/", 2) == 0) {
                const char* sep = strstr(p + 13, " b/");
                if (sep && sep < p + tlen) {
                    size_t ol   = (size_t)(sep - (p + 13));
                    size_t nl_p = (size_t)((p + tlen) - (sep + 3));
                    if (ol < sizeof(old_p)) {
                        memcpy(old_p, p + 13, ol);
                        old_p[ol] = '\0';
                    }
                    if (nl_p < sizeof(new_p)) {
                        memcpy(new_p, sep + 3, nl_p);
                        new_p[nl_p] = '\0';
                    }
                }
            }
        } else if (in_block && in_hdr) {
            if (tlen >= 3u && strncmp(p, "@@ ", 3) == 0) {
                in_hdr = false;
                cur_fe = bred_bagit_find_file_entry(list, count, new_p, old_p);
                if (cur_fe && !cur_fe->diff_header && hdr_buf.data) {
                    cur_fe->diff_header = bred_bagit_strdup_n(hdr_buf.data, hdr_buf.len);
                    cur_fe->is_binary   = is_bin;
                }
                if (cur_fe) {
                    cur_hk = bred_bagit_push_hunk(cur_fe);
                    if (cur_hk) {
                        size_t hc = tlen < sizeof(cur_hk->header) - 1u ? tlen : sizeof(cur_hk->header) - 1u;
                        memcpy(cur_hk->header, p, hc);
                        cur_hk->header[hc] = '\0';
                        size_t os = 0u, oc = 0u, ns = 0u, nc = 0u;
                        if (bred_bagit_parse_hunk_header(cur_hk->header, &os, &oc, &ns, &nc)) {
                            cur_hk->old_start = os;
                            cur_hk->old_count = oc;
                            cur_hk->new_start = ns;
                            cur_hk->new_count = nc;
                            cur_old           = os;
                            cur_new           = ns;
                        }
                    }
                }
            } else {
                bred_bagit_strbuf_append_n(&hdr_buf, p, tlen);
                bred_bagit_strbuf_append_n(&hdr_buf, "\n", 1u);
                if (tlen > 6u && strncmp(p, "--- a/", 6) == 0) {
                    size_t l = tlen - 6u;
                    if (l < sizeof(old_p)) {
                        memcpy(old_p, p + 6, l);
                        old_p[l] = '\0';
                    }
                } else if (tlen > 6u && strncmp(p, "+++ b/", 6) == 0) {
                    size_t l = tlen - 6u;
                    if (l < sizeof(new_p)) {
                        memcpy(new_p, p + 6, l);
                        new_p[l] = '\0';
                    }
                } else if (tlen >= 13u && strncmp(p, "Binary files ", 13) == 0) {
                    is_bin = true;
                }
            }
        } else if (in_block) {
            if (tlen >= 3u && strncmp(p, "@@ ", 3) == 0) {
                if (!cur_fe)
                    cur_fe = bred_bagit_find_file_entry(list, count, new_p, old_p);
                if (cur_fe) {
                    cur_hk = bred_bagit_push_hunk(cur_fe);
                    if (cur_hk) {
                        size_t hc = tlen < sizeof(cur_hk->header) - 1u ? tlen : sizeof(cur_hk->header) - 1u;
                        memcpy(cur_hk->header, p, hc);
                        cur_hk->header[hc] = '\0';
                        size_t os = 0u, oc = 0u, ns = 0u, nc = 0u;
                        if (bred_bagit_parse_hunk_header(cur_hk->header, &os, &oc, &ns, &nc)) {
                            cur_hk->old_start = os;
                            cur_hk->old_count = oc;
                            cur_hk->new_start = ns;
                            cur_hk->new_count = nc;
                            cur_old           = os;
                            cur_new           = ns;
                        }
                    }
                }
            } else if (cur_hk && tlen > 0u) {
                char                  ch   = p[0];
                BredBagitDiffLineKind kind = BRED_BAGIT_DIFF_CTX;
                size_t                ol = 0u, nw = 0u;
                if (ch == '+') {
                    kind = BRED_BAGIT_DIFF_ADD;
                    nw   = cur_new++;
                } else if (ch == '-') {
                    kind = BRED_BAGIT_DIFF_DEL;
                    ol   = cur_old++;
                } else if (ch == ' ') {
                    kind = BRED_BAGIT_DIFF_CTX;
                    ol   = cur_old++;
                    nw   = cur_new++;
                } else if (ch == '\\') {
                    kind = BRED_BAGIT_DIFF_NO_NL;
                }
                bred_bagit_push_diff_line(cur_hk, kind, ol, nw, p, tlen);
            }
        }

        if (!nl)
            break;
        p = nl + 1;
    }

    if (in_block && !cur_fe) {
        cur_fe = bred_bagit_find_file_entry(list, count, new_p, old_p);
    }
    if (in_block && cur_fe && !cur_fe->diff_header && hdr_buf.data) {
        cur_fe->diff_header = bred_bagit_strdup_n(hdr_buf.data, hdr_buf.len);
        cur_fe->is_binary   = is_bin;
    }
    bred_bagit_strbuf_free(&hdr_buf);
}

static void bred_bagit_parse_status_porcelain(BredBagitState* bg, const char* text) {
    if (!bg || !text)
        return;
    const char* p = text;
    while (*p) {
        const char* nl   = strchr(p, '\n');
        size_t      llen = nl ? (size_t)(nl - p) : strlen(p);
        if (llen > 0u && p[llen - 1u] == '\r')
            llen--;
        char* line = bred_bagit_strdup_n(p, llen);
        if (line) {
            if (strncmp(line, "# branch.oid ", 13) == 0) {
                const char* v = line + 13;
                if (strcmp(v, "(initial)") == 0) {
                    bg->unborn      = true;
                    bg->head_oid[0] = '\0';
                } else {
                    bred_bagit_copy(bg->head_oid, sizeof(bg->head_oid), v);
                }
            } else if (strncmp(line, "# branch.head ", 14) == 0) {
                const char* v = line + 14;
                if (strcmp(v, "(detached)") == 0) {
                    bg->detached = true;
                    bred_bagit_copy(bg->head_branch, sizeof(bg->head_branch), "(detached)");
                } else {
                    bred_bagit_copy(bg->head_branch, sizeof(bg->head_branch), v);
                }
            } else if (strncmp(line, "# branch.upstream ", 18) == 0) {
                bred_bagit_copy(bg->upstream_name, sizeof(bg->upstream_name), line + 18);
            } else if (strncmp(line, "# branch.ab ", 12) == 0) {
                int a = 0, b = 0;
                if (sscanf(line + 12, "+%d -%d", &a, &b) == 2) {
                    bg->ahead  = a;
                    bg->behind = b;
                }
            } else if (strncmp(line, "? ", 2) == 0) {
                bred_bagit_push_file(&bg->untracked, &bg->untracked_count, &bg->untracked_cap, line + 2, "untracked");
            } else if (strncmp(line, "1 ", 2) == 0 && strlen(line) >= 5u) {
                char        x   = line[2];
                char        y   = line[3];
                const char* cur = line + 2;
                for (int field = 0; field < 7 && cur; ++field) {
                    cur = strchr(cur, ' ');
                    if (cur)
                        cur++;
                }
                if (cur && cur[0]) {
                    if (x != '.') {
                        bred_bagit_push_file(
                            &bg->staged, &bg->staged_count, &bg->staged_cap, cur, bred_bagit_xy_label(x));
                    }
                    if (y != '.') {
                        bred_bagit_push_file(
                            &bg->unstaged, &bg->unstaged_count, &bg->unstaged_cap, cur, bred_bagit_xy_label(y));
                    }
                }
            } else if (strncmp(line, "2 ", 2) == 0 && strlen(line) >= 5u) {
                char        x   = line[2];
                char        y   = line[3];
                const char* cur = line + 2;
                for (int field = 0; field < 8 && cur; ++field) {
                    cur = strchr(cur, ' ');
                    if (cur)
                        cur++;
                }
                if (cur && cur[0]) {
                    char* tab = strchr((char*)cur, '\t');
                    if (tab)
                        *tab++ = '\0';
                    if (x != '.') {
                        BredBagitFileEntry* fe = bred_bagit_push_file(
                            &bg->staged, &bg->staged_count, &bg->staged_cap, cur, bred_bagit_xy_label(x));
                        if (fe && tab)
                            bred_bagit_copy(fe->orig_path, sizeof(fe->orig_path), tab);
                    }
                    if (y != '.') {
                        bred_bagit_push_file(
                            &bg->unstaged, &bg->unstaged_count, &bg->unstaged_cap, cur, bred_bagit_xy_label(y));
                    }
                }
            } else if (strncmp(line, "u ", 2) == 0 && strlen(line) >= 5u) {
                const char* cur = line + 2;
                for (int field = 0; field < 9 && cur; ++field) {
                    cur = strchr(cur, ' ');
                    if (cur)
                        cur++;
                }
                if (cur && cur[0]) {
                    bred_bagit_push_file(&bg->unstaged, &bg->unstaged_count, &bg->unstaged_cap, cur, "unmerged");
                }
            }
            free(line);
        }
        if (!nl)
            break;
        p = nl + 1;
    }
}

static void bred_bagit_fetch_ref_summary(
    BredEditor* ed, const char* ref, char* out_oid, size_t oid_cap, char* out_subj, size_t subj_cap) {
    if (out_oid && oid_cap > 0u)
        out_oid[0] = '\0';
    if (out_subj && subj_cap > 0u)
        out_subj[0] = '\0';
    if (!ref || !ref[0])
        return;
    const char*     argv[] = {"git", "log", "-1", "--format=%h%x1f%s", ref};
    BredBagitStrBuf so     = {};
    int             code   = -1;
    if (bred_bagit_run_sync_pub(ed, argv, 5u, nullptr, 0u, &so, nullptr, &code, false) && so.data) {
        bred_bagit_trim_trailing_ws(so.data);
        char* sep = strchr(so.data, '\x1f');
        if (sep) {
            *sep++ = '\0';
            if (out_oid)
                bred_bagit_copy(out_oid, oid_cap, so.data);
            if (out_subj)
                bred_bagit_copy(out_subj, subj_cap, sep);
        }
    }
    bred_bagit_strbuf_free(&so);
}

static bool bred_bagit_path_exists(const char* path) {
    struct stat st = {};
    return path && path[0] && stat(path, &st) == 0;
}

static void bred_bagit_detect_op_state(BredEditor* ed, BredBagitState* bg) {
    bg->in_rebase      = false;
    bg->in_merge       = false;
    bg->in_cherry_pick = false;
    bg->state_label[0] = '\0';

    const char*     argv[] = {"git", "rev-parse", "--git-dir"};
    BredBagitStrBuf so     = {};
    int             code   = -1;
    if (!bred_bagit_run_sync_pub(ed, argv, 3u, nullptr, 0u, &so, nullptr, &code, false) || !so.data) {
        bred_bagit_strbuf_free(&so);
        return;
    }
    bred_bagit_trim_trailing_ws(so.data);
    char git_dir[BRED_PATH_CAP] = {};
    if (so.data[0] == '/')
        bred_bagit_copy(git_dir, sizeof(git_dir), so.data);
    else
        snprintf(git_dir, sizeof(git_dir), "%.250s/%.250s", bg->repo_root, so.data);
    bred_bagit_strbuf_free(&so);

    char probe[BRED_PATH_CAP + 32u];
    snprintf(probe, sizeof(probe), "%.500s/rebase-merge", git_dir);
    if (bred_bagit_path_exists(probe)) {
        bg->in_rebase = true;
        bred_bagit_copy(bg->state_label, sizeof(bg->state_label), "Rebasing (r c continue / r a abort / r s skip)");
        return;
    }
    snprintf(probe, sizeof(probe), "%.500s/rebase-apply", git_dir);
    if (bred_bagit_path_exists(probe)) {
        bg->in_rebase = true;
        bred_bagit_copy(bg->state_label, sizeof(bg->state_label), "Rebasing (r c continue / r a abort / r s skip)");
        return;
    }
    snprintf(probe, sizeof(probe), "%.500s/MERGE_HEAD", git_dir);
    if (bred_bagit_path_exists(probe)) {
        bg->in_merge = true;
        bred_bagit_copy(bg->state_label, sizeof(bg->state_label), "Merging (m c continue / m a abort)");
        return;
    }
    snprintf(probe, sizeof(probe), "%.500s/CHERRY_PICK_HEAD", git_dir);
    if (bred_bagit_path_exists(probe)) {
        bg->in_cherry_pick = true;
        bred_bagit_copy(bg->state_label, sizeof(bg->state_label), "Cherry-picking (A c continue / A a abort)");
        return;
    }
}

/* ── Fold State Preservation ────────────────────────────────────────────────── */

typedef struct {
    BredBagitSectionKind sec;
    char                 path[BRED_PATH_CAP];
    bool                 has_hunk;
    size_t               hunk_idx;
    bool                 folded;
} BredBagitFoldSnap;

static void bred_bagit_save_folds(const BredBagitState* bg, BredBagitFoldSnap** out_snaps, size_t* out_count) {
    *out_snaps                   = nullptr;
    *out_count                   = 0u;
    size_t               cap     = 0u;
    BredBagitSectionKind secs[3] = {BRED_BAGIT_SEC_UNTRACKED, BRED_BAGIT_SEC_UNSTAGED, BRED_BAGIT_SEC_STAGED};
    for (int s = 0; s < 3; ++s) {
        size_t                    fc    = 0u;
        const BredBagitFileEntry* files = bred_bagit_section_files(bg, secs[s], &fc);
        for (size_t i = 0u; i < fc; ++i) {
            if (*out_count >= cap) {
                size_t             next  = cap ? cap * 2u : 32u;
                BredBagitFoldSnap* grown = realloc(*out_snaps, next * sizeof(BredBagitFoldSnap));
                if (!grown)
                    return;
                *out_snaps = grown;
                cap        = next;
            }
            BredBagitFoldSnap* sn = &(*out_snaps)[(*out_count)++];
            memset(sn, 0, sizeof(*sn));
            sn->sec      = secs[s];
            sn->folded   = files[i].folded;
            sn->has_hunk = false;
            bred_bagit_copy(sn->path, sizeof(sn->path), files[i].path);
            for (size_t h = 0u; h < files[i].hunk_count; ++h) {
                if (*out_count >= cap) {
                    size_t             next  = cap ? cap * 2u : 32u;
                    BredBagitFoldSnap* grown = realloc(*out_snaps, next * sizeof(BredBagitFoldSnap));
                    if (!grown)
                        return;
                    *out_snaps = grown;
                    cap        = next;
                }
                BredBagitFoldSnap* hsn = &(*out_snaps)[(*out_count)++];
                memset(hsn, 0, sizeof(*hsn));
                hsn->sec      = secs[s];
                hsn->folded   = files[i].hunks[h].folded;
                hsn->has_hunk = true;
                hsn->hunk_idx = h;
                bred_bagit_copy(hsn->path, sizeof(hsn->path), files[i].path);
            }
        }
    }
}

static void bred_bagit_apply_folds(BredBagitState* bg, const BredBagitFoldSnap* snaps, size_t snap_count) {
    bool                 def_file = (bg->visibility_level <= 2);
    bool                 def_hunk = (bg->visibility_level <= 3);
    BredBagitSectionKind secs[3]  = {BRED_BAGIT_SEC_UNTRACKED, BRED_BAGIT_SEC_UNSTAGED, BRED_BAGIT_SEC_STAGED};
    for (int s = 0; s < 3; ++s) {
        BredBagitFileEntry* files = nullptr;
        size_t              fc    = 0u;
        if (secs[s] == BRED_BAGIT_SEC_UNTRACKED) {
            files = bg->untracked;
            fc    = bg->untracked_count;
        } else if (secs[s] == BRED_BAGIT_SEC_UNSTAGED) {
            files = bg->unstaged;
            fc    = bg->unstaged_count;
        } else {
            files = bg->staged;
            fc    = bg->staged_count;
        }
        for (size_t i = 0u; i < fc; ++i) {
            files[i].folded = def_file;
            for (size_t k = 0u; k < snap_count; ++k) {
                if (!snaps[k].has_hunk && snaps[k].sec == secs[s] && strcmp(snaps[k].path, files[i].path) == 0) {
                    files[i].folded = snaps[k].folded;
                    break;
                }
            }
            for (size_t h = 0u; h < files[i].hunk_count; ++h) {
                files[i].hunks[h].folded = def_hunk;
                for (size_t k = 0u; k < snap_count; ++k) {
                    if (snaps[k].has_hunk && snaps[k].sec == secs[s] && snaps[k].hunk_idx == h &&
                        strcmp(snaps[k].path, files[i].path) == 0) {
                        files[i].hunks[h].folded = snaps[k].folded;
                        break;
                    }
                }
            }
        }
    }
}

/* ── Refresh & Entry Points ─────────────────────────────────────────────────── */

bool bred_bagit_refresh(BredEditor* ed) {
    if (!ed)
        return false;
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || !bg->repo_root[0])
        return false;

    BredBagitFoldSnap* snaps      = nullptr;
    size_t             snap_count = 0u;
    bred_bagit_save_folds(bg, &snaps, &snap_count);

    bred_bagit_clear_entries(bg);
    bg->head_branch[0]      = '\0';
    bg->head_oid[0]         = '\0';
    bg->head_subject[0]     = '\0';
    bg->detached            = false;
    bg->unborn              = false;
    bg->upstream_name[0]    = '\0';
    bg->upstream_oid[0]     = '\0';
    bg->upstream_subject[0] = '\0';
    bg->ahead               = 0;
    bg->behind              = 0;
    bg->push_remote[0]      = '\0';
    bg->push_oid[0]         = '\0';
    bg->push_subject[0]     = '\0';

    /* 1. Status porcelain v2 */
    const char*     st_argv[] = {"git", "-c", "core.quotepath=false", "status", "--porcelain=v2", "--branch", "-uall"};
    BredBagitStrBuf st_out    = {};
    int             code      = -1;
    if (bred_bagit_run_sync_pub(ed, st_argv, 7u, nullptr, 0u, &st_out, nullptr, &code, false) && st_out.data) {
        bred_bagit_parse_status_porcelain(bg, st_out.data);
    }
    bred_bagit_strbuf_free(&st_out);

    /* 2. Head / upstream / push summaries */
    if (!bg->unborn) {
        char oid[64] = {};
        bred_bagit_fetch_ref_summary(ed, "HEAD", oid, sizeof(oid), bg->head_subject, sizeof(bg->head_subject));
        if (!bg->head_oid[0])
            bred_bagit_copy(bg->head_oid, sizeof(bg->head_oid), oid);
        if (bg->upstream_name[0]) {
            bred_bagit_fetch_ref_summary(ed,
                                         "@{upstream}",
                                         bg->upstream_oid,
                                         sizeof(bg->upstream_oid),
                                         bg->upstream_subject,
                                         sizeof(bg->upstream_subject));
        }
        const char*     pr_argv[] = {"git", "rev-parse", "--abbrev-ref", "@{push}"};
        BredBagitStrBuf pr_out    = {};
        if (bred_bagit_run_sync_pub(ed, pr_argv, 4u, nullptr, 0u, &pr_out, nullptr, &code, false) && pr_out.data) {
            bred_bagit_trim_trailing_ws(pr_out.data);
            bred_bagit_copy(bg->push_remote, sizeof(bg->push_remote), pr_out.data);
            if (bg->push_remote[0]) {
                bred_bagit_fetch_ref_summary(
                    ed, "@{push}", bg->push_oid, sizeof(bg->push_oid), bg->push_subject, sizeof(bg->push_subject));
            }
        }
        bred_bagit_strbuf_free(&pr_out);
    }

    /* 3. Rebase / merge / cherry-pick state */
    bred_bagit_detect_op_state(ed, bg);

    /* 4. Diffs */
    if (bg->unstaged_count > 0u) {
        const char*     d_argv[] = {"git", "-c", "core.quotepath=false", "diff", "--no-color", "--no-ext-diff"};
        BredBagitStrBuf d_out    = {};
        if (bred_bagit_run_sync_pub(ed, d_argv, 6u, nullptr, 0u, &d_out, nullptr, &code, false) && d_out.data) {
            bred_bagit_attach_diff(bg->unstaged, bg->unstaged_count, d_out.data);
        }
        bred_bagit_strbuf_free(&d_out);
    }
    if (bg->staged_count > 0u) {
        const char* s_argv[] = {
            "git", "-c", "core.quotepath=false", "diff", "--cached", "--no-color", "--no-ext-diff"};
        BredBagitStrBuf s_out = {};
        if (bred_bagit_run_sync_pub(ed, s_argv, 7u, nullptr, 0u, &s_out, nullptr, &code, false) && s_out.data) {
            bred_bagit_attach_diff(bg->staged, bg->staged_count, s_out.data);
        }
        bred_bagit_strbuf_free(&s_out);
    }

    /* 5. Stashes */
    {
        const char*     z_argv[] = {"git", "stash", "list", "--format=%gd%x1f%gs"};
        BredBagitStrBuf z_out    = {};
        if (bred_bagit_run_sync_pub(ed, z_argv, 4u, nullptr, 0u, &z_out, nullptr, &code, false) && z_out.data) {
            const char* p = z_out.data;
            while (*p) {
                const char* nl   = strchr(p, '\n');
                size_t      llen = nl ? (size_t)(nl - p) : strlen(p);
                if (llen > 0u && p[llen - 1u] == '\r')
                    llen--;
                if (llen > 0u) {
                    char* ln = bred_bagit_strdup_n(p, llen);
                    if (ln) {
                        char* sep = strchr(ln, '\x1f');
                        if (sep)
                            *sep++ = '\0';
                        if (bg->stash_count >= bg->stash_cap) {
                            size_t          next  = bg->stash_cap ? bg->stash_cap * 2u : 8u;
                            BredBagitStash* grown = realloc(bg->stashes, next * sizeof(BredBagitStash));
                            if (grown) {
                                bg->stashes   = grown;
                                bg->stash_cap = next;
                            }
                        }
                        if (bg->stash_count < bg->stash_cap) {
                            BredBagitStash* st = &bg->stashes[bg->stash_count++];
                            memset(st, 0, sizeof(*st));
                            bred_bagit_copy(st->ref, sizeof(st->ref), ln);
                            bred_bagit_copy(st->message, sizeof(st->message), sep ? sep : "");
                        }
                        free(ln);
                    }
                }
                if (!nl)
                    break;
                p = nl + 1;
            }
        }
        bred_bagit_strbuf_free(&z_out);
    }

    /* 6. Recent commits */
    if (!bg->unborn) {
        const char*     l_argv[] = {"git", "log", "-n", "15", "--format=%h%x1f%H%x1f%D%x1f%s%x1f%an%x1f%ar"};
        BredBagitStrBuf l_out    = {};
        if (bred_bagit_run_sync_pub(ed, l_argv, 5u, nullptr, 0u, &l_out, nullptr, &code, false) && l_out.data) {
            const char* p = l_out.data;
            while (*p) {
                const char* nl   = strchr(p, '\n');
                size_t      llen = nl ? (size_t)(nl - p) : strlen(p);
                if (llen > 0u && p[llen - 1u] == '\r')
                    llen--;
                if (llen > 0u) {
                    char* ln = bred_bagit_strdup_n(p, llen);
                    if (ln) {
                        char* parts[6] = {};
                        parts[0]       = ln;
                        int np         = 1;
                        for (char* q = ln; *q && np < 6; ++q) {
                            if (*q == '\x1f') {
                                *q          = '\0';
                                parts[np++] = q + 1;
                            }
                        }
                        if (bg->recent_count >= bg->recent_cap) {
                            size_t           next  = bg->recent_cap ? bg->recent_cap * 2u : 16u;
                            BredBagitCommit* grown = realloc(bg->recent, next * sizeof(BredBagitCommit));
                            if (grown) {
                                bg->recent     = grown;
                                bg->recent_cap = next;
                            }
                        }
                        if (bg->recent_count < bg->recent_cap) {
                            BredBagitCommit* cm = &bg->recent[bg->recent_count++];
                            memset(cm, 0, sizeof(*cm));
                            bred_bagit_copy(cm->short_hash, sizeof(cm->short_hash), parts[0]);
                            bred_bagit_copy(cm->full_hash, sizeof(cm->full_hash), parts[1]);
                            bred_bagit_copy(cm->refs, sizeof(cm->refs), parts[2]);
                            bred_bagit_copy(cm->subject, sizeof(cm->subject), parts[3]);
                            bred_bagit_copy(cm->author, sizeof(cm->author), parts[4]);
                            bred_bagit_copy(cm->date, sizeof(cm->date), parts[5]);
                        }
                        free(ln);
                    }
                }
                if (!nl)
                    break;
                p = nl + 1;
            }
        }
        bred_bagit_strbuf_free(&l_out);
    }

    bred_bagit_apply_folds(bg, snaps, snap_count);
    free(snaps);

    return bred_bagit_rebuild_status_buffer(ed);
}

bool bred_bagit_status(BredEditor* ed, const char* dir_override) {
    if (!ed)
        return false;
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg)
        return false;

    char start_dir[BRED_PATH_CAP] = {};
    if (dir_override && dir_override[0]) {
        bred_bagit_copy(start_dir, sizeof(start_dir), dir_override);
    } else if (!bred_project_detect_root(ed, start_dir, sizeof(start_dir)) || !start_dir[0]) {
        bred_bagit_copy(start_dir, sizeof(start_dir), ".");
    }

    const char*     rv_argv[] = {"git", "rev-parse", "--show-toplevel"};
    BredBagitStrBuf rv_out    = {};
    int             code      = -1;
    bool ok = bred_bagit_run_sync_in_dir(ed, start_dir, rv_argv, 3u, nullptr, 0u, &rv_out, nullptr, &code, false);
    if (!ok || !rv_out.data || !rv_out.data[0]) {
        bred_bagit_strbuf_free(&rv_out);
        snprintf(ed->echo, sizeof(ed->echo), "Not inside a Git repository: %.180s", start_dir);
        ed->bell_triggered = true;
        return false;
    }
    bred_bagit_trim_trailing_ws(rv_out.data);
    bool changed_repo = (strcmp(bg->repo_root, rv_out.data) != 0);
    bred_bagit_copy(bg->repo_root, sizeof(bg->repo_root), rv_out.data);
    bred_bagit_strbuf_free(&rv_out);

    if (changed_repo) {
        memset(bg->sec_folded, 0, sizeof(bg->sec_folded));
        bg->visibility_level = 2;
    }
    bg->popup                = BRED_BAGIT_POPUP_NONE;
    bg->popup_waiting_switch = false;

    BredPane* ap = bred_editor_active_pane(ed);
    if (ap && ap->buffer_idx < ed->buffer_count && ed->buffers[ap->buffer_idx].kind != BRED_BUF_BAGIT &&
        ed->buffers[ap->buffer_idx].kind != BRED_BUF_BAGIT_COMMIT &&
        ed->buffers[ap->buffer_idx].kind != BRED_BUF_BAGIT_VIEW) {
        bg->status_prev_buf_idx = ap->buffer_idx;
    }

    size_t idx = bred_editor_find_or_create_buffer(ed, "*bagit*");
    if (idx == BRED_INVALID_IDX)
        return false;
    ed->buffers[idx].kind      = BRED_BUF_BAGIT;
    ed->buffers[idx].read_only = true;
    ed->buffers[idx].mode      = BRED_MODE_FUNDAMENTAL;
    bred_editor_switch_to_buffer_idx(ed, idx);

    bool ok_ref = bred_bagit_refresh(ed);
    if (ok_ref) {
        snprintf(ed->echo,
                 sizeof(ed->echo),
                 "Bagit: %.160s (%.64s)",
                 bg->repo_root,
                 bg->head_branch[0] ? bg->head_branch : "HEAD");
    }
    return ok_ref;
}

/* ── View Buffers (*bagit-process*, *bagit-log*, *bagit-diff*) ──────────────── */

bool bred_bagit_exec_view_cmd(
    BredEditor* ed, const char* buf_name, const char* const* argv, size_t argc, const char* title) {
    if (!ed || !buf_name || !argv || argc == 0u)
        return false;
    BredBagitStrBuf so   = {};
    BredBagitStrBuf se   = {};
    int             code = -1;
    bool            ok   = bred_bagit_run_sync_pub(ed, argv, argc, nullptr, 0u, &so, &se, &code, false);

    size_t idx = bred_editor_find_or_create_buffer(ed, buf_name);
    if (idx == BRED_INVALID_IDX) {
        bred_bagit_strbuf_free(&so);
        bred_bagit_strbuf_free(&se);
        return false;
    }
    BredBuffer* buf = &ed->buffers[idx];
    buf->kind       = BRED_BUF_BAGIT_VIEW;
    buf->read_only  = true;
    buf->mode       = BRED_MODE_FUNDAMENTAL;

    BredBagitStrBuf view = {};
    if (title && title[0]) {
        bred_bagit_strbuf_append_cstr(&view, title);
        bred_bagit_strbuf_append_cstr(&view, "\n\n");
    }
    if (so.data && so.len > 0u) {
        bred_bagit_strbuf_append_n(&view, so.data, so.len);
    } else if (!ok && se.data && se.len > 0u) {
        bred_bagit_strbuf_append_n(&view, se.data, se.len);
    } else {
        bred_bagit_strbuf_append_cstr(&view, "(no output)\n");
    }
    bred_buffer_set_text(buf, view.data ? view.data : "");
    bred_buffer_move_bob(buf);
    buf->dirty          = false;
    buf->saved_revision = buf->revision;

    bred_bagit_strbuf_free(&view);
    bred_bagit_strbuf_free(&so);
    bred_bagit_strbuf_free(&se);

    bred_editor_switch_to_buffer_idx(ed, idx);
    return ok;
}

bool bred_bagit_open_process_log(BredEditor* ed) {
    if (!ed)
        return false;
    size_t idx = bred_editor_find_or_create_buffer(ed, "*bagit-process*");
    if (idx == BRED_INVALID_IDX)
        return false;
    BredBuffer* buf = &ed->buffers[idx];
    buf->kind       = BRED_BUF_BAGIT_VIEW;
    buf->read_only  = true;
    buf->mode       = BRED_MODE_FUNDAMENTAL;
    if (buf->line_count == 1u && buf->lines[0].len == 0u) {
        bred_buffer_set_text(buf, "; *bagit-process* — git command log\n");
        buf->dirty          = false;
        buf->saved_revision = buf->revision;
    }
    bred_editor_switch_to_buffer_idx(ed, idx);
    return true;
}

bool bred_bagit_show_log(BredEditor* ed, bool all_branches, bool oneline) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || !bg->repo_root[0])
        return false;
    const char* argv[12];
    size_t      argc = 0u;
    argv[argc++]     = "git";
    argv[argc++]     = "log";
    argv[argc++]     = "-n";
    argv[argc++]     = "100";
    if (all_branches)
        argv[argc++] = "--all";
    if (bg->flag_log_graph)
        argv[argc++] = "--graph";
    if (bg->flag_log_decorate)
        argv[argc++] = "--decorate";
    if (oneline)
        argv[argc++] = "--oneline";
    else
        argv[argc++] = "--format=%h %ad %an %d %s";
    argv[argc++] = "--date=short";
    if (bg->flag_log_stat && !oneline)
        argv[argc++] = "--stat";
    return bred_bagit_exec_view_cmd(ed,
                                    "*bagit-log*",
                                    argv,
                                    argc,
                                    all_branches ? "Bagit Log (--all) — RET show commit, q close"
                                                 : "Bagit Log (HEAD) — RET show commit, q close");
}

bool bred_bagit_show_diff(BredEditor* ed, const char* mode_or_range) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || !bg->repo_root[0])
        return false;
    const char* argv[10];
    size_t      argc = 0u;
    argv[argc++]     = "git";
    argv[argc++]     = "-c";
    argv[argc++]     = "core.quotepath=false";
    argv[argc++]     = "diff";
    argv[argc++]     = "--no-color";
    argv[argc++]     = "--no-ext-diff";
    if (bg->flag_diff_ignore_ws)
        argv[argc++] = "-w";
    if (bg->flag_diff_stat)
        argv[argc++] = "--stat";

    char title[192];
    if (!mode_or_range || strcmp(mode_or_range, "unstaged") == 0) {
        snprintf(title, sizeof(title), "Bagit Diff (unstaged) — RET visit, q close");
    } else if (strcmp(mode_or_range, "staged") == 0) {
        argv[argc++] = "--cached";
        snprintf(title, sizeof(title), "Bagit Diff (staged) — RET visit, q close");
    } else if (strcmp(mode_or_range, "head") == 0) {
        argv[argc++] = "HEAD";
        snprintf(title, sizeof(title), "Bagit Diff (working tree vs HEAD) — RET visit, q close");
    } else {
        argv[argc++] = mode_or_range;
        snprintf(title, sizeof(title), "Bagit Diff (%.120s) — RET visit, q close", mode_or_range);
    }
    return bred_bagit_exec_view_cmd(ed, "*bagit-diff*", argv, argc, title);
}

bool bred_bagit_show_commit(BredEditor* ed, const char* ref) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || !bg->repo_root[0] || !ref || !ref[0])
        return false;
    const char* argv[] = {"git", "-c", "core.quotepath=false", "show", "--no-color", "--stat", "--patch", ref};
    char        title[192];
    snprintf(title, sizeof(title), "Bagit Commit %.120s — RET visit, q close", ref);
    return bred_bagit_exec_view_cmd(ed, "*bagit-diff*", argv, 8u, title);
}

/* ── Patch Builder for Exact Hunk & Region Stage / Unstage / Discard ────────── */

static bool bred_bagit_build_patch(const BredBagitFileEntry* fe,
                                   const BredBagitHunk*      hk,
                                   bool                      reverse,
                                   bool                      has_region,
                                   size_t                    sel_start,
                                   size_t                    sel_end,
                                   BredBagitStrBuf*          out_patch) {
    if (!fe || !fe->diff_header || !hk || !out_patch)
        return false;
    if (!has_region) {
        bred_bagit_strbuf_append_cstr(out_patch, fe->diff_header);
        bred_bagit_strbuf_append_cstr(out_patch, hk->header);
        bred_bagit_strbuf_append_n(out_patch, "\n", 1u);
        for (size_t i = 0u; i < hk->line_count; ++i) {
            bred_bagit_strbuf_append_cstr(out_patch, hk->lines[i].raw);
            bred_bagit_strbuf_append_n(out_patch, "\n", 1u);
        }
        return hk->line_count > 0u;
    }

    BredBagitStrBuf body         = {};
    size_t          old_cnt      = 0u;
    size_t          new_cnt      = 0u;
    bool            any_change   = false;
    bool            prev_emitted = false;

    for (size_t i = 0u; i < hk->line_count; ++i) {
        const BredBagitDiffLine* dl     = &hk->lines[i];
        bool                     in_sel = (i >= sel_start && i <= sel_end);
        if (dl->kind == BRED_BAGIT_DIFF_CTX) {
            bred_bagit_strbuf_append_cstr(&body, dl->raw);
            bred_bagit_strbuf_append_n(&body, "\n", 1u);
            old_cnt++;
            new_cnt++;
            prev_emitted = true;
        } else if (dl->kind == BRED_BAGIT_DIFF_NO_NL) {
            if (prev_emitted) {
                bred_bagit_strbuf_append_cstr(&body, dl->raw);
                bred_bagit_strbuf_append_n(&body, "\n", 1u);
            }
        } else if (!reverse) {
            /* Forward staging: unselected '+' dropped, unselected '-' becomes context. */
            if (dl->kind == BRED_BAGIT_DIFF_ADD) {
                if (in_sel) {
                    bred_bagit_strbuf_append_cstr(&body, dl->raw);
                    bred_bagit_strbuf_append_n(&body, "\n", 1u);
                    new_cnt++;
                    any_change   = true;
                    prev_emitted = true;
                } else {
                    prev_emitted = false;
                }
            } else if (dl->kind == BRED_BAGIT_DIFF_DEL) {
                if (in_sel) {
                    bred_bagit_strbuf_append_cstr(&body, dl->raw);
                    bred_bagit_strbuf_append_n(&body, "\n", 1u);
                    old_cnt++;
                    any_change   = true;
                    prev_emitted = true;
                } else {
                    bred_bagit_strbuf_append_n(&body, " ", 1u);
                    bred_bagit_strbuf_append_cstr(&body, dl->raw[0] ? (dl->raw + 1) : "");
                    bred_bagit_strbuf_append_n(&body, "\n", 1u);
                    old_cnt++;
                    new_cnt++;
                    prev_emitted = true;
                }
            }
        } else {
            /* Reverse unstaging/discarding: unselected '-' dropped, unselected '+' becomes context. */
            if (dl->kind == BRED_BAGIT_DIFF_DEL) {
                if (in_sel) {
                    bred_bagit_strbuf_append_cstr(&body, dl->raw);
                    bred_bagit_strbuf_append_n(&body, "\n", 1u);
                    old_cnt++;
                    any_change   = true;
                    prev_emitted = true;
                } else {
                    prev_emitted = false;
                }
            } else if (dl->kind == BRED_BAGIT_DIFF_ADD) {
                if (in_sel) {
                    bred_bagit_strbuf_append_cstr(&body, dl->raw);
                    bred_bagit_strbuf_append_n(&body, "\n", 1u);
                    new_cnt++;
                    any_change   = true;
                    prev_emitted = true;
                } else {
                    bred_bagit_strbuf_append_n(&body, " ", 1u);
                    bred_bagit_strbuf_append_cstr(&body, dl->raw[0] ? (dl->raw + 1) : "");
                    bred_bagit_strbuf_append_n(&body, "\n", 1u);
                    old_cnt++;
                    new_cnt++;
                    prev_emitted = true;
                }
            }
        }
    }

    if (!any_change) {
        bred_bagit_strbuf_free(&body);
        return false;
    }

    size_t os = hk->old_start;
    size_t ns = hk->new_start;
    if (old_cnt == 0u)
        os = hk->old_start > 0u ? hk->old_start - 1u : 0u;
    if (new_cnt == 0u)
        ns = hk->new_start > 0u ? hk->new_start - 1u : 0u;

    bred_bagit_strbuf_append_cstr(out_patch, fe->diff_header);
    char hdr[128];
    int  hn = snprintf(hdr, sizeof(hdr), "@@ -%zu,%zu +%zu,%zu @@\n", os, old_cnt, ns, new_cnt);
    if (hn > 0)
        bred_bagit_strbuf_append_n(out_patch, hdr, (size_t)hn);
    if (body.data && body.len > 0u)
        bred_bagit_strbuf_append_n(out_patch, body.data, body.len);
    bred_bagit_strbuf_free(&body);
    return true;
}

static bool
bred_bagit_apply_patch(BredEditor* ed, const BredBagitStrBuf* patch, bool cached, bool reverse, bool zero) {
    const char* argv[8];
    size_t      argc = 0u;
    argv[argc++]     = "git";
    argv[argc++]     = "apply";
    if (cached)
        argv[argc++] = "--cached";
    if (reverse)
        argv[argc++] = "--reverse";
    if (zero)
        argv[argc++] = "--unidiff-zero";
    argv[argc++] = "-";
    int  code    = -1;
    bool ok      = bred_bagit_run_sync_pub(ed, argv, argc, patch->data, patch->len, nullptr, nullptr, &code, false);
    if (!ok) {
        snprintf(ed->echo, sizeof(ed->echo), "git apply failed (exit %d); press $ for process log", code);
        ed->bell_triggered = true;
    }
    return ok;
}

/* ── Stage / Unstage / Discard ──────────────────────────────────────────────── */

bool bred_bagit_stage_file(BredEditor* ed, BredBagitSectionKind sec, const char* path) {
    (void)sec;
    if (!ed || !path || !path[0])
        return false;
    char pcopy[BRED_PATH_CAP];
    bred_bagit_copy(pcopy, sizeof(pcopy), path);
    const char* argv[] = {"git", "add", "--", pcopy};
    int         code   = -1;
    bool        ok     = bred_bagit_run_sync_pub(ed, argv, 4u, nullptr, 0u, nullptr, nullptr, &code, false);
    if (ok) {
        (void)bred_bagit_refresh(ed);
        snprintf(ed->echo, sizeof(ed->echo), "Staged %.200s", pcopy);
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Failed to stage %.180s ($ log)", pcopy);
        ed->bell_triggered = true;
    }
    return ok;
}

bool bred_bagit_unstage_file(BredEditor* ed, const char* path) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || !path || !path[0])
        return false;
    char pcopy[BRED_PATH_CAP];
    bred_bagit_copy(pcopy, sizeof(pcopy), path);
    int  code = -1;
    bool ok   = false;
    if (bg->unborn) {
        const char* argv[] = {"git", "rm", "--cached", "--", pcopy};
        ok                 = bred_bagit_run_sync_pub(ed, argv, 5u, nullptr, 0u, nullptr, nullptr, &code, false);
    } else {
        const char* argv[] = {"git", "reset", "-q", "HEAD", "--", pcopy};
        ok                 = bred_bagit_run_sync_pub(ed, argv, 6u, nullptr, 0u, nullptr, nullptr, &code, false);
    }
    if (ok) {
        (void)bred_bagit_refresh(ed);
        snprintf(ed->echo, sizeof(ed->echo), "Unstaged %.200s", pcopy);
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Failed to unstage %.180s ($ log)", pcopy);
        ed->bell_triggered = true;
    }
    return ok;
}

bool bred_bagit_stage_all(BredEditor* ed) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || !bg->repo_root[0])
        return false;
    const char* argv[] = {"git", "add", "-A"};
    int         code   = -1;
    bool        ok     = bred_bagit_run_sync_pub(ed, argv, 3u, nullptr, 0u, nullptr, nullptr, &code, false);
    if (ok) {
        (void)bred_bagit_refresh(ed);
        snprintf(ed->echo, sizeof(ed->echo), "Staged all changes");
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Stage all failed ($ log)");
        ed->bell_triggered = true;
    }
    return ok;
}

bool bred_bagit_unstage_all(BredEditor* ed) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || !bg->repo_root[0])
        return false;
    int  code = -1;
    bool ok   = false;
    if (bg->unborn) {
        const char* argv[] = {"git", "rm", "-r", "--cached", "--", "."};
        ok                 = bred_bagit_run_sync_pub(ed, argv, 6u, nullptr, 0u, nullptr, nullptr, &code, false);
    } else {
        const char* argv[] = {"git", "reset", "-q", "HEAD"};
        ok                 = bred_bagit_run_sync_pub(ed, argv, 4u, nullptr, 0u, nullptr, nullptr, &code, false);
    }
    if (ok) {
        (void)bred_bagit_refresh(ed);
        snprintf(ed->echo, sizeof(ed->echo), "Unstaged all changes");
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Unstage all failed ($ log)");
        ed->bell_triggered = true;
    }
    return ok;
}

static void bred_bagit_region_diff_bounds(const BredBagitState* bg,
                                          BredBagitSectionKind  sec,
                                          size_t                item_idx,
                                          size_t                hunk_idx,
                                          size_t                l0,
                                          size_t                l1,
                                          size_t*               out_d0,
                                          size_t*               out_d1,
                                          bool*                 out_has) {
    *out_has = false;
    *out_d0  = 0u;
    *out_d1  = 0u;
    if (l1 < l0) {
        size_t t = l0;
        l0       = l1;
        l1       = t;
    }
    for (size_t i = l0; i <= l1 && i < bg->row_count; ++i) {
        const BredBagitRow* r = &bg->rows[i];
        if (r->kind == BRED_BAGIT_ROW_DIFF_LINE && r->section == sec && r->item_idx == item_idx &&
            r->hunk_idx == hunk_idx && (r->diff_kind == BRED_BAGIT_DIFF_ADD || r->diff_kind == BRED_BAGIT_DIFF_DEL)) {
            if (!*out_has) {
                *out_d0  = r->diff_idx;
                *out_d1  = r->diff_idx;
                *out_has = true;
            } else {
                if (r->diff_idx < *out_d0)
                    *out_d0 = r->diff_idx;
                if (r->diff_idx > *out_d1)
                    *out_d1 = r->diff_idx;
            }
        }
    }
}

bool bred_bagit_stage_row(BredEditor* ed, size_t line_idx, bool has_region, size_t l0, size_t l1) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || line_idx >= bg->row_count)
        return false;
    const BredBagitRow* r = &bg->rows[line_idx];
    if (r->kind == BRED_BAGIT_ROW_SECTION) {
        if (r->section == BRED_BAGIT_SEC_UNTRACKED) {
            for (size_t i = 0u; i < bg->untracked_count; ++i) {
                const char* argv[] = {"git", "add", "--", bg->untracked[i].path};
                int         code   = -1;
                (void)bred_bagit_run_sync_pub(ed, argv, 4u, nullptr, 0u, nullptr, nullptr, &code, false);
            }
            (void)bred_bagit_refresh(ed);
            snprintf(ed->echo, sizeof(ed->echo), "Staged untracked files");
            return true;
        }
        if (r->section == BRED_BAGIT_SEC_UNSTAGED) {
            const char* argv[] = {"git", "add", "-u"};
            int         code   = -1;
            bool        ok     = bred_bagit_run_sync_pub(ed, argv, 3u, nullptr, 0u, nullptr, nullptr, &code, false);
            if (ok) {
                (void)bred_bagit_refresh(ed);
                snprintf(ed->echo, sizeof(ed->echo), "Staged unstaged changes");
            }
            return ok;
        }
        return false;
    }
    if (r->section == BRED_BAGIT_SEC_UNTRACKED && r->kind == BRED_BAGIT_ROW_FILE &&
        r->item_idx < bg->untracked_count) {
        return bred_bagit_stage_file(ed, r->section, bg->untracked[r->item_idx].path);
    }
    if (r->section == BRED_BAGIT_SEC_UNSTAGED && r->item_idx < bg->unstaged_count) {
        const BredBagitFileEntry* fe = &bg->unstaged[r->item_idx];
        if (r->kind == BRED_BAGIT_ROW_FILE) {
            return bred_bagit_stage_file(ed, r->section, fe->path);
        }
        if ((r->kind == BRED_BAGIT_ROW_HUNK || r->kind == BRED_BAGIT_ROW_DIFF_LINE) && r->hunk_idx < fe->hunk_count) {
            const BredBagitHunk* hk = &fe->hunks[r->hunk_idx];
            size_t               d0 = 0u, d1 = 0u;
            bool                 use_reg = false;
            if (has_region) {
                bred_bagit_region_diff_bounds(bg, r->section, r->item_idx, r->hunk_idx, l0, l1, &d0, &d1, &use_reg);
            }
            BredBagitStrBuf patch = {};
            bool            built = bred_bagit_build_patch(fe, hk, false, use_reg, d0, d1, &patch);
            bool            ok    = false;
            if (built) {
                ok = bred_bagit_apply_patch(ed, &patch, true, false, use_reg);
            }
            bred_bagit_strbuf_free(&patch);
            if (ok) {
                char pcopy[BRED_PATH_CAP];
                bred_bagit_copy(pcopy, sizeof(pcopy), fe->path);
                (void)bred_bagit_refresh(ed);
                snprintf(
                    ed->echo, sizeof(ed->echo), use_reg ? "Staged region in %.180s" : "Staged hunk in %.180s", pcopy);
            }
            return ok;
        }
    }
    return false;
}

bool bred_bagit_unstage_row(BredEditor* ed, size_t line_idx, bool has_region, size_t l0, size_t l1) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || line_idx >= bg->row_count)
        return false;
    const BredBagitRow* r = &bg->rows[line_idx];
    if (r->kind == BRED_BAGIT_ROW_SECTION && r->section == BRED_BAGIT_SEC_STAGED) {
        return bred_bagit_unstage_all(ed);
    }
    if (r->section == BRED_BAGIT_SEC_STAGED && r->item_idx < bg->staged_count) {
        const BredBagitFileEntry* fe = &bg->staged[r->item_idx];
        if (r->kind == BRED_BAGIT_ROW_FILE) {
            return bred_bagit_unstage_file(ed, fe->path);
        }
        if ((r->kind == BRED_BAGIT_ROW_HUNK || r->kind == BRED_BAGIT_ROW_DIFF_LINE) && r->hunk_idx < fe->hunk_count) {
            const BredBagitHunk* hk = &fe->hunks[r->hunk_idx];
            size_t               d0 = 0u, d1 = 0u;
            bool                 use_reg = false;
            if (has_region) {
                bred_bagit_region_diff_bounds(bg, r->section, r->item_idx, r->hunk_idx, l0, l1, &d0, &d1, &use_reg);
            }
            BredBagitStrBuf patch = {};
            bool            built = bred_bagit_build_patch(fe, hk, true, use_reg, d0, d1, &patch);
            bool            ok    = false;
            if (built) {
                ok = bred_bagit_apply_patch(ed, &patch, true, true, use_reg);
            }
            bred_bagit_strbuf_free(&patch);
            if (ok) {
                char pcopy[BRED_PATH_CAP];
                bred_bagit_copy(pcopy, sizeof(pcopy), fe->path);
                (void)bred_bagit_refresh(ed);
                snprintf(ed->echo,
                         sizeof(ed->echo),
                         use_reg ? "Unstaged region in %.180s" : "Unstaged hunk in %.180s",
                         pcopy);
            }
            return ok;
        }
    }
    return false;
}

bool bred_bagit_stage_at_point(BredEditor* ed) {
    BredPane* ap = bred_editor_active_pane(ed);
    if (!ap)
        return false;
    bool   has_reg = ap->mark_active;
    size_t l0 = ap->mark_line, l1 = ap->cursor_line;
    bool   ok = bred_bagit_stage_row(ed, ap->cursor_line, has_reg, l0, l1);
    if (ok && has_reg)
        ap->mark_active = false;
    return ok;
}

bool bred_bagit_unstage_at_point(BredEditor* ed) {
    BredPane* ap = bred_editor_active_pane(ed);
    if (!ap)
        return false;
    bool   has_reg = ap->mark_active;
    size_t l0 = ap->mark_line, l1 = ap->cursor_line;
    bool   ok = bred_bagit_unstage_row(ed, ap->cursor_line, has_reg, l0, l1);
    if (ok && has_reg)
        ap->mark_active = false;
    return ok;
}

bool bred_bagit_request_stash_drop(BredEditor* ed, const char* ref) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || !ref || !ref[0])
        return false;
    bg->discard_is_hard_reset = false;
    bg->discard_section       = BRED_BAGIT_SEC_STASHES;
    bg->discard_path[0]       = '\0';
    bg->discard_has_region    = false;
    bred_bagit_copy(bg->discard_stash_ref, sizeof(bg->discard_stash_ref), ref);
    snprintf(bg->discard_desc, sizeof(bg->discard_desc), "Drop %.31s", ref);
    bred_minibuffer_open(ed, BRED_MINI_BAGIT_CONFIRM_DISCARD, "");
    return true;
}

bool bred_bagit_request_discard_row(BredEditor* ed, size_t line_idx) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || line_idx >= bg->row_count)
        return false;
    const BredBagitRow* r     = &bg->rows[line_idx];
    bg->discard_is_hard_reset = false;
    bg->discard_stash_ref[0]  = '\0';
    bg->discard_has_region    = false;
    bg->discard_is_hunk       = false;
    bg->discard_section       = r->section;
    bg->discard_hunk_idx      = r->hunk_idx;

    BredPane* ap = bred_editor_active_pane(ed);
    if (r->kind == BRED_BAGIT_ROW_STASH && r->item_idx < bg->stash_count) {
        return bred_bagit_request_stash_drop(ed, bg->stashes[r->item_idx].ref);
    }
    if (r->section == BRED_BAGIT_SEC_UNTRACKED && r->kind == BRED_BAGIT_ROW_FILE &&
        r->item_idx < bg->untracked_count) {
        bred_bagit_copy(bg->discard_path, sizeof(bg->discard_path), bg->untracked[r->item_idx].path);
        snprintf(bg->discard_desc, sizeof(bg->discard_desc), "Delete untracked %.180s", bg->discard_path);
        bred_minibuffer_open(ed, BRED_MINI_BAGIT_CONFIRM_DISCARD, "");
        return true;
    }
    if (r->section == BRED_BAGIT_SEC_UNSTAGED && r->item_idx < bg->unstaged_count) {
        const BredBagitFileEntry* fe = &bg->unstaged[r->item_idx];
        bred_bagit_copy(bg->discard_path, sizeof(bg->discard_path), fe->path);
        if (r->kind == BRED_BAGIT_ROW_FILE) {
            snprintf(bg->discard_desc, sizeof(bg->discard_desc), "Discard unstaged changes in %.180s", fe->path);
            bred_minibuffer_open(ed, BRED_MINI_BAGIT_CONFIRM_DISCARD, "");
            return true;
        }
        if ((r->kind == BRED_BAGIT_ROW_HUNK || r->kind == BRED_BAGIT_ROW_DIFF_LINE) && r->hunk_idx < fe->hunk_count) {
            bg->discard_is_hunk = true;
            if (ap && ap->mark_active) {
                size_t d0 = 0u, d1 = 0u;
                bool   use_reg = false;
                bred_bagit_region_diff_bounds(
                    bg, r->section, r->item_idx, r->hunk_idx, ap->mark_line, ap->cursor_line, &d0, &d1, &use_reg);
                if (use_reg) {
                    bg->discard_has_region = true;
                    bg->discard_sel_l0     = d0;
                    bg->discard_sel_l1     = d1;
                }
            }
            snprintf(bg->discard_desc,
                     sizeof(bg->discard_desc),
                     bg->discard_has_region ? "Discard region in %.180s" : "Discard hunk in %.180s",
                     fe->path);
            bred_minibuffer_open(ed, BRED_MINI_BAGIT_CONFIRM_DISCARD, "");
            return true;
        }
    }
    if (r->section == BRED_BAGIT_SEC_STAGED && r->kind == BRED_BAGIT_ROW_FILE && r->item_idx < bg->staged_count) {
        const BredBagitFileEntry* fe = &bg->staged[r->item_idx];
        bred_bagit_copy(bg->discard_path, sizeof(bg->discard_path), fe->path);
        snprintf(bg->discard_desc, sizeof(bg->discard_desc), "Discard staged file %.180s", fe->path);
        bred_minibuffer_open(ed, BRED_MINI_BAGIT_CONFIRM_DISCARD, "");
        return true;
    }
    return false;
}

bool bred_bagit_request_discard_at_point(BredEditor* ed) {
    BredPane* ap = bred_editor_active_pane(ed);
    return ap ? bred_bagit_request_discard_row(ed, ap->cursor_line) : false;
}

bool bred_bagit_confirm_discard(BredEditor* ed) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg)
        return false;

    if (bg->discard_is_hard_reset) {
        char ref[128];
        bred_bagit_copy(ref, sizeof(ref), bg->discard_reset_ref);
        bg->discard_is_hard_reset = false;
        return bred_bagit_reset(ed, "--hard", ref);
    }
    if (bg->discard_section == BRED_BAGIT_SEC_STASHES && bg->discard_stash_ref[0]) {
        const char* argv[] = {"git", "stash", "drop", bg->discard_stash_ref};
        int         code   = -1;
        bool        ok     = bred_bagit_run_sync_pub(ed, argv, 4u, nullptr, 0u, nullptr, nullptr, &code, true);
        if (ok) {
            (void)bred_bagit_refresh(ed);
            snprintf(ed->echo, sizeof(ed->echo), "Dropped %.31s", bg->discard_stash_ref);
        }
        return ok;
    }
    if (bg->discard_section == BRED_BAGIT_SEC_UNTRACKED && bg->discard_path[0]) {
        const char* argv[] = {"git", "clean", "-fd", "--", bg->discard_path};
        int         code   = -1;
        bool        ok     = bred_bagit_run_sync_pub(ed, argv, 5u, nullptr, 0u, nullptr, nullptr, &code, false);
        if (ok) {
            (void)bred_bagit_refresh(ed);
            snprintf(ed->echo, sizeof(ed->echo), "Deleted %.180s", bg->discard_path);
        }
        return ok;
    }
    if (bg->discard_section == BRED_BAGIT_SEC_UNSTAGED && bg->discard_path[0]) {
        const BredBagitFileEntry* fe =
            bred_bagit_find_file_entry(bg->unstaged, bg->unstaged_count, bg->discard_path, nullptr);
        if (bg->discard_hunk_idx < (fe ? fe->hunk_count : 0u) && (bg->discard_has_region || bg->discard_is_hunk)) {
            const BredBagitHunk* hk    = &fe->hunks[bg->discard_hunk_idx];
            BredBagitStrBuf      patch = {};
            bool                 built = bred_bagit_build_patch(
                fe, hk, true, bg->discard_has_region, bg->discard_sel_l0, bg->discard_sel_l1, &patch);
            bool ok = built && bred_bagit_apply_patch(ed, &patch, false, true, bg->discard_has_region);
            bred_bagit_strbuf_free(&patch);
            if (ok) {
                BredPane* ap = bred_editor_active_pane(ed);
                if (ap)
                    ap->mark_active = false;
                (void)bred_bagit_refresh(ed);
                snprintf(ed->echo, sizeof(ed->echo), "Discarded changes in %.180s", bg->discard_path);
            }
            return ok;
        }
        const char* argv[] = {"git", "checkout", "--", bg->discard_path};
        int         code   = -1;
        bool        ok     = bred_bagit_run_sync_pub(ed, argv, 4u, nullptr, 0u, nullptr, nullptr, &code, false);
        if (ok) {
            (void)bred_bagit_refresh(ed);
            snprintf(ed->echo, sizeof(ed->echo), "Discarded %.180s", bg->discard_path);
        }
        return ok;
    }
    if (bg->discard_section == BRED_BAGIT_SEC_STAGED && bg->discard_path[0]) {
        const BredBagitFileEntry* fe =
            bred_bagit_find_file_entry(bg->staged, bg->staged_count, bg->discard_path, nullptr);
        int  code = -1;
        bool ok   = false;
        if (fe && strcmp(fe->status_code, "new file") == 0) {
            const char* argv[] = {"git", "rm", "-f", "--", bg->discard_path};
            ok                 = bred_bagit_run_sync_pub(ed, argv, 5u, nullptr, 0u, nullptr, nullptr, &code, false);
        } else {
            const char* r_argv[] = {"git", "reset", "-q", "HEAD", "--", bg->discard_path};
            (void)bred_bagit_run_sync_pub(ed, r_argv, 6u, nullptr, 0u, nullptr, nullptr, &code, false);
            const char* c_argv[] = {"git", "checkout", "--", bg->discard_path};
            ok = bred_bagit_run_sync_pub(ed, c_argv, 4u, nullptr, 0u, nullptr, nullptr, &code, false);
        }
        if (ok) {
            (void)bred_bagit_refresh(ed);
            snprintf(ed->echo, sizeof(ed->echo), "Discarded staged %.180s", bg->discard_path);
        }
        return ok;
    }
    return false;
}

/* ── Commit Flow (*bagit-commit*) ───────────────────────────────────────────── */

bool bred_bagit_commit_open(BredEditor* ed, BredBagitCommitMode mode) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || !bg->repo_root[0])
        return false;

    if (mode == BRED_BAGIT_COMMIT_EXTEND) {
        const char* argv[10];
        size_t      argc = 0u;
        argv[argc++]     = "git";
        argv[argc++]     = "commit";
        argv[argc++]     = "--amend";
        argv[argc++]     = "--no-edit";
        if (bg->flag_commit_all)
            argv[argc++] = "--all";
        if (bg->flag_commit_signoff)
            argv[argc++] = "--signoff";
        if (bg->flag_commit_no_verify)
            argv[argc++] = "--no-verify";
        int  code = -1;
        bool ok   = bred_bagit_run_sync_pub(ed, argv, argc, nullptr, 0u, nullptr, nullptr, &code, true);
        if (ok) {
            (void)bred_bagit_refresh(ed);
            snprintf(ed->echo, sizeof(ed->echo), "Extended HEAD commit");
        } else {
            snprintf(ed->echo, sizeof(ed->echo), "Extend failed (exit %d); press $ for log", code);
            ed->bell_triggered = true;
        }
        return ok;
    }

    bg->commit_mode = mode;
    BredPane* ap    = bred_editor_active_pane(ed);
    if (ap && ap->buffer_idx < ed->buffer_count && ed->buffers[ap->buffer_idx].kind != BRED_BUF_BAGIT_COMMIT) {
        bg->commit_return_buf_idx = ap->buffer_idx;
    }

    BredBagitStrBuf tpl = {};
    if ((mode == BRED_BAGIT_COMMIT_AMEND || mode == BRED_BAGIT_COMMIT_REWORD) && !bg->unborn) {
        const char*     argv[] = {"git", "log", "-1", "--format=%B", "HEAD"};
        BredBagitStrBuf msg    = {};
        int             code   = -1;
        if (bred_bagit_run_sync_pub(ed, argv, 5u, nullptr, 0u, &msg, nullptr, &code, false) && msg.data) {
            bred_bagit_trim_trailing_ws(msg.data);
            bred_bagit_strbuf_append_cstr(&tpl, msg.data);
            bred_bagit_strbuf_append_n(&tpl, "\n", 1u);
        }
        bred_bagit_strbuf_free(&msg);
    } else {
        bred_bagit_strbuf_append_n(&tpl, "\n", 1u);
    }

    bred_bagit_strbuf_append_cstr(&tpl, "\n# Commit message for ");
    bred_bagit_strbuf_append_cstr(&tpl, bg->head_branch[0] ? bg->head_branch : "HEAD");
    bred_bagit_strbuf_append_cstr(&tpl,
                                  "\n# C-c C-c to commit, C-c C-k to abort. Lines starting with '#' are ignored.\n");
    if (bg->staged_count > 0u) {
        const char*     st_argv[] = {"git", "diff", "--cached", "--stat"};
        BredBagitStrBuf st_out    = {};
        int             code      = -1;
        if (bred_bagit_run_sync_pub(ed, st_argv, 4u, nullptr, 0u, &st_out, nullptr, &code, false) && st_out.data) {
            bred_bagit_strbuf_append_cstr(&tpl, "#\n");
            const char* p = st_out.data;
            while (*p) {
                const char* nl   = strchr(p, '\n');
                size_t      llen = nl ? (size_t)(nl - p) : strlen(p);
                bred_bagit_strbuf_append_cstr(&tpl, "# ");
                bred_bagit_strbuf_append_n(&tpl, p, llen);
                bred_bagit_strbuf_append_n(&tpl, "\n", 1u);
                if (!nl)
                    break;
                p = nl + 1;
            }
        }
        bred_bagit_strbuf_free(&st_out);
    }

    size_t idx = bred_editor_find_or_create_buffer(ed, "*bagit-commit*");
    if (idx == BRED_INVALID_IDX) {
        bred_bagit_strbuf_free(&tpl);
        return false;
    }
    BredBuffer* buf = &ed->buffers[idx];
    buf->kind       = BRED_BUF_BAGIT_COMMIT;
    buf->read_only  = false;
    buf->mode       = BRED_MODE_FUNDAMENTAL;
    bred_buffer_set_text(buf, tpl.data ? tpl.data : "");
    bred_buffer_move_bob(buf);
    buf->dirty          = false;
    buf->saved_revision = buf->revision;
    bred_bagit_strbuf_free(&tpl);

    bred_editor_switch_to_buffer_idx(ed, idx);
    snprintf(ed->echo, sizeof(ed->echo), "Bagit commit: C-c C-c finish, C-c C-k abort");
    return true;
}

bool bred_bagit_commit_finish(BredEditor* ed) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg)
        return false;
    size_t cidx = bred_editor_find_buffer(ed, "*bagit-commit*");
    if (cidx == BRED_INVALID_IDX)
        return false;

    bred_editor_sync_buf_from_pane(ed);
    const BredBuffer* buf = &ed->buffers[cidx];
    BredBagitStrBuf   msg = {};
    for (size_t i = 0u; i < buf->line_count; ++i) {
        const BredLine* ln = &buf->lines[i];
        if (ln->len > 0u && ln->text[0] == '#')
            continue;
        bred_bagit_strbuf_append_n(&msg, ln->text, ln->len);
        bred_bagit_strbuf_append_n(&msg, "\n", 1u);
    }
    bool has_text = false;
    if (msg.data) {
        for (size_t i = 0u; i < msg.len; ++i) {
            if (!isspace((unsigned char)msg.data[i])) {
                has_text = true;
                break;
            }
        }
    }
    if (!has_text) {
        bred_bagit_strbuf_free(&msg);
        snprintf(ed->echo, sizeof(ed->echo), "Commit aborted: empty message");
        ed->bell_triggered = true;
        return false;
    }

    const char* argv[12];
    size_t      argc = 0u;
    argv[argc++]     = "git";
    argv[argc++]     = "commit";
    argv[argc++]     = "-F";
    argv[argc++]     = "-";
    if (bg->commit_mode == BRED_BAGIT_COMMIT_AMEND)
        argv[argc++] = "--amend";
    else if (bg->commit_mode == BRED_BAGIT_COMMIT_REWORD) {
        argv[argc++] = "--amend";
        argv[argc++] = "--only";
    }
    if (bg->flag_commit_all && bg->commit_mode != BRED_BAGIT_COMMIT_REWORD)
        argv[argc++] = "--all";
    if (bg->flag_commit_signoff)
        argv[argc++] = "--signoff";
    if (bg->flag_commit_no_verify)
        argv[argc++] = "--no-verify";

    int  code = -1;
    bool ok   = bred_bagit_run_sync_pub(ed, argv, argc, msg.data, msg.len, nullptr, nullptr, &code, true);
    bred_bagit_strbuf_free(&msg);
    if (!ok) {
        snprintf(ed->echo, sizeof(ed->echo), "Commit failed (exit %d); press $ for log", code);
        ed->bell_triggered = true;
        return false;
    }

    size_t ret_idx = bg->commit_return_buf_idx;
    if (ret_idx == BRED_INVALID_IDX)
        ret_idx = bred_editor_find_buffer(ed, "*bagit*");
    (void)bred_editor_kill_buffer(ed, cidx);
    if (ret_idx != BRED_INVALID_IDX && ret_idx > cidx)
        ret_idx--;
    if (ret_idx != BRED_INVALID_IDX && ret_idx < ed->buffer_count)
        bred_editor_switch_to_buffer_idx(ed, ret_idx);
    (void)bred_bagit_refresh(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Committed %.16s %.160s", bg->head_oid, bg->head_subject);
    return true;
}

bool bred_bagit_commit_abort(BredEditor* ed) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg)
        return false;
    size_t cidx = bred_editor_find_buffer(ed, "*bagit-commit*");
    if (cidx == BRED_INVALID_IDX)
        return false;
    size_t ret_idx = bg->commit_return_buf_idx;
    if (ret_idx == BRED_INVALID_IDX)
        ret_idx = bred_editor_find_buffer(ed, "*bagit*");
    (void)bred_editor_kill_buffer(ed, cidx);
    if (ret_idx != BRED_INVALID_IDX && ret_idx > cidx)
        ret_idx--;
    if (ret_idx != BRED_INVALID_IDX && ret_idx < ed->buffer_count)
        bred_editor_switch_to_buffer_idx(ed, ret_idx);
    snprintf(ed->echo, sizeof(ed->echo), "Commit aborted");
    return true;
}

/* ── Branch, Stash, Remote, Merge, Rebase, Reset, Cherry-pick ───────────────── */

bool bred_bagit_branch_checkout(BredEditor* ed, const char* name) {
    if (!ed || !name || !name[0])
        return false;
    const char* argv[] = {"git", "checkout", name};
    int         code   = -1;
    bool        ok     = bred_bagit_run_sync_pub(ed, argv, 3u, nullptr, 0u, nullptr, nullptr, &code, true);
    if (ok) {
        (void)bred_bagit_refresh(ed);
        snprintf(ed->echo, sizeof(ed->echo), "Switched to %.120s", name);
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Checkout %.120s failed ($ log)", name);
        ed->bell_triggered = true;
    }
    return ok;
}

bool bred_bagit_branch_create(BredEditor* ed, const char* name, bool checkout) {
    if (!ed || !name || !name[0])
        return false;
    int  code = -1;
    bool ok   = false;
    if (checkout) {
        const char* argv[] = {"git", "checkout", "-b", name};
        ok                 = bred_bagit_run_sync_pub(ed, argv, 4u, nullptr, 0u, nullptr, nullptr, &code, true);
    } else {
        const char* argv[] = {"git", "branch", name};
        ok                 = bred_bagit_run_sync_pub(ed, argv, 3u, nullptr, 0u, nullptr, nullptr, &code, true);
    }
    if (ok) {
        (void)bred_bagit_refresh(ed);
        snprintf(
            ed->echo, sizeof(ed->echo), checkout ? "Created & switched to %.120s" : "Created branch %.120s", name);
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Branch create %.120s failed ($ log)", name);
        ed->bell_triggered = true;
    }
    return ok;
}

bool bred_bagit_branch_delete(BredEditor* ed, const char* name) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || !name || !name[0])
        return false;
    const char* argv[] = {"git", "branch", bg->flag_branch_force ? "-D" : "-d", name};
    int         code   = -1;
    bool        ok     = bred_bagit_run_sync_pub(ed, argv, 4u, nullptr, 0u, nullptr, nullptr, &code, true);
    if (ok) {
        (void)bred_bagit_refresh(ed);
        snprintf(ed->echo, sizeof(ed->echo), "Deleted branch %.120s", name);
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Delete branch %.120s failed ($ log)", name);
        ed->bell_triggered = true;
    }
    return ok;
}

bool bred_bagit_branch_rename(BredEditor* ed, const char* old_name, const char* new_name) {
    if (!ed || !new_name || !new_name[0])
        return false;
    int  code = -1;
    bool ok   = false;
    if (old_name && old_name[0]) {
        const char* argv[] = {"git", "branch", "-m", old_name, new_name};
        ok                 = bred_bagit_run_sync_pub(ed, argv, 5u, nullptr, 0u, nullptr, nullptr, &code, true);
    } else {
        const char* argv[] = {"git", "branch", "-m", new_name};
        ok                 = bred_bagit_run_sync_pub(ed, argv, 4u, nullptr, 0u, nullptr, nullptr, &code, true);
    }
    if (ok) {
        (void)bred_bagit_refresh(ed);
        snprintf(ed->echo, sizeof(ed->echo), "Renamed branch to %.120s", new_name);
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Rename branch failed ($ log)");
        ed->bell_triggered = true;
    }
    return ok;
}

bool bred_bagit_stash_push(BredEditor* ed, const char* message, bool staged_only) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || !bg->repo_root[0])
        return false;
    const char* argv[10];
    size_t      argc = 0u;
    argv[argc++]     = "git";
    argv[argc++]     = "stash";
    argv[argc++]     = "push";
    if (staged_only)
        argv[argc++] = "--staged";
    else {
        if (bg->flag_stash_untracked)
            argv[argc++] = "--include-untracked";
        if (bg->flag_stash_keep_index)
            argv[argc++] = "--keep-index";
    }
    if (message && message[0]) {
        argv[argc++] = "-m";
        argv[argc++] = message;
    }
    int  code = -1;
    bool ok   = bred_bagit_run_sync_pub(ed, argv, argc, nullptr, 0u, nullptr, nullptr, &code, true);
    if (ok) {
        (void)bred_bagit_refresh(ed);
        snprintf(ed->echo, sizeof(ed->echo), "Stashed changes");
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Stash push failed ($ log)");
        ed->bell_triggered = true;
    }
    return ok;
}

bool bred_bagit_stash_apply_or_pop(BredEditor* ed, const char* ref, bool pop) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || !bg->repo_root[0])
        return false;
    char rcopy[64] = {};
    bred_bagit_copy(rcopy, sizeof(rcopy), (ref && ref[0]) ? ref : "stash@{0}");
    const char* argv[4];
    size_t      argc = 0u;
    argv[argc++]     = "git";
    argv[argc++]     = "stash";
    argv[argc++]     = pop ? "pop" : "apply";
    if (ref && ref[0])
        argv[argc++] = rcopy;
    int  code = -1;
    bool ok   = bred_bagit_run_sync_pub(ed, argv, argc, nullptr, 0u, nullptr, nullptr, &code, true);
    if (ok) {
        (void)bred_bagit_refresh(ed);
        snprintf(ed->echo, sizeof(ed->echo), pop ? "Popped %.31s" : "Applied %.31s", rcopy);
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Stash %s failed ($ log)", pop ? "pop" : "apply");
        ed->bell_triggered = true;
    }
    return ok;
}

bool bred_bagit_fetch(BredEditor* ed, bool all_remotes) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || !bg->repo_root[0])
        return false;
    const char* argv[8];
    size_t      argc = 0u;
    argv[argc++]     = "git";
    argv[argc++]     = "fetch";
    if (all_remotes)
        argv[argc++] = "--all";
    if (bg->flag_fetch_prune)
        argv[argc++] = "--prune";
    if (bg->flag_fetch_tags)
        argv[argc++] = "--tags";
    return bred_bagit_run_async(ed, argv, argc, true);
}

bool bred_bagit_pull(BredEditor* ed, const char* remote, const char* branch) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || !bg->repo_root[0])
        return false;
    const char* argv[8];
    size_t      argc = 0u;
    argv[argc++]     = "git";
    argv[argc++]     = "pull";
    if (bg->flag_pull_rebase)
        argv[argc++] = "--rebase";
    else if (bg->flag_pull_ff_only)
        argv[argc++] = "--ff-only";
    if (remote && remote[0])
        argv[argc++] = remote;
    if (branch && branch[0])
        argv[argc++] = branch;
    return bred_bagit_run_async(ed, argv, argc, true);
}

bool bred_bagit_push(BredEditor* ed, const char* remote, const char* branch) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || !bg->repo_root[0])
        return false;
    const char* argv[10];
    size_t      argc = 0u;
    argv[argc++]     = "git";
    argv[argc++]     = "push";
    if (bg->flag_push_force_lease)
        argv[argc++] = "--force-with-lease";
    if (bg->flag_push_set_upstream)
        argv[argc++] = "--set-upstream";
    if (bg->flag_push_tags)
        argv[argc++] = "--tags";
    if (remote && remote[0])
        argv[argc++] = remote;
    if (branch && branch[0])
        argv[argc++] = branch;
    return bred_bagit_run_async(ed, argv, argc, true);
}

bool bred_bagit_merge(BredEditor* ed, const char* ref) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || !ref || !ref[0])
        return false;
    const char* argv[8];
    size_t      argc = 0u;
    argv[argc++]     = "git";
    argv[argc++]     = "merge";
    if (bg->flag_merge_no_ff)
        argv[argc++] = "--no-ff";
    if (bg->flag_merge_squash)
        argv[argc++] = "--squash";
    argv[argc++] = ref;
    int  code    = -1;
    bool ok      = bred_bagit_run_sync_pub(ed, argv, argc, nullptr, 0u, nullptr, nullptr, &code, true);
    (void)bred_bagit_refresh(ed);
    if (ok)
        snprintf(ed->echo, sizeof(ed->echo), "Merged %.120s", ref);
    else {
        snprintf(ed->echo, sizeof(ed->echo), "Merge %.120s stopped (exit %d, $ log)", ref, code);
        ed->bell_triggered = true;
    }
    return ok;
}

bool bred_bagit_merge_abort(BredEditor* ed) {
    const char* argv[] = {"git", "merge", "--abort"};
    int         code   = -1;
    bool        ok     = bred_bagit_run_sync_pub(ed, argv, 3u, nullptr, 0u, nullptr, nullptr, &code, true);
    (void)bred_bagit_refresh(ed);
    snprintf(ed->echo, sizeof(ed->echo), ok ? "Merge aborted" : "Merge abort failed ($ log)");
    return ok;
}

bool bred_bagit_merge_continue(BredEditor* ed) {
    const char* argv[] = {"git", "merge", "--continue"};
    int         code   = -1;
    bool        ok     = bred_bagit_run_sync_pub(ed, argv, 3u, nullptr, 0u, nullptr, nullptr, &code, true);
    (void)bred_bagit_refresh(ed);
    snprintf(ed->echo, sizeof(ed->echo), ok ? "Merge continued" : "Merge continue failed ($ log)");
    return ok;
}

bool bred_bagit_rebase(BredEditor* ed, const char* ref) {
    if (!ed || !ref || !ref[0])
        return false;
    const char* argv[] = {"git", "rebase", ref};
    int         code   = -1;
    bool        ok     = bred_bagit_run_sync_pub(ed, argv, 3u, nullptr, 0u, nullptr, nullptr, &code, true);
    (void)bred_bagit_refresh(ed);
    if (ok)
        snprintf(ed->echo, sizeof(ed->echo), "Rebased onto %.120s", ref);
    else {
        snprintf(ed->echo, sizeof(ed->echo), "Rebase onto %.120s stopped (exit %d, $ log)", ref, code);
        ed->bell_triggered = true;
    }
    return ok;
}

bool bred_bagit_rebase_op(BredEditor* ed, const char* op) {
    if (!ed || !op || !op[0])
        return false;
    const char* argv[] = {"git", "rebase", op};
    int         code   = -1;
    bool        ok     = bred_bagit_run_sync_pub(ed, argv, 3u, nullptr, 0u, nullptr, nullptr, &code, true);
    (void)bred_bagit_refresh(ed);
    snprintf(ed->echo, sizeof(ed->echo), ok ? "Rebase %.24s done" : "Rebase %.24s failed ($ log)", op);
    return ok;
}

bool bred_bagit_cherry_pick(BredEditor* ed, const char* ref) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || !ref || !ref[0])
        return false;
    const char* argv[8];
    size_t      argc = 0u;
    argv[argc++]     = "git";
    argv[argc++]     = "cherry-pick";
    if (bg->flag_cherry_origin)
        argv[argc++] = "-x";
    if (bg->flag_cherry_no_commit)
        argv[argc++] = "-n";
    argv[argc++] = ref;
    int  code    = -1;
    bool ok      = bred_bagit_run_sync_pub(ed, argv, argc, nullptr, 0u, nullptr, nullptr, &code, true);
    (void)bred_bagit_refresh(ed);
    if (ok)
        snprintf(ed->echo, sizeof(ed->echo), "Cherry-picked %.120s", ref);
    else {
        snprintf(ed->echo, sizeof(ed->echo), "Cherry-pick %.120s failed ($ log)", ref);
        ed->bell_triggered = true;
    }
    return ok;
}

bool bred_bagit_cherry_pick_op(BredEditor* ed, const char* op) {
    if (!ed || !op || !op[0])
        return false;
    const char* argv[] = {"git", "cherry-pick", op};
    int         code   = -1;
    bool        ok     = bred_bagit_run_sync_pub(ed, argv, 3u, nullptr, 0u, nullptr, nullptr, &code, true);
    (void)bred_bagit_refresh(ed);
    snprintf(ed->echo, sizeof(ed->echo), ok ? "Cherry-pick %.24s done" : "Cherry-pick %.24s failed ($ log)", op);
    return ok;
}

bool bred_bagit_reset(BredEditor* ed, const char* mode, const char* ref) {
    if (!ed || !mode || !ref || !ref[0])
        return false;
    const char* argv[] = {"git", "reset", mode, ref};
    int         code   = -1;
    bool        ok     = bred_bagit_run_sync_pub(ed, argv, 4u, nullptr, 0u, nullptr, nullptr, &code, true);
    if (ok) {
        (void)bred_bagit_refresh(ed);
        snprintf(ed->echo, sizeof(ed->echo), "Reset %.16s %.120s", mode, ref);
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Reset failed ($ log)");
        ed->bell_triggered = true;
    }
    return ok;
}

bool bred_bagit_request_hard_reset(BredEditor* ed, const char* ref) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || !ref || !ref[0])
        return false;
    bg->discard_is_hard_reset = true;
    bred_bagit_copy(bg->discard_reset_ref, sizeof(bg->discard_reset_ref), ref);
    snprintf(bg->discard_desc, sizeof(bg->discard_desc), "Hard reset --hard to %.120s", ref);
    bred_minibuffer_open(ed, BRED_MINI_BAGIT_CONFIRM_DISCARD, "");
    return true;
}

/* ── Visiting Files, Commits & Stashes ──────────────────────────────────────── */

bool bred_bagit_visit_row(BredEditor* ed, size_t line_idx, bool prefer_diff_line) {
    BredBagitState* bg = bred_bagit_ensure_state(ed);
    if (!bg || line_idx >= bg->row_count)
        return false;
    const BredBagitRow* r = &bg->rows[line_idx];
    if (r->kind == BRED_BAGIT_ROW_COMMIT && r->item_idx < bg->recent_count) {
        return bred_bagit_show_commit(ed, bg->recent[r->item_idx].short_hash);
    }
    if (r->kind == BRED_BAGIT_ROW_STASH && r->item_idx < bg->stash_count) {
        const char* argv[] = {"git", "stash", "show", "-p", "--no-color", bg->stashes[r->item_idx].ref};
        char        title[192];
        snprintf(title, sizeof(title), "Bagit Stash %.31s — q close", bg->stashes[r->item_idx].ref);
        return bred_bagit_exec_view_cmd(ed, "*bagit-diff*", argv, 6u, title);
    }
    if (r->kind == BRED_BAGIT_ROW_FILE || r->kind == BRED_BAGIT_ROW_HUNK || r->kind == BRED_BAGIT_ROW_DIFF_LINE) {
        if (!prefer_diff_line && r->kind == BRED_BAGIT_ROW_DIFF_LINE)
            return false;
        size_t                    fc    = 0u;
        const BredBagitFileEntry* files = bred_bagit_section_files(bg, r->section, &fc);
        if (!files || r->item_idx >= fc)
            return false;
        char abs[BRED_PATH_CAP] = {};
        if (!bred_project_path_join(bg->repo_root, files[r->item_idx].path, abs, sizeof(abs)))
            return false;
        size_t opened = bred_editor_open_file(ed, abs);
        if (opened == BRED_INVALID_IDX)
            return false;
        BredPane* ap = bred_editor_active_pane(ed);
        if (ap && r->target_line > 0u) {
            size_t t0 = r->target_line - 1u;
            if (t0 >= ed->buffers[opened].line_count)
                t0 = ed->buffers[opened].line_count > 0u ? (ed->buffers[opened].line_count - 1u) : 0u;
            ap->cursor_line           = t0;
            ap->cursor_col            = 0u;
            ap->ensure_cursor_visible = true;
            bred_editor_load_pane_cursor(ed);
        }
        return true;
    }
    return false;
}
