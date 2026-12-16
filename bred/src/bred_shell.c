#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <bred/bred_editor.h>
#include <bred/bred_project.h>
#include <bred/bred_shell.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum {
    BRED_SHELL_SLOT_CAP = 8,
};

typedef struct {
    bool   active;
    bool   interactive;
    pid_t  pid;
    pid_t  pgid;
    int    read_fd;
    int    write_fd;
    size_t buf_idx;
    char   cwd[BRED_PATH_CAP];
    char   cmd[BRED_PATH_CAP];
} BredShellSlot;

struct BredShellState {
    BredShellSlot   slots[BRED_SHELL_SLOT_CAP];
    BredMiniHistory history;
    int             hist_pos;
    char            hist_draft[BRED_PATH_CAP];
    char            cwd[BRED_PATH_CAP];
};

static struct BredShellState* bred_shell_ensure_state(BredEditor* ed) {
    if (!ed)
        return nullptr;
    if (!ed->shells) {
        ed->shells = calloc(1u, sizeof(struct BredShellState));
        if (!ed->shells)
            return nullptr;
        ed->shells->hist_pos = -1;
        for (size_t i = 0; i < BRED_SHELL_SLOT_CAP; ++i) {
            ed->shells->slots[i].read_fd  = -1;
            ed->shells->slots[i].write_fd = -1;
            ed->shells->slots[i].pid      = -1;
            ed->shells->slots[i].pgid     = -1;
        }
        if (!getcwd(ed->shells->cwd, sizeof(ed->shells->cwd))) {
            snprintf(ed->shells->cwd, sizeof(ed->shells->cwd), ".");
        }
    }
    return ed->shells;
}

static void bred_shell_close_slot(BredShellSlot* slot, bool force_kill) {
    if (!slot)
        return;
    if (slot->write_fd >= 0) {
        close(slot->write_fd);
        slot->write_fd = -1;
    }
    if (slot->read_fd >= 0) {
        close(slot->read_fd);
        slot->read_fd = -1;
    }
    if (slot->pid > 0) {
        if (force_kill) {
            kill(-slot->pgid, SIGTERM);
            for (int tries = 0; tries < 10; ++tries) {
                int   st = 0;
                pid_t r  = waitpid(slot->pid, &st, WNOHANG);
                if (r == slot->pid || r < 0) {
                    slot->pid = -1;
                    break;
                }
                struct timespec ts = {0, 10000000L};
                nanosleep(&ts, nullptr);
            }
            if (slot->pid > 0) {
                kill(-slot->pgid, SIGKILL);
                int st = 0;
                waitpid(slot->pid, &st, 0);
            }
        }
        slot->pid  = -1;
        slot->pgid = -1;
    }
    slot->active = false;
}

static BredShellSlot* bred_shell_find_slot_for_buf(struct BredShellState* st, size_t buf_idx) {
    if (!st)
        return nullptr;
    for (size_t i = 0; i < BRED_SHELL_SLOT_CAP; ++i) {
        if (st->slots[i].active && st->slots[i].buf_idx == buf_idx)
            return &st->slots[i];
    }
    return nullptr;
}

static void bred_shell_append_text(BredEditor* ed, size_t buf_idx, const char* text, size_t len) {
    if (!ed || buf_idx >= ed->buffer_count || !text || len == 0)
        return;
    BredBuffer* buf    = &ed->buffers[buf_idx];
    bool        was_ro = buf->read_only;
    buf->read_only     = false;
    bred_buffer_move_eob(buf);
    bred_buffer_insert_text(buf, text, len, false);
    bred_buffer_move_eob(buf);
    buf->dirty          = false;
    buf->saved_revision = buf->revision;
    buf->read_only      = was_ro;

    for (size_t i = 0; i < ed->pane_count; ++i) {
        if (ed->panes[i].buffer_idx == buf_idx) {
            ed->panes[i].cursor_line           = buf->cursor_line;
            ed->panes[i].cursor_col            = buf->cursor_col;
            ed->panes[i].goal_col              = buf->cursor_col;
            ed->panes[i].ensure_cursor_visible = true;
        }
    }
}

