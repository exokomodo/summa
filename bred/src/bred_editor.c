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

static void bred_set_split(BredEditor* ed, BredSplitLayout layout);

static bool bred_host_dispatch(const char* cmd, const char* arg, char* out, size_t out_cap, void* userdata) {
    BredEditor* ed  = userdata;
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ed || !cmd)
        return false;

    if (strcmp(cmd, "insert") == 0) {
        if (!buf)
            return false;
        bred_buffer_insert_text(buf, arg, strlen(arg), true);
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
        snprintf(out, out_cap, "%zu", target + 1u);
        return true;
    }
    if (strcmp(cmd, "split") == 0) {
        if (strcmp(arg, "horizontal") == 0 || strcmp(arg, "right") == 0)
            bred_set_split(ed, BRED_SPLIT_HORIZONTAL);
        else if (strcmp(arg, "vertical") == 0 || strcmp(arg, "below") == 0)
            bred_set_split(ed, BRED_SPLIT_VERTICAL);
        else
            bred_set_split(ed, BRED_SPLIT_SINGLE);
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
        if (nlen >= sizeof(ed->scheme_cmds[0].name))
            nlen = sizeof(ed->scheme_cmds[0].name) - 1u;
        for (size_t i = 0; i < ed->scheme_cmd_count; ++i) {
            if (strlen(ed->scheme_cmds[i].name) == nlen && memcmp(ed->scheme_cmds[i].name, arg, nlen) == 0) {
                snprintf(ed->scheme_cmds[i].expr, sizeof(ed->scheme_cmds[i].expr), "%s", sep + 1);
                snprintf(out, out_cap, "ok");
                return true;
            }
        }
        if (ed->scheme_cmd_count < BRED_MAX_SCHEME_CMDS) {
            BredSchemeCmd* slot = &ed->scheme_cmds[ed->scheme_cmd_count++];
            memcpy(slot->name, arg, nlen);
            slot->name[nlen] = '\0';
            snprintf(slot->expr, sizeof(slot->expr), "%s", sep + 1);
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
        int key = (unsigned char)arg[0];
        for (size_t i = 0; i < ed->scheme_cx_count; ++i) {
            if (ed->scheme_cx_binds[i].key == key) {
                snprintf(ed->scheme_cx_binds[i].cmd_name, sizeof(ed->scheme_cx_binds[i].cmd_name), "%s", sep + 1);
                snprintf(out, out_cap, "ok");
                return true;
            }
        }
        if (ed->scheme_cx_count < BRED_MAX_SCHEME_CMDS) {
            BredSchemeBind* slot = &ed->scheme_cx_binds[ed->scheme_cx_count++];
            slot->key            = key;
            snprintf(slot->cmd_name, sizeof(slot->cmd_name), "%s", sep + 1);
        }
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
    ed->engine     = engine;
    ed->dark_theme = true;

    if (!bred_buffer_init(&ed->buffers[0], "*scratch*"))
        return false;
    bred_buffer_set_text(&ed->buffers[0], BRED_SCRATCH_WELCOME);
    ed->buffers[0].cursor_line = 6;
    bred_buffer_move_eol(&ed->buffers[0]);

    if (!bred_buffer_init(&ed->buffers[1], "*messages*")) {
        bred_buffer_free(&ed->buffers[0]);
        return false;
    }
    bred_buffer_set_text(&ed->buffers[1], "; *messages* - live summa/scheme evaluation log");
    ed->buffer_count = 2;

    ed->pane_count   = 1;
    ed->active_pane  = 0;
    ed->panes[0]     = (BredPane){.buffer_idx = 0, .scroll_line = 0};
    ed->split_layout = BRED_SPLIT_SINGLE;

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

    snprintf(ed->echo, sizeof(ed->echo), "Bred ready | C-x C-e eval | C-x 2/3 split | M-x cmd | C-x w words");
    return true;
}

void bred_editor_free(BredEditor* ed) {
    if (!ed)
        return;
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        bred_buffer_free(&ed->buffers[i]);
    }
    free(ed->kill_ring);
    if (ed->scheme)
        km_cartridge_destroy(ed->scheme);
    memset(ed, 0, sizeof(*ed));
}

size_t bred_editor_find_or_create_buffer(BredEditor* ed, const char* name) {
    if (!ed || !name || !*name)
        return 0;
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        if (strcmp(ed->buffers[i].name, name) == 0)
            return i;
    }
    if (ed->buffer_count >= BRED_MAX_BUFFERS)
        return 0;
    size_t idx = ed->buffer_count;
    if (!bred_buffer_init(&ed->buffers[idx], name))
        return 0;
    ed->buffer_count++;
    return idx;
}

