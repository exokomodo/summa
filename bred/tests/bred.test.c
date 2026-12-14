#define SUMMA_TEST_IMPLEMENTATION
#include <bred/bred_buffer.h>
#include <bred/bred_editor.h>
#include <komodo/km_raster.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>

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
    char* killed = bred_buffer_kill_line(&buf, true);
    SUMMA_TEST_ASSERT(killed != nullptr);
    SUMMA_TEST_ASSERT(strcmp(killed, " world") == 0);
    SUMMA_TEST_ASSERT(strcmp(buf.lines[0].text, "hello") == 0);
    free(killed);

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

    km_engine_inject_key(&eng, 'x', true);
    eng.input.mods = KM_MOD_CTRL;
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(ed.prefix_cx);

    km_engine_inject_key(&eng, '!', true);
    eng.input.mods = 0;
    km_engine_begin_step(&eng, 0.016f);
    bred_editor_update(&ed, &eng.input);
    km_engine_end_step(&eng, false);
    SUMMA_TEST_ASSERT(!ed.prefix_cx);
    SUMMA_TEST_ASSERT(strcmp(ed.echo, "Hello Macro!") == 0);
    BredBuffer* scratch = bred_editor_active_buffer(&ed);
    SUMMA_TEST_ASSERT(strstr(scratch->lines[scratch->cursor_line].text, ";; macro") != nullptr);

    /* describe-bindings populates *messages* and updates echo */
    SUMMA_TEST_ASSERT(bred_editor_exec_command(&ed, "describe-bindings"));
    SUMMA_TEST_ASSERT(strstr(ed.echo, "bindings to *messages*") != nullptr);
    char* msgs = bred_buffer_to_string(&ed.buffers[1], nullptr);
    SUMMA_TEST_ASSERT(msgs != nullptr && strstr(msgs, "C-x ! -> hello-macro") != nullptr);
    free(msgs);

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

int main(int argc, char** argv) {
    summa_test_begin("bred_test", argc, argv);
    SUMMA_TEST_RUN(test_buffer_insert_kill_yank_and_undo);
    SUMMA_TEST_RUN(test_sexpr_extraction_and_editor_eval);
    SUMMA_TEST_RUN(test_scheme_programmable_commands_and_keybinds);
    SUMMA_TEST_RUN(test_scheme_defcmd_describe_bindings_and_ttf);
    return summa_test_end();
}
