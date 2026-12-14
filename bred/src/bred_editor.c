#include <bred/bred_editor.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char* bred_cstr_dup_n(const char* s, size_t n) {
    char* copy = malloc(n + 1u);
    if (!copy)
        return nullptr;
    if (s && n > 0)
        memcpy(copy, s, n);
    copy[n] = '\0';
    return copy;
}

static const char* BRED_SCRATCH_WELCOME = "; *scratch* - Bred graphical Emacs x summa/scheme\n"
                                          "; Press C-x C-e after an expression to evaluate live!\n"
                                          "\n"
                                          "(define (fact n)\n"
                                          "  (if (<= n 1) 1 (* n (fact (- n 1)))))\n"
                                          "\n"
                                          "(fact 6)\n"
                                          "(+ 20 22)";

static const char* BRED_INIT_SCM =
    "(define (bred/insert! s) (km/host-call \"insert\" s))\n"
    "(define (bred/message! s) (km/host-call \"message\" s))\n"
    "(define (bred/buffer-text) (km/host-call \"buffer-text\"))\n"
    "(define (bred/current-line) (km/host-call \"current-line\"))\n"
    "(define (bred/buffer-name) (km/host-call \"buffer-name\"))\n"
    "(define (bred/point-line) (km/host-call \"point-line\"))\n"
    "(define (bred/point-col) (km/host-call \"point-col\"))\n"
    "(define (bred/line-count) (km/host-call \"line-count\"))\n"
    "(define (bred/goto-line! n) (km/host-call \"goto-line\" (number->string n)))\n"
    "(define (bred/split! mode) (km/host-call \"split\" mode))\n"
    "(define (bred/theme-toggle!) (km/host-call \"theme-toggle\"))\n"
    "(define (bred/define-command! name expr) (km/host-call \"register-command\" (string-append name \":\" expr)))\n"
    "(define (bred/bind-cx! key cmd) (km/host-call \"bind-cx\" (string-append key \":\" cmd)))\n"
    "(define (bred/word-count!)\n"
    "  (let* ((txt (bred/buffer-text)) (len (string-length txt)))\n"
    "    (define (loop i w l in-w)\n"
    "      (if (>= i len)\n"
    "          (bred/message! (string-append \"Words: \" (number->string w) \" Lines: \" (number->string l) \" Chars: "
    "\" "
    "(number->string len)))\n"
    "          (let* ((c (char->integer (string-ref txt i)))\n"
    "                 (ws (or (= c 32) (= c 9) (= c 10) (= c 13)))\n"
    "                 (nl (= c 10)))\n"
    "            (loop (+ i 1) (if (and (not ws) (not in-w)) (+ w 1) w) (if nl (+ l 1) l) (not ws)))))\n"
    "    (loop 0 0 1 #f)))\n"
    "(define (bred/duplicate-line!)\n"
    "  (let ((line (bred/current-line)))\n"
    "    (bred/insert! (string-append \"\\n\" line))\n"
    "    (bred/message! \"Duplicated line\")))\n"
    "(define (bred/insert-banner!)\n"
    "  (bred/insert! \"; === Bred x summa/scheme ===\\n\")\n"
    "  (bred/message! \"Inserted banner\"))\n"
    "(bred/define-command! \"word-count\" \"(bred/word-count!)\")\n"
    "(bred/define-command! \"duplicate-line\" \"(bred/duplicate-line!)\")\n"
    "(bred/define-command! \"insert-banner\" \"(bred/insert-banner!)\")\n"
    "(bred/bind-cx! \"w\" \"word-count\")\n";

static void bred_clamp_pane_cursor(const BredBuffer* buf, BredPane* p) {
    if (!buf || !p || buf->line_count == 0)
        return;
    if (p->cursor_line >= buf->line_count)
        p->cursor_line = buf->line_count - 1u;
    if (p->cursor_col > buf->lines[p->cursor_line].len)
        p->cursor_col = buf->lines[p->cursor_line].len;
    if (p->mark_active) {
        if (p->mark_line >= buf->line_count)
            p->mark_line = buf->line_count - 1u;
        if (p->mark_col > buf->lines[p->mark_line].len)
            p->mark_col = buf->lines[p->mark_line].len;
    }
}

static void bred_sync_buf_from_active_pane(BredEditor* ed) {
    BredPane* p = bred_editor_active_pane(ed);
    if (!p || ed->buffer_count == 0)
        return;
    size_t      idx = p->buffer_idx < ed->buffer_count ? p->buffer_idx : 0;
    BredBuffer* buf = &ed->buffers[idx];
    if (idx == ed->synced_buf_idx &&
        (buf->cursor_line != ed->synced_cursor_line || buf->cursor_col != ed->synced_cursor_col)) {
        p->cursor_line = buf->cursor_line;
        p->cursor_col  = buf->cursor_col;
        p->goal_col    = buf->goal_col;
    } else {
        buf->cursor_line = p->cursor_line;
        buf->cursor_col  = p->cursor_col;
        buf->goal_col    = p->goal_col;
    }
    bred_clamp_pane_cursor(buf, p);
    buf->cursor_line       = p->cursor_line;
    buf->cursor_col        = p->cursor_col;
    ed->synced_buf_idx     = idx;
    ed->synced_cursor_line = buf->cursor_line;
    ed->synced_cursor_col  = buf->cursor_col;
}

static void bred_sync_active_pane_from_buf(BredEditor* ed) {
    BredPane* p = bred_editor_active_pane(ed);
    if (!p || ed->buffer_count == 0)
        return;
    size_t      idx          = p->buffer_idx < ed->buffer_count ? p->buffer_idx : 0;
    BredBuffer* buf          = &ed->buffers[idx];
    p->cursor_line           = buf->cursor_line;
    p->cursor_col            = buf->cursor_col;
    p->goal_col              = buf->goal_col;
    p->ensure_cursor_visible = true;
    bred_clamp_pane_cursor(buf, p);
    ed->synced_buf_idx     = idx;
    ed->synced_cursor_line = p->cursor_line;
    ed->synced_cursor_col  = p->cursor_col;
}

static void bred_load_pane_into_buf(BredEditor* ed) {
    BredPane* p = bred_editor_active_pane(ed);
    if (!p || ed->buffer_count == 0)
        return;
    size_t      idx = p->buffer_idx < ed->buffer_count ? p->buffer_idx : 0;
    BredBuffer* buf = &ed->buffers[idx];
    bred_clamp_pane_cursor(buf, p);
    buf->cursor_line       = p->cursor_line;
    buf->cursor_col        = p->cursor_col;
    buf->goal_col          = p->goal_col;
    ed->synced_buf_idx     = idx;
    ed->synced_cursor_line = p->cursor_line;
    ed->synced_cursor_col  = p->cursor_col;
}

static void bred_adjust_other_panes(BredEditor* ed,
                                    size_t      buf_idx,
                                    size_t      before_lines,
                                    size_t      before_line,
                                    size_t      before_col,
                                    size_t      before_line_len) {
    if (!ed || buf_idx >= ed->buffer_count)
        return;
    const BredBuffer* buf    = &ed->buffers[buf_idx];
    const BredPane*   active = bred_editor_active_pane(ed);
    for (size_t i = 0; i < ed->pane_count; ++i) {
        BredPane* p = &ed->panes[i];
        if (p == active || p->buffer_idx != buf_idx)
            continue;
        if (buf->line_count > before_lines) {
            size_t dl = buf->line_count - before_lines;
            if (p->cursor_line > before_line) {
                p->cursor_line += dl;
            } else if (p->cursor_line == before_line && p->cursor_col >= before_col) {
                p->cursor_line += dl;
                p->cursor_col = p->cursor_col - before_col + buf->cursor_col;
            }
        } else if (buf->line_count < before_lines) {
            size_t dl = before_lines - buf->line_count;
            if (p->cursor_line > before_line + dl) {
                p->cursor_line -= dl;
            } else if (p->cursor_line > before_line) {
                p->cursor_line = buf->cursor_line;
                p->cursor_col  = buf->cursor_col;
            }
        } else if (before_line < buf->line_count && p->cursor_line == before_line && p->cursor_col >= before_col) {
            long dc = (long)buf->lines[before_line].len - (long)before_line_len;
            long nc = (long)p->cursor_col + dc;
            if (nc < 0)
                nc = 0;
            p->cursor_col = (size_t)nc;
        }
        bred_clamp_pane_cursor(buf, p);
    }
}