static void bred_shell_set_nonblock(int fd) {
    if (fd < 0)
        return;
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) {
        fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    }
}

static void bred_shell_history_push(struct BredShellState* st, const char* entry) {
    if (!st || !entry || !*entry)
        return;
    BredMiniHistory* h = &st->history;
    if (h->count > 0 && strcmp(h->items[h->count - 1u], entry) == 0)
        return;
    size_t n    = strlen(entry);
    char*  copy = malloc(n + 1u);
    if (!copy)
        return;
    memcpy(copy, entry, n + 1u);
    if (h->count == BRED_MINI_HISTORY_CAP) {
        free(h->items[0]);
        memmove(&h->items[0], &h->items[1], (BRED_MINI_HISTORY_CAP - 1u) * sizeof(char*));
        h->count--;
    }
    h->items[h->count++] = copy;
}

static bool
bred_shell_spawn_into(BredEditor* ed, size_t buf_idx, const char* cmd, const char* work_dir, bool interactive) {
    struct BredShellState* st = bred_shell_ensure_state(ed);
    if (!st || buf_idx >= ed->buffer_count || !cmd || !*cmd)
        return false;

    BredShellSlot* prev = bred_shell_find_slot_for_buf(st, buf_idx);
    if (prev)
        bred_shell_close_slot(prev, true);

    BredShellSlot* slot = nullptr;
    for (size_t i = 0; i < BRED_SHELL_SLOT_CAP; ++i) {
        if (!st->slots[i].active) {
            slot = &st->slots[i];
            break;
        }
    }
    if (!slot)
        return false;

    int out_pipe[2] = {-1, -1};
    int in_pipe[2]  = {-1, -1};
    if (pipe(out_pipe) != 0)
        return false;
    if (interactive && pipe(in_pipe) != 0) {
        close(out_pipe[0]);
        close(out_pipe[1]);
        return false;
    }

    const char* dir = (work_dir && *work_dir) ? work_dir : st->cwd;
    pid_t       pid = fork();
    if (pid < 0) {
        close(out_pipe[0]);
        close(out_pipe[1]);
        if (interactive) {
            close(in_pipe[0]);
            close(in_pipe[1]);
        }
        return false;
    }

    if (pid == 0) {
        setpgid(0, 0);
        if (dir && *dir) {
            if (chdir(dir) != 0) {
                /* keep inherited cwd on failure */
            }
        }
        if (interactive) {
            dup2(in_pipe[0], STDIN_FILENO);
            close(in_pipe[0]);
            close(in_pipe[1]);
        } else {
            int dn = open("/dev/null", O_RDONLY);
            if (dn >= 0) {
                dup2(dn, STDIN_FILENO);
                close(dn);
            }
        }
        dup2(out_pipe[1], STDOUT_FILENO);
        dup2(out_pipe[1], STDERR_FILENO);
        close(out_pipe[0]);
        close(out_pipe[1]);
        execl("/bin/sh", "sh", "-c", cmd, (char*)nullptr);
        _exit(127);
    }

    setpgid(pid, pid);
    close(out_pipe[1]);
    bred_shell_set_nonblock(out_pipe[0]);
    if (interactive) {
        close(in_pipe[0]);
        bred_shell_set_nonblock(in_pipe[1]);
    }

    slot->active      = true;
    slot->interactive = interactive;
    slot->pid         = pid;
    slot->pgid        = pid;
    slot->read_fd     = out_pipe[0];
    slot->write_fd    = interactive ? in_pipe[1] : -1;
    slot->buf_idx     = buf_idx;
    snprintf(slot->cwd, sizeof(slot->cwd), "%.511s", dir ? dir : ".");
    snprintf(slot->cmd, sizeof(slot->cmd), "%.511s", cmd);
    return true;
}