size_t bred_editor_open_file(BredEditor* ed, const char* path) {
    if (!ed || !path || !*path)
        return 0;
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        if (strcmp(ed->buffers[i].path, path) == 0) {
            ed->panes[ed->active_pane].buffer_idx = i;
            return i;
        }
    }
    if (ed->buffer_count >= BRED_MAX_BUFFERS)
        return 0;
    size_t      idx   = ed->buffer_count;
    const char* slash = strrchr(path, '/');
    const char* name  = slash ? slash + 1 : path;
    if (!bred_buffer_init(&ed->buffers[idx], name))
        return 0;
    ed->buffer_count++;
    if (!bred_buffer_load_file(&ed->buffers[idx], path)) {
        snprintf(ed->buffers[idx].path, sizeof(ed->buffers[idx].path), "%s", path);
        snprintf(ed->echo, sizeof(ed->echo), "(New file) %.200s", path);
    } else {
        snprintf(ed->echo, sizeof(ed->echo), "Opened %.200s", path);
    }
    ed->panes[ed->active_pane].buffer_idx  = idx;
    ed->panes[ed->active_pane].scroll_line = 0;
    return idx;
}

BredBuffer* bred_editor_active_buffer(BredEditor* ed) {
    if (!ed || ed->buffer_count == 0)
        return nullptr;
    size_t idx = ed->panes[ed->active_pane].buffer_idx;
    if (idx >= ed->buffer_count)
        idx = 0;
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

static void bred_set_split(BredEditor* ed, BredSplitLayout layout) {
    ed->split_layout = layout;
    if (layout == BRED_SPLIT_SINGLE) {
        ed->pane_count  = 1;
        ed->active_pane = 0;
        return;
    }
    ed->pane_count   = 2;
    size_t cur_buf   = ed->panes[ed->active_pane].buffer_idx;
    size_t other_buf = (cur_buf == 0 && ed->buffer_count > 1) ? 1 : 0;
    ed->panes[1]     = (BredPane){.buffer_idx = other_buf, .scroll_line = 0};
}

bool bred_editor_exec_command(BredEditor* ed, const char* cmd_name) {
    if (!ed || !cmd_name)
        return false;
    if (strcmp(cmd_name, "eval-buffer") == 0) {
        return bred_editor_eval_buffer(ed);
    }
    if (strcmp(cmd_name, "eval-last-sexp") == 0) {
        return bred_editor_eval_before_point(ed);
    }
    if (strcmp(cmd_name, "split-below") == 0 || strcmp(cmd_name, "split-window-below") == 0) {
        bred_set_split(ed, BRED_SPLIT_VERTICAL);
        snprintf(ed->echo, sizeof(ed->echo), "Split window vertically");
        return true;
    }
    if (strcmp(cmd_name, "split-right") == 0 || strcmp(cmd_name, "split-window-right") == 0) {
        bred_set_split(ed, BRED_SPLIT_HORIZONTAL);
        snprintf(ed->echo, sizeof(ed->echo), "Split window horizontally");
        return true;
    }
    if (strcmp(cmd_name, "delete-other-windows") == 0) {
        bred_set_split(ed, BRED_SPLIT_SINGLE);
        snprintf(ed->echo, sizeof(ed->echo), "Single window");
        return true;
    }
    if (strcmp(cmd_name, "other-window") == 0) {
        if (ed->pane_count > 1)
            ed->active_pane = (ed->active_pane + 1u) % ed->pane_count;
        return true;
    }
    if (strcmp(cmd_name, "theme-toggle") == 0) {
        ed->dark_theme = !ed->dark_theme;
        snprintf(ed->echo, sizeof(ed->echo), "Theme: %s", ed->dark_theme ? "dark" : "light");
        return true;
    }
    if (strcmp(cmd_name, "undo") == 0) {
        BredBuffer* buf = bred_editor_active_buffer(ed);
        if (buf && bred_buffer_undo(buf)) {
            snprintf(ed->echo, sizeof(ed->echo), "Undo!");
            return true;
        }
        snprintf(ed->echo, sizeof(ed->echo), "No further undo information");
        return false;
    }
    if (strcmp(cmd_name, "redo") == 0) {
        BredBuffer* buf = bred_editor_active_buffer(ed);
        if (buf && bred_buffer_redo(buf)) {
            snprintf(ed->echo, sizeof(ed->echo), "Redo!");
            return true;
        }
        snprintf(ed->echo, sizeof(ed->echo), "No further redo information");
        return false;
    }
    if (strcmp(cmd_name, "save-buffer") == 0) {
        BredBuffer* buf = bred_editor_active_buffer(ed);
        if (buf && bred_buffer_save_file(buf, nullptr)) {
            snprintf(ed->echo, sizeof(ed->echo), "Saved %.200s", buf->path);
            return true;
        }
        snprintf(ed->echo, sizeof(ed->echo), "No file path on buffer");
        return false;
    }
    for (size_t i = 0; i < ed->scheme_cmd_count; ++i) {
        if (strcmp(ed->scheme_cmds[i].name, cmd_name) == 0) {
            char out[512] = {0};
            char err[256] = {0};
            if (!km_cartridge_eval(ed->scheme, ed->scheme_cmds[i].expr, out, sizeof(out), err, sizeof(err))) {
                snprintf(ed->echo, sizeof(ed->echo), "Command error: %.200s", err);
                return false;
            }
            return true;
        }
    }
    snprintf(ed->echo, sizeof(ed->echo), "Unknown command: %.200s", cmd_name);
    return false;
}

static void bred_handle_minibuffer(BredEditor* ed, const KmInputState* input) {
    bool ctrl = (input->mods & KM_MOD_CTRL) != 0;
    if (input->keys_pressed[KM_KEY_ESCAPE] || (ctrl && input->keys_pressed['g'])) {
        ed->mini_mode     = BRED_MINI_NONE;
        ed->mini_input[0] = '\0';
        snprintf(ed->echo, sizeof(ed->echo), "Quit");
        return;
    }
    size_t len = strlen(ed->mini_input);
    if (input->keys_pressed[KM_KEY_BACKSPACE] && len > 0) {
        ed->mini_input[--len] = '\0';
    }
    for (size_t i = 0; i < input->text_len; ++i) {
        unsigned char ch = (unsigned char)input->text_input[i];
        if (ch >= 32 && ch < 127 && len + 1u < sizeof(ed->mini_input)) {
            ed->mini_input[len++] = (char)ch;
            ed->mini_input[len]   = '\0';
        }
    }
    if (input->keys_pressed[KM_KEY_ENTER]) {
        BredMinibufferMode mode = ed->mini_mode;
        char               arg[128];
        snprintf(arg, sizeof(arg), "%s", ed->mini_input);
        ed->mini_mode     = BRED_MINI_NONE;
        ed->mini_input[0] = '\0';
        if (mode == BRED_MINI_MX) {
            bred_editor_exec_command(ed, arg);
        } else if (mode == BRED_MINI_SWITCH_BUFFER && arg[0]) {
            size_t bi                              = bred_editor_find_or_create_buffer(ed, arg);
            ed->panes[ed->active_pane].buffer_idx  = bi;
            ed->panes[ed->active_pane].scroll_line = 0;
            snprintf(ed->echo, sizeof(ed->echo), "Buffer: %s", ed->buffers[bi].name);
        } else if (mode == BRED_MINI_FIND_FILE && arg[0]) {
            bred_editor_open_file(ed, arg);
        }
    }
}

void bred_editor_update(BredEditor* ed, const KmInputState* input) {
    if (!ed || !input)
        return;

    if (ed->mini_mode != BRED_MINI_NONE) {
        bred_handle_minibuffer(ed, input);
        return;
    }

    bool ctrl  = (input->mods & KM_MOD_CTRL) != 0;
    bool alt   = (input->mods & KM_MOD_ALT) != 0;
    bool shift = (input->mods & KM_MOD_SHIFT) != 0;
    bool gui   = (input->mods & KM_MOD_GUI) != 0;

    if (ctrl && input->keys_pressed['g']) {
        ed->prefix_cx = false;
        snprintf(ed->echo, sizeof(ed->echo), "Quit");
        return;
    }

    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!buf)
        return;
    if (ed->engine) {
        bred_buffer_set_time_ms(buf, (uint64_t)(ed->engine->elapsed * 1000.0));
    }

    if (ed->prefix_cx) {
        if (ctrl && input->keys_pressed['e']) {
            ed->prefix_cx = false;
            bred_editor_eval_before_point(ed);
            return;
        }
        if (ctrl && input->keys_pressed['s']) {
            ed->prefix_cx = false;
            bred_editor_exec_command(ed, "save-buffer");
            return;
        }
        if (ctrl && input->keys_pressed['c']) {
            ed->prefix_cx      = false;
            ed->quit_requested = true;
            return;
        }
        if (ctrl && input->keys_pressed['f']) {
            ed->prefix_cx     = false;
            ed->mini_mode     = BRED_MINI_FIND_FILE;
            ed->mini_input[0] = '\0';
            return;
        }
        if (input->keys_pressed['b']) {
            ed->prefix_cx     = false;
            ed->mini_mode     = BRED_MINI_SWITCH_BUFFER;
            ed->mini_input[0] = '\0';
            return;
        }
        if (input->keys_pressed['2']) {
            ed->prefix_cx = false;
            bred_editor_exec_command(ed, "split-below");
            return;
        }
        if (input->keys_pressed['3']) {
            ed->prefix_cx = false;
            bred_editor_exec_command(ed, "split-right");
            return;
        }
        if (input->keys_pressed['1']) {
            ed->prefix_cx = false;
            bred_editor_exec_command(ed, "delete-other-windows");
            return;
        }
        if (input->keys_pressed['o']) {
            ed->prefix_cx = false;
            bred_editor_exec_command(ed, "other-window");
            return;
        }
        for (size_t i = 0; i < ed->scheme_cx_count; ++i) {
            int bind_k = ed->scheme_cx_binds[i].key;
            if (bind_k >= 0 && bind_k < KM_KEY_COUNT && input->keys_pressed[bind_k]) {
                ed->prefix_cx = false;
                bred_editor_exec_command(ed, ed->scheme_cx_binds[i].cmd_name);
                return;
            }
        }
        for (int k = 0; k < KM_KEY_COUNT; ++k) {
            if (input->keys_pressed[k]) {
                ed->prefix_cx = false;
                snprintf(ed->echo, sizeof(ed->echo), "C-x %c is undefined", (k >= 32 && k < 127) ? k : '?');
                return;
            }
        }
        return;
    }

    if (ctrl) {
        if (input->keys_pressed['x']) {
            ed->prefix_cx = true;
            snprintf(ed->echo, sizeof(ed->echo), "C-x-");
            return;
        }
        if (input->keys_pressed['f'])
            bred_buffer_move(buf, 0, 1);
        if (input->keys_pressed['b'])
            bred_buffer_move(buf, 0, -1);
        if (input->keys_pressed['n'])
            bred_buffer_move(buf, 1, 0);
        if (input->keys_pressed['p'])
            bred_buffer_move(buf, -1, 0);
        if (input->keys_pressed['a'])
            bred_buffer_move_bol(buf);
        if (input->keys_pressed['e'])
            bred_buffer_move_eol(buf);
        if (input->keys_pressed['d'])
            bred_buffer_delete_char(buf, true);
        if (input->keys_pressed['k']) {
            char* killed = bred_buffer_kill_line(buf, true);
            if (killed) {
                free(ed->kill_ring);
                ed->kill_ring = killed;
            }
        }
        if (input->keys_pressed['y'] && ed->kill_ring) {
            bred_buffer_insert_text(buf, ed->kill_ring, strlen(ed->kill_ring), true);
        }
        if (input->keys_pressed['?'] || (shift && input->keys_pressed['/'])) {
            bred_editor_exec_command(ed, "redo");
        } else if (input->keys_pressed['/'] || input->keys_pressed['_'] || (shift && input->keys_pressed['-'])) {
            bred_editor_exec_command(ed, "undo");
        }
        return;
    }

    if (alt && (input->keys_pressed['_'] || (shift && input->keys_pressed['-']))) {
        bred_editor_exec_command(ed, "redo");
        return;
    }

    if (gui && input->keys_pressed['z']) {
        bred_editor_exec_command(ed, shift ? "redo" : "undo");
        return;
    }

    if (alt && input->keys_pressed['x']) {
        ed->mini_mode     = BRED_MINI_MX;
        ed->mini_input[0] = '\0';
        return;
    }

    if (input->keys_pressed[KM_KEY_LEFT])
        bred_buffer_move(buf, 0, -1);
    if (input->keys_pressed[KM_KEY_RIGHT])
        bred_buffer_move(buf, 0, 1);
    if (input->keys_pressed[KM_KEY_UP])
        bred_buffer_move(buf, -1, 0);
    if (input->keys_pressed[KM_KEY_DOWN])
        bred_buffer_move(buf, 1, 0);
    if (input->keys_pressed[KM_KEY_HOME])
        bred_buffer_move_bol(buf);
    if (input->keys_pressed[KM_KEY_END])
        bred_buffer_move_eol(buf);
    if (input->keys_pressed[KM_KEY_BACKSPACE])
        bred_buffer_backspace(buf, true);
    if (input->keys_pressed[KM_KEY_DELETE])
        bred_buffer_delete_char(buf, true);
    if (input->keys_pressed[KM_KEY_TAB])
        bred_buffer_insert_text(buf, "  ", 2, true);
    if (input->keys_pressed[KM_KEY_ENTER])
        bred_buffer_insert_char(buf, '\n', true);

    for (size_t i = 0; i < input->text_len; ++i) {
        unsigned char ch = (unsigned char)input->text_input[i];
        if (ch >= 32 && ch < 127) {
            bred_buffer_insert_char(buf, (char)ch, true);
        }
    }
    if (input->text_len > 0) {
        (void)bred_cstr_dup_n;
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

    const float scale      = 2.0f;
    const float char_w     = 6.0f * scale;
    const float line_h     = 9.0f * scale;
    const float modeline_h = 22.0f;
    const float gutter_w   = 50.0f;
    KmRect      text_area  = {rect.x, rect.y, rect.w, rect.h - modeline_h};
    if (text_area.h < line_h)
        text_area.h = line_h;

    size_t visible_lines = (size_t)(text_area.h / line_h);
    if (visible_lines < 1)
        visible_lines = 1;
    if (active) {
        if (buf->cursor_line < pane->scroll_line)
            pane->scroll_line = buf->cursor_line;
        if (buf->cursor_line >= pane->scroll_line + visible_lines) {
            pane->scroll_line = buf->cursor_line - visible_lines + 1u;
        }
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

        if (active && line_idx == buf->cursor_line) {
            float  cx       = tx + (float)buf->cursor_col * char_w;
            KmRect cursor_r = {cx, ly - 1.0f, char_w, 7.0f * scale + 2.0f};
            km_draw_rect(dl, cursor_r, th->cursor_bg);
            if (buf->cursor_col < line->len) {
                km_draw_text_n(dl, line->text + buf->cursor_col, 1, cx, ly, scale, th->cursor_fg);
            }
        }
    }
    km_draw_pop_clip(dl);

    KmRect ml = {rect.x, rect.y + rect.h - modeline_h, rect.w, modeline_h};
    km_draw_rect(dl, ml, active ? th->modeline_active_bg : th->modeline_inactive_bg);
    char status[256];
    snprintf(status,
             sizeof(status),
             "-uu-%s- %s  L%zu C%zu  (Scheme)",
             buf->dirty ? "*" : "-",
             buf->name,
             buf->cursor_line + 1u,
             buf->cursor_col);
    km_draw_text(dl, status, ml.x + 8.0f, ml.y + 4.0f, 2.0f, th->modeline_fg);

    km_draw_rect_lines(dl, rect, 1.0f, active ? th->accent : th->border);
}

void bred_editor_render(BredEditor* ed, KmEngine* engine) {
    if (!ed || !engine)
        return;
    BredTheme   th     = bred_get_theme(ed->dark_theme);
    float       w      = (float)engine->width;
    float       h      = (float)engine->height;
    const float echo_h = 24.0f;

    km_clear(&engine->draw, th.bg);

    KmRect work = {0.0f, 0.0f, w, h - echo_h};
    if (ed->pane_count == 1 || ed->split_layout == BRED_SPLIT_SINGLE) {
        bred_render_pane(ed, &engine->draw, &th, 0, work);
    } else if (ed->split_layout == BRED_SPLIT_HORIZONTAL) {
        float hw = work.w * 0.5f;
        bred_render_pane(ed, &engine->draw, &th, 0, (KmRect){work.x, work.y, hw, work.h});
        bred_render_pane(ed, &engine->draw, &th, 1, (KmRect){work.x + hw, work.y, work.w - hw, work.h});
    } else {
        float hh = work.h * 0.5f;
        bred_render_pane(ed, &engine->draw, &th, 0, (KmRect){work.x, work.y, work.w, hh});
        bred_render_pane(ed, &engine->draw, &th, 1, (KmRect){work.x, work.y + hh, work.w, work.h - hh});
    }

    KmRect echo_r = {0.0f, h - echo_h, w, echo_h};
    km_draw_rect(&engine->draw, echo_r, th.gutter_bg);
    char line[300];
    if (ed->mini_mode == BRED_MINI_MX) {
        snprintf(line, sizeof(line), "M-x %s_", ed->mini_input);
    } else if (ed->mini_mode == BRED_MINI_SWITCH_BUFFER) {
        snprintf(line, sizeof(line), "Switch to buffer: %s_", ed->mini_input);
    } else if (ed->mini_mode == BRED_MINI_FIND_FILE) {
        snprintf(line, sizeof(line), "Find file: %s_", ed->mini_input);
    } else {
        snprintf(line, sizeof(line), "%s", ed->echo);
    }
    km_draw_text(&engine->draw, line, 8.0f, echo_r.y + 5.0f, 2.0f, th.fg);
}