static size_t bred_find_pane_index_by_id(const BredEditor* ed, size_t pane_id) {
    for (size_t i = 0; i < ed->pane_count; ++i) {
        if (ed->panes[i].id == pane_id)
            return i;
    }
    return 0;
}

static bool bred_buffers_ensure_cap(BredEditor* ed, size_t need) {
    if (need <= ed->buffer_cap)
        return true;
    size_t next = ed->buffer_cap ? ed->buffer_cap * 2u : 8u;
    while (next < need)
        next *= 2u;
    BredBuffer* grown = realloc(ed->buffers, next * sizeof(BredBuffer));
    if (!grown)
        return false;
    ed->buffers    = grown;
    ed->buffer_cap = next;
    return true;
}

static bool bred_panes_ensure_cap(BredEditor* ed, size_t need) {
    if (need <= ed->pane_cap)
        return true;
    size_t next = ed->pane_cap ? ed->pane_cap * 2u : 8u;
    while (next < need)
        next *= 2u;
    BredPane* grown = realloc(ed->panes, next * sizeof(BredPane));
    if (!grown)
        return false;
    ed->panes    = grown;
    ed->pane_cap = next;
    return true;
}

BredPane* bred_editor_active_pane(BredEditor* ed) {
    if (!ed || ed->pane_count == 0)
        return nullptr;
    if (ed->active_pane >= ed->pane_count)
        ed->active_pane = 0;
    return &ed->panes[ed->active_pane];
}

void bred_editor_ensure_layout(BredEditor* ed) {
    if (!ed || !ed->split_root)
        return;
    float       w      = ed->engine ? (float)ed->engine->width : 900.0f;
    float       h      = ed->engine ? (float)ed->engine->height : 600.0f;
    const float echo_h = 24.0f;
    KmRect      work   = {0.0f, 0.0f, w, h > echo_h ? h - echo_h : h};
    bred_split_layout(ed->split_root, work, ed->panes, ed->pane_count);
}

bool bred_editor_split_window(BredEditor* ed, BredSplitDir dir) {
    if (!ed || dir == BRED_SPLIT_LEAF || ed->pane_count == 0)
        return false;
    bred_sync_buf_from_active_pane(ed);
    if (!bred_panes_ensure_cap(ed, ed->pane_count + 1u))
        return false;
    BredPane src    = ed->panes[ed->active_pane];
    size_t   new_id = ed->next_pane_id++;
    if (!bred_split_leaf(ed->split_root, src.id, dir, new_id))
        return false;
    BredPane np                 = src;
    np.id                       = new_id;
    np.mark_active              = false;
    ed->panes[ed->pane_count++] = np;
    bred_editor_ensure_layout(ed);
    return true;
}

bool bred_editor_delete_window(BredEditor* ed) {
    if (!ed || ed->pane_count <= 1u) {
        if (ed)
            snprintf(ed->echo, sizeof(ed->echo), "Attempt to delete sole ordinary window");
        return false;
    }
    bred_sync_buf_from_active_pane(ed);
    size_t target_id   = ed->panes[ed->active_pane].id;
    size_t fallback_id = 0;
    if (!bred_split_delete_leaf(&ed->split_root, target_id, &fallback_id))
        return false;
    if (ed->active_pane + 1u < ed->pane_count) {
        memmove(&ed->panes[ed->active_pane],
                &ed->panes[ed->active_pane + 1u],
                (ed->pane_count - ed->active_pane - 1u) * sizeof(BredPane));
    }
    ed->pane_count--;
    ed->active_pane = bred_find_pane_index_by_id(ed, fallback_id);
    bred_load_pane_into_buf(ed);
    bred_editor_ensure_layout(ed);
    return true;
}

bool bred_editor_delete_other_windows(BredEditor* ed) {
    if (!ed || ed->pane_count == 0)
        return false;
    bred_sync_buf_from_active_pane(ed);
    BredPane keep = ed->panes[ed->active_pane];
    if (!bred_split_keep_only(&ed->split_root, keep.id))
        return false;
    ed->panes[0]    = keep;
    ed->pane_count  = 1;
    ed->active_pane = 0;
    bred_load_pane_into_buf(ed);
    bred_editor_ensure_layout(ed);
    return true;
}

bool bred_editor_other_window(BredEditor* ed) {
    if (!ed || ed->pane_count <= 1u || !ed->split_root)
        return false;
    bred_sync_buf_from_active_pane(ed);
    size_t* order = malloc(ed->pane_count * sizeof(size_t));
    if (!order)
        return false;
    size_t n      = bred_split_collect_order(ed->split_root, order, ed->pane_count);
    size_t cur_id = ed->panes[ed->active_pane].id;
    size_t pos    = 0;
    for (size_t i = 0; i < n; ++i) {
        if (order[i] == cur_id) {
            pos = (i + 1u) % n;
            break;
        }
    }
    size_t next_id = n > 0 ? order[pos] : cur_id;
    free(order);
    ed->active_pane = bred_find_pane_index_by_id(ed, next_id);
    bred_load_pane_into_buf(ed);
    return true;
}

bool bred_editor_switch_to_buffer_idx(BredEditor* ed, size_t idx) {
    if (!ed || idx >= ed->buffer_count)
        return false;
    BredPane* ap = bred_editor_active_pane(ed);
    if (!ap)
        return false;
    ap->buffer_idx  = idx;
    ap->cursor_line = ed->buffers[idx].cursor_line;
    ap->cursor_col  = ed->buffers[idx].cursor_col;
    ap->goal_col    = ed->buffers[idx].goal_col;
    ap->scroll_line = 0;
    ap->scroll_col  = 0;
    ap->mark_active = false;
    bred_load_pane_into_buf(ed);
    return true;
}

bool bred_editor_kill_buffer(BredEditor* ed, size_t idx) {
    if (!ed || idx >= ed->buffer_count)
        return false;
    bred_buffer_free(&ed->buffers[idx]);
    if (idx + 1u < ed->buffer_count) {
        memmove(&ed->buffers[idx], &ed->buffers[idx + 1u], (ed->buffer_count - idx - 1u) * sizeof(BredBuffer));
    }
    ed->buffer_count--;
    if (ed->buffer_count == 0) {
        if (!bred_buffers_ensure_cap(ed, 1u) || !bred_buffer_init(&ed->buffers[0], "*scratch*"))
            return false;
        ed->buffer_count = 1;
    }
    for (size_t i = 0; i < ed->pane_count; ++i) {
        BredPane* p = &ed->panes[i];
        if (p->buffer_idx == idx) {
            p->buffer_idx  = 0;
            p->cursor_line = 0;
            p->cursor_col  = 0;
            p->goal_col    = 0;
            p->scroll_line = 0;
            p->scroll_col  = 0;
            p->mark_active = false;
        } else if (p->buffer_idx > idx) {
            p->buffer_idx--;
        }
        bred_clamp_pane_cursor(&ed->buffers[p->buffer_idx], p);
    }
    if (ed->help_prev_buffer_idx == idx)
        ed->help_prev_buffer_idx = 0;
    else if (ed->help_prev_buffer_idx > idx)
        ed->help_prev_buffer_idx--;
    bred_load_pane_into_buf(ed);
    return true;
}

bool bred_show_help_text(BredEditor* ed, char* owned_text) {
    if (!ed || !owned_text)
        return false;
    size_t hidx = bred_editor_find_or_create_buffer(ed, "*help*");
    if (hidx == BRED_INVALID_IDX) {
        free(owned_text);
        return false;
    }
    BredPane* ap = bred_editor_active_pane(ed);
    if (ap && ap->buffer_idx != hidx)
        ed->help_prev_buffer_idx = ap->buffer_idx;

    BredBuffer* hbuf = &ed->buffers[hidx];
    hbuf->read_only  = false;
    bred_buffer_set_text(hbuf, owned_text);
    hbuf->read_only = true;
    hbuf->dirty     = false;
    free(owned_text);

    return bred_editor_switch_to_buffer_idx(ed, hidx);
}

/* ── Built-in Commands ─────────────────────────────────────────────────────── */