bool bred_shell_open(BredEditor* ed, const char* dir_override) {
    if (!ed)
        return false;
    struct BredShellState* st = bred_shell_ensure_state(ed);
    if (!st)
        return false;
    if (dir_override && *dir_override) {
        snprintf(st->cwd, sizeof(st->cwd), "%.511s", dir_override);
    }

    size_t idx = bred_editor_find_or_create_buffer(ed, "*shell*");
    if (idx == BRED_INVALID_IDX)
        return false;
    BredBuffer* buf = &ed->buffers[idx];
    buf->kind       = BRED_BUF_SHELL;
    buf->mode       = BRED_MODE_FUNDAMENTAL;
    buf->is_repl    = false;
    buf->read_only  = false;
    if (buf->line_count == 1 && buf->lines[0].len == 0) {
        char intro[BRED_PATH_CAP + 96u];
        snprintf(
            intro, sizeof(intro), "# *shell* (%.256s) — RET run, C-c C-c interrupt, M-p/M-n history\n$ ", st->cwd);
        bred_buffer_set_text(buf, intro);
        buf->repl_prompt_line = 1u;
        buf->repl_prompt_col  = 2u;
    }
    bred_buffer_move_eob(buf);
    buf->dirty          = false;
    buf->saved_revision = buf->revision;
    st->hist_pos        = -1;
    bred_editor_switch_to_buffer_idx(ed, idx);
    bred_editor_sync_pane_from_buf(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Shell ready (*shell*)");
    return true;
}

bool bred_shell_exec_async(BredEditor* ed, const char* cmd, const char* buf_name, const char* dir_override) {
    if (!ed || !cmd || !*cmd)
        return false;
    struct BredShellState* st = bred_shell_ensure_state(ed);
    if (!st)
        return false;

    const char* name = (buf_name && *buf_name) ? buf_name : "*async-shell*";
    size_t      idx  = bred_editor_find_or_create_buffer(ed, name);
    if (idx == BRED_INVALID_IDX)
        return false;

    char dir[BRED_PATH_CAP] = {};
    if (dir_override && *dir_override) {
        snprintf(dir, sizeof(dir), "%.511s", dir_override);
    } else if (ed->project_active_root[0]) {
        snprintf(dir, sizeof(dir), "%.511s", ed->project_active_root);
    } else {
        snprintf(dir, sizeof(dir), "%.511s", st->cwd);
    }

    BredBuffer* buf = &ed->buffers[idx];
    buf->read_only  = false;
    char hdr[BRED_PATH_CAP + 160u];
    snprintf(hdr, sizeof(hdr), "# *async-shell* (%.200s): %.200s\n", dir, cmd);
    bred_buffer_set_text(buf, hdr);
    buf->kind      = BRED_BUF_SHELL;
    buf->mode      = BRED_MODE_FUNDAMENTAL;
    buf->is_repl   = false;
    buf->read_only = true;
    snprintf(buf->path, sizeof(buf->path), "%.511s", dir);

    if (!bred_shell_spawn_into(ed, idx, cmd, dir, false)) {
        bred_shell_append_text(ed, idx, "[Failed to start command]\n", 26u);
        return false;
    }
    bred_editor_switch_to_buffer_idx(ed, idx);
    bred_editor_sync_pane_from_buf(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Async: %.180s", cmd);
    return true;
}

bool bred_shell_poll(BredEditor* ed) {
    if (!ed || !ed->shells)
        return false;
    struct BredShellState* st      = ed->shells;
    bool                   updated = false;
    for (size_t i = 0; i < BRED_SHELL_SLOT_CAP; ++i) {
        BredShellSlot* slot = &st->slots[i];
        if (!slot->active)
            continue;
        bool got_eof = false;
        if (slot->read_fd >= 0) {
            char chunk[4096];
            for (int iter = 0; iter < 16; ++iter) {
                ssize_t r = read(slot->read_fd, chunk, sizeof(chunk));
                if (r > 0) {
                    bred_shell_append_text(ed, slot->buf_idx, chunk, (size_t)r);
                    updated = true;
                } else if (r == 0) {
                    got_eof = true;
                    break;
                } else {
                    if (errno == EINTR)
                        continue;
                    if (errno == EAGAIN || errno == EWOULDBLOCK)
                        break;
                    got_eof = true;
                    break;
                }
            }
        }
        int   wait_st = 0;
        pid_t wr      = (slot->pid > 0) ? waitpid(slot->pid, &wait_st, got_eof ? 0 : WNOHANG) : 0;
        if (got_eof || wr == slot->pid || wr < 0) {
            if (slot->pid > 0 && wr == 0) {
                waitpid(slot->pid, &wait_st, 0);
            }
            int code =
                WIFEXITED(wait_st) ? WEXITSTATUS(wait_st) : (WIFSIGNALED(wait_st) ? 128 + WTERMSIG(wait_st) : 0);
            if (slot->buf_idx < ed->buffer_count) {
                BredBuffer* buf = &ed->buffers[slot->buf_idx];
                char        tail[128];
                if (slot->interactive) {
                    if (buf->line_count > 0 && buf->lines[buf->line_count - 1u].len > 0) {
                        snprintf(tail, sizeof(tail), "\n$ ");
                    } else {
                        snprintf(tail, sizeof(tail), "$ ");
                    }
                    bred_shell_append_text(ed, slot->buf_idx, tail, strlen(tail));
                    buf->repl_prompt_line = buf->line_count > 0 ? buf->line_count - 1u : 0u;
                    buf->repl_prompt_col  = buf->lines[buf->repl_prompt_line].len;
                } else {
                    snprintf(tail, sizeof(tail), "\n[Async shell finished (exit %d)]\n", code);
                    bred_shell_append_text(ed, slot->buf_idx, tail, strlen(tail));
                }
                if (code != 0)
                    snprintf(ed->echo, sizeof(ed->echo), "Process exited (%d)", code);
            }
            bred_shell_close_slot(slot, false);
            updated = true;
        }
    }
    return updated;
}

bool bred_shell_interrupt(BredEditor* ed) {
    if (!ed || !ed->shells)
        return false;
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf)
        return false;
    BredPane*      ap   = bred_editor_active_pane(ed);
    size_t         bidx = ap ? ap->buffer_idx : 0u;
    BredShellSlot* slot = bred_shell_find_slot_for_buf(ed->shells, bidx);
    if (!slot || slot->pid <= 0) {
        snprintf(ed->echo, sizeof(ed->echo), "No active shell process in buffer");
        return false;
    }
    kill(-slot->pgid, SIGINT);
    bred_shell_append_text(ed, bidx, "\n^C\n", 4u);
    snprintf(ed->echo, sizeof(ed->echo), "Sent SIGINT to process group");
    return true;
}

static bool bred_shell_before_prompt(const BredBuffer* buf, bool inclusive) {
    if (buf->cursor_line < buf->repl_prompt_line)
        return true;
    if (buf->cursor_line > buf->repl_prompt_line)
        return false;
    return inclusive ? (buf->cursor_col <= buf->repl_prompt_col) : (buf->cursor_col < buf->repl_prompt_col);
}

static void bred_shell_replace_prompt_input(BredEditor* ed, BredBuffer* buf, const char* text) {
    if (!buf || buf->line_count == 0)
        return;
    size_t ll = buf->line_count - 1u;
    size_t lc = buf->lines[ll].len;
    bred_buffer_replace_range(
        buf, buf->repl_prompt_line, buf->repl_prompt_col, ll, lc, text ? text : "", text ? strlen(text) : 0u, false);
    bred_buffer_move_eob(buf);
    bred_editor_sync_pane_from_buf(ed);
}

bool bred_shell_handle_key(BredEditor* ed, const KmInputState* input) {
    if (!ed || !input)
        return false;
    bred_editor_sync_buf_from_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    BredPane*   ap  = bred_editor_active_pane(ed);
    if (!buf || buf->kind != BRED_BUF_SHELL)
        return false;

    bool ctrl = (input->mods & KM_MOD_CTRL) != 0;
    bool alt  = (input->mods & KM_MOD_ALT) != 0;
    bool gui  = (input->mods & KM_MOD_GUI) != 0;

    if (buf->read_only) {
        if (!ctrl && !alt && !gui && input->keys_pressed[KM_KEY_ENTER] && buf->cursor_line < buf->line_count) {
            return bred_project_jump_loc_text(ed, buf->lines[buf->cursor_line].text);
        }
        return false;
    }

    struct BredShellState* st = bred_shell_ensure_state(ed);
    if (!st)
        return false;
    size_t         bidx    = ap ? ap->buffer_idx : 0u;
    BredShellSlot* running = bred_shell_find_slot_for_buf(st, bidx);

    if (alt && input->keys_pressed['p']) {
        const BredMiniHistory* h = &st->history;
        if (h->count > 0) {
            if (st->hist_pos == -1 && buf->line_count > 0) {
                size_t ll  = buf->line_count - 1u;
                char*  cur = bred_buffer_get_range(
                    buf, buf->repl_prompt_line, buf->repl_prompt_col, ll, buf->lines[ll].len, nullptr);
                snprintf(st->hist_draft, sizeof(st->hist_draft), "%.511s", cur ? cur : "");
                free(cur);
                st->hist_pos = (int)h->count - 1;
            } else if (st->hist_pos > 0) {
                st->hist_pos--;
            }
            bred_shell_replace_prompt_input(ed, buf, h->items[st->hist_pos]);
        }
        return true;
    }
    if (alt && input->keys_pressed['n']) {
        const BredMiniHistory* h = &st->history;
        if (st->hist_pos >= 0) {
            if ((size_t)(st->hist_pos + 1) < h->count) {
                st->hist_pos++;
                bred_shell_replace_prompt_input(ed, buf, h->items[st->hist_pos]);
            } else {
                st->hist_pos = -1;
                bred_shell_replace_prompt_input(ed, buf, st->hist_draft);
            }
        }
        return true;
    }
    if (ctrl && input->keys_pressed['a'] && buf->cursor_line == buf->repl_prompt_line) {
        buf->cursor_col = buf->repl_prompt_col;
        buf->goal_col   = buf->cursor_col;
        bred_editor_sync_pane_from_buf(ed);
        return true;
    }
    if (input->keys_pressed[KM_KEY_BACKSPACE] && bred_shell_before_prompt(buf, true)) {
        return true;
    }
    if ((input->keys_pressed[KM_KEY_DELETE] || (ctrl && input->keys_pressed['d'])) &&
        bred_shell_before_prompt(buf, false)) {
        return true;
    }
    if (!ctrl && !alt && !gui && input->keys_pressed[KM_KEY_ENTER]) {
        if (buf->cursor_line < buf->repl_prompt_line && buf->cursor_line < buf->line_count) {
            if (bred_project_jump_loc_text(ed, buf->lines[buf->cursor_line].text))
                return true;
        }
        if (buf->line_count == 0)
            return true;
        size_t ll   = buf->line_count - 1u;
        size_t lc   = buf->lines[ll].len;
        size_t clen = 0;
        char*  cmd  = bred_buffer_get_range(buf, buf->repl_prompt_line, buf->repl_prompt_col, ll, lc, &clen);
        if (!cmd)
            return true;

        if (running && running->write_fd >= 0) {
            char* line = malloc(clen + 2u);
            if (line) {
                memcpy(line, cmd, clen);
                line[clen]      = '\n';
                line[clen + 1]  = '\0';
                ssize_t ignored = write(running->write_fd, line, clen + 1u);
                (void)ignored;
                free(line);
            }
            bred_shell_append_text(ed, bidx, "\n", 1u);
            buf->repl_prompt_line = buf->line_count > 0 ? buf->line_count - 1u : 0u;
            buf->repl_prompt_col  = buf->lines[buf->repl_prompt_line].len;
            free(cmd);
            return true;
        }

        const char* p = cmd;
        while (*p && isspace((unsigned char)*p))
            p++;
        size_t plen = strlen(p);
        while (plen > 0 && isspace((unsigned char)p[plen - 1u]))
            plen--;

        bred_buffer_move_eob(buf);
        if (plen > 0) {
            char* trimmed = malloc(plen + 1u);
            if (trimmed) {
                memcpy(trimmed, p, plen);
                trimmed[plen] = '\0';
                bred_shell_history_push(st, trimmed);
                st->hist_pos = -1;

                if (strcmp(trimmed, "cd") == 0 || strncmp(trimmed, "cd ", 3u) == 0) {
                    const char* arg = trimmed + 2;
                    while (*arg && isspace((unsigned char)*arg))
                        arg++;
                    char target[BRED_PATH_CAP] = {};
                    if (!*arg) {
                        const char* home = getenv("HOME");
                        snprintf(target, sizeof(target), "%.511s", home ? home : ".");
                    } else if (arg[0] == '/') {
                        snprintf(target, sizeof(target), "%.511s", arg);
                    } else {
                        snprintf(target, sizeof(target), "%.255s/%.254s", st->cwd, arg);
                    }
                    struct stat dst = {};
                    if (stat(target, &dst) == 0 && S_ISDIR(dst.st_mode)) {
                        char resolved[BRED_PATH_CAP] = {};
                        if (realpath(target, resolved))
                            snprintf(st->cwd, sizeof(st->cwd), "%.511s", resolved);
                        else
                            snprintf(st->cwd, sizeof(st->cwd), "%.511s", target);
                        bred_shell_append_text(ed, bidx, "\n$ ", 3u);
                    } else {
                        char msg[BRED_PATH_CAP + 40u];
                        snprintf(msg, sizeof(msg), "\ncd: %.256s: No such directory\n$ ", arg);
                        bred_shell_append_text(ed, bidx, msg, strlen(msg));
                    }
                    buf->repl_prompt_line = buf->line_count - 1u;
                    buf->repl_prompt_col  = buf->lines[buf->repl_prompt_line].len;
                } else {
                    bred_shell_append_text(ed, bidx, "\n", 1u);
                    buf->repl_prompt_line = buf->line_count - 1u;
                    buf->repl_prompt_col  = buf->lines[buf->repl_prompt_line].len;
                    if (!bred_shell_spawn_into(ed, bidx, trimmed, st->cwd, true)) {
                        bred_shell_append_text(ed, bidx, "[Failed to spawn command]\n$ ", 28u);
                        buf->repl_prompt_line = buf->line_count - 1u;
                        buf->repl_prompt_col  = buf->lines[buf->repl_prompt_line].len;
                    }
                }
                free(trimmed);
            }
        } else {
            bred_shell_append_text(ed, bidx, "\n$ ", 3u);
            buf->repl_prompt_line = buf->line_count - 1u;
            buf->repl_prompt_col  = buf->lines[buf->repl_prompt_line].len;
        }
        free(cmd);
        bred_editor_sync_pane_from_buf(ed);
        return true;
    }
    return false;
}

bool bred_shell_is_running_for_buffer(const BredEditor* ed, size_t buf_idx) {
    if (!ed || !ed->shells)
        return false;
    return bred_shell_find_slot_for_buf(ed->shells, buf_idx) != nullptr;
}

void bred_shell_on_buffer_killed(BredEditor* ed, size_t killed_idx) {
    if (!ed || !ed->shells)
        return;
    for (size_t i = 0; i < BRED_SHELL_SLOT_CAP; ++i) {
        BredShellSlot* slot = &ed->shells->slots[i];
        if (!slot->active)
            continue;
        if (slot->buf_idx == killed_idx) {
            bred_shell_close_slot(slot, true);
        } else if (slot->buf_idx > killed_idx) {
            slot->buf_idx--;
        }
    }
}

void bred_shell_free(BredEditor* ed) {
    if (!ed || !ed->shells)
        return;
    struct BredShellState* st = ed->shells;
    for (size_t i = 0; i < BRED_SHELL_SLOT_CAP; ++i) {
        bred_shell_close_slot(&st->slots[i], true);
    }
    for (size_t i = 0; i < st->history.count; ++i) {
        free(st->history.items[i]);
    }
    free(st);
    ed->shells = nullptr;
}
