#define _POSIX_C_SOURCE 200809L
#define SUMMA_TEST_IMPLEMENTATION
#include <bred/bred_buffer.h>
#include <bred/bred_editor.h>
#include <komodo/km_raster.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>
#include <sys/stat.h>
#include <unistd.h>

typedef char* BredOwnedStr;

static void free_cstr_ptr(BredOwnedStr p) {
    free(p);
}

#define SCOPED_CSTR(var, init) SUMMA_TEST_SCOPED_VALUE(BredOwnedStr, var, init, free_cstr_ptr)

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

int main(int argc, char** argv) {
    summa_test_begin("bred_test", argc, argv);
    SUMMA_TEST_RUN(test_buffer_insert_kill_yank_and_undo);
    SUMMA_TEST_RUN(test_sexpr_extraction_and_editor_eval);
    SUMMA_TEST_RUN(test_scheme_programmable_commands_and_keybinds);
    SUMMA_TEST_RUN(test_delta_undo_redo_coalescing_and_dirty);
    SUMMA_TEST_RUN(test_split_tree_and_per_pane_cursors);
    SUMMA_TEST_RUN(test_help_system_and_command_registry);
    SUMMA_TEST_RUN(test_minibuffer_completion_history_and_lifecycle);
    return summa_test_end();
}