static bool bred_cmd_forward_char(BredEditor* ed) {
    bred_buffer_move(bred_editor_active_buffer(ed), 0, 1);
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_backward_char(BredEditor* ed) {
    bred_buffer_move(bred_editor_active_buffer(ed), 0, -1);
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_next_line(BredEditor* ed) {
    bred_buffer_move(bred_editor_active_buffer(ed), 1, 0);
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_previous_line(BredEditor* ed) {
    bred_buffer_move(bred_editor_active_buffer(ed), -1, 0);
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_bol(BredEditor* ed) {
    bred_buffer_move_bol(bred_editor_active_buffer(ed));
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_eol(BredEditor* ed) {
    bred_buffer_move_eol(bred_editor_active_buffer(ed));
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_bob(BredEditor* ed) {
    bred_buffer_move_bob(bred_editor_active_buffer(ed));
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_eob(BredEditor* ed) {
    bred_buffer_move_eob(bred_editor_active_buffer(ed));
    bred_sync_active_pane_from_buf(ed);
    return true;
}
static bool bred_cmd_delete_char(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }
    bool ok = bred_buffer_delete_char(buf, true);
    bred_sync_active_pane_from_buf(ed);
    return ok;
}
static bool bred_cmd_backspace(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }
    bool ok = bred_buffer_backspace(buf, true);
    bred_sync_active_pane_from_buf(ed);
    return ok;
}
static bool bred_cmd_kill_line(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }
    char* killed = bred_buffer_kill_line(buf, true);
    if (killed) {
        free(ed->kill_ring);
        ed->kill_ring = killed;
    }
    bred_sync_active_pane_from_buf(ed);
    return killed != nullptr;
}
static bool bred_cmd_yank(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }
    if (!ed->kill_ring)
        return false;
    bool ok = bred_buffer_insert_text(buf, ed->kill_ring, strlen(ed->kill_ring), true);
    bred_sync_active_pane_from_buf(ed);
    return ok;
}
static bool bred_cmd_newline(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }
    bool ok = bred_buffer_insert_char(buf, '\n', true);
    bred_sync_active_pane_from_buf(ed);
    return ok;
}
static bool bred_cmd_indent_tab(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        return false;
    }
    bool ok = bred_buffer_insert_text(buf, "  ", 2, true);
    bred_sync_active_pane_from_buf(ed);
    return ok;
}
static bool bred_cmd_undo(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && bred_buffer_undo(buf)) {
        bred_sync_active_pane_from_buf(ed);
        snprintf(ed->echo, sizeof(ed->echo), "Undo!");
        return true;
    }
    snprintf(ed->echo, sizeof(ed->echo), "No further undo information");
    return false;
}
static bool bred_cmd_redo(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && bred_buffer_redo(buf)) {
        bred_sync_active_pane_from_buf(ed);
        snprintf(ed->echo, sizeof(ed->echo), "Redo!");
        return true;
    }
    snprintf(ed->echo, sizeof(ed->echo), "No further redo information");
    return false;
}
static bool bred_cmd_eval_buffer(BredEditor* ed) {
    return bred_editor_eval_buffer(ed);
}
static bool bred_cmd_eval_last_sexp(BredEditor* ed) {
    return bred_editor_eval_before_point(ed);
}
static bool bred_cmd_split_below(BredEditor* ed) {
    if (bred_editor_split_window(ed, BRED_SPLIT_BELOW)) {
        snprintf(ed->echo, sizeof(ed->echo), "Split window below");
        return true;
    }
    return false;
}
static bool bred_cmd_split_right(BredEditor* ed) {
    if (bred_editor_split_window(ed, BRED_SPLIT_RIGHT)) {
        snprintf(ed->echo, sizeof(ed->echo), "Split window right");
        return true;
    }
    return false;
}
static bool bred_cmd_delete_window(BredEditor* ed) {
    return bred_editor_delete_window(ed);
}
static bool bred_cmd_delete_other_windows(BredEditor* ed) {
    if (bred_editor_delete_other_windows(ed)) {
        snprintf(ed->echo, sizeof(ed->echo), "Deleted other windows");
        return true;
    }
    return false;
}
static bool bred_cmd_other_window(BredEditor* ed) {
    return bred_editor_other_window(ed);
}
static bool bred_cmd_enlarge_window(BredEditor* ed) {
    BredPane* ap = bred_editor_active_pane(ed);
    if (ap && bred_split_resize(ed->split_root, ap->id, BRED_SPLIT_BELOW, 0.05f)) {
        bred_editor_ensure_layout(ed);
        return true;
    }
    return false;
}
static bool bred_cmd_enlarge_window_h(BredEditor* ed) {
    BredPane* ap = bred_editor_active_pane(ed);
    if (ap && bred_split_resize(ed->split_root, ap->id, BRED_SPLIT_RIGHT, 0.05f)) {
        bred_editor_ensure_layout(ed);
        return true;
    }
    return false;
}
static bool bred_cmd_shrink_window_h(BredEditor* ed) {
    BredPane* ap = bred_editor_active_pane(ed);
    if (ap && bred_split_resize(ed->split_root, ap->id, BRED_SPLIT_RIGHT, -0.05f)) {
        bred_editor_ensure_layout(ed);
        return true;
    }
    return false;
}
static bool bred_cmd_balance_windows(BredEditor* ed) {
    bred_split_balance(ed->split_root);
    bred_editor_ensure_layout(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Balanced windows");
    return true;
}
static bool bred_cmd_theme_toggle(BredEditor* ed) {
    ed->dark_theme = !ed->dark_theme;
    snprintf(ed->echo, sizeof(ed->echo), "Theme: %s", ed->dark_theme ? "dark" : "light");
    return true;
}
static bool bred_cmd_save_buffer(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && bred_buffer_save_file(buf, nullptr)) {
        snprintf(ed->echo, sizeof(ed->echo), "Saved %.200s", buf->path);
        return true;
    }
    snprintf(ed->echo, sizeof(ed->echo), "No file path on buffer");
    return false;
}
static bool bred_cmd_write_file(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    bred_minibuffer_open(ed, BRED_MINI_WRITE_FILE, buf ? buf->path : "");
    return true;
}
static bool bred_cmd_revert_buffer(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf || !buf->path[0]) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer has no file on disk");
        return false;
    }
    char path_copy[BRED_PATH_CAP];
    snprintf(path_copy, sizeof(path_copy), "%.511s", buf->path);
    bool was_ro    = buf->read_only;
    buf->read_only = false;
    bool ok        = bred_buffer_load_file(buf, path_copy);
    buf->read_only = was_ro;
    if (!ok) {
        snprintf(ed->echo, sizeof(ed->echo), "Failed to revert %.200s", path_copy);
        return false;
    }
    BredPane* ap      = bred_editor_active_pane(ed);
    size_t    buf_idx = ap ? ap->buffer_idx : 0;
    for (size_t i = 0; i < ed->pane_count; ++i) {
        if (ed->panes[i].buffer_idx == buf_idx)
            bred_clamp_pane_cursor(buf, &ed->panes[i]);
    }
    bred_load_pane_into_buf(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Reverted %.200s", path_copy);
    return true;
}
static bool bred_cmd_read_only_mode(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf)
        return false;
    buf->read_only = !buf->read_only;
    snprintf(ed->echo, sizeof(ed->echo), "Read-only mode %s", buf->read_only ? "enabled" : "disabled");
    return true;
}
static bool bred_cmd_kill_buffer(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_KILL_BUFFER, "");
    return true;
}
static bool bred_cmd_list_buffers(BredEditor* ed) {
    size_t bidx = bred_editor_find_or_create_buffer(ed, "*buffers*");
    if (bidx == BRED_INVALID_IDX)
        return false;
    BredPane* ap = bred_editor_active_pane(ed);
    if (ap && ap->buffer_idx != bidx)
        ed->help_prev_buffer_idx = ap->buffer_idx;

    size_t cap = 256u + ed->buffer_count * 640u;
    char*  txt = malloc(cap);
    if (!txt)
        return false;
    size_t pos = 0;
    int    w   = snprintf(txt, cap, "; *buffers* - Active Buffers (press 'q' to close)\n\n");
    if (w > 0)
        pos += (size_t)w;
    w = snprintf(txt + pos, cap - pos, "%-3s %-24s %7s  %s\n", "MR", "Buffer", "Lines", "Path");
    if (w > 0 && pos + (size_t)w < cap)
        pos += (size_t)w;
    w = snprintf(txt + pos, cap - pos, "%-3s %-24s %7s  %s\n", "--", "------", "-----", "----");
    if (w > 0 && pos + (size_t)w < cap)
        pos += (size_t)w;
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        const BredBuffer* b = &ed->buffers[i];
        char              mr[4];
        mr[0] = b->dirty ? '*' : ' ';
        mr[1] = b->read_only ? '%' : ' ';
        mr[2] = '\0';
        w     = snprintf(txt + pos,
                         cap - pos,
                         "%-3s %-24.24s %7zu  %.240s\n",
                         mr,
                         b->name,
                         b->line_count,
                         b->path[0] ? b->path : "(none)");
        if (w > 0 && pos + (size_t)w < cap)
            pos += (size_t)w;
    }

    BredBuffer* lbuf = &ed->buffers[bidx];
    lbuf->read_only  = false;
    bred_buffer_set_text(lbuf, txt);
    lbuf->read_only = true;
    lbuf->dirty     = false;
    free(txt);

    snprintf(ed->echo, sizeof(ed->echo), "Listed %zu buffers (*buffers*)", ed->buffer_count);
    return bred_editor_switch_to_buffer_idx(ed, bidx);
}
static bool bred_cmd_find_file(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_FIND_FILE, "");
    return true;
}
static bool bred_cmd_switch_buffer(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_SWITCH_BUFFER, "");
    return true;
}
static bool bred_cmd_mx(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_MX, "");
    return true;
}
static bool bred_cmd_quit_editor(BredEditor* ed) {
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        if (ed->buffers[i].path[0] != '\0' && ed->buffers[i].dirty) {
            bred_minibuffer_open(ed, BRED_MINI_CONFIRM_QUIT, "");
            return true;
        }
    }
    ed->quit_requested = true;
    return true;
}
static bool bred_cmd_keyboard_quit(BredEditor* ed) {
    ed->has_prefix    = false;
    ed->prefix_cx     = false;
    ed->mini_mode     = BRED_MINI_NONE;
    ed->mini_input[0] = '\0';
    ed->mini_cursor   = 0;
    bred_minibuffer_clear_candidates(ed);
    snprintf(ed->echo, sizeof(ed->echo), "Quit");
    return true;
}
static bool bred_cmd_quit_window(BredEditor* ed) {
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf || !buf->read_only)
        return false;
    size_t target = ed->help_prev_buffer_idx < ed->buffer_count ? ed->help_prev_buffer_idx : 0;
    if (&ed->buffers[target] == buf)
        target = 0;
    bred_editor_switch_to_buffer_idx(ed, target);
    snprintf(ed->echo, sizeof(ed->echo), "Buffer: %.200s", ed->buffers[target].name);
    return true;
}
static bool bred_cmd_help_menu(BredEditor* ed) {
    char* txt = bred_help_build_menu(ed->cmds, ed->cmd_count, ed->binds, ed->bind_count);
    snprintf(ed->echo, sizeof(ed->echo), "Help menu (*help*) - press 'q' to close");
    return bred_show_help_text(ed, txt);
}
static bool bred_cmd_describe_bindings(BredEditor* ed) {
    char* txt = bred_help_build_bindings(ed->cmds, ed->cmd_count, ed->binds, ed->bind_count);
    snprintf(ed->echo, sizeof(ed->echo), "Active keybindings (*help*)");
    return bred_show_help_text(ed, txt);
}
static bool bred_cmd_describe_key(BredEditor* ed) {
    ed->describe_key_mode       = true;
    ed->describe_key_has_prefix = false;
    snprintf(ed->echo, sizeof(ed->echo), "Describe key: ");
    return true;
}
static bool bred_cmd_describe_command(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_DESCRIBE_CMD, "");
    return true;
}
static bool bred_cmd_apropos(BredEditor* ed) {
    bred_minibuffer_open(ed, BRED_MINI_APROPOS, "");
    return true;
}

