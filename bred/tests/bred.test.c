#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#define SUMMA_TEST_IMPLEMENTATION
#include <bred/bred_buffer.h>
#include <bred/bred_editor.h>
#include <bred/bred_highlight.h>
#include <bred/bred_popup.h>
#include <bred/bred_project.h>
#include <komodo/km_raster.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <summa/scheme/scheme.h>
#include <summa/test/test.h>
#include <sys/stat.h>
#include <terminal/terminal_kernel.h>
#include <time.h>
#include <unistd.h>

typedef char* BredOwnedStr;

static void free_cstr_ptr(BredOwnedStr p) {
    free(p);
}

#define SCOPED_CSTR(var, init) SUMMA_TEST_SCOPED_VALUE(BredOwnedStr, var, init, free_cstr_ptr)

typedef struct {
    char** items;
    size_t count;
} BredScopedFileList;

static void free_file_list(BredScopedFileList fl) {
    bred_project_files_free(fl.items, fl.count);
}

#define SCOPED_FILES(var, root)                                                 \
    BredScopedFileList var##_box = {0};                                         \
    bred_project_collect_files((root), &var##_box.items, &var##_box.count, 0u); \
    SUMMA_TEST_SCOPED_VALUE(BredScopedFileList, var, var##_box, free_file_list)

static void write_test_file(const char* path, const void* data, size_t len) {
    FILE* f = fopen(path, "wb");
    SUMMA_TEST_ASSERT(f != nullptr);
    if (f) {
        if (len > 0) {
            size_t written = fwrite(data, 1u, len, f);
            SUMMA_TEST_ASSERT_EQ(len, written);
        }
        fclose(f);
    }
}

static void test_buffer_insert_kill_yank_and_undo(void) {
    BredBuffer buf = {0};
    SUMMA_TEST_ASSERT(bred_buffer_init(&buf, "*test*"));
    SUMMA_TEST_ASSERT(bred_buffer_insert_text(&buf, "hello world\nsecond line", 23, true));
    SUMMA_TEST_ASSERT_EQ(2u, buf.line_count);
    SUMMA_TEST_ASSERT(strcmp(buf.lines[0].text, "hello world") == 0);
    SUMMA_TEST_ASSERT(strcmp(buf.lines[1].text, "second line") == 0);

    bred_buffer_move(&buf, -1, 0);
    bred_buffer_move_bol(&buf);
    bred_buffer_move(&buf, 0, 5);
    SCOPED_CSTR(killed, bred_buffer_kill_line(&buf, true)) {
        SUMMA_TEST_ASSERT(killed != nullptr);
        SUMMA_TEST_ASSERT(strcmp(killed, " world") == 0);
        SUMMA_TEST_ASSERT(strcmp(buf.lines[0].text, "hello") == 0);
    }

    SUMMA_TEST_ASSERT(bred_buffer_undo(&buf));
    SUMMA_TEST_ASSERT(strcmp(buf.lines[0].text, "hello world") == 0);

    bred_buffer_free(&buf);
}

static void test_sexpr_extraction_and_editor_eval(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 640, 400, 1));
    BredEditor ed = {0};
    SUMMA_TEST_ASSERT(bred_editor_init(&ed, &eng));

    /* *scratch* cursor starts at end of `(fact 6)` */
    SUMMA_TEST_ASSERT(bred_editor_eval_before_point(&ed));
    SUMMA_TEST_ASSERT(strcmp(ed.echo, "=> 720") == 0);
    SUMMA_TEST_ASSERT(ed.buffers[1].line_count >= 2u);

    /* Move down to (+ 20 22) and evaluate via synthetic C-x C-e key chord */
    BredBuffer* scratch = bred_editor_active_buffer(&ed);
    bred_buffer_move(scratch, 1, 0);
    bred_buffer_move_eol(scratch);

    km_engine_inject_key(&eng, 'x', true);
    eng.input.mods = KM_MOD_CTRL;
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(ed.prefix_cx);

    km_engine_inject_key(&eng, 'e', true);
    eng.input.mods = KM_MOD_CTRL;
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(!ed.prefix_cx);
    SUMMA_TEST_ASSERT(strcmp(ed.echo, "=> 42") == 0);

    /* Split windows + M-x eval-buffer + headless render */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "split-right"));
    SUMMA_TEST_ASSERT_EQ(2u, ed.pane_count);

    km_engine_begin_step(&eng, 0.016f);
    bred_editor_render(&ed, &eng);
    km_engine_end_step(&eng, true);
    SUMMA_TEST_ASSERT(eng.draw.count > 20u);

    uint8_t* png     = nullptr;
    size_t   png_len = 0;
    SUMMA_TEST_ASSERT(km_png_encode(eng.fb.width, eng.fb.height, eng.fb.pixels, &png, &png_len));
    SUMMA_TEST_ASSERT(png_len > 1024u);
    free(png);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_scheme_programmable_commands_and_keybinds(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 640, 400, 1));
    BredEditor ed = {0};
    SUMMA_TEST_ASSERT(bred_editor_init(&ed, &eng));

    /* M-x word-count runs Scheme handler in init.scm */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "word-count"));
    SUMMA_TEST_ASSERT(strstr(ed.echo, "Words:") != nullptr);
    SUMMA_TEST_ASSERT(strstr(ed.echo, "Lines:") != nullptr);

    /* Scheme keybinding C-x w -> word-count */
    snprintf(ed.echo, sizeof(ed.echo), "cleared");
    km_engine_inject_key(&eng, 'x', true);
    eng.input.mods = KM_MOD_CTRL;
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(ed.prefix_cx);

    km_engine_inject_key(&eng, 'w', true);
    eng.input.mods = 0;
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(!ed.prefix_cx);
    SUMMA_TEST_ASSERT(strstr(ed.echo, "Words:") != nullptr);

    /* M-x duplicate-line + direct (bred/insert! ...) */
    BredBuffer* buf      = bred_editor_active_buffer(&ed);
    size_t      before_n = buf->line_count;
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "duplicate-line"));
    SUMMA_TEST_ASSERT_EQ(before_n + 1u, buf->line_count);

    char out[128] = {0};
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "(bred/insert! \" ;; ok\")", out, sizeof(out)));
    SUMMA_TEST_ASSERT(strstr(buf->lines[buf->cursor_line].text, ";; ok") != nullptr);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_delta_undo_redo_coalescing_and_dirty(void) {
    BredBuffer buf = {0};
    SUMMA_TEST_ASSERT(bred_buffer_init(&buf, "*undo-test*"));

    /* Word coalescing: "hello world" groups into 2 steps ("hello " and "world") */
    const char* msg = "hello world";
    for (size_t i = 0; msg[i]; ++i) {
        bred_buffer_set_time_ms(&buf, (uint64_t)(i * 50u));
        SUMMA_TEST_ASSERT(bred_buffer_insert_char(&buf, msg[i], true));
    }
    SUMMA_TEST_ASSERT_EQ(2u, buf.undo_len);
    SUMMA_TEST_ASSERT(strcmp(buf.lines[0].text, "hello world") == 0);
    SUMMA_TEST_ASSERT(bred_buffer_undo(&buf));
    SUMMA_TEST_ASSERT(strcmp(buf.lines[0].text, "hello ") == 0);
    SUMMA_TEST_ASSERT(bred_buffer_undo(&buf));
    SUMMA_TEST_ASSERT(strcmp(buf.lines[0].text, "") == 0);
    SUMMA_TEST_ASSERT(!bred_buffer_undo(&buf));

    /* Redo restores both steps, then branching after undo discards redo tail */
    SUMMA_TEST_ASSERT(bred_buffer_redo(&buf));
    SUMMA_TEST_ASSERT(strcmp(buf.lines[0].text, "hello ") == 0);
    SUMMA_TEST_ASSERT(bred_buffer_insert_char(&buf, 'X', true));
    SUMMA_TEST_ASSERT(!bred_buffer_redo(&buf));
    SUMMA_TEST_ASSERT(strcmp(buf.lines[0].text, "hello X") == 0);

    /* Pause coalescing (> 750ms splits step) and backspace coalescing */
    SUMMA_TEST_ASSERT(bred_buffer_set_text(&buf, ""));
    bred_buffer_set_time_ms(&buf, 100);
    SUMMA_TEST_ASSERT(bred_buffer_insert_char(&buf, 'a', true));
    bred_buffer_set_time_ms(&buf, 200);
    SUMMA_TEST_ASSERT(bred_buffer_insert_char(&buf, 'b', true));
    bred_buffer_set_time_ms(&buf, 1100);
    SUMMA_TEST_ASSERT(bred_buffer_insert_char(&buf, 'c', true));
    SUMMA_TEST_ASSERT_EQ(2u, buf.undo_len);

    bred_buffer_break_undo_coalesce(&buf);
    bred_buffer_set_time_ms(&buf, 1200);
    SUMMA_TEST_ASSERT(bred_buffer_backspace(&buf, true));
    bred_buffer_set_time_ms(&buf, 1250);
    SUMMA_TEST_ASSERT(bred_buffer_backspace(&buf, true));
    SUMMA_TEST_ASSERT(strcmp(buf.lines[0].text, "a") == 0);
    SUMMA_TEST_ASSERT_EQ(3u, buf.undo_len);
    SUMMA_TEST_ASSERT(bred_buffer_undo(&buf));
    SUMMA_TEST_ASSERT(strcmp(buf.lines[0].text, "abc") == 0);

    /* Depth > 64: push 110 separated edits and undo all of them */
    SUMMA_TEST_ASSERT(bred_buffer_set_text(&buf, ""));
    for (int i = 0; i < 110; ++i) {
        bred_buffer_break_undo_coalesce(&buf);
        SUMMA_TEST_ASSERT(bred_buffer_insert_char(&buf, (char)('a' + (i % 26)), true));
    }
    SUMMA_TEST_ASSERT_EQ(110u, buf.undo_len);
    for (int i = 0; i < 110; ++i) {
        SUMMA_TEST_ASSERT(bred_buffer_undo(&buf));
    }
    SUMMA_TEST_ASSERT_EQ(0u, buf.lines[0].len);
    for (int i = 0; i < 110; ++i) {
        SUMMA_TEST_ASSERT(bred_buffer_redo(&buf));
    }
    SUMMA_TEST_ASSERT_EQ(110u, buf.lines[0].len);

    /* Dirty tracking across save boundary, undo past save, redo, and branching */
    char tmp_path[128];
    snprintf(tmp_path, sizeof(tmp_path), "/tmp/bred_undo_test_%d.txt", (int)getpid());
    SUMMA_TEST_ASSERT(bred_buffer_set_text(&buf, ""));
    SUMMA_TEST_ASSERT(bred_buffer_insert_text(&buf, "one", 3, true));
    SUMMA_TEST_ASSERT(buf.dirty);
    SUMMA_TEST_ASSERT(bred_buffer_save_file(&buf, tmp_path));
    SUMMA_TEST_ASSERT(!buf.dirty);

    SUMMA_TEST_ASSERT(bred_buffer_insert_text(&buf, " two", 4, true));
    SUMMA_TEST_ASSERT(buf.dirty);
    SUMMA_TEST_ASSERT(bred_buffer_undo(&buf));
    SUMMA_TEST_ASSERT(strcmp(buf.lines[0].text, "one") == 0);
    SUMMA_TEST_ASSERT(!buf.dirty);
    SUMMA_TEST_ASSERT(bred_buffer_undo(&buf));
    SUMMA_TEST_ASSERT(strcmp(buf.lines[0].text, "") == 0);
    SUMMA_TEST_ASSERT(buf.dirty);
    SUMMA_TEST_ASSERT(bred_buffer_redo(&buf));
    SUMMA_TEST_ASSERT(!buf.dirty);
    SUMMA_TEST_ASSERT(bred_buffer_undo(&buf));
    SUMMA_TEST_ASSERT(bred_buffer_insert_text(&buf, "branch", 6, true));
    SUMMA_TEST_ASSERT(buf.dirty);
    remove(tmp_path);
    bred_buffer_free(&buf);

    /* Key handling: C-_ (Ctrl+Shift+-), M-_, and Cmd+Shift+Z */
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 640, 400, 1));
    BredEditor ed = {0};
    SUMMA_TEST_ASSERT(bred_editor_init(&ed, &eng));
    BredBuffer* scratch = bred_editor_active_buffer(&ed);
    bred_buffer_insert_text(scratch, "X", 1, true);
    size_t len_after = scratch->lines[scratch->cursor_line].len;

    km_engine_inject_key(&eng, '-', true);
    eng.input.mods = KM_MOD_CTRL | KM_MOD_SHIFT;
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    km_engine_inject_key(&eng, '-', false);
    SUMMA_TEST_ASSERT_EQ(len_after - 1u, scratch->lines[scratch->cursor_line].len);

    km_engine_inject_key(&eng, '-', true);
    eng.input.mods = KM_MOD_ALT | KM_MOD_SHIFT;
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    km_engine_inject_key(&eng, '-', false);
    SUMMA_TEST_ASSERT_EQ(len_after, scratch->lines[scratch->cursor_line].len);

    km_engine_inject_key(&eng, 'z', true);
    eng.input.mods = KM_MOD_GUI;
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    km_engine_inject_key(&eng, 'z', false);
    SUMMA_TEST_ASSERT_EQ(len_after - 1u, scratch->lines[scratch->cursor_line].len);

    km_engine_inject_key(&eng, 'z', true);
    eng.input.mods = KM_MOD_GUI | KM_MOD_SHIFT;
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    km_engine_inject_key(&eng, 'z', false);
    SUMMA_TEST_ASSERT_EQ(len_after, scratch->lines[scratch->cursor_line].len);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_split_tree_and_per_pane_cursors(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    BredEditor ed = {0};
    SUMMA_TEST_ASSERT(bred_editor_init(&ed, &eng));

    /* Split right -> 2 panes, then move to pane 1 and split below -> 3 panes */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "split-window-right"));
    SUMMA_TEST_ASSERT_EQ(2u, ed.pane_count);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "other-window"));
    SUMMA_TEST_ASSERT_EQ(1u, ed.active_pane);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "split-window-below"));
    SUMMA_TEST_ASSERT_EQ(3u, ed.pane_count);

    /* Independent cursors on the same buffer (*scratch*) */
    ed.panes[0].cursor_line = 1;
    ed.panes[0].cursor_col  = 3;
    ed.panes[1].cursor_line = 6;
    ed.panes[1].cursor_col  = 4;
    ed.panes[2].cursor_line = 3;
    ed.panes[2].cursor_col  = 2;
    ed.active_pane          = 1;

    /* Cycle other-window across all 3 leaf panes in tree order */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "other-window"));
    SUMMA_TEST_ASSERT_EQ(2u, ed.active_pane);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "other-window"));
    SUMMA_TEST_ASSERT_EQ(0u, ed.active_pane);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "other-window"));
    SUMMA_TEST_ASSERT_EQ(1u, ed.active_pane);

    /* Editing in pane 1 preserves pane 0 cursor and adjusts below-edit cursors */
    BredBuffer* active_buf = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT_EQ(6u, active_buf->cursor_line);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(3u, ed.panes[0].cursor_col);

    km_engine_inject_key(&eng, KM_KEY_ENTER, true);
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    km_engine_inject_key(&eng, KM_KEY_ENTER, false);
    SUMMA_TEST_ASSERT_EQ(7u, ed.panes[1].cursor_line);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(3u, ed.panes[0].cursor_col);

    /* Resize & balance */
    float before_w = ed.panes[1].rect.w;
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "enlarge-window-horizontally"));
    SUMMA_TEST_ASSERT(ed.panes[1].rect.w > before_w);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "balance-windows"));
    SUMMA_TEST_ASSERT(ed.panes[0].rect.w > 0.0f && ed.panes[1].rect.w > 0.0f && ed.panes[2].rect.h > 0.0f);

    /* Render multi-pane outline cursor on inactive panes */
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_render(&ed, &eng);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(eng.draw.count > 20u);

    /* C-x 0 deletes active pane; C-x 1 keeps active pane even when active != 0 */
    size_t keep_line = ed.panes[1].cursor_line;
    ed.active_pane   = 2;
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "delete-window"));
    SUMMA_TEST_ASSERT_EQ(2u, ed.pane_count);
    ed.active_pane = 1;
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "delete-other-windows"));
    SUMMA_TEST_ASSERT_EQ(1u, ed.pane_count);
    SUMMA_TEST_ASSERT_EQ(keep_line, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT(!bred_editor_exec_command(&ed, "delete-window"));

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void send_key_step(KmEngine* eng, BredEditor* ed, int key, uint32_t mods) {
    km_engine_inject_key(eng, key, true);
    eng->input.mods = mods;
    km_engine_begin_step(eng, 0.016f);
    bred_editor_update(ed, &eng->input);
    km_engine_end_step(eng, false);
    km_engine_inject_key(eng, key, false);
    eng->input.mods = 0;
}

static void send_text_step(KmEngine* eng, BredEditor* ed, const char* s) {
    km_engine_inject_text(eng, s);
    km_engine_begin_step(eng, 0.016f);
    bred_editor_update(ed, &eng->input);
    km_engine_end_step(eng, false);
}

static void send_long_text_step(KmEngine* eng, BredEditor* ed, const char* s) {
    if (!s)
        return;
    size_t len = strlen(s);
    for (size_t off = 0; off < len; off += 48u) {
        char   chunk[49] = {};
        size_t take      = len - off;
        if (take > 48u)
            take = 48u;
        memcpy(chunk, s + off, take);
        chunk[take] = '\0';
        send_text_step(eng, ed, chunk);
    }
}

/* Whether evaluating `expr` prints text that contains `want`. */
static bool scm_has(BredEditor* ed, const char* expr, const char* want) {
    char out[1024] = {};
    return bred_editor_eval_cstr(ed, expr, out, sizeof(out)) && strstr(out, want) != nullptr;
}

/* Whether the active buffer is in major mode `mode`. */
static bool in_mode(BredEditor* ed, const char* mode) {
    char want[80];
    snprintf(want, sizeof(want), "\"%s\"", mode);
    return scm_has(ed, "(bred/buffer-mode)", want);
}

/* Ticks the editor until the Scheme compile is done, or `ms` milliseconds pass. */
static bool wait_compile(BredEditor* ed, unsigned ms) {
    for (unsigned waited = 0; waited <= ms; waited += 5u) {
        bred_editor_tick(ed);
        char out[32] = {};
        if (bred_editor_eval_cstr(ed, "(bred/compile-running?)", out, sizeof(out)) && strcmp(out, "#f") == 0)
            return true;
        const struct timespec ts = {0, 5000000L};
        nanosleep(&ts, nullptr);
    }
    return false;
}

/* The exit code of the last compile, or -1 while one runs. */
static int compile_status(BredEditor* ed) {
    char out[32] = {};
    if (!bred_editor_eval_cstr(ed, "(bred/compile-status)", out, sizeof(out)) || strcmp(out, "#f") == 0)
        return -1;
    return atoi(out);
}

/* The 0-based line of the active buffer that ends with `suffix`, or BRED_INVALID_IDX. */
static size_t line_ending_with(BredEditor* ed, const char* suffix) {
    const BredBuffer* buf = bred_editor_active_buffer(ed);
    const size_t      sl  = strlen(suffix);
    for (size_t i = 0; i < buf->line_count; ++i) {
        const size_t n = strlen(buf->lines[i].text);
        if (n >= sl && strcmp(buf->lines[i].text + n - sl, suffix) == 0)
            return i;
    }
    return BRED_INVALID_IDX;
}

static void move_point_to(BredEditor* ed, size_t line) {
    ed->panes[0].cursor_line = line;
    ed->panes[0].cursor_col  = 0;
    bred_editor_load_pane_cursor(ed);
}

static void test_help_system_and_command_registry(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    BredEditor ed = {0};
    SUMMA_TEST_ASSERT(bred_editor_init(&ed, &eng));

    /* Registry lookup & Scheme docstring */
    const BredCommand* c_eval = bred_cmd_find(ed.cmds, ed.cmd_count, "eval-last-sexp");
    SUMMA_TEST_ASSERT(c_eval != nullptr);
    SUMMA_TEST_ASSERT(strstr(c_eval->doc, "Evaluate") != nullptr);

    char out[128] = {0};
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(
        &ed, "(km/host-call \"register-command\" \"my-doc-cmd:(+ 1 2)\x1fReturns three\")", out, sizeof(out)));
    const BredCommand* c_doc = bred_cmd_find(ed.cmds, ed.cmd_count, "my-doc-cmd");
    SUMMA_TEST_ASSERT(c_doc != nullptr);
    SUMMA_TEST_ASSERT(strcmp(c_doc->doc, "Returns three") == 0);

    /* F1 opens categorized *help* buffer (read-only) and 'q' returns to *scratch* */
    send_key_step(&eng, &ed, KM_KEY_F1, 0);
    BredBuffer* help = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(strcmp(help->name, "*help*") == 0);
    SUMMA_TEST_ASSERT(help->read_only);
    SCOPED_CSTR(help_txt, bred_buffer_to_string(help, nullptr)) {
        SUMMA_TEST_ASSERT(strstr(help_txt, "## Navigation") != nullptr);
        SUMMA_TEST_ASSERT(strstr(help_txt, "## Windows") != nullptr);
        SUMMA_TEST_ASSERT(strstr(help_txt, "my-doc-cmd") != nullptr);
    }
    send_key_step(&eng, &ed, 'q', 0);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->name, "*scratch*") == 0);

    /* C-h b lists active bindings */
    send_key_step(&eng, &ed, 'h', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'b', 0);
    help = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(strcmp(help->name, "*help*") == 0);
    SCOPED_CSTR(b_txt, bred_buffer_to_string(help, nullptr)) {
        SUMMA_TEST_ASSERT(strstr(b_txt, "C-x C-e") != nullptr);
        SUMMA_TEST_ASSERT(strstr(b_txt, "word-count") != nullptr);
    }
    send_key_step(&eng, &ed, 'q', 0);

    /* C-h k describes both single chords (C-f) and prefix chords (C-x C-e) */
    send_key_step(&eng, &ed, 'h', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'k', 0);
    SUMMA_TEST_ASSERT(ed.describe_key_mode);
    send_key_step(&eng, &ed, 'f', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(!ed.describe_key_mode);
    help = bred_editor_active_buffer(&ed);
    SCOPED_CSTR(k1_txt, bred_buffer_to_string(help, nullptr)) {
        SUMMA_TEST_ASSERT(strstr(k1_txt, "forward-char") != nullptr);
    }
    send_key_step(&eng, &ed, 'q', 0);

    send_key_step(&eng, &ed, 'h', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'k', 0);
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(ed.describe_key_mode && ed.describe_key_has_prefix);
    send_key_step(&eng, &ed, 'e', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(!ed.describe_key_mode);
    help = bred_editor_active_buffer(&ed);
    SCOPED_CSTR(k2_txt, bred_buffer_to_string(help, nullptr)) {
        SUMMA_TEST_ASSERT(strstr(k2_txt, "eval-last-sexp") != nullptr);
    }
    send_key_step(&eng, &ed, 'q', 0);

    /* C-h f describe-command & C-h a apropos */
    send_key_step(&eng, &ed, 'h', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'f', 0);
    send_text_step(&eng, &ed, "split-window-right");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    help = bred_editor_active_buffer(&ed);
    SCOPED_CSTR(f_txt, bred_buffer_to_string(help, nullptr)) {
        SUMMA_TEST_ASSERT(strstr(f_txt, "C-x 3") != nullptr);
    }
    send_key_step(&eng, &ed, 'q', 0);

    send_key_step(&eng, &ed, 'h', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'a', 0);
    send_text_step(&eng, &ed, "window");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    help = bred_editor_active_buffer(&ed);
    SCOPED_CSTR(a_txt, bred_buffer_to_string(help, nullptr)) {
        SUMMA_TEST_ASSERT(strstr(a_txt, "other-window") != nullptr);
        SUMMA_TEST_ASSERT(strstr(a_txt, "delete-window") != nullptr);
    }

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_minibuffer_completion_history_and_lifecycle(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    BredEditor ed = {0};
    SUMMA_TEST_ASSERT(bred_editor_init(&ed, &eng));

    /* Dynamic buffer table (> 16 buffers) & BRED_INVALID_IDX sentinel */
    SUMMA_TEST_ASSERT_EQ(BRED_INVALID_IDX, bred_editor_find_or_create_buffer(&ed, ""));
    SUMMA_TEST_ASSERT_EQ(BRED_INVALID_IDX, bred_editor_open_file(&ed, nullptr));
    for (int i = 0; i < 20; ++i) {
        char bname[32];
        snprintf(bname, sizeof(bname), "dyn-%d", i);
        size_t idx = bred_editor_find_or_create_buffer(&ed, bname);
        SUMMA_TEST_ASSERT(idx != BRED_INVALID_IDX);
    }
    SUMMA_TEST_ASSERT(ed.buffer_count >= 22u);

    /* *messages* is read-only and blocks typing */
    size_t msg_idx = bred_editor_find_buffer(&ed, "*messages*");
    SUMMA_TEST_ASSERT(msg_idx != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(ed.buffers[msg_idx].read_only);
    SUMMA_TEST_ASSERT(!bred_buffer_insert_char(&ed.buffers[msg_idx], 'Z', true));

    /* Minibuffer cursor editing (C-a, C-e, Left, Delete) and > 128 byte capacity */
    send_key_step(&eng, &ed, 'x', KM_MOD_ALT);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_MX, ed.mini_mode);
    send_text_step(&eng, &ed, "abXYcd");
    send_key_step(&eng, &ed, 'a', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(0u, ed.mini_cursor);
    send_key_step(&eng, &ed, KM_KEY_RIGHT, 0);
    send_key_step(&eng, &ed, KM_KEY_RIGHT, 0);
    send_key_step(&eng, &ed, KM_KEY_DELETE, 0);
    send_key_step(&eng, &ed, KM_KEY_DELETE, 0);
    SUMMA_TEST_ASSERT(strcmp(ed.mini_input, "abcd") == 0);
    send_key_step(&eng, &ed, 'e', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(4u, ed.mini_cursor);
    char long_pad[181];
    memset(long_pad, 'z', 180);
    long_pad[180] = '\0';
    for (int p = 0; p < 180; p += 30) {
        char chunk[31];
        memcpy(chunk, long_pad + p, 30);
        chunk[30] = '\0';
        send_text_step(&eng, &ed, chunk);
    }
    SUMMA_TEST_ASSERT(strlen(ed.mini_input) == 184u);
    send_key_step(&eng, &ed, 'g', KM_MOD_CTRL);

    /* Command completion (Tab LCP + cycling) + per-mode history */
    send_key_step(&eng, &ed, 'x', KM_MOD_ALT);
    send_text_step(&eng, &ed, "split-w");
    send_key_step(&eng, &ed, KM_KEY_TAB, 0);
    SUMMA_TEST_ASSERT(strcmp(ed.mini_input, "split-window-") == 0);
    SUMMA_TEST_ASSERT(ed.mini_cand_count >= 2u);
    send_key_step(&eng, &ed, KM_KEY_TAB, 0);
    SUMMA_TEST_ASSERT(strcmp(ed.mini_input, "split-window-below") == 0);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ(2u, ed.pane_count);

    send_key_step(&eng, &ed, 'x', KM_MOD_ALT);
    send_key_step(&eng, &ed, KM_KEY_UP, 0);
    SUMMA_TEST_ASSERT(strcmp(ed.mini_input, "split-window-below") == 0);
    send_key_step(&eng, &ed, 'g', KM_MOD_CTRL);

    /* Filesystem path Tab completion in temp dir */
    char tmp_dir[128];
    char tmp_file[160];
    snprintf(tmp_dir, sizeof(tmp_dir), "/tmp/bred_comp_%d", (int)getpid());
    mkdir(tmp_dir, 0755);
    snprintf(tmp_file, sizeof(tmp_file), "%s/alpha_target.scm", tmp_dir);
    FILE* tf = fopen(tmp_file, "wb");
    SUMMA_TEST_ASSERT(tf != nullptr);
    if (tf) {
        fprintf(tf, "(+ 1 2)\n");
        fclose(tf);
    }
    char pfx[160];
    snprintf(pfx, sizeof(pfx), "%s/alp", tmp_dir);
    bred_minibuffer_open(&ed, BRED_MINI_FIND_FILE, pfx);
    SUMMA_TEST_ASSERT(bred_minibuffer_complete(&ed));
    SUMMA_TEST_ASSERT(strcmp(ed.mini_input, tmp_file) == 0);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->path, tmp_file) == 0);

    /* Write-file (Save As) + revert-buffer */
    char tmp_file2[160];
    snprintf(tmp_file2, sizeof(tmp_file2), "%s/beta_saved.scm", tmp_dir);
    bred_minibuffer_open(&ed, BRED_MINI_WRITE_FILE, tmp_file2);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->path, tmp_file2) == 0);
    SUMMA_TEST_ASSERT(!bred_editor_active_buffer(&ed)->dirty);

    BredBuffer* fbuf = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(bred_buffer_insert_text(fbuf, "; extra", 7, true));
    SUMMA_TEST_ASSERT(fbuf->dirty);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "revert-buffer"));
    SUMMA_TEST_ASSERT(!fbuf->dirty);
    SUMMA_TEST_ASSERT(strcmp(fbuf->lines[0].text, "(+ 1 2)") == 0);

    /* list-buffers (*buffers* read-only) & kill-buffer with pane remapping */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "list-buffers"));
    BredBuffer* lbuf = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(strcmp(lbuf->name, "*buffers*") == 0);
    SUMMA_TEST_ASSERT(lbuf->read_only);
    send_key_step(&eng, &ed, 'q', 0);

    size_t dyn5 = bred_editor_find_buffer(&ed, "dyn-5");
    SUMMA_TEST_ASSERT(dyn5 != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(bred_editor_kill_buffer(&ed, dyn5));
    SUMMA_TEST_ASSERT_EQ(BRED_INVALID_IDX, bred_editor_find_buffer(&ed, "dyn-5"));

    /* Dirty-quit confirmation on C-x C-c */
    fbuf = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(bred_buffer_insert_text(fbuf, "dirty", 5, true));
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'c', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_CONFIRM_QUIT, ed.mini_mode);
    SUMMA_TEST_ASSERT(!ed.quit_requested);
    send_key_step(&eng, &ed, 'n', 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);
    SUMMA_TEST_ASSERT(!ed.quit_requested);

    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'c', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'y', 0);
    SUMMA_TEST_ASSERT(ed.quit_requested);

    remove(tmp_file);
    remove(tmp_file2);
    rmdir(tmp_dir);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void destroy_scoped_span_list(BredSpanList list) {
    bred_span_list_free(&list);
}
#define SCOPED_SPAN_LIST(var) SUMMA_TEST_SCOPED_VALUE(BredSpanList, var, (BredSpanList){0}, destroy_scoped_span_list)

typedef KmEngine*   ScopedKmEnginePtr;
typedef BredEditor* ScopedBredEditorPtr;

static KmEngine* syn_make_engine(void) {
    KmEngine* eng = calloc(1u, sizeof(KmEngine));
    if (eng && !km_engine_init(eng, 800, 600, 1)) {
        free(eng);
        return nullptr;
    }
    return eng;
}
static void syn_destroy_engine(KmEngine* eng) {
    if (!eng)
        return;
    km_engine_free(eng);
    free(eng);
}
static BredEditor* syn_make_editor(KmEngine* eng) {
    BredEditor* ed = calloc(1u, sizeof(BredEditor));
    if (!ed)
        return nullptr;
    BredInitOptions opts = {.no_init = true};
    if (!bred_editor_init_with_options(ed, eng, &opts)) {
        free(ed);
        return nullptr;
    }
    return ed;
}
static void syn_destroy_editor(BredEditor* ed) {
    if (!ed)
        return;
    bred_editor_free(ed);
    free(ed);
}

#define SCOPED_SYN_EDITOR(eng, ed)                                                         \
    SUMMA_TEST_SCOPED_VALUE(ScopedKmEnginePtr, eng, syn_make_engine(), syn_destroy_engine) \
    SUMMA_TEST_SCOPED_VALUE(ScopedBredEditorPtr, ed, syn_make_editor(eng), syn_destroy_editor)

/* Highlights one line as built-in mode `mode` does: with the highlighter bred/lisp/modes/<lang>.scm defines. */
static void
mode_line(BredEditor* ed, BredMajorMode mode, const char* text, size_t len, BredLexState* st, BredSpanList* out) {
    BredHighlighter* const hl = ed ? bred_mode_highlighter(&ed->modes, mode) : nullptr;
    SUMMA_TEST_ASSERT(hl != nullptr);
    out->count = 0u;
    if (hl)
        bred_highlighter_line(hl, text, len, st, out);
}

/* Inside a construct that spans lines: a string, a comment, a tag ... */
static bool in_region(BredLexState st) {
    return st.highlighter_state != 0;
}

static BredMajorMode detect(const BredEditor* ed, const char* name, const char* path) {
    return bred_modes_detect(ed ? &ed->modes : nullptr, name, path, nullptr, 0u);
}

static BredMajorMode detect_content(const BredEditor* ed, const char* name, const char* first_line) {
    return bred_modes_detect(ed ? &ed->modes : nullptr, name, name, first_line, strlen(first_line));
}

static bool span_has_kind(const BredSpanList* spans, BredTokKind kind) {
    for (size_t i = 0; i < spans->count; ++i) {
        if (spans->items[i].kind == kind)
            return true;
    }
    return false;
}

/* The built-in language modes, as bred/lisp/modes defines them in an editor. */
static void test_builtin_modes_detect_and_highlight(BredEditor* ed) {
    SUMMA_TEST_ASSERT(ed != nullptr);
    /* Mode detection */
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_SCHEME, detect(ed, "*scratch*", ""));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_SCHEME, detect(ed, "init.scm", "bred/lisp/init.scm"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_C, detect(ed, "main.c", "bred/main.c"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_DAYBREAK, detect(ed, "001.day", "daybreak/examples/euler/001.day"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_DRON, detect(ed, "snap.dron", "snap.dron"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_MARKDOWN, detect(ed, "README.md", "bred/README.md"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_BAZEL, detect(ed, "BUILD.bazel", "bred/BUILD.bazel"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_BAZEL, detect(ed, "defs.bzl", "defs.bzl"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_FUNDAMENTAL, detect(ed, "notes.txt", "notes.txt"));

    SCOPED_SPAN_LIST(spans) {
        BredLexState st = {0};

        /* Scheme multi-line block comment & tokens */
        const char* s1 = "#| outer #| inner";
        const char* s2 = "still comment |# (define x (+ 1 2)) ; inline";
        const char* s3 = "comment end |# (bred/insert! \"hi\")";
        mode_line(ed, BRED_MODE_SCHEME, s1, strlen(s1), &st, &spans);
        SUMMA_TEST_ASSERT_EQ(2u, st.block_comment_depth);
        mode_line(ed, BRED_MODE_SCHEME, s2, strlen(s2), &st, &spans);
        SUMMA_TEST_ASSERT_EQ(1u, st.block_comment_depth);
        SUMMA_TEST_ASSERT(span_has_kind(&spans, BRED_TOK_COMMENT));
        mode_line(ed, BRED_MODE_SCHEME, s3, strlen(s3), &st, &spans);
        SUMMA_TEST_ASSERT_EQ(0u, st.block_comment_depth);
        SUMMA_TEST_ASSERT(span_has_kind(&spans, BRED_TOK_BUILTIN));
        SUMMA_TEST_ASSERT(span_has_kind(&spans, BRED_TOK_STRING));

        /* C multi-line block comment, preproc, types, constants */
        st = (BredLexState){0};
        mode_line(ed, BRED_MODE_C, "#include <stdio.h>", 18, &st, &spans);
        SUMMA_TEST_ASSERT(span_has_kind(&spans, BRED_TOK_PREPROC));
        mode_line(ed, BRED_MODE_C, "/* start", 8, &st, &spans);
        SUMMA_TEST_ASSERT(st.block_comment_depth == 1u);
        mode_line(ed, BRED_MODE_C, "end */ size_t n = 0x2a; void* p = nullptr;", 42, &st, &spans);
        SUMMA_TEST_ASSERT(st.block_comment_depth == 0u);
        SUMMA_TEST_ASSERT(span_has_kind(&spans, BRED_TOK_TYPE));
        SUMMA_TEST_ASSERT(span_has_kind(&spans, BRED_TOK_NUMBER));
        SUMMA_TEST_ASSERT(span_has_kind(&spans, BRED_TOK_CONSTANT));

        /* Daybreak, DRON, Markdown, Bazel */
        st = (BredLexState){0};
        mode_line(ed, BRED_MODE_DAYBREAK, "fun main() do ? note", 20, &st, &spans);
        SUMMA_TEST_ASSERT(span_has_kind(&spans, BRED_TOK_KEYWORD));
        SUMMA_TEST_ASSERT(span_has_kind(&spans, BRED_TOK_COMMENT));

        st = (BredLexState){0};
        mode_line(ed, BRED_MODE_DRON, "{:tag ^Node @root nil #x\"ff\"}", 28, &st, &spans);
        SUMMA_TEST_ASSERT(span_has_kind(&spans, BRED_TOK_KEYWORD));
        SUMMA_TEST_ASSERT(span_has_kind(&spans, BRED_TOK_TYPE));
        SUMMA_TEST_ASSERT(span_has_kind(&spans, BRED_TOK_BUILTIN));
        SUMMA_TEST_ASSERT(span_has_kind(&spans, BRED_TOK_CONSTANT));
        SUMMA_TEST_ASSERT(span_has_kind(&spans, BRED_TOK_STRING));

        st = (BredLexState){0};
        mode_line(ed, BRED_MODE_MARKDOWN, "# Heading", 9, &st, &spans);
        SUMMA_TEST_ASSERT(span_has_kind(&spans, BRED_TOK_KEYWORD));
        mode_line(ed, BRED_MODE_MARKDOWN, "```c", 4, &st, &spans);
        SUMMA_TEST_ASSERT(in_region(st));
        mode_line(ed, BRED_MODE_MARKDOWN, "int x = 1;", 10, &st, &spans);
        SUMMA_TEST_ASSERT(span_has_kind(&spans, BRED_TOK_STRING));
        mode_line(ed, BRED_MODE_MARKDOWN, "```", 3, &st, &spans);
        SUMMA_TEST_ASSERT(!in_region(st));

        st = (BredLexState){0};
        mode_line(ed, BRED_MODE_BAZEL, "\"\"\"multi", 8, &st, &spans);
        SUMMA_TEST_ASSERT(in_region(st));
        mode_line(ed, BRED_MODE_BAZEL, "end\"\"\" cc_library(name = \"a\")", 29, &st, &spans);
        SUMMA_TEST_ASSERT(!in_region(st));
        SUMMA_TEST_ASSERT(span_has_kind(&spans, BRED_TOK_BUILTIN));
    }
}

static void test_syntax_highlighting_modes_and_parens(void) {
    SCOPED_SYN_EDITOR(seng, sed) {
        test_builtin_modes_detect_and_highlight(sed);
    }
    /* show-paren-mode & headless multi-color render */
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    BredEditor ed = {0};
    SUMMA_TEST_ASSERT(bred_editor_init(&ed, &eng));

    BredBuffer* scratch = bred_editor_active_buffer(&ed);
    size_t      sl = 0, sc = 0, dl = 0, dc = 0;
    bool        mm = false;
    /* Cursor starts right after ')' on line 6: `(fact 6)` */
    SUMMA_TEST_ASSERT(bred_syntax_find_matching_paren(scratch, 6, scratch->lines[6].len, &sl, &sc, &dl, &dc, &mm));
    SUMMA_TEST_ASSERT(!mm);
    SUMMA_TEST_ASSERT_EQ(6u, dl);
    SUMMA_TEST_ASSERT_EQ(0u, dc);

    /* Render *scratch* and verify multiple distinct text colors in KmDrawList */
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_render(&ed, &eng);
    km_engine_end_step(&eng, true);
    KmColor seen[16];
    size_t  n_colors = 0;
    for (size_t i = 0; i < eng.draw.count; ++i) {
        if (eng.draw.cmds[i].kind != KM_CMD_TEXT)
            continue;
        KmColor c   = eng.draw.cmds[i].color;
        bool    dup = false;
        for (size_t j = 0; j < n_colors; ++j) {
            if (memcmp(&seen[j], &c, sizeof(c)) == 0) {
                dup = true;
                break;
            }
        }
        if (!dup && n_colors < 16)
            seen[n_colors++] = c;
    }
    SUMMA_TEST_ASSERT(n_colors >= 4u);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_navigation_scrolling_and_ergonomics(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    BredEditor ed = {0};
    SUMMA_TEST_ASSERT(bred_editor_init(&ed, &eng));

    /* goal_col preservation across a short line */
    size_t bi = bred_editor_find_or_create_buffer(&ed, "nav.scm");
    SUMMA_TEST_ASSERT(bi != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(&ed, bi));
    BredBuffer* buf = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "abcdefghijklmnopqrst\nhi\n0123456789abcdefghij"));
    bred_editor_sync_for_render(&ed);
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 15;
    ed.panes[0].goal_col    = 15;
    send_key_step(&eng, &ed, 'n', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(2u, ed.panes[0].cursor_col);
    send_key_step(&eng, &ed, 'n', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(2u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(15u, ed.panes[0].cursor_col);

    /* Word navigation and deletion (M-f, M-b, M-d, M-Backspace) */
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "alpha beta gamma"));
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 0;
    ed.panes[0].goal_col    = 0;
    send_key_step(&eng, &ed, 'f', KM_MOD_ALT);
    SUMMA_TEST_ASSERT_EQ(5u, ed.panes[0].cursor_col);
    send_key_step(&eng, &ed, 'd', KM_MOD_ALT);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "alpha gamma") == 0);
    send_key_step(&eng, &ed, 'f', KM_MOD_ALT);
    send_key_step(&eng, &ed, 'b', KM_MOD_ALT);
    SUMMA_TEST_ASSERT_EQ(6u, ed.panes[0].cursor_col);
    send_key_step(&eng, &ed, KM_KEY_BACKSPACE, KM_MOD_ALT);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "gamma") == 0);

    /* S-expr navigation & kill (C-M-f, C-M-b, C-M-k) */
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "(one (two 3)) tail"));
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 0;
    ed.panes[0].goal_col    = 0;
    send_key_step(&eng, &ed, 'f', KM_MOD_CTRL | KM_MOD_ALT);
    SUMMA_TEST_ASSERT_EQ(13u, ed.panes[0].cursor_col);
    send_key_step(&eng, &ed, 'b', KM_MOD_CTRL | KM_MOD_ALT);
    SUMMA_TEST_ASSERT_EQ(0u, ed.panes[0].cursor_col);
    send_key_step(&eng, &ed, 'k', KM_MOD_CTRL | KM_MOD_ALT);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, " tail") == 0);

    /* Auto-indent on Enter & C-o open-line */
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "  (define (f x)"));
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 15;
    ed.panes[0].goal_col    = 15;
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(4u, ed.panes[0].cursor_col);
    send_key_step(&eng, &ed, 'o', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(3u, buf->line_count);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(4u, ed.panes[0].cursor_col);

    /* Multi-page buffer: PgDn/PgUp/C-v/M-v/M-</M->/C-l & dynamic gutter (>999 lines) */
    char   big[16000];
    size_t pos = 0;
    for (int i = 0; i < 1200; ++i) {
        int w = snprintf(big + pos, sizeof(big) - pos, "line %d\n", i);
        if (w <= 0 || pos + (size_t)w >= sizeof(big))
            break;
        pos += (size_t)w;
    }
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, big));
    ed.panes[0].cursor_line           = 0;
    ed.panes[0].cursor_col            = 0;
    ed.panes[0].goal_col              = 0;
    ed.panes[0].scroll_line           = 0;
    ed.panes[0].ensure_cursor_visible = true;
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_render(&ed, &eng);
    km_engine_end_step(&eng, false);
    /* 1201 lines -> 4 digits -> gutter_w = (4 + 2) * 12 = 72 */
    SUMMA_TEST_ASSERT(ed.panes[0].gutter_w > 60.0f);

    send_key_step(&eng, &ed, KM_KEY_PGDN, 0);
    SUMMA_TEST_ASSERT(ed.panes[0].cursor_line > 10u);
    size_t after_pgdn = ed.panes[0].cursor_line;
    send_key_step(&eng, &ed, KM_KEY_PGUP, 0);
    SUMMA_TEST_ASSERT(ed.panes[0].cursor_line < after_pgdn);

    send_key_step(&eng, &ed, '.', KM_MOD_ALT | KM_MOD_SHIFT); /* M-> */
    SUMMA_TEST_ASSERT_EQ(buf->line_count - 1u, ed.panes[0].cursor_line);
    send_key_step(&eng, &ed, ',', KM_MOD_ALT | KM_MOD_SHIFT); /* M-< */
    SUMMA_TEST_ASSERT_EQ(0u, ed.panes[0].cursor_line);

    /* C-l recenter cycle (center -> top -> bottom) */
    ed.panes[0].cursor_line = 200;
    send_key_step(&eng, &ed, 'l', KM_MOD_CTRL);
    size_t center_scroll = ed.panes[0].scroll_line;
    SUMMA_TEST_ASSERT(center_scroll < 200u);
    send_key_step(&eng, &ed, 'l', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(200u, ed.panes[0].scroll_line);
    send_key_step(&eng, &ed, 'l', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(ed.panes[0].scroll_line < center_scroll);

    /* Horizontal scroll clamping on 200-char line + soft_wrap toggle */
    char long_line[220];
    memset(long_line, 'x', 200);
    long_line[200] = '\0';
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, long_line));
    ed.panes[0].cursor_line           = 0;
    ed.panes[0].cursor_col            = 190;
    ed.panes[0].goal_col              = 190;
    ed.panes[0].ensure_cursor_visible = true;
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_render(&ed, &eng);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(ed.panes[0].scroll_col > 100u);

    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "toggle-word-wrap"));
    SUMMA_TEST_ASSERT(ed.soft_wrap);
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_render(&ed, &eng);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT_EQ(0u, ed.panes[0].scroll_col);

    /* Font zoom C-x C-+, C-x C--, C-x C-0 */
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, '+', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(ed.font_scale > 2.0f);
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, '-', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(ed.font_scale > 1.9f && ed.font_scale < 2.1f);
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, '+', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, '0', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(ed.font_scale > 1.9f && ed.font_scale < 2.1f);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

typedef struct {
    char buf[512];
} MockClipboard;

static char* mock_clip_get(void* ud) {
    MockClipboard* mc  = ud;
    size_t         len = strlen(mc->buf);
    char*          out = malloc(len + 1u);
    if (out)
        memcpy(out, mc->buf, len + 1u);
    return out;
}

static bool mock_clip_set(const char* text, void* ud) {
    MockClipboard* mc = ud;
    snprintf(mc->buf, sizeof(mc->buf), "%.511s", text ? text : "");
    return true;
}

static void test_mark_region_kill_ring_and_clipboard(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    MockClipboard clip = {0};
    km_engine_set_clipboard_hooks(&eng, mock_clip_get, mock_clip_set, &clip);
    BredEditor ed = {0};
    SUMMA_TEST_ASSERT(bred_editor_init(&ed, &eng));

    size_t bi = bred_editor_find_or_create_buffer(&ed, "region.scm");
    SUMMA_TEST_ASSERT(bi != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(&ed, bi));
    BredBuffer* buf = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "hello world\nfoo bar"));

    /* C-SPC + move + M-w (copy) + clipboard sync */
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 0;
    send_key_step(&eng, &ed, ' ', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(ed.panes[0].mark_active);
    for (int i = 0; i < 5; ++i)
        send_key_step(&eng, &ed, KM_KEY_RIGHT, 0);
    send_key_step(&eng, &ed, 'w', KM_MOD_ALT);
    SUMMA_TEST_ASSERT(!ed.panes[0].mark_active);
    SUMMA_TEST_ASSERT(strcmp(clip.buf, "hello") == 0);

    /* Shift+Arrow selection & plain arrow cancel */
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 6;
    send_key_step(&eng, &ed, KM_KEY_RIGHT, KM_MOD_SHIFT);
    send_key_step(&eng, &ed, KM_KEY_RIGHT, KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT(ed.panes[0].mark_active && ed.panes[0].mark_from_shift);
    SUMMA_TEST_ASSERT_EQ(6u, ed.panes[0].mark_col);
    SUMMA_TEST_ASSERT_EQ(8u, ed.panes[0].cursor_col);
    send_key_step(&eng, &ed, KM_KEY_RIGHT, 0);
    SUMMA_TEST_ASSERT(!ed.panes[0].mark_active);

    /* C-x C-x exchange point and mark, then C-w kill-region */
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 6;
    send_key_step(&eng, &ed, ' ', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'e', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(6u, ed.panes[0].cursor_col);
    SUMMA_TEST_ASSERT_EQ(11u, ed.panes[0].mark_col);
    send_key_step(&eng, &ed, 'w', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "hello ") == 0);
    SUMMA_TEST_ASSERT(strcmp(clip.buf, "world") == 0);

    /* Consecutive C-k appends (after C-a breaks previous kill sequence) */
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "one\ntwo\nthree"));
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 0;
    send_key_step(&eng, &ed, 'a', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'k', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'k', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'k', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_kill_newest(&ed), "one\ntwo") == 0);

    /* C-y + M-y yank-pop cycling */
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, ""));
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 0;
    send_key_step(&eng, &ed, 'y', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "one") == 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[1].text, "two") == 0);
    send_key_step(&eng, &ed, 'y', KM_MOD_ALT);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "world") == 0);

    /* External clipboard paste via Cmd-v, and Cmd-a + Cmd-c + Cmd-x */
    snprintf(clip.buf, sizeof(clip.buf), "from_os");
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, ""));
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 0;
    send_key_step(&eng, &ed, 'v', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "from_os") == 0);
    send_key_step(&eng, &ed, 'a', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(ed.panes[0].mark_active);
    send_key_step(&eng, &ed, 'x', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "") == 0);
    SUMMA_TEST_ASSERT(strcmp(clip.buf, "from_os") == 0);

    /* comment-dwim (M-;) across Scheme, C, Daybreak, Bazel */
    struct ModeCase {
        const char* cmd;
        const char* expected;
    };
    static const struct ModeCase CASES[] = {
        {"scheme-mode", "; alpha"},
        {"c-mode", "// alpha"},
        {"daybreak-mode", "? alpha"},
        {"bazel-mode", "# alpha"},
    };
    for (size_t i = 0; i < sizeof(CASES) / sizeof(CASES[0]); ++i) {
        SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, CASES[i].cmd));
        SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "alpha\nbeta"));
        ed.panes[0].cursor_line = 0;
        ed.panes[0].cursor_col  = 0;
        send_key_step(&eng, &ed, ' ', KM_MOD_CTRL);
        send_key_step(&eng, &ed, 'n', KM_MOD_CTRL);
        send_key_step(&eng, &ed, 'e', KM_MOD_CTRL);
        send_key_step(&eng, &ed, ';', KM_MOD_ALT);
        SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, CASES[i].expected) == 0);
        /* Toggle back off */
        ed.panes[0].cursor_line = 0;
        ed.panes[0].cursor_col  = 0;
        send_key_step(&eng, &ed, ' ', KM_MOD_CTRL);
        send_key_step(&eng, &ed, 'n', KM_MOD_CTRL);
        send_key_step(&eng, &ed, 'e', KM_MOD_CTRL);
        send_key_step(&eng, &ed, ';', KM_MOD_ALT);
        SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "alpha") == 0);
    }

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_isearch_query_replace_and_goto_line(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    BredEditor ed = {0};
    SUMMA_TEST_ASSERT(bred_editor_init(&ed, &eng));

    BredBuffer* buf = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "foo one\nbar foo two\nfoo three\nline four\nfoo five"));
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 5;
    ed.panes[0].scroll_line = 1;
    bred_editor_load_pane_cursor(&ed);

    /* C-s incremental search forward: matches foo on lines 0, 1, 2, 4 (total 4) */
    send_key_step(&eng, &ed, 's', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_ISEARCH_FWD, ed.mini_mode);
    send_text_step(&eng, &ed, "foo");
    SUMMA_TEST_ASSERT(ed.isearch_found);
    SUMMA_TEST_ASSERT(!ed.isearch_wrapped);
    SUMMA_TEST_ASSERT_EQ(4u, ed.isearch_match_total);
    SUMMA_TEST_ASSERT_EQ(2u, ed.isearch_match_idx);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(7u, ed.panes[0].cursor_col);

    /* Render while active isearch highlights visible matches */
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_render(&ed, &eng);
    km_engine_end_step(&eng, true);
    SUMMA_TEST_ASSERT(eng.draw.count > 10u);

    /* C-g cancels and restores cursor and scroll */
    send_key_step(&eng, &ed, 'g', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);
    SUMMA_TEST_ASSERT_EQ(0u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(5u, ed.panes[0].cursor_col);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].scroll_line);

    /* Forward search stepping and wrap-around */
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 0;
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, 's', KM_MOD_CTRL);
    send_text_step(&eng, &ed, "foo");
    SUMMA_TEST_ASSERT_EQ(1u, ed.isearch_match_idx);
    SUMMA_TEST_ASSERT_EQ(0u, ed.panes[0].cursor_line);

    send_key_step(&eng, &ed, 's', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(2u, ed.isearch_match_idx);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].cursor_line);

    send_key_step(&eng, &ed, 's', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(3u, ed.isearch_match_idx);
    SUMMA_TEST_ASSERT_EQ(2u, ed.panes[0].cursor_line);

    send_key_step(&eng, &ed, 's', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(4u, ed.isearch_match_idx);
    SUMMA_TEST_ASSERT_EQ(4u, ed.panes[0].cursor_line);

    send_key_step(&eng, &ed, 's', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(ed.isearch_wrapped);
    SUMMA_TEST_ASSERT_EQ(1u, ed.isearch_match_idx);
    SUMMA_TEST_ASSERT_EQ(0u, ed.panes[0].cursor_line);

    /* Accept with Enter saves last_search; C-s C-s recalls it */
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);
    SUMMA_TEST_ASSERT(strcmp(ed.last_search, "foo") == 0);
    SUMMA_TEST_ASSERT_EQ(3u, ed.panes[0].cursor_col);

    send_key_step(&eng, &ed, 's', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 's', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(2u, ed.isearch_match_idx);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].cursor_line);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);

    /* C-r incremental search backward + wrap */
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 2;
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, 'r', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_ISEARCH_BWD, ed.mini_mode);
    send_text_step(&eng, &ed, "foo");
    SUMMA_TEST_ASSERT_EQ(1u, ed.isearch_match_idx);
    SUMMA_TEST_ASSERT_EQ(0u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(0u, ed.panes[0].cursor_col);
    send_key_step(&eng, &ed, 'r', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(ed.isearch_wrapped);
    SUMMA_TEST_ASSERT_EQ(4u, ed.isearch_match_idx);
    SUMMA_TEST_ASSERT_EQ(4u, ed.panes[0].cursor_line);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);

    /* M-% query-replace with y, n, q, then ! (replace all + undo) */
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 0;
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, '5', KM_MOD_ALT | KM_MOD_SHIFT); /* M-% */
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_QREPL_FROM, ed.mini_mode);
    send_text_step(&eng, &ed, "foo");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_QREPL_TO, ed.mini_mode);
    send_text_step(&eng, &ed, "BAZ");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_QREPL_ACT, ed.mini_mode);
    send_key_step(&eng, &ed, 'y', 0); /* replace line 0 */
    send_key_step(&eng, &ed, 'n', 0); /* skip line 1 */
    send_key_step(&eng, &ed, 'q', 0); /* quit before line 2 */
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "BAZ one") == 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[1].text, "bar foo two") == 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[2].text, "foo three") == 0);

    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 0;
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, '5', KM_MOD_ALT | KM_MOD_SHIFT);
    send_text_step(&eng, &ed, "foo");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    send_text_step(&eng, &ed, "QUX");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    send_key_step(&eng, &ed, '!', 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[1].text, "bar QUX two") == 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[2].text, "QUX three") == 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[4].text, "QUX five") == 0);
    /* Single undo reverts the entire '!' group */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "undo"));
    SUMMA_TEST_ASSERT(strcmp(buf->lines[1].text, "bar foo two") == 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[2].text, "foo three") == 0);

    /* M-g g goto-line and M-x goto-line */
    send_key_step(&eng, &ed, 'g', KM_MOD_ALT);
    send_key_step(&eng, &ed, 'g', 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    send_text_step(&eng, &ed, "4");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ(3u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(0u, ed.panes[0].cursor_col);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_mouse_focus_cursor_selection_scroll_and_divider(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    BredEditor ed = {0};
    SUMMA_TEST_ASSERT(bred_editor_init(&ed, &eng));

    BredBuffer* buf = bred_editor_active_buffer(&ed);
    char        big[4096];
    size_t      pos = 0;
    pos += (size_t)snprintf(
        big + pos, sizeof(big) - pos, "hello world test\nsecond beta word\n0123456789abcdef0123\nalpha omega line\n");
    for (int i = 4; i < 100; ++i) {
        int w = snprintf(big + pos, sizeof(big) - pos, "line %03d extra content\n", i);
        if (w <= 0 || pos + (size_t)w >= sizeof(big))
            break;
        pos += (size_t)w;
    }
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, big));

    /* Split side by side and render once so layout and gutter metrics populate */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "split-window-right"));
    SUMMA_TEST_ASSERT_EQ(2u, ed.pane_count);
    ed.active_pane = 0;
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_render(&ed, &eng);
    km_engine_end_step(&eng, false);

    /* 1. Click inside inactive pane 1 with non-zero scroll_line and scroll_col */
    ed.panes[1].scroll_line = 1;
    ed.panes[1].scroll_col  = 2;
    float p1_text_x         = ed.panes[1].rect.x + ed.panes[1].gutter_w + 8.0f;
    float click_x           = p1_text_x + 3.0f * 12.0f;
    float click_y           = ed.panes[1].rect.y + 4.0f + 1.0f * 18.0f + 6.0f;
    km_engine_inject_mouse(&eng, click_x, click_y, KM_MOUSE_LEFT, true);
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    km_engine_inject_mouse(&eng, click_x, click_y, KM_MOUSE_LEFT, false);
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);

    SUMMA_TEST_ASSERT_EQ(1u, ed.active_pane);
    SUMMA_TEST_ASSERT_EQ(2u, ed.panes[1].cursor_line);
    SUMMA_TEST_ASSERT_EQ(5u, ed.panes[1].cursor_col);
    SUMMA_TEST_ASSERT(!ed.panes[1].mark_active);

    /* 2. Double-click word ("beta" on line 1) & triple-click line in pane 0 */
    ed.panes[0].scroll_line = 0;
    ed.panes[0].scroll_col  = 0;
    float p0_text_x         = ed.panes[0].rect.x + ed.panes[0].gutter_w + 8.0f;
    float bx                = p0_text_x + 8.0f * 12.0f;
    float by                = ed.panes[0].rect.y + 4.0f + 1.0f * 18.0f + 6.0f;

    for (int c = 0; c < 2; ++c) {
        km_engine_inject_mouse(&eng, bx, by, KM_MOUSE_LEFT, true);
        km_engine_begin_step(&eng, 0.016f);
        bred_editor_update(&ed, &eng.input);
        km_engine_end_step(&eng, false);
        km_engine_inject_mouse(&eng, bx, by, KM_MOUSE_LEFT, false);
        km_engine_begin_step(&eng, 0.016f);
        bred_editor_update(&ed, &eng.input);
        km_engine_end_step(&eng, false);
    }
    SUMMA_TEST_ASSERT_EQ(0u, ed.active_pane);
    SUMMA_TEST_ASSERT(ed.panes[0].mark_active);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].mark_line);
    SUMMA_TEST_ASSERT_EQ(7u, ed.panes[0].mark_col);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(11u, ed.panes[0].cursor_col);

    /* Third click selects the entire line 1 */
    km_engine_inject_mouse(&eng, bx, by, KM_MOUSE_LEFT, true);
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    km_engine_inject_mouse(&eng, bx, by, KM_MOUSE_LEFT, false);
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(ed.panes[0].mark_active);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].mark_line);
    SUMMA_TEST_ASSERT_EQ(0u, ed.panes[0].mark_col);
    SUMMA_TEST_ASSERT_EQ(2u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(0u, ed.panes[0].cursor_col);

    /* 3. Click-and-drag region selection across characters on line 0 */
    float dx0 = p0_text_x + 1.0f * 12.0f;
    float dx1 = p0_text_x + 7.0f * 12.0f;
    float dy0 = ed.panes[0].rect.y + 4.0f + 5.0f;
    km_engine_inject_mouse(&eng, dx0, dy0, KM_MOUSE_LEFT, true);
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    /* Wait 30 ticks? Not needed; move away far enough (> 6 px) while held down */
    km_engine_inject_mouse(&eng, dx1, dy0, KM_MOUSE_LEFT, true);
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(ed.mouse_dragging_text);
    SUMMA_TEST_ASSERT(ed.panes[0].mark_active);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].mark_col);
    SUMMA_TEST_ASSERT_EQ(7u, ed.panes[0].cursor_col);
    km_engine_inject_mouse(&eng, dx1, dy0, KM_MOUSE_LEFT, false);
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(!ed.mouse_dragging_text);

    /* 4. Wheel scroll hovered inactive pane 1 without changing active_pane */
    ed.panes[1].scroll_line = 0;
    float hover_x           = ed.panes[1].rect.x + 120.0f;
    float hover_y           = 120.0f;
    km_engine_inject_mouse(&eng, hover_x, hover_y, KM_MOUSE_LEFT, false);
    eng.input.scroll_y = -2.0f;
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT_EQ(0u, ed.active_pane);
    SUMMA_TEST_ASSERT_EQ(6u, ed.panes[1].scroll_line);

    /* Wheel scroll past bottom clamps at max_scroll */
    eng.input.scroll_y = -1000.0f;
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    size_t max_scroll = buf->line_count - ed.panes[1].visible_lines;
    SUMMA_TEST_ASSERT_EQ(max_scroll, ed.panes[1].scroll_line);

    /* 5. Split divider drag resize */
    km_engine_inject_mouse(&eng, 450.0f, 200.0f, KM_MOUSE_LEFT, true);
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(ed.mouse_drag_divider != nullptr);

    km_engine_inject_mouse(&eng, 630.0f, 200.0f, KM_MOUSE_LEFT, true);
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(ed.split_root->ratio > 0.68f && ed.split_root->ratio < 0.72f);
    SUMMA_TEST_ASSERT(ed.panes[0].rect.w > 620.0f && ed.panes[0].rect.w < 640.0f);

    km_engine_inject_mouse(&eng, 630.0f, 200.0f, KM_MOUSE_LEFT, false);
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(ed.mouse_drag_divider == nullptr);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void drag_step(KmEngine* eng, BredEditor* ed, float x, float y, bool down) {
    km_engine_inject_mouse(eng, x, y, KM_MOUSE_LEFT, down);
    km_engine_begin_step(eng, 0.016f);
    bred_editor_update(ed, &eng->input);
    km_engine_end_step(eng, false);
}

/* Background work (an agent streaming into a side window) must not cancel or undo a divider drag. */
static void test_side_divider_drag_survives_background_work(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    BredEditor ed = {0};
    SUMMA_TEST_ASSERT(bred_editor_init(&ed, &eng));

    const size_t agent = bred_editor_find_or_create_buffer(&ed, "*agent*");
    SUMMA_TEST_ASSERT(bred_editor_display_side_buffer(&ed, agent, BRED_SIDE_RIGHT, 2) != 0);
    BredSplitNode* dock = bred_split_dock_node(ed.split_root, BRED_SIDE_RIGHT);
    SUMMA_TEST_ASSERT(dock != nullptr);
    const float r0 = dock->ratio;
    SUMMA_TEST_ASSERT(r0 > 0.87f);
    const float y = dock->rect.y + dock->rect.h * 0.5f;
    const float x = dock->rect.x + dock->rect.w * r0;

    /* A narrow side window can be dragged a little without snapping to the ordinary-window limit. */
    drag_step(&eng, &ed, x, y, true);
    SUMMA_TEST_ASSERT(ed.mouse_drag_divider == dock);
    drag_step(&eng, &ed, x - 9.0f, y, true);
    SUMMA_TEST_ASSERT(fabsf(dock->ratio - (r0 - 9.0f / dock->rect.w)) < 0.005f);

    /* The agent shows its buffer again and selects its window back and forth between frames. */
    const float dragged = dock->ratio;
    SUMMA_TEST_ASSERT(bred_editor_display_side_buffer(&ed, agent, BRED_SIDE_RIGHT, 2) != 0);
    SUMMA_TEST_ASSERT(fabsf(dock->ratio - dragged) < 0.0001f);
    const size_t from = ed.active_pane;
    SUMMA_TEST_ASSERT(bred_editor_select_window(&ed, ed.pane_count - 1u));
    SUMMA_TEST_ASSERT(bred_editor_select_window(&ed, from));

    /* Another side window opening mid-drag leaves the drag in hand. */
    const size_t log = bred_editor_find_or_create_buffer(&ed, "*log*");
    SUMMA_TEST_ASSERT(bred_editor_display_side_buffer(&ed, log, BRED_SIDE_BOTTOM, 4) != 0);
    SUMMA_TEST_ASSERT(ed.mouse_drag_divider == dock);

    drag_step(&eng, &ed, x - 300.0f, y, true);
    SUMMA_TEST_ASSERT(fabsf(dock->ratio - (x - 300.0f - dock->rect.x) / dock->rect.w) < 0.005f);
    drag_step(&eng, &ed, x - 300.0f, y, false);
    SUMMA_TEST_ASSERT(ed.mouse_drag_divider == nullptr);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_sexpr_scanner_edge_cases(void) {
    BredBuffer buf = {0};
    SUMMA_TEST_ASSERT(bred_buffer_init(&buf, "*sexpr*"));

    struct Case {
        const char* src;
        const char* expected;
    };
    static const struct Case CASES[] = {
        {"; ) comment in line\n(+ 1 2)", "(+ 1 2)"},
        {"(+ 1 ; ) inside\n 2)", "(+ 1 ; ) inside\n 2)"},
        {"#| outer ) #| nested ) |# |# (+ 3 4)", "(+ 3 4)"},
        {"(list #\\) 9)", "(list #\\) 9)"},
        {"(string-length \"foo\\\\\")", "(string-length \"foo\\\\\")"},
        {"'(1 2 3)", "'(1 2 3)"},
        {"`(a ,b ,@c)", "`(a ,b ,@c)"},
        {"#(1 2 3)", "#(1 2 3)"},
    };
    for (size_t i = 0; i < sizeof(CASES) / sizeof(CASES[0]); ++i) {
        SUMMA_TEST_ASSERT(bred_buffer_set_text(&buf, CASES[i].src));
        bred_buffer_move_eob(&buf);
        SCOPED_CSTR(got, bred_buffer_extract_sexpr_before_point(&buf)) {
            SUMMA_TEST_ASSERT(got != nullptr);
            SUMMA_TEST_ASSERT(strcmp(got, CASES[i].expected) == 0);
        }
    }

    SUMMA_TEST_ASSERT(bred_buffer_set_text(&buf, "(list \"unterminated"));
    bred_buffer_move_eob(&buf);
    SCOPED_CSTR(bad1, bred_buffer_extract_sexpr_before_point(&buf)) {
        SUMMA_TEST_ASSERT(bad1 == nullptr);
    }

    SUMMA_TEST_ASSERT(bred_buffer_set_text(&buf, "#| unclosed block"));
    bred_buffer_move_eob(&buf);
    SCOPED_CSTR(bad2, bred_buffer_extract_sexpr_before_point(&buf)) {
        SUMMA_TEST_ASSERT(bad2 == nullptr);
    }

    bred_buffer_free(&buf);
}

static void test_disk_scheme_runtime_typed_api_and_hooks(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));

    /* 1. Explicit invalid lisp_dir logs clear diagnostic to *messages* */
    BredEditor      bad_ed   = {0};
    BredInitOptions bad_opts = {.lisp_dir = "/nonexistent/bred/lisp"};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&bad_ed, &eng, &bad_opts));
    SCOPED_CSTR(mtxt, bred_buffer_to_string(&bad_ed.buffers[1], nullptr)) {
        SUMMA_TEST_ASSERT(strstr(mtxt, "Failed to locate Scheme runtime") != nullptr);
    }
    bred_editor_free(&bad_ed);

    /* 2. Custom user init file + -q no_init */
    char init_path[128];
    snprintf(init_path, sizeof(init_path), "/tmp/bred_user_init_%d.scm", (int)getpid());
    FILE* f = fopen(init_path, "wb");
    SUMMA_TEST_ASSERT(f != nullptr);
    if (f) {
        fprintf(f, "(define user-init-marker 777)\n(bred/bind-key! \"M-9\" \"describe-point\")\n");
        fclose(f);
    }

    BredEditor      q_ed   = {0};
    BredInitOptions q_opts = {.init_file = init_path, .no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&q_ed, &eng, &q_opts));
    SUMMA_TEST_ASSERT(q_ed.lisp_dir[0] != '\0');
    char qout[128] = {0};
    SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(&q_ed, "user-init-marker", qout, sizeof(qout)));
    bred_editor_free(&q_ed);

    BredEditor      ed   = {0};
    BredInitOptions opts = {.init_file = init_path, .no_init = false};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));
    SUMMA_TEST_ASSERT(ed.lisp_dir[0] != '\0');
    SUMMA_TEST_ASSERT(ed.load_path_count >= 1u);

    char out[256] = {0};
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "user-init-marker", out, sizeof(out)));
    SUMMA_TEST_ASSERT(strcmp(out, "777") == 0);
    send_key_step(&eng, &ed, '9', KM_MOD_ALT);
    SUMMA_TEST_ASSERT(strstr(ed.echo, "*scratch* [Scheme] L7/") != nullptr);

    /* reload-init reloads runtime + user init without clobbering existing scratch */
    BredBuffer* scratch = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(bred_buffer_insert_text(scratch, "\n; kept", 7, true));
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "reload-init"));
    SCOPED_CSTR(stxt, bred_buffer_to_string(scratch, nullptr)) {
        SUMMA_TEST_ASSERT(strstr(stxt, "; kept") != nullptr);
    }

    /* 3. Typed Scheme host primitives & >10 KB buffer-text (no 4 KB truncation) */
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "(+ (bred/line-count) (bred/point-line))", out, sizeof(out)));
    int64_t sum = strtoll(out, nullptr, 10);
    SUMMA_TEST_ASSERT(sum > 0);
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "(length (bred/buffer-list))", out, sizeof(out)));
    SUMMA_TEST_ASSERT(strtoll(out, nullptr, 10) >= 2);
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "(length (bred/load-path))", out, sizeof(out)));
    SUMMA_TEST_ASSERT(strtoll(out, nullptr, 10) >= 1);

    size_t big_sz = 10240u;
    char*  big    = malloc(big_sz + 1u);
    SUMMA_TEST_ASSERT(big != nullptr);
    if (big) {
        memset(big, 'a', big_sz);
        big[big_sz] = '\0';
        SUMMA_TEST_ASSERT(bred_buffer_set_text(scratch, big));
        free(big);
    }
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "(string-length (bred/buffer-text))", out, sizeof(out)));
    SUMMA_TEST_ASSERT(strcmp(out, "10240") == 0);
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "(string-length (km/host-call \"buffer-text\"))", out, sizeof(out)));
    SUMMA_TEST_ASSERT(strcmp(out, "10240") == 0);

    /* Region Scheme primitives & theme color customization */
    SUMMA_TEST_ASSERT(bred_buffer_set_text(scratch, "alpha beta gamma"));
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 6;
    ed.panes[0].mark_active = true;
    ed.panes[0].mark_line   = 0;
    ed.panes[0].mark_col    = 10;
    bred_editor_load_pane_cursor(&ed);
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "(bred/region-active?)", out, sizeof(out)));
    SUMMA_TEST_ASSERT(strcmp(out, "#t") == 0);
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "(bred/region-text)", out, sizeof(out)));
    SUMMA_TEST_ASSERT(strcmp(out, "\"beta\"") == 0);
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "(bred/region-bounds)", out, sizeof(out)));
    SUMMA_TEST_ASSERT_EQ_STR("(1 6 1 10)", out);
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "(bred/replace-region! \"OMEGA\")", out, sizeof(out)));
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "(bred/region-bounds)", out, sizeof(out)));
    SUMMA_TEST_ASSERT_EQ_STR("#f", out);
    SUMMA_TEST_ASSERT(strcmp(scratch->lines[0].text, "alpha OMEGA gamma") == 0);
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "(bred/set-theme-color! \"bg\" 12 34 56 255)", out, sizeof(out)));
    SUMMA_TEST_ASSERT_EQ(12u, ed.custom_dark.bg.r);
    SUMMA_TEST_ASSERT_EQ(56u, ed.custom_dark.bg.b);

    /* 4. Hooks: find-file-hook, mode-hook, after-save-hook */
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed,
                                            "(begin "
                                            "(define hk-find 0) (define hk-mode 0) (define hk-save 0) "
                                            "(bred/add-hook! \"find-file-hook\" \"(set! hk-find (+ hk-find 1))\") "
                                            "(bred/add-hook! \"mode-hook\" \"(set! hk-mode (+ hk-mode 1))\") "
                                            "(bred/add-hook! \"after-save-hook\" \"(set! hk-save (+ hk-save 1))\"))",
                                            out,
                                            sizeof(out)));
    char doc_path[128];
    snprintf(doc_path, sizeof(doc_path), "/tmp/bred_hook_test_%d.c", (int)getpid());
    SUMMA_TEST_ASSERT(bred_editor_open_file(&ed, doc_path) != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "scheme-mode"));
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "save-buffer"));
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "(list hk-find hk-mode hk-save)", out, sizeof(out)));
    SUMMA_TEST_ASSERT(strcmp(out, "(1 2 1)") == 0);
    remove(doc_path);
    remove(init_path);

    /* 5. Interactive *repl* buffer: multi-line wait + eval + prompt protection + M-p history */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "repl"));
    BredBuffer* repl = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(strcmp(repl->name, "*repl*") == 0);
    SUMMA_TEST_ASSERT(repl->is_repl);

    /* Backspace on prompt does not erase bred> */
    send_key_step(&eng, &ed, KM_KEY_BACKSPACE, 0);
    SUMMA_TEST_ASSERT(strcmp(repl->lines[repl->repl_prompt_line].text, "bred> ") == 0);

    /* Unclosed expr inserts newline without evaluating */
    send_text_step(&eng, &ed, "(+ 1 ");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ(3u, repl->line_count);
    send_text_step(&eng, &ed, "2)");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SCOPED_CSTR(rtxt, bred_buffer_to_string(repl, nullptr)) {
        SUMMA_TEST_ASSERT(strstr(rtxt, "=> 3") != nullptr);
    }

    /* M-p recalls prior submission */
    send_key_step(&eng, &ed, 'p', KM_MOD_ALT);
    SUMMA_TEST_ASSERT(strstr(repl->lines[repl->repl_prompt_line].text, "(+ 1 ") != nullptr);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_scheme_defcmd_describe_bindings_and_ttf(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 640, 400, 1));
    BredEditor ed = {0};
    SUMMA_TEST_ASSERT(bred_editor_init(&ed, &eng));

    /* Define a command dynamically using defcmd macro & rebind key in Scheme */
    char out[128] = {0};
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(
        &ed,
        "(begin (defcmd \"hello-macro\" (bred/insert! \" ;; macro\") (bred/message! \"Hello Macro!\")) "
        "(bred/bind-key! \"C-x !\" \"hello-macro\"))",
        out,
        sizeof(out)));

    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(ed.prefix_cx);
    send_key_step(&eng, &ed, '!', KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT(!ed.prefix_cx);
    SUMMA_TEST_ASSERT(strcmp(ed.echo, "Hello Macro!") == 0);
    BredBuffer* scratch = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(strstr(scratch->lines[scratch->cursor_line].text, ";; macro") != nullptr);

    /* describe-bindings opens *help* containing C-x ! -> hello-macro */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "describe-bindings"));
    BredBuffer* help = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(strcmp(help->name, "*help*") == 0);
    SCOPED_CSTR(htxt, bred_buffer_to_string(help, nullptr)) {
        SUMMA_TEST_ASSERT(strstr(htxt, "hello-macro") != nullptr);
        SUMMA_TEST_ASSERT(strstr(htxt, "C-x !") != nullptr);
    }

    /* Optional TrueType font loading and headless PNG render */
    SUMMA_TEST_ASSERT(bred_editor_load_font(&ed, &eng, "komodo/tests/data/test_mono.ttf", 18.0f));
    SUMMA_TEST_ASSERT(ed.font_id != 0);
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_render(&ed, &eng);
    km_engine_end_step(&eng, true);
    uint8_t* png     = nullptr;
    size_t   png_len = 0;
    SUMMA_TEST_ASSERT(km_png_encode(eng.fb.width, eng.fb.height, eng.fb.pixels, &png, &png_len));
    SUMMA_TEST_ASSERT(png_len > 1024u);
    free(png);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static bool eval_is(BredEditor* ed, const char* expr, const char* expected) {
    char       out[512] = {0};
    const bool ok       = bred_editor_eval_cstr(ed, expr, out, sizeof(out)) && strcmp(out, expected) == 0;
    if (!ok)
        fprintf(stderr, "eval_is: %s\n  expected %s\n  got      %s\n", expr, expected, out);
    return ok;
}

static void test_scheme_procedure_commands(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 640, 400, 1));
    BredEditor      ed   = {0};
    BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));

    /* A closure keeps its lexical environment, which nothing but the registry references, across a GC. */
    SUMMA_TEST_ASSERT(eval_is(&ed,
                              "(let ((n 40) (self #f)) (set! self (lambda () (set! n (+ n 1)) self"
                              " (bred/message! (number->string n))))"
                              " (bred/define-command! \"counter\" self \"Count things up\" \"My Tools\" #t))",
                              "#t"));
    summa_scheme_collect_cycles();
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "counter"));
    SUMMA_TEST_ASSERT_EQ_STR("41", ed.echo);
    summa_scheme_collect_cycles();
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "counter"));
    SUMMA_TEST_ASSERT_EQ_STR("42", ed.echo);

    /* Help treats it like any C command. */
    SCOPED_CSTR(menu, bred_help_build_menu(ed.cmds, ed.cmd_count, ed.binds, ed.bind_count)) {
        SUMMA_TEST_ASSERT(strstr(menu, "## My Tools\n  counter") != nullptr);
        SUMMA_TEST_ASSERT(strstr(menu, "Count things up") != nullptr);
    }
    const BredCommand* counter = bred_cmd_find(ed.cmds, ed.cmd_count, "counter");
    SCOPED_CSTR(desc, bred_help_build_command(counter, ed.binds, ed.bind_count)) {
        SUMMA_TEST_ASSERT(strstr(desc, "Category : My Tools") != nullptr);
        SUMMA_TEST_ASSERT(strstr(desc, "Summary  : Count things up") != nullptr);
    }
    SCOPED_CSTR(apro, bred_help_build_apropos("things up", ed.cmds, ed.cmd_count, ed.binds, ed.bind_count)) {
        SUMMA_TEST_ASSERT(strstr(apro, "counter") != nullptr);
    }

    /* More categories than help-menu used to hold. */
    SUMMA_TEST_ASSERT(eval_is(&ed,
                              "(do ((i 0 (+ i 1))) ((= i 40) #t)"
                              " (let ((s (number->string i)))"
                              "  (bred/define-command! (string-append \"cat-cmd-\" s) (lambda () i) \"\""
                              "   (string-append \"cat-\" s))))",
                              "#t"));
    SCOPED_CSTR(menu, bred_help_build_menu(ed.cmds, ed.cmd_count, ed.binds, ed.bind_count)) {
        SUMMA_TEST_ASSERT(strstr(menu, "## cat-39\n  cat-cmd-39") != nullptr);
    }

    /* Redefinition replaces in place, including over a legacy string and from inside the running command. */
    const size_t count = ed.cmd_count;
    SUMMA_TEST_ASSERT(
        eval_is(&ed,
                "(bred/define-command! \"counter\""
                " \"(begin (bred/define-command! \\\"counter\\\""
                " (lambda () (bred/define-command! \\\"counter\\\" (lambda () (bred/message! \\\"third\\\")))"
                " (bred/message! \\\"second\\\"))) (bred/message! \\\"first\\\"))\")",
                "#t"));
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "counter"));
    SUMMA_TEST_ASSERT_EQ_STR("first", ed.echo);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "counter"));
    SUMMA_TEST_ASSERT_EQ_STR("second", ed.echo);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "counter"));
    SUMMA_TEST_ASSERT_EQ_STR("third", ed.echo);
    SUMMA_TEST_ASSERT_EQ(count, ed.cmd_count);

    /* Errors land in the echo area and leave the command registered. */
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/define-command! \"boom\" (lambda () (error \"kaboom\")))", "#t"));
    for (int i = 0; i < 2; ++i) {
        ed.echo[0] = '\0';
        SUMMA_TEST_ASSERT(!bred_editor_exec_command(&ed, "boom"));
        SUMMA_TEST_ASSERT(strstr(ed.echo, "Command error: ") != nullptr);
        SUMMA_TEST_ASSERT(strstr(ed.echo, "kaboom") != nullptr);
    }
    char out[256] = {0};
    SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(&ed, "(bred/define-command! \"bad\" 42)", out, sizeof(out)));
    SUMMA_TEST_ASSERT(bred_cmd_find(ed.cmds, ed.cmd_count, "bad") == nullptr);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_scheme_procedure_hooks(void) {
    char init_path[128];
    snprintf(init_path, sizeof(init_path), "/tmp/bred_hook_init_%d.scm", (int)getpid());
    const char* init_src = "(define init-hits 0)\n"
                           "(bred/add-hook! \"mode-hook\" (lambda () (set! init-hits (+ init-hits 1))))\n";
    write_test_file(init_path, init_src, strlen(init_src));

    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 640, 400, 1));
    BredEditor      ed   = {0};
    BredInitOptions opts = {.init_file = init_path};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));

    /* eq? procedures register once; one hook failing reports and does not stop the others. */
    SUMMA_TEST_ASSERT(eval_is(&ed,
                              "(begin (define hits 0) (define (bump) (set! hits (+ hits 1)))"
                              " (bred/add-hook! \"mode-hook\" (lambda () (error \"hook-boom\")))"
                              " (bred/add-hook! \"mode-hook\" bump) (bred/add-hook! \"mode-hook\" bump)"
                              " (bred/add-hook! \"mode-hook\" (lambda () (bred/message! \"later\"))))",
                              "#t"));
    summa_scheme_collect_cycles();
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "scheme-mode"));
    SUMMA_TEST_ASSERT(strstr(ed.echo, "Hook error: ") != nullptr);
    SUMMA_TEST_ASSERT(strstr(ed.echo, "hook-boom") != nullptr);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "scheme-mode")); /* the same failure is reported once */
    SUMMA_TEST_ASSERT_EQ_STR("later", ed.echo);
    SUMMA_TEST_ASSERT(eval_is(&ed, "(list hits init-hits)", "(2 2)"));

    /* reload-init replaces init's own lambdas and keeps hooks added elsewhere. */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "reload-init"));
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "reload-init"));
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "scheme-mode"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(list hits init-hits)", "(3 1)"));

    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/remove-hook! \"mode-hook\" (lambda () 1))", "#f"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/remove-hook! \"mode-hook\" bump)", "#t"));
    /* A hook may clear its own list while it runs. */
    SUMMA_TEST_ASSERT(
        eval_is(&ed,
                "(begin (bred/add-hook! \"mode-hook\" (lambda () (bred/remove-hook! \"mode-hook\")))"
                " (bred/run-hooks! \"mode-hook\") (list (bred/run-hooks! \"mode-hook\") hits init-hits))",
                "(0 3 2)"));

    bred_editor_free(&ed);
    km_engine_free(&eng);
    remove(init_path);
}

/* A headless editor whose hooks and timers append to the Scheme list `seen`; the clock only moves when told to. */
typedef struct {
    KmEngine   eng;
    BredEditor ed;
} HookEnv;

static HookEnv* hook_env_make(void) {
    HookEnv* env = calloc(1, sizeof(*env));
    SUMMA_TEST_ASSERT(env != nullptr);
    SUMMA_TEST_ASSERT(km_engine_init(&env->eng, 640, 400, 1));
    const BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&env->ed, &env->eng, &opts));
    env->ed.test_clock_s = 1000.0;
    SUMMA_TEST_ASSERT(eval_is(&env->ed,
                              "(begin (define seen '())"
                              " (define (note . xs) (set! seen (cons xs seen)))"
                              " (define (noter tag) (lambda xs (apply note tag xs)))"
                              " (define (take-seen!) (let ((r (reverse seen))) (set! seen '()) r))"
                              " (define (boom . xs) (note 'boom) (error \"kaboom\")) #t)",
                              "#t"));
    return env;
}

static void hook_env_free(HookEnv* env) {
    bred_editor_free(&env->ed);
    km_engine_free(&env->eng);
    free(env);
}

typedef HookEnv* HookEnvPtr;
#define SCOPED_HOOK_ENV(var) SUMMA_TEST_SCOPED_VALUE(HookEnvPtr, var, hook_env_make(), hook_env_free)

static void hook_env_step(HookEnv* env, double seconds) {
    env->ed.test_clock_s += seconds;
    km_engine_begin_step(&env->eng, 0.016f);
    bred_editor_update(&env->ed, &env->eng.input);
    km_engine_end_step(&env->eng, false);
}

static bool seen_is(HookEnv* env, const char* expected) {
    return eval_is(&env->ed, "(take-seen!)", expected);
}

static bool messages_count_is(const BredEditor* ed, const char* needle, size_t expected) {
    size_t found = 0;
    for (size_t i = 0; i < ed->buffers[1].line_count; ++i)
        found += strncmp(ed->buffers[1].lines[i].text, needle, strlen(needle)) == 0 ? 1u : 0u;
    return found == expected;
}

static bool file_is(const char* path, const char* expected) {
    char  text[64] = {0};
    FILE* f        = fopen(path, "rb");
    if (!f)
        return false;
    const size_t n = fread(text, 1u, sizeof(text) - 1u, f);
    fclose(f);
    return n == strlen(expected) && strcmp(text, expected) == 0;
}

static void test_scheme_command_hooks(void) {
    SCOPED_HOOK_ENV(env) {
        BredEditor* ed = &env->ed;
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/define-command! \"probe\" (lambda () (note 'run) (bred/insert! \"x\")"
                                  "   (bred/exec-command! \"forward-char\")))"
                                  " (bred/add-hook! \"pre-command-hook\" (noter 'pre))"
                                  " (bred/add-hook! \"post-command-hook\" (noter 'post))"
                                  " (bred/add-hook! \"after-change-hook\" (lambda xs (note 'change)))"
                                  " (bred/bind-key! \"C-c z\" \"probe\"))",
                                  "#t"));
        /* Only the outermost command counts, and its edits are reported before post-command. */
        send_key_step(&env->eng, ed, 'c', KM_MOD_CTRL);
        SUMMA_TEST_ASSERT(seen_is(env, "()"));
        send_key_step(&env->eng, ed, 'z', 0);
        SUMMA_TEST_ASSERT(seen_is(env, "((pre \"probe\") (run) (change) (post \"probe\"))"));

        /* A command that fails still ends; one that does not exist never started. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/define-command! \"fails\" (lambda () (error \"no\")))", "#t"));
        SUMMA_TEST_ASSERT(!bred_editor_exec_command(ed, "fails"));
        SUMMA_TEST_ASSERT(!bred_editor_exec_command(ed, "no-such-command"));
        SUMMA_TEST_ASSERT(seen_is(env, "((pre \"fails\") (post \"fails\"))"));

        /* A hook may run commands, and may replace the command that is about to run. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(bred/add-hook! \"pre-command-hook\" (lambda (name)"
                                  "  (bred/exec-command! \"backward-char\")"
                                  "  (bred/define-command! \"fails\" (lambda () (note 'replaced)))))",
                                  "#t"));
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "fails"));
        SUMMA_TEST_ASSERT(seen_is(env, "((pre \"fails\") (replaced) (post \"fails\"))"));

        /* A keyboard macro is one command. */
        send_key_step(&env->eng, ed, 'x', KM_MOD_CTRL);
        send_key_step(&env->eng, ed, '(', KM_MOD_SHIFT);
        send_text_step(&env->eng, ed, "ab");
        send_key_step(&env->eng, ed, 'x', KM_MOD_CTRL);
        send_key_step(&env->eng, ed, ')', KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (take-seen!) #t)", "#t"));
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "kmacro-end-and-call-macro"));
        SUMMA_TEST_ASSERT(seen_is(env,
                                  "((pre \"kmacro-end-and-call-macro\") (change)"
                                  " (post \"kmacro-end-and-call-macro\"))"));
    }
}

static void test_scheme_after_change_hook(void) {
    SCOPED_HOOK_ENV(env) {
        BredEditor* ed = &env->ed;
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/switch-buffer! \"doc\") (bred/set-buffer-text! \"a\\nb\\nc\\nd\")"
                                  " (bred/add-hook! \"after-change-hook\" note))",
                                  "#t"));
        hook_env_step(env, 0.0);
        SUMMA_TEST_ASSERT(seen_is(env, "((\"doc\" 1 4 1))"));

        /* name, first line, last line, and what the last line was before. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (bred/set-point! 2 1) (bred/insert! \"1\\n2\\n3\") #t)", "#t"));
        hook_env_step(env, 0.0);
        SUMMA_TEST_ASSERT(seen_is(env, "((\"doc\" 2 4 2))"));
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "undo"));
        SUMMA_TEST_ASSERT(seen_is(env, "((\"doc\" 2 2 4))"));

        /* Edits in one step merge: line 4 grows to 4-5, then a line goes in at the top. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/set-point! 4 0) (bred/insert! \"x\\n\")"
                                  " (bred/set-point! 1 0) (bred/insert! \"y\\n\") #t)",
                                  "#t"));
        hook_env_step(env, 0.0);
        SUMMA_TEST_ASSERT(seen_is(env, "((\"doc\" 1 6 4))"));

        /* Typing reports too. Moving, a quiet step, and opening a file do not. */
        send_text_step(&env->eng, ed, "q");
        SUMMA_TEST_ASSERT(seen_is(env, "((\"doc\" 2 2 2))"));
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "next-line"));
        hook_env_step(env, 0.0);
        SUMMA_TEST_ASSERT(bred_editor_open_file(ed, "bred/lisp/EXTENDING.md") != BRED_INVALID_IDX);
        hook_env_step(env, 0.0);
        SUMMA_TEST_ASSERT(seen_is(env, "()"));

        /* The hook may edit and log without setting itself off again. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/switch-buffer! \"doc\") (bred/add-hook! \"after-change-hook\""
                                  "  (lambda xs (bred/insert! \"z\") (bred/message! \"changed\")"
                                  "   (bred/exec-command! \"open-line\"))) (bred/insert! \"k\") #t)",
                                  "#t"));
        for (int i = 0; i < 3; ++i)
            hook_env_step(env, 0.0);
        SUMMA_TEST_ASSERT(seen_is(env, "((\"doc\" 3 3 3))"));
    }
}

static void test_scheme_buffer_and_window_hooks(void) {
    char path[128];
    snprintf(path, sizeof(path), "/tmp/bred_hooks_363_%d.txt", (int)getpid());
    SCOPED_HOOK_ENV(env) {
        BredEditor* ed = &env->ed;
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (for-each (lambda (h) (bred/add-hook! (string-append h \"-hook\")"
                                  "  (noter (string->symbol h))))"
                                  " '(\"window-change\" \"buffer-switch\" \"kill-buffer\" \"find-file\""
                                  "   \"after-save\" \"before-save\")) #t)",
                                  "#t"));
        hook_env_step(env, 0.0);
        SUMMA_TEST_ASSERT(seen_is(env, "()"));

        /* find-file runs at once; the switch is noticed at the end of the step. */
        SUMMA_TEST_ASSERT(bred_editor_open_file(ed, path) != BRED_INVALID_IDX);
        hook_env_step(env, 0.0);
        char        expected[256];
        const char* name = strrchr(path, '/') + 1;
        snprintf(expected, sizeof(expected), "((find-file) (buffer-switch \"%s\") (window-change))", name);
        SUMMA_TEST_ASSERT(seen_is(env, expected));

        /* before-save can still change what is written. */
        SUMMA_TEST_ASSERT(
            eval_is(ed, "(bred/add-hook! \"before-save-hook\" (lambda (b) (bred/insert! \"late\")))", "#t"));
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "save-buffer"));
        snprintf(expected, sizeof(expected), "((before-save \"%s\") (after-save))", name);
        SUMMA_TEST_ASSERT(seen_is(env, expected));
        SUMMA_TEST_ASSERT(file_is(path, "late"));

        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "split-window-right"));
        SUMMA_TEST_ASSERT(seen_is(env, "((window-change))"));
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "other-window"));
        SUMMA_TEST_ASSERT(seen_is(env, "((window-change))"));

        /* kill-buffer runs while the buffer still exists. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/add-hook! \"kill-buffer-hook\""
                                  "  (lambda (b) (note (and (member b (bred/buffer-list)) #t))))"
                                  " (bred/kill-buffer!))",
                                  "#t"));
        hook_env_step(env, 0.0);
        snprintf(expected,
                 sizeof(expected),
                 "((kill-buffer \"%s\") (#t) (buffer-switch \"*messages*\") (window-change))",
                 name);
        SUMMA_TEST_ASSERT(seen_is(env, expected));

        /* A hook that kills or switches buffers cannot misdirect the kill or the save it interrupted. */
        SUMMA_TEST_ASSERT(
            eval_is(ed,
                    "(begin (bred/switch-buffer! \"victim\") (bred/create-buffer! \"other\")"
                    " (bred/remove-hook! \"kill-buffer-hook\") (bred/remove-hook! \"before-save-hook\")"
                    " (bred/add-hook! \"kill-buffer-hook\""
                    "   (lambda (b) (if (equal? b \"victim\") (bred/kill-buffer! \"*scratch*\"))))"
                    " (bred/kill-buffer! \"victim\")"
                    " (list (member \"victim\" (bred/buffer-list)) (member \"*scratch*\" (bred/buffer-list))"
                    "       (and (member \"other\" (bred/buffer-list)) #t)))",
                    "(#f #f #t)"));
        SUMMA_TEST_ASSERT(
            eval_is(ed,
                    "(begin (bred/switch-buffer! \"other\") (bred/set-buffer-text! \"mine\")"
                    " (bred/add-hook! \"before-save-hook\" (lambda (b) (bred/switch-buffer! \"elsewhere\"))) #t)",
                    "#t"));
        SUMMA_TEST_ASSERT(bred_editor_save_active_buffer(ed, path));
        SUMMA_TEST_ASSERT(file_is(path, "mine"));
    }
    remove(path);
}

static void test_scheme_exit_hook(void) {
    char path[128];
    snprintf(path, sizeof(path), "/tmp/bred_exit_363_%d.txt", (int)getpid());
    SCOPED_HOOK_ENV(env) {
        char expr[512];
        snprintf(expr,
                 sizeof(expr),
                 "(bred/add-hook! \"exit-hook\" (lambda () (bred/switch-buffer! \"last\") (bred/insert! \"bye\")"
                 " (bred/save-buffer! \"%s\")))",
                 path);
        SUMMA_TEST_ASSERT(eval_is(&env->ed, expr, "#t"));
        hook_env_step(env, 0.0);
        SUMMA_TEST_ASSERT(access(path, F_OK) != 0);
    }
    SUMMA_TEST_ASSERT(file_is(path, "bye"));
    remove(path);
}

static void test_scheme_buffer_local_hooks(void) {
    SCOPED_HOOK_ENV(env) {
        BredEditor* ed = &env->ed;
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/switch-buffer! \"b\") (bred/switch-buffer! \"a\")"
                                  " (bred/add-hook! \"after-change-hook\" note #t)"
                                  " (bred/add-hook! \"after-change-hook\" note #t)"
                                  " (bred/add-hook! \"mode-hook\" (noter 'local) #t)"
                                  " (bred/add-hook! \"mode-hook\" (noter 'global)) #t)",
                                  "#t"));
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "c-mode"));
        SUMMA_TEST_ASSERT(seen_is(env, "((local) (global))"));

        /* The hook follows its buffer, not the window, even when indices shift. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/insert! \"1\") (bred/switch-buffer! \"b\") (bred/insert! \"2\")"
                                  " (bred/kill-buffer! \"*scratch*\"))",
                                  "#t"));
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "c-mode"));
        SUMMA_TEST_ASSERT(seen_is(env, "((global) (\"a\" 1 1 1))"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (bred/switch-buffer! \"a\") (bred/insert! \"1\") #t)", "#t"));
        hook_env_step(env, 0.0);
        SUMMA_TEST_ASSERT(seen_is(env, "((\"a\" 1 1 1))"));

        /* Local and global entries are removed separately. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/remove-hook! \"after-change-hook\" note)", "#f"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/remove-hook! \"mode-hook\")", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/run-hooks! \"mode-hook\")", "1"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/remove-hook! \"after-change-hook\" note #t)", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/remove-hook! \"mode-hook\" #f #t)", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/run-hooks! \"mode-hook\")", "0"));

        /* Killing the buffer drops its hooks, after its own kill-buffer hook has run. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (take-seen!) (bred/add-hook! \"kill-buffer-hook\" note #t)"
                                  " (bred/kill-buffer! \"b\") (bred/kill-buffer! \"a\") (take-seen!))",
                                  "((\"a\"))"));
        SUMMA_TEST_ASSERT_EQ(0u, ed->hooks[BRED_HOOK_KILL_BUFFER].count);
    }
}

/* A mode callback borrows the selected window, which must not look like the user switching buffers. */
static void test_scheme_hooks_and_mode_callbacks(void) {
    SCOPED_HOOK_ENV(env) {
        BredEditor* ed = &env->ed;
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/define-mode! \"View\" #:on-enter (lambda () (note 'enter))"
                                  "   #:on-exit (lambda () (note 'exit)))"
                                  " (bred/add-hook! \"buffer-switch-hook\" (noter 'switch))"
                                  " (bred/add-hook! \"window-change-hook\" (noter 'window))"
                                  " (bred/add-hook! \"kill-buffer-hook\" (noter 'kill)) #t)",
                                  "#t"));
        hook_env_step(env, 0.0);
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (take-seen!) (bred/create-special-buffer! \"*view*\" \"View\" #:revert"
                                  "   (lambda () (bred/exec-command! \"next-line\") (note (bred/buffer-name)))))",
                                  "#t"));
        hook_env_step(env, 0.0);
        SUMMA_TEST_ASSERT(seen_is(env, "((enter) (\"*view*\"))"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/kill-buffer! \"*view*\")", "#t"));
        hook_env_step(env, 0.0);
        SUMMA_TEST_ASSERT(seen_is(env, "((kill \"*view*\") (exit))"));

        /* Leaving a mode may kill the buffer, and then no hook runs for it. */
        SUMMA_TEST_ASSERT(
            eval_is(ed,
                    "(begin (bred/define-mode! \"Gone\" #:on-exit (lambda () (bred/kill-buffer!)))"
                    " (bred/switch-buffer! \"g\") (bred/set-buffer-mode! \"Gone\")"
                    " (bred/add-hook! \"mode-hook\" (noter 'mode)) (take-seen!)"
                    " (bred/set-buffer-mode! \"C\") (list (member \"g\" (bred/buffer-list)) (take-seen!)))",
                    "(#f ((kill \"g\")))"));
    }
}

static void test_scheme_failing_hooks_are_removed(void) {
    SCOPED_HOOK_ENV(env) {
        BredEditor* ed = &env->ed;
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/add-hook! \"pre-command-hook\" boom)"
                                  " (bred/add-hook! \"pre-command-hook\" (lambda (name) (note 'fine))))",
                                  "#t"));
        /* Shown even though the command then writes to the echo area. */
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "c-mode"));
        SUMMA_TEST_ASSERT(strstr(ed->echo, "Hook error: ") != nullptr && strstr(ed->echo, "kaboom") != nullptr);
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "c-mode"));
        SUMMA_TEST_ASSERT_EQ_STR("Major mode: C", ed->echo);
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "c-mode"));
        SUMMA_TEST_ASSERT(strstr(ed->echo, "Hook removed after 3 failures: ") != nullptr);
        SUMMA_TEST_ASSERT(seen_is(env, "((boom) (fine) (boom) (fine) (boom) (fine))"));
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "c-mode"));
        SUMMA_TEST_ASSERT(seen_is(env, "((fine))"));
        SUMMA_TEST_ASSERT(messages_count_is(ed, "Hook error: ", 1u));
        SUMMA_TEST_ASSERT(messages_count_is(ed, "Hook removed ", 1u));

        /* Success in between starts the count again. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (define n 0) (bred/add-hook! \"mode-hook\" (lambda ()"
                                  "  (set! n (+ n 1)) (if (not (= 0 (modulo n 3))) (error \"flaky\")))))",
                                  "#t"));
        for (int i = 0; i < 9; ++i)
            SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "c-mode"));
        SUMMA_TEST_ASSERT(eval_is(ed, "n", "9"));

        /* Unknown names and wrong types raise. */
        char out[256] = {0};
        SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(ed, "(bred/add-hook! \"nope-hook\" note)", out, sizeof(out)));
        SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(ed, "(bred/add-hook! \"exit-hook\" 5)", out, sizeof(out)));
    }
}

static void test_scheme_timers(void) {
    SCOPED_HOOK_ENV(env) {
        BredEditor* ed = &env->ed;
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (define late (bred/run-at-time 5 #f (noter 'late)))"
                                  " (define early (bred/run-at-time 2.5 #f (noter 'early)))"
                                  " (define canceled (bred/run-at-time 3 #f (noter 'canceled)))"
                                  " (bred/cancel-timer! canceled))",
                                  "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/cancel-timer! canceled)", "#f"));
        hook_env_step(env, 2.0);
        SUMMA_TEST_ASSERT(seen_is(env, "()"));
        hook_env_step(env, 4.0); /* both are due: the earlier one goes first */
        SUMMA_TEST_ASSERT(seen_is(env, "((early) (late))"));
        hook_env_step(env, 100.0);
        SUMMA_TEST_ASSERT(seen_is(env, "()"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/cancel-timer! late)", "#f"));

        /* Repeating: a long stall gives one call, not a burst. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (define tick (bred/run-at-time 1 2 (noter 'tick))) #t)", "#t"));
        hook_env_step(env, 1.0);
        hook_env_step(env, 1.0);
        SUMMA_TEST_ASSERT(seen_is(env, "((tick))"));
        hook_env_step(env, 1.0);
        hook_env_step(env, 50.0);
        SUMMA_TEST_ASSERT(seen_is(env, "((tick) (tick))"));
        hook_env_step(env, 2.0);
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/cancel-timer! tick)", "#t"));
        hook_env_step(env, 10.0);
        SUMMA_TEST_ASSERT(seen_is(env, "((tick))"));

        /* A timer may cancel itself or another due timer; one it starts waits for the next update. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (define self (bred/run-at-time 1 1 (lambda () (note 'self)"
                                  "   (bred/cancel-timer! self) (bred/cancel-timer! other)"
                                  "   (bred/run-at-time 0 #f (noter 'next)))))"
                                  " (define other (bred/run-at-time 1.5 #f (noter 'other))) #t)",
                                  "#t"));
        hook_env_step(env, 2.0);
        SUMMA_TEST_ASSERT(seen_is(env, "((self))"));
        hook_env_step(env, 0.0);
        SUMMA_TEST_ASSERT(seen_is(env, "((next))"));

        /* Reported once, removed after three failures in a row. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (define bad (bred/run-at-time 1 1 boom)) #t)", "#t"));
        hook_env_step(env, 1.0);
        SUMMA_TEST_ASSERT(strstr(ed->echo, "Timer error: ") != nullptr && strstr(ed->echo, "kaboom") != nullptr);
        for (int i = 0; i < 5; ++i)
            hook_env_step(env, 1.0);
        SUMMA_TEST_ASSERT(strstr(ed->echo, "Timer removed after 3 failures: ") != nullptr);
        SUMMA_TEST_ASSERT(seen_is(env, "((boom) (boom) (boom))"));
        SUMMA_TEST_ASSERT(messages_count_is(ed, "Timer error: ", 1u));
        SUMMA_TEST_ASSERT(ed->timers == nullptr);

        static const char* const BAD[] = {
            "(bred/run-at-time -1 #f note)",
            "(bred/run-at-time 1 0 note)",
            "(bred/run-at-time 1 #t note)",
            "(bred/run-at-time \"1\" #f note)",
            "(bred/run-at-time 1 #f 5)",
            "(bred/run-with-idle-timer 1 #f)",
            "(bred/cancel-timer! 'x)",
        };
        for (size_t i = 0; i < sizeof(BAD) / sizeof(BAD[0]); ++i) {
            char out[256] = {0};
            SUMMA_TEST_ASSERT_MSG(!bred_editor_eval_cstr(ed, BAD[i], out, sizeof(out)), BAD[i]);
        }
    }
}

static void test_scheme_idle_timers(void) {
    SCOPED_HOOK_ENV(env) {
        BredEditor* ed = &env->ed;
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/run-with-idle-timer 2 #f (noter 'once))"
                                  " (define idle (bred/run-with-idle-timer 3 #t (noter 'idle))) #t)",
                                  "#t"));
        env->ed.test_clock_s += 1.5;
        send_text_step(&env->eng, ed, "x"); /* input starts the wait again */
        hook_env_step(env, 1.5);
        SUMMA_TEST_ASSERT(seen_is(env, "()"));
        hook_env_step(env, 5.0);
        SUMMA_TEST_ASSERT(seen_is(env, "((once) (idle))"));
        hook_env_step(env, 50.0); /* still the same idle period */
        SUMMA_TEST_ASSERT(seen_is(env, "()"));
        send_key_step(&env->eng, ed, KM_KEY_LEFT, 0);
        hook_env_step(env, 3.0);
        SUMMA_TEST_ASSERT(seen_is(env, "((idle))"));
        send_text_step(&env->eng, ed, "y");
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/cancel-timer! idle)", "#t"));
        hook_env_step(env, 10.0);
        SUMMA_TEST_ASSERT(seen_is(env, "()"));
    }
}

static void test_reload_init_replaces_timers_and_hooks(void) {
    char init_path[128];
    snprintf(init_path, sizeof(init_path), "/tmp/bred_timer_init_%d.scm", (int)getpid());
    const char* init_src = "(define ticks 0)\n(bred/run-at-time 1 1 (lambda () (set! ticks (+ ticks 1))))\n";
    write_test_file(init_path, init_src, strlen(init_src));
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 640, 400, 1));
    BredEditor            ed   = {0};
    const BredInitOptions opts = {.init_file = init_path};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "reload-init"));
    ed.test_clock_s = 1e9;
    bred_editor_update(&ed, &eng.input);
    SUMMA_TEST_ASSERT(eval_is(&ed, "ticks", "1"));
    bred_editor_free(&ed);
    km_engine_free(&eng);
    remove(init_path);
}

static void test_scheme_list_commands_and_eval_expression(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 640, 400, 1));
    BredEditor      ed   = {0};
    BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));

    SUMMA_TEST_ASSERT(eval_is(&ed,
                              "(begin (define (find-cmd name) (let loop ((cs (bred/list-commands)))"
                              "  (cond ((null? cs) #f) ((equal? (cdr (assq 'name (car cs))) name) (car cs))"
                              "        (else (loop (cdr cs))))))"
                              " (define (field name key) (cdr (assq key (find-cmd name)))) #t)",
                              "#t"));
    char total[32];
    snprintf(total, sizeof(total), "%zu", ed.cmd_count);
    SUMMA_TEST_ASSERT(eval_is(&ed, "(length (bred/list-commands))", total));
    snprintf(total, sizeof(total), "%zu", ed.bind_count);
    SUMMA_TEST_ASSERT(eval_is(&ed, "(length (bred/list-bindings))", total));
    for (size_t i = 0; i < ed.cmd_count; ++i)
        SUMMA_TEST_ASSERT(ed.cmds[i].doc[0] != '\0');

    SUMMA_TEST_ASSERT(eval_is(&ed,
                              "(find-cmd \"goto-line\")",
                              "((name . \"goto-line\") (doc . \"Jump cursor to 1-based line number\")"
                              " (category . \"Search\") (keys \"M-g g\") (prompts \"Line number\") (scheme . #t))"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(field \"forward-char\" 'keys)", "(\"C-f\" \"Right\")"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(field \"forward-char\" 'prompts)", "#f"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(field \"sort-lines\" 'keys)", "()"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(field \"sort-lines\" 'scheme)", "#t"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(field \"regex-occur\" 'prompts)", "#t"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(car (bred/list-bindings))", "((key . \"C-f\") (command . \"forward-char\"))"));

    /* M-: reads an expression and echoes its value, or the error. */
    send_key_step(&eng, &ed, ';', KM_MOD_ALT | KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_EVAL_EXPR, ed.mini_mode);
    send_text_step(&eng, &ed, "(* 6 7)");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);
    SUMMA_TEST_ASSERT_EQ_STR("=> 42", ed.echo);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "eval-expression"));
    send_text_step(&eng, &ed, "(car 5)");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(strstr(ed.echo, "Eval error: ") != nullptr);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_dired_and_fuzzy_project_find_file(void) {
    char root[128]       = {};
    char git_dir[160]    = {};
    char git_head[192]   = {};
    char cache_dir[160]  = {};
    char cache_file[192] = {};
    char bazel_dir[160]  = {};
    char bazel_file[192] = {};
    char src_dir[160]    = {};
    char docs_dir[160]   = {};
    char f_main[192]     = {};
    char f_util[192]     = {};
    char f_alpha[192]    = {};
    char f_guide[192]    = {};
    char f_top[192]      = {};
    char f_newdir[192]   = {};

    snprintf(root, sizeof(root), "/tmp/bred_proj_test_%ld", (long)getpid());
    snprintf(git_dir, sizeof(git_dir), "%s/.git", root);
    snprintf(git_head, sizeof(git_head), "%s/HEAD", git_dir);
    snprintf(cache_dir, sizeof(cache_dir), "%s/.cache", root);
    snprintf(cache_file, sizeof(cache_file), "%s/skip.txt", cache_dir);
    snprintf(bazel_dir, sizeof(bazel_dir), "%s/bazel-out", root);
    snprintf(bazel_file, sizeof(bazel_file), "%s/skip.txt", bazel_dir);
    snprintf(src_dir, sizeof(src_dir), "%s/src", root);
    snprintf(docs_dir, sizeof(docs_dir), "%s/docs", root);
    snprintf(f_main, sizeof(f_main), "%s/main.c", src_dir);
    snprintf(f_util, sizeof(f_util), "%s/util.c", src_dir);
    snprintf(f_alpha, sizeof(f_alpha), "%s/alpha_beta.c", src_dir);
    snprintf(f_guide, sizeof(f_guide), "%s/guide.md", docs_dir);
    snprintf(f_top, sizeof(f_top), "%s/top_file.txt", root);
    snprintf(f_newdir, sizeof(f_newdir), "%s/newdir", root);

    mkdir(root, 0755);
    mkdir(git_dir, 0755);
    mkdir(cache_dir, 0755);
    mkdir(bazel_dir, 0755);
    mkdir(src_dir, 0755);
    mkdir(docs_dir, 0755);
    write_test_file(git_head, "ref: refs/heads/main\n", 21u);
    write_test_file(cache_file, "ignored\n", 8u);
    write_test_file(bazel_file, "ignored\n", 8u);
    write_test_file(f_main, "int main(void) { return 0; }\n", 29u);
    write_test_file(f_util, "int util(void) { return 1; }\n", 29u);
    write_test_file(f_alpha, "int ab(void) { return 2; }\n", 27u);
    write_test_file(f_guide, "# Guide\n", 8u);
    write_test_file(f_top, "top\n", 4u);

    KmEngine eng = {};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    BredEditor ed = {};
    SUMMA_TEST_ASSERT(bred_editor_init(&ed, &eng));

    /* C-x d prompts for a directory */
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'd', 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    ed.mini_input[0] = '\0';
    ed.mini_cursor   = 0;
    send_text_step(&eng, &ed, root);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);

    BredBuffer* dired = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(in_mode(&ed, "Dired"));
    SUMMA_TEST_ASSERT(dired->read_only);
    SUMMA_TEST_ASSERT(strstr(dired->name, "*dired:") != nullptr);
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/project-transient-dir)", root));
    SCOPED_CSTR(dtxt, bred_buffer_to_string(dired, nullptr)) {
        SUMMA_TEST_ASSERT(strstr(dtxt, "[dir]") != nullptr);
        SUMMA_TEST_ASSERT(strstr(dtxt, "[file]") != nullptr);
        SUMMA_TEST_ASSERT(strstr(dtxt, "src/") != nullptr);
        SUMMA_TEST_ASSERT(strstr(dtxt, "top_file.txt") != nullptr);
        SUMMA_TEST_ASSERT(strstr(dtxt, "-rw-r--r--") != nullptr);
    }
    /* Directories come first, and point starts on the first entry */
    SUMMA_TEST_ASSERT(line_ending_with(&ed, "  docs/") < line_ending_with(&ed, "  top_file.txt"));
    SUMMA_TEST_ASSERT_EQ(2u, ed.panes[0].cursor_line);

    /* n/p move between entries; RET on src/ descends */
    const size_t src_line = line_ending_with(&ed, "  src/");
    SUMMA_TEST_ASSERT(src_line != BRED_INVALID_IDX);
    while (ed.panes[0].cursor_line < src_line) {
        send_key_step(&eng, &ed, 'n', 0);
    }
    SUMMA_TEST_ASSERT_EQ(src_line, ed.panes[0].cursor_line);
    send_key_step(&eng, &ed, 'p', 0);
    SUMMA_TEST_ASSERT_EQ(src_line - 1u, ed.panes[0].cursor_line);
    send_key_step(&eng, &ed, 'n', 0);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(in_mode(&ed, "Dired"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/buffer-local-ref 'dired-dir)", src_dir));

    /* RET on main.c opens it */
    move_point_to(&ed, line_ending_with(&ed, "  main.c"));
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->path, f_main) == 0);

    /* C-x d from main.c defaults to its directory, then ^ climbs to the parent */
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'd', 0);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/buffer-local-ref 'dired-dir)", src_dir));
    send_key_step(&eng, &ed, '6', KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT(in_mode(&ed, "Dired"));
    char want_root[160];
    snprintf(want_root, sizeof(want_root), "\"%s\"", root);
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/buffer-local-ref 'dired-dir)", want_root));

    /* find-file on a directory opens dired too */
    SUMMA_TEST_ASSERT(bred_editor_open_file(&ed, docs_dir) != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(in_mode(&ed, "Dired"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/buffer-local-ref 'dired-dir)", docs_dir));
    send_key_step(&eng, &ed, '6', KM_MOD_SHIFT);

    /* + creates a subdirectory and refreshes */
    send_key_step(&eng, &ed, '=', KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    send_text_step(&eng, &ed, "newdir");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    struct stat st = {};
    SUMMA_TEST_ASSERT(stat(f_newdir, &st) == 0 && S_ISDIR(st.st_mode));
    SUMMA_TEST_ASSERT(line_ending_with(&ed, "  newdir/") != BRED_INVALID_IDX);
    send_key_step(&eng, &ed, 'g', 0);
    SUMMA_TEST_ASSERT(in_mode(&ed, "Dired"));

    /* D deletes newdir: n keeps it, y removes it */
    move_point_to(&ed, line_ending_with(&ed, "  newdir/"));
    send_key_step(&eng, &ed, 'd', KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    send_key_step(&eng, &ed, 'n', 0);
    SUMMA_TEST_ASSERT(stat(f_newdir, &st) == 0);
    send_key_step(&eng, &ed, 'd', KM_MOD_SHIFT);
    send_key_step(&eng, &ed, 'y', 0);
    SUMMA_TEST_ASSERT(stat(f_newdir, &st) != 0);
    SUMMA_TEST_ASSERT_EQ(BRED_INVALID_IDX, line_ending_with(&ed, "  newdir/"));

    /* Delete top_file.txt via D + y */
    move_point_to(&ed, line_ending_with(&ed, "  top_file.txt"));
    send_key_step(&eng, &ed, 'd', KM_MOD_SHIFT);
    send_key_step(&eng, &ed, 'y', 0);
    SUMMA_TEST_ASSERT(stat(f_top, &st) != 0);

    /* D on the header line has nothing to delete */
    move_point_to(&ed, 0);
    ed.bell_triggered = false;
    send_key_step(&eng, &ed, 'd', KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT(ed.bell_triggered);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);

    /* q leaves the dired buffer */
    send_key_step(&eng, &ed, 'q', 0);
    SUMMA_TEST_ASSERT(!in_mode(&ed, "Dired"));

    /* Verify workspace walker skips .git, hidden dirs, and bazel-* */
    SCOPED_FILES(collected, root) {
        bool saw_main  = false;
        bool saw_alpha = false;
        bool saw_guide = false;
        for (size_t i = 0; i < collected.count; ++i) {
            SUMMA_TEST_ASSERT(strstr(collected.items[i], ".git") == nullptr);
            SUMMA_TEST_ASSERT(strstr(collected.items[i], ".cache") == nullptr);
            SUMMA_TEST_ASSERT(strstr(collected.items[i], "bazel-") == nullptr);
            if (strcmp(collected.items[i], "src/main.c") == 0)
                saw_main = true;
            if (strcmp(collected.items[i], "src/alpha_beta.c") == 0)
                saw_alpha = true;
            if (strcmp(collected.items[i], "docs/guide.md") == 0)
                saw_guide = true;
        }
        SUMMA_TEST_ASSERT(saw_main && saw_alpha && saw_guide);
    }

    /* C-x p f fuzzy project file finder */
    bred_editor_set_project_root(&ed, root);
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'p', 0);
    send_key_step(&eng, &ed, 'f', 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    SUMMA_TEST_ASSERT(bred_minibuffer_is_fuzzy(&ed));
    SUMMA_TEST_ASSERT(ed.mini_cand_count >= 4u);

    send_text_step(&eng, &ed, "ab");
    SUMMA_TEST_ASSERT(ed.mini_cand_count >= 1u);
    SUMMA_TEST_ASSERT(strcmp(ed.mini_candidates[0], "src/alpha_beta.c") == 0);

    /* Render fuzzy popup cleanly */
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_render(&ed, &eng);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(eng.draw.count > 10u);

    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->path, f_alpha) == 0);

    /* A name that matches no project file is refused */
    send_key_step(&eng, &ed, 'p', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(bred_minibuffer_is_fuzzy(&ed));
    send_text_step(&eng, &ed, "zzzz");
    SUMMA_TEST_ASSERT_EQ(0u, ed.mini_cand_count);
    ed.bell_triggered = false;
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(ed.bell_triggered);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->path, f_alpha) == 0);

    remove(f_main);
    remove(f_util);
    remove(f_alpha);
    remove(f_guide);
    remove(git_head);
    remove(cache_file);
    remove(bazel_file);
    rmdir(src_dir);
    rmdir(docs_dir);
    rmdir(git_dir);
    rmdir(cache_dir);
    rmdir(bazel_dir);
    rmdir(root);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_grep_compile_and_jump_to_error(void) {
    /* Diagnostic parser unit checks */
    char   df[BRED_PATH_CAP] = {};
    size_t dl                = 0;
    size_t dc                = 0;
    SUMMA_TEST_ASSERT(bred_parse_diagnostic_line("src/foo.c:12:5: error: boom", df, sizeof(df), &dl, &dc));
    SUMMA_TEST_ASSERT(strcmp(df, "src/foo.c") == 0);
    SUMMA_TEST_ASSERT_EQ(12u, dl);
    SUMMA_TEST_ASSERT_EQ(5u, dc);
    SUMMA_TEST_ASSERT(bred_parse_diagnostic_line("bar.c:7: warning: x", df, sizeof(df), &dl, &dc));
    SUMMA_TEST_ASSERT(strcmp(df, "bar.c") == 0);
    SUMMA_TEST_ASSERT_EQ(7u, dl);
    SUMMA_TEST_ASSERT_EQ(0u, dc);
    SUMMA_TEST_ASSERT(!bred_parse_diagnostic_line("12:34:56 timestamp", df, sizeof(df), &dl, &dc));
    SUMMA_TEST_ASSERT(!bred_parse_diagnostic_line("https://example.com:443:1", df, sizeof(df), &dl, &dc));

    char root[128]     = {};
    char git_dir[160]  = {};
    char git_file[192] = {};
    char bzl_dir[160]  = {};
    char bzl_file[192] = {};
    char sub_dir[160]  = {};
    char bin_file[192] = {};
    char alpha_c[192]  = {};
    char beta_c[192]   = {};

    snprintf(root, sizeof(root), "/tmp/bred_grep_test_%ld", (long)getpid());
    snprintf(git_dir, sizeof(git_dir), "%s/.git", root);
    snprintf(git_file, sizeof(git_file), "%s/ignored.txt", git_dir);
    snprintf(bzl_dir, sizeof(bzl_dir), "%s/bazel-bin", root);
    snprintf(bzl_file, sizeof(bzl_file), "%s/ignored.txt", bzl_dir);
    snprintf(sub_dir, sizeof(sub_dir), "%s/sub", root);
    snprintf(bin_file, sizeof(bin_file), "%s/bin.dat", root);
    snprintf(alpha_c, sizeof(alpha_c), "%s/alpha.c", sub_dir);
    snprintf(beta_c, sizeof(beta_c), "%s/beta.c", sub_dir);

    mkdir(root, 0755);
    mkdir(git_dir, 0755);
    mkdir(bzl_dir, 0755);
    mkdir(sub_dir, 0755);
    write_test_file(git_file, "TARGET_TOKEN in git\n", 20u);
    write_test_file(bzl_file, "TARGET_TOKEN in bazel\n", 22u);
    const char bin_bytes[] = {'T', 'A', 'R', 'G', 'E', 'T', '_', 'T', 'O', 'K', 'E', 'N', '\0', 'b', 'i', 'n'};
    write_test_file(bin_file, bin_bytes, sizeof(bin_bytes));
    write_test_file(alpha_c, "line1\nint TARGET_TOKEN = 1;\nline3\n", 34u);
    write_test_file(beta_c, "// another TARGET_TOKEN here\n", 29u);

    KmEngine eng = {};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    BredEditor ed = {};
    SUMMA_TEST_ASSERT(bred_editor_init(&ed, &eng));
    bred_editor_set_project_root(&ed, root);

    /* The Scheme parser agrees with the C one */
    SUMMA_TEST_ASSERT(scm_has(&ed,
                              "(equal? (bred/parse-location \"src/foo.c:12:5: error: boom\") "
                              "        '(\"src/foo.c\" 12 5 \" error: boom\"))",
                              "#t"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(cadr (bred/parse-location \"bar.c:7: warning: x\"))", "7"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(caddr (bred/parse-location \"bar.c:7: warning: x\"))", "0"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/parse-location \"12:34:56 timestamp\")", "#f"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/parse-location \"https://example.com:443:1\")", "#f"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/parse-location \"; a.c:1: header\")", "#f"));

    /* M-x grep */
    send_key_step(&eng, &ed, 'x', KM_MOD_ALT);
    send_text_step(&eng, &ed, "grep");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    send_text_step(&eng, &ed, "TARGET_TOKEN");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);

    BredBuffer* gbuf = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(strcmp(gbuf->name, "*grep*") == 0);
    SUMMA_TEST_ASSERT(in_mode(&ed, "Grep"));
    SUMMA_TEST_ASSERT(gbuf->read_only);
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/results-count \"*grep*\")", "2"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/messages 10)", "Grep: 2 match(es)"));
    SCOPED_CSTR(gtxt, bred_buffer_to_string(gbuf, nullptr)) {
        SUMMA_TEST_ASSERT(strstr(gtxt, "sub/alpha.c:2:") != nullptr);
        SUMMA_TEST_ASSERT(strstr(gtxt, "sub/beta.c:1:") != nullptr);
        SUMMA_TEST_ASSERT(strstr(gtxt, ".git") == nullptr);
        SUMMA_TEST_ASSERT(strstr(gtxt, "bazel-bin") == nullptr);
        SUMMA_TEST_ASSERT(strstr(gtxt, "bin.dat") == nullptr);
    }

    /* Point starts on the first match; RET jumps to it (sub/alpha.c line 2 -> 0-based line 1) */
    SUMMA_TEST_ASSERT_EQ(2u, ed.panes[0].cursor_line);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->path, alpha_c) == 0);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].cursor_line);

    /* C-x ` advances to second match (sub/beta.c line 1 -> 0-based line 0) */
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, '`', 0);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->path, beta_c) == 0);
    SUMMA_TEST_ASSERT_EQ(0u, ed.panes[0].cursor_line);

    /* Exhausted next-error sets bell and echoes "No more errors" */
    ed.bell_triggered = false;
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, '`', 0);
    SUMMA_TEST_ASSERT(ed.bell_triggered);
    SUMMA_TEST_ASSERT(strstr(ed.echo, "No more errors") != nullptr);

    /* M-x compile captures stdout + stderr and exit status */
    const char* compile_cmd =
        "printf 'sub/alpha.c:3:5: warning: test\\n'; printf 'sub/beta.c:1: note: second\\n' >&2; exit 2";
    send_key_step(&eng, &ed, 'x', KM_MOD_ALT);
    send_text_step(&eng, &ed, "compile");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    send_long_text_step(&eng, &ed, compile_cmd);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(wait_compile(&ed, 5000u));

    BredBuffer* cbuf = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(strcmp(cbuf->name, "*compilation*") == 0);
    SUMMA_TEST_ASSERT(in_mode(&ed, "Compilation"));
    SUMMA_TEST_ASSERT(cbuf->read_only);
    SUMMA_TEST_ASSERT_EQ(2, compile_status(&ed));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/messages 10)", "Compile exited 2 (2 diagnostic(s))"));
    SUMMA_TEST_ASSERT_EQ(2u, ed.error_loc_count);
    SCOPED_CSTR(ctxt, bred_buffer_to_string(cbuf, nullptr)) {
        SUMMA_TEST_ASSERT(strstr(ctxt, "sub/alpha.c:3:5: warning: test") != nullptr);
        SUMMA_TEST_ASSERT(strstr(ctxt, "sub/beta.c:1: note: second") != nullptr);
        SUMMA_TEST_ASSERT(strstr(ctxt, "exit code 2") != nullptr);
    }

    /* RET on first diagnostic jumps to sub/alpha.c line 3 col 5 (0-based 2, 4) */
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->path, alpha_c) == 0);
    SUMMA_TEST_ASSERT_EQ(2u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(4u, ed.panes[0].cursor_col);

    /* C-x ` jumps to sub/beta.c line 1 */
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, '`', 0);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->path, beta_c) == 0);
    SUMMA_TEST_ASSERT_EQ(0u, ed.panes[0].cursor_line);

    /* Re-opening M-x compile remembers last command */
    send_key_step(&eng, &ed, 'x', KM_MOD_ALT);
    send_text_step(&eng, &ed, "compile");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    SUMMA_TEST_ASSERT(strcmp(ed.mini_input, compile_cmd) == 0);
    send_key_step(&eng, &ed, 'g', KM_MOD_CTRL);

    remove(alpha_c);
    remove(beta_c);
    remove(git_file);
    remove(bzl_file);
    remove(bin_file);
    rmdir(sub_dir);
    rmdir(git_dir);
    rmdir(bzl_dir);
    rmdir(root);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

/* next-error and previous-error step through whichever of grep, compile, and occur listed locations last. */
static void test_next_error_steps_the_latest_results(void) {
    char root[128]   = {};
    char file_a[160] = {};
    char file_b[160] = {};
    snprintf(root, sizeof(root), "/tmp/bred_nexterr_%ld", (long)getpid());
    snprintf(file_a, sizeof(file_a), "%s/a.txt", root);
    snprintf(file_b, sizeof(file_b), "%s/b.txt", root);
    mkdir(root, 0755);
    write_test_file(file_a, "zero\nneedle one\ntwo\n", 20u);
    write_test_file(file_b, "needle b\n", 9u);

    KmEngine eng = {};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    BredEditor      ed   = {};
    BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));
    bred_editor_set_project_root(&ed, root);

    /* Nothing listed yet */
    ed.bell_triggered = false;
    SUMMA_TEST_ASSERT(!bred_editor_exec_command(&ed, "next-error"));
    SUMMA_TEST_ASSERT(ed.bell_triggered);

    /* grep, through declared prompts: next-error visits the first match, then the second */
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/exec-command! \"grep\" '(\"needle\"))", "#t"));
    SUMMA_TEST_ASSERT(in_mode(&ed, "Grep"));
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, '`', 0);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->path, file_a) == 0);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "next-error"));
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->path, file_b) == 0);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "previous-error"));
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->path, file_a) == 0);
    ed.bell_triggered = false;
    SUMMA_TEST_ASSERT(!bred_editor_exec_command(&ed, "previous-error"));
    SUMMA_TEST_ASSERT(ed.bell_triggered);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->path, file_a) == 0);

    /* A compile takes over */
    SUMMA_TEST_ASSERT(
        scm_has(&ed, "(bred/compile! \"printf 'b.txt:1:3: error: x\\\\na.txt:3: warning: y\\\\n'\")", "#t"));
    SUMMA_TEST_ASSERT(wait_compile(&ed, 5000u));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/results-count \"*compilation*\")", "2"));
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "next-error"));
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->path, file_b) == 0);
    SUMMA_TEST_ASSERT_EQ(2u, ed.panes[0].cursor_col);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "next-error"));
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->path, file_a) == 0);
    SUMMA_TEST_ASSERT_EQ(2u, ed.panes[0].cursor_line);
    ed.bell_triggered = false;
    SUMMA_TEST_ASSERT(!bred_editor_exec_command(&ed, "next-error"));
    SUMMA_TEST_ASSERT(ed.bell_triggered);

    /* Then occur in a buffer without a file: locations name the buffer */
    const size_t notes = bred_editor_find_or_create_buffer(&ed, "notes");
    SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(&ed, notes));
    SUMMA_TEST_ASSERT(bred_buffer_set_text(bred_editor_active_buffer(&ed), "x\nhit 1\ny\nhit 2\n"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/exec-command! \"occur\" '(\"hit\"))", "#t"));
    SUMMA_TEST_ASSERT(in_mode(&ed, "Occur"));
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "next-error"));
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->name, "notes") == 0);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "next-error"));
    SUMMA_TEST_ASSERT_EQ(3u, ed.panes[0].cursor_line);

    /* RET in *grep* again makes it the list that next-error steps through */
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/switch-buffer! \"*grep*\")", "#t"));
    move_point_to(&ed, 3);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->path, file_b) == 0);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "previous-error"));
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->path, file_a) == 0);

    /* Killing a results buffer forgets its locations */
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/kill-buffer! \"*grep*\")", "#t"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/results-count \"*grep*\")", "0"));
    ed.bell_triggered = false;
    SUMMA_TEST_ASSERT(!bred_editor_exec_command(&ed, "next-error"));
    SUMMA_TEST_ASSERT(ed.bell_triggered);

    bred_editor_free(&ed);
    km_engine_free(&eng);
    remove(file_a);
    remove(file_b);
    rmdir(root);
}

static void test_compile_recompile_history_async_and_scheme_api(void) {
    char root[128]    = {};
    char sub_dir[160] = {};
    char foo_c[192]   = {};
    char beta_c[192]  = {};

    snprintf(root, sizeof(root), "/tmp/bred_crecomp_%ld", (long)getpid());
    snprintf(sub_dir, sizeof(sub_dir), "%s/sub", root);
    snprintf(foo_c, sizeof(foo_c), "%s/foo.c", root);
    snprintf(beta_c, sizeof(beta_c), "%s/beta.c", sub_dir);

    mkdir(root, 0755);
    mkdir(sub_dir, 0755);
    write_test_file(foo_c, "int x = 1;\nint y = bad;\nint z = 3;\n", 35u);
    write_test_file(beta_c, "int b0 = 0;\nint b1 = oops;\n", 27u);

    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    BredEditor      ed   = {0};
    BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));
    bred_editor_set_project_root(&ed, root);

    /* 1. M-x recompile falls back to BRED_MINI_SCHEME when no command is set yet */
    send_key_step(&eng, &ed, 'x', KM_MOD_ALT);
    send_text_step(&eng, &ed, "recompile");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    send_key_step(&eng, &ed, 'g', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);

    /* 2. S-F7 and C-c C open BRED_MINI_SCHEME; run first command and jump to error */
    send_key_step(&eng, &ed, KM_KEY_F7, KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    send_key_step(&eng, &ed, 'g', KM_MOD_CTRL);

    const char* cmd1 = "printf 'foo.c:2:9: error: bad1\\n'; exit 1";
    send_key_step(&eng, &ed, 'c', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'c', KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    send_long_text_step(&eng, &ed, cmd1);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(wait_compile(&ed, 5000u));

    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->name, "*compilation*") == 0);
    SUMMA_TEST_ASSERT(in_mode(&ed, "Compilation"));
    SUMMA_TEST_ASSERT_EQ(1, compile_status(&ed));
    SUMMA_TEST_ASSERT_EQ(1u, ed.error_loc_count);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->path, foo_c) == 0);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(8u, ed.panes[0].cursor_col);

    /* 3. Recompile via M-x recompile, F7, and C-c c from another buffer without prompting */
    send_key_step(&eng, &ed, 'x', KM_MOD_ALT);
    send_text_step(&eng, &ed, "recompile");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);
    SUMMA_TEST_ASSERT(wait_compile(&ed, 5000u));
    SUMMA_TEST_ASSERT(in_mode(&ed, "Compilation"));
    SUMMA_TEST_ASSERT_EQ(1, compile_status(&ed));

    SUMMA_TEST_ASSERT(bred_editor_open_file(&ed, foo_c) != BRED_INVALID_IDX);
    send_key_step(&eng, &ed, KM_KEY_F7, 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);
    SUMMA_TEST_ASSERT(wait_compile(&ed, 5000u));
    SUMMA_TEST_ASSERT(in_mode(&ed, "Compilation"));

    size_t scratch_idx = bred_editor_find_buffer(&ed, "*scratch*");
    SUMMA_TEST_ASSERT(scratch_idx != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(&ed, scratch_idx));
    send_key_step(&eng, &ed, 'c', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'c', 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);
    SUMMA_TEST_ASSERT(wait_compile(&ed, 5000u));
    SUMMA_TEST_ASSERT(in_mode(&ed, "Compilation"));

    /* 4. History cycling (M-p / M-n) across two compile commands */
    const char* cmd2 = "echo SECOND_CMD_OK";
    send_key_step(&eng, &ed, KM_KEY_F7, KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    SUMMA_TEST_ASSERT(strcmp(ed.mini_input, cmd1) == 0);
    send_key_step(&eng, &ed, 'a', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'k', KM_MOD_CTRL);
    send_long_text_step(&eng, &ed, cmd2);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(wait_compile(&ed, 5000u));
    SUMMA_TEST_ASSERT_EQ(0, compile_status(&ed));

    send_key_step(&eng, &ed, KM_KEY_F7, KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    SUMMA_TEST_ASSERT(strcmp(ed.mini_input, cmd2) == 0);
    send_key_step(&eng, &ed, 'p', KM_MOD_ALT);
    SUMMA_TEST_ASSERT(strcmp(ed.mini_input, cmd1) == 0);
    send_key_step(&eng, &ed, 'n', KM_MOD_ALT);
    SUMMA_TEST_ASSERT(strcmp(ed.mini_input, cmd2) == 0);
    send_key_step(&eng, &ed, 'g', KM_MOD_CTRL);

    /* 5. C-u M-x compile overrides working directory */
    const char* sub_cmd = "printf 'beta.c:2:3: error: sub_err\\n'; pwd; exit 3";
    send_key_step(&eng, &ed, 'u', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'x', KM_MOD_ALT);
    send_text_step(&eng, &ed, "compile");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    send_key_step(&eng, &ed, 'a', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'k', KM_MOD_CTRL);
    send_long_text_step(&eng, &ed, sub_dir);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    send_key_step(&eng, &ed, 'a', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'k', KM_MOD_CTRL);
    send_long_text_step(&eng, &ed, sub_cmd);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(wait_compile(&ed, 5000u));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile-dir)", sub_dir));
    SUMMA_TEST_ASSERT_EQ(3, compile_status(&ed));
    SUMMA_TEST_ASSERT_EQ(1u, ed.error_loc_count);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->path, beta_c) == 0);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(2u, ed.panes[0].cursor_col);

    char scm_out_pre[64] = {};

    /* 6. compile_save_all auto-saves modified file-backed buffers */
    BredBuffer* fbuf = &ed.buffers[bred_editor_open_file(&ed, foo_c)];
    SUMMA_TEST_ASSERT(bred_buffer_insert_text(fbuf, "/* saved */ ", 12u, true));
    SUMMA_TEST_ASSERT(fbuf->dirty);
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/set-compile-save-all! #t)", "#t"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile! \"cat foo.c\")", "#t"));
    SUMMA_TEST_ASSERT(!fbuf->dirty);
    SUMMA_TEST_ASSERT(wait_compile(&ed, 5000u));
    SCOPED_CSTR(stxt, bred_buffer_to_string(bred_editor_active_buffer(&ed), nullptr)) {
        SUMMA_TEST_ASSERT(strstr(stxt, "/* saved */ ") != nullptr);
    }
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/set-compile-save-all! #f)", "#t"));

    /* 6b. compile_prompt_save asks confirmation before compiling */
    fbuf = &ed.buffers[bred_editor_open_file(&ed, foo_c)];
    SUMMA_TEST_ASSERT(bred_buffer_insert_text(fbuf, "/* prompted */ ", 15u, true));
    SUMMA_TEST_ASSERT(fbuf->dirty);
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/set-compile-ask-save! #t)", "#t"));
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "(bred/recompile!)", scm_out_pre, sizeof(scm_out_pre)));
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    send_key_step(&eng, &ed, 'y', 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);
    SUMMA_TEST_ASSERT(wait_compile(&ed, 5000u));
    SUMMA_TEST_ASSERT(!fbuf->dirty);
    SCOPED_CSTR(ptxt, bred_buffer_to_string(bred_editor_active_buffer(&ed), nullptr)) {
        SUMMA_TEST_ASSERT(strstr(ptxt, "/* prompted */ ") != nullptr);
    }
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/set-compile-ask-save! #f)", "#t"));

    /* 7. Scheme API */
    char scm_out[256] = {};
    char scm_expr[BRED_PATH_CAP + 96u];
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/set-compile-command! \"echo SET_OK\" \"\")", "#t"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile-command)", "echo SET_OK"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile-dir)", "\"\""));
    snprintf(scm_expr, sizeof(scm_expr), "(bred/set-compile-command! \"echo SCM_SET_OK\" \"%s\")", sub_dir);
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, scm_expr, scm_out, sizeof(scm_out)));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile-command)", "echo SCM_SET_OK"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile-dir)", sub_dir));

    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "(bred/recompile!)", scm_out, sizeof(scm_out)));
    SUMMA_TEST_ASSERT(wait_compile(&ed, 5000u));
    SCOPED_CSTR(rtxt, bred_buffer_to_string(bred_editor_active_buffer(&ed), nullptr)) {
        SUMMA_TEST_ASSERT(strstr(rtxt, "SCM_SET_OK") != nullptr);
        SUMMA_TEST_ASSERT(strstr(rtxt, "; Directory: ") != nullptr && strstr(rtxt, "/sub\n") != nullptr);
    }

    /* A task (record? #f) runs without becoming the compile command */
    SUMMA_TEST_ASSERT(
        bred_editor_eval_cstr(&ed, "(bred/compile! \"echo SCM_RUN_OK\" #f #f)", scm_out, sizeof(scm_out)));
    SUMMA_TEST_ASSERT(wait_compile(&ed, 5000u));
    SCOPED_CSTR(srtxt, bred_buffer_to_string(bred_editor_active_buffer(&ed), nullptr)) {
        SUMMA_TEST_ASSERT(strstr(srtxt, "SCM_RUN_OK") != nullptr);
        SUMMA_TEST_ASSERT(strstr(srtxt, "Compilation finished (exit code 0)") != nullptr);
    }
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile-command)", "echo SCM_SET_OK"));

    /* An empty command is refused */
    ed.bell_triggered = false;
    SUMMA_TEST_ASSERT(
        scm_has(&ed, "(begin (bred/compile! \"\") (cdr (assq 'echo (bred/messages 1))))", "Compile command is empty"));
    SUMMA_TEST_ASSERT(ed.bell_triggered);

    /* 8. Async streaming with incremental diagnostic parsing via bred_editor_tick */
    const char* stream_cmd = "printf 'foo.c:2:1: warning: first_line\\n'; sleep 0.15; "
                             "printf 'foo.c:3:1: error: second_line\\n'; exit 4";
    snprintf(scm_expr, sizeof(scm_expr), "(bred/compile! \"%s\")", stream_cmd);
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, scm_expr, scm_out, sizeof(scm_out)));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile-running?)", "#t"));

    bool saw_first_mid_flight = false;
    for (int i = 0; i < 100 && scm_has(&ed, "(bred/compile-running?)", "#t"); ++i) {
        bred_editor_tick(&ed);
        if (ed.error_loc_count == 1u && scm_has(&ed, "(bred/compile-running?)", "#t"))
            saw_first_mid_flight = true;
        struct timespec ts = {0, 10000000L};
        nanosleep(&ts, nullptr);
    }
    SUMMA_TEST_ASSERT(wait_compile(&ed, 5000u));
    SUMMA_TEST_ASSERT(saw_first_mid_flight);
    SUMMA_TEST_ASSERT_EQ(4, compile_status(&ed));
    SUMMA_TEST_ASSERT_EQ(2u, ed.error_loc_count);

    /* 9. Interrupt/kill running compile via C-c C-k */
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile! \"sleep 10\")", "#t"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile-running?)", "#t"));
    send_key_step(&eng, &ed, 'c', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'k', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile-running?)", "#f"));
    SCOPED_CSTR(ktxt, bred_buffer_to_string(bred_editor_active_buffer(&ed), nullptr)) {
        SUMMA_TEST_ASSERT(strstr(ktxt, "Compilation killed") != nullptr);
    }

    ed.bell_triggered = false;
    send_key_step(&eng, &ed, 'c', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'k', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(ed.bell_triggered);

    /* 10. Killing *compilation* stops its process; a new compile replaces a running one */
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile! \"sleep 10\")", "#t"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/kill-buffer! \"*compilation*\")", "#t"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile-running?)", "#f"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile! \"sleep 10\")", "#t"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile! \"echo REPLACED\")", "#t"));
    SUMMA_TEST_ASSERT(wait_compile(&ed, 5000u));
    SCOPED_CSTR(reptxt, bred_buffer_to_string(bred_editor_active_buffer(&ed), nullptr)) {
        SUMMA_TEST_ASSERT(strstr(reptxt, "REPLACED") != nullptr);
        SUMMA_TEST_ASSERT(strstr(reptxt, "sleep 10") == nullptr);
    }

    /* 11. bred_editor_free cleanly tears down an active compile process */
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile! \"sleep 10\")", "#t"));

    bred_editor_free(&ed);
    km_engine_free(&eng);

    remove(foo_c);
    remove(beta_c);
    rmdir(sub_dir);
    rmdir(root);
}

static void test_kmacro_and_rectangle_editing(void) {
    KmEngine eng = {};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    BredEditor ed = {};
    SUMMA_TEST_ASSERT(bred_editor_init(&ed, &eng));

    size_t bi = bred_editor_find_or_create_buffer(&ed, "macro.txt");
    SUMMA_TEST_ASSERT(bi != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(&ed, bi));
    BredBuffer* buf = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "1\n2\n3\n4\n5"));

    /* C-x ( start recording, C-x ) stop, C-x e replay, C-u 2 C-x e repeat */
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 0;
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, '9', KM_MOD_SHIFT); /* C-x ( */
    SUMMA_TEST_ASSERT(ed.kmacro_recording);

    /* Nested C-x ( fails cleanly */
    SUMMA_TEST_ASSERT(!bred_kmacro_start(&ed));
    SUMMA_TEST_ASSERT(ed.kmacro_recording);

    send_text_step(&eng, &ed, "; ");
    send_key_step(&eng, &ed, 'a', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'n', KM_MOD_CTRL);

    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, '0', KM_MOD_SHIFT); /* C-x ) */
    SUMMA_TEST_ASSERT(!ed.kmacro_recording);
    SUMMA_TEST_ASSERT(ed.kmacro_saved_len > 0u);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "; 1") == 0);

    /* Single replay via C-x e */
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'e', 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[1].text, "; 2") == 0);
    SUMMA_TEST_ASSERT_EQ(2u, ed.panes[0].cursor_line);

    /* Repeat 2 times via C-u 2 C-x e */
    send_key_step(&eng, &ed, 'u', KM_MOD_CTRL);
    send_key_step(&eng, &ed, '2', 0);
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'e', 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[2].text, "; 3") == 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[3].text, "; 4") == 0);
    SUMMA_TEST_ASSERT(!ed.kmacro_replaying);

    /* C-u 10 C-x e aborts cleanly on EOB bell without looping forever */
    send_key_step(&eng, &ed, 'u', KM_MOD_CTRL);
    send_key_step(&eng, &ed, '1', 0);
    send_key_step(&eng, &ed, '0', 0);
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'e', 0);
    SUMMA_TEST_ASSERT(!ed.kmacro_replaying);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[4].text, "; 5") == 0);
    SUMMA_TEST_ASSERT(strstr(ed.echo, "aborted") != nullptr);

    /* C-x e ends an active recording and replays once */
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "p\nq\nr"));
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 0;
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, '(', 0);
    send_text_step(&eng, &ed, "X");
    send_key_step(&eng, &ed, 'a', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'n', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'e', 0);
    SUMMA_TEST_ASSERT(!ed.kmacro_recording);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "Xp") == 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[1].text, "Xq") == 0);

    /* Guard against recursive replay */
    ed.kmacro_replaying = true;
    SUMMA_TEST_ASSERT(!bred_kmacro_end_and_call(&ed));
    SUMMA_TEST_ASSERT(!bred_kmacro_start(&ed));
    ed.kmacro_replaying = false;

    /* Rectangle kill (C-x r k) & undo & yank (C-x r y) */
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "01234567\nab\n01234\nABCDEFGH"));
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 5;
    send_key_step(&eng, &ed, ' ', KM_MOD_CTRL);
    ed.panes[0].cursor_line = 3;
    ed.panes[0].cursor_col  = 2;
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'r', 0);
    send_key_step(&eng, &ed, 'k', 0);

    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "01567") == 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[1].text, "ab") == 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[2].text, "01") == 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[3].text, "ABFGH") == 0);

    /* Single undo restores entire killed rectangle */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "undo"));
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "01234567") == 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[2].text, "01234") == 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[3].text, "ABCDEFGH") == 0);

    /* Yank rectangle at col 2 inserts, pads short lines, and extends buffer past EOF */
    size_t ybi = bred_editor_find_or_create_buffer(&ed, "yank_rect.txt");
    SUMMA_TEST_ASSERT(ybi != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(&ed, ybi));
    BredBuffer* ybuf = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(bred_buffer_set_text(ybuf, "abcd\nx\nyz"));
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 2;
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'r', 0);
    send_key_step(&eng, &ed, 'y', 0);
    SUMMA_TEST_ASSERT_EQ(4u, ybuf->line_count);
    SUMMA_TEST_ASSERT(strcmp(ybuf->lines[0].text, "ab234cd") == 0);
    SUMMA_TEST_ASSERT(strcmp(ybuf->lines[1].text, "x ") == 0);
    SUMMA_TEST_ASSERT(strcmp(ybuf->lines[2].text, "yz234") == 0);
    SUMMA_TEST_ASSERT(strcmp(ybuf->lines[3].text, "  CDE") == 0);

    /* string-rectangle (C-x r t) replaces column range and pads short lines */
    SUMMA_TEST_ASSERT(bred_buffer_set_text(ybuf, "alpha  end\nhi\nalphaXXend"));
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 7;
    send_key_step(&eng, &ed, ' ', KM_MOD_CTRL);
    ed.panes[0].cursor_line = 2;
    ed.panes[0].cursor_col  = 5;
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'r', 0);
    send_key_step(&eng, &ed, 't', 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    send_text_step(&eng, &ed, "--");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(strcmp(ybuf->lines[0].text, "alpha--end") == 0);
    SUMMA_TEST_ASSERT(strcmp(ybuf->lines[1].text, "hi   --") == 0);
    SUMMA_TEST_ASSERT(strcmp(ybuf->lines[2].text, "alpha--end") == 0);

    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "undo"));
    SUMMA_TEST_ASSERT(strcmp(ybuf->lines[0].text, "alpha  end") == 0);
    SUMMA_TEST_ASSERT(strcmp(ybuf->lines[1].text, "hi") == 0);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_r7rs_sld_library_paths_and_bred_helpers(void) {
    char tmp_home[128]  = {};
    char dot_bred[160]  = {};
    char lib_dir[192]   = {};
    char pkg_dir[224]   = {};
    char greet_sld[256] = {};

    snprintf(tmp_home, sizeof(tmp_home), "/tmp/bred_sld_home_%ld", (long)getpid());
    snprintf(dot_bred, sizeof(dot_bred), "%s/.bred", tmp_home);
    snprintf(lib_dir, sizeof(lib_dir), "%s/lib", dot_bred);
    snprintf(pkg_dir, sizeof(pkg_dir), "%s/userpkg", lib_dir);
    snprintf(greet_sld, sizeof(greet_sld), "%s/greet.sld", pkg_dir);

    mkdir(tmp_home, 0755);
    mkdir(dot_bred, 0755);
    mkdir(lib_dir, 0755);
    mkdir(pkg_dir, 0755);
    const char* sld_src = "(define-library (userpkg greet)\n"
                          "  (export greet)\n"
                          "  (import (scheme base))\n"
                          "  (begin\n"
                          "    (define (greet name) (string-append \"Hello, \" name \"!\"))))\n";
    write_test_file(greet_sld, sld_src, strlen(sld_src));

    const char* old_home_env                = getenv("HOME");
    char        old_home_buf[BRED_PATH_CAP] = {};
    bool        had_old_home                = (old_home_env && *old_home_env);
    if (had_old_home)
        snprintf(old_home_buf, sizeof(old_home_buf), "%.511s", old_home_env);
    setenv("HOME", tmp_home, 1);

    KmEngine eng = {};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    BredEditor      ed   = {};
    BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));

    char out[256] = {};
    /* Import built-in (bred helpers) from bred/lisp/bred/helpers.sld */
    SUMMA_TEST_ASSERT(
        bred_editor_eval_cstr(&ed,
                              "(begin "
                              "(import (scheme base) (bred helpers)) "
                              "(define sld-hook-hit #f) "
                              "(bred/on-hook! \"mode-hook\" \"(set! sld-hook-hit #t)\") "
                              "(bred/define-simple-command! \"sld-cmd\" \"(bred/status! \\\"from-sld\\\")\" \"SLD\") "
                              "(bred/bind-keys! '((\"C-x !\" . \"sld-cmd\"))) "
                              "(bred/buffer-summary))",
                              out,
                              sizeof(out)));
    SUMMA_TEST_ASSERT(strstr(out, "*scratch*") != nullptr);

    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "c-mode"));
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "sld-hook-hit", out, sizeof(out)));
    SUMMA_TEST_ASSERT(strcmp(out, "#t") == 0);

    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, '!', KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT(strcmp(ed.echo, "from-sld") == 0);

    /* Import user R7RS module from $HOME/.bred/lib/userpkg/greet.sld */
    SUMMA_TEST_ASSERT(
        bred_editor_eval_cstr(&ed, "(begin (import (userpkg greet)) (greet \"Bred\"))", out, sizeof(out)));
    SUMMA_TEST_ASSERT(strcmp(out, "\"Hello, Bred!\"") == 0);

    bred_editor_free(&ed);
    km_engine_free(&eng);

    if (had_old_home)
        setenv("HOME", old_home_buf, 1);
    else
        unsetenv("HOME");

    remove(greet_sld);
    rmdir(pkg_dir);
    rmdir(lib_dir);
    rmdir(dot_bred);
    rmdir(tmp_home);
}

static void test_xref_imenu_and_marker_stack(void) {
    char root[128]    = {};
    char git_dir[160] = {};
    char git_c[192]   = {};
    char bzl_dir[160] = {};
    char bzl_c[192]   = {};
    char src_dir[160] = {};
    char main_c[192]  = {};
    char util_h[192]  = {};
    char util_c[192]  = {};
    char lib_scm[192] = {};
    char mod_day[192] = {};
    char doc_md[192]  = {};

    snprintf(root, sizeof(root), "/tmp/bred_xref_test_%ld", (long)getpid());
    snprintf(git_dir, sizeof(git_dir), "%s/.git", root);
    snprintf(git_c, sizeof(git_c), "%s/ignored.c", git_dir);
    snprintf(bzl_dir, sizeof(bzl_dir), "%s/bazel-out", root);
    snprintf(bzl_c, sizeof(bzl_c), "%s/gen.c", bzl_dir);
    snprintf(src_dir, sizeof(src_dir), "%s/src", root);
    snprintf(main_c, sizeof(main_c), "%s/main.c", src_dir);
    snprintf(util_h, sizeof(util_h), "%s/util.h", src_dir);
    snprintf(util_c, sizeof(util_c), "%s/util.c", src_dir);
    snprintf(lib_scm, sizeof(lib_scm), "%s/helpers.scm", src_dir);
    snprintf(mod_day, sizeof(mod_day), "%s/mod.day", src_dir);
    snprintf(doc_md, sizeof(doc_md), "%s/notes.md", root);

    mkdir(root, 0755);
    mkdir(git_dir, 0755);
    mkdir(bzl_dir, 0755);
    mkdir(src_dir, 0755);

    const char* main_src   = "#include \"util.h\"\n"
                             "int call_site(void) {\n"
                             "    return compute_sum(1, 2) + shared_helper();\n"
                             "}\n";
    const char* util_h_src = "#ifndef UTIL_H\n"
                             "#define UTIL_H\n"
                             "#define UTIL_MAGIC 42\n"
                             "struct Widget {\n"
                             "    int id;\n"
                             "};\n"
                             "enum Color {\n"
                             "    COL_RED = 0\n"
                             "};\n"
                             "typedef struct {\n"
                             "    int x;\n"
                             "} Point2D;\n"
                             "int compute_sum(int a, int b);\n"
                             "static inline int shared_helper(void) {\n"
                             "    return 1;\n"
                             "}\n"
                             "#endif\n";
    const char* util_c_src = "#include \"util.h\"\n"
                             "int compute_sum(\n"
                             "    int a,\n"
                             "    int b)\n"
                             "{\n"
                             "    return a + b;\n"
                             "}\n"
                             "int shared_helper(void) {\n"
                             "    return 2;\n"
                             "}\n";
    const char* scm_src    = "(define-library (demo math)\n"
                             "  (export cube)\n"
                             "  (begin\n"
                             "    (define (cube x) (* x x x))\n"
                             "    (define-syntax when-pos (syntax-rules () ((_ e b) (if (> e 0) b #f))))\n"
                             "    (defcmd \"say-hi\" (bred/message! \"hi\"))))\n";
    const char* day_src    = "? comment\n"
                             "type Vec2 is (x i32)\n"
                             "fun dot_prod(a i32) i32\n"
                             "  return a\n"
                             "end\n";
    const char* md_src     = "# Overview\n"
                             "```md\n"
                             "# Not A Heading\n"
                             "```\n"
                             "## Architecture Details ##\n";

    write_test_file(git_c, "int compute_sum(int a, int b) { return 0; }\n", 43u);
    write_test_file(bzl_c, "int compute_sum(int a, int b) { return 0; }\n", 43u);
    write_test_file(main_c, main_src, strlen(main_src));
    write_test_file(util_h, util_h_src, strlen(util_h_src));
    write_test_file(util_c, util_c_src, strlen(util_c_src));
    write_test_file(lib_scm, scm_src, strlen(scm_src));
    write_test_file(mod_day, day_src, strlen(day_src));
    write_test_file(doc_md, md_src, strlen(md_src));

    KmEngine eng = {};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    BredEditor      ed   = {};
    BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));
    bred_editor_set_project_root(&ed, root);

    /* Index C header, Scheme, Daybreak, Markdown directly */
    static const char* const SYMS = "(map (lambda (d) (list (vector-ref d 0) (vector-ref d 5) (vector-ref d 3)))"
                                    " (bred/index-symbols (bred/buffer-language) (bred/buffer-text) \"\" \"\"))";
    SUMMA_TEST_ASSERT(bred_editor_open_file(&ed, util_h) != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(eval_is(&ed,
                              SYMS,
                              "((\"UTIL_H\" \"macro\" 2) (\"UTIL_MAGIC\" \"macro\" 3) (\"Widget\" \"struct\" 4)"
                              " (\"Color\" \"enum\" 7) (\"Point2D\" \"typedef\" 12) (\"shared_helper\" \"fn\" 14))"));
    SUMMA_TEST_ASSERT(bred_editor_open_file(&ed, lib_scm) != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(eval_is(&ed,
                              SYMS,
                              "((\"(demo math)\" \"library\" 1) (\"cube\" \"define\" 4) (\"when-pos\" \"syntax\" 5)"
                              " (\"say-hi\" \"defcmd\" 6))"));
    SUMMA_TEST_ASSERT(bred_editor_open_file(&ed, mod_day) != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(eval_is(&ed, SYMS, "((\"Vec2\" \"type\" 2) (\"dot_prod\" \"fun\" 3))"));
    SUMMA_TEST_ASSERT(bred_editor_open_file(&ed, doc_md) != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(eval_is(&ed, SYMS, "((\"Overview\" \"heading\" 1) (\"Architecture Details\" \"heading\" 5))"));

    /* M-. single match jumps immediately and pushes marker; M-, returns */
    SUMMA_TEST_ASSERT(bred_editor_open_file(&ed, main_c) != BRED_INVALID_IDX);
    ed.panes[0].cursor_line = 2;
    ed.panes[0].cursor_col  = 14; /* inside compute_sum */
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, '.', KM_MOD_ALT);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->name, "util.c") == 0);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ_STR("compute_sum -> util.c:2", ed.echo);

    send_key_step(&eng, &ed, ',', KM_MOD_ALT);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->name, "main.c") == 0);
    SUMMA_TEST_ASSERT_EQ(2u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(14u, ed.panes[0].cursor_col);
    send_key_step(&eng, &ed, ',', KM_MOD_ALT);
    SUMMA_TEST_ASSERT_EQ_STR("Marker stack is empty", ed.echo);

    /* Verify M-< / M-> still work without colliding with M-, / M-. */
    send_key_step(&eng, &ed, '<', KM_MOD_ALT | KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT_EQ(0u, ed.panes[0].cursor_line);
    send_key_step(&eng, &ed, '>', KM_MOD_ALT | KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT_EQ(4u, ed.panes[0].cursor_line);

    /* M-. multiple matches opens selector popup and jumps on selection */
    ed.panes[0].cursor_line = 2;
    ed.panes[0].cursor_col  = 34; /* inside shared_helper */
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, '.', KM_MOD_ALT);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    SUMMA_TEST_ASSERT(bred_minibuffer_is_fuzzy(&ed));
    SUMMA_TEST_ASSERT(ed.mini_cand_count >= 2u);
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_render(&ed, &eng);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(eng.draw.count > 10u);

    send_text_step(&eng, &ed, "util.c");
    SUMMA_TEST_ASSERT(ed.mini_cand_count >= 1u);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->name, "util.c") == 0);
    SUMMA_TEST_ASSERT_EQ(7u, ed.panes[0].cursor_line);

    send_key_step(&eng, &ed, ',', KM_MOD_ALT);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->name, "main.c") == 0);

    /* C-c i (imenu) lists current buffer symbols, filters, and jumps */
    SUMMA_TEST_ASSERT(bred_editor_open_file(&ed, util_h) != BRED_INVALID_IDX);
    send_key_step(&eng, &ed, 'c', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'i', 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    SUMMA_TEST_ASSERT(ed.mini_cand_count >= 5u);
    send_text_step(&eng, &ed, "Point2D");
    SUMMA_TEST_ASSERT_EQ(1u, ed.mini_cand_count);
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_render(&ed, &eng);
    km_engine_end_step(&eng, false);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);
    SUMMA_TEST_ASSERT_EQ(11u, ed.panes[0].cursor_line);

    bred_editor_free(&ed);
    km_engine_free(&eng);

    remove(main_c);
    remove(util_h);
    remove(util_c);
    remove(lib_scm);
    remove(mod_day);
    remove(doc_md);
    remove(git_c);
    remove(bzl_c);
    rmdir(src_dir);
    rmdir(git_dir);
    rmdir(bzl_dir);
    rmdir(root);
}

static void test_inline_diagnostics_overlays_and_navigation(void) {
    char root[128]   = {};
    char file_a[160] = {};
    char file_b[160] = {};

    snprintf(root, sizeof(root), "/tmp/bred_diag_test_%ld", (long)getpid());
    snprintf(file_a, sizeof(file_a), "%s/a.c", root);
    snprintf(file_b, sizeof(file_b), "%s/b.c", root);
    mkdir(root, 0755);
    write_test_file(file_a, "int a0 = 0;\nint a1 = bad1;\nint a2 = 2;\nint a3 = warn3;\nint a4 = 4;\n", 66u);
    write_test_file(file_b, "int b0 = 0;\nint b1 = err_b;\n", 28u);

    KmEngine eng = {};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    BredEditor      ed   = {};
    BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));
    bred_editor_set_project_root(&ed, root);

    const char* cmd = "printf 'a.c:2:10: error: undeclared bad1\\n"
                      "a.c:4:10: warning: unused warn3\\n"
                      "b.c:2:10: error: undeclared err_b\\n'; exit 1";
    char        expr[512];
    snprintf(expr, sizeof(expr), "(bred/compile! \"%s\")", cmd);
    SUMMA_TEST_ASSERT(scm_has(&ed, expr, "#t"));
    SUMMA_TEST_ASSERT(wait_compile(&ed, 5000u));
    SUMMA_TEST_ASSERT_EQ(3u, ed.error_loc_count);

    SUMMA_TEST_ASSERT(bred_editor_open_file(&ed, file_a) != BRED_INVALID_IDX);
    BredBuffer* abuf = bred_editor_active_buffer(&ed);

    /* Diagnostic lookup matches normalized path and severity */
    const BredErrorLoc* d_line1 = bred_diagnostic_at_line(&ed, abuf, 1u);
    const BredErrorLoc* d_line3 = bred_diagnostic_at_line(&ed, abuf, 3u);
    SUMMA_TEST_ASSERT(d_line1 != nullptr && d_line1->severity == BRED_DIAG_ERROR);
    SUMMA_TEST_ASSERT(d_line3 != nullptr && d_line3->severity == BRED_DIAG_WARNING);
    SUMMA_TEST_ASSERT(bred_diagnostic_at_line(&ed, abuf, 0u) == nullptr);

    /* M-n / M-p cycle diagnostics inside a.c and echo diagnostic message */
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 0;
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, 'n', KM_MOD_ALT);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT(strstr(ed.echo, "undeclared bad1") != nullptr);

    send_key_step(&eng, &ed, 'n', KM_MOD_ALT);
    SUMMA_TEST_ASSERT_EQ(3u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT(strstr(ed.echo, "unused warn3") != nullptr);

    /* M-p moves back to line 2 (0-based 1) */
    send_key_step(&eng, &ed, 'p', KM_MOD_ALT);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT(strstr(ed.echo, "undeclared bad1") != nullptr);

    /* Moving point onto diagnostic line via C-n echoes diagnostic message */
    ed.panes[0].cursor_line = 2;
    ed.panes[0].cursor_col  = 0;
    bred_editor_load_pane_cursor(&ed);
    snprintf(ed.echo, sizeof(ed.echo), "clear");
    send_key_step(&eng, &ed, 'n', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(3u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT(strstr(ed.echo, "unused warn3") != nullptr);

    /* Headless render in dark, light, and soft-wrap modes with diagnostic overlays */
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_render(&ed, &eng);
    km_engine_end_step(&eng, true);
    uint8_t* png     = nullptr;
    size_t   png_len = 0;
    SUMMA_TEST_ASSERT(km_png_encode(eng.fb.width, eng.fb.height, eng.fb.pixels, &png, &png_len));
    SUMMA_TEST_ASSERT(png_len > 1024u);
    free(png);

    ed.dark_theme = false;
    ed.soft_wrap  = true;
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_render(&ed, &eng);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(eng.draw.count > 10u);

    /* Verify *repl* M-p / M-n history still works cleanly */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "repl"));
    send_text_step(&eng, &ed, "(+ 1 2)");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    send_key_step(&eng, &ed, 'p', KM_MOD_ALT);
    BredBuffer* rbuf = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(strstr(rbuf->lines[rbuf->line_count - 1u].text, "(+ 1 2)") != nullptr);

    bred_editor_free(&ed);
    km_engine_free(&eng);

    remove(file_a);
    remove(file_b);
    rmdir(root);
}

static void test_dabbrev_occur_registers_and_smart_tab(void) {
    KmEngine eng = {};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    BredEditor      ed   = {};
    BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));

    /* 1. M-/ dabbrev-expand across active and open buffers */
    size_t b2_idx = bred_editor_find_or_create_buffer(&ed, "other.c");
    SUMMA_TEST_ASSERT(b2_idx != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(bred_buffer_set_text(&ed.buffers[b2_idx], "foobar_external = 1;"));

    size_t b1_idx = bred_editor_find_or_create_buffer(&ed, "main.c");
    SUMMA_TEST_ASSERT(b1_idx != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(&ed, b1_idx));
    BredBuffer* buf = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "foobar_older foobar_near\nfoo\nfoobar_below"));

    ed.panes[0].cursor_line = 1;
    ed.panes[0].cursor_col  = 3; /* after "foo" */
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, '/', KM_MOD_ALT);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[1].text, "foobar_near") == 0);
    send_key_step(&eng, &ed, '/', KM_MOD_ALT);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[1].text, "foobar_older") == 0);
    send_key_step(&eng, &ed, '/', KM_MOD_ALT);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[1].text, "foobar_below") == 0);
    send_key_step(&eng, &ed, '/', KM_MOD_ALT);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[1].text, "foobar_external") == 0);

    /* 2. M-s o (occur) -> *occur* -> RET jumps to line, q closes */
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "line one\nalpha target\nline three\nbeta target"));
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 0;
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, 's', KM_MOD_ALT);
    send_key_step(&eng, &ed, 'o', 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    send_text_step(&eng, &ed, "target");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);

    BredBuffer* obuf = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(strcmp(obuf->name, "*occur*") == 0);
    SUMMA_TEST_ASSERT(in_mode(&ed, "Occur"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/messages 10)", "Occur: 2 match(es)"));
    SUMMA_TEST_ASSERT(obuf->read_only);
    SCOPED_CSTR(otxt, bred_buffer_to_string(obuf, nullptr)) {
        SUMMA_TEST_ASSERT(strstr(otxt, "main.c:2: alpha target") != nullptr);
        SUMMA_TEST_ASSERT(strstr(otxt, "main.c:4: beta target") != nullptr);
    }
    send_key_step(&eng, &ed, 'n', 0); /* step to second match */
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->name, "main.c") == 0);
    SUMMA_TEST_ASSERT_EQ(3u, ed.panes[0].cursor_line);

    /* 3. Registers: C-x r SPC / j (point) and C-x r s / i (text) */
    ed.panes[0].cursor_line = 1;
    ed.panes[0].cursor_col  = 6;
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'r', 0);
    send_key_step(&eng, &ed, ' ', 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    send_text_step(&eng, &ed, "a");
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);

    SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(&ed, b2_idx));
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'r', 0);
    send_key_step(&eng, &ed, 'j', 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    send_text_step(&eng, &ed, "a");
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->name, "main.c") == 0);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(6u, ed.panes[0].cursor_col);

    /* Copy region "alpha" (col 0..5 on line 1) into register 't' and insert elsewhere */
    ed.panes[0].cursor_line = 1;
    ed.panes[0].cursor_col  = 0;
    send_key_step(&eng, &ed, ' ', KM_MOD_CTRL);
    ed.panes[0].cursor_col = 5;
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'r', 0);
    send_key_step(&eng, &ed, 's', 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    send_text_step(&eng, &ed, "t");

    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 0;
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, 'x', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'r', 0);
    send_key_step(&eng, &ed, 'i', 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    send_text_step(&eng, &ed, "t");
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "alphaline one") == 0);

    /* 4. Smart TAB indentation in C and Scheme modes */
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "int f(void) {\nif (1) {\nreturn 0;\n}\n}"));
    ed.panes[0].cursor_line = 1;
    ed.panes[0].cursor_col  = 0;
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, KM_KEY_TAB, 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[1].text, "    if (1) {") == 0);
    ed.panes[0].cursor_line = 2;
    ed.panes[0].cursor_col  = 0;
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, KM_KEY_TAB, 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[2].text, "        return 0;") == 0);
    ed.panes[0].cursor_line = 3;
    ed.panes[0].cursor_col  = 0;
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, KM_KEY_TAB, 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[3].text, "    }") == 0);

    /* Scheme mode smart indent */
    size_t s_idx = bred_editor_find_or_create_buffer(&ed, "indent.scm");
    SUMMA_TEST_ASSERT(s_idx != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(&ed, s_idx));
    BredBuffer* sbuf = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(bred_buffer_set_text(sbuf, "(define (f x)\n(+ x\n1))"));
    ed.panes[0].cursor_line = 1;
    ed.panes[0].cursor_col  = 0;
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, KM_KEY_TAB, 0);
    SUMMA_TEST_ASSERT(strcmp(sbuf->lines[1].text, "  (+ x") == 0);
    ed.panes[0].cursor_line = 2;
    ed.panes[0].cursor_col  = 0;
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, KM_KEY_TAB, 0);
    SUMMA_TEST_ASSERT(strcmp(sbuf->lines[2].text, "     1))") == 0);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_r7rs_large_bred_extras_commands(void) {
    KmEngine eng = {};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    BredEditor      ed   = {};
    BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));

    size_t bi = bred_editor_find_or_create_buffer(&ed, "extras.txt");
    SUMMA_TEST_ASSERT(bi != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(&ed, bi));
    BredBuffer* buf = bred_editor_active_buffer(&ed);

    /* 1. sort-lines (whole buffer) */
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "zebra\napple\nmango\napple"));
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "sort-lines"));
    SCOPED_CSTR(sorted_txt, bred_buffer_to_string(buf, nullptr)) {
        SUMMA_TEST_ASSERT(strcmp(sorted_txt, "apple\napple\nmango\nzebra") == 0);
    }

    /* 2. delete-duplicate-lines (removes both adjacent and non-adjacent duplicates preserving order) */
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "beta\nalpha\nbeta\ngamma\nalpha\ndelta"));
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "delete-duplicate-lines"));
    SCOPED_CSTR(dedup_txt, bred_buffer_to_string(buf, nullptr)) {
        SUMMA_TEST_ASSERT(strcmp(dedup_txt, "beta\nalpha\ngamma\ndelta") == 0);
    }

    /* 3. sort-lines on active region only */
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "keep-top\nc\na\nb\nkeep-bot"));
    ed.panes[0].cursor_line = 1;
    ed.panes[0].cursor_col  = 0;
    send_key_step(&eng, &ed, ' ', KM_MOD_CTRL);
    ed.panes[0].cursor_line = 3;
    ed.panes[0].cursor_col  = 1;
    bred_editor_load_pane_cursor(&ed);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "sort-lines"));
    SCOPED_CSTR(reg_txt, bred_buffer_to_string(buf, nullptr)) {
        SUMMA_TEST_ASSERT(strcmp(reg_txt, "keep-top\na\nb\nc\nkeep-bot") == 0);
    }

    /* 4. count-words via (scheme regex) */
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "one  two\nthree\tfour five"));
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "count-words"));
    SUMMA_TEST_ASSERT(strstr(ed.echo, "Words: 5") != nullptr);
    SUMMA_TEST_ASSERT(strstr(ed.echo, "Lines: 2") != nullptr);

    /* 5. regex-occur via minibuffer prompt -> clickable *occur* buffer */
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "ok line 1\nTODO: fix\nplain\nFIXME: check"));
    send_key_step(&eng, &ed, 'x', KM_MOD_ALT);
    send_text_step(&eng, &ed, "regex-occur");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    send_text_step(&eng, &ed, "TODO|FIXME");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);

    BredBuffer* obuf = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(in_mode(&ed, "Occur"));
    SCOPED_CSTR(roccur, bred_buffer_to_string(obuf, nullptr)) {
        SUMMA_TEST_ASSERT(strstr(roccur, "extras.txt:2: TODO: fix") != nullptr);
        SUMMA_TEST_ASSERT(strstr(roccur, "extras.txt:4: FIXME: check") != nullptr);
    }
    send_key_step(&eng, &ed, 'n', 0);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(strcmp(bred_editor_active_buffer(&ed)->name, "extras.txt") == 0);
    SUMMA_TEST_ASSERT_EQ(3u, ed.panes[0].cursor_line);

    /* 6. SRE pattern directly via Scheme + reload-init safety */
    char out[256] = {};
    SUMMA_TEST_ASSERT(bred_editor_set_active_mode(&ed, BRED_MODE_C));
    SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "fn_1\nother\nfn_42"));
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "(bred/regex-occur! '(seq \"fn_\" (+ numeric)))", out, sizeof(out)));
    SUMMA_TEST_ASSERT(strstr(ed.echo, "2 match(es)") != nullptr);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "reload-init"));

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_os_shortcuts_selection_and_minibuffer_clipboard(void) {
    char tmp_dir[128]  = {};
    char tmp_file[192] = {};
    snprintf(tmp_dir, sizeof(tmp_dir), "/tmp/bred_os_test_%ld", (long)getpid());
    snprintf(tmp_file, sizeof(tmp_file), "%s/note.txt", tmp_dir);
    mkdir(tmp_dir, 0755);
    write_test_file(tmp_file, "alpha beta gamma", 16u);

    KmEngine eng = {};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    MockClipboard clip = {};
    km_engine_set_clipboard_hooks(&eng, mock_clip_get, mock_clip_set, &clip);
    BredEditor      ed   = {};
    BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));
    bred_editor_set_project_root(&ed, tmp_dir);

    SUMMA_TEST_ASSERT(bred_editor_open_file(&ed, tmp_file) != BRED_INVALID_IDX);
    BredBuffer* buf = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "alpha beta gamma") == 0);

    /* Cmd-a + Cmd-c copies entire buffer */
    send_key_step(&eng, &ed, 'a', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(ed.panes[0].mark_active);
    send_key_step(&eng, &ed, 'c', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(!ed.panes[0].mark_active);
    SUMMA_TEST_ASSERT(strcmp(clip.buf, "alpha beta gamma") == 0);

    /* Active selection replacement by typing + atomic Cmd-z undo + Cmd-y / Cmd-S-z redo */
    send_key_step(&eng, &ed, 'a', KM_MOD_GUI);
    send_text_step(&eng, &ed, "hello world");
    SUMMA_TEST_ASSERT(!ed.panes[0].mark_active);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "hello world") == 0);
    send_key_step(&eng, &ed, 'z', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "alpha beta gamma") == 0);
    send_key_step(&eng, &ed, 'y', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "hello world") == 0);
    send_key_step(&eng, &ed, 'z', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "alpha beta gamma") == 0);
    send_key_step(&eng, &ed, 'z', KM_MOD_GUI | KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "hello world") == 0);

    /* Active selection replacement by Backspace, Delete, Cmd-v, and Cmd-x */
    send_key_step(&eng, &ed, KM_KEY_LEFT, KM_MOD_GUI);
    for (int i = 0; i < 6; ++i)
        send_key_step(&eng, &ed, KM_KEY_RIGHT, KM_MOD_SHIFT);
    send_key_step(&eng, &ed, KM_KEY_BACKSPACE, 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "world") == 0);
    send_key_step(&eng, &ed, 'z', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "hello world") == 0);

    send_key_step(&eng, &ed, 'a', KM_MOD_GUI);
    send_key_step(&eng, &ed, KM_KEY_DELETE, 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "") == 0);
    send_key_step(&eng, &ed, 'z', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "hello world") == 0);

    snprintf(clip.buf, sizeof(clip.buf), "replaced");
    send_key_step(&eng, &ed, 'a', KM_MOD_GUI);
    send_key_step(&eng, &ed, 'v', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(!ed.panes[0].mark_active);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "replaced") == 0);
    send_key_step(&eng, &ed, 'z', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "hello world") == 0);

    send_key_step(&eng, &ed, 'a', KM_MOD_GUI);
    send_key_step(&eng, &ed, 'x', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "") == 0);
    SUMMA_TEST_ASSERT(strcmp(clip.buf, "hello world") == 0);

    /* Type multi-line text, save with Cmd-s, and verify disk + navigation with Cmd-Arrows */
    send_text_step(&eng, &ed, "first");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    send_text_step(&eng, &ed, "second");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    send_text_step(&eng, &ed, "third");
    SUMMA_TEST_ASSERT(buf->dirty);
    send_key_step(&eng, &ed, 's', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(!buf->dirty);

    char  disk[64] = {};
    FILE* f        = fopen(tmp_file, "rb");
    SUMMA_TEST_ASSERT(f != nullptr);
    if (f) {
        size_t nr = fread(disk, 1u, sizeof(disk) - 1u, f);
        disk[nr]  = '\0';
        fclose(f);
    }
    SUMMA_TEST_ASSERT(strcmp(disk, "first\nsecond\nthird") == 0);

    ed.panes[0].cursor_line = 1;
    ed.panes[0].cursor_col  = 3;
    bred_editor_load_pane_cursor(&ed);
    send_key_step(&eng, &ed, KM_KEY_LEFT, KM_MOD_GUI);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(0u, ed.panes[0].cursor_col);
    send_key_step(&eng, &ed, KM_KEY_RIGHT, KM_MOD_GUI);
    SUMMA_TEST_ASSERT_EQ(1u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(6u, ed.panes[0].cursor_col);
    send_key_step(&eng, &ed, KM_KEY_UP, KM_MOD_GUI);
    SUMMA_TEST_ASSERT_EQ(0u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(0u, ed.panes[0].cursor_col);
    send_key_step(&eng, &ed, KM_KEY_DOWN, KM_MOD_GUI);
    SUMMA_TEST_ASSERT_EQ(2u, ed.panes[0].cursor_line);
    SUMMA_TEST_ASSERT_EQ(5u, ed.panes[0].cursor_col);

    /* Cmd-f, Cmd-o, Cmd-p prompt open & cancel */
    send_key_step(&eng, &ed, 'f', KM_MOD_GUI);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_ISEARCH_FWD, ed.mini_mode);
    send_key_step(&eng, &ed, 'g', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);

    send_key_step(&eng, &ed, 'o', KM_MOD_GUI);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_FIND_FILE, ed.mini_mode);
    send_key_step(&eng, &ed, 'g', KM_MOD_CTRL);

    send_key_step(&eng, &ed, 'p', KM_MOD_GUI);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    SUMMA_TEST_ASSERT(bred_minibuffer_is_fuzzy(&ed));
    send_key_step(&eng, &ed, 'g', KM_MOD_CTRL);

    /* Cmd-w closes active buffer without quitting app (clean, dirty confirm, last buffer, *terminal*) */
    char saved_name[BRED_NAME_CAP];
    snprintf(saved_name, sizeof(saved_name), "%.63s", bred_editor_active_buffer(&ed)->name);
    size_t clean_idx = bred_editor_find_or_create_buffer(&ed, "cmdw-clean");
    SUMMA_TEST_ASSERT(clean_idx != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(&ed, clean_idx));
    size_t count_before_clean = ed.buffer_count;
    send_key_step(&eng, &ed, 'w', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(!ed.quit_requested);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);
    SUMMA_TEST_ASSERT_EQ(count_before_clean - 1u, ed.buffer_count);
    SUMMA_TEST_ASSERT_EQ(BRED_INVALID_IDX, bred_editor_find_buffer(&ed, "cmdw-clean"));

    /* Switch back to file-backed buffer, dirty it, verify Cmd-w prompts & respects cancel/confirm */
    size_t saved_idx = bred_editor_find_buffer(&ed, saved_name);
    SUMMA_TEST_ASSERT(saved_idx != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(&ed, saved_idx));
    buf        = bred_editor_active_buffer(&ed);
    buf->dirty = true;
    send_key_step(&eng, &ed, 'w', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(!ed.quit_requested);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_CONFIRM_KILL, ed.mini_mode);
    send_key_step(&eng, &ed, 'g', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);
    SUMMA_TEST_ASSERT(bred_editor_find_buffer(&ed, saved_name) != BRED_INVALID_IDX);
    send_key_step(&eng, &ed, 'w', KM_MOD_GUI);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_CONFIRM_KILL, ed.mini_mode);
    send_key_step(&eng, &ed, 'y', 0);
    SUMMA_TEST_ASSERT(!ed.quit_requested);
    SUMMA_TEST_ASSERT_EQ(BRED_INVALID_IDX, bred_editor_find_buffer(&ed, saved_name));

    /* Cmd-w escapes BRED_BUF_TERM and closes *terminal* without quitting */
    {
        const char* orig_shell = getenv("SHELL");
        char        shell_copy[256];
        bool        had_shell = (orig_shell && orig_shell[0]);
        if (had_shell) {
            snprintf(shell_copy, sizeof(shell_copy), "%.255s", orig_shell);
        }
        setenv("SHELL", "/bin/sh", 1);
        SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "term"));
        if (had_shell) {
            setenv("SHELL", shell_copy, 1);
        } else {
            unsetenv("SHELL");
        }
        SUMMA_TEST_ASSERT_EQ(BRED_BUF_TERM, bred_editor_active_buffer(&ed)->kind);
        send_key_step(&eng, &ed, 'w', KM_MOD_GUI);
        SUMMA_TEST_ASSERT(!ed.quit_requested);
        SUMMA_TEST_ASSERT_EQ(BRED_INVALID_IDX, bred_editor_find_buffer(&ed, "*terminal*"));
    }

    /* Closing down to the very last buffer replaces it with *scratch* and does not quit */
    while (ed.buffer_count > 1u) {
        SUMMA_TEST_ASSERT(bred_editor_kill_buffer(&ed, ed.buffer_count - 1u));
    }
    SUMMA_TEST_ASSERT_EQ(1u, ed.buffer_count);
    send_key_step(&eng, &ed, 'w', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(!ed.quit_requested);
    SUMMA_TEST_ASSERT_EQ(1u, ed.buffer_count);
    SUMMA_TEST_ASSERT_EQ_STR("*scratch*", bred_editor_active_buffer(&ed)->name);

    /* Restore tmp_file buffer for remaining minibuffer / isearch checks */
    SUMMA_TEST_ASSERT(bred_editor_open_file(&ed, tmp_file) != BRED_INVALID_IDX);
    buf = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(buf != nullptr);

    /* Minibuffer Cmd-v, Cmd-c, Cmd-a, Cmd-x, Cmd-Left, Cmd-Right in M-x */
    send_key_step(&eng, &ed, 'x', KM_MOD_ALT);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_MX, ed.mini_mode);
    send_text_step(&eng, &ed, "foobar");
    for (int i = 0; i < 3; ++i)
        send_key_step(&eng, &ed, KM_KEY_LEFT, 0);
    SUMMA_TEST_ASSERT_EQ(3u, ed.mini_cursor);
    snprintf(clip.buf, sizeof(clip.buf), "XYZ");
    send_key_step(&eng, &ed, 'v', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(strcmp(ed.mini_input, "fooXYZbar") == 0);
    SUMMA_TEST_ASSERT_EQ(6u, ed.mini_cursor);
    send_key_step(&eng, &ed, KM_KEY_LEFT, KM_MOD_GUI);
    SUMMA_TEST_ASSERT_EQ(0u, ed.mini_cursor);
    send_key_step(&eng, &ed, KM_KEY_RIGHT, KM_MOD_GUI);
    SUMMA_TEST_ASSERT_EQ(9u, ed.mini_cursor);
    send_key_step(&eng, &ed, 'c', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(strcmp(clip.buf, "fooXYZbar") == 0);

    send_key_step(&eng, &ed, 'a', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(ed.mini_select_all);
    send_text_step(&eng, &ed, "new");
    SUMMA_TEST_ASSERT(!ed.mini_select_all);
    SUMMA_TEST_ASSERT(strcmp(ed.mini_input, "new") == 0);

    send_key_step(&eng, &ed, 'a', KM_MOD_GUI);
    send_key_step(&eng, &ed, KM_KEY_BACKSPACE, 0);
    SUMMA_TEST_ASSERT(!ed.mini_select_all);
    SUMMA_TEST_ASSERT(strcmp(ed.mini_input, "") == 0);

    send_text_step(&eng, &ed, "old");
    snprintf(clip.buf, sizeof(clip.buf), "\npasted\nignored");
    send_key_step(&eng, &ed, 'a', KM_MOD_GUI);
    send_key_step(&eng, &ed, 'v', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(!ed.mini_select_all);
    SUMMA_TEST_ASSERT(strcmp(ed.mini_input, "pasted") == 0);
    send_key_step(&eng, &ed, 'x', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(strcmp(ed.mini_input, "") == 0);
    SUMMA_TEST_ASSERT(strcmp(clip.buf, "pasted") == 0);
    send_key_step(&eng, &ed, 'g', KM_MOD_CTRL);

    /* Minibuffer Cmd-v / Cmd-c / Cmd-a / Cmd-x in isearch */
    ed.panes[0].cursor_line = 0;
    ed.panes[0].cursor_col  = 0;
    bred_editor_load_pane_cursor(&ed);
    snprintf(clip.buf, sizeof(clip.buf), "third");
    send_key_step(&eng, &ed, 'f', KM_MOD_GUI);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_ISEARCH_FWD, ed.mini_mode);
    send_key_step(&eng, &ed, 'v', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(strcmp(ed.mini_input, "third") == 0);
    SUMMA_TEST_ASSERT(ed.isearch_found);
    SUMMA_TEST_ASSERT_EQ(2u, ed.panes[0].cursor_line);
    snprintf(clip.buf, sizeof(clip.buf), "stale");
    send_key_step(&eng, &ed, 'c', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(strcmp(clip.buf, "third") == 0);
    send_key_step(&eng, &ed, 'a', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(ed.mini_select_all);
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_render(&ed, &eng);
    km_engine_end_step(&eng, false);
    send_key_step(&eng, &ed, 'x', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(strcmp(ed.mini_input, "") == 0);
    SUMMA_TEST_ASSERT_EQ(0u, ed.panes[0].cursor_line);
    send_key_step(&eng, &ed, 'g', KM_MOD_CTRL);

    /* Cmd-q exits cleanly when buffers are clean */
    SUMMA_TEST_ASSERT(!ed.quit_requested);
    send_key_step(&eng, &ed, 'q', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(ed.quit_requested);

    bred_editor_free(&ed);
    km_engine_free(&eng);

    remove(tmp_file);
    rmdir(tmp_dir);
}

static void test_cmd_ctrl_zoom_and_dynamic_ttf_reload(void) {
    KmEngine eng = {};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    BredEditor      ed   = {};
    BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));

    /* Direct Cmd and Ctrl zoom chords in bitmap mode (including shifted + and _) */
    SUMMA_TEST_ASSERT(fabsf(ed.font_scale - 2.0f) < 0.01f);
    send_key_step(&eng, &ed, '=', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(fabsf(ed.font_scale - 2.25f) < 0.01f);
    send_key_step(&eng, &ed, '=', KM_MOD_GUI | KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT(fabsf(ed.font_scale - 2.50f) < 0.01f);
    send_key_step(&eng, &ed, '+', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(fabsf(ed.font_scale - 2.75f) < 0.01f);
    send_key_step(&eng, &ed, '-', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(fabsf(ed.font_scale - 2.50f) < 0.01f);
    send_key_step(&eng, &ed, '-', KM_MOD_GUI | KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT(fabsf(ed.font_scale - 2.25f) < 0.01f);
    send_key_step(&eng, &ed, '0', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(fabsf(ed.font_scale - 2.0f) < 0.01f);

    send_key_step(&eng, &ed, '=', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(fabsf(ed.font_scale - 2.25f) < 0.01f);
    send_key_step(&eng, &ed, '=', KM_MOD_CTRL | KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT(fabsf(ed.font_scale - 2.50f) < 0.01f);
    send_key_step(&eng, &ed, '+', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(fabsf(ed.font_scale - 2.75f) < 0.01f);
    send_key_step(&eng, &ed, '-', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(fabsf(ed.font_scale - 2.50f) < 0.01f);
    send_key_step(&eng, &ed, '0', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(fabsf(ed.font_scale - 2.0f) < 0.01f);

    /* C-_ (Ctrl+Shift+-) must remain undo, not zoom-out */
    BredBuffer* buf = bred_editor_active_buffer(&ed);
    send_text_step(&eng, &ed, "Q");
    size_t q_len = buf->lines[buf->cursor_line].len;
    send_key_step(&eng, &ed, '-', KM_MOD_CTRL | KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT_EQ(q_len - 1u, buf->lines[buf->cursor_line].len);
    SUMMA_TEST_ASSERT(fabsf(ed.font_scale - 2.0f) < 0.01f);

    /* Dynamic TTF zoom reload */
    SUMMA_TEST_ASSERT(bred_editor_load_font(&ed, &eng, "komodo/tests/data/test_mono.ttf", 16.0f));
    SUMMA_TEST_ASSERT(ed.font_id != 0);
    SUMMA_TEST_ASSERT(fabsf(ed.base_font_size - 16.0f) < 0.01f);
    SUMMA_TEST_ASSERT(fabsf(ed.font_size - 16.0f) < 0.01f);
    SUMMA_TEST_ASSERT(strcmp(ed.font_path, "komodo/tests/data/test_mono.ttf") == 0);

    send_key_step(&eng, &ed, '=', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(fabsf(ed.font_scale - 2.25f) < 0.01f);
    SUMMA_TEST_ASSERT(fabsf(ed.font_size - 18.0f) < 0.01f);
    SUMMA_TEST_ASSERT(fabsf(ed.base_font_size - 16.0f) < 0.01f);
    const KmFont* f18 = km_font_get(&eng.fonts, ed.font_id);
    SUMMA_TEST_ASSERT(f18 != nullptr && fabsf(f18->pixel_height - 18.0f) < 0.01f);

    send_key_step(&eng, &ed, '=', KM_MOD_CTRL | KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT(fabsf(ed.font_scale - 2.50f) < 0.01f);
    SUMMA_TEST_ASSERT(fabsf(ed.font_size - 20.0f) < 0.01f);
    SUMMA_TEST_ASSERT(fabsf(ed.base_font_size - 16.0f) < 0.01f);
    const KmFont* f20 = km_font_get(&eng.fonts, ed.font_id);
    SUMMA_TEST_ASSERT(f20 != nullptr && fabsf(f20->pixel_height - 20.0f) < 0.01f);

    km_engine_begin_step(&eng, 0.016f);
    bred_editor_render(&ed, &eng);
    km_engine_end_step(&eng, true);
    SUMMA_TEST_ASSERT(eng.draw.count > 10u);

    send_key_step(&eng, &ed, '-', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(fabsf(ed.font_size - 18.0f) < 0.01f);
    send_key_step(&eng, &ed, '-', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(fabsf(ed.font_size - 16.0f) < 0.01f);
    send_key_step(&eng, &ed, '-', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(fabsf(ed.font_size - 14.0f) < 0.01f);
    send_key_step(&eng, &ed, '0', KM_MOD_GUI);
    SUMMA_TEST_ASSERT(fabsf(ed.font_scale - 2.0f) < 0.01f);
    SUMMA_TEST_ASSERT(fabsf(ed.font_size - 16.0f) < 0.01f);

    /* 40 alternating zoom reloads (> KM_MAX_FONTS = 32) leak zero font or texture slots */
    for (int i = 0; i < 20; ++i) {
        send_key_step(&eng, &ed, '=', KM_MOD_GUI);
        SUMMA_TEST_ASSERT(ed.font_id != 0);
        send_key_step(&eng, &ed, '-', KM_MOD_GUI);
        SUMMA_TEST_ASSERT(ed.font_id != 0);
    }
    size_t live_fonts = 0;
    for (uint32_t i = 0; i < KM_MAX_FONTS; ++i) {
        if (eng.fonts.slots[i].in_use)
            live_fonts++;
    }
    size_t live_textures = 0;
    for (uint32_t i = 0; i < KM_MAX_TEXTURES; ++i) {
        if (eng.textures.slots[i].in_use)
            live_textures++;
    }
    SUMMA_TEST_ASSERT_EQ(1u, live_fonts);
    SUMMA_TEST_ASSERT_EQ(1u, live_textures);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_split_resize_balance_swap_rotate_transpose_and_windmove(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 800, 600, 1));
    BredEditor      ed   = {0};
    BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));

    /* Split right -> P1 (left), P2 (right), then split below on P2 -> P2 (top-right), P3 (bot-right) */
    SUMMA_TEST_ASSERT(bred_editor_split_window(&ed, BRED_SPLIT_RIGHT));
    SUMMA_TEST_ASSERT(bred_editor_other_window(&ed));
    SUMMA_TEST_ASSERT(bred_editor_split_window(&ed, BRED_SPLIT_BELOW));
    SUMMA_TEST_ASSERT_EQ(3u, ed.pane_count);

    size_t p1_id = ed.panes[0].id;
    size_t p2_id = ed.panes[1].id;
    size_t p3_id = ed.panes[2].id;
    SUMMA_TEST_ASSERT_EQ(p2_id, ed.panes[ed.active_pane].id);

    /* Windmove: from P2 down -> P3, left -> P1, right -> P2/P3 */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "windmove-down"));
    SUMMA_TEST_ASSERT_EQ(p3_id, ed.panes[ed.active_pane].id);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "windmove-up"));
    SUMMA_TEST_ASSERT_EQ(p2_id, ed.panes[ed.active_pane].id);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "windmove-left"));
    SUMMA_TEST_ASSERT_EQ(p1_id, ed.panes[ed.active_pane].id);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "windmove-right"));
    SUMMA_TEST_ASSERT(ed.panes[ed.active_pane].id == p2_id || ed.panes[ed.active_pane].id == p3_id);

    /* Resize vertically/horizontally & balance */
    float prev_h = ed.panes[ed.active_pane].rect.h;
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "shrink-window"));
    SUMMA_TEST_ASSERT(ed.panes[ed.active_pane].rect.h < prev_h);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "balance-windows"));
    SUMMA_TEST_ASSERT(fabsf(ed.split_root->ratio - (1.0f / 3.0f)) < 0.02f);

    /* Swap, rotate, transpose */
    float orig_x = ed.panes[ed.active_pane].rect.x;
    float orig_y = ed.panes[ed.active_pane].rect.y;
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "swap-window"));
    SUMMA_TEST_ASSERT(fabsf(ed.panes[ed.active_pane].rect.x - orig_x) > 1.0f ||
                      fabsf(ed.panes[ed.active_pane].rect.y - orig_y) > 1.0f);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "rotate-window"));
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "transpose-frame"));

    /* windmove-default-keybindings toggles S-Arrow and restores */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "windmove-default-keybindings"));
    SUMMA_TEST_ASSERT(ed.windmove_shift_arrows);
    send_key_step(&eng, &ed, KM_KEY_LEFT, KM_MOD_SHIFT);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "windmove-default-keybindings"));
    SUMMA_TEST_ASSERT(!ed.windmove_shift_arrows);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_scheme_repl_capture_and_nonblocking_shell(void) {
    char tmp_dir[128];
    snprintf(tmp_dir, sizeof(tmp_dir), "/tmp/bred_repl_sh_%d", (int)getpid());
    mkdir(tmp_dir, 0755);
    char scm_path[256];
    snprintf(scm_path, sizeof(scm_path), "%.180s/hello.scm", tmp_dir);
    write_test_file(scm_path, "(define a 1)\n(define b 2)\n", 26u);

    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 800, 600, 1));
    BredEditor      ed   = {0};
    BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));
    bred_editor_set_project_root(&ed, tmp_dir);

    /* 1. *scheme-repl* captures stdout, stderr, result, and clickable error lines */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "scheme-repl"));
    BredBuffer* repl = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(repl != nullptr);
    SUMMA_TEST_ASSERT(strcmp(repl->name, "*scheme-repl*") == 0);
    send_text_step(&eng, &ed, "(begin (display \"out-tok\") ");
    send_text_step(&eng, &ed, "(display \"err-tok\" (current-error-port)) ");
    send_text_step(&eng, &ed, "(+ 40 2))");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SCOPED_CSTR(repl_txt, bred_buffer_to_string(repl, nullptr)) {
        SUMMA_TEST_ASSERT(strstr(repl_txt, "out-tok") != nullptr);
        SUMMA_TEST_ASSERT(strstr(repl_txt, "[stderr] err-tok") != nullptr);
        SUMMA_TEST_ASSERT(strstr(repl_txt, "=> 42") != nullptr);
    }

    /* Clickable file:line:col on history line above prompt */
    bred_buffer_move_bob(repl);
    bred_buffer_insert_text(repl, "hello.scm:2:3: fake error\n", 26u, false);
    bred_buffer_move_bob(repl);
    bred_editor_sync_pane_from_buf(&ed);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    BredBuffer* jumped = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(jumped != nullptr && strcmp(jumped->name, "hello.scm") == 0);
    SUMMA_TEST_ASSERT_EQ(1u, jumped->cursor_line);
    SUMMA_TEST_ASSERT_EQ(2u, jumped->cursor_col);

    /* 2. *shell* non-blocking streaming */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "shell"));
    BredBuffer* sh = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(sh != nullptr && strcmp(sh->name, "*shell*") == 0);
    send_text_step(&eng, &ed, "echo shell-stream-ok");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    bool saw_shell = false;
    for (int tries = 0; tries < 500 && !saw_shell; ++tries) {
        bred_editor_update(&ed, &eng.input);
        SCOPED_CSTR(stxt, bred_buffer_to_string(sh, nullptr)) {
            saw_shell = strstr(stxt, "\nshell-stream-ok\n$ ") != nullptr;
        }
        struct timespec ts = {0, 10000000L};
        nanosleep(&ts, nullptr);
    }
    SUMMA_TEST_ASSERT(saw_shell);
    SUMMA_TEST_ASSERT(!sh->dirty);

    /* M-p recalls the command; cd changes the directory of later commands */
    send_key_step(&eng, &ed, 'p', KM_MOD_ALT);
    SUMMA_TEST_ASSERT_EQ_STR("$ echo shell-stream-ok", sh->lines[sh->line_count - 1u].text);
    send_key_step(&eng, &ed, 'n', KM_MOD_ALT);
    SUMMA_TEST_ASSERT_EQ_STR("$ ", sh->lines[sh->line_count - 1u].text);
    send_key_step(&eng, &ed, KM_KEY_BACKSPACE, 0); /* cannot delete the prompt */
    SUMMA_TEST_ASSERT_EQ_STR("$ ", sh->lines[sh->line_count - 1u].text);
    send_long_text_step(&eng, &ed, "cd /no/such/dir");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ_STR("cd: /no/such/dir: No such directory", sh->lines[sh->line_count - 2u].text);

    /* 3. Non-blocking async-shell-command + interrupt */
    SUMMA_TEST_ASSERT(
        eval_is(&ed, "(begin (bred/async-shell-command! \"sleep 5\") (bred/buffer-name))", "\"*async-shell*\""));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(length (bred/process-list))", "1"));
    bred_editor_update(&ed, &eng.input); /* must return immediately while sleep runs */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "shell-interrupt"));
    SUMMA_TEST_ASSERT_EQ_STR("Sent SIGINT to process group", ed.echo);
    bool finished = false;
    for (int tries = 0; tries < 500 && !finished; ++tries) {
        bred_editor_update(&ed, &eng.input);
        SCOPED_CSTR(atxt, bred_buffer_to_string(bred_editor_active_buffer(&ed), nullptr)) {
            finished = strstr(atxt, "[Async shell finished (exit ") != nullptr;
        }
        struct timespec ts = {0, 10000000L};
        nanosleep(&ts, nullptr);
    }
    SUMMA_TEST_ASSERT(finished);
    SUMMA_TEST_ASSERT(!bred_editor_exec_command(&ed, "shell-interrupt"));
    SUMMA_TEST_ASSERT_EQ_STR("No active shell process in buffer", ed.echo);

    bred_editor_free(&ed);
    km_engine_free(&eng);
    remove(scm_path);
    rmdir(tmp_dir);
}

static void test_regex_isearch_query_replace_and_project_grep(void) {
    char tmp_dir[128];
    snprintf(tmp_dir, sizeof(tmp_dir), "/tmp/bred_rx_%d", (int)getpid());
    mkdir(tmp_dir, 0755);
    char c_path[256];
    snprintf(c_path, sizeof(c_path), "%.180s/sample.c", tmp_dir);
    write_test_file(c_path, "int fn_alpha_1(void) {}\nint fn_beta_22(void) {}\n", 48u);

    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 800, 600, 1));
    BredEditor      ed   = {0};
    BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));
    bred_editor_set_project_root(&ed, tmp_dir);

    BredBuffer* buf = bred_editor_active_buffer(&ed);
    bred_buffer_set_text(buf, "foo12 foo34 bar56\nFOO78");
    bred_editor_sync_pane_from_buf(&ed);

    /* Regex isearch C-M-s */
    send_key_step(&eng, &ed, 's', KM_MOD_CTRL | KM_MOD_ALT);
    SUMMA_TEST_ASSERT(ed.mini_mode == BRED_MINI_ISEARCH_FWD);
    SUMMA_TEST_ASSERT(ed.isearch_regex);
    send_text_step(&eng, &ed, "foo([0-9]+)");
    SUMMA_TEST_ASSERT(ed.isearch_found);
    SUMMA_TEST_ASSERT_EQ(3u, ed.isearch_match_total);
    SUMMA_TEST_ASSERT_EQ(5u, ed.isearch_match_len);
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_render(&ed, &eng);
    km_engine_end_step(&eng, false);

    send_key_step(&eng, &ed, 's', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(2u, ed.isearch_match_idx);
    SUMMA_TEST_ASSERT_EQ(6u, ed.isearch_match_col);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);

    /* query-replace-regexp with $1, $2, $& */
    bred_buffer_move_bob(buf);
    bred_editor_sync_pane_from_buf(&ed);
    bool   bad = true;
    size_t rep = 0;
    SUMMA_TEST_ASSERT(bred_project_query_replace_regexp(&ed, "(foo)([0-9]+)", "$1:#$2-$&", &bad, &rep));
    SUMMA_TEST_ASSERT(!bad);
    SUMMA_TEST_ASSERT_EQ(3u, rep);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "foo:#12-foo12 foo:#34-foo34 bar56") == 0);
    SUMMA_TEST_ASSERT(strcmp(buf->lines[1].text, "FOO:#78-FOO78") == 0);

    /* Invalid regex reports cleanly */
    SUMMA_TEST_ASSERT(!bred_project_query_replace_regexp(&ed, "[unclosed", "x", &bad, &rep));
    SUMMA_TEST_ASSERT(bad);

    /* Project regex grep */
    char out_grep[256] = {};
    char grep_expr[BRED_PATH_CAP + 64u];
    snprintf(grep_expr, sizeof(grep_expr), "(bred/grep! \"fn_[a-z]+_[0-9]+\" #t \"%s\")", tmp_dir);
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, grep_expr, out_grep, sizeof(out_grep)));
    BredBuffer* grep = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(grep != nullptr && in_mode(&ed, "Grep"));
    SCOPED_CSTR(gtxt, bred_buffer_to_string(grep, nullptr)) {
        SUMMA_TEST_ASSERT(strstr(gtxt, "fn_alpha_1") != nullptr);
        SUMMA_TEST_ASSERT(strstr(gtxt, "fn_beta_22") != nullptr);
    }

    bred_editor_free(&ed);
    km_engine_free(&eng);
    remove(c_path);
    rmdir(tmp_dir);
}

static void test_incremental_syntax_cache_and_nested_states(void) {
    SCOPED_SYN_EDITOR(eng, ed)
    SCOPED_SPAN_LIST(sp) {
        /* 1. Nested C & Scheme block comments and preproc continuation */
        BredLexState cs = {0};
        mode_line(ed, BRED_MODE_C, "/* outer /* inner */ still_comment */ ok", 40u, &cs, &sp);
        SUMMA_TEST_ASSERT_EQ(0u, cs.block_comment_depth);
        SUMMA_TEST_ASSERT(sp.count >= 2u);
        SUMMA_TEST_ASSERT_EQ(BRED_TOK_COMMENT, sp.items[0].kind);
        SUMMA_TEST_ASSERT(sp.items[sp.count - 1u].kind != BRED_TOK_COMMENT);

        BredLexState ps = {0};
        mode_line(ed, BRED_MODE_C, "#define X 1 \\", 13u, &ps, &sp);
        SUMMA_TEST_ASSERT(in_region(ps));
        mode_line(ed, BRED_MODE_C, "  + 2", 5u, &ps, &sp);
        SUMMA_TEST_ASSERT(!in_region(ps));
        SUMMA_TEST_ASSERT_EQ(BRED_TOK_PREPROC, sp.items[0].kind);

        /* 2. 30,000-line incremental dirty-line convergence O(dirty + visible) */
        BredBuffer buf = {0};
        SUMMA_TEST_ASSERT(bred_buffer_init(&buf, "big.c"));
        buf.modes       = &ed->modes;
        buf.mode        = BRED_MODE_C;
        size_t line_cnt = 30000u;
        size_t text_cap = line_cnt * 20u + 1u;
        char*  big      = malloc(text_cap);
        SUMMA_TEST_ASSERT(big != nullptr);
        size_t pos = 0;
        for (size_t i = 0; i < line_cnt; ++i) {
            int n = snprintf(big + pos, text_cap - pos, "int v%zu = %zu;\n", i, i);
            pos += (size_t)n;
        }
        big[pos] = '\0';
        SUMMA_TEST_ASSERT(bred_buffer_set_text(&buf, big));
        free(big);

        bred_syntax_cache_prepare(&buf, 40u);
        SUMMA_TEST_ASSERT(buf.syntax_cache.lexed_end >= 41u);

        buf.cursor_line = 10u;
        buf.cursor_col  = 0u;
        SUMMA_TEST_ASSERT(bred_buffer_insert_text(&buf, "/* c */ ", 8u, true));
        bred_syntax_cache_prepare(&buf, 40u);
        SUMMA_TEST_ASSERT(buf.syntax_cache.last_relexed_count >= 1u);
        SUMMA_TEST_ASSERT(buf.syntax_cache.last_relexed_count < 32u);

        /* Opening unclosed comment propagates only until closing comment on line 14 */
        buf.cursor_line = 14u;
        buf.cursor_col  = 0u;
        SUMMA_TEST_ASSERT(bred_buffer_insert_text(&buf, "*/ ", 3u, true));
        buf.cursor_line = 10u;
        buf.cursor_col  = 0u;
        SUMMA_TEST_ASSERT(bred_buffer_insert_text(&buf, "/* ", 3u, true));
        bred_syntax_cache_prepare(&buf, 40u);
        SUMMA_TEST_ASSERT(buf.syntax_cache.last_relexed_count <= 6u);
        SUMMA_TEST_ASSERT(buf.syntax_cache.last_relexed_count < 32u);

        bred_buffer_free(&buf);
    }
}

static void test_bred_embedded_terminal(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 800, 500, 1));
    BredEditor      ed   = {0};
    BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));

    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "term"));
    BredBuffer* tbuf = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(tbuf != nullptr);
    SUMMA_TEST_ASSERT_EQ(BRED_BUF_TERM, tbuf->kind);
    SUMMA_TEST_ASSERT(tbuf->term != nullptr);

    const char* cmd = "echo BRED_EMBED_TERM_OK\r";
    SUMMA_TEST_ASSERT(terminal_kernel_send_bytes(tbuf->term, cmd, strlen(cmd)));
    char screen[4096] = {0};
    bool ok           = false;
    for (int i = 0; i < 25 && !ok; ++i) {
        struct timespec ts = {.tv_sec = 0, .tv_nsec = 20000000L};
        nanosleep(&ts, nullptr);
        bred_editor_update(&ed, &eng.input);
        terminal_kernel_read_screen_text(tbuf->term, screen, sizeof(screen));
        if (strstr(screen, "BRED_EMBED_TERM_OK") != nullptr)
            ok = true;
    }
    SUMMA_TEST_ASSERT(ok);

    KmDrawList pane_dl = {0};
    km_draw_init(&pane_dl);
    bred_editor_render_to_list(&ed, &eng, &pane_dl, (KmRect){10.0f, 10.0f, 480.0f, 320.0f});
    SUMMA_TEST_ASSERT(pane_dl.count > 0u);
    km_draw_free(&pane_dl);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

typedef struct {
    char*  data;
    size_t len;
} HeapMockClipboard;

static void heap_clip_free(HeapMockClipboard* mc) {
    if (!mc)
        return;
    free(mc->data);
    free(mc);
}

static HeapMockClipboard* heap_clip_make(void) {
    return calloc(1u, sizeof(HeapMockClipboard));
}

static bool heap_clip_set(const char* text, void* ud) {
    HeapMockClipboard* mc = ud;
    if (!mc)
        return false;
    const char* src = text ? text : "";
    size_t      len = strlen(src);
    char*       dup = malloc(len + 1u);
    if (!dup)
        return false;
    memcpy(dup, src, len + 1u);
    free(mc->data);
    mc->data = dup;
    mc->len  = len;
    return true;
}

static char* heap_clip_get(void* ud) {
    HeapMockClipboard* mc  = ud;
    const char*        src = (mc && mc->data) ? mc->data : "";
    size_t             len = strlen(src);
    char*              out = malloc(len + 1u);
    if (out)
        memcpy(out, src, len + 1u);
    return out;
}

typedef KmEngine*       BredScopedEngPtr;
static BredScopedEngPtr make_bred_eng(uint32_t w, uint32_t h) {
    BredScopedEngPtr e = calloc(1u, sizeof(*e));
    if (e && !km_engine_init(e, w, h, 1u)) {
        free(e);
        return nullptr;
    }
    return e;
}
static void free_bred_eng(BredScopedEngPtr e) {
    if (!e)
        return;
    km_engine_free(e);
    free(e);
}

typedef BredEditor*        BredScopedEditorPtr;
static BredScopedEditorPtr make_bred_editor(KmEngine* eng) {
    BredScopedEditorPtr ed = calloc(1u, sizeof(*ed));
    if (!ed)
        return nullptr;
    BredInitOptions opts = {.no_init = true};
    if (!bred_editor_init_with_options(ed, eng, &opts)) {
        free(ed);
        return nullptr;
    }
    return ed;
}
static void free_bred_editor(BredScopedEditorPtr ed) {
    if (!ed)
        return;
    bred_editor_free(ed);
    free(ed);
}

static bool wait_for_bred_term_screen(BredEditor* ed, KmEngine* eng, BredBuffer* tbuf, const char* needle, int tries) {
    char screen[8192] = {0};
    for (int i = 0; i < tries; ++i) {
        bred_editor_update(ed, &eng->input);
        terminal_kernel_read_screen_text(tbuf->term, screen, sizeof(screen));
        if (strstr(screen, needle) != nullptr)
            return true;
        struct timespec ts = {.tv_sec = 0, .tv_nsec = 10000000L};
        nanosleep(&ts, nullptr);
    }
    return false;
}

static char* bred_test_read_file(const char* path, size_t* out_len) {
    if (out_len)
        *out_len = 0u;
    FILE* f = fopen(path, "rb");
    if (!f)
        return nullptr;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return nullptr;
    }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return nullptr;
    }
    char* buf = malloc((size_t)sz + 1u);
    if (!buf) {
        fclose(f);
        return nullptr;
    }
    size_t nr = sz > 0 ? fread(buf, 1u, (size_t)sz, f) : 0u;
    fclose(f);
    buf[nr] = '\0';
    if (out_len)
        *out_len = nr;
    return buf;
}

static char* bred_test_make_payload(size_t len) {
    char* buf = malloc(len + 1u);
    if (!buf)
        return nullptr;
    for (size_t i = 0u; i < len; ++i)
        buf[i] = (char)('a' + (i % 26u));
    buf[len] = '\0';
    return buf;
}

typedef HeapMockClipboard* HeapMockClipPtr;
#define SCOPED_HEAP_CLIP(var) SUMMA_TEST_SCOPED_VALUE(HeapMockClipPtr, var, heap_clip_make(), heap_clip_free)
#define SCOPED_BRED_ENG(var, w, h) \
    SUMMA_TEST_SCOPED_VALUE(BredScopedEngPtr, var, make_bred_eng((w), (h)), free_bred_eng)
#define SCOPED_BRED_ED(var, eng) \
    SUMMA_TEST_SCOPED_VALUE(BredScopedEditorPtr, var, make_bred_editor(eng), free_bred_editor)

static void test_bred_embedded_terminal_clipboard_and_cross_platform_shortcuts(void) {
    SCOPED_BRED_ENG(eng, 800u, 500u)
    SCOPED_HEAP_CLIP(clip)
    SCOPED_BRED_ED(ed, eng) {
        SUMMA_TEST_ASSERT(eng != nullptr && clip != nullptr && ed != nullptr);
        km_engine_set_clipboard_hooks(eng, heap_clip_get, heap_clip_set, clip);

        /* Normal buffer: Ctrl+Shift+C / Ctrl+Shift+V */
        size_t bi = bred_editor_find_or_create_buffer(ed, "clip_linux.txt");
        SUMMA_TEST_ASSERT(bi != BRED_INVALID_IDX);
        SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(ed, bi));
        BredBuffer* buf = bred_editor_active_buffer(ed);
        SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "linux copy paste"));

        send_key_step(eng, ed, 'a', KM_MOD_GUI);
        send_key_step(eng, ed, 'c', KM_MOD_CTRL | KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT(clip->data != nullptr && strcmp(clip->data, "linux copy paste") == 0);

        SUMMA_TEST_ASSERT(heap_clip_set("pasted via C-S-v", clip));
        send_key_step(eng, ed, 'a', KM_MOD_GUI);
        send_key_step(eng, ed, 'v', KM_MOD_CTRL | KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT(strcmp(buf->lines[0].text, "pasted via C-S-v") == 0);

        /* C-v and C-c remain distinct from C-S-v / C-S-c */
        send_key_step(eng, ed, 'c', KM_MOD_CTRL);
        SUMMA_TEST_ASSERT(ed->has_prefix);
        send_key_step(eng, ed, 'g', KM_MOD_CTRL);
        SUMMA_TEST_ASSERT(!ed->has_prefix);

        /* Minibuffer M-x: Ctrl+Shift+V / Ctrl+Shift+C */
        send_key_step(eng, ed, 'x', KM_MOD_ALT);
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_MX, ed->mini_mode);
        SUMMA_TEST_ASSERT(heap_clip_set("term", clip));
        send_key_step(eng, ed, 'v', KM_MOD_CTRL | KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT_EQ_STR("term", ed->mini_input);
        SUMMA_TEST_ASSERT(heap_clip_set("stale", clip));
        send_key_step(eng, ed, 'c', KM_MOD_CTRL | KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT(clip->data != nullptr && strcmp(clip->data, "term") == 0);
        send_key_step(eng, ed, 'g', KM_MOD_CTRL);
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed->mini_mode);

        /* Minibuffer isearch: Ctrl+Shift+V / Ctrl+Shift+C */
        ed->panes[0].cursor_line = 0u;
        ed->panes[0].cursor_col  = 0u;
        bred_editor_load_pane_cursor(ed);
        send_key_step(eng, ed, 'f', KM_MOD_GUI);
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_ISEARCH_FWD, ed->mini_mode);
        SUMMA_TEST_ASSERT(heap_clip_set("via", clip));
        send_key_step(eng, ed, 'v', KM_MOD_CTRL | KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT_EQ_STR("via", ed->mini_input);
        SUMMA_TEST_ASSERT(ed->isearch_found);
        SUMMA_TEST_ASSERT(heap_clip_set("stale", clip));
        send_key_step(eng, ed, 'c', KM_MOD_CTRL | KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT(clip->data != nullptr && strcmp(clip->data, "via") == 0);
        send_key_step(eng, ed, 'g', KM_MOD_CTRL);
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed->mini_mode);

        /* Embedded *terminal*: paste via Cmd-v & Ctrl+Shift+V, >4096-byte paste, bracketed paste, and mouse copy */
        const char* prev_shell_raw = getenv("SHELL");
        SCOPED_CSTR(prev_shell, prev_shell_raw ? strdup(prev_shell_raw) : nullptr) {
            setenv("SHELL", "/bin/sh", 1);
            SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "term"));
            if (prev_shell)
                setenv("SHELL", prev_shell, 1);
            else
                unsetenv("SHELL");
        }
        BredBuffer* tbuf = bred_editor_active_buffer(ed);
        SUMMA_TEST_ASSERT(tbuf != nullptr && tbuf->kind == BRED_BUF_TERM && tbuf->term != nullptr);

        const char* ready_cmd = "echo 'BRED_INIT''_OK'\r";
        SUMMA_TEST_ASSERT(terminal_kernel_send_bytes(tbuf->term, ready_cmd, strlen(ready_cmd)));
        SUMMA_TEST_ASSERT(wait_for_bred_term_screen(ed, eng, tbuf, "BRED_INIT_OK", 200));

        SUMMA_TEST_ASSERT(heap_clip_set("echo 'CMDV''_TERM_OK'", clip));
        send_key_step(eng, ed, 'v', KM_MOD_GUI);
        send_key_step(eng, ed, KM_KEY_ENTER, 0u);
        SUMMA_TEST_ASSERT(wait_for_bred_term_screen(ed, eng, tbuf, "CMDV_TERM_OK", 200));

        SUMMA_TEST_ASSERT(heap_clip_set("echo 'CSV''_TERM_OK'", clip));
        send_key_step(eng, ed, 'v', KM_MOD_CTRL | KM_MOD_SHIFT);
        send_key_step(eng, ed, KM_KEY_ENTER, 0u);
        SUMMA_TEST_ASSERT(wait_for_bred_term_screen(ed, eng, tbuf, "CSV_TERM_OK", 200));

        /* >4096-byte paste via Cmd-v inside embedded *terminal* */
        const size_t big_len = 5500u;
        char         big_path[128];
        snprintf(big_path, sizeof(big_path), "/tmp/bred_term_big_%ld.bin", (long)getpid());
        remove(big_path);
        SCOPED_CSTR(big_payload, bred_test_make_payload(big_len)) {
            SUMMA_TEST_ASSERT(big_payload != nullptr);
            char cmd[384];
            int  cn = snprintf(cmd,
                               sizeof(cmd),
                               "stty raw -echo; printf '\\033[?2004lREADY''_BRED_BIG'; "
                               "dd bs=1 count=%zu of=%s 2>/dev/null; stty sane; printf 'DONE''_BRED_BIG'\r",
                               big_len,
                               big_path);
            SUMMA_TEST_ASSERT(cn > 0 && (size_t)cn < sizeof(cmd));
            SUMMA_TEST_ASSERT(terminal_kernel_send_bytes(tbuf->term, cmd, (size_t)cn));
            SUMMA_TEST_ASSERT(wait_for_bred_term_screen(ed, eng, tbuf, "READY_BRED_BIG", 200));
            SUMMA_TEST_ASSERT(heap_clip_set(big_payload, clip));
            send_key_step(eng, ed, 'v', KM_MOD_GUI);
            SUMMA_TEST_ASSERT(wait_for_bred_term_screen(ed, eng, tbuf, "DONE_BRED_BIG", 400));

            size_t got_len = 0u;
            SCOPED_CSTR(got, bred_test_read_file(big_path, &got_len)) {
                SUMMA_TEST_ASSERT(got != nullptr);
                SUMMA_TEST_ASSERT_EQ(big_len, got_len);
                if (got && got_len == big_len)
                    SUMMA_TEST_ASSERT(memcmp(got, big_payload, big_len) == 0);
            }
            remove(big_path);
        }

        /* Bracketed paste via Ctrl+Shift+V inside embedded *terminal* */
        const char* bp_text = "BRACKETED_BRED";
        const char* bp_exp  = "\x1b[200~BRACKETED_BRED\x1b[201~";
        size_t      bp_len  = strlen(bp_exp);
        char        bp_path[128];
        snprintf(bp_path, sizeof(bp_path), "/tmp/bred_term_bp_%ld.bin", (long)getpid());
        remove(bp_path);
        {
            char cmd[384];
            int  cn = snprintf(cmd,
                               sizeof(cmd),
                               "stty raw -echo; printf '\\033[?2004hREADY''_BRED_BP'; "
                               "dd bs=1 count=%zu of=%s 2>/dev/null; stty sane; "
                               "printf '\\033[?2004lDONE''_BRED_BP'\r",
                               bp_len,
                               bp_path);
            SUMMA_TEST_ASSERT(cn > 0 && (size_t)cn < sizeof(cmd));
            SUMMA_TEST_ASSERT(terminal_kernel_send_bytes(tbuf->term, cmd, (size_t)cn));
            SUMMA_TEST_ASSERT(wait_for_bred_term_screen(ed, eng, tbuf, "READY_BRED_BP", 200));
            SUMMA_TEST_ASSERT(terminal_kernel_state(tbuf->term)->bracketed_paste);
            SUMMA_TEST_ASSERT(heap_clip_set(bp_text, clip));
            send_key_step(eng, ed, 'v', KM_MOD_CTRL | KM_MOD_SHIFT);
            SUMMA_TEST_ASSERT(wait_for_bred_term_screen(ed, eng, tbuf, "DONE_BRED_BP", 300));

            size_t got_len = 0u;
            SCOPED_CSTR(got, bred_test_read_file(bp_path, &got_len)) {
                SUMMA_TEST_ASSERT(got != nullptr);
                SUMMA_TEST_ASSERT_EQ(bp_len, got_len);
                if (got && got_len == bp_len)
                    SUMMA_TEST_ASSERT(memcmp(got, bp_exp, bp_len) == 0);
            }
            remove(bp_path);
        }

        /* Mouse drag selection + copy via Cmd-c and Ctrl+Shift+C in embedded *terminal* */
        const char* copy_cmd = "printf '\\033[2J\\033[HBRED_COPY''_12345\\r\\n'; read _x\r";
        SUMMA_TEST_ASSERT(terminal_kernel_send_bytes(tbuf->term, copy_cmd, strlen(copy_cmd)));
        SUMMA_TEST_ASSERT(wait_for_bred_term_screen(ed, eng, tbuf, "BRED_COPY_12345", 200));

        km_engine_begin_step(eng, 0.016f);
        bred_editor_render(ed, eng);
        km_engine_end_step(eng, false);

        float ox = ed->panes[0].rect.x + 4.0f;
        float oy = ed->panes[0].rect.y + 4.0f;
        km_engine_inject_mouse(eng, ox + 4.5f, oy + 8.0f, KM_MOUSE_LEFT, true);
        km_engine_begin_step(eng, 0.016f);
        bred_editor_update(ed, &eng->input);
        km_engine_end_step(eng, false);

        km_engine_inject_mouse(eng, ox + 130.5f, oy + 8.0f, KM_MOUSE_LEFT, true);
        km_engine_begin_step(eng, 0.016f);
        bred_editor_update(ed, &eng->input);
        km_engine_end_step(eng, false);

        km_engine_inject_mouse(eng, ox + 130.5f, oy + 8.0f, KM_MOUSE_LEFT, false);
        km_engine_begin_step(eng, 0.016f);
        bred_editor_update(ed, &eng->input);
        km_engine_end_step(eng, false);

        SUMMA_TEST_ASSERT(heap_clip_set("", clip));
        send_key_step(eng, ed, 'c', KM_MOD_GUI);
        SUMMA_TEST_ASSERT(clip->data != nullptr && strcmp(clip->data, "BRED_COPY_12345") == 0);

        SUMMA_TEST_ASSERT(heap_clip_set("", clip));
        send_key_step(eng, ed, 'c', KM_MOD_CTRL | KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT(clip->data != nullptr && strcmp(clip->data, "BRED_COPY_12345") == 0);

        SUMMA_TEST_ASSERT(terminal_kernel_send_bytes(tbuf->term, "\r", 1u));
    }
}

static void test_makefile_parser_discovery_and_vars(void) {
    /* Rich parser fixture modeled on summa's Makefile + Make edge cases */
    const char* fixture = "# Leading comment\n"
                          "SHELL := /bin/bash\n"
                          ".SHELLFLAGS = -e -c\n"
                          ".DEFAULT_GOAL := help\n"
                          ".ONESHELL:\n"
                          ".SILENT:\n"
                          ".SUFFIXES: .c .o\n"
                          ".PRECIOUS: %.o\n"
                          ".IGNORE:\n"
                          ".DELETE_ON_ERROR:\n"
                          ".NOTPARALLEL:\n"
                          ".POSIX:\n"
                          "MAKEFLAGS += --no-print-directory\n"
                          "CONFIG ?= asan\n"
                          "REV ::= $(shell echo 1)\n"
                          "OUT != echo hi\n"
                          "\n"
                          "ifeq ($(CONFIG),release)\n"
                          "OPT := -O2\n"
                          "else ifeq ($(CONFIG),asan)\n"
                          "OPT := -O0\n"
                          "endif\n"
                          "include optional.mk\n"
                          "-include local.mk\n"
                          "export CONFIG\n"
                          "\n"
                          "define GEN_RULE\n"
                          "fake_inside_define: dep\n"
                          "\t@echo nope\n"
                          "endef\n"
                          "\n"
                          "override define OVR_DEF\n"
                          "fake_inside_override_define:\n"
                          "endef\n"
                          "\n"
                          ".PHONY: \\\n"
                          "\tall \\\n"
                          "\tsetup/hooks ## trailing comment\n"
                          "\n"
                          "all: build/app ## Build app\n"
                          "\t@echo building \\\n"
                          "\tnot_a_target: foo\n"
                          "\n"
                          "setup/hooks: ## Install git hooks\n"
                          "\t@echo hooks\n"
                          "\n"
                          "build/app foo.o: foo.c\n"
                          "\t@echo cc\n"
                          "\n"
                          "foo.o: CFLAGS += -Wall\n"
                          "\n"
                          "clean:: ## Clean artifacts\n"
                          "\trm -rf build\n"
                          ".PHONY: clean\n"
                          "\n"
                          "all: extra_dep\n"
                          "\n"
                          "%.o: %.c\n"
                          "\t@echo pattern\n"
                          ".c.o:\n"
                          "\t@echo suffix\n"
                          "env-%: ## Verify env var\n"
                          "\t@echo env\n"
                          "$(DYNAMIC_TARGET): dep\n"
                          "\t@echo dyn\n"
                          "\n"
                          ".PHONY: help\n"
                          "help: ## Display help\n"
                          "\t@awk 'BEGIN {FS = \":.*##\"} {print}' $(MAKEFILE_LIST)\n";

    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 800, 600, 1));
    BredEditor      ed   = {0};
    BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));

    /* Excludes directives, variables, special targets, patterns, defines, and recipe lines */
    char dir[128]  = {};
    char mk1[192]  = {};
    char mk2[192]  = {};
    char mk3[192]  = {};
    char expr[512] = {};
    char want[512] = {};
    snprintf(dir, sizeof(dir), "/tmp/bred_mkdisc_%ld", (long)getpid());
    snprintf(mk1, sizeof(mk1), "%s/Makefile", dir);
    snprintf(mk2, sizeof(mk2), "%s/makefile", dir);
    snprintf(mk3, sizeof(mk3), "%s/GNUmakefile", dir);
    mkdir(dir, 0755);
    write_test_file(mk1, fixture, strlen(fixture));
    snprintf(expr,
             sizeof(expr),
             "(map (lambda (t) (list (cdr (assq 'name t)) (cdr (assq 'phony t)) (cdr (assq 'line t))))"
             " (bred/make-targets \"all\" \"%s\"))",
             dir);
    SUMMA_TEST_ASSERT(eval_is(&ed,
                              expr,
                              "((\"all\" #t 40) (\"setup/hooks\" #t 44) (\"build/app\" #f 47) (\"foo.o\" #f 47)"
                              " (\"clean\" #t 52) (\"help\" #t 68))"));
    snprintf(expr, sizeof(expr), "(length (bred/make-targets \"phony\" \"%s\"))", dir);
    SUMMA_TEST_ASSERT(eval_is(&ed, expr, "4"));
    snprintf(expr, sizeof(expr), "(length (bred/make-targets \"file\" \"%s\"))", dir);
    SUMMA_TEST_ASSERT(eval_is(&ed, expr, "2"));

    /* Optional smoke parse of repo root Makefile if present in cwd */
    struct stat mst = {};
    if (stat("Makefile", &mst) == 0 && S_ISREG(mst.st_mode)) {
        SUMMA_TEST_ASSERT(eval_is(&ed,
                                  "(let ((t (assoc \"test\" (map (lambda (t) (cons (cdr (assq 'name t)) t))"
                                  " (bred/make-targets \"all\" \".\"))))) (and t (cdr (assq 'phony (cdr t)))))",
                                  "#t"));
    }

    /* Discovery precedence: GNUmakefile > makefile > Makefile */
    snprintf(expr, sizeof(expr), "(bred/make-find-makefile \"%s\")", dir);
    snprintf(want, sizeof(want), "\"%s\"", mk1);
    SUMMA_TEST_ASSERT(eval_is(&ed, expr, want));

    /* Remove mk1 before creating mk2 so case-insensitive APFS preserves the new entry name. */
    remove(mk1);
    write_test_file(mk2, ".PHONY: b\nb:\n\t@echo b\n", 23u);
    snprintf(want, sizeof(want), "\"%s\"", mk2);
    SUMMA_TEST_ASSERT(eval_is(&ed, expr, want));

    write_test_file(mk3, ".PHONY: c\nc:\n\t@echo c\n", 23u);
    snprintf(want, sizeof(want), "\"%s\"", mk3);
    SUMMA_TEST_ASSERT(eval_is(&ed, expr, want));

    /* A file names its directory */
    snprintf(expr, sizeof(expr), "(bred/make-find-makefile \"%s\")", mk2);
    SUMMA_TEST_ASSERT(eval_is(&ed, expr, want));

    remove(mk3);
    remove(mk2);
    rmdir(dir);
    snprintf(expr, sizeof(expr), "(bred/make-find-makefile \"%s\")", dir);
    SUMMA_TEST_ASSERT(eval_is(&ed, expr, "#f"));

    /* Make variable formatting, shell quoting, toggling, unset, and clear */
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-command \"test\")", "\"make test\""));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-set-var! \"CONFIG=release\")", "#t"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-set-var! \"CFLAGS=-O2 -g\")", "#t"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-set-var! \"MSG\" \"it's ok\")", "#t"));
    SUMMA_TEST_ASSERT(eval_is(
        &ed, "(bred/make-command \"all\")", "\"make CONFIG=release 'CFLAGS=-O2 -g' 'MSG=it'\\\\''s ok' all\""));

    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-toggle-var! \"MSG\")", "#t"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-command \"all\")", "\"make CONFIG=release 'CFLAGS=-O2 -g' all\""));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-toggle-var! \"NOPE\")", "#f"));

    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-set-var! \"CFLAGS=\")", "#t"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-command \"test\")", "\"make CONFIG=release test\""));

    SUMMA_TEST_ASSERT(eval_is(&ed,
                              "(begin (bred/make-set-var! \"NO_EQUALS\") (cdr (assq 'echo (bred/messages))))",
                              "\"Expected VAR=value (or VAR= to unset)\""));
    SUMMA_TEST_ASSERT(eval_is(&ed,
                              "(begin (bred/make-set-var! \"BAD NAME=1\") (cdr (assq 'echo (bred/messages))))",
                              "\"Invalid Make variable name\""));

    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-clear-vars!)", "#t"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-vars)", "()"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-command \"test\")", "\"make test\""));

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_make_picker_compile_integration_and_scheme_api(void) {
    char root[128]     = {};
    char mk_path[192]  = {};
    char src_path[192] = {};
    snprintf(root, sizeof(root), "/tmp/bred_mkpick_%ld", (long)getpid());
    snprintf(mk_path, sizeof(mk_path), "%s/Makefile", root);
    snprintf(src_path, sizeof(src_path), "%s/main.c", root);
    mkdir(root, 0755);
    write_test_file(src_path, "int main(void) { return 0; }\n", 29u);

    /* GNU Make 3.81+ compatible Makefile */
    const char* mk_content = "CONFIG ?= debug\n"
                             "CFLAGS ?= -O0\n"
                             ".PHONY: all test clean\n"
                             "all:\n"
                             "\t@printf 'MK_ALL CONFIG=%s CFLAGS=%s\\n' \"$(CONFIG)\" \"$(CFLAGS)\"\n"
                             "test:\n"
                             "\t@printf 'MK_TEST CONFIG=%s CFLAGS=%s\\n' \"$(CONFIG)\" \"$(CFLAGS)\"\n"
                             "\t@printf 'main.c:1:5: warning: sample make diag\\n'\n"
                             "clean:\n"
                             "\t@rm -rf build app.o\n"
                             "build/out.txt:\n"
                             "\t@mkdir -p build\n"
                             "\t@printf 'FILE_OUT CONFIG=%s\\n' \"$(CONFIG)\" > build/out.txt\n"
                             "\t@printf 'MK_FILE_OUT CONFIG=%s\\n' \"$(CONFIG)\"\n"
                             "app.o: main.c\n"
                             "\t@printf 'MK_APP_O\\n'\n";
    write_test_file(mk_path, mk_content, strlen(mk_content));

    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 900, 600, 1));
    BredEditor      ed   = {0};
    BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));
    bred_editor_set_project_root(&ed, root);

    /* 1. C-c m r opens picker with [phony]/[file] badges and filter cycling via C-t / M-f */
    send_key_step(&eng, &ed, 'c', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'm', 0);
    send_key_step(&eng, &ed, 'r', 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    SUMMA_TEST_ASSERT(strstr(ed.prompt.text, "[All]") != nullptr);
    SUMMA_TEST_ASSERT_EQ(5u, ed.mini_cand_count);
    bool saw_phony = false;
    bool saw_file  = false;
    for (size_t i = 0; i < ed.mini_cand_count; ++i) {
        if (strstr(ed.mini_candidates[i], "[phony]") != nullptr)
            saw_phony = true;
        if (strstr(ed.mini_candidates[i], "[file]") != nullptr)
            saw_file = true;
    }
    SUMMA_TEST_ASSERT(saw_phony && saw_file);

    /* Render fuzzy popup cleanly */
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_render(&ed, &eng);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(eng.draw.count > 10u);

    /* Cycle All -> Phony (C-t) -> Non-Phony (M-f) -> All (C-t) */
    send_key_step(&eng, &ed, 't', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(strstr(ed.prompt.text, "[Phony]") != nullptr);
    SUMMA_TEST_ASSERT_EQ(3u, ed.mini_cand_count);
    for (size_t i = 0; i < ed.mini_cand_count; ++i) {
        SUMMA_TEST_ASSERT(strstr(ed.mini_candidates[i], "[phony]") != nullptr);
    }

    send_key_step(&eng, &ed, 'f', KM_MOD_ALT);
    SUMMA_TEST_ASSERT(strstr(ed.prompt.text, "[Non-Phony]") != nullptr);
    SUMMA_TEST_ASSERT_EQ(2u, ed.mini_cand_count);
    for (size_t i = 0; i < ed.mini_cand_count; ++i) {
        SUMMA_TEST_ASSERT(strstr(ed.mini_candidates[i], "[file]") != nullptr);
    }

    send_key_step(&eng, &ed, 't', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(strstr(ed.prompt.text, "[All]") != nullptr);
    SUMMA_TEST_ASSERT_EQ(5u, ed.mini_cand_count);

    /* Fuzzy filter matches build/out.txt */
    send_text_step(&eng, &ed, "bout");
    SUMMA_TEST_ASSERT(ed.mini_cand_count >= 1u);
    SUMMA_TEST_ASSERT(strstr(ed.mini_candidates[0], "build/out.txt [file]") != nullptr);
    send_key_step(&eng, &ed, 'g', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);

    /* M-x make-run-phony and M-x make-run-non-phony set initial filter */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "make-run-phony"));
    SUMMA_TEST_ASSERT(strstr(ed.prompt.text, "[Phony]") != nullptr);
    SUMMA_TEST_ASSERT_EQ(3u, ed.mini_cand_count);
    send_key_step(&eng, &ed, 'g', KM_MOD_CTRL);

    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "make-run-non-phony"));
    SUMMA_TEST_ASSERT(strstr(ed.prompt.text, "[Non-Phony]") != nullptr);
    SUMMA_TEST_ASSERT_EQ(2u, ed.mini_cand_count);
    send_key_step(&eng, &ed, 'g', KM_MOD_CTRL);

    /* 2. C-c m v sets Make variable overrides; M-x make-list-vars displays them */
    send_key_step(&eng, &ed, 'c', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'm', 0);
    send_key_step(&eng, &ed, 'v', 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    send_text_step(&eng, &ed, "CONFIG=release");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);

    send_key_step(&eng, &ed, 'c', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'm', 0);
    send_key_step(&eng, &ed, 'v', 0);
    send_text_step(&eng, &ed, "CFLAGS=-O2 -g");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);

    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "make-list-vars"));
    BredBuffer* help_buf = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(help_buf != nullptr && strcmp(help_buf->name, "*help*") == 0);
    SCOPED_CSTR(help_txt, bred_buffer_to_string(help_buf, nullptr)) {
        SUMMA_TEST_ASSERT(strstr(help_txt, "CONFIG=release") != nullptr);
        SUMMA_TEST_ASSERT(strstr(help_txt, "CFLAGS=-O2 -g") != nullptr);
    }

    /* 3. Task run via picker keeps the compile command and directory */
    char set_expr[BRED_PATH_CAP + 64u];
    snprintf(set_expr, sizeof(set_expr), "(bred/set-compile-command! \"echo ORIG_COMPILE\" \"%s\")", root);
    SUMMA_TEST_ASSERT(scm_has(&ed, set_expr, "#t"));
    send_key_step(&eng, &ed, 'c', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'm', 0);
    send_key_step(&eng, &ed, 'r', 0);
    /* Move down to second item: "test" */
    send_key_step(&eng, &ed, 'n', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT(strstr(ed.mini_candidates[ed.mini_cand_index], "test [phony]") != nullptr);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(wait_compile(&ed, 5000u));
    SUMMA_TEST_ASSERT_EQ(0, compile_status(&ed));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile-command)", "echo ORIG_COMPILE"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile-dir)", root));
    SCOPED_CSTR(comp_txt1, bred_buffer_to_string(bred_editor_active_buffer(&ed), nullptr)) {
        SUMMA_TEST_ASSERT(strstr(comp_txt1, "MK_TEST CONFIG=release CFLAGS=-O2 -g") != nullptr);
    }
    SUMMA_TEST_ASSERT_EQ(1u, ed.error_loc_count);

    /* 4. M-RET in picker sets the compile command without running; F7 / C-c c runs it */
    send_key_step(&eng, &ed, 'c', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'm', 0);
    send_key_step(&eng, &ed, 'r', 0);
    send_text_step(&eng, &ed, "bout");
    send_key_step(&eng, &ed, KM_KEY_ENTER, KM_MOD_ALT);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile-command)", "make CONFIG=release 'CFLAGS=-O2 -g' build/out.txt"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile-dir)", root));

    send_key_step(&eng, &ed, KM_KEY_F7, 0);
    SUMMA_TEST_ASSERT(wait_compile(&ed, 5000u));
    SUMMA_TEST_ASSERT_EQ(0, compile_status(&ed));
    SCOPED_CSTR(comp_txt2, bred_buffer_to_string(bred_editor_active_buffer(&ed), nullptr)) {
        SUMMA_TEST_ASSERT(strstr(comp_txt2, "MK_FILE_OUT CONFIG=release") != nullptr);
    }

    /* 5. C-c m c (make-set-compile) + C-c c recompile */
    send_key_step(&eng, &ed, 'c', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'm', 0);
    send_key_step(&eng, &ed, 'c', 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    SUMMA_TEST_ASSERT(strstr(ed.prompt.text, "Make set-compile [All]") != nullptr);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0); /* selects "all" */
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile-command)", "make CONFIG=release 'CFLAGS=-O2 -g' all"));
    send_key_step(&eng, &ed, 'c', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'c', 0);
    SUMMA_TEST_ASSERT(wait_compile(&ed, 5000u));
    SCOPED_CSTR(comp_txt3, bred_buffer_to_string(bred_editor_active_buffer(&ed), nullptr)) {
        SUMMA_TEST_ASSERT(strstr(comp_txt3, "MK_ALL CONFIG=release CFLAGS=-O2 -g") != nullptr);
    }

    /* 6. M-x make-clear-vars and Scheme API */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "make-clear-vars"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-vars)", "()"));

    SUMMA_TEST_ASSERT(eval_is(&ed, "(length (bred/make-targets))", "5"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(length (bred/make-targets \"phony\"))", "3"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(length (bred/make-targets \"file\"))", "2"));

    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-set-var! \"CONFIG=scm\")", "#t"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-set-var! \"CFLAGS\" \"-O3 -Wall\")", "#t"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(length (bred/make-vars))", "2"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-toggle-var! \"CFLAGS\" #f)", "#t"));

    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-set-compile! \"clean\")", "#t"));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile-command)", "make CONFIG=scm clean"));

    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-run! \"all\")", "#t"));
    SUMMA_TEST_ASSERT(wait_compile(&ed, 5000u));
    SUMMA_TEST_ASSERT(scm_has(&ed, "(bred/compile-command)", "make CONFIG=scm clean"));
    SCOPED_CSTR(comp_txt4, bred_buffer_to_string(bred_editor_active_buffer(&ed), nullptr)) {
        SUMMA_TEST_ASSERT(strstr(comp_txt4, "MK_ALL CONFIG=scm CFLAGS=-O0") != nullptr);
    }

    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-clear-vars!)", "#t"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-vars)", "()"));

    char out_txt[192]   = {};
    char build_dir[160] = {};
    snprintf(out_txt, sizeof(out_txt), "%s/build/out.txt", root);
    snprintf(build_dir, sizeof(build_dir), "%s/build", root);
    remove(out_txt);
    rmdir(build_dir);
    remove(src_path);
    remove(mk_path);
    rmdir(root);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_transient_project_dir_soft_association(void) {
    char base[128]       = {};
    char proj_a[160]     = {};
    char proj_a_sub[192] = {};
    char proj_a_mk[224]  = {};
    char proj_a_c[256]   = {};
    char proj_b[160]     = {};
    char proj_b_mk[224]  = {};
    char proj_b_c[224]   = {};
    char plain[160]      = {};
    char plain_sub[192]  = {};
    char plain_txt[256]  = {};

    snprintf(base, sizeof(base), "/tmp/bred_tproj_%ld", (long)getpid());
    snprintf(proj_a, sizeof(proj_a), "%s/projA", base);
    snprintf(proj_a_sub, sizeof(proj_a_sub), "%s/sub", proj_a);
    snprintf(proj_a_mk, sizeof(proj_a_mk), "%s/Makefile", proj_a);
    snprintf(proj_a_c, sizeof(proj_a_c), "%s/a.c", proj_a_sub);
    snprintf(proj_b, sizeof(proj_b), "%s/projB", base);
    snprintf(proj_b_mk, sizeof(proj_b_mk), "%s/Makefile", proj_b);
    snprintf(proj_b_c, sizeof(proj_b_c), "%s/b.c", proj_b);
    snprintf(plain, sizeof(plain), "%s/plain", base);
    snprintf(plain_sub, sizeof(plain_sub), "%s/sub", plain);
    snprintf(plain_txt, sizeof(plain_txt), "%s/p.txt", plain_sub);

    mkdir(base, 0755);
    mkdir(proj_a, 0755);
    mkdir(proj_a_sub, 0755);
    mkdir(proj_b, 0755);
    mkdir(plain, 0755);
    mkdir(plain_sub, 0755);
    write_test_file(proj_a_mk, ".PHONY: alpha\nalpha:\n\t@echo A\n", 31u);
    write_test_file(proj_a_c, "int a(void) { return 1; }\n", 26u);
    write_test_file(proj_b_mk, ".PHONY: beta\nbeta:\n\t@echo B\n", 28u);
    write_test_file(proj_b_c, "int b(void) { return 2; }\n", 26u);
    write_test_file(plain_txt, "hello\n", 6u);

    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 800, 600, 1));
    BredEditor      ed   = {0};
    BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));

    char detected[BRED_PATH_CAP] = {};
    char want[BRED_PATH_CAP + 4] = {};

    /* 1. Dired sets transient project dir; plain buffers softly inherit it, projB resolves to itself */
    SUMMA_TEST_ASSERT(bred_editor_open_file(&ed, plain) != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(in_mode(&ed, "Dired"));
    SUMMA_TEST_ASSERT(strcmp(ed.transient_project_dir, plain) == 0);

    size_t scratch_idx = bred_editor_find_buffer(&ed, "*scratch*");
    SUMMA_TEST_ASSERT(scratch_idx != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(&ed, scratch_idx));
    SUMMA_TEST_ASSERT(bred_project_detect_root(&ed, detected, sizeof(detected)));
    SUMMA_TEST_ASSERT(strcmp(detected, plain) == 0);

    size_t p_idx = bred_editor_open_file(&ed, plain_txt);
    SUMMA_TEST_ASSERT(p_idx != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(strcmp(ed.buffers[p_idx].project_dir, plain) == 0);
    SUMMA_TEST_ASSERT(bred_project_detect_root(&ed, detected, sizeof(detected)));
    SUMMA_TEST_ASSERT(strcmp(detected, plain) == 0);

    size_t b_idx = bred_editor_open_file(&ed, proj_b_c);
    SUMMA_TEST_ASSERT(b_idx != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(strcmp(ed.buffers[b_idx].project_dir, proj_b) == 0);
    SUMMA_TEST_ASSERT(bred_project_detect_root(&ed, detected, sizeof(detected)));
    SUMMA_TEST_ASSERT(strcmp(detected, proj_b) == 0);
    snprintf(want, sizeof(want), "\"%s\"", proj_b_mk);
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-find-makefile)", want));

    /* 2. M-x project-set-transient-dir sets projA; *scratch* inherits projA & finds projA/Makefile */
    send_key_step(&eng, &ed, 'x', KM_MOD_ALT);
    send_text_step(&eng, &ed, "project-set-transient-dir");
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed.mini_mode);
    send_key_step(&eng, &ed, 'a', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'k', KM_MOD_CTRL);
    send_long_text_step(&eng, &ed, proj_a);
    send_key_step(&eng, &ed, KM_KEY_ENTER, 0);
    SUMMA_TEST_ASSERT(strcmp(ed.transient_project_dir, proj_a) == 0);

    SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(&ed, scratch_idx));
    SUMMA_TEST_ASSERT(bred_project_detect_root(&ed, detected, sizeof(detected)));
    SUMMA_TEST_ASSERT(strcmp(detected, proj_a) == 0);
    snprintf(want, sizeof(want), "\"%s\"", proj_a_mk);
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/make-find-makefile)", want));

    /* projB buffer still resolves to projB */
    SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(&ed, b_idx));
    SUMMA_TEST_ASSERT(bred_project_detect_root(&ed, detected, sizeof(detected)));
    SUMMA_TEST_ASSERT(strcmp(detected, proj_b) == 0);

    /* 3. M-x project-clear-transient-dir clears transient dir & soft buffer association, keeps own markers */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "project-clear-transient-dir"));
    SUMMA_TEST_ASSERT(ed.transient_project_dir[0] == '\0');
    SUMMA_TEST_ASSERT(ed.buffers[p_idx].project_dir[0] == '\0');
    SUMMA_TEST_ASSERT(strcmp(ed.buffers[b_idx].project_dir, proj_b) == 0);

    /* Re-associate plain_txt softly via Scheme, then clear and verify soft association clears */
    char out[512]  = {};
    char expr[256] = {};
    snprintf(expr, sizeof(expr), "(bred-project-set-transient-dir! \"%s\")", plain);
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, expr, out, sizeof(out)));
    SUMMA_TEST_ASSERT(strcmp(out, "#t") == 0);
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "(bred-project-transient-dir)", out, sizeof(out)));
    SUMMA_TEST_ASSERT(strstr(out, plain) != nullptr);
    SUMMA_TEST_ASSERT(bred_editor_open_file(&ed, plain_txt) == p_idx);
    SUMMA_TEST_ASSERT(strcmp(ed.buffers[p_idx].project_dir, plain) == 0);
    SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(&ed, scratch_idx));
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "(bred-project-root)", out, sizeof(out)));
    SUMMA_TEST_ASSERT(strstr(out, plain) != nullptr);

    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "(bred-project-clear-transient-dir!)", out, sizeof(out)));
    SUMMA_TEST_ASSERT(strcmp(out, "#t") == 0);
    SUMMA_TEST_ASSERT(ed.transient_project_dir[0] == '\0');
    SUMMA_TEST_ASSERT(ed.buffers[p_idx].project_dir[0] == '\0');

    /* 4. Opening a file inside projA when transient dir is empty establishes projA as transient dir */
    size_t a_idx = bred_editor_open_file(&ed, proj_a_c);
    SUMMA_TEST_ASSERT(a_idx != BRED_INVALID_IDX);
    SUMMA_TEST_ASSERT(strcmp(ed.buffers[a_idx].project_dir, proj_a) == 0);
    SUMMA_TEST_ASSERT(strcmp(ed.transient_project_dir, proj_a) == 0);
    SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(&ed, scratch_idx));
    SUMMA_TEST_ASSERT(bred_project_detect_root(&ed, detected, sizeof(detected)));
    SUMMA_TEST_ASSERT(strcmp(detected, proj_a) == 0);

    remove(plain_txt);
    rmdir(plain_sub);
    rmdir(plain);
    remove(proj_b_c);
    remove(proj_b_mk);
    rmdir(proj_b);
    remove(proj_a_c);
    remove(proj_a_mk);
    rmdir(proj_a_sub);
    rmdir(proj_a);
    rmdir(base);

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

typedef struct {
    KmEngine   eng;
    BredEditor ed;
    bool       ok;
} BredTabTestEnv;

typedef BredTabTestEnv* BredTabTestEnvPtr;

static BredTabTestEnvPtr make_tab_test_env(uint32_t w, uint32_t h) {
    BredTabTestEnvPtr env = calloc(1u, sizeof(*env));
    if (!env)
        return nullptr;
    if (!km_engine_init(&env->eng, w, h, 1u)) {
        free(env);
        return nullptr;
    }
    BredInitOptions opts = {.no_init = true};
    if (!bred_editor_init_with_options(&env->ed, &env->eng, &opts)) {
        km_engine_free(&env->eng);
        free(env);
        return nullptr;
    }
    env->ok = true;
    return env;
}

static void free_tab_test_env(BredTabTestEnvPtr env) {
    if (!env)
        return;
    if (env->ok)
        bred_editor_free(&env->ed);
    km_engine_free(&env->eng);
    free(env);
}

#define SCOPED_BRED_TAB_ENV(var, w, h) \
    SUMMA_TEST_SCOPED_VALUE(BredTabTestEnvPtr, var, make_tab_test_env((w), (h)), free_tab_test_env)

typedef KmDrawList* BredTabDrawListPtr;

static BredTabDrawListPtr make_tab_draw_list(void) {
    KmDrawList* dl = calloc(1u, sizeof(*dl));
    if (dl)
        km_draw_init(dl);
    return dl;
}

static void free_tab_draw_list(BredTabDrawListPtr dl) {
    if (!dl)
        return;
    km_draw_free(dl);
    free(dl);
}

#define SCOPED_BRED_DRAW_LIST(var) \
    SUMMA_TEST_SCOPED_VALUE(BredTabDrawListPtr, var, make_tab_draw_list(), free_tab_draw_list)

static bool tab_test_draw_list_has_text(const KmDrawList* dl, const char* needle) {
    for (size_t i = 0u; i < dl->count; ++i) {
        if (dl->cmds[i].kind == KM_CMD_TEXT) {
            const char* txt = km_draw_cmd_text_ptr(dl, &dl->cmds[i]);
            if (txt && strstr(txt, needle) != nullptr)
                return true;
        }
    }
    return false;
}

static void tab_test_send_key(BredEditor* ed, int key, uint32_t mods) {
    KmInputState in      = {0};
    in.mods              = mods;
    in.keys_pressed[key] = true;
    in.keys_down[key]    = true;
    bred_editor_update(ed, &in);
}

static void tab_test_click(BredEditor* ed, float x, float y, int button) {
    KmInputState in          = {0};
    in.mouse_x               = x;
    in.mouse_y               = y;
    in.mouse_pressed[button] = true;
    in.mouse_down[button]    = true;
    in.mouse_clicks[button]  = 1u;
    bred_editor_update(ed, &in);
}

static void test_multi_buffer_tab_bar_and_navigation(void) {
    SCOPED_BRED_TAB_ENV(env, 600u, 400u) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;

        /* 1. Tab rendering bounds, badges, non-overlapping rects, and non-zero viewport origin */
        size_t alpha_idx = bred_editor_find_or_create_buffer(ed, "alpha.c");
        SUMMA_TEST_ASSERT(alpha_idx != BRED_INVALID_IDX);
        SUMMA_TEST_ASSERT(bred_buffer_set_text(&ed->buffers[alpha_idx], "line0\nline1\nline2 hello\nline3\n"));
        ed->buffers[alpha_idx].dirty = true;
        SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(ed, alpha_idx));

        SCOPED_BRED_DRAW_LIST(dl) {
            SUMMA_TEST_ASSERT(dl != nullptr);
            KmRect vp = {10.0f, 20.0f, 600.0f, 400.0f};
            bred_editor_render_to_list(ed, &env->eng, dl, vp);

            KmRect bar = {0};
            SUMMA_TEST_ASSERT(bred_tab_bar_rect(ed, &bar));
            SUMMA_TEST_ASSERT(bar.x == 10.0f && bar.y == 20.0f && bar.w == 600.0f && bar.h >= 24.0f);
            SUMMA_TEST_ASSERT(ed->panes[0].rect.y == bar.y + bar.h);

            float prev_right = bar.x;
            for (size_t i = 0u; i < ed->buffer_count; ++i) {
                BredTabRect tr = {0};
                SUMMA_TEST_ASSERT(bred_tab_bar_item_rect(ed, i, &tr));
                SUMMA_TEST_ASSERT(tr.visible);
                SUMMA_TEST_ASSERT(tr.rect.x >= prev_right - 0.01f);
                SUMMA_TEST_ASSERT(tr.rect.y >= bar.y && tr.rect.y + tr.rect.h <= bar.y + bar.h + 0.01f);
                SUMMA_TEST_ASSERT(tr.close_rect.x >= tr.rect.x &&
                                  tr.close_rect.x + tr.close_rect.w <= tr.rect.x + tr.rect.w + 0.01f);
                SUMMA_TEST_ASSERT(tr.close_rect.y >= tr.rect.y &&
                                  tr.close_rect.y + tr.close_rect.h <= tr.rect.y + tr.rect.h + 0.01f);
                prev_right = tr.rect.x + tr.rect.w;
                if (i == alpha_idx) {
                    SUMMA_TEST_ASSERT(tr.active);
                    SUMMA_TEST_ASSERT(tr.modified);
                } else {
                    SUMMA_TEST_ASSERT(!tr.active);
                }
            }
            SUMMA_TEST_ASSERT(tab_test_draw_list_has_text(dl, "*scratch*"));
            SUMMA_TEST_ASSERT(tab_test_draw_list_has_text(dl, "*messages*"));
            SUMMA_TEST_ASSERT(tab_test_draw_list_has_text(dl, "alpha.c"));
            SUMMA_TEST_ASSERT(tab_test_draw_list_has_text(dl, "*"));
        }

        /* 2. Keymap parsing & C-Tab / C-S-Tab cycling (including read-only *messages* and BRED_BUF_TERM) */
        BredKeyStroke st_next = {0};
        BredKeyStroke st_prev = {0};
        SUMMA_TEST_ASSERT(bred_key_parse_stroke("C-Tab", &st_next));
        SUMMA_TEST_ASSERT_EQ(KM_KEY_TAB, st_next.key);
        SUMMA_TEST_ASSERT_EQ(KM_MOD_CTRL, st_next.mods);
        SUMMA_TEST_ASSERT(bred_key_parse_stroke("C-S-Tab", &st_prev));
        SUMMA_TEST_ASSERT_EQ(KM_KEY_TAB, st_prev.key);
        SUMMA_TEST_ASSERT_EQ(KM_MOD_CTRL | KM_MOD_SHIFT, st_prev.mods);
        SUMMA_TEST_ASSERT_EQ_STR("next-tab",
                                 bred_keymap_lookup_single(ed->binds, ed->bind_count, KM_KEY_TAB, KM_MOD_CTRL));
        SUMMA_TEST_ASSERT_EQ_STR(
            "previous-tab",
            bred_keymap_lookup_single(ed->binds, ed->bind_count, KM_KEY_TAB, KM_MOD_CTRL | KM_MOD_SHIFT));
        SUMMA_TEST_ASSERT_EQ_STR("indent-for-tab-command",
                                 bred_keymap_lookup_single(ed->binds, ed->bind_count, KM_KEY_TAB, 0u));

        /* Start at *scratch* (0), cycle forward through *messages* (1, read-only), alpha.c (2), wrap to 0 */
        SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(ed, 0u));
        tab_test_send_key(ed, KM_KEY_TAB, KM_MOD_CTRL);
        SUMMA_TEST_ASSERT_EQ_STR("*messages*", bred_editor_active_buffer(ed)->name);
        SUMMA_TEST_ASSERT(bred_editor_active_buffer(ed)->read_only);
        tab_test_send_key(ed, KM_KEY_TAB, KM_MOD_CTRL);
        SUMMA_TEST_ASSERT_EQ_STR("alpha.c", bred_editor_active_buffer(ed)->name);
        tab_test_send_key(ed, KM_KEY_TAB, KM_MOD_CTRL);
        SUMMA_TEST_ASSERT_EQ_STR("*scratch*", bred_editor_active_buffer(ed)->name);

        /* Cycle backward wraps around to alpha.c -> *messages* -> *scratch* */
        tab_test_send_key(ed, KM_KEY_TAB, KM_MOD_CTRL | KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT_EQ_STR("alpha.c", bred_editor_active_buffer(ed)->name);
        tab_test_send_key(ed, KM_KEY_TAB, KM_MOD_CTRL | KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT_EQ_STR("*messages*", bred_editor_active_buffer(ed)->name);

        /* C-Tab and C-S-Tab escape BRED_BUF_TERM; close-tab closes *terminal* cleanly */
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "term"));
        SUMMA_TEST_ASSERT_EQ(BRED_BUF_TERM, bred_editor_active_buffer(ed)->kind);
        tab_test_send_key(ed, KM_KEY_TAB, KM_MOD_CTRL);
        SUMMA_TEST_ASSERT_EQ_STR("*scratch*", bred_editor_active_buffer(ed)->name);
        tab_test_send_key(ed, KM_KEY_TAB, KM_MOD_CTRL | KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT_EQ_STR("*terminal*", bred_editor_active_buffer(ed)->name);
        tab_test_send_key(ed, KM_KEY_TAB, KM_MOD_CTRL | KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT_EQ_STR("alpha.c", bred_editor_active_buffer(ed)->name);
        SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(ed, bred_editor_find_buffer(ed, "*terminal*")));
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "close-tab"));
        SUMMA_TEST_ASSERT_EQ(BRED_INVALID_IDX, bred_editor_find_buffer(ed, "*terminal*"));

        /* 3. Scheme bindings: bred/next-tab!, bred/previous-tab!, bred/close-tab! */
        char out[128] = {0};
        SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(ed, 0u));
        SUMMA_TEST_ASSERT(bred_editor_eval_cstr(ed, "(bred/next-tab!)", out, sizeof(out)));
        SUMMA_TEST_ASSERT_EQ_STR("*messages*", bred_editor_active_buffer(ed)->name);
        SUMMA_TEST_ASSERT(bred_editor_eval_cstr(ed, "(bred/previous-tab!)", out, sizeof(out)));
        SUMMA_TEST_ASSERT_EQ_STR("*scratch*", bred_editor_active_buffer(ed)->name);
        SUMMA_TEST_ASSERT(bred_editor_eval_cstr(ed, "(bred/create-buffer! \"scm-tab\")", out, sizeof(out)));
        SUMMA_TEST_ASSERT(bred_editor_eval_cstr(ed, "(bred/switch-buffer! \"scm-tab\")", out, sizeof(out)));
        SUMMA_TEST_ASSERT_EQ_STR("scm-tab", bred_editor_active_buffer(ed)->name);
        SUMMA_TEST_ASSERT(bred_editor_eval_cstr(ed, "(bred/close-tab!)", out, sizeof(out)));
        SUMMA_TEST_ASSERT_EQ(BRED_INVALID_IDX, bred_editor_find_buffer(ed, "scm-tab"));

        /* 4. Mouse left-click switching, close button X closing, middle-click closing, dirty confirm */
        ed->has_viewport_bounds = true;
        ed->viewport_bounds     = (KmRect){0.0f, 0.0f, 600.0f, 400.0f};
        size_t beta_idx         = bred_editor_find_or_create_buffer(ed, "beta.c");
        size_t gamma_idx        = bred_editor_find_or_create_buffer(ed, "gamma.c");
        SUMMA_TEST_ASSERT(beta_idx != BRED_INVALID_IDX && gamma_idx != BRED_INVALID_IDX);
        bred_editor_ensure_layout(ed);
        SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(ed, 0u));

        BredTabRect beta_tr = {0};
        SUMMA_TEST_ASSERT(bred_tab_bar_item_rect(ed, beta_idx, &beta_tr));
        tab_test_click(ed, beta_tr.rect.x + 16.0f, beta_tr.rect.y + beta_tr.rect.h * 0.5f, KM_MOUSE_LEFT);
        SUMMA_TEST_ASSERT_EQ_STR("beta.c", bred_editor_active_buffer(ed)->name);

        /* Left-click close X on beta.c */
        SUMMA_TEST_ASSERT(bred_tab_bar_item_rect(ed, beta_idx, &beta_tr));
        tab_test_click(ed,
                       beta_tr.close_rect.x + beta_tr.close_rect.w * 0.5f,
                       beta_tr.close_rect.y + beta_tr.close_rect.h * 0.5f,
                       KM_MOUSE_LEFT);
        SUMMA_TEST_ASSERT_EQ(BRED_INVALID_IDX, bred_editor_find_buffer(ed, "beta.c"));

        /* Middle-click closes gamma.c */
        gamma_idx = bred_editor_find_buffer(ed, "gamma.c");
        SUMMA_TEST_ASSERT(gamma_idx != BRED_INVALID_IDX);
        BredTabRect gamma_tr = {0};
        SUMMA_TEST_ASSERT(bred_tab_bar_item_rect(ed, gamma_idx, &gamma_tr));
        tab_test_click(ed, gamma_tr.rect.x + 16.0f, gamma_tr.rect.y + gamma_tr.rect.h * 0.5f, KM_MOUSE_MIDDLE);
        SUMMA_TEST_ASSERT_EQ(BRED_INVALID_IDX, bred_editor_find_buffer(ed, "gamma.c"));

        /* Dirty file-backed buffer prompts BRED_MINI_CONFIRM_KILL on close and closes on 'y' */
        size_t file_idx = bred_editor_find_or_create_buffer(ed, "unsaved.c");
        SUMMA_TEST_ASSERT(file_idx != BRED_INVALID_IDX);
        snprintf(ed->buffers[file_idx].path, sizeof(ed->buffers[file_idx].path), "/tmp/bred_unsaved_tab_test.c");
        ed->buffers[file_idx].dirty = true;
        SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(ed, file_idx));
        BredTabRect file_tr = {0};
        SUMMA_TEST_ASSERT(bred_tab_bar_item_rect(ed, file_idx, &file_tr));
        SUMMA_TEST_ASSERT(file_tr.visible && file_tr.close_rect.w > 0.0f);
        tab_test_click(ed,
                       file_tr.close_rect.x + file_tr.close_rect.w * 0.5f,
                       file_tr.close_rect.y + file_tr.close_rect.h * 0.5f,
                       KM_MOUSE_LEFT);
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_CONFIRM_KILL, ed->mini_mode);
        SUMMA_TEST_ASSERT(bred_editor_find_buffer(ed, "unsaved.c") != BRED_INVALID_IDX);
        KmInputState confirm_y  = {0};
        confirm_y.text_input[0] = 'y';
        confirm_y.text_len      = 1u;
        bred_editor_update(ed, &confirm_y);
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed->mini_mode);
        SUMMA_TEST_ASSERT_EQ(BRED_INVALID_IDX, bred_editor_find_buffer(ed, "unsaved.c"));

        /* 5. Mouse-to-line & gutter click alignment with tab bar present */
        alpha_idx = bred_editor_find_buffer(ed, "alpha.c");
        SUMMA_TEST_ASSERT(alpha_idx != BRED_INVALID_IDX);
        SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(ed, alpha_idx));
        ed->buffers[alpha_idx].dirty = false;
        ed->panes[0].scroll_line     = 0u;
        ed->panes[0].scroll_col      = 0u;
        SCOPED_BRED_DRAW_LIST(dl_align) {
            bred_editor_render_to_list(ed, &env->eng, dl_align, ed->viewport_bounds);
        }
        KmRect bar_align = {0};
        SUMMA_TEST_ASSERT(bred_tab_bar_rect(ed, &bar_align));
        SUMMA_TEST_ASSERT(ed->panes[0].rect.y == bar_align.y + bar_align.h);

        /* Click line 2, col 4 inside pane text area */
        float text_x = ed->panes[0].rect.x + ed->panes[0].gutter_w + 8.0f;
        float text_y = ed->panes[0].rect.y + 4.0f;
        tab_test_click(ed, text_x + 4.0f * 12.0f, text_y + 2.0f * 18.0f + 6.0f, KM_MOUSE_LEFT);
        SUMMA_TEST_ASSERT_EQ(2u, ed->panes[0].cursor_line);
        SUMMA_TEST_ASSERT_EQ(4u, ed->panes[0].cursor_col);

        /* Click gutter on line 3 (1-based) -> breakpoint lands on exact line 3 */
        tab_test_click(ed, ed->panes[0].rect.x + 8.0f, text_y + 2.0f * 18.0f + 6.0f, KM_MOUSE_LEFT);
        SUMMA_TEST_ASSERT(eval_is(ed, "(cdr (assq 'line (car (dbg/breakpoints))))", "3"));

        /* Clicking the tab bar does not move pane cursor or toggle breakpoints */
        tab_test_click(ed, bar_align.x + bar_align.w - 10.0f, bar_align.y + bar_align.h * 0.5f, KM_MOUSE_LEFT);
        SUMMA_TEST_ASSERT_EQ(2u, ed->panes[0].cursor_line);
        SUMMA_TEST_ASSERT_EQ(4u, ed->panes[0].cursor_col);
        SUMMA_TEST_ASSERT(eval_is(ed, "(length (dbg/breakpoints))", "1"));

        /* 6. Overflow horizontal scrolling & truncation across 16 long-named buffers */
        for (int i = 0; i < 16; ++i) {
            char bname[BRED_NAME_CAP];
            snprintf(bname, sizeof(bname), "very_long_source_module_name_%02d.c", i);
            SUMMA_TEST_ASSERT(bred_editor_find_or_create_buffer(ed, bname) != BRED_INVALID_IDX);
        }
        size_t last_idx = ed->buffer_count - 1u;
        SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(ed, last_idx));
        bred_editor_ensure_layout(ed);

        KmRect left_btn  = {0};
        KmRect right_btn = {0};
        SUMMA_TEST_ASSERT(bred_tab_bar_scroll_buttons(ed, &left_btn, &right_btn));
        SUMMA_TEST_ASSERT(ed->tab_bar_scroll_x > 0.0f);

        BredTabRect last_tr = {0};
        SUMMA_TEST_ASSERT(bred_tab_bar_item_rect(ed, last_idx, &last_tr));
        SUMMA_TEST_ASSERT(last_tr.visible);
        SUMMA_TEST_ASSERT(last_tr.rect.w <= 200.01f);
        SUMMA_TEST_ASSERT(last_tr.rect.x >= left_btn.x + left_btn.w - 0.01f);
        SUMMA_TEST_ASSERT(last_tr.rect.x + last_tr.rect.w <= right_btn.x + 0.01f);

        SCOPED_BRED_DRAW_LIST(dl_ovf) {
            bred_editor_render_to_list(ed, &env->eng, dl_ovf, ed->viewport_bounds);
            SUMMA_TEST_ASSERT(tab_test_draw_list_has_text(dl_ovf, "..."));
        }

        /* Clicking left scroll button and wheel scrolling shift tab_bar_scroll_x without scrolling the pane */
        float  scroll_before      = ed->tab_bar_scroll_x;
        size_t pane_scroll_before = ed->panes[0].scroll_line;
        tab_test_click(ed, left_btn.x + left_btn.w * 0.5f, left_btn.y + left_btn.h * 0.5f, KM_MOUSE_LEFT);
        SUMMA_TEST_ASSERT(ed->tab_bar_scroll_x < scroll_before);
        SUMMA_TEST_ASSERT_EQ(pane_scroll_before, ed->panes[0].scroll_line);

        float        scroll_after_btn = ed->tab_bar_scroll_x;
        KmInputState wheel            = {0};
        wheel.mouse_x                 = bar_align.x + bar_align.w * 0.5f;
        wheel.mouse_y                 = bar_align.y + bar_align.h * 0.5f;
        wheel.scroll_y                = -1.0f;
        bred_editor_update(ed, &wheel);
        SUMMA_TEST_ASSERT(ed->tab_bar_scroll_x > scroll_after_btn);
        SUMMA_TEST_ASSERT_EQ(pane_scroll_before, ed->panes[0].scroll_line);
    }
}

static void tab_test_mouse(BredEditor* ed, float x, float y, bool pressed, bool down) {
    KmInputState in                 = {0};
    in.mouse_x                      = x;
    in.mouse_y                      = y;
    in.mouse_pressed[KM_MOUSE_LEFT] = pressed;
    in.mouse_down[KM_MOUSE_LEFT]    = down;
    in.mouse_clicks[KM_MOUSE_LEFT]  = pressed ? 1u : 0u;
    bred_editor_update(ed, &in);
}

/* Presses the named buffer's tab, drags it to (x, y), and leaves the button held. */
static void tab_test_drag_to(BredEditor* ed, const char* name, float x, float y) {
    BredTabRect tr = {0};
    SUMMA_TEST_ASSERT(bred_tab_bar_item_rect(ed, bred_editor_find_buffer(ed, name), &tr));
    const float tx = tr.rect.x + 16.0f;
    const float ty = tr.rect.y + tr.rect.h * 0.5f;
    tab_test_mouse(ed, tx, ty, true, true);
    tab_test_mouse(ed, tx + 2.0f, ty + 1.0f, false, true);
    SUMMA_TEST_ASSERT(!ed->tab_drag_active); /* under the threshold it is still a click */
    tab_test_mouse(ed, x, y, false, true);
}

static const BredPane* tab_test_pane_by_id(const BredEditor* ed, size_t id) {
    for (size_t i = 0u; i < ed->pane_count; ++i) {
        if (ed->panes[i].id == id)
            return &ed->panes[i];
    }
    return nullptr;
}

static bool tab_test_has_translucent_rect(const KmDrawList* dl, KmRect r) {
    for (size_t i = 0u; i < dl->count; ++i) {
        const KmDrawCmd* c = &dl->cmds[i];
        if (c->kind == KM_CMD_RECT && c->color.a > 0u && c->color.a < 255u && c->as.rect.rect.x == r.x &&
            c->as.rect.rect.y == r.y && c->as.rect.rect.w == r.w && c->as.rect.rect.h == r.h)
            return true;
    }
    return false;
}

static void test_tab_drag_splits_panes(void) {
    SCOPED_BRED_TAB_ENV(env, 600u, 400u) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed          = &env->ed;
        ed->has_viewport_bounds = true;
        ed->viewport_bounds     = (KmRect){0.0f, 0.0f, 600.0f, 400.0f};
        SUMMA_TEST_ASSERT(bred_editor_find_or_create_buffer(ed, "beta.c") != BRED_INVALID_IDX);
        SUMMA_TEST_ASSERT(bred_editor_find_or_create_buffer(ed, "gamma.c") != BRED_INVALID_IDX);
        SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(ed, 0u));
        bred_editor_ensure_layout(ed);
        SUMMA_TEST_ASSERT_EQ(1u, ed->pane_count);
        const BredPane p0    = ed->panes[0];
        const float    mid_y = p0.rect.y + p0.rect.h * 0.5f;

        /* A plain click on a tab still switches and starts no drag */
        BredTabRect beta_tr = {0};
        SUMMA_TEST_ASSERT(bred_tab_bar_item_rect(ed, bred_editor_find_buffer(ed, "beta.c"), &beta_tr));
        tab_test_mouse(ed, beta_tr.rect.x + 16.0f, beta_tr.rect.y + 4.0f, true, true);
        tab_test_mouse(ed, beta_tr.rect.x + 16.0f, beta_tr.rect.y + 4.0f, false, false);
        SUMMA_TEST_ASSERT_EQ_STR("beta.c", bred_editor_active_buffer(ed)->name);
        SUMMA_TEST_ASSERT(!ed->tab_drag_active);
        SUMMA_TEST_ASSERT_EQ(1u, ed->pane_count);
        SUMMA_TEST_ASSERT(bred_editor_switch_to_buffer_idx(ed, 0u));

        /* Each edge strip and the center are recognized, and the highlight covers that part of the pane */
        tab_test_drag_to(ed, "gamma.c", p0.rect.x + 8.0f, mid_y);
        SUMMA_TEST_ASSERT(ed->tab_drag_active);
        SUMMA_TEST_ASSERT_EQ(p0.id, ed->tab_drop_pane_id);
        SUMMA_TEST_ASSERT_EQ(BRED_DROP_LEFT, ed->tab_drop_zone);
        KmRect hl = {0};
        SUMMA_TEST_ASSERT(bred_editor_tab_drop_rect(ed, &hl));
        SUMMA_TEST_ASSERT(hl.x == p0.rect.x && hl.w == p0.rect.w * 0.5f && hl.h == p0.rect.h);
        SCOPED_BRED_DRAW_LIST(dl) {
            bred_editor_render_to_list(ed, &env->eng, dl, ed->viewport_bounds);
            SUMMA_TEST_ASSERT(bred_editor_tab_drop_rect(ed, &hl));
            SUMMA_TEST_ASSERT(tab_test_has_translucent_rect(dl, hl));
        }
        tab_test_mouse(ed, p0.rect.x + p0.rect.w - 8.0f, mid_y, false, true);
        SUMMA_TEST_ASSERT_EQ(BRED_DROP_RIGHT, ed->tab_drop_zone);
        SUMMA_TEST_ASSERT(bred_editor_tab_drop_rect(ed, &hl));
        SUMMA_TEST_ASSERT(hl.x == p0.rect.x + p0.rect.w * 0.5f);
        tab_test_mouse(ed, p0.rect.x + p0.rect.w * 0.5f, p0.rect.y + 6.0f, false, true);
        SUMMA_TEST_ASSERT_EQ(BRED_DROP_TOP, ed->tab_drop_zone);
        tab_test_mouse(ed, p0.rect.x + p0.rect.w * 0.5f, p0.rect.y + p0.rect.h - 6.0f, false, true);
        SUMMA_TEST_ASSERT_EQ(BRED_DROP_BOTTOM, ed->tab_drop_zone);
        tab_test_mouse(ed, p0.rect.x + p0.rect.w * 0.5f, mid_y, false, true);
        SUMMA_TEST_ASSERT_EQ(BRED_DROP_CENTER, ed->tab_drop_zone);
        SUMMA_TEST_ASSERT(bred_editor_tab_drop_rect(ed, &hl));
        SUMMA_TEST_ASSERT(hl.x == p0.rect.x && hl.y == p0.rect.y && hl.w == p0.rect.w && hl.h == p0.rect.h);

        /* ESC cancels: nothing changes on release */
        tab_test_send_key(ed, KM_KEY_ESCAPE, 0u);
        SUMMA_TEST_ASSERT(!ed->tab_drag_active);
        SUMMA_TEST_ASSERT(!bred_editor_tab_drop_rect(ed, &hl));
        tab_test_mouse(ed, p0.rect.x + p0.rect.w - 8.0f, mid_y, false, false);
        SUMMA_TEST_ASSERT_EQ(1u, ed->pane_count);

        /* Dropping outside every pane (back on the tab bar) cancels */
        KmRect bar = {0};
        SUMMA_TEST_ASSERT(bred_tab_bar_rect(ed, &bar));
        tab_test_drag_to(ed, "gamma.c", bar.x + bar.w - 20.0f, bar.y + bar.h * 0.5f);
        SUMMA_TEST_ASSERT_EQ(BRED_DROP_NONE, ed->tab_drop_zone);
        tab_test_mouse(ed, bar.x + bar.w - 20.0f, bar.y + bar.h * 0.5f, false, false);
        SUMMA_TEST_ASSERT_EQ(1u, ed->pane_count);
        SUMMA_TEST_ASSERT(!ed->tab_drag_active);

        /* Right drop splits side by side with the dragged buffer on the right */
        tab_test_drag_to(ed, "gamma.c", p0.rect.x + p0.rect.w - 8.0f, mid_y);
        tab_test_mouse(ed, p0.rect.x + p0.rect.w - 8.0f, mid_y, false, false);
        SUMMA_TEST_ASSERT_EQ(2u, ed->pane_count);
        SUMMA_TEST_ASSERT(!ed->tab_drag_active);
        bred_editor_ensure_layout(ed);
        const BredPane* left  = tab_test_pane_by_id(ed, p0.id);
        const BredPane* right = bred_editor_active_pane(ed);
        SUMMA_TEST_ASSERT(left && right && right->id != p0.id);
        SUMMA_TEST_ASSERT_EQ_STR("gamma.c", ed->buffers[right->buffer_idx].name);
        SUMMA_TEST_ASSERT_EQ_STR("*scratch*", ed->buffers[left->buffer_idx].name); /* the drag undid the press */
        SUMMA_TEST_ASSERT(right->rect.x > left->rect.x);
        SUMMA_TEST_ASSERT(right->rect.y == left->rect.y);
        const size_t right_id = right->id;

        /* Top drop on the right pane stacks the dragged buffer above it */
        const KmRect rr = right->rect;
        tab_test_drag_to(ed, "beta.c", rr.x + rr.w * 0.5f, rr.y + 6.0f);
        SUMMA_TEST_ASSERT_EQ(right_id, ed->tab_drop_pane_id);
        tab_test_mouse(ed, rr.x + rr.w * 0.5f, rr.y + 6.0f, false, false);
        SUMMA_TEST_ASSERT_EQ(3u, ed->pane_count);
        bred_editor_ensure_layout(ed);
        const BredPane* top    = bred_editor_active_pane(ed);
        const BredPane* bottom = tab_test_pane_by_id(ed, right_id);
        SUMMA_TEST_ASSERT(top && bottom);
        SUMMA_TEST_ASSERT_EQ_STR("beta.c", ed->buffers[top->buffer_idx].name);
        SUMMA_TEST_ASSERT_EQ_STR("gamma.c", ed->buffers[bottom->buffer_idx].name);
        SUMMA_TEST_ASSERT(top->rect.y < bottom->rect.y);
        SUMMA_TEST_ASSERT(top->rect.x == bottom->rect.x);

        /* Center drop on the bottom pane switches its buffer without splitting */
        const KmRect br = bottom->rect;
        tab_test_drag_to(ed, "*scratch*", br.x + br.w * 0.5f, br.y + br.h * 0.5f);
        tab_test_mouse(ed, br.x + br.w * 0.5f, br.y + br.h * 0.5f, false, false);
        SUMMA_TEST_ASSERT_EQ(3u, ed->pane_count);
        bottom = tab_test_pane_by_id(ed, right_id);
        SUMMA_TEST_ASSERT_EQ_STR("*scratch*", ed->buffers[bottom->buffer_idx].name);
        SUMMA_TEST_ASSERT_EQ_STR("beta.c", ed->buffers[top->buffer_idx].name);
        SUMMA_TEST_ASSERT_EQ(right_id, bred_editor_active_pane(ed)->id);
    }
}

static void test_bred_fallback_font_preserved_across_zoom_and_scheme_api(void) {
    SCOPED_BRED_ENG(eng, 800u, 600u)
    SCOPED_BRED_ED(ed, eng) {
        SUMMA_TEST_ASSERT(eng != nullptr && ed != nullptr);
        SUMMA_TEST_ASSERT(bred_editor_load_font(ed, eng, "komodo/tests/data/test_mono.ttf", 16.0f));
        const KmFont* f0 = km_font_get(&eng->fonts, ed->font_id);
        SUMMA_TEST_ASSERT(f0 != nullptr);
        SUMMA_TEST_ASSERT_EQ(0u, f0->fallback_count);

        char out[256] = {0};
        SUMMA_TEST_ASSERT(bred_editor_eval_cstr(
            ed, "(bred/add-fallback-font! \"komodo/tests/data/test_mono.ttf\")", out, sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "#t") != nullptr);
        SUMMA_TEST_ASSERT_EQ(1u, km_font_get(&eng->fonts, ed->font_id)->fallback_count);

        /* Text scale increase reloads primary font and must preserve attached fallbacks */
        send_key_step(eng, ed, '=', KM_MOD_GUI);
        SUMMA_TEST_ASSERT(fabsf(ed->font_size - 18.0f) < 0.01f);
        SUMMA_TEST_ASSERT_EQ(1u, km_font_get(&eng->fonts, ed->font_id)->fallback_count);
    }
}

static bool span_text_has_kind(const char* text, const BredSpanList* spans, const char* needle, BredTokKind kind) {
    size_t nlen = strlen(needle);
    for (size_t i = 0; i < spans->count; ++i) {
        if (spans->items[i].kind != kind || spans->items[i].len != nlen)
            continue;
        if (memcmp(text + spans->items[i].start, needle, nlen) == 0)
            return true;
    }
    return false;
}

/* More built-in language modes, as bred/lisp/modes defines them in an editor. */
static void test_builtin_modes_extended(BredEditor* ed) {
    SUMMA_TEST_ASSERT(ed != nullptr);
    /* Extensions & basenames */
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_CLOJURE, detect(ed, "core.clj", "src/core.clj"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_CLOJURE, detect(ed, "app.cljs", "app.cljs"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_CLOJURE, detect(ed, "bb.edn", "bb.edn"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_RUST, detect(ed, "lib.rs", "src/lib.rs"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_GO, detect(ed, "main.go", "cmd/main.go"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_TYPESCRIPT, detect(ed, "app.ts", "app.ts"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_TYPESCRIPT, detect(ed, "view.tsx", "view.tsx"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_JAVASCRIPT, detect(ed, "index.js", "index.js"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_JAVASCRIPT, detect(ed, "mod.mjs", "mod.mjs"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_HTML, detect(ed, "index.html", "index.html"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_HTML, detect(ed, "icon.svg", "icon.svg"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_CSS, detect(ed, "main.css", "main.css"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_CSS, detect(ed, "theme.scss", "theme.scss"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_JSON, detect(ed, "data.json", "data.json"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_JSON, detect(ed, "log.jsonl", "log.jsonl"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_JSON, detect(ed, "tsconfig.jsonc", "tsconfig.jsonc"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_YAML, detect(ed, "ci.yml", ".github/workflows/ci.yml"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_YAML, detect(ed, "cfg.yaml", "cfg.yaml"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_TOML, detect(ed, "Cargo.toml", "Cargo.toml"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_SHELL, detect(ed, "run.sh", "scripts/run.sh"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_SHELL, detect(ed, ".bashrc", ".bashrc"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_MAKEFILE, detect(ed, "Makefile", "Makefile"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_MAKEFILE, detect(ed, "rules.mk", "rules.mk"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_BAZEL, detect(ed, "WORKSPACE.bazel", "WORKSPACE.bazel"));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_C, detect(ed, "main.cpp", "main.cpp"));

    /* Shebang detection for extensionless scripts */
    const char* sh_bang   = "#!/usr/bin/env bash";
    const char* bb_bang   = "#!/usr/bin/env bb";
    const char* node_bang = "#!/usr/bin/env -S node --experimental";
    const char* tsx_bang  = "#!/usr/bin/env tsx";
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_SHELL, detect_content(ed, "setup", sh_bang));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_CLOJURE, detect_content(ed, "task", bb_bang));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_JAVASCRIPT, detect_content(ed, "cli", node_bang));
    SUMMA_TEST_ASSERT_EQ(BRED_MODE_TYPESCRIPT, detect_content(ed, "tool", tsx_bang));

    /* Names, aliases, line comments */
    BredMajorMode parsed = BRED_MODE_FUNDAMENTAL;
    SUMMA_TEST_ASSERT(bred_mode_from_name("clj", &parsed) && parsed == BRED_MODE_CLOJURE);
    SUMMA_TEST_ASSERT(bred_mode_from_name("rs", &parsed) && parsed == BRED_MODE_RUST);
    SUMMA_TEST_ASSERT(bred_mode_from_name("golang", &parsed) && parsed == BRED_MODE_GO);
    SUMMA_TEST_ASSERT(bred_mode_from_name("ts", &parsed) && parsed == BRED_MODE_TYPESCRIPT);
    SUMMA_TEST_ASSERT(bred_mode_from_name("js", &parsed) && parsed == BRED_MODE_JAVASCRIPT);
    SUMMA_TEST_ASSERT(bred_mode_from_name("svg", &parsed) && parsed == BRED_MODE_HTML);
    SUMMA_TEST_ASSERT(bred_mode_from_name("scss", &parsed) && parsed == BRED_MODE_CSS);
    SUMMA_TEST_ASSERT(bred_mode_from_name("jsonc", &parsed) && parsed == BRED_MODE_JSON);
    SUMMA_TEST_ASSERT(bred_mode_from_name("yml", &parsed) && parsed == BRED_MODE_YAML);
    SUMMA_TEST_ASSERT(bred_mode_from_name("toml", &parsed) && parsed == BRED_MODE_TOML);
    SUMMA_TEST_ASSERT(bred_mode_from_name("bash", &parsed) && parsed == BRED_MODE_SHELL);
    SUMMA_TEST_ASSERT(bred_mode_from_name("make", &parsed) && parsed == BRED_MODE_MAKEFILE);
    SUMMA_TEST_ASSERT_EQ_STR("Rust", bred_mode_name(BRED_MODE_RUST));
    SUMMA_TEST_ASSERT_EQ_STR("// ", bred_modes_line_comment(&ed->modes, BRED_MODE_RUST));
    SUMMA_TEST_ASSERT_EQ_STR("# ", bred_modes_line_comment(&ed->modes, BRED_MODE_SHELL));
    SUMMA_TEST_ASSERT_EQ_STR("<!-- ", bred_modes_line_comment(&ed->modes, BRED_MODE_HTML));
    SUMMA_TEST_ASSERT_EQ_STR("; ", bred_modes_line_comment(&ed->modes, BRED_MODE_CLOJURE));

    SCOPED_SPAN_LIST(spans) {
        /* Clojure */
        BredLexState st  = {0};
        const char*  clj = "(defn ^:private greet [x] (println :ok #_skip \"hi";
        mode_line(ed, BRED_MODE_CLOJURE, clj, strlen(clj), &st, &spans);
        SUMMA_TEST_ASSERT(in_region(st));
        SUMMA_TEST_ASSERT(span_text_has_kind(clj, &spans, "defn", BRED_TOK_KEYWORD));
        SUMMA_TEST_ASSERT(span_text_has_kind(clj, &spans, ":ok", BRED_TOK_CONSTANT));
        SUMMA_TEST_ASSERT(span_text_has_kind(clj, &spans, "println", BRED_TOK_BUILTIN));
        SUMMA_TEST_ASSERT(span_text_has_kind(clj, &spans, "^:private", BRED_TOK_PREPROC));
        SUMMA_TEST_ASSERT(span_text_has_kind(clj, &spans, "#_", BRED_TOK_COMMENT));

        /* Rust: usize suffix, nested comments, raw strings, lifetime vs char, macro */
        st              = (BredLexState){0};
        const char* rs0 = "/* outer /* inner */ still */";
        mode_line(ed, BRED_MODE_RUST, rs0, strlen(rs0), &st, &spans);
        SUMMA_TEST_ASSERT_EQ(0u, st.block_comment_depth);
        const char* rs1 = "fn f<'a>(n: usize) -> char { println!(\"{}\", 10usize); let c = 'x'; let s = r#\"open";
        mode_line(ed, BRED_MODE_RUST, rs1, strlen(rs1), &st, &spans);
        SUMMA_TEST_ASSERT(in_region(st));
        SUMMA_TEST_ASSERT(span_text_has_kind(rs1, &spans, "'a", BRED_TOK_TYPE));
        SUMMA_TEST_ASSERT(span_text_has_kind(rs1, &spans, "'x'", BRED_TOK_STRING));
        SUMMA_TEST_ASSERT(span_text_has_kind(rs1, &spans, "10usize", BRED_TOK_NUMBER));
        SUMMA_TEST_ASSERT(span_text_has_kind(rs1, &spans, "println!", BRED_TOK_BUILTIN));
        {
            /* r#" needs "# to end it: a lone quote does not. */
            BredLexState probe = st;
            mode_line(ed, BRED_MODE_RUST, "still\"", 6u, &probe, &spans);
            SUMMA_TEST_ASSERT(in_region(probe));
        }
        const char* rs2 = "inside\"#; }";
        mode_line(ed, BRED_MODE_RUST, rs2, strlen(rs2), &st, &spans);
        SUMMA_TEST_ASSERT(!in_region(st));

        /* Go: multi-line backtick raw string */
        st              = (BredLexState){0};
        const char* go1 = "func main() { s := `line1";
        mode_line(ed, BRED_MODE_GO, go1, strlen(go1), &st, &spans);
        SUMMA_TEST_ASSERT(in_region(st));
        SUMMA_TEST_ASSERT(span_text_has_kind(go1, &spans, "func", BRED_TOK_KEYWORD));
        const char* go2 = "line2`; println(len(s), nil) }";
        mode_line(ed, BRED_MODE_GO, go2, strlen(go2), &st, &spans);
        SUMMA_TEST_ASSERT(!in_region(st));
        SUMMA_TEST_ASSERT(span_text_has_kind(go2, &spans, "len", BRED_TOK_BUILTIN));
        SUMMA_TEST_ASSERT(span_text_has_kind(go2, &spans, "nil", BRED_TOK_CONSTANT));

        /* TS vs JS: interface keyword only in TS */
        st                 = (BredLexState){0};
        const char* ts_src = "interface Foo { x: number }";
        mode_line(ed, BRED_MODE_TYPESCRIPT, ts_src, strlen(ts_src), &st, &spans);
        SUMMA_TEST_ASSERT(span_text_has_kind(ts_src, &spans, "interface", BRED_TOK_KEYWORD));
        SUMMA_TEST_ASSERT(span_text_has_kind(ts_src, &spans, "number", BRED_TOK_TYPE));
        st = (BredLexState){0};
        mode_line(ed, BRED_MODE_JAVASCRIPT, ts_src, strlen(ts_src), &st, &spans);
        SUMMA_TEST_ASSERT(!span_text_has_kind(ts_src, &spans, "interface", BRED_TOK_KEYWORD));

        /* HTML: multi-line comment and multi-line tag */
        st             = (BredLexState){0};
        const char* h1 = "<!-- start";
        mode_line(ed, BRED_MODE_HTML, h1, strlen(h1), &st, &spans);
        SUMMA_TEST_ASSERT_EQ(1u, st.block_comment_depth);
        const char* h2 = "end --> <a";
        mode_line(ed, BRED_MODE_HTML, h2, strlen(h2), &st, &spans);
        SUMMA_TEST_ASSERT(span_text_has_kind(h2, &spans, "end -->", BRED_TOK_COMMENT)); /* the comment ends... */
        SUMMA_TEST_ASSERT(in_region(st));                                               /* ...and a tag opens */
        SUMMA_TEST_ASSERT(span_text_has_kind(h2, &spans, "a", BRED_TOK_KEYWORD));
        const char* h3 = "  href=\"/x\">hi</a>";
        mode_line(ed, BRED_MODE_HTML, h3, strlen(h3), &st, &spans);
        SUMMA_TEST_ASSERT(!in_region(st));
        SUMMA_TEST_ASSERT(span_text_has_kind(h3, &spans, "href", BRED_TOK_BUILTIN));
        SUMMA_TEST_ASSERT(span_text_has_kind(h3, &spans, "\"/x\"", BRED_TOK_STRING));

        /* CSS */
        st              = (BredLexState){0};
        const char* css = "@media screen { .btn { color: #ff00aa; width: 100vw !important; --g: 1px; } }";
        mode_line(ed, BRED_MODE_CSS, css, strlen(css), &st, &spans);
        SUMMA_TEST_ASSERT(span_text_has_kind(css, &spans, "@media", BRED_TOK_PREPROC));
        SUMMA_TEST_ASSERT(span_text_has_kind(css, &spans, ".btn", BRED_TOK_TYPE));
        SUMMA_TEST_ASSERT(span_text_has_kind(css, &spans, "#ff00aa", BRED_TOK_CONSTANT));
        SUMMA_TEST_ASSERT(span_text_has_kind(css, &spans, "100vw", BRED_TOK_NUMBER));
        SUMMA_TEST_ASSERT(span_text_has_kind(css, &spans, "!important", BRED_TOK_KEYWORD));
        SUMMA_TEST_ASSERT(span_text_has_kind(css, &spans, "--g", BRED_TOK_BUILTIN));

        /* JSON / JSONC */
        st              = (BredLexState){0};
        const char* jsn = "{\"name\": \"bred\", \"ok\": true} // note";
        mode_line(ed, BRED_MODE_JSON, jsn, strlen(jsn), &st, &spans);
        SUMMA_TEST_ASSERT(span_text_has_kind(jsn, &spans, "\"name\"", BRED_TOK_TYPE));
        SUMMA_TEST_ASSERT(span_text_has_kind(jsn, &spans, "\"bred\"", BRED_TOK_STRING));
        SUMMA_TEST_ASSERT(span_text_has_kind(jsn, &spans, "true", BRED_TOK_CONSTANT));
        SUMMA_TEST_ASSERT(span_text_has_kind(jsn, &spans, "// note", BRED_TOK_COMMENT));

        /* YAML */
        st             = (BredLexState){0};
        const char* y1 = "---";
        mode_line(ed, BRED_MODE_YAML, y1, strlen(y1), &st, &spans);
        SUMMA_TEST_ASSERT(span_text_has_kind(y1, &spans, "---", BRED_TOK_PREPROC));
        const char* y2 = "defaults: &def true";
        mode_line(ed, BRED_MODE_YAML, y2, strlen(y2), &st, &spans);
        SUMMA_TEST_ASSERT(span_text_has_kind(y2, &spans, "defaults", BRED_TOK_KEYWORD));
        SUMMA_TEST_ASSERT(span_text_has_kind(y2, &spans, "&def", BRED_TOK_TYPE));
        SUMMA_TEST_ASSERT(span_text_has_kind(y2, &spans, "true", BRED_TOK_CONSTANT));

        /* TOML */
        st             = (BredLexState){0};
        const char* t1 = "[package]";
        mode_line(ed, BRED_MODE_TOML, t1, strlen(t1), &st, &spans);
        SUMMA_TEST_ASSERT(span_text_has_kind(t1, &spans, "[package]", BRED_TOK_PREPROC));
        const char* t2 = "desc = \"\"\"open";
        mode_line(ed, BRED_MODE_TOML, t2, strlen(t2), &st, &spans);
        SUMMA_TEST_ASSERT(in_region(st));
        SUMMA_TEST_ASSERT(span_text_has_kind(t2, &spans, "desc", BRED_TOK_KEYWORD));
        const char* t3 = "close\"\"\"";
        mode_line(ed, BRED_MODE_TOML, t3, strlen(t3), &st, &spans);
        SUMMA_TEST_ASSERT(!in_region(st));

        /* Shell */
        st             = (BredLexState){0};
        const char* s0 = "#!/usr/bin/env bash";
        mode_line(ed, BRED_MODE_SHELL, s0, strlen(s0), &st, &spans);
        SUMMA_TEST_ASSERT(span_text_has_kind(s0, &spans, s0, BRED_TOK_PREPROC));
        const char* s1 = "MSG='multi";
        mode_line(ed, BRED_MODE_SHELL, s1, strlen(s1), &st, &spans);
        SUMMA_TEST_ASSERT(in_region(st));
        SUMMA_TEST_ASSERT(span_text_has_kind(s1, &spans, "MSG", BRED_TOK_TYPE));
        const char* s2 = "end'; echo $MSG";
        mode_line(ed, BRED_MODE_SHELL, s2, strlen(s2), &st, &spans);
        SUMMA_TEST_ASSERT(!in_region(st));
        SUMMA_TEST_ASSERT(span_text_has_kind(s2, &spans, "echo", BRED_TOK_BUILTIN));
        SUMMA_TEST_ASSERT(span_text_has_kind(s2, &spans, "$MSG", BRED_TOK_BUILTIN));

        /* Makefile */
        st             = (BredLexState){0};
        const char* m1 = ".PHONY: all";
        mode_line(ed, BRED_MODE_MAKEFILE, m1, strlen(m1), &st, &spans);
        SUMMA_TEST_ASSERT(span_text_has_kind(m1, &spans, ".PHONY", BRED_TOK_PREPROC));
        const char* m2 = "\t@echo \"$(NAME) $@\"";
        mode_line(ed, BRED_MODE_MAKEFILE, m2, strlen(m2), &st, &spans);
        SUMMA_TEST_ASSERT(span_text_has_kind(m2, &spans, "$(NAME)", BRED_TOK_BUILTIN));
        SUMMA_TEST_ASSERT(span_text_has_kind(m2, &spans, "$@", BRED_TOK_BUILTIN));

        /* Markdown YAML frontmatter */
        st              = (BredLexState){0};
        const char* fm0 = "---";
        const char* fm1 = "title: \"Ursinia\"";
        const char* fm2 = "draft: false";
        const char* fm3 = "# yaml comment";
        const char* fm4 = "---";
        const char* fm5 = "# Heading";
        const char* fm6 = "---";
        mode_line(ed, BRED_MODE_MARKDOWN, fm0, strlen(fm0), &st, &spans);
        SUMMA_TEST_ASSERT(in_region(st));
        SUMMA_TEST_ASSERT(span_text_has_kind(fm0, &spans, fm0, BRED_TOK_PREPROC));
        mode_line(ed, BRED_MODE_MARKDOWN, fm1, strlen(fm1), &st, &spans);
        SUMMA_TEST_ASSERT(span_text_has_kind(fm1, &spans, "title", BRED_TOK_KEYWORD));
        SUMMA_TEST_ASSERT(span_text_has_kind(fm1, &spans, "\"Ursinia\"", BRED_TOK_STRING));
        mode_line(ed, BRED_MODE_MARKDOWN, fm2, strlen(fm2), &st, &spans);
        SUMMA_TEST_ASSERT(span_text_has_kind(fm2, &spans, "false", BRED_TOK_CONSTANT));
        mode_line(ed, BRED_MODE_MARKDOWN, fm3, strlen(fm3), &st, &spans);
        SUMMA_TEST_ASSERT(span_text_has_kind(fm3, &spans, fm3, BRED_TOK_COMMENT));
        SUMMA_TEST_ASSERT(!span_text_has_kind(fm3, &spans, fm3, BRED_TOK_KEYWORD));
        mode_line(ed, BRED_MODE_MARKDOWN, fm4, strlen(fm4), &st, &spans);
        SUMMA_TEST_ASSERT(!in_region(st));
        SUMMA_TEST_ASSERT(span_text_has_kind(fm4, &spans, fm4, BRED_TOK_PREPROC));
        mode_line(ed, BRED_MODE_MARKDOWN, fm5, strlen(fm5), &st, &spans);
        SUMMA_TEST_ASSERT(span_text_has_kind(fm5, &spans, fm5, BRED_TOK_KEYWORD));
        mode_line(ed, BRED_MODE_MARKDOWN, fm6, strlen(fm6), &st, &spans);
        SUMMA_TEST_ASSERT(!in_region(st)); /* front matter is on the first line only */

        /* Blank line 0 prevents line 1 '---' from entering frontmatter */
        st = (BredLexState){0};
        mode_line(ed, BRED_MODE_MARKDOWN, "", 0u, &st, &spans);
        SUMMA_TEST_ASSERT(!in_region(st));
        mode_line(ed, BRED_MODE_MARKDOWN, fm0, strlen(fm0), &st, &spans);
        SUMMA_TEST_ASSERT(!in_region(st));
        SUMMA_TEST_ASSERT(!span_text_has_kind(fm0, &spans, fm0, BRED_TOK_PREPROC));
    }
}

static void test_syntax_highlighting_extended_languages(void) {
    SCOPED_SYN_EDITOR(seng, sed) {
        test_builtin_modes_extended(sed);
    }
    /* M-x <lang>-mode commands and incremental syntax cache invalidation */
    SUMMA_TEST_SCOPED_VALUE(ScopedKmEnginePtr, eng, syn_make_engine(), syn_destroy_engine)
    SUMMA_TEST_SCOPED_VALUE(ScopedBredEditorPtr, ed, syn_make_editor(eng), syn_destroy_editor) {
        SUMMA_TEST_ASSERT(eng != nullptr && ed != nullptr);
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "rust-mode"));
        SUMMA_TEST_ASSERT_EQ(BRED_MODE_RUST, bred_editor_active_buffer(ed)->mode);
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "clojure-mode"));
        SUMMA_TEST_ASSERT_EQ(BRED_MODE_CLOJURE, bred_editor_active_buffer(ed)->mode);
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "typescript-mode"));
        SUMMA_TEST_ASSERT_EQ(BRED_MODE_TYPESCRIPT, bred_editor_active_buffer(ed)->mode);
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "makefile-mode"));
        SUMMA_TEST_ASSERT_EQ(BRED_MODE_MAKEFILE, bred_editor_active_buffer(ed)->mode);

        BredBuffer* buf = bred_editor_active_buffer(ed);
        buf->mode       = BRED_MODE_RUST;
        SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "let s = r#\"hello\nfn inner() {}\n\"#;\nlet x = 1;"));
        const BredSpanList* l1 = bred_syntax_cache_get_line(buf, 1u);
        SUMMA_TEST_ASSERT(l1 != nullptr && span_has_kind(l1, BRED_TOK_STRING));
        SUMMA_TEST_ASSERT(bred_buffer_replace_range(buf, 0u, 8u, 0u, 11u, "\"", 1u, true));
        const BredSpanList* l1_after = bred_syntax_cache_get_line(buf, 1u);
        SUMMA_TEST_ASSERT(l1_after != nullptr && span_has_kind(l1_after, BRED_TOK_STRING));
        SUMMA_TEST_ASSERT(bred_buffer_replace_range(buf, 0u, 8u, 0u, 9u, "1; //", 5u, true));
        const BredSpanList* l1_code = bred_syntax_cache_get_line(buf, 1u);
        SUMMA_TEST_ASSERT(l1_code != nullptr && span_has_kind(l1_code, BRED_TOK_KEYWORD));

        buf->mode = BRED_MODE_HTML;
        SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "<!-- open\n<div>x</div>\n-->\n<p>ok</p>"));
        const BredSpanList* hl1 = bred_syntax_cache_get_line(buf, 1u);
        SUMMA_TEST_ASSERT(hl1 != nullptr && span_has_kind(hl1, BRED_TOK_COMMENT));
        SUMMA_TEST_ASSERT(bred_buffer_replace_range(buf, 0u, 0u, 0u, 9u, "<!-- ok -->", 11u, true));
        const BredSpanList* hl1_after = bred_syntax_cache_get_line(buf, 1u);
        SUMMA_TEST_ASSERT(hl1_after != nullptr && span_has_kind(hl1_after, BRED_TOK_KEYWORD));

        /* Incremental cache invalidation for Markdown YAML frontmatter */
        buf->mode = BRED_MODE_MARKDOWN;
        SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "---\n# yaml comment\n---\n# Real Heading"));
        const BredSpanList* ml1 = bred_syntax_cache_get_line(buf, 1u);
        SUMMA_TEST_ASSERT(ml1 != nullptr && span_has_kind(ml1, BRED_TOK_COMMENT));
        SUMMA_TEST_ASSERT(bred_buffer_replace_range(buf, 0u, 0u, 0u, 3u, "intro", 5u, true));
        const BredSpanList* ml1_after = bred_syntax_cache_get_line(buf, 1u);
        SUMMA_TEST_ASSERT(ml1_after != nullptr && span_has_kind(ml1_after, BRED_TOK_KEYWORD));

        /* xref markdown indexer skips YAML frontmatter comments */
        SUMMA_TEST_ASSERT(
            eval_is(ed,
                    "(map (lambda (d) (vector-ref d 0)) (bred/index-symbols \"Markdown\""
                    " \"---\\ntitle: Doc\\n# yaml comment\\n---\\n# Real Heading\\n\" \"doc.md\" \"doc.md\"))",
                    "(\"Real Heading\")"));
    }
}

static void test_shift_tab_dedent(void) {
    SCOPED_BRED_ENG(eng, 800u, 600u)
    SCOPED_BRED_ED(ed, eng) {
        SUMMA_TEST_ASSERT(eng != nullptr && ed != nullptr);
        BredPane*   ap  = bred_editor_active_pane(ed);
        BredBuffer* buf = bred_editor_active_buffer(ed);
        SUMMA_TEST_ASSERT(ap != nullptr && buf != nullptr);

        /* 1. Single-line fundamental mode (2-space step) */
        buf->mode = BRED_MODE_FUNDAMENTAL;
        bred_buffer_set_text(buf, "    hello");
        buf->cursor_line = 0;
        buf->cursor_col  = 6;
        bred_editor_sync_pane_from_buf(ed);
        send_key_step(eng, ed, KM_KEY_TAB, KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT_EQ_STR("  hello", buf->lines[0].text);
        SUMMA_TEST_ASSERT_EQ(4u, buf->cursor_col);
        send_key_step(eng, ed, KM_KEY_TAB, KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT_EQ_STR("hello", buf->lines[0].text);
        SUMMA_TEST_ASSERT_EQ(2u, buf->cursor_col);

        /* Odd leading spaces snap to the 2-space stop */
        bred_buffer_set_text(buf, "   odd");
        buf->cursor_line = 0;
        buf->cursor_col  = 5;
        bred_editor_sync_pane_from_buf(ed);
        send_key_step(eng, ed, KM_KEY_TAB, KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT_EQ_STR("  odd", buf->lines[0].text);
        SUMMA_TEST_ASSERT_EQ(4u, buf->cursor_col);
        send_key_step(eng, ed, KM_KEY_TAB, KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT_EQ_STR("odd", buf->lines[0].text);
        SUMMA_TEST_ASSERT_EQ(2u, buf->cursor_col);

        /* 2. Leading tabs drop one tab per press */
        bred_buffer_set_text(buf, "\t\tfoo");
        buf->cursor_line = 0;
        buf->cursor_col  = 3;
        bred_editor_sync_pane_from_buf(ed);
        send_key_step(eng, ed, KM_KEY_TAB, KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT_EQ_STR("\tfoo", buf->lines[0].text);
        SUMMA_TEST_ASSERT_EQ(2u, buf->cursor_col);
        send_key_step(eng, ed, KM_KEY_TAB, KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT_EQ_STR("foo", buf->lines[0].text);
        SUMMA_TEST_ASSERT_EQ(1u, buf->cursor_col);

        /* 3. Column-0 clean no-op does not dirty buffer or ring bell */
        bred_buffer_set_text(buf, "hello");
        buf->cursor_line   = 0;
        buf->cursor_col    = 2;
        buf->dirty         = false;
        ed->bell_triggered = false;
        bred_editor_sync_pane_from_buf(ed);
        send_key_step(eng, ed, KM_KEY_TAB, KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT_EQ_STR("hello", buf->lines[0].text);
        SUMMA_TEST_ASSERT(!buf->dirty);
        SUMMA_TEST_ASSERT(!ed->bell_triggered);

        /* 4. C mode 4-space step */
        buf->mode = BRED_MODE_C;
        bred_buffer_set_text(buf, "int f(void) {\n    if (1) {\n        return 1;\n      }\n}\n");
        buf->cursor_line = 2;
        buf->cursor_col  = 10;
        bred_editor_sync_pane_from_buf(ed);
        send_key_step(eng, ed, KM_KEY_TAB, KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT_EQ_STR("    return 1;", buf->lines[2].text);
        SUMMA_TEST_ASSERT_EQ(6u, buf->cursor_col);
        send_key_step(eng, ed, KM_KEY_TAB, KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT_EQ_STR("return 1;", buf->lines[2].text);
        SUMMA_TEST_ASSERT_EQ(2u, buf->cursor_col);

        buf->cursor_line = 3;
        buf->cursor_col  = 7;
        bred_editor_sync_pane_from_buf(ed);
        send_key_step(eng, ed, KM_KEY_TAB, KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT_EQ_STR("    }", buf->lines[3].text);
        SUMMA_TEST_ASSERT_EQ(5u, buf->cursor_col);
        send_key_step(eng, ed, KM_KEY_TAB, KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT_EQ_STR("}", buf->lines[3].text);
        SUMMA_TEST_ASSERT_EQ(1u, buf->cursor_col);

        /* 5. Multi-line active region excludes trailing line at col 0, keeps selection, atomic undo */
        buf->mode = BRED_MODE_FUNDAMENTAL;
        bred_buffer_set_text(buf, "    a\n    b\n    c");
        ap->mark_active  = true;
        ap->mark_line    = 0;
        ap->mark_col     = 4;
        buf->cursor_line = 2;
        buf->cursor_col  = 0;
        bred_editor_sync_pane_from_buf(ed);
        send_key_step(eng, ed, KM_KEY_TAB, KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT_EQ_STR("  a", buf->lines[0].text);
        SUMMA_TEST_ASSERT_EQ_STR("  b", buf->lines[1].text);
        SUMMA_TEST_ASSERT_EQ_STR("    c", buf->lines[2].text);
        SUMMA_TEST_ASSERT(ap->mark_active);
        SUMMA_TEST_ASSERT_EQ(0u, ap->mark_line);
        SUMMA_TEST_ASSERT_EQ(2u, ap->mark_col);
        SUMMA_TEST_ASSERT_EQ(2u, buf->cursor_line);
        SUMMA_TEST_ASSERT_EQ(0u, buf->cursor_col);

        send_key_step(eng, ed, KM_KEY_TAB, KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT_EQ_STR("a", buf->lines[0].text);
        SUMMA_TEST_ASSERT_EQ_STR("b", buf->lines[1].text);
        SUMMA_TEST_ASSERT_EQ_STR("    c", buf->lines[2].text);
        SUMMA_TEST_ASSERT(ap->mark_active);
        SUMMA_TEST_ASSERT_EQ(0u, ap->mark_col);

        SUMMA_TEST_ASSERT(bred_buffer_undo(buf));
        SUMMA_TEST_ASSERT_EQ_STR("  a", buf->lines[0].text);
        SUMMA_TEST_ASSERT_EQ_STR("  b", buf->lines[1].text);
        SUMMA_TEST_ASSERT_EQ_STR("    c", buf->lines[2].text);
        SUMMA_TEST_ASSERT(bred_buffer_undo(buf));
        SUMMA_TEST_ASSERT_EQ_STR("    a", buf->lines[0].text);
        SUMMA_TEST_ASSERT_EQ_STR("    b", buf->lines[1].text);
        SUMMA_TEST_ASSERT_EQ_STR("    c", buf->lines[2].text);

        /* 6. Read-only buffer refuses dedent and rings bell */
        ap->mark_active = false;
        bred_buffer_set_text(buf, "    locked");
        buf->cursor_line   = 0;
        buf->cursor_col    = 4;
        buf->read_only     = true;
        ed->bell_triggered = false;
        bred_editor_sync_pane_from_buf(ed);
        send_key_step(eng, ed, KM_KEY_TAB, KM_MOD_SHIFT);
        SUMMA_TEST_ASSERT_EQ_STR("    locked", buf->lines[0].text);
        SUMMA_TEST_ASSERT(ed->bell_triggered);
    }
}

/* Leaf ids of the ordinary (non-docked) area, in layout order. */
static size_t main_leaves(BredSplitNode** root, size_t* ids, size_t cap) {
    return bred_split_collect_order(*bred_split_main(root), ids, cap);
}

static void test_split_tree_docking(void) {
    BredSplitNode* root = bred_split_make_leaf(1u);
    SUMMA_TEST_ASSERT(bred_split_dock(&root, BRED_SIDE_RIGHT, 2u));
    SUMMA_TEST_ASSERT(bred_split_dock(&root, BRED_SIDE_TOP, 3u));
    SUMMA_TEST_ASSERT(!bred_split_dock(&root, BRED_SIDE_NONE, 4u));

    size_t ids[8] = {0};
    SUMMA_TEST_ASSERT_EQ(3u, bred_split_collect_order(root, ids, 8u));
    SUMMA_TEST_ASSERT_EQ(3u, ids[0]);
    SUMMA_TEST_ASSERT_EQ(1u, ids[1]);
    SUMMA_TEST_ASSERT_EQ(2u, ids[2]);
    SUMMA_TEST_ASSERT_EQ(1u, main_leaves(&root, ids, 8u));

    /* Splitting, balancing and collapsing the main area leaves the docked leaves where they are. */
    SUMMA_TEST_ASSERT(bred_split_leaf(root, 1u, BRED_SPLIT_BELOW, 5u));
    SUMMA_TEST_ASSERT_EQ(2u, main_leaves(&root, ids, 8u));
    SUMMA_TEST_ASSERT_EQ(5u, ids[1]);
    BredPane panes[]                                   = {{.id = 1u}, {.id = 2u}, {.id = 3u}, {.id = 5u}};
    bred_split_dock_node(root, BRED_SIDE_RIGHT)->ratio = 0.95f; /* narrower than an ordinary split allows */
    bred_split_balance(*bred_split_main(&root));
    bred_split_layout(root, (KmRect){0.0f, 0.0f, 1000.0f, 600.0f}, panes, 4u);
    SUMMA_TEST_ASSERT(fabsf(1000.0f - panes[2].rect.w) < 0.5f);
    SUMMA_TEST_ASSERT(fabsf(50.0f - panes[1].rect.w) < 1.5f);
    SUMMA_TEST_ASSERT(fabsf(950.0f - panes[1].rect.x) < 1.5f);
    SUMMA_TEST_ASSERT(fabsf(panes[0].rect.h - panes[3].rect.h) < 1.5f);

    SUMMA_TEST_ASSERT(bred_split_keep_only(bred_split_main(&root), 5u));
    SUMMA_TEST_ASSERT_EQ(3u, bred_split_collect_order(root, ids, 8u));

    /* Deleting a docked leaf removes its dock and nothing else. */
    size_t fallback = 0;
    SUMMA_TEST_ASSERT(bred_split_delete_leaf(&root, 2u, &fallback));
    SUMMA_TEST_ASSERT(bred_split_dock_node(root, BRED_SIDE_RIGHT) == nullptr);
    SUMMA_TEST_ASSERT(bred_split_dock_node(root, BRED_SIDE_TOP) != nullptr);
    SUMMA_TEST_ASSERT_EQ(2u, bred_split_collect_order(root, ids, 8u));
    bred_split_free(root);
}

static void test_scheme_window_api(void) {
    SCOPED_BRED_TAB_ENV(env, 1000u, 700u) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;

        SUMMA_TEST_ASSERT(eval_is(ed, "(equal? (bred/window-list) (list (bred/selected-window)))", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (define w1 (bred/selected-window)) (bred/split! \"right\"))", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (define w2 (cadr (bred/window-list))) #t)", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(equal? (bred/window-list) (list w1 w2))", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(= w1 (bred/selected-window))", "#t"));

        /* Another window's buffer can change without selecting it. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/set-window-buffer! w2 \"notes\")", "#t"));
        SUMMA_TEST_ASSERT(
            eval_is(ed, "(list (bred/window-buffer) (bred/window-buffer w2))", "(\"*scratch*\" \"notes\")"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/select-window! w2)", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/buffer-name)", "\"notes\""));
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(let ((a (bred/window-size w1)) (b (bred/window-size)))"
                                  " (and (> (car a) 10) (> (cdr a) 10) (<= (abs (- (car a) (car b))) 1)))",
                                  "#t"));

        /* Side windows open without taking focus, at the size asked for. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (define side (bred/display-buffer \"panel\" #:side 'right #:size 24))"
                                  " (list (= w2 (bred/selected-window)) (bred/window-buffer side)"
                                  "  (car (bred/window-size side))))",
                                  "(#t \"panel\" 24)"));
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (define low (bred/display-buffer \"log\" #:side 'bottom #:size 6))"
                                  " (cdr (bred/window-size low)))",
                                  "6"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(equal? (bred/window-list) (list w1 w2 side low))", "#t"));
        /* One window per side: the next buffer replaces the first. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(= low (bred/display-buffer \"log2\" #:side 'bottom))", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/window-buffer low)", "\"log2\""));

        /* They survive splits, rotation, balancing and delete-other-windows in the main area. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/split! \"below\")", "#t"));
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "balance-windows"));
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "rotate-window"));
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "swap-window"));
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "transpose-frame"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(car (bred/window-size side))", "24"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/delete-other-windows!)", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(equal? (bred/window-list) (list w2 side low))", "#t"));

        /* The last ordinary window cannot go, and a side window cannot fill the frame. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(list (bred/delete-window! w2) (bred/delete-other-windows! side))", "(#f #f)"));

        /* Buffers opened, and splits made, from a side window go to the main area. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (bred/select-window! side) (bred/switch-buffer! \"main.txt\"))", "#t"));
        SUMMA_TEST_ASSERT(
            eval_is(ed, "(list (= w2 (bred/selected-window)) (bred/window-buffer side))", "(#t \"panel\")"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (bred/select-window! side) (bred/split! \"right\"))", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(= w2 (bred/selected-window))", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/delete-other-windows!)", "#t"));

        /* Killing the buffer, or deleting the window from anywhere, closes a side window. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (bred/kill-buffer! \"panel\") (length (bred/window-list)))", "2"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (bred/select-window! low) (bred/delete-window!))", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(equal? (bred/window-list) (list (bred/selected-window) ))", "#t"));

        char out[256] = {0};
        SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(ed, "(bred/select-window! 9999)", out, sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "no such window") != nullptr);
        SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(ed, "(bred/display-buffer \"x\" #:side 'middle)", out, sizeof(out)));
        SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(ed, "(bred/display-buffer \"x\" #:size 0)", out, sizeof(out)));
        SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(ed, "(bred/display-buffer \"x\" #:nope 1)", out, sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "#:nope") != nullptr);
        SUMMA_TEST_ASSERT_EQ(1u, ed->pane_count);
    }
}

static void test_scheme_popup(void) {
    SCOPED_BRED_TAB_ENV(env, 800u, 600u) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed   = &env->ed;
        KmRect      item = {0};

        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (define picked '())"
                                  " (define (menu) (bred/popup '(\"alpha\" \"beta\" \"gamma\")"
                                  "  #:on-select (lambda (i) (set! picked (cons i picked)))))"
                                  " (menu))",
                                  "#t"));
        SCOPED_BRED_DRAW_LIST(dl) {
            bred_editor_render_to_list(ed, &env->eng, dl, (KmRect){0.0f, 0.0f, 800.0f, 600.0f});
            SUMMA_TEST_ASSERT(tab_test_draw_list_has_text(dl, "beta"));
        }

        /* Arrows wrap; RET picks and closes. */
        tab_test_send_key(ed, KM_KEY_UP, 0);
        SUMMA_TEST_ASSERT(bred_popup_active(ed));
        tab_test_send_key(ed, KM_KEY_ENTER, 0);
        SUMMA_TEST_ASSERT(!bred_popup_active(ed));
        SUMMA_TEST_ASSERT(eval_is(ed, "picked", "(2)"));

        /* A click picks the row under it. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(menu)", "#t"));
        SUMMA_TEST_ASSERT(bred_popup_item_rect(ed, 1u, &item));
        tab_test_click(ed, item.x + 4.0f, item.y + 4.0f, KM_MOUSE_LEFT);
        SUMMA_TEST_ASSERT(!bred_popup_active(ed));
        SUMMA_TEST_ASSERT(eval_is(ed, "picked", "(1 2)"));

        /* C-g cancels. Any other key closes it and still reaches the editor. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(menu)", "#t"));
        tab_test_send_key(ed, 'g', KM_MOD_CTRL);
        SUMMA_TEST_ASSERT(!bred_popup_active(ed));
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (menu) (bred/set-buffer-text! \"abc\") (bred/set-point! 1 0))", "#t"));
        tab_test_send_key(ed, 'e', KM_MOD_CTRL);
        SUMMA_TEST_ASSERT(!bred_popup_active(ed));
        SUMMA_TEST_ASSERT(eval_is(ed, "(list (bred/point-col) picked)", "(3 (1 2))"));

        /* It stays inside the frame at the bottom, and an item past the visible rows has no rectangle. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/set-buffer-text! (make-string 200 #\\newline)) (bred/goto-line! 200)"
                                  " (bred/popup (map number->string (list 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16))))",
                                  "#t"));
        SCOPED_BRED_DRAW_LIST(dl) {
            bred_editor_render_to_list(ed, &env->eng, dl, (KmRect){0.0f, 0.0f, 800.0f, 600.0f});
        }
        SUMMA_TEST_ASSERT(bred_popup_item_rect(ed, 0u, &item));
        SUMMA_TEST_ASSERT(item.y >= 0.0f);
        SUMMA_TEST_ASSERT(!bred_popup_item_rect(ed, 15u, &item));

        /* Without #:on-select it is plain text; it can sit over a window, and dies with it. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (define side (bred/display-buffer \"p\" #:side 'left #:size 20))"
                                  " (bred/popup '(\"docs\") #:at side))",
                                  "#t"));
        SUMMA_TEST_ASSERT(bred_popup_item_rect(ed, 0u, &item));
        SUMMA_TEST_ASSERT(item.x < 260.0f);
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/delete-window! side)", "#t"));
        SUMMA_TEST_ASSERT(!bred_popup_active(ed));

        /* A callback may open the next popup; its errors reach the echo area. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(bred/popup '(\"next\") #:on-select (lambda (i)"
                                  " (bred/popup '(\"boom\") #:on-select (lambda (i) (error \"kaboom\")))))",
                                  "#t"));
        tab_test_send_key(ed, KM_KEY_ENTER, 0);
        SUMMA_TEST_ASSERT(bred_popup_active(ed));
        tab_test_send_key(ed, KM_KEY_ENTER, 0);
        SUMMA_TEST_ASSERT(!bred_popup_active(ed));
        SUMMA_TEST_ASSERT(strstr(ed->echo, "kaboom") != nullptr);

        /* An empty list closes whatever is open. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (menu) (bred/popup '()))", "#f"));
        SUMMA_TEST_ASSERT(!bred_popup_active(ed));
        char out[256] = {0};
        SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(ed, "(bred/popup '(1 2))", out, sizeof(out)));
        SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(ed, "(bred/popup '(\"a\") #:at 'nowhere)", out, sizeof(out)));
        SUMMA_TEST_ASSERT(eval_is(ed, "(menu)", "#t")); /* freed while open */
    }
}

/* Center of the character at (line, col) of the active, unscrolled window. */
static void click_char(BredEditor* ed, const BredPane* pane, size_t line, size_t col) {
    const BredBuffer*       buf = &ed->buffers[pane->buffer_idx];
    const BredGutterMetrics gm  = bred_editor_gutter_metrics(ed, buf);
    tab_test_click(ed,
                   pane->rect.x + gm.gutter_w + 8.0f + ((float)col + 0.5f) * gm.char_w,
                   pane->rect.y + bred_pane_top_inset(ed, pane, buf) + 4.0f + ((float)line + 0.5f) * gm.line_h,
                   KM_MOUSE_LEFT);
}

static void test_scheme_buttons_and_status_lines(void) {
    SCOPED_BRED_TAB_ENV(env, 800u, 600u) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (define hits '()) (define (hit x) (lambda () (set! hits (cons x hits))))"
                                  " (bred/set-buffer-text! \"go [one] end\\nsecond\\nthird\")"
                                  " (bred/add-button! 1 3 8 (hit 'one))"
                                  " (bred/add-button! 3 0 #f (hit 'three)))",
                                  "#t"));
        const BredPane* pane = &ed->panes[0];
        click_char(ed, pane, 0u, 2u);
        click_char(ed, pane, 0u, 8u);
        click_char(ed, pane, 1u, 0u);
        click_char(ed, pane, 9u, 0u); /* below the last line */
        SUMMA_TEST_ASSERT(eval_is(ed, "hits", "()"));
        click_char(ed, pane, 0u, 3u);
        click_char(ed, pane, 0u, 7u);
        click_char(ed, pane, 2u, 4u);
        SUMMA_TEST_ASSERT(eval_is(ed, "hits", "(three one one)"));

        /* The header line pushes the text, and its buttons, down. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (define rows (cdr (bred/window-size))) #t)", "#t"));
        SUMMA_TEST_ASSERT(
            eval_is(ed, "(begin (bred/set-header-line! \"Head\") (bred/set-mode-line! \"Mode\"))", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(< (cdr (bred/window-size)) rows)", "#t"));
        SUMMA_TEST_ASSERT_EQ_STR("Head", ed->buffers[0].header_line);
        SUMMA_TEST_ASSERT_EQ_STR("Mode", ed->buffers[0].mode_line);
        SCOPED_BRED_DRAW_LIST(dl) {
            bred_editor_render_to_list(ed, &env->eng, dl, (KmRect){0.0f, 0.0f, 800.0f, 600.0f});
            SUMMA_TEST_ASSERT(tab_test_draw_list_has_text(dl, "Head"));
            SUMMA_TEST_ASSERT(tab_test_draw_list_has_text(dl, "Mode"));
            SUMMA_TEST_ASSERT(!tab_test_draw_list_has_text(dl, "*scratch*  L"));
        }
        click_char(ed, pane, 2u, 0u);
        SUMMA_TEST_ASSERT(eval_is(ed, "(length hits)", "4"));
        tab_test_click(ed, pane->rect.x + 100.0f, pane->rect.y + 4.0f, KM_MOUSE_LEFT);
        SUMMA_TEST_ASSERT(eval_is(ed, "(length hits)", "4"));

        /* Edits elsewhere move buttons along; an edit inside one, or new buffer text, removes it. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (bred/set-point! 1 0) (bred/insert! \"top\\n> \"))", "#t"));
        BredBuffer* buf = &ed->buffers[0];
        SUMMA_TEST_ASSERT(bred_buffer_button_at(buf, 1u, 5u) != nullptr);
        SUMMA_TEST_ASSERT(bred_buffer_button_at(buf, 1u, 4u) == nullptr);
        SUMMA_TEST_ASSERT(bred_buffer_button_at(buf, 3u, 0u) != nullptr);
        SUMMA_TEST_ASSERT(bred_buffer_delete_range(buf, 0u, 1u, 1u, 2u, true));
        SUMMA_TEST_ASSERT(bred_buffer_button_at(buf, 0u, 4u) != nullptr);
        SUMMA_TEST_ASSERT(bred_buffer_button_at(buf, 0u, 9u) == nullptr);
        SUMMA_TEST_ASSERT(bred_buffer_button_at(buf, 2u, 0u) != nullptr);
        SUMMA_TEST_ASSERT(bred_buffer_delete_range(buf, 0u, 5u, 0u, 6u, true));
        SUMMA_TEST_ASSERT_EQ(1u, buf->button_count);
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (bred/set-point! 3 2) (bred/insert! \"x\"))", "#t"));
        SUMMA_TEST_ASSERT_EQ(0u, buf->button_count);
        SUMMA_TEST_ASSERT(
            eval_is(ed, "(begin (bred/add-button! 1 0 2 (hit 'x)) (bred/set-buffer-text! \"a\"))", "#t"));
        SUMMA_TEST_ASSERT_EQ(0u, buf->button_count);

        /* RET presses one in a read-only buffer. A button may kill its own buffer, and errors are reported. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/switch-buffer! \"btn\") (bred/set-buffer-text! \"die\\nbad\" #t)"
                                  " (bred/add-button! 1 0 3 (lambda () (bred/kill-buffer!) (hit 'die)))"
                                  " (bred/add-button! 2 0 3 (lambda () (error \"kaboom\")))"
                                  " (bred/exec-command! \"read-only-mode\") (bred/set-point! 2 1))",
                                  "#t"));
        tab_test_send_key(ed, KM_KEY_ENTER, 0);
        SUMMA_TEST_ASSERT(strstr(ed->echo, "kaboom") != nullptr);
        click_char(ed, pane, 0u, 1u);
        SUMMA_TEST_ASSERT(eval_is(ed, "(member \"btn\" (bred/buffer-list))", "#f"));

        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/switch-buffer! \"*scratch*\") (bred/set-header-line! #f)"
                                  " (bred/set-mode-line! #f) (= rows (cdr (bred/window-size))))",
                                  "#t"));
        char out[256] = {0};
        SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(ed, "(bred/add-button! 99 0 1 (lambda () 1))", out, sizeof(out)));
        SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(ed, "(bred/add-button! 1 0 1 'nope)", out, sizeof(out)));
    }
}

/* bred/lisp/bred/panel.sld and the buffer-panel command are written only in Scheme. */
static void test_scheme_side_panel_example(void) {
    SCOPED_BRED_TAB_ENV(env, 1000u, 600u) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        SUMMA_TEST_ASSERT(
            eval_is(ed, "(begin (bred/create-buffer! \"notes\") (bred/exec-command! \"buffer-panel\"))", "#t"));
        SUMMA_TEST_ASSERT_EQ(2u, ed->pane_count);
        SUMMA_TEST_ASSERT_EQ(0u, ed->active_pane);
        const BredBuffer* panel = &ed->buffers[ed->panes[1].buffer_idx];
        SUMMA_TEST_ASSERT(panel->read_only);
        SUMMA_TEST_ASSERT_EQ(3u, panel->button_count);
        SUMMA_TEST_ASSERT_EQ_STR("notes", panel->lines[2].text);

        click_char(ed, &ed->panes[1], 2u, 1u);
        SUMMA_TEST_ASSERT_EQ(0u, ed->active_pane);
        SUMMA_TEST_ASSERT_EQ_STR("notes", bred_editor_active_buffer(ed)->name);
        SUMMA_TEST_ASSERT_EQ(2u, ed->pane_count);

        /* Running it again refreshes in place; q closes it. */
        SUMMA_TEST_ASSERT(
            eval_is(ed, "(begin (bred/create-buffer! \"more\") (bred/exec-command! \"buffer-panel\"))", "#t"));
        SUMMA_TEST_ASSERT_EQ(2u, ed->pane_count);
        SUMMA_TEST_ASSERT_EQ(4u, ed->buffers[ed->panes[1].buffer_idx].button_count);
        ed->active_pane = 1u;
        bred_editor_load_pane_cursor(ed);
        tab_test_send_key(ed, 'q', 0);
        SUMMA_TEST_ASSERT_EQ(1u, ed->pane_count);
        SUMMA_TEST_ASSERT_EQ_STR("notes", bred_editor_active_buffer(ed)->name);
    }
}

typedef BredBuffer* BredGuide;

static BredGuide guide_load(void) {
    BredGuide guide = calloc(1, sizeof(*guide));
    SUMMA_TEST_ASSERT(guide != nullptr);
    SUMMA_TEST_ASSERT_MSG(guide && bred_buffer_init(guide, "EXTENDING.md") &&
                              bred_buffer_load_file(guide, "bred/lisp/EXTENDING.md"),
                          "cannot read bred/lisp/EXTENDING.md");
    return guide;
}

static void guide_free(BredGuide guide) {
    if (guide)
        bred_buffer_free(guide);
    free(guide);
}

#define SCOPED_GUIDE(var) SUMMA_TEST_SCOPED_VALUE(BredGuide, var, guide_load(), guide_free)

/* A reference entry is a list item that opens with a call form: "- `(name args ...)` ...". */
static bool guide_entry_name(const char* line, char* out, size_t cap) {
    static const char OPEN[] = "- `(";
    if (strncmp(line, OPEN, sizeof(OPEN) - 1u) != 0)
        return false;
    const char* const name = line + sizeof(OPEN) - 1u;
    const size_t      len  = strcspn(name, " )`");
    if (len == 0 || len >= cap)
        return false;
    memcpy(out, name, len);
    out[len] = '\0';
    return true;
}

static bool guide_has_entry(const BredBuffer* guide, const char* name) {
    for (size_t i = 0; i < guide->line_count; ++i) {
        char entry[128] = {0};
        if (guide_entry_name(guide->lines[i].text, entry, sizeof(entry)) && strcmp(entry, name) == 0)
            return true;
    }
    return false;
}

static void test_extension_guide_matches_registered_primitives(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 640, 400, 1));
    BredEditor            ed   = {0};
    const BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));

    SCOPED_GUIDE(guide) {
        /* Registered but undocumented. bred-foo is the legacy spelling of bred/foo and shares its entry. */
        size_t      checked = 0;
        const char* name    = nullptr;
        for (size_t i = 0; (name = km_cartridge_native_name(ed.scheme, i)) != nullptr; ++i) {
            char canonical[128] = {0};
            snprintf(canonical, sizeof(canonical), "%.127s", name);
            if (strncmp(canonical, "bred-", 5u) == 0)
                canonical[4] = '/';
            char msg[256] = {0};
            snprintf(msg, sizeof(msg), "%.127s has no \"- `(name ...)`\" entry in bred/lisp/EXTENDING.md", canonical);
            SUMMA_TEST_ASSERT_MSG(guide_has_entry(guide, canonical), msg);
            checked++;
        }
        SUMMA_TEST_ASSERT(checked > 100u);

        /* Documented but no longer defined. */
        char out[256] = {0};
        SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed,
                                                "(import (bred helpers) (bred extras) (bred panel) (bred debug) (bred "
                                                "debug-native) (bred debug-scheme-native) (bred http) (bible reader) "
                                                "(agent provider) (agent window))",
                                                out,
                                                sizeof(out)));
        for (size_t i = 0; i < guide->line_count; ++i) {
            char entry[128] = {0};
            if (!guide_entry_name(guide->lines[i].text, entry, sizeof(entry)))
                continue;
            char msg[256] = {0};
            snprintf(msg, sizeof(msg), "bred/lisp/EXTENDING.md documents undefined %.127s", entry);
            SUMMA_TEST_ASSERT_MSG(bred_editor_eval_cstr(&ed, entry, out, sizeof(out)), msg);
        }
    }

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_extension_guide_examples_evaluate(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 640, 400, 1));
    BredEditor            ed   = {0};
    const BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));

    size_t blocks = 0;
    SCOPED_GUIDE(guide) {
        for (size_t i = 0; i < guide->line_count; ++i) {
            if (strcmp(guide->lines[i].text, "```scheme") != 0)
                continue;
            const size_t first = i + 1u;
            while (i + 1u < guide->line_count && strcmp(guide->lines[i + 1u].text, "```") != 0)
                ++i;
            SCOPED_CSTR(src, bred_buffer_get_range(guide, first, 0u, i, guide->lines[i].len, nullptr)) {
                char out[256] = {0};
                char msg[384] = {0};
                bool ok       = src && bred_editor_eval_cstr(&ed, src, out, sizeof(out));
                snprintf(msg, sizeof(msg), "EXTENDING.md example at line %zu: %.255s", first, out);
                SUMMA_TEST_ASSERT_MSG(ok, msg);
            }
            blocks++;
        }
    }
    SUMMA_TEST_ASSERT(blocks >= 3u);

    /* The worked examples do what the guide says they do. */
    char out[256] = {0};
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(
        &ed, "(begin (bred/switch-buffer! \"guide-test\") (bred/set-buffer-text! \"one two\"))", out, sizeof(out)));
    send_key_step(&eng, &ed, 'c', KM_MOD_CTRL);
    send_key_step(&eng, &ed, 'u', 0);
    SUMMA_TEST_ASSERT_EQ_STR("ONE TWO", bred_editor_active_buffer(&ed)->lines[0].text);
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "describe-point"));
    SUMMA_TEST_ASSERT_EQ_STR("guide-test [Fundamental] L1/1 C0", ed.echo);
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(&ed, "(bred/set-buffer-text! \"b\\na\")", out, sizeof(out)));
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "my-sort-lines"));
    SUMMA_TEST_ASSERT_EQ_STR("a", bred_editor_active_buffer(&ed)->lines[0].text);

    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "my-todo"));
    tab_test_send_key(&ed, 'n', 0);
    tab_test_send_key(&ed, 'n', 0);
    tab_test_send_key(&ed, 'd', 0);
    SUMMA_TEST_ASSERT(eval_is(&ed, "(list (bred/buffer-mode) (bred/current-line))", "(\"Todo\" \"- Item 2\")"));

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

/* Editing and motion step by whole codepoints; invalid bytes step one at a time. */
static void test_multibyte_editing(void) {
    const char* const chars[] = {"\xc3\xa9", "\xe2\x80\x99", "\xf0\x9f\x98\x80"}; /* 2, 3 and 4 bytes */

    SCOPED_BRED_ENG(eng, 800u, 600u)
    SCOPED_BRED_ED(ed, eng) {
        SUMMA_TEST_ASSERT(eng != nullptr && ed != nullptr);
        BredBuffer* const buf = bred_editor_active_buffer(ed);
        SUMMA_TEST_ASSERT(buf != nullptr);

        for (size_t i = 0; i < sizeof(chars) / sizeof(chars[0]); ++i) {
            const size_t n = strlen(chars[i]);
            char         text[16];
            snprintf(text, sizeof(text), "I%sm", chars[i]);

            /* Left and Right cross the whole character */
            SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, text));
            buf->cursor_col = 1u;
            bred_buffer_move(buf, 0, 1);
            SUMMA_TEST_ASSERT_EQ(1u + n, buf->cursor_col);
            bred_buffer_move(buf, 0, -1);
            SUMMA_TEST_ASSERT_EQ(1u, buf->cursor_col);

            /* From a column inside the character they still land on a boundary */
            for (size_t inside = 2u; inside < 1u + n; ++inside) {
                buf->cursor_col = inside;
                bred_buffer_move(buf, 0, 1);
                SUMMA_TEST_ASSERT_EQ(1u + n, buf->cursor_col);
                buf->cursor_col = inside;
                bred_buffer_move(buf, 0, -1);
                SUMMA_TEST_ASSERT(buf->cursor_col <= 1u);
            }

            /* Backspace, then a single undo and redo */
            buf->cursor_col = 1u + n;
            bred_editor_sync_pane_from_buf(ed);
            send_key_step(eng, ed, KM_KEY_BACKSPACE, 0);
            SUMMA_TEST_ASSERT_EQ_STR("Im", buf->lines[0].text);
            SUMMA_TEST_ASSERT_EQ(1u, buf->cursor_col);
            SUMMA_TEST_ASSERT(bred_buffer_undo(buf));
            SUMMA_TEST_ASSERT_EQ_STR(text, buf->lines[0].text);
            SUMMA_TEST_ASSERT_EQ(1u + n, buf->cursor_col);
            SUMMA_TEST_ASSERT(bred_buffer_redo(buf));
            SUMMA_TEST_ASSERT_EQ_STR("Im", buf->lines[0].text);

            /* Delete, then a single undo */
            SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, text));
            buf->cursor_col = 1u;
            bred_editor_sync_pane_from_buf(ed);
            send_key_step(eng, ed, KM_KEY_DELETE, 0);
            SUMMA_TEST_ASSERT_EQ_STR("Im", buf->lines[0].text);
            SUMMA_TEST_ASSERT(bred_buffer_undo(buf));
            SUMMA_TEST_ASSERT_EQ_STR(text, buf->lines[0].text);

            /* Backspaces over ASCII and multi-byte characters coalesce into one undo step */
            SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, text));
            buf->cursor_col = 2u + n;
            for (int k = 0; k < 3; ++k)
                SUMMA_TEST_ASSERT(bred_buffer_backspace(buf, true));
            SUMMA_TEST_ASSERT_EQ_STR("", buf->lines[0].text);
            SUMMA_TEST_ASSERT(bred_buffer_undo(buf));
            SUMMA_TEST_ASSERT_EQ_STR(text, buf->lines[0].text);

            /* Vertical motion does not land inside a character */
            char two_lines[32];
            snprintf(two_lines, sizeof(two_lines), "ab\n%s", chars[i]);
            SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, two_lines));
            buf->cursor_line = 0;
            buf->cursor_col  = 1u;
            buf->goal_col    = 1u;
            bred_buffer_move_vert(buf, 1);
            SUMMA_TEST_ASSERT_EQ(1u, buf->cursor_line);
            SUMMA_TEST_ASSERT_EQ(0u, buf->cursor_col);

            /* Minibuffer: Backspace, Delete, Left, Right */
            bred_minibuffer_open(ed, BRED_MINI_WRITE_FILE, text);
            ed->mini_select_all = false;
            ed->mini_cursor     = 1u;
            send_key_step(eng, ed, KM_KEY_RIGHT, 0);
            SUMMA_TEST_ASSERT_EQ(1u + n, ed->mini_cursor);
            send_key_step(eng, ed, KM_KEY_LEFT, 0);
            SUMMA_TEST_ASSERT_EQ(1u, ed->mini_cursor);
            send_key_step(eng, ed, KM_KEY_DELETE, 0);
            SUMMA_TEST_ASSERT_EQ_STR("Im", ed->mini_input);

            bred_minibuffer_open(ed, BRED_MINI_WRITE_FILE, text);
            ed->mini_select_all = false;
            ed->mini_cursor     = 1u + n;
            send_key_step(eng, ed, KM_KEY_BACKSPACE, 0);
            SUMMA_TEST_ASSERT_EQ_STR("Im", ed->mini_input);
            SUMMA_TEST_ASSERT_EQ(1u, ed->mini_cursor);

            /* Incremental search has its own Backspace */
            bred_minibuffer_open(ed, BRED_MINI_ISEARCH_FWD, "");
            snprintf(ed->mini_input, sizeof(ed->mini_input), "I%s", chars[i]);
            ed->mini_cursor     = 1u + n;
            ed->mini_select_all = false;
            send_key_step(eng, ed, KM_KEY_BACKSPACE, 0);
            SUMMA_TEST_ASSERT_EQ_STR("I", ed->mini_input);
            SUMMA_TEST_ASSERT_EQ(1u, ed->mini_cursor);
            ed->mini_mode = BRED_MINI_NONE;
        }

        /* Invalid bytes (a truncated sequence, then a stray continuation) go one at a time */
        SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "a\xe2\x80|\x99"));
        buf->cursor_col = 5u;
        SUMMA_TEST_ASSERT(bred_buffer_backspace(buf, true));
        SUMMA_TEST_ASSERT_EQ_STR("a\xe2\x80|", buf->lines[0].text);
        buf->cursor_col = 3u;
        SUMMA_TEST_ASSERT(bred_buffer_backspace(buf, true));
        SUMMA_TEST_ASSERT_EQ_STR("a\xe2|", buf->lines[0].text);

        SUMMA_TEST_ASSERT(bred_buffer_set_text(buf, "a\xe2\x80|"));
        buf->cursor_col = 1u;
        SUMMA_TEST_ASSERT(bred_buffer_delete_char(buf, true));
        SUMMA_TEST_ASSERT_EQ_STR("a\x80|", buf->lines[0].text);
        SUMMA_TEST_ASSERT(bred_buffer_delete_char(buf, true));
        SUMMA_TEST_ASSERT_EQ_STR("a|", buf->lines[0].text);
    }
}

static bool eval_fails(BredEditor* ed, const char* expr, const char* needle) {
    char out[256] = {0};
    return !bred_editor_eval_cstr(ed, expr, out, sizeof(out)) && strstr(out, needle) != nullptr;
}

/* The modes most tests below share: "Todo", its child "Todo Child", and the minor mode "Extra". */
static void define_todo_modes(BredEditor* ed) {
    SUMMA_TEST_ASSERT(
        eval_is(ed,
                "(begin (define ran '()) (define (note x) (set! ran (cons x ran)))"
                " (define (cmd name) (bred/define-command! name (lambda () (note name))))"
                " (for-each cmd '(\"major\" \"minor\" \"parent\" \"global\" \"chord\"))"
                " (define km (bred/make-keymap)) (define child-km (bred/make-keymap))"
                " (define minor-km (bred/make-keymap))"
                " (bred/bind-key! \"F5\" \"global\") (bred/bind-key! \"C-c z\" \"global\")"
                " (bred/keymap-set! km \"n\" \"parent\") (bred/keymap-set! km \"p\" \"parent\")"
                " (bred/keymap-set! km \"S\" \"parent\") (bred/keymap-set! km \"F5\" \"parent\")"
                " (bred/keymap-set! km \"C-c C-c\" \"chord\") (bred/keymap-set! child-km \"n\" \"major\")"
                " (bred/keymap-set! minor-km \"n\" \"minor\") (bred/keymap-set! minor-km \"C-c x\" \"minor\")"
                " (bred/define-mode! \"Todo\" #:keymap km"
                "  #:on-enter (lambda () (note 'enter)) #:on-exit (lambda () (note 'exit)))"
                " (bred/define-mode! \"Todo Child\" #:parent \"todo\" #:keymap child-km"
                "  #:on-enter (lambda () (note 'enter-child)) #:on-exit (lambda () (note 'exit-child)))"
                " (bred/define-minor-mode! \"Extra\" #:keymap minor-km"
                "  #:on-enter (lambda () (note 'extra-on)) #:on-exit (lambda () (note 'extra-off))))",
                "#t"));
}

static bool ran_is(BredEditor* ed, const char* want) {
    return eval_is(ed, "(let ((r (reverse ran))) (set! ran '()) r)", want);
}

static void test_scheme_mode_keymaps(void) {
    SCOPED_BRED_TAB_ENV(env, 800u, 600u) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        define_todo_modes(ed);
        summa_scheme_collect_cycles();

        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/create-special-buffer! \"*todo*\" \"Todo\")"
                                  " (list (bred/buffer-name) (bred/switch-buffer! \"*todo*\") (bred/buffer-mode)))",
                                  "(\"*scratch*\" #t \"Todo\")"));
        SUMMA_TEST_ASSERT(ran_is(ed, "(enter)"));

        /* The mode's keys run there, plain letters included, and the global ones elsewhere. */
        tab_test_send_key(ed, 'n', 0);
        tab_test_send_key(ed, 's', KM_MOD_SHIFT);
        tab_test_send_key(ed, KM_KEY_F1 + 4, 0);
        tab_test_send_key(ed, 'c', KM_MOD_CTRL);
        SUMMA_TEST_ASSERT(ed->has_prefix);
        tab_test_send_key(ed, 'c', KM_MOD_CTRL);
        SUMMA_TEST_ASSERT(!ed->has_prefix);
        /* A prefix the mode uses still reaches the global bindings under it. */
        tab_test_send_key(ed, 'c', KM_MOD_CTRL);
        tab_test_send_key(ed, 'z', 0);
        SUMMA_TEST_ASSERT(ran_is(ed, "(\"parent\" \"parent\" \"parent\" \"chord\" \"global\")"));
        /* So does a key that arrives as text alone. */
        KmInputState text = {.text_input = "S", .text_len = 1u};
        bred_editor_update(ed, &text);
        SUMMA_TEST_ASSERT(ran_is(ed, "(\"parent\")"));

        SUMMA_TEST_ASSERT(
            eval_is(ed, "(begin (bred/switch-buffer! \"*scratch*\") (bred/set-buffer-text! \"\"))", "#t"));
        tab_test_send_key(ed, KM_KEY_F1 + 4, 0);
        KmInputState typed      = {.text_input = "n", .text_len = 1u};
        typed.keys_pressed['n'] = true;
        bred_editor_update(ed, &typed);
        SUMMA_TEST_ASSERT(ran_is(ed, "(\"global\")"));
        SUMMA_TEST_ASSERT_EQ_STR("n", bred_editor_active_buffer(ed)->lines[0].text);

        /* Minor modes come first, then the mode, its parent, and the global bindings. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/set-buffer-mode! \"Todo Child\")", "#t"));
        tab_test_send_key(ed, 'n', 0);
        tab_test_send_key(ed, 'p', 0);
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/toggle-minor-mode! \"extra\")", "#t"));
        tab_test_send_key(ed, 'n', 0);
        tab_test_send_key(ed, 'c', KM_MOD_CTRL);
        tab_test_send_key(ed, 'x', 0);
        tab_test_send_key(ed, 'c', KM_MOD_CTRL);
        tab_test_send_key(ed, 'c', KM_MOD_CTRL);
        SUMMA_TEST_ASSERT(
            ran_is(ed, "(enter enter-child \"major\" \"parent\" extra-on \"minor\" \"minor\" \"chord\")"));
        SUMMA_TEST_ASSERT_EQ_STR("n", bred_editor_active_buffer(ed)->lines[0].text);

        /* Help knows about all of them. */
        tab_test_send_key(ed, 'h', KM_MOD_CTRL);
        tab_test_send_key(ed, 'b', 0);
        SCOPED_CSTR(help, bred_buffer_to_string(bred_editor_active_buffer(ed), nullptr)) {
            const char* minor  = strstr(help, "Minor mode Extra");
            const char* child  = strstr(help, "Major mode Todo Child");
            const char* parent = strstr(help, "Major mode Todo\n");
            const char* global = strstr(help, "Global");
            SUMMA_TEST_ASSERT(minor && child && parent && global && minor < child && child < parent &&
                              parent < global);
            const char* chord = strstr(help, "C-c C-c");
            SUMMA_TEST_ASSERT(chord && chord > parent && chord < global);
        }
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/switch-buffer! \"*scratch*\")", "#t"));
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "describe-key"));
        tab_test_send_key(ed, 'c', KM_MOD_CTRL);
        tab_test_send_key(ed, 'c', KM_MOD_CTRL);
        SCOPED_CSTR(help, bred_buffer_to_string(bred_editor_active_buffer(ed), nullptr)) {
            SUMMA_TEST_ASSERT(strstr(help, "C-c C-c runs the command chord") != nullptr);
            SUMMA_TEST_ASSERT(strstr(help, "Bindings : C-c C-c") != nullptr);
        }

        /* A minor mode also comes before the keys of a built-in special buffer, which otherwise keeps them. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/exec-command! \"list-buffers\")", "#t"));
        const size_t line = ed->panes[0].cursor_line;
        tab_test_send_key(ed, 'n', 0);
        SUMMA_TEST_ASSERT_EQ(line + 1u, ed->panes[0].cursor_line);
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/toggle-minor-mode! \"Extra\")", "#t"));
        tab_test_send_key(ed, 'n', 0);
        SUMMA_TEST_ASSERT(ran_is(ed, "(extra-on \"minor\")"));
        SUMMA_TEST_ASSERT_EQ(line + 1u, ed->panes[0].cursor_line);

        /* q still closes a read-only buffer unless the mode binds it. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/switch-buffer! \"*todo*\")", "#t"));
        tab_test_send_key(ed, 'q', 0);
        SUMMA_TEST_ASSERT(eval_is(ed, "(equal? (bred/buffer-name) \"*todo*\")", "#f"));
        SUMMA_TEST_ASSERT(
            eval_is(ed, "(begin (bred/switch-buffer! \"*todo*\") (bred/keymap-set! km \"q\" \"parent\"))", "#t"));
        tab_test_send_key(ed, 'q', 0);
        SUMMA_TEST_ASSERT(ran_is(ed, "(\"parent\")"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/buffer-name)", "\"*todo*\""));
    }
}

static void test_scheme_mode_lifecycle(void) {
    SCOPED_BRED_TAB_ENV(env, 800u, 600u) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        define_todo_modes(ed);

        /* Parents enter first and leave last; the callbacks see the buffer as active. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/set-buffer-mode! \"TODO CHILD\")", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/set-buffer-mode! \"c\")", "#t"));
        SUMMA_TEST_ASSERT(ran_is(ed, "(enter enter-child exit-child exit)"));
        SUMMA_TEST_ASSERT(
            eval_is(ed,
                    "(begin (bred/define-mode! \"Where\""
                    "  #:on-enter (lambda () (note (bred/buffer-name)) (bred/buffer-local-set! 'k 1))"
                    "  #:on-exit (lambda () (note (cons (bred/buffer-name) (bred/buffer-local-ref 'k)))))"
                    " (bred/create-special-buffer! \"*where*\" \"Where\") (bred/kill-buffer! \"*where*\")"
                    " (bred/buffer-name))",
                    "\"*scratch*\""));
        SUMMA_TEST_ASSERT(ran_is(ed, "(\"*where*\" (\"*where*\" . 1))"));

        /* Minor modes toggle per buffer, can be forced, and leave when the buffer dies. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/toggle-minor-mode! \"Extra\")", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/toggle-minor-mode! \"Extra\" #t)", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/buffer-minor-modes)", "(\"Extra\")"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (bred/switch-buffer! \"other\") (bred/buffer-minor-modes))", "()"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/toggle-minor-mode! \"Extra\" #f)", "#f"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/toggle-minor-mode! \"Extra\")", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/toggle-minor-mode! \"Extra\")", "#f"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (bred/toggle-minor-mode! \"Extra\") (bred/kill-buffer!))", "#t"));
        SUMMA_TEST_ASSERT(ran_is(ed, "(extra-on extra-on extra-off extra-on extra-off)"));

        /* A callback may kill its own buffer, change the mode, or fail. */
        SUMMA_TEST_ASSERT(
            eval_is(ed,
                    "(begin (bred/define-mode! \"Hop\" #:on-enter (lambda () (bred/set-buffer-mode! \"Go\")))"
                    " (bred/define-mode! \"Die\" #:on-exit (lambda () (bred/kill-buffer!)))"
                    " (bred/define-mode! \"Loop\" #:on-enter (lambda () (bred/set-buffer-mode! \"Loop\")))"
                    " (bred/define-mode! \"Bad\" #:on-enter (lambda () (error \"mode-boom\")))"
                    " (bred/switch-buffer! \"victim\") (bred/set-buffer-mode! \"Hop\") (bred/buffer-mode))",
                    "\"Go\""));
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (bred/set-buffer-mode! \"Loop\") (bred/buffer-mode))", "\"Loop\""));
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/set-buffer-mode! \"Die\") (bred/kill-buffer!)"
                                  " (bred/switch-buffer! \"victim\") (bred/set-buffer-mode! \"Die\")"
                                  " (bred/set-buffer-mode! \"C\") (member \"victim\" (bred/buffer-list)))",
                                  "#f"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (bred/set-buffer-mode! \"Bad\") (bred/buffer-mode))", "\"Bad\""));
        SCOPED_CSTR(log, bred_buffer_to_string(&ed->buffers[1], nullptr)) {
            SUMMA_TEST_ASSERT(strstr(log, "mode-boom") != nullptr);
        }

        /* Redefinition reaches buffers already in the mode and drops what it leaves out. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/set-buffer-mode! \"Todo\") (set! ran '())"
                                  " (define km2 (bred/make-keymap)) (bred/keymap-set! km2 \"p\" \"major\")"
                                  " (bred/define-mode! \"todo\" #:keymap km2) (bred/buffer-mode))",
                                  "\"Todo\""));
        tab_test_send_key(ed, 'p', 0);
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/set-buffer-mode! \"Fundamental\")", "#t"));
        SUMMA_TEST_ASSERT(ran_is(ed, "(\"major\")"));

        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/define-mode! \"\")", "name"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/define-mode! 'x #:parent \"No Such\")", "No Such"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/define-mode! \"x\" #:parent \"Extra\")", "Extra"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/define-mode! \"Todo\" #:parent \"Todo Child\")", "itself"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/define-mode! \"x\" #:keymap 9999)", "#:keymap"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/define-mode! \"x\" #:on-enter 3)", "#:on-enter"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/define-mode! \"x\" #:file-patterns '(1))", "#:file-patterns"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/define-mode! \"x\" #:shebangs \"sh\")", "#:shebangs"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/define-mode! \"Extra\")", "minor"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/define-minor-mode! \"Todo\")", "major"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/define-minor-mode! \"x\" #:parent \"C\")", "#:parent"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/set-buffer-mode! \"x\")", "unknown mode"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/set-buffer-mode! \"Extra\")", "unknown mode"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/toggle-minor-mode! \"Todo\")", "Todo"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/keymap-set! 9999 \"n\" \"major\")", "keymap"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/keymap-set! km \"a b c d e\" \"major\")", "#f"));
    }
}

static void test_scheme_mode_detection(void) {
    char dir[96] = {0}, foo[128] = {0}, tool[128] = {0}, over[128] = {0};
    snprintf(dir, sizeof(dir), "/tmp/bred_modes_%d", (int)getpid());
    snprintf(foo, sizeof(foo), "%s/a.FOO", dir);
    snprintf(tool, sizeof(tool), "%s/tool", dir);
    snprintf(over, sizeof(over), "%s/x.special.c", dir);
    mkdir(dir, 0755);
    static const char SRC[]  = "int main(void) {\n";
    static const char BANG[] = "#!/usr/bin/env -S foosh -x\n";
    write_test_file(foo, SRC, sizeof(SRC) - 1u);
    write_test_file(tool, BANG, sizeof(BANG) - 1u);
    write_test_file(over, SRC, sizeof(SRC) - 1u);

    SCOPED_BRED_TAB_ENV(env, 800u, 600u) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (define opened '())"
                                  " (bred/define-mode! \"Foo\" #:parent \"C\" #:shebangs '(\"foosh\")"
                                  "  #:file-patterns '(\"*.foo\" \"*.special.*\" \"Foofile\")"
                                  "  #:on-enter (lambda () (set! opened (cons (bred/buffer-name) opened)))))",
                                  "#t"));
        SUMMA_TEST_ASSERT(bred_editor_open_file(ed, foo) != BRED_INVALID_IDX);
        SUMMA_TEST_ASSERT(eval_is(ed, "(list (bred/buffer-mode) (bred/mode-comment-prefix))", "(\"Foo\" \"// \")"));
        /* The parent's highlighting comes along. */
        BredBuffer*         buf   = bred_editor_active_buffer(ed);
        const BredSpanList* spans = bred_syntax_cache_get_line(buf, 0u);
        SUMMA_TEST_ASSERT(spans && spans->count > 0u && spans->items[0].kind == BRED_TOK_TYPE);

        SUMMA_TEST_ASSERT(bred_editor_open_file(ed, tool) != BRED_INVALID_IDX);
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/buffer-mode)", "\"Foo\""));
        /* A Scheme pattern beats a built-in one. */
        SUMMA_TEST_ASSERT(bred_editor_open_file(ed, over) != BRED_INVALID_IDX);
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/buffer-mode)", "\"Foo\""));
        SUMMA_TEST_ASSERT(
            eval_is(ed, "(begin (bred/create-buffer! \"Foofile\") (bred/buffer-name))", "\"x.special.c\""));
        SUMMA_TEST_ASSERT(eval_is(ed, "opened", "(\"Foofile\" \"x.special.c\" \"tool\" \"a.FOO\")"));
        /* revert-buffer keeps the mode and does not enter it again. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (bred/exec-command! \"revert-buffer\") (length opened))", "4"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/buffer-mode)", "\"Foo\""));

        /* Built-in modes are entries in the same registry: they take a keymap and keep the rest. */
        SUMMA_TEST_ASSERT(
            eval_is(ed,
                    "(begin (define go-km (bred/make-keymap)) (bred/keymap-set! go-km \"C-c g\" \"go!\")"
                    " (bred/define-command! \"go!\" (lambda () (bred/message! \"went\")))"
                    " (bred/define-mode! \"go\" #:keymap go-km)"
                    " (bred/switch-buffer! \"main.go\") (list (bred/buffer-mode) (bred/mode-comment-prefix)))",
                    "(\"Go\" \"// \")"));
        tab_test_send_key(ed, 'c', KM_MOD_CTRL);
        tab_test_send_key(ed, 'g', 0);
        SUMMA_TEST_ASSERT_EQ_STR("went", ed->echo);
    }
    remove(foo);
    remove(tool);
    remove(over);
    rmdir(dir);
}

static void test_scheme_special_buffers(void) {
    SCOPED_BRED_TAB_ENV(env, 800u, 600u) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (define items '(\"one\" \"two\")) (bred/define-mode! \"List\")"
                                  " (define (render) (bred/set-buffer-text! \"\")"
                                  "  (for-each (lambda (s) (bred/insert! (string-append s \"\\n\"))) items)"
                                  "  (bred/buffer-local-set! 'count (length items)))"
                                  " (bred/create-special-buffer! \"*list*\" \"List\" #:revert render))",
                                  "#t"));
        summa_scheme_collect_cycles();
        SUMMA_TEST_ASSERT(
            eval_is(ed, "(list (bred/buffer-name) (bred/buffer-local-ref 'count))", "(\"*scratch*\" #f)"));
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/switch-buffer! \"*list*\")"
                                  " (list (bred/buffer-text) (bred/point-line) (bred/buffer-local-ref 'count)))",
                                  "(\"one\ntwo\n\" 1 2)"));
        const BredBuffer* buf = bred_editor_active_buffer(ed);
        SUMMA_TEST_ASSERT(buf->read_only && !buf->dirty);
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/insert! \"x\")", "read-only"));

        /* revert-buffer runs the procedure and keeps point on its line; it works for hidden buffers by name. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/set-point! 2 1) (set! items '(\"a\" \"bee\" \"c\"))"
                                  " (bred/exec-command! \"revert-buffer\")"
                                  " (list (bred/current-line) (bred/point-col) (bred/buffer-local-ref 'count)))",
                                  "(\"bee\" 1 3)"));
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/switch-buffer! \"*scratch*\") (set! items '(\"z\"))"
                                  " (list (bred/revert-buffer! \"*list*\") (bred/buffer-name)))",
                                  "(#t \"*scratch*\")"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (bred/switch-buffer! \"*list*\") (bred/buffer-text))", "\"z\n\""));
        SUMMA_TEST_ASSERT(bred_editor_active_buffer(ed)->read_only);

        /* Creating it again refreshes it; other buffers are not taken over. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/create-special-buffer! \"*list*\" \"List\""
                                  "  #:revert (lambda () (bred/set-buffer-text! \"new\") (error \"half\")))"
                                  " (bred/buffer-text))",
                                  "\"new\""));
        SUMMA_TEST_ASSERT(bred_editor_active_buffer(ed)->read_only);
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/revert-buffer!)", "#f"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/create-special-buffer! \"*messages*\" \"List\")", "*messages*"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/create-special-buffer! \"*x*\" \"Nope\")", "Nope"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/create-special-buffer! \"*x*\" \"List\" #:revert 1)", "#:revert"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/revert-buffer! \"no such\")", "no such"));

        /* A revert procedure may kill its own buffer. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/create-special-buffer! \"*gone*\" \"List\""
                                  "  #:revert (lambda () (bred/kill-buffer!)))"
                                  " (list (bred/buffer-name) (member \"*gone*\" (bred/buffer-list))))",
                                  "(\"*list*\" #f)"));

        /* Locals belong to one buffer, hold any value by reference, and go with the buffer. */
        SUMMA_TEST_ASSERT(
            eval_is(ed,
                    "(begin (define v (vector 1 2)) (bred/buffer-local-set! 'v v)"
                    " (bred/buffer-local-set! 'sym 'open) (bred/buffer-local-set! \"proc\" (lambda () v))"
                    " (vector-set! v 0 'changed)"
                    " (list (eq? v (bred/buffer-local-ref 'v)) (eq? 'open (bred/buffer-local-ref 'sym))"
                    "  (eq? v ((bred/buffer-local-ref 'proc))) (bred/buffer-local-ref 'none 'default)))",
                    "(#t #t #t default)"));
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/buffer-local-set! 'sym 'closed) (bred/switch-buffer! \"*scratch*\")"
                                  " (bred/buffer-local-ref 'sym \"unset\"))",
                                  "\"unset\""));
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/switch-buffer! \"*list*\") (define was (bred/buffer-local-ref 'sym))"
                                  " (bred/kill-buffer!) (bred/create-special-buffer! \"*list*\" \"List\")"
                                  " (bred/switch-buffer! \"*list*\") (list was (bred/buffer-local-ref 'sym)))",
                                  "(closed #f)"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/buffer-local-ref 5)", "bred/buffer-local-ref"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/buffer-local-set! 'x)", "bred/buffer-local-set!"));
    }
}

static void test_scheme_prompts(void) {
    SCOPED_BRED_ENG(eng, 640u, 400u)
    SCOPED_BRED_ED(ed, eng) {
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (define got '()) (define (note tag) (lambda xs (set! got (cons tag xs))))"
                                  " (bred/define-command! \"greet\" (lambda ()"
                                  "   (bred/read-string \"Name: \" (note 'name) #:initial \"Ada\" #:history 'names"
                                  "                     #:on-cancel (note 'cancel)))))",
                                  "#t"));
        summa_scheme_collect_cycles();

        /* Accept, from M-x, with the initial text edited. Nothing but the prompt holds the callbacks. */
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "greet"));
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed->mini_mode);
        SUMMA_TEST_ASSERT_EQ_STR("Ada", ed->mini_input);
        SUMMA_TEST_ASSERT_EQ_STR("Name: ", ed->prompt.text);
        bred_editor_render(ed, eng);
        summa_scheme_collect_cycles();
        send_text_step(eng, ed, " L");
        send_key_step(eng, ed, KM_KEY_ENTER, 0);
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed->mini_mode);
        SUMMA_TEST_ASSERT(eval_is(ed, "got", "(name \"Ada L\")"));

        /* C-g calls on-cancel, not on-accept, and is harmless without one. */
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "greet"));
        send_key_step(eng, ed, 'g', KM_MOD_CTRL);
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed->mini_mode);
        SUMMA_TEST_ASSERT(eval_is(ed, "got", "(cancel)"));
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "greet"));
        SUMMA_TEST_ASSERT(
            eval_is(ed, "(begin (set! got '()) (bred/exec-command! \"keyboard-quit\") got)", "(cancel)"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (set! got '()) (bred/read-string \"X: \" (note 'x)))", "#t"));
        send_key_step(eng, ed, KM_KEY_ESCAPE, 0);
        SUMMA_TEST_ASSERT(eval_is(ed, "got", "()"));

        /* A named history is shared by prompts that name it, and separate from the others. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/read-string \"Other: \" (note 'o) #:history 'names)", "#t"));
        send_text_step(eng, ed, "Grace");
        send_key_step(eng, ed, KM_KEY_ENTER, 0);
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "greet"));
        send_key_step(eng, ed, KM_KEY_UP, 0);
        SUMMA_TEST_ASSERT_EQ_STR("Grace", ed->mini_input);
        send_key_step(eng, ed, 'p', KM_MOD_ALT);
        SUMMA_TEST_ASSERT_EQ_STR("Ada L", ed->mini_input);
        send_key_step(eng, ed, KM_KEY_DOWN, 0);
        send_key_step(eng, ed, KM_KEY_DOWN, 0);
        SUMMA_TEST_ASSERT_EQ_STR("Ada", ed->mini_input);
        send_key_step(eng, ed, 'g', KM_MOD_CTRL);
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/read-string \"Else: \" (note 'e) #:history 'elsewhere)", "#t"));
        send_key_step(eng, ed, KM_KEY_UP, 0);
        SUMMA_TEST_ASSERT_EQ_STR("", ed->mini_input);

        /* A prompt replaced by another is canceled. A callback may open the next prompt. */
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "greet"));
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (set! got '()) (bred/read-string \"First: \" (lambda (a)"
                                  " (bred/y-or-n? (string-append a \"?\") (lambda (yes) (set! got (list a yes))))))"
                                  " got)",
                                  "(cancel)"));
        send_text_step(eng, ed, "go");
        send_key_step(eng, ed, KM_KEY_ENTER, 0);
        SUMMA_TEST_ASSERT_EQ_STR("go? (y or n) ", ed->prompt.text);
        send_key_step(eng, ed, KM_KEY_ENTER, 0);
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed->mini_mode);
        send_text_step(eng, ed, "n");
        SUMMA_TEST_ASSERT(eval_is(ed, "got", "(\"go\" #f)"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/y-or-n? \"Sure\" (note 'yn))", "#t"));
        send_text_step(eng, ed, "Y");
        SUMMA_TEST_ASSERT(eval_is(ed, "got", "(yn #t)"));

        /* An on-cancel that always asks again cannot trap the editor. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (define (nag) (bred/read-string \"Nag: \" (note 'nag) #:on-cancel nag))"
                                  " (nag) (bred/y-or-n? \"Really\" (note 'r)))",
                                  "#t"));
        SUMMA_TEST_ASSERT_EQ_STR("Really (y or n) ", ed->prompt.text);
        send_text_step(eng, ed, "y");
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed->mini_mode);

        /* A callback error reaches the echo area and leaves the prompt closed. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/read-string \"Boom: \" (lambda (s) (error \"kaboom\")))", "#t"));
        send_key_step(eng, ed, KM_KEY_ENTER, 0);
        SUMMA_TEST_ASSERT(strstr(ed->echo, "Prompt error (Boom: ): ") != nullptr);
        SUMMA_TEST_ASSERT(strstr(ed->echo, "kaboom") != nullptr);
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed->mini_mode);

        /* Bad calls raise and open nothing. */
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/read-string \"P: \" \"(car 1)\")", "expects (prompt procedure"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/read-string \"P: \" car #:nope 1)", "#:nope"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/read-string \"P: \" car #:initial)", "#:initial"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/y-or-n? \"P: \" car #:initial \"y\")", "#:initial"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/completing-read \"P: \" '(1 2) car)", "list-or-procedure"));
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed->mini_mode);
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/read-string \"P: \" car #:initial #f #:on-cancel #f)", "#t"));

        SUMMA_TEST_ASSERT(
            eval_is(ed, "(bred/message \"~a and ~s ~~ ~a\" \"x\" \"y\" '(1 b))", "\"x and \"y\" ~ (1 b)\""));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/message \"~a\")", "not enough arguments"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/message \"100~\")", "unknown directive"));
        /* The editor is freed with a prompt still open. */
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed->mini_mode);
    }
}

static void test_scheme_prompt_completion(void) {
    char dir[128];
    char file[192];
    snprintf(dir, sizeof(dir), "/tmp/bred_prompt_%d", (int)getpid());
    snprintf(file, sizeof(file), "%s/notes.txt", dir);
    SUMMA_TEST_ASSERT_EQ(0, mkdir(dir, 0700));
    write_test_file(file, "x", 1u);

    SCOPED_BRED_ENG(eng, 640u, 400u)
    SCOPED_BRED_ED(ed, eng) {
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (define got #f) (define (take s) (set! got s)) #t)", "#t"));

        /* A list is filtered by prefix; Tab extends, then cycles. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/completing-read \"Fruit: \" '(\"plum\" \"peach\" \"pear\") take)", "#t"));
        send_text_step(eng, ed, "pe");
        send_key_step(eng, ed, KM_KEY_TAB, 0);
        SUMMA_TEST_ASSERT_EQ(2u, ed->mini_cand_count);
        SUMMA_TEST_ASSERT_EQ_STR("pea", ed->mini_input);
        bred_editor_render(ed, eng);
        send_text_step(eng, ed, "r");
        send_key_step(eng, ed, KM_KEY_TAB, 0);
        send_key_step(eng, ed, KM_KEY_ENTER, 0);
        SUMMA_TEST_ASSERT(eval_is(ed, "got", "\"pear\""));

        /* A procedure sees the current input; its order and matching are its own. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (define asked '()) (bred/completing-read \"Dyn: \""
                                  " (lambda (in) (set! asked (cons in asked))"
                                  "   (list (string-append \"z-\" in) (string-append in \"-a\"))) take))",
                                  "#t"));
        send_text_step(eng, ed, "q");
        send_key_step(eng, ed, KM_KEY_TAB, 0);
        SUMMA_TEST_ASSERT_EQ_STR("z-q", ed->mini_input);
        send_key_step(eng, ed, KM_KEY_TAB, 0);
        SUMMA_TEST_ASSERT_EQ_STR("q-a", ed->mini_input);
        send_text_step(eng, ed, "b");
        send_key_step(eng, ed, KM_KEY_TAB, 0);
        SUMMA_TEST_ASSERT(eval_is(ed, "asked", "(\"q-ab\" \"q\")"));
        send_key_step(eng, ed, KM_KEY_ENTER, 0);
        SUMMA_TEST_ASSERT(eval_is(ed, "got", "\"z-q-ab\""));

        /* The common prefix never ends inside a character: U+00E9 and U+00E8 share their first byte. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/completing-read \"U: \" '(\"ab\\xe9;\" \"ab\\xe8;\") take)", "#t"));
        send_text_step(eng, ed, "a");
        send_key_step(eng, ed, KM_KEY_TAB, 0);
        SUMMA_TEST_ASSERT_EQ_STR("ab", ed->mini_input);

        /* Failing procedures report and keep the prompt; one that replaces the prompt is left alone. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/completing-read \"E: \" (lambda (in) (error \"kaboom\")) take)", "#t"));
        send_key_step(eng, ed, KM_KEY_TAB, 0);
        SUMMA_TEST_ASSERT(strstr(ed->echo, "kaboom") != nullptr);
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_SCHEME, ed->mini_mode);
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/completing-read \"E: \" (lambda (in) 7) take)", "#t"));
        send_key_step(eng, ed, KM_KEY_TAB, 0);
        SUMMA_TEST_ASSERT(strstr(ed->echo, "must return a list of strings") != nullptr);
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(bred/completing-read \"E: \""
                                  " (lambda (in) (bred/read-string \"New: \" take) '(\"stale\")) take)",
                                  "#t"));
        send_key_step(eng, ed, KM_KEY_TAB, 0);
        SUMMA_TEST_ASSERT_EQ_STR("New: ", ed->prompt.text);
        SUMMA_TEST_ASSERT_EQ(0u, ed->mini_cand_count);

        /* File names complete from disk and arrive as absolute paths. */
        char expr[320];
        snprintf(expr, sizeof(expr), "(bred/read-file-name \"File: \" take #:initial \"%s/../%s/no\")", dir, dir + 5);
        SUMMA_TEST_ASSERT(eval_is(ed, expr, "#t"));
        send_key_step(eng, ed, KM_KEY_TAB, 0);
        SUMMA_TEST_ASSERT(strstr(ed->mini_input, "/notes.txt") != nullptr);
        send_key_step(eng, ed, KM_KEY_ENTER, 0);
        snprintf(expr, sizeof(expr), "\"%s\"", file);
        SUMMA_TEST_ASSERT(eval_is(ed, "got", expr));
    }
    remove(file);
    rmdir(dir);
}

static void test_scheme_ranges_bell_and_picker_prompts(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 640, 400, 1));
    BredEditor      ed   = {0};
    BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&ed, &eng, &opts));
    SUMMA_TEST_ASSERT(eval_is(&ed,
                              "(begin (bred/switch-buffer! \"r.txt\") (bred/set-buffer-text! \"h\u00e9llo\\nworld\")"
                              " (bred/range-text 1 1 2 2))",
                              "\"\u00e9llo\nwo\""));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/range-text 2 3 9 99)", "\"ld\""));

    /* One undoable edit; columns are bytes */
    SUMMA_TEST_ASSERT(
        eval_is(&ed, "(begin (bred/replace-range! 1 3 2 1 \"-\") (bred/buffer-text))", "\"h\u00e9-orld\""));
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "undo"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/buffer-text)", "\"h\u00e9llo\nworld\""));

    /* Output appends leave the buffer clean and undo alone */
    SUMMA_TEST_ASSERT(eval_is(&ed,
                              "(begin (bred/mark-clean!) (bred/append-to-buffer! \"r.txt\" \"!\\nmore\")"
                              " (list (bred/line-count \"r.txt\") (bred/append-to-buffer! \"nope\" \"x\")))",
                              "(3 #f)"));
    SUMMA_TEST_ASSERT(!bred_editor_active_buffer(&ed)->dirty);

    /* Mark at a position, ordered bounds */
    SUMMA_TEST_ASSERT(
        eval_is(&ed, "(begin (bred/set-point! 1 2) (bred/set-mark! #t 3 1) (bred/region-bounds))", "(1 2 3 1)"));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(begin (bred/set-mark! #f) (bred/region-bounds))", "#f"));

    /* A command that rings the bell fails */
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/define-command! \"ring\" (lambda () (bred/bell! \"nope\")))", "#t"));
    SUMMA_TEST_ASSERT(!bred_editor_exec_command(&ed, "ring"));
    SUMMA_TEST_ASSERT_EQ_STR("nope", ed.echo);
    SUMMA_TEST_ASSERT(
        eval_is(&ed, "(bred/define-command! \"show-last\" (lambda () (bred/message! (bred/last-command))))", "#t"));
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "beginning-of-buffer"));
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "show-last"));
    SUMMA_TEST_ASSERT_EQ_STR("beginning-of-buffer", ed.echo);

    /* read-char takes one printable key */
    SUMMA_TEST_ASSERT(
        eval_is(&ed, "(begin (define got #f) (bred/read-char \"Char: \" (lambda (c) (set! got c))))", "#t"));
    send_text_step(&eng, &ed, "q");
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);
    SUMMA_TEST_ASSERT(eval_is(&ed, "got", "\"q\""));

    /* Fuzzy pairs score the match text and keep the order with no input; #:keys run with the highlighted label */
    SUMMA_TEST_ASSERT(eval_is(&ed,
                              "(bred/completing-read \"Pick: \" '((\"one [x]\" . \"alpha\") (\"two [y]\" . \"beta\"))"
                              " (lambda (label) (set! got label)) #:fuzzy #t"
                              " #:keys (list (cons \"C-t\" (lambda (label input) (set! got (list label input))))))",
                              "#t"));
    SUMMA_TEST_ASSERT(bred_minibuffer_is_fuzzy(&ed));
    SUMMA_TEST_ASSERT_EQ(2u, ed.mini_cand_count);
    SUMMA_TEST_ASSERT_EQ_STR("one [x]", ed.mini_candidates[0]);
    send_text_step(&eng, &ed, "bt");
    SUMMA_TEST_ASSERT_EQ(1u, ed.mini_cand_count);
    SUMMA_TEST_ASSERT_EQ_STR("two [y]", ed.mini_candidates[0]);
    send_key_step(&eng, &ed, 't', KM_MOD_CTRL);
    SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed.mini_mode);
    SUMMA_TEST_ASSERT(eval_is(&ed, "got", "(\"two [y]\" \"bt\")"));
    SUMMA_TEST_ASSERT(
        eval_is(&ed,
                "(guard (e (#t (error-object-message e))) (bred/completing-read \"P: \" '((\"a\" . \"b\")) list))",
                "\"bred/completing-read: (label . text) candidates need #:fuzzy #t\""));

    /* Paths and buffers */
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/expand-file-name \"b/../c\" \"/tmp/a\")", "\"/tmp/a/c\""));
    SUMMA_TEST_ASSERT(eval_is(&ed, "(bred/directory-files \"/no/such/dir\")", "#f"));
    SUMMA_TEST_ASSERT(
        eval_is(&ed, "(list (bred/file-language \"x.c\") (bred/buffer-special? \"r.txt\"))", "(\"C\" #f)"));

    bred_editor_free(&ed);
    km_engine_free(&eng);
}

static void test_scheme_prompt_answers(void) {
    SCOPED_BRED_ENG(eng, 640u, 400u)
    SCOPED_BRED_ED(ed, eng) {
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (define got '()) (bred/define-command! \"order\" (lambda ()"
                                  " (bred/completing-read \"Item: \" '(\"tea\") (lambda (item)"
                                  "  (bred/y-or-n? \"Milk?\" (lambda (milk) (set! got (list item milk)))))"
                                  "  #:on-cancel (lambda () (set! got 'canceled))))"
                                  " \"Order a drink\" \"Cafe\" '(\"Item: \" \"Milk? \")))",
                                  "#t"));

        /* The declaration is visible to callers and in help. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(let loop ((cs (bred/list-commands)))"
                                  " (if (equal? (cdr (assq 'name (car cs))) \"order\")"
                                  "     (cdr (assq 'prompts (car cs))) (loop (cdr cs))))",
                                  "(\"Item: \" \"Milk? \")"));
        const BredCommand* order = bred_cmd_find(ed->cmds, ed->cmd_count, "order");
        SCOPED_CSTR(desc, bred_help_build_command(order, ed->binds, ed->bind_count)) {
            SUMMA_TEST_ASSERT(strstr(desc, "Prompts  : Item: , then Milk? ") != nullptr);
        }
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/define-command! \"bad\" car \"\" \"\" '(1))", "list of strings"));

        /* Answers go to successive prompts without waiting for the user. */
        SUMMA_TEST_ASSERT(
            eval_is(ed, "(list (bred/exec-command! \"order\" '(\"tea\" \"y\")) got)", "(#t (\"tea\" #t))"));
        SUMMA_TEST_ASSERT(
            eval_is(ed, "(list (bred/exec-command! \"order\" '(\"mate\" #f)) got)", "(#t (\"mate\" #f))"));

        /* Too few or unusable answers name the prompt and leave nothing open. */
        SUMMA_TEST_ASSERT(
            eval_fails(ed, "(bred/exec-command! \"order\" '())", "no usable answer for prompt \"Item: \""));
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed->mini_mode);
        SUMMA_TEST_ASSERT(eval_is(ed, "got", "canceled"));
        SUMMA_TEST_ASSERT(
            eval_fails(ed, "(bred/exec-command! \"order\" '(\"tea\"))", "no usable answer for prompt \"Milk?"));
        SUMMA_TEST_ASSERT(eval_fails(
            ed, "(bred/exec-command! \"order\" '(\"tea\" \"maybe\"))", "no usable answer for prompt \"Milk?"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/exec-command! \"order\" '(7))", "no usable answer for prompt \"Item"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/define-command! \"bad\" car \"\" \"\" '(\"a|b\"))", "'|'"));

        /* Built-in prompts take answers too. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/switch-buffer! \"lines\") (bred/set-buffer-text! \"a\\nb\\nc\")"
                                  " (list (bred/exec-command! \"goto-line\" '(\"3\")) (bred/point-line)))",
                                  "(#t 3)"));

        /* An on-cancel that asks again leaves nothing open for a caller that cannot answer. */
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (define (nag) (bred/read-string \"Nag: \" car #:on-cancel nag))"
                                  " (bred/define-command! \"nag\" nag))",
                                  "#t"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/exec-command! \"nag\" '())", "no usable answer for prompt \"Nag"));
        SUMMA_TEST_ASSERT_EQ(BRED_MINI_NONE, ed->mini_mode);

        /* Answers never land in a prompt the user already has open. */
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "order"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/exec-command! \"order\" '(\"tea\" \"y\"))", "prompt is active"));
        SUMMA_TEST_ASSERT_EQ_STR("Item: ", ed->prompt.text);
    }
}

/* ── Extensions ─── */

typedef struct {
    char       home[96];
    char       ext_dir[160];
    char       old_home[BRED_PATH_CAP];
    KmEngine   eng;
    BredEditor ed;
} ExtEnv;

typedef ExtEnv* ExtEnvPtr;

static void ext_write(const ExtEnv* env, const char* rel, const char* text) {
    char path[320];
    snprintf(path, sizeof(path), "%s/%s", env->ext_dir, rel);
    write_test_file(path, text, strlen(text));
}

static void ext_start(ExtEnv* env, bool no_init) {
    const BredInitOptions opts = {.no_init = no_init};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&env->ed, &env->eng, &opts));
}

/* A private $HOME with an empty extension directory; the test writes files, then calls ext_start. */
static ExtEnvPtr ext_env_make(void) {
    ExtEnvPtr env = calloc(1u, sizeof(*env));
    snprintf(env->home, sizeof(env->home), "/tmp/bred_ext_XXXXXX");
    SUMMA_TEST_ASSERT(mkdtemp(env->home) != nullptr);
    const char* home = getenv("HOME");
    snprintf(env->old_home, sizeof(env->old_home), "%s", home ? home : "");
    setenv("HOME", env->home, 1);
    snprintf(env->ext_dir, sizeof(env->ext_dir), "%s/.config/bred/extensions", env->home);
    char cmd[320];
    snprintf(cmd, sizeof(cmd), "mkdir -p '%s/tool'", env->ext_dir);
    SUMMA_TEST_ASSERT_EQ(0, system(cmd));
    SUMMA_TEST_ASSERT(km_engine_init(&env->eng, 640, 400, 1));
    return env;
}

static void ext_env_free(ExtEnvPtr env) {
    bred_editor_free(&env->ed);
    km_engine_free(&env->eng);
    if (env->old_home[0])
        setenv("HOME", env->old_home, 1);
    else
        unsetenv("HOME");
    char cmd[320];
    snprintf(cmd, sizeof(cmd), "rm -rf '%s'", env->home);
    SUMMA_TEST_ASSERT_EQ(0, system(cmd));
    free(env);
}

#define SCOPED_EXT_ENV(var) SUMMA_TEST_SCOPED_VALUE(ExtEnvPtr, var, ext_env_make(), ext_env_free)

static void ext_ticks(ExtEnv* env) {
    for (int i = 0; i < 120; ++i)
        bred_editor_tick(&env->ed);
}

static bool ext_log_has(ExtEnv* env, const char* needle) {
    char*      log = bred_buffer_to_string(&env->ed.buffers[1], nullptr);
    const bool hit = log && strstr(log, needle) != nullptr;
    free(log);
    return hit;
}

static bool ext_echo_after(ExtEnv* env, const char* cmd, const char* expected) {
    env->ed.echo[0] = '\0';
    const bool ok   = bred_editor_exec_command(&env->ed, cmd) && strcmp(env->ed.echo, expected) == 0;
    if (!ok)
        fprintf(stderr, "%s: expected echo '%s', got '%s'\n", cmd, expected, env->ed.echo);
    return ok;
}

static void test_extension_hot_reload(void) {
    SCOPED_EXT_ENV(env) {
        BredEditor* ed = &env->ed;
        ext_write(env,
                  "greet.scm",
                  "(define hits 0)\n"
                  "(define (greet) (bred/message! \"v1\"))\n"
                  "(bred/define-command! \"greet\" (lambda () (greet)))\n"
                  "(bred/define-command! \"only-v1\" greet)\n"
                  "(bred/bind-key! \"C-c 1\" \"greet\")\n"
                  "(bred/add-hook! \"mode-hook\" (lambda () (set! hits (+ hits 1))))\n");
        ext_write(env, "tool/main.scm", "(bred/load-file \"part.scm\")\n");
        ext_write(env, "tool/part.scm", "(bred/define-command! \"tool\" (lambda () (bred/message! \"tool\")))\n");
        ext_write(env, "blank.scm", "; nothing yet\n");
        ext_write(env, ".#greet.scm", "(error \"editor lock file\")\n");
        ext_start(env, false);

        SUMMA_TEST_ASSERT(eval_is(
            ed, "(map (lambda (e) (cdr (assq 'name e))) (bred/list-extensions))", "(\"blank\" \"greet\" \"tool\")"));
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(map (lambda (k) (cdr (assq k (cadr (bred/list-extensions)))))"
                                  " '(loaded error commands keys hooks modes))",
                                  "(#t \"\" (\"greet\" \"only-v1\") (\"C-c 1\") (\"mode-hook\") ())"));
        SUMMA_TEST_ASSERT(ext_echo_after(env, "greet", "v1"));
        SUMMA_TEST_ASSERT(ext_echo_after(env, "tool", "tool"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/run-hooks! \"mode-hook\")", "1"));

        ext_write(env,
                  "greet.scm",
                  "(define hits 100)\n"
                  "(bred/define-command! \"greet\" (lambda () (bred/message! \"v2\")))\n"
                  "(bred/bind-key! \"C-c 2\" \"greet\")\n"
                  "(bred/add-hook! \"mode-hook\" (lambda () (set! hits (+ hits 10))))\n");
        ext_ticks(env);
        SUMMA_TEST_ASSERT(ext_echo_after(env, "greet", "v2"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(list (bred/run-hooks! \"mode-hook\") hits)", "(1 110)"));
        SUMMA_TEST_ASSERT(bred_cmd_find(ed->cmds, ed->cmd_count, "only-v1") == nullptr);
        SUMMA_TEST_ASSERT(eval_is(ed, "(cdr (assq 'keys (cadr (bred/list-extensions))))", "(\"C-c 2\")"));

        /* Reloading again, by hand or through reload-init, changes nothing. */
        const size_t cmds  = ed->cmd_count;
        const size_t binds = ed->bind_count;
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/reload-extension! \"greet\")", "#t"));
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "reload-init"));
        SUMMA_TEST_ASSERT_EQ(cmds, ed->cmd_count);
        SUMMA_TEST_ASSERT_EQ(binds, ed->bind_count);
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/run-hooks! \"mode-hook\")", "1"));
        summa_scheme_collect_cycles();
        SUMMA_TEST_ASSERT(ext_echo_after(env, "greet", "v2"));
    }
}

/* A new language is one .scm file in the extension directory: no C, no rebuild. It loads after the built-in modes, so
 * it can also restyle one of them. */
static void test_extension_adds_a_language(void) {
    SCOPED_EXT_ENV(env) {
        BredEditor* ed = &env->ed;
        ext_write(env,
                  "lox.scm",
                  "(bred/define-mode! \"Lox\" #:file-patterns '(\"*.lox\") #:comment \"// \")\n"
                  "(bred/define-highlighter! \"Lox\"\n"
                  "  '((\"//.*\" comment)\n"
                  "    (\"\\\"\" string #:end \"\\\"\")\n"
                  "    (\"[A-Za-z_]+\" default #:words ((keyword \"fun\" \"var\" \"return\")))))\n"
                  "(bred/define-highlighter! \"JSON\" '((\".+\" comment)))\n");
        ext_start(env, false);

        char path[160];
        snprintf(path, sizeof(path), "%s/hello.lox", env->home);
        const char* const text = "fun hi() { return \"hi\"; } // greet\n";
        write_test_file(path, text, strlen(text));
        SUMMA_TEST_ASSERT(bred_editor_open_file(ed, path) != BRED_INVALID_IDX);
        SUMMA_TEST_ASSERT(eval_is(ed, "(list (bred/buffer-mode) (bred/mode-comment-prefix))", "(\"Lox\" \"// \")"));
        BredBuffer* const         buf   = bred_editor_active_buffer(ed);
        const BredSpanList* const spans = bred_syntax_cache_get_line(buf, 0u);
        SUMMA_TEST_ASSERT(spans != nullptr);
        if (spans) {
            const char* const line = buf->lines[0].text;
            SUMMA_TEST_ASSERT(span_text_has_kind(line, spans, "fun", BRED_TOK_KEYWORD));
            SUMMA_TEST_ASSERT(span_text_has_kind(line, spans, "return", BRED_TOK_KEYWORD));
            SUMMA_TEST_ASSERT(span_text_has_kind(line, spans, "\"hi\"", BRED_TOK_STRING));
            SUMMA_TEST_ASSERT(span_text_has_kind(line, spans, "// greet", BRED_TOK_COMMENT));
            SUMMA_TEST_ASSERT(!span_text_has_kind(line, spans, "hi", BRED_TOK_KEYWORD));
        }

        /* The built-in JSON highlighter gave way to the extension's. */
        snprintf(path, sizeof(path), "%s/data.json", env->home);
        write_test_file(path, "{\"a\": 1}", 8u);
        SUMMA_TEST_ASSERT(bred_editor_open_file(ed, path) != BRED_INVALID_IDX);
        SUMMA_TEST_ASSERT_EQ(BRED_MODE_JSON, bred_editor_active_buffer(ed)->mode);
        const BredSpanList* const json = bred_syntax_cache_get_line(bred_editor_active_buffer(ed), 0u);
        SUMMA_TEST_ASSERT(json != nullptr && json->count == 1u && json->items[0].kind == BRED_TOK_COMMENT);
    }
}

static void test_extension_load_errors_keep_previous_version(void) {
    SCOPED_EXT_ENV(env) {
        BredEditor* ed = &env->ed;
        ext_write(env,
                  "greet.scm",
                  "(define (text) \"good\")\n"
                  "(bred/define-command! \"greet\" (lambda () (bred/message! (text))))\n"
                  "(bred/add-hook! \"mode-hook\" (lambda () #t))\n");
        ext_write(env, "late.scm", "\n(car 5)\n");
        ext_start(env, false);
        SUMMA_TEST_ASSERT(ext_echo_after(env, "greet", "good"));
        SUMMA_TEST_ASSERT(ext_log_has(env, "/extensions/late.scm:2: "));

        /* A syntax error is found before anything in the file runs. */
        ext_write(env, "greet.scm", "(define (text) \"bad\")\n\n(bred/define-command! \"greet\"\n");
        ext_ticks(env);
        SUMMA_TEST_ASSERT(ext_log_has(env, "/extensions/greet.scm:3: "));
        SUMMA_TEST_ASSERT(ext_echo_after(env, "greet", "good"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/run-hooks! \"mode-hook\")", "1"));

        /* A run-time error undoes what the file already registered and redefined. */
        ext_write(env,
                  "greet.scm",
                  "(define (text) \"bad\")\n"
                  "(bred/define-command! \"greet\" (lambda () (bred/message! \"half\")))\n"
                  "(bred/define-command! \"half\" (lambda () #t))\n"
                  "(bred/remove-hook! \"mode-hook\")\n"
                  "\n(error \"boom\")\n");
        SUMMA_TEST_ASSERT(eval_is(ed, "(guard (e (#t 'raised)) (bred/reload-extension! \"greet\"))", "raised"));
        SUMMA_TEST_ASSERT(ext_log_has(env, "/extensions/greet.scm:6: "));
        SUMMA_TEST_ASSERT(ext_echo_after(env, "greet", "good"));
        SUMMA_TEST_ASSERT(bred_cmd_find(ed->cmds, ed->cmd_count, "half") == nullptr);
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/run-hooks! \"mode-hook\")", "1"));

        /* Fixing a file recovers it, including one that never loaded. */
        ext_write(env, "greet.scm", "(bred/define-command! \"greet\" (lambda () (bred/message! \"fixed\")))\n");
        ext_write(env, "late.scm", "(bred/define-command! \"late\" (lambda () (bred/message! \"late\")))\n");
        ext_ticks(env);
        SUMMA_TEST_ASSERT(ext_echo_after(env, "greet", "fixed"));
        SUMMA_TEST_ASSERT(ext_echo_after(env, "late", "late"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/run-hooks! \"mode-hook\")", "0"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(cdr (assq 'error (car (bred/list-extensions))))", "\"\""));
    }
}

static void test_extension_prompt_declarations(void) {
    SCOPED_EXT_ENV(env) {
        BredEditor* ed = &env->ed;
        ext_write(env, "one.scm", "(bred/define-command! \"ask\" (lambda () #t) \"\" \"\" '(\"One: \"))\n");
        ext_write(env, "two.scm", "(bred/define-command! \"ask\" (lambda () #t) \"\" \"\" '(\"Two: \"))\n");
        ext_start(env, false);
        const char* asks = "(let loop ((cs (bred/list-commands)))"
                           " (if (equal? (cdr (assq 'name (car cs))) \"ask\")"
                           "     (cdr (assq 'prompts (car cs))) (loop (cdr cs))))";
        SUMMA_TEST_ASSERT(eval_is(ed, asks, "(\"Two: \")"));

        /* A failed load restores the declaration, and unloading brings back the one that was replaced. */
        ext_write(env, "two.scm", "(bred/define-command! \"ask\" (lambda () #t) \"\" \"\" '(\"Bad: \"))\n(car 5)\n");
        SUMMA_TEST_ASSERT(eval_is(ed, "(guard (e (#t 'raised)) (bred/reload-extension! \"two\"))", "raised"));
        SUMMA_TEST_ASSERT(eval_is(ed, asks, "(\"Two: \")"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/unload-extension! \"two\")", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, asks, "(\"One: \")"));
    }
}

static void test_extension_commands_unload_and_save(void) {
    SCOPED_EXT_ENV(env) {
        BredEditor* ed = &env->ed;
        ext_write(env,
                  "over.scm",
                  "(bred/define-command! \"word-count\" (lambda () (bred/message! \"over\")))\n"
                  "(bred/bind-key! \"C-x w\" \"over-only\")\n"
                  "(bred/add-hook! \"mode-hook\" \"(shared)\")\n");
        ext_write(env,
                  "over2.scm",
                  "(define (shared) #t)\n"
                  "(bred/define-command! \"word-count\" (lambda () (bred/message! \"over2\")))\n"
                  "(bred/add-hook! \"mode-hook\" \"(shared)\")\n"
                  "(bred/load-extension! \"over\")\n");

        /* -q skips the directory, but an extension can still be loaded by name. */
        ext_start(env, true);
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(map (lambda (e) (map (lambda (k) (cdr (assq k e))) '(name loaded commands)))"
                                  " (bred/list-extensions))",
                                  "((\"over\" #f ()) (\"over2\" #f ()))"));
        const size_t cmds  = ed->cmd_count;
        const size_t binds = ed->bind_count;

        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "load-extension"));
        send_text_step(&env->eng, ed, "over");
        send_key_step(&env->eng, ed, KM_KEY_ENTER, 0);
        SUMMA_TEST_ASSERT_EQ_STR("Loaded extension over", ed->echo);
        SUMMA_TEST_ASSERT(ext_echo_after(env, "word-count", "over"));

        /* Extensions cannot load each other: a rollback could not undo the inner one. */
        SUMMA_TEST_ASSERT(eval_is(ed, "(guard (e (#t 'no)) (bred/load-extension! \"over2\"))", "no"));
        ext_write(env,
                  "over2.scm",
                  "(define (shared) #t)\n"
                  "(bred/define-command! \"word-count\" (lambda () (bred/message! \"over2\")))\n"
                  "(bred/add-hook! \"mode-hook\" \"(shared)\")\n");
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/reload-extension! \"over2\")", "#t"));
        SUMMA_TEST_ASSERT(ext_echo_after(env, "word-count", "over2"));

        /* Unloading from under another extension, then the top one, gets back to the built-in. */
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "unload-extension"));
        send_text_step(&env->eng, ed, "over");
        send_key_step(&env->eng, ed, KM_KEY_ENTER, 0);
        SUMMA_TEST_ASSERT_EQ_STR("Unloaded extension over", ed->echo);
        SUMMA_TEST_ASSERT(ext_echo_after(env, "word-count", "over2"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/run-hooks! \"mode-hook\")", "1"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/unload-extension! \"over2\")", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/run-hooks! \"mode-hook\")", "0"));
        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "word-count"));
        SUMMA_TEST_ASSERT(strstr(ed->echo, "Words: ") != nullptr);
        SUMMA_TEST_ASSERT_EQ(cmds, ed->cmd_count);
        SUMMA_TEST_ASSERT_EQ(binds, ed->bind_count);
        BredKeyChord chord = {0};
        SUMMA_TEST_ASSERT(bred_key_parse_chord("C-x w", &chord));
        SUMMA_TEST_ASSERT_EQ_STR("word-count",
                                 bred_keymap_lookup_seq(ed->binds, ed->bind_count, chord.strokes, chord.len));
        SUMMA_TEST_ASSERT(eval_is(ed, "(guard (e (#t 'gone)) (bred/unload-extension! \"over\"))", "gone"));

        /* Saving a visited extension reloads it even when polling is off. */
        ext_write(env, "saved.scm", "(bred/define-command! \"saved\" (lambda () (bred/message! \"one\")))\n");
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/load-extension! \"~/.config/bred/extensions/saved.scm\")", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/set-extension-auto-reload! #f)", "#t"));
        ext_write(env, "saved.scm", "(bred/define-command! \"saved\" (lambda () (bred/message! \"two!\")))\n");
        ext_ticks(env);
        SUMMA_TEST_ASSERT(ext_echo_after(env, "saved", "one"));
        char path[320];
        snprintf(path, sizeof(path), "%s/saved.scm", env->ext_dir);
        SUMMA_TEST_ASSERT(bred_editor_open_file(ed, path) != BRED_INVALID_IDX);
        SUMMA_TEST_ASSERT(bred_editor_save_active_buffer(ed, nullptr));
        SUMMA_TEST_ASSERT(ext_echo_after(env, "saved", "two!"));

        SUMMA_TEST_ASSERT(bred_editor_exec_command(ed, "list-extensions"));
        SCOPED_CSTR(txt, bred_buffer_to_string(bred_editor_active_buffer(ed), nullptr)) {
            SUMMA_TEST_ASSERT(strstr(txt, "saved") != nullptr && strstr(txt, "/extensions/saved.scm") != nullptr);
        }
    }
}

/* Timers and buffer-local hooks follow their extension through a reload, a failed reload, and an unload. */
static void test_extension_timers_and_local_hooks(void) {
    SCOPED_EXT_ENV(env) {
        BredEditor* ed      = &env->ed;
        const char* version = "(bred/run-at-time 1 1 (lambda () (set! ticks (+ ticks 1))))\n"
                              "(bred/add-hook! \"mode-hook\" (lambda () (set! modes (+ modes 1))) #t)\n";
        const char* counts  = "(begin (bred/run-hooks! \"mode-hook\") (list ticks modes user))";
        char        broken[512];
        snprintf(broken, sizeof(broken), "%s(bred/cancel-timer! user-timer)\n(error \"boom\")\n", version);
        ext_write(env, "tick.scm", version);
        ext_start(env, true);
        ed->test_clock_s = 100.0;
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (define ticks 0) (define modes 0) (define user 0)"
                                  " (define user-timer (bred/run-at-time 1 1 (lambda () (set! user (+ user 1)))))"
                                  " (bred/load-extension! \"tick\") (bred/reload-extension! \"tick\"))",
                                  "#t"));
        ed->test_clock_s = 101.0;
        bred_editor_poll(ed);
        SUMMA_TEST_ASSERT(eval_is(ed, counts, "(1 1 1)"));

        ext_write(env, "tick.scm", broken);
        SUMMA_TEST_ASSERT(eval_is(ed, "(guard (e (#t 'raised)) (bred/reload-extension! \"tick\"))", "raised"));
        ed->test_clock_s = 102.0;
        bred_editor_poll(ed);
        SUMMA_TEST_ASSERT(eval_is(ed, counts, "(2 2 2)"));

        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/unload-extension! \"tick\")", "#t"));
        ed->test_clock_s = 103.0;
        bred_editor_poll(ed);
        SUMMA_TEST_ASSERT(eval_is(ed, counts, "(2 2 3)"));
    }
}

static void test_extension_modes(void) {
    static const char* const V1 = "(define todo-km (bred/make-keymap))\n"
                                  "(bred/define-command! \"todo-n\" (lambda () (bred/message! \"v1\")))\n"
                                  "(bred/keymap-set! todo-km \"n\" \"todo-n\")\n"
                                  "(bred/keymap-set! shared-km \"n\" \"todo-n\")\n"
                                  "(bred/keymap-set! shared-km \"C-c 3\" \"todo-n\")\n"
                                  "(bred/define-mode! \"Todo\" #:keymap todo-km #:parent \"Go\"\n"
                                  "  #:file-patterns '(\"*.todo\") #:on-exit (lambda () (bred/message! \"left\")))\n"
                                  "(bred/define-minor-mode! \"Todo Extra\")\n"
                                  "(bred/define-mode! \"C\" #:keymap todo-km #:file-patterns '(\"*.cee\"))\n";
    SCOPED_EXT_ENV(env) {
        BredEditor* ed = &env->ed;
        ext_start(env, true);
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (define shared-km (bred/make-keymap))"
                                  " (bred/define-command! \"mine\" (lambda () (bred/message! \"mine\")))"
                                  " (bred/keymap-set! shared-km \"n\" \"mine\")"
                                  " (bred/define-mode! \"Shared\" #:keymap shared-km))",
                                  "#t"));
        const size_t bind_count = ed->modes.keymaps[0].count;
        ext_write(env, "todo.scm", V1);
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/load-extension! \"todo\")", "#t"));
        SUMMA_TEST_ASSERT(
            eval_is(ed, "(cdr (assq 'modes (car (bred/list-extensions))))", "(\"C\" \"Todo\" \"Todo Extra\")"));
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/define-mode! \"Todo Child\" #:parent \"Todo\")"
                                  " (bred/switch-buffer! \"kid\") (bred/set-buffer-mode! \"Todo Child\")"
                                  " (bred/switch-buffer! \"a.todo\") (bred/toggle-minor-mode! \"Todo Extra\")"
                                  " (list (bred/buffer-mode) (bred/buffer-minor-modes) (bred/mode-comment-prefix)))",
                                  "(\"Todo\" (\"Todo Extra\") \"// \")"));
        tab_test_send_key(ed, 'n', 0);
        SUMMA_TEST_ASSERT_EQ_STR("v1", ed->echo);

        /* A hot reload keeps the buffer in the mode, now with the new keymap. */
        ext_write(env,
                  "todo.scm",
                  "(define todo-km (bred/make-keymap))\n"
                  "(bred/define-command! \"todo-p\" (lambda () (bred/message! \"v2\")))\n"
                  "(bred/keymap-set! todo-km \"p\" \"todo-p\")\n"
                  "(bred/define-mode! \"Todo\" #:keymap todo-km)\n");
        ext_ticks(env);
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(list (bred/buffer-mode) (bred/buffer-minor-modes) (bred/mode-comment-prefix))",
                                  "(\"Todo\" () \"; \")"));
        tab_test_send_key(ed, 'p', 0);
        SUMMA_TEST_ASSERT_EQ_STR("v2", ed->echo);
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/buffer-text)", "\"\""));

        /* A failed load leaves the old mode working and nothing of the new one. */
        ext_write(env,
                  "todo.scm",
                  "(bred/keymap-set! todo-km \"p\" \"mine\")\n"
                  "(bred/keymap-set! shared-km \"x\" \"mine\")\n"
                  "(bred/define-mode! \"Todo\" #:on-enter (lambda () #t))\n"
                  "(bred/define-mode! \"Half\" #:file-patterns '(\"*.half\"))\n"
                  "(bred/define-mode! \"Rust\" #:file-patterns '(\"*.rusty\"))\n"
                  "(bred/create-special-buffer! \"*half*\" \"Half\")\n"
                  "(error \"boom\")\n");
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/reload-extension! \"todo\")", "boom"));
        summa_scheme_collect_cycles();
        SUMMA_TEST_ASSERT_EQ(bind_count, ed->modes.keymaps[0].count);
        tab_test_send_key(ed, 'p', 0);
        SUMMA_TEST_ASSERT_EQ_STR("v2", ed->echo);
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/set-buffer-mode! \"Half\")", "unknown mode"));
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/switch-buffer! \"*half*\") (let ((half (bred/buffer-mode)))"
                                  " (bred/switch-buffer! \"b.half\") (let ((b (bred/buffer-mode)))"
                                  " (bred/switch-buffer! \"b.rs\") (list half b (bred/buffer-mode)))))",
                                  "(\"Fundamental\" \"Fundamental\" \"Rust\")"));

        /* Unloading removes the modes, brings back what they covered, and frees their buffers. */
        ext_write(env, "todo.scm", V1);
        SUMMA_TEST_ASSERT(eval_is(ed, "(bred/reload-extension! \"todo\")", "#t"));
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/switch-buffer! \"shared\") (bred/set-buffer-mode! \"Shared\")"
                                  " (bred/switch-buffer! \"x.cee\") (bred/buffer-mode))",
                                  "\"C\""));
        tab_test_send_key(ed, 'n', 0);
        SUMMA_TEST_ASSERT_EQ_STR("v1", ed->echo);
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/switch-buffer! \"a.todo\") (bred/toggle-minor-mode! \"Todo Extra\")"
                                  " (bred/unload-extension! \"todo\")"
                                  " (list (bred/buffer-mode) (bred/buffer-minor-modes)))",
                                  "(\"Fundamental\" ())"));
        SUMMA_TEST_ASSERT(!ext_log_has(env, "left"));
        summa_scheme_collect_cycles();
        SUMMA_TEST_ASSERT_EQ(bind_count, ed->modes.keymaps[0].count);
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/set-buffer-mode! \"Todo\")", "unknown mode"));
        SUMMA_TEST_ASSERT(eval_fails(ed, "(bred/toggle-minor-mode! \"Todo Extra\")", "Todo Extra"));
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(map (lambda (name) (bred/switch-buffer! name)"
                                  "  (list (bred/buffer-mode) (bred/mode-comment-prefix)))"
                                  " '(\"new.todo\" \"new.cee\" \"new.c\" \"kid\"))",
                                  "((\"Fundamental\" \"; \") (\"Fundamental\" \"; \") (\"C\" \"// \")"
                                  " (\"Todo Child\" \"; \"))"));
        SUMMA_TEST_ASSERT(eval_is(ed, "(begin (bred/switch-buffer! \"shared\") (bred/buffer-mode))", "\"Shared\""));
        tab_test_send_key(ed, 'n', 0);
        SUMMA_TEST_ASSERT_EQ_STR("mine", ed->echo);

        /* An uncovered definition cannot close a loop of parents, and a dead mode may change kind. */
        ext_write(env, "todo.scm", "(bred/define-mode! \"X\")\n");
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (bred/define-mode! \"Y\") (bred/define-mode! \"X\" #:parent \"Y\")"
                                  " (bred/load-extension! \"todo\") (bred/define-mode! \"Y\" #:parent \"X\")"
                                  " (bred/unload-extension! \"todo\") (bred/define-minor-mode! \"todo\")"
                                  " (bred/switch-buffer! \"kid\") (bred/set-buffer-mode! \"Y\")"
                                  " (list (bred/mode-comment-prefix) (bred/toggle-minor-mode! \"todo\")"
                                  "  (bred/buffer-minor-modes)))",
                                  "(\"; \" #t (\"todo\"))"));
    }
}

/* Callbacks may free the very definition or revert procedure that is running. */
static void test_scheme_mode_callbacks_replace_themselves(void) {
    SCOPED_BRED_TAB_ENV(env, 800u, 600u) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        SUMMA_TEST_ASSERT(
            eval_is(ed,
                    "(begin (define ran '()) (define (note x) (set! ran (cons x ran)))"
                    " (define (many) (let loop ((i 0)) (if (< i 80) (begin"
                    "   (bred/define-mode! (string-append \"m\" (number->string i))) (loop (+ i 1))))))"
                    " (define (def!) (let ((tag (list 'self)))"
                    "   (bred/define-mode! \"Self\" #:on-enter (lambda () (many) (def!) (note (cons 'in tag)))"
                    "     #:on-exit (lambda () (def!) (note (cons 'out tag))))))"
                    " (define (def-minor!) (let ((tag (list 'minor)))"
                    "   (bred/define-minor-mode! \"Self Minor\" #:on-enter (lambda () (def-minor!) (note "
                    "(cons 'in tag)))"
                    "     #:on-exit (lambda () (def-minor!) (note (cons 'out tag))))))"
                    " (def!) (def-minor!) (bred/switch-buffer! \"me\") (bred/set-buffer-mode! \"Self\")"
                    " (bred/toggle-minor-mode! \"Self Minor\") (bred/toggle-minor-mode! \"Self Minor\")"
                    " (bred/set-buffer-mode! \"C\") (reverse ran))",
                    "((in self) (in minor) (out minor) (out self))"));
        SUMMA_TEST_ASSERT(eval_is(ed,
                                  "(begin (set! ran '()) (define (open! depth) (let ((tag (list depth)))"
                                  "   (bred/create-special-buffer! \"*self*\" \"Self\""
                                  "     #:revert (lambda () (if (< depth 2) (open! (+ depth 1))) (note tag)))))"
                                  " (open! 0) (bred/switch-buffer! \"*self*\") (bred/revert-buffer!) ran)",
                                  "((2) (0) (1) (2) (in self))"));
        SUMMA_TEST_ASSERT(bred_editor_active_buffer(ed)->read_only);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("bred_test", argc, argv);
    SUMMA_TEST_RUN(test_buffer_insert_kill_yank_and_undo);
    SUMMA_TEST_RUN(test_sexpr_extraction_and_editor_eval);
    SUMMA_TEST_RUN(test_scheme_programmable_commands_and_keybinds);
    SUMMA_TEST_RUN(test_delta_undo_redo_coalescing_and_dirty);
    SUMMA_TEST_RUN(test_split_tree_and_per_pane_cursors);
    SUMMA_TEST_RUN(test_help_system_and_command_registry);
    SUMMA_TEST_RUN(test_minibuffer_completion_history_and_lifecycle);
    SUMMA_TEST_RUN(test_syntax_highlighting_modes_and_parens);
    SUMMA_TEST_RUN(test_syntax_highlighting_extended_languages);
    SUMMA_TEST_RUN(test_navigation_scrolling_and_ergonomics);
    SUMMA_TEST_RUN(test_mark_region_kill_ring_and_clipboard);
    SUMMA_TEST_RUN(test_isearch_query_replace_and_goto_line);
    SUMMA_TEST_RUN(test_mouse_focus_cursor_selection_scroll_and_divider);
    SUMMA_TEST_RUN(test_side_divider_drag_survives_background_work);
    SUMMA_TEST_RUN(test_sexpr_scanner_edge_cases);
    SUMMA_TEST_RUN(test_disk_scheme_runtime_typed_api_and_hooks);
    SUMMA_TEST_RUN(test_scheme_defcmd_describe_bindings_and_ttf);
    SUMMA_TEST_RUN(test_scheme_procedure_commands);
    SUMMA_TEST_RUN(test_scheme_procedure_hooks);
    SUMMA_TEST_RUN(test_scheme_command_hooks);
    SUMMA_TEST_RUN(test_scheme_after_change_hook);
    SUMMA_TEST_RUN(test_scheme_buffer_and_window_hooks);
    SUMMA_TEST_RUN(test_scheme_exit_hook);
    SUMMA_TEST_RUN(test_scheme_buffer_local_hooks);
    SUMMA_TEST_RUN(test_scheme_hooks_and_mode_callbacks);
    SUMMA_TEST_RUN(test_scheme_failing_hooks_are_removed);
    SUMMA_TEST_RUN(test_scheme_timers);
    SUMMA_TEST_RUN(test_scheme_idle_timers);
    SUMMA_TEST_RUN(test_reload_init_replaces_timers_and_hooks);
    SUMMA_TEST_RUN(test_scheme_list_commands_and_eval_expression);
    SUMMA_TEST_RUN(test_scheme_prompts);
    SUMMA_TEST_RUN(test_scheme_prompt_completion);
    SUMMA_TEST_RUN(test_scheme_prompt_answers);
    SUMMA_TEST_RUN(test_scheme_ranges_bell_and_picker_prompts);
    SUMMA_TEST_RUN(test_dired_and_fuzzy_project_find_file);
    SUMMA_TEST_RUN(test_grep_compile_and_jump_to_error);
    SUMMA_TEST_RUN(test_next_error_steps_the_latest_results);
    SUMMA_TEST_RUN(test_compile_recompile_history_async_and_scheme_api);
    SUMMA_TEST_RUN(test_makefile_parser_discovery_and_vars);
    SUMMA_TEST_RUN(test_make_picker_compile_integration_and_scheme_api);
    SUMMA_TEST_RUN(test_transient_project_dir_soft_association);
    SUMMA_TEST_RUN(test_kmacro_and_rectangle_editing);
    SUMMA_TEST_RUN(test_r7rs_sld_library_paths_and_bred_helpers);
    SUMMA_TEST_RUN(test_xref_imenu_and_marker_stack);
    SUMMA_TEST_RUN(test_inline_diagnostics_overlays_and_navigation);
    SUMMA_TEST_RUN(test_dabbrev_occur_registers_and_smart_tab);
    SUMMA_TEST_RUN(test_r7rs_large_bred_extras_commands);
    SUMMA_TEST_RUN(test_os_shortcuts_selection_and_minibuffer_clipboard);
    SUMMA_TEST_RUN(test_cmd_ctrl_zoom_and_dynamic_ttf_reload);
    SUMMA_TEST_RUN(test_split_resize_balance_swap_rotate_transpose_and_windmove);
    SUMMA_TEST_RUN(test_scheme_repl_capture_and_nonblocking_shell);
    SUMMA_TEST_RUN(test_regex_isearch_query_replace_and_project_grep);
    SUMMA_TEST_RUN(test_incremental_syntax_cache_and_nested_states);
    SUMMA_TEST_RUN(test_bred_embedded_terminal);
    SUMMA_TEST_RUN(test_bred_embedded_terminal_clipboard_and_cross_platform_shortcuts);
    SUMMA_TEST_RUN(test_multi_buffer_tab_bar_and_navigation);
    SUMMA_TEST_RUN(test_tab_drag_splits_panes);
    SUMMA_TEST_RUN(test_bred_fallback_font_preserved_across_zoom_and_scheme_api);
    SUMMA_TEST_RUN(test_shift_tab_dedent);
    SUMMA_TEST_RUN(test_extension_guide_matches_registered_primitives);
    SUMMA_TEST_RUN(test_extension_guide_examples_evaluate);
    SUMMA_TEST_RUN(test_multibyte_editing);
    SUMMA_TEST_RUN(test_split_tree_docking);
    SUMMA_TEST_RUN(test_scheme_window_api);
    SUMMA_TEST_RUN(test_scheme_popup);
    SUMMA_TEST_RUN(test_scheme_buttons_and_status_lines);
    SUMMA_TEST_RUN(test_scheme_side_panel_example);
    SUMMA_TEST_RUN(test_scheme_mode_keymaps);
    SUMMA_TEST_RUN(test_scheme_mode_lifecycle);
    SUMMA_TEST_RUN(test_scheme_mode_detection);
    SUMMA_TEST_RUN(test_scheme_special_buffers);
    SUMMA_TEST_RUN(test_extension_hot_reload);
    SUMMA_TEST_RUN(test_extension_load_errors_keep_previous_version);
    SUMMA_TEST_RUN(test_extension_adds_a_language);
    SUMMA_TEST_RUN(test_extension_prompt_declarations);
    SUMMA_TEST_RUN(test_extension_commands_unload_and_save);
    SUMMA_TEST_RUN(test_extension_timers_and_local_hooks);
    SUMMA_TEST_RUN(test_extension_modes);
    SUMMA_TEST_RUN(test_scheme_mode_callbacks_replace_themselves);
    return summa_test_end();
}