static void bred_register_builtins(BredEditor* ed) {
    struct Reg {
        const char*   name;
        const char*   cat;
        const char*   doc;
        BredCommandFn fn;
    };
    static const struct Reg REGS[] = {
        {"forward-char", "Navigation", "Move cursor forward one character", bred_cmd_forward_char},
        {"backward-char", "Navigation", "Move cursor backward one character", bred_cmd_backward_char},
        {"next-line", "Navigation", "Move cursor down one line", bred_cmd_next_line},
        {"previous-line", "Navigation", "Move cursor up one line", bred_cmd_previous_line},
        {"move-beginning-of-line", "Navigation", "Move cursor to start of line", bred_cmd_bol},
        {"move-end-of-line", "Navigation", "Move cursor to end of line", bred_cmd_eol},
        {"beginning-of-buffer", "Navigation", "Move cursor to start of buffer", bred_cmd_bob},
        {"end-of-buffer", "Navigation", "Move cursor to end of buffer", bred_cmd_eob},
        {"delete-char", "Editing", "Delete character under cursor", bred_cmd_delete_char},
        {"backward-delete-char", "Editing", "Delete character before cursor", bred_cmd_backspace},
        {"kill-line", "Editing", "Kill rest of line to kill ring", bred_cmd_kill_line},
        {"yank", "Editing", "Insert most recently killed text", bred_cmd_yank},
        {"newline", "Editing", "Insert a newline at cursor", bred_cmd_newline},
        {"indent-tab", "Editing", "Insert indentation spaces", bred_cmd_indent_tab},
        {"undo", "Editing", "Undo the previous edit step", bred_cmd_undo},
        {"redo", "Editing", "Redo the previously undone edit step", bred_cmd_redo},
        {"split-window-below", "Windows", "Split active pane top and bottom", bred_cmd_split_below},
        {"split-below", "Windows", "Alias for split-window-below", bred_cmd_split_below},
        {"split-window-right", "Windows", "Split active pane side by side", bred_cmd_split_right},
        {"split-right", "Windows", "Alias for split-window-right", bred_cmd_split_right},
        {"delete-window", "Windows", "Delete the active window pane", bred_cmd_delete_window},
        {"delete-other-windows", "Windows", "Make the active window fill the frame", bred_cmd_delete_other_windows},
        {"other-window", "Windows", "Select the next window pane", bred_cmd_other_window},
        {"enlarge-window", "Windows", "Grow active pane vertically", bred_cmd_enlarge_window},
        {"enlarge-window-horizontally", "Windows", "Grow active pane horizontally", bred_cmd_enlarge_window_h},
        {"shrink-window-horizontally", "Windows", "Shrink active pane horizontally", bred_cmd_shrink_window_h},
        {"balance-windows", "Windows", "Rebalance split tree ratios evenly", bred_cmd_balance_windows},
        {"find-file", "Buffers & Files", "Open a file into a buffer", bred_cmd_find_file},
        {"switch-to-buffer", "Buffers & Files", "Switch to or create a named buffer", bred_cmd_switch_buffer},
        {"kill-buffer", "Buffers & Files", "Close a buffer by name", bred_cmd_kill_buffer},
        {"list-buffers", "Buffers & Files", "List all open buffers in *buffers*", bred_cmd_list_buffers},
        {"save-buffer", "Buffers & Files", "Save active buffer to disk", bred_cmd_save_buffer},
        {"write-file", "Buffers & Files", "Save active buffer to a new file path", bred_cmd_write_file},
        {"revert-buffer", "Buffers & Files", "Reload active buffer from disk", bred_cmd_revert_buffer},
        {"read-only-mode", "Buffers & Files", "Toggle read-only protection on active buffer", bred_cmd_read_only_mode},
        {"save-buffers-kill-terminal",
         "Buffers & Files",
         "Exit Bred editor (prompt if unsaved)",
         bred_cmd_quit_editor},
        {"quit-window", "Buffers & Files", "Close read-only help or list buffer", bred_cmd_quit_window},
        {"eval-last-sexp", "Scheme", "Evaluate s-expression before point", bred_cmd_eval_last_sexp},
        {"eval-buffer", "Scheme", "Evaluate entire active buffer as Scheme", bred_cmd_eval_buffer},
        {"execute-extended-command", "Scheme", "Run a named command via minibuffer", bred_cmd_mx},
        {"help-menu", "Help", "Open categorized Bred quick-reference help", bred_cmd_help_menu},
        {"describe-bindings", "Help", "List all active keybindings and docstrings", bred_cmd_describe_bindings},
        {"describe-key", "Help", "Inspect the command bound to next key chord", bred_cmd_describe_key},
        {"describe-command", "Help", "Show docstring and bindings for a command", bred_cmd_describe_command},
        {"apropos-command", "Help", "Search commands matching a substring", bred_cmd_apropos},
        {"theme-toggle", "Help", "Toggle between dark and light UI themes", bred_cmd_theme_toggle},
        {"keyboard-quit", "Help", "Cancel current prefix or minibuffer action", bred_cmd_keyboard_quit},
    };
    for (size_t i = 0; i < sizeof(REGS) / sizeof(REGS[0]); ++i) {
        bred_cmd_register(&ed->cmds, &ed->cmd_count, &ed->cmd_cap, REGS[i].name, REGS[i].cat, REGS[i].doc, REGS[i].fn);
    }
}

static void bred_register_default_bindings(BredEditor* ed) {
    struct Bind {
        const char* spec;
        const char* cmd;
    };
    static const struct Bind BINDS[] = {
        {"C-f", "forward-char"},
        {"C-b", "backward-char"},
        {"C-n", "next-line"},
        {"C-p", "previous-line"},
        {"C-a", "move-beginning-of-line"},
        {"C-e", "move-end-of-line"},
        {"M-<", "beginning-of-buffer"},
        {"M->", "end-of-buffer"},
        {"Right", "forward-char"},
        {"Left", "backward-char"},
        {"Down", "next-line"},
        {"Up", "previous-line"},
        {"Home", "move-beginning-of-line"},
        {"End", "move-end-of-line"},
        {"C-d", "delete-char"},
        {"Delete", "delete-char"},
        {"Backspace", "backward-delete-char"},
        {"C-k", "kill-line"},
        {"C-y", "yank"},
        {"RET", "newline"},
        {"TAB", "indent-tab"},
        {"C-/", "undo"},
        {"C-_", "undo"},
        {"Cmd-z", "undo"},
        {"C-?", "redo"},
        {"M-_", "redo"},
        {"Cmd-S-z", "redo"},
        {"C-g", "keyboard-quit"},
        {"M-x", "execute-extended-command"},
        {"C-x C-e", "eval-last-sexp"},
        {"C-x C-s", "save-buffer"},
        {"C-x C-w", "write-file"},
        {"C-x C-q", "read-only-mode"},
        {"C-x C-c", "save-buffers-kill-terminal"},
        {"C-x C-f", "find-file"},
        {"C-x C-b", "list-buffers"},
        {"C-x b", "switch-to-buffer"},
        {"C-x k", "kill-buffer"},
        {"C-x 0", "delete-window"},
        {"C-x 1", "delete-other-windows"},
        {"C-x 2", "split-window-below"},
        {"C-x 3", "split-window-right"},
        {"C-x o", "other-window"},
        {"C-x ^", "enlarge-window"},
        {"C-x }", "enlarge-window-horizontally"},
        {"C-x {", "shrink-window-horizontally"},
        {"C-x +", "balance-windows"},
        {"C-h ?", "help-menu"},
        {"C-h h", "help-menu"},
        {"F1", "help-menu"},
        {"C-h b", "describe-bindings"},
        {"C-h k", "describe-key"},
        {"C-h f", "describe-command"},
        {"C-h a", "apropos-command"},
    };
    for (size_t i = 0; i < sizeof(BINDS) / sizeof(BINDS[0]); ++i) {
        bred_keymap_bind_str(&ed->binds, &ed->bind_count, &ed->bind_cap, BINDS[i].spec, BINDS[i].cmd);
    }
}

static bool bred_host_dispatch(const char* cmd, const char* arg, char* out, size_t out_cap, void* userdata) {
    BredEditor* ed = userdata;
    if (!ed || !cmd)
        return false;
    bred_sync_buf_from_active_pane(ed);
    BredBuffer* buf     = bred_editor_active_buffer(ed);
    BredPane*   ap      = bred_editor_active_pane(ed);
    size_t      buf_idx = ap ? ap->buffer_idx : 0;

    if (strcmp(cmd, "insert") == 0) {
        if (!buf)
            return false;
        if (buf->read_only) {
            snprintf(out, out_cap, "buffer is read-only");
            return false;
        }
        size_t blines = buf->line_count;
        size_t bline  = buf->cursor_line;
        size_t bcol   = buf->cursor_col;
        size_t bllen  = buf->lines[bline].len;
        bred_buffer_insert_text(buf, arg, strlen(arg), true);
        bred_sync_active_pane_from_buf(ed);
        bred_adjust_other_panes(ed, buf_idx, blines, bline, bcol, bllen);
        snprintf(out, out_cap, "ok");
        return true;
    }
    if (strcmp(cmd, "message") == 0) {
        snprintf(ed->echo, sizeof(ed->echo), "%.240s", arg);
        bred_editor_log(ed, ed->echo);
        snprintf(out, out_cap, "%.240s", ed->echo);
        return true;
    }
    if (strcmp(cmd, "buffer-text") == 0) {
        if (!buf)
            return false;
        size_t len = 0;
        char*  txt = bred_buffer_to_string(buf, &len);
        snprintf(out, out_cap, "%s", txt ? txt : "");
        free(txt);
        return true;
    }
    if (strcmp(cmd, "current-line") == 0) {
        if (!buf || buf->line_count == 0)
            return false;
        snprintf(out, out_cap, "%s", buf->lines[buf->cursor_line].text);
        return true;
    }
    if (strcmp(cmd, "buffer-name") == 0) {
        snprintf(out, out_cap, "%s", buf ? buf->name : "");
        return true;
    }
    if (strcmp(cmd, "point-line") == 0) {
        snprintf(out, out_cap, "%zu", buf ? (buf->cursor_line + 1u) : 1u);
        return true;
    }
    if (strcmp(cmd, "point-col") == 0) {
        snprintf(out, out_cap, "%zu", buf ? buf->cursor_col : 0u);
        return true;
    }
    if (strcmp(cmd, "line-count") == 0) {
        snprintf(out, out_cap, "%zu", buf ? buf->line_count : 0u);
        return true;
    }
    if (strcmp(cmd, "goto-line") == 0) {
        if (!buf || buf->line_count == 0)
            return false;
        size_t target = (size_t)strtoul(arg, nullptr, 10);
        if (target > 0)
            target--;
        if (target >= buf->line_count)
            target = buf->line_count - 1u;
        buf->cursor_line = target;
        buf->cursor_col  = 0;
        buf->goal_col    = 0;
        bred_sync_active_pane_from_buf(ed);
        snprintf(out, out_cap, "%zu", target + 1u);
        return true;
    }
    if (strcmp(cmd, "split") == 0) {
        if (strcmp(arg, "horizontal") == 0 || strcmp(arg, "right") == 0)
            bred_editor_split_window(ed, BRED_SPLIT_RIGHT);
        else if (strcmp(arg, "vertical") == 0 || strcmp(arg, "below") == 0)
            bred_editor_split_window(ed, BRED_SPLIT_BELOW);
        else
            bred_editor_delete_other_windows(ed);
        snprintf(out, out_cap, "ok");
        return true;
    }
    if (strcmp(cmd, "theme-toggle") == 0) {
        ed->dark_theme = !ed->dark_theme;
        snprintf(out, out_cap, "%s", ed->dark_theme ? "dark" : "light");
        return true;
    }
    if (strcmp(cmd, "register-command") == 0) {
        const char* sep = strchr(arg, ':');
        if (!sep || sep == arg) {
            snprintf(out, out_cap, "register-command expects name:expr");
            return false;
        }
        size_t nlen = (size_t)(sep - arg);
        char   cname[64];
        if (nlen >= sizeof(cname))
            nlen = sizeof(cname) - 1u;
        memcpy(cname, arg, nlen);
        cname[nlen]      = '\0';
        const char* rest = sep + 1;
        const char* doc  = strchr(rest, '\x1f');
        if (doc) {
            char* expr_part = bred_cstr_dup_n(rest, (size_t)(doc - rest));
            bred_cmd_register_scheme(
                &ed->cmds, &ed->cmd_count, &ed->cmd_cap, cname, expr_part ? expr_part : "", doc + 1);
            free(expr_part);
        } else {
            bred_cmd_register_scheme(&ed->cmds, &ed->cmd_count, &ed->cmd_cap, cname, rest, nullptr);
        }
        snprintf(out, out_cap, "ok");
        return true;
    }
    if (strcmp(cmd, "bind-cx") == 0) {
        const char* sep = strchr(arg, ':');
        if (!sep || sep == arg) {
            snprintf(out, out_cap, "bind-cx expects key:command");
            return false;
        }
        char spec[16];
        snprintf(spec, sizeof(spec), "C-x %c", (unsigned char)arg[0]);
        bred_keymap_bind_str(&ed->binds, &ed->bind_count, &ed->bind_cap, spec, sep + 1);
        snprintf(out, out_cap, "ok");
        return true;
    }
    snprintf(out, out_cap, "unknown host command: %.64s", cmd);
    return false;
}

bool bred_editor_init(BredEditor* ed, KmEngine* engine) {
    if (!ed || !engine)
        return false;
    memset(ed, 0, sizeof(*ed));
    ed->engine       = engine;
    ed->dark_theme   = true;
    ed->next_pane_id = 1;

    if (!bred_buffers_ensure_cap(ed, 8u))
        return false;

    if (!bred_buffer_init(&ed->buffers[0], "*scratch*")) {
        bred_editor_free(ed);
        return false;
    }
    ed->buffer_count = 1;
    bred_buffer_set_text(&ed->buffers[0], BRED_SCRATCH_WELCOME);
    ed->buffers[0].cursor_line = 6;
    bred_buffer_move_eol(&ed->buffers[0]);

    if (!bred_buffer_init(&ed->buffers[1], "*messages*")) {
        bred_editor_free(ed);
        return false;
    }
    ed->buffer_count = 2;
    bred_buffer_set_text(&ed->buffers[1], "; *messages* - live summa/scheme evaluation log");
    ed->buffers[1].read_only = true;

    if (!bred_panes_ensure_cap(ed, 4u)) {
        bred_editor_free(ed);
        return false;
    }
    size_t root_id = ed->next_pane_id++;
    ed->panes[0]   = (BredPane){
        .id          = root_id,
        .buffer_idx  = 0,
        .cursor_line = ed->buffers[0].cursor_line,
        .cursor_col  = ed->buffers[0].cursor_col,
        .goal_col    = ed->buffers[0].cursor_col,
    };
    ed->pane_count  = 1;
    ed->active_pane = 0;
    ed->split_root  = bred_split_make_leaf(root_id);
    if (!ed->split_root) {
        bred_editor_free(ed);
        return false;
    }
    ed->synced_buf_idx     = 0;
    ed->synced_cursor_line = ed->panes[0].cursor_line;
    ed->synced_cursor_col  = ed->panes[0].cursor_col;
    bred_editor_ensure_layout(ed);

    bred_register_builtins(ed);
    bred_register_default_bindings(ed);

    ed->scheme = km_cartridge_create(engine);
    if (!ed->scheme) {
        bred_editor_free(ed);
        return false;
    }
    km_cartridge_set_host_dispatch(ed->scheme, bred_host_dispatch, ed);

    char err[256] = {0};
    char out[256] = {0};
    if (!km_cartridge_load_file(ed->scheme, "bred/lisp/init.scm", err, sizeof(err))) {
        km_cartridge_load_cstr(ed->scheme, BRED_INIT_SCM, err, sizeof(err));
    }
    km_cartridge_eval(
        ed->scheme, "(define (fact n) (if (<= n 1) 1 (* n (fact (- n 1)))))", out, sizeof(out), err, sizeof(err));

    snprintf(ed->echo, sizeof(ed->echo), "Bred ready | C-h ? help | C-x C-e eval | C-x 2/3 split | M-x cmd");
    return true;
}

void bred_editor_free(BredEditor* ed) {
    if (!ed)
        return;
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        bred_buffer_free(&ed->buffers[i]);
    }
    free(ed->buffers);
    bred_split_free(ed->split_root);
    free(ed->panes);
    free(ed->kill_ring);
    bred_cmds_free(ed->cmds, ed->cmd_count);
    free(ed->binds);
    bred_minibuffer_free(ed);
    if (ed->scheme)
        km_cartridge_destroy(ed->scheme);
    memset(ed, 0, sizeof(*ed));
}

size_t bred_editor_find_buffer(const BredEditor* ed, const char* name) {
    if (!ed || !name || !*name)
        return BRED_INVALID_IDX;
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        if (strcmp(ed->buffers[i].name, name) == 0)
            return i;
    }
    return BRED_INVALID_IDX;
}

size_t bred_editor_find_or_create_buffer(BredEditor* ed, const char* name) {
    if (!ed || !name || !*name)
        return BRED_INVALID_IDX;
    size_t existing = bred_editor_find_buffer(ed, name);
    if (existing != BRED_INVALID_IDX)
        return existing;
    if (!bred_buffers_ensure_cap(ed, ed->buffer_count + 1u))
        return BRED_INVALID_IDX;
    size_t idx = ed->buffer_count;
    if (!bred_buffer_init(&ed->buffers[idx], name))
        return BRED_INVALID_IDX;
    ed->buffer_count++;
    return idx;
}

size_t bred_editor_open_file(BredEditor* ed, const char* path) {
    if (!ed || !path || !*path)
        return BRED_INVALID_IDX;
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        if (strcmp(ed->buffers[i].path, path) == 0) {
            bred_editor_switch_to_buffer_idx(ed, i);
            return i;
        }
    }
    if (!bred_buffers_ensure_cap(ed, ed->buffer_count + 1u))
        return BRED_INVALID_IDX;
    size_t      idx   = ed->buffer_count;
    const char* slash = strrchr(path, '/');
    const char* name  = slash ? slash + 1 : path;
    if (!bred_buffer_init(&ed->buffers[idx], name))
        return BRED_INVALID_IDX;
    ed->buffer_count++;
    if (!bred_buffer_load_file(&ed->buffers[idx], path)) {
        snprintf(ed->buffers[idx].path, sizeof(ed->buffers[idx].path), "%.511s", path);
        snprintf(ed->echo, sizeof(ed->echo), "(New file) %.200s", path);
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Opened %.200s", path);
    }
    bred_editor_switch_to_buffer_idx(ed, idx);
    return idx;
}

BredBuffer* bred_editor_active_buffer(BredEditor* ed) {
    if (!ed || ed->buffer_count == 0)
        return nullptr;
    BredPane* ap  = bred_editor_active_pane(ed);
    size_t    idx = (ap && ap->buffer_idx < ed->buffer_count) ? ap->buffer_idx : 0;
    return &ed->buffers[idx];
}

void bred_editor_log(BredEditor* ed, const char* msg) {
    if (!ed || !msg || ed->buffer_count < 2)
        return;
    BredBuffer* m   = &ed->buffers[1];
    bool        was = m->read_only;
    m->read_only    = false;
    bred_buffer_move_eob(m);
    bred_buffer_insert_char(m, '\n', false);
    bred_buffer_insert_text(m, msg, strlen(msg), false);
    m->dirty     = false;
    m->read_only = was;
}

bool bred_editor_eval_cstr(BredEditor* ed, const char* expr, char* out_buf, size_t out_cap) {
    if (!ed || !ed->scheme || !expr)
        return false;
    char err[256] = {0};
    char res[512] = {0};
    if (!km_cartridge_eval(ed->scheme, expr, res, sizeof(res), err, sizeof(err))) {
        snprintf(ed->echo, sizeof(ed->echo), "Eval error: %.200s", err);
        bred_editor_log(ed, ed->echo);
        if (out_buf && out_cap > 0)
            snprintf(out_buf, out_cap, "Error: %.200s", err);
        return false;
    }
    snprintf(ed->echo, sizeof(ed->echo), "=> %.240s", res);
    char log_line[640];
    snprintf(log_line, sizeof(log_line), "%.200s => %.240s", expr, res);
    bred_editor_log(ed, log_line);
    if (out_buf && out_cap > 0)
        snprintf(out_buf, out_cap, "%s", res);
    return true;
}

bool bred_editor_eval_before_point(BredEditor* ed) {
    bred_sync_buf_from_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf)
        return false;
    char* expr = bred_buffer_extract_sexpr_before_point(buf);
    if (!expr) {
        snprintf(ed->echo, sizeof(ed->echo), "No balanced s-expr before point");
        return false;
    }
    char out[256] = {0};
    bool ok       = bred_editor_eval_cstr(ed, expr, out, sizeof(out));
    free(expr);
    return ok;
}

bool bred_editor_eval_buffer(BredEditor* ed) {
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf)
        return false;
    char* full = bred_buffer_to_string(buf, nullptr);
    if (!full)
        return false;
    char out[256] = {0};
    bool ok       = bred_editor_eval_cstr(ed, full, out, sizeof(out));
    free(full);
    return ok;
}

bool bred_editor_exec_command(BredEditor* ed, const char* cmd_name) {
    if (!ed || !cmd_name)
        return false;
    bred_sync_buf_from_active_pane(ed);
    const BredCommand* cmd = bred_cmd_find(ed->cmds, ed->cmd_count, cmd_name);
    if (!cmd) {
        snprintf(ed->echo, sizeof(ed->echo), "Unknown command: %.200s", cmd_name);
        return false;
    }
    if (cmd->is_scheme) {
        char out[512] = {0};
        char err[256] = {0};
        if (!km_cartridge_eval(ed->scheme, cmd->scheme_expr, out, sizeof(out), err, sizeof(err))) {
            snprintf(ed->echo, sizeof(ed->echo), "Command error: %.200s", err);
            return false;
        }
        return true;
    }
    return cmd->fn ? cmd->fn(ed) : false;
}

static bool bred_handle_describe_key(BredEditor* ed, const KmInputState* input) {
    int pressed_k = -1;
    for (int k = 0; k < KM_KEY_COUNT; ++k) {
        if (input->keys_pressed[k]) {
            pressed_k = k;
            break;
        }
    }
    if (pressed_k < 0)
        return false;

    BredKeyStroke st = {.key = pressed_k, .mods = input->mods};
    if (!ed->describe_key_has_prefix && bred_keymap_is_prefix(ed->binds, ed->bind_count, st)) {
        ed->describe_key_prefix     = st;
        ed->describe_key_has_prefix = true;
        char pstr[48];
        bred_key_format_stroke(st, pstr, sizeof(pstr));
        snprintf(ed->echo, sizeof(ed->echo), "Describe key: %s-", pstr);
        return true;
    }

    BredKeyChord chord = {0};
    const char*  cname = nullptr;
    if (ed->describe_key_has_prefix) {
        chord.len        = 2;
        chord.strokes[0] = ed->describe_key_prefix;
        chord.strokes[1] = st;
        cname = bred_keymap_lookup_prefix(ed->binds, ed->bind_count, ed->describe_key_prefix, pressed_k, input->mods);
    } else {
        chord.len        = 1;
        chord.strokes[0] = st;
        cname            = bred_keymap_lookup_single(ed->binds, ed->bind_count, pressed_k, input->mods);
    }
    ed->describe_key_mode       = false;
    ed->describe_key_has_prefix = false;

    const BredCommand* cmd = cname ? bred_cmd_find(ed->cmds, ed->cmd_count, cname) : nullptr;
    char*              txt = bred_help_build_key(chord, cname, cmd, ed->binds, ed->bind_count);
    char               cstr[64];
    bred_key_format_chord(chord, cstr, sizeof(cstr));
    snprintf(ed->echo, sizeof(ed->echo), "%s -> %s", cstr, cname ? cname : "(undefined)");
    bred_show_help_text(ed, txt);
    return true;
}

static void bred_finish_edit_step(BredEditor* ed,
                                  size_t      before_pane_id,
                                  size_t      before_buf_idx,
                                  size_t      before_lines,
                                  size_t      before_line,
                                  size_t      before_col,
                                  size_t      before_line_len) {
    BredPane* cur_ap = bred_editor_active_pane(ed);
    if (!cur_ap || cur_ap->id != before_pane_id || cur_ap->buffer_idx != before_buf_idx ||
        before_buf_idx >= ed->buffer_count) {
        return;
    }
    bred_sync_active_pane_from_buf(ed);
    bred_adjust_other_panes(ed, before_buf_idx, before_lines, before_line, before_col, before_line_len);
}

void bred_editor_update(BredEditor* ed, const KmInputState* input) {
    if (!ed || !input)
        return;

    if (ed->describe_key_mode) {
        bred_handle_describe_key(ed, input);
        return;
    }

    if (ed->mini_mode != BRED_MINI_NONE) {
        bred_minibuffer_handle(ed, input);
        return;
    }

    bool ctrl = (input->mods & KM_MOD_CTRL) != 0;
    bool alt  = (input->mods & KM_MOD_ALT) != 0;
    bool gui  = (input->mods & KM_MOD_GUI) != 0;

    if (ctrl && input->keys_pressed['g']) {
        bred_cmd_keyboard_quit(ed);
        return;
    }

    bred_sync_buf_from_active_pane(ed);
    BredBuffer* buf     = bred_editor_active_buffer(ed);
    BredPane*   ap      = bred_editor_active_pane(ed);
    size_t      pane_id = ap ? ap->id : 0;
    size_t      buf_idx = ap ? ap->buffer_idx : 0;
    if (!buf)
        return;
    if (ed->engine) {
        bred_buffer_set_time_ms(buf, (uint64_t)(ed->engine->elapsed * 1000.0));
    }

    size_t blines = buf->line_count;
    size_t bline  = buf->cursor_line;
    size_t bcol   = buf->cursor_col;
    size_t bllen  = buf->lines[bline].len;

    for (int k = 0; k < KM_KEY_COUNT; ++k) {
        if (!input->keys_pressed[k])
            continue;

        if (ed->has_prefix) {
            const char* cmd = bred_keymap_lookup_prefix(ed->binds, ed->bind_count, ed->pending_prefix, k, input->mods);
            BredKeyStroke pfx = ed->pending_prefix;
            ed->has_prefix    = false;
            ed->prefix_cx     = false;
            if (cmd) {
                bred_editor_exec_command(ed, cmd);
            } else {
                char pstr[48], kstr[48];
                bred_key_format_stroke(pfx, pstr, sizeof(pstr));
                bred_key_format_stroke((BredKeyStroke){.key = k, .mods = input->mods}, kstr, sizeof(kstr));
                snprintf(ed->echo, sizeof(ed->echo), "%.48s %.48s is undefined", pstr, kstr);
            }
            bred_finish_edit_step(ed, pane_id, buf_idx, blines, bline, bcol, bllen);
            return;
        }

        bool has_mod    = (ctrl || alt || gui);
        bool is_special = (k < 32 || k >= 127);

        if (buf->read_only && !has_mod && k == 'q') {
            bred_editor_exec_command(ed, "quit-window");
            return;
        }

        if (has_mod || is_special) {
            BredKeyStroke st = {.key = k, .mods = input->mods};
            if (bred_keymap_is_prefix(ed->binds, ed->bind_count, st)) {
                ed->has_prefix     = true;
                ed->pending_prefix = st;
                ed->prefix_cx      = (k == 'x' && ctrl);
                char pstr[48];
                bred_key_format_stroke(st, pstr, sizeof(pstr));
                snprintf(ed->echo, sizeof(ed->echo), "%s-", pstr);
                return;
            }
            const char* cmd = bred_keymap_lookup_single(ed->binds, ed->bind_count, k, input->mods);
            if (cmd) {
                bred_editor_exec_command(ed, cmd);
                bred_finish_edit_step(ed, pane_id, buf_idx, blines, bline, bcol, bllen);
                return;
            }
        }
    }

    if (!ctrl && !alt && !gui && !ed->has_prefix && input->text_len > 0) {
        if (buf->read_only) {
            snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
            return;
        }
        bool inserted = false;
        for (size_t i = 0; i < input->text_len; ++i) {
            unsigned char ch = (unsigned char)input->text_input[i];
            if (ch >= 32 && ch < 127) {
                if (bred_buffer_insert_char(buf, (char)ch, true))
                    inserted = true;
            }
        }
        if (inserted) {
            bred_finish_edit_step(ed, pane_id, buf_idx, blines, bline, bcol, bllen);
        }
    }
}

typedef struct {
    KmColor bg;
    KmColor bg_inactive;
    KmColor gutter_bg;
    KmColor gutter_fg;
    KmColor fg;
    KmColor comment_fg;
    KmColor accent;
    KmColor cursor_bg;
    KmColor cursor_fg;
    KmColor modeline_active_bg;
    KmColor modeline_inactive_bg;
    KmColor modeline_fg;
    KmColor border;
} BredTheme;

static BredTheme bred_get_theme(bool dark) {
    if (dark) {
        return (BredTheme){
            .bg                   = km_color_rgb(18, 20, 28),
            .bg_inactive          = km_color_rgb(15, 17, 24),
            .gutter_bg            = km_color_rgb(24, 27, 37),
            .gutter_fg            = km_color_rgb(98, 108, 130),
            .fg                   = km_color_rgb(228, 234, 244),
            .comment_fg           = km_color_rgb(122, 168, 136),
            .accent               = km_color_rgb(92, 184, 255),
            .cursor_bg            = km_color_rgb(255, 198, 92),
            .cursor_fg            = km_color_rgb(18, 20, 28),
            .modeline_active_bg   = km_color_rgb(44, 58, 84),
            .modeline_inactive_bg = km_color_rgb(30, 34, 46),
            .modeline_fg          = km_color_rgb(235, 240, 248),
            .border               = km_color_rgb(66, 76, 98),
        };
    }
    return (BredTheme){
        .bg                   = km_color_rgb(246, 247, 250),
        .bg_inactive          = km_color_rgb(236, 238, 243),
        .gutter_bg            = km_color_rgb(228, 232, 239),
        .gutter_fg            = km_color_rgb(120, 130, 148),
        .fg                   = km_color_rgb(28, 32, 42),
        .comment_fg           = km_color_rgb(76, 128, 86),
        .accent               = km_color_rgb(32, 108, 204),
        .cursor_bg            = km_color_rgb(224, 92, 64),
        .cursor_fg            = km_color_rgb(255, 255, 255),
        .modeline_active_bg   = km_color_rgb(64, 104, 164),
        .modeline_inactive_bg = km_color_rgb(198, 205, 218),
        .modeline_fg          = km_color_rgb(250, 252, 255),
        .border               = km_color_rgb(172, 180, 196),
    };
}

static void bred_render_pane(BredEditor* ed, KmDrawList* dl, const BredTheme* th, size_t pane_idx, KmRect rect) {
    BredPane*         pane    = &ed->panes[pane_idx];
    size_t            buf_idx = pane->buffer_idx < ed->buffer_count ? pane->buffer_idx : 0;
    const BredBuffer* buf     = &ed->buffers[buf_idx];
    bool              active  = (pane_idx == ed->active_pane);
    bred_clamp_pane_cursor(buf, pane);

    const float scale      = 2.0f;
    const float char_w     = 6.0f * scale;
    const float line_h     = 9.0f * scale;
    const float modeline_h = 22.0f;
    const float gutter_w   = 50.0f;
    pane->gutter_w         = gutter_w;
    KmRect text_area       = {rect.x, rect.y, rect.w, rect.h - modeline_h};
    if (text_area.h < line_h)
        text_area.h = line_h;

    size_t visible_lines = (size_t)(text_area.h / line_h);
    if (visible_lines < 1)
        visible_lines = 1;
    pane->visible_lines = visible_lines;
    if (active) {
        if (pane->cursor_line < pane->scroll_line)
            pane->scroll_line = pane->cursor_line;
        if (pane->cursor_line >= pane->scroll_line + visible_lines)
            pane->scroll_line = pane->cursor_line - visible_lines + 1u;
    }

    km_draw_rect(dl, text_area, active ? th->bg : th->bg_inactive);
    km_draw_rect(dl, (KmRect){text_area.x, text_area.y, gutter_w, text_area.h}, th->gutter_bg);

    km_draw_push_clip(dl, text_area);
    for (size_t row = 0; row < visible_lines; ++row) {
        size_t line_idx = pane->scroll_line + row;
        if (line_idx >= buf->line_count)
            break;
        float ly = text_area.y + 4.0f + (float)row * line_h;

        char lnum[32];
        snprintf(lnum, sizeof(lnum), "%3zu", line_idx + 1u);
        km_draw_text(dl, lnum, text_area.x + 6.0f, ly, scale, th->gutter_fg);

        const BredLine* line = &buf->lines[line_idx];
        float           tx   = text_area.x + gutter_w + 8.0f;
        KmColor         lcol = (line->len > 0 && line->text[0] == ';') ? th->comment_fg : th->fg;
        if (line->len > 0) {
            km_draw_text_n(dl, line->text, line->len, tx, ly, scale, lcol);
        }

        if (line_idx == pane->cursor_line) {
            float  cx       = tx + (float)pane->cursor_col * char_w;
            KmRect cursor_r = {cx, ly - 1.0f, char_w, 7.0f * scale + 2.0f};
            if (active) {
                km_draw_rect(dl, cursor_r, th->cursor_bg);
                if (pane->cursor_col < line->len) {
                    km_draw_text_n(dl, line->text + pane->cursor_col, 1, cx, ly, scale, th->cursor_fg);
                }
            } else {
                km_draw_rect_lines(dl, cursor_r, 1.5f, th->cursor_bg);
            }
        }
    }
    km_draw_pop_clip(dl);

    KmRect ml = {rect.x, rect.y + rect.h - modeline_h, rect.w, modeline_h};
    km_draw_rect(dl, ml, active ? th->modeline_active_bg : th->modeline_inactive_bg);
    char status[256];
    snprintf(status,
             sizeof(status),
             "-uu-%s- %.64s  L%zu C%zu  (Scheme)",
             buf->read_only ? "%" : (buf->dirty ? "*" : "-"),
             buf->name,
             pane->cursor_line + 1u,
             pane->cursor_col);
    km_draw_text(dl, status, ml.x + 8.0f, ml.y + 4.0f, 2.0f, th->modeline_fg);

    km_draw_rect_lines(dl, rect, 1.0f, active ? th->accent : th->border);
}

static const char* bred_mini_prompt(const BredEditor* ed) {
    switch (ed->mini_mode) {
    case BRED_MINI_MX:
        return "M-x ";
    case BRED_MINI_SWITCH_BUFFER:
        return "Switch to buffer: ";
    case BRED_MINI_FIND_FILE:
        return "Find file: ";
    case BRED_MINI_WRITE_FILE:
        return "Write file: ";
    case BRED_MINI_KILL_BUFFER:
        return "Kill buffer: ";
    case BRED_MINI_DESCRIBE_CMD:
        return "Describe command: ";
    case BRED_MINI_APROPOS:
        return "Apropos: ";
    case BRED_MINI_CONFIRM_QUIT:
        return "Modified buffers exist; exit anyway? (y/n) ";
    case BRED_MINI_CONFIRM_KILL:
        return "Buffer modified; kill anyway? (y/n) ";
    default:
        return "";
    }
}

void bred_editor_render(BredEditor* ed, KmEngine* engine) {
    if (!ed || !engine)
        return;
    bred_sync_buf_from_active_pane(ed);
    bred_editor_ensure_layout(ed);
    BredTheme   th     = bred_get_theme(ed->dark_theme);
    float       w      = (float)engine->width;
    float       h      = (float)engine->height;
    const float echo_h = 24.0f;

    km_clear(&engine->draw, th.bg);

    if (ed->pane_count > 0 && ed->split_root) {
        size_t* order = malloc(ed->pane_count * sizeof(size_t));
        if (order) {
            size_t n = bred_split_collect_order(ed->split_root, order, ed->pane_count);
            for (size_t i = 0; i < n; ++i) {
                size_t p_idx = bred_find_pane_index_by_id(ed, order[i]);
                bred_render_pane(ed, &engine->draw, &th, p_idx, ed->panes[p_idx].rect);
            }
            free(order);
        }
    }

    if (ed->mini_mode != BRED_MINI_NONE && ed->mini_cand_count > 0) {
        KmRect cand_r = {0.0f, h - echo_h - 22.0f, w, 22.0f};
        km_draw_rect(&engine->draw, cand_r, th.modeline_inactive_bg);
        char   cbar[512];
        size_t pos = 0;
        int    hdr = snprintf(cbar, sizeof(cbar), "[%zu/%zu] ", ed->mini_cand_index + 1u, ed->mini_cand_count);
        if (hdr > 0)
            pos = (size_t)hdr;
        size_t start = ed->mini_cand_index > 2u ? ed->mini_cand_index - 2u : 0;
        for (size_t i = start; i < ed->mini_cand_count && i < start + 6u; ++i) {
            int cw = snprintf(cbar + pos,
                              sizeof(cbar) - pos,
                              "%s%s%s ",
                              (i == ed->mini_cand_index) ? ">" : "",
                              ed->mini_candidates[i],
                              (i == ed->mini_cand_index) ? "<" : "");
            if (cw <= 0 || pos + (size_t)cw >= sizeof(cbar))
                break;
            pos += (size_t)cw;
        }
        km_draw_text(&engine->draw, cbar, 8.0f, cand_r.y + 4.0f, 2.0f, th.fg);
    }

    KmRect echo_r = {0.0f, h - echo_h, w, echo_h};
    km_draw_rect(&engine->draw, echo_r, th.gutter_bg);
    if (ed->mini_mode != BRED_MINI_NONE) {
        const char* prompt = bred_mini_prompt(ed);
        char        line[640];
        snprintf(line, sizeof(line), "%.64s%.511s", prompt, ed->mini_input);
        km_draw_text(&engine->draw, line, 8.0f, echo_r.y + 5.0f, 2.0f, th.fg);
        float cx = 8.0f + (float)(strlen(prompt) + ed->mini_cursor) * 12.0f;
        km_draw_rect(&engine->draw, (KmRect){cx, echo_r.y + 4.0f, 3.0f, 16.0f}, th.cursor_bg);
    } else {
        km_draw_text(&engine->draw, ed->echo, 8.0f, echo_r.y + 5.0f, 2.0f, th.fg);
    }
}
