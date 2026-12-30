#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_cartridge.h>
#include <komodo/km_console.h>
#include <komodo/km_console.h> /* verify include guard */
#include <komodo/km_engine.h>
#include <komodo/km_raster.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>

enum {
    KEY_TILDE = '`'
};

static const char* GAME = "(define updates 0)\n"
                          "(define draws 0)\n"
                          "(define seen '())\n"
                          "(define hp 10)\n"
                          "(define (see! k) (set! seen (cons k seen)))\n"
                          "(define (km-update dt)\n"
                          "  (set! updates (+ updates 1))\n"
                          "  (when (km/key-down? 119) (see! 'w-down))\n"
                          "  (when (km/key-pressed? 119) (see! 'w))\n"
                          "  (when (km/key-pressed? 27) (see! 'esc))\n"
                          "  (when (km/key-down? 27) (see! 'esc-down))\n"
                          "  (when (km/key-released? 27) (see! 'esc-up))\n"
                          "  (when (km/key-pressed? 96) (see! 'tilde))\n"
                          "  (when (km/mouse-pressed? 0) (see! 'click))\n"
                          "  (km/set-state! \"hp\" hp)\n"
                          "  (km/set-state! \"updates\" updates))\n"
                          "(define (km-draw)\n"
                          "  (set! draws (+ draws 1))\n"
                          "  (when (km/key-down? 119) (see! 'w-draw))\n"
                          "  (km/clear 20 30 40 255)\n"
                          "  (km/rect 0 (* 4 updates) 20 20 200 50 50 255))\n";

typedef struct {
    KmEngine     eng;
    KmCartridge* cart;
    KmReplayLog* record;
    bool         rasterize;
    char         err[256];
} Game;

static void game_start(Game* g, const char* source) {
    memset(g, 0, sizeof(*g));
    SUMMA_TEST_ASSERT(km_engine_init(&g->eng, 640, 360, 7));
    g->cart = km_cartridge_create(&g->eng);
    SUMMA_TEST_ASSERT(km_cartridge_enable_console(g->cart));
    SUMMA_TEST_ASSERT(km_cartridge_load_cstr(g->cart, source, g->err, sizeof(g->err)));
}

static void game_end(Game* g) {
    km_cartridge_destroy(g->cart);
    km_engine_free(&g->eng);
}

static void step(Game* g) {
    if (g->record)
        km_replay_record_frame(g->record, &g->eng.input);
    SUMMA_TEST_ASSERT(km_cartridge_step(g->cart, 1.0f / 60.0f, g->rasterize, g->err, sizeof(g->err)));
}

static void tap(Game* g, int key) {
    km_engine_inject_key(&g->eng, key, true);
    step(g);
    km_engine_inject_key(&g->eng, key, false);
    step(g);
}

static void type(Game* g, const char* text) {
    char part[KM_INPUT_TEXT_CAP];
    for (size_t n = strlen(text), i = 0; i < n; i += sizeof(part) - 1u) {
        snprintf(part, sizeof(part), "%s", text + i);
        km_engine_inject_text(&g->eng, part);
        step(g);
    }
}

static void enter(Game* g, const char* text) {
    type(g, text);
    tap(g, KM_KEY_ENTER);
}

static KmConsole* console(Game* g) {
    return km_cartridge_console(g->cart);
}

static const char* eval(Game* g, const char* expr) {
    static char out[512];
    SUMMA_TEST_ASSERT(km_cartridge_eval(g->cart, expr, out, sizeof(out), g->err, sizeof(g->err)));
    return out;
}

static bool logged(Game* g, KmConsoleLineKind kind, const char* text) {
    for (size_t i = 0; i < km_console_line_count(console(g)); ++i) {
        if (km_console_line_kind(console(g), i) == kind && strstr(km_console_line_text(console(g), i), text))
            return true;
    }
    return false;
}

static void test_off_until_enabled(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 64, 64, 1));
    KmCartridge* cart    = km_cartridge_create(&eng);
    char         err[64] = {0};
    char         out[64] = {0};
    SUMMA_TEST_ASSERT(km_cartridge_console(cart) == nullptr);
    SUMMA_TEST_ASSERT(km_cartridge_load_cstr(
        cart, "(define hit #f) (define (km-update dt) (when (km/key-pressed? 96) (set! hit #t)))", err, sizeof(err)));
    km_engine_inject_key(&eng, KEY_TILDE, true);
    SUMMA_TEST_ASSERT(km_cartridge_step(cart, 0.01f, false, err, sizeof(err)));
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart, "hit", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("#t", out);
    /* The natives exist everywhere, so a cartridge can call them without checking. */
    SUMMA_TEST_ASSERT(
        km_cartridge_eval(cart, "(list (km/console-open?) (km/console-close!))", out, sizeof(out), err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("(#f #f)", out);
    SUMMA_TEST_ASSERT(!km_cartridge_eval(cart, "(editor)", out, sizeof(out), err, sizeof(err)));
    km_cartridge_destroy(cart);
    km_engine_free(&eng);
}

static void test_pauses_and_blocks_input(void) {
    Game g;
    game_start(&g, GAME);
    step(&g);
    SUMMA_TEST_ASSERT_EQ_STR("1", eval(&g, "updates"));

    tap(&g, KEY_TILDE);
    SUMMA_TEST_ASSERT(km_console_is_open(console(&g)));
    SUMMA_TEST_ASSERT_EQ_STR("#t", eval(&g, "(km/console-open?)"));
    const uint64_t frame = g.eng.frame;
    km_engine_inject_mouse(&g.eng, 5.0f, 300.0f, KM_MOUSE_LEFT, true);
    tap(&g, 'w');
    SUMMA_TEST_ASSERT_EQ_STR("1", eval(&g, "updates"));
    SUMMA_TEST_ASSERT_EQ_STR("()", eval(&g, "seen"));
    SUMMA_TEST_ASSERT_EQ_STR("5", eval(&g, "draws"));
    SUMMA_TEST_ASSERT_EQ(frame, g.eng.frame);
    SUMMA_TEST_ASSERT(g.eng.paused);

    /* The mouse button is still held when the console closes, and nothing the console used leaks out. */
    km_engine_inject_key(&g.eng, KM_KEY_ESCAPE, true);
    step(&g);
    SUMMA_TEST_ASSERT(!km_console_is_open(console(&g)));
    SUMMA_TEST_ASSERT(!g.eng.paused);
    step(&g);
    km_engine_inject_key(&g.eng, KM_KEY_ESCAPE, false);
    step(&g);
    km_engine_inject_mouse(&g.eng, 5.0f, 300.0f, KM_MOUSE_LEFT, false);
    step(&g);
    SUMMA_TEST_ASSERT_EQ_STR("()", eval(&g, "seen"));

    /* After that, keys and clicks work as before. */
    tap(&g, KM_KEY_ESCAPE);
    km_engine_inject_mouse(&g.eng, 5.0f, 300.0f, KM_MOUSE_LEFT, true);
    step(&g);
    SUMMA_TEST_ASSERT_EQ_STR("(click esc-up esc-down esc)", eval(&g, "seen"));
    game_end(&g);
}

static void test_tilde_closes_and_stays_paused_if_paused(void) {
    Game g;
    game_start(&g, GAME);
    g.eng.paused = true;
    km_engine_inject_key(&g.eng, KEY_TILDE, true);
    km_engine_inject_text(&g.eng, "`");
    step(&g);
    km_engine_inject_text(&g.eng, "`"); /* the key repeating while held */
    step(&g);
    km_engine_inject_key(&g.eng, KEY_TILDE, false);
    step(&g);
    SUMMA_TEST_ASSERT_EQ_STR("", km_console_input_text(console(&g)));
    type(&g, "(half ");
    tap(&g, KEY_TILDE);
    SUMMA_TEST_ASSERT(!km_console_is_open(console(&g)));
    SUMMA_TEST_ASSERT(g.eng.paused);
    SUMMA_TEST_ASSERT_EQ_STR("()", eval(&g, "seen"));
    tap(&g, KEY_TILDE);
    type(&g, "typed)");
    SUMMA_TEST_ASSERT_EQ_STR("(half typed)", km_console_input_text(console(&g)));
    game_end(&g);
}

static void test_evaluates_in_the_game(void) {
    Game g;
    game_start(&g, GAME);
    tap(&g, KEY_TILDE);
    enter(&g, "(set! hp 99)");
    SUMMA_TEST_ASSERT_EQ_STR("", km_console_input_text(console(&g)));
    enter(&g, "(define (km-update dt) (km/set-state! \"hp\" (* 2 hp)))");
    enter(&g, "(begin (display \"one\") (newline) (display \"two\") (* 6 7))");
    enter(&g, "(if #f #f)");
    SUMMA_TEST_ASSERT(logged(&g, KM_CONSOLE_INPUT, "(set! hp 99)"));
    SUMMA_TEST_ASSERT(logged(&g, KM_CONSOLE_OUTPUT, "one"));
    SUMMA_TEST_ASSERT(logged(&g, KM_CONSOLE_OUTPUT, "two"));
    SUMMA_TEST_ASSERT(logged(&g, KM_CONSOLE_RESULT, "42"));
    SUMMA_TEST_ASSERT(!logged(&g, KM_CONSOLE_RESULT, "unspecified"));
    tap(&g, KEY_TILDE);
    step(&g);
    const SummaDron* hp = km_engine_get_state(&g.eng, "hp");
    SUMMA_TEST_ASSERT(hp && hp->as.integer == 198);
    game_end(&g);
}

static void test_errors_do_not_stop_the_game(void) {
    Game g;
    game_start(&g, GAME);
    tap(&g, KEY_TILDE);
    enter(&g, "nope");
    enter(&g, "(+ 1 (* 2");
    enter(&g, "\"abc");
    enter(&g, "(error \"boom\" 3)");
    enter(&g, "   ");
    SUMMA_TEST_ASSERT(logged(&g, KM_CONSOLE_ERROR, "Unbound variable: nope"));
    SUMMA_TEST_ASSERT(logged(&g, KM_CONSOLE_ERROR, "a ( has no matching )"));
    SUMMA_TEST_ASSERT(logged(&g, KM_CONSOLE_ERROR, "string was not closed"));
    SUMMA_TEST_ASSERT(!logged(&g, KM_CONSOLE_ERROR, "summa_scheme_read"));
    SUMMA_TEST_ASSERT(logged(&g, KM_CONSOLE_ERROR, "boom"));
    enter(&g, "(+ 1 1)");
    SUMMA_TEST_ASSERT(logged(&g, KM_CONSOLE_RESULT, "2"));
    tap(&g, KEY_TILDE);
    SUMMA_TEST_ASSERT_EQ_STR("2", eval(&g, "updates"));
    game_end(&g);
}

static void test_history(void) {
    Game g;
    game_start(&g, GAME);
    tap(&g, KEY_TILDE);
    tap(&g, KM_KEY_UP);
    SUMMA_TEST_ASSERT_EQ_STR("", km_console_input_text(console(&g)));
    enter(&g, "1");
    enter(&g, "2");
    enter(&g, "2");
    type(&g, "draft");
    tap(&g, KM_KEY_UP);
    SUMMA_TEST_ASSERT_EQ_STR("2", km_console_input_text(console(&g)));
    tap(&g, KM_KEY_UP);
    SUMMA_TEST_ASSERT_EQ_STR("1", km_console_input_text(console(&g)));
    tap(&g, KM_KEY_UP);
    SUMMA_TEST_ASSERT_EQ_STR("1", km_console_input_text(console(&g)));
    type(&g, "0"); /* the caret is at the end of a recalled line */
    SUMMA_TEST_ASSERT_EQ_STR("10", km_console_input_text(console(&g)));
    tap(&g, KM_KEY_DOWN);
    tap(&g, KM_KEY_DOWN);
    SUMMA_TEST_ASSERT_EQ_STR("draft", km_console_input_text(console(&g)));
    tap(&g, KM_KEY_DOWN);
    SUMMA_TEST_ASSERT_EQ_STR("draft", km_console_input_text(console(&g)));
    for (int i = 0; i < 300; ++i) {
        char line[16];
        snprintf(line, sizeof(line), "%d", i);
        tap(&g, KM_KEY_DOWN);
        enter(&g, line);
    }
    for (int i = 0; i < 400; ++i)
        tap(&g, KM_KEY_UP);
    SUMMA_TEST_ASSERT(km_console_input_text(console(&g))[0] != '\0');
    game_end(&g);
}

static void test_mouse_capture(void) {
    Game g;
    game_start(&g, GAME);
    (void)eval(&g, "(km/mouse-capture! #t)");
    tap(&g, KEY_TILDE);
    SUMMA_TEST_ASSERT(!g.eng.mouse_captured);
    SUMMA_TEST_ASSERT_EQ_STR("#t", eval(&g, "(km/mouse-captured?)"));
    tap(&g, KM_KEY_ESCAPE);
    SUMMA_TEST_ASSERT(g.eng.mouse_captured);

    /* A capture asked for while the console is open waits until it closes. */
    tap(&g, KEY_TILDE);
    enter(&g, "(km/mouse-capture! #f)");
    tap(&g, KEY_TILDE);
    SUMMA_TEST_ASSERT(!g.eng.mouse_captured);
    tap(&g, KEY_TILDE);
    enter(&g, "(km/mouse-capture! #t)");
    SUMMA_TEST_ASSERT(!g.eng.mouse_captured);
    enter(&g, "(km/console-close!)");
    SUMMA_TEST_ASSERT(!km_console_is_open(console(&g)));
    SUMMA_TEST_ASSERT(g.eng.mouse_captured);
    SUMMA_TEST_ASSERT_EQ_STR("()", eval(&g, "seen"));
    game_end(&g);
}

static void test_help_and_editor(void) {
    Game g;
    game_start(&g, GAME);
    tap(&g, KEY_TILDE);
    enter(&g, "(help)");
    SUMMA_TEST_ASSERT(logged(&g, KM_CONSOLE_INFO, "(editor)"));
    SUMMA_TEST_ASSERT(logged(&g, KM_CONSOLE_INFO, "(quasiquote"));
    enter(&g, "(editor)");
    SUMMA_TEST_ASSERT(logged(&g, KM_CONSOLE_INFO, "This game has no editor"));
    SUMMA_TEST_ASSERT(logged(&g, KM_CONSOLE_INFO, "(define (editor)"));
    game_end(&g);

    /* The cartridge's own definitions win, whichever comes first. */
    static const char* OWN = "(define (editor) (km/console-close!) 'mine) (define (help) 'my-help)";
    game_start(&g, OWN);
    tap(&g, KEY_TILDE);
    enter(&g, "(editor)");
    SUMMA_TEST_ASSERT(logged(&g, KM_CONSOLE_RESULT, "mine"));
    SUMMA_TEST_ASSERT(!km_console_is_open(console(&g)));
    game_end(&g);

    memset(&g, 0, sizeof(g));
    SUMMA_TEST_ASSERT(km_engine_init(&g.eng, 320, 200, 7));
    g.cart = km_cartridge_create(&g.eng);
    SUMMA_TEST_ASSERT(km_cartridge_load_cstr(g.cart, OWN, g.err, sizeof(g.err)));
    SUMMA_TEST_ASSERT(km_cartridge_enable_console(g.cart));
    SUMMA_TEST_ASSERT(km_cartridge_enable_console(g.cart)); /* harmless twice */
    SUMMA_TEST_ASSERT_EQ_STR("(mine my-help)", eval(&g, "(list (editor) (help))"));
    game_end(&g);
}

static void test_exit(void) {
    Game g;
    game_start(&g, GAME);
    (void)eval(&g, "(import (scheme process-context))");
    tap(&g, KEY_TILDE);
    int code = 0;
    enter(&g, "(+ 1 2)");
    SUMMA_TEST_ASSERT(!km_cartridge_exit_requested(g.cart, &code));
    enter(&g, "(exit 3)");
    SUMMA_TEST_ASSERT(km_cartridge_exit_requested(g.cart, &code));
    SUMMA_TEST_ASSERT_EQ(3, code);
    game_end(&g);
}

static void test_log_is_bounded_and_scrolls(void) {
    Game g;
    game_start(&g, GAME);
    g.rasterize = true;
    tap(&g, KEY_TILDE);
    enter(&g, "(let loop ((i 0)) (when (< i 2000) (display i) (newline) (loop (+ i 1))))");
    enter(&g, "(let loop ((i 0)) (when (< i 900) (display \"wide \") (loop (+ i 1))))");
    enter(&g, "(make-string 20000 #\\x)");
    SUMMA_TEST_ASSERT(km_console_line_count(console(&g)) <= 1000u);
    SUMMA_TEST_ASSERT(logged(&g, KM_CONSOLE_INFO, "cut off"));
    step(&g);
    const uint64_t bottom = km_fb_checksum(&g.eng.fb);
    tap(&g, KM_KEY_PGUP);
    const uint64_t up = km_fb_checksum(&g.eng.fb);
    SUMMA_TEST_ASSERT(up != bottom);
    tap(&g, KM_KEY_PGDN);
    SUMMA_TEST_ASSERT_EQ(bottom, km_fb_checksum(&g.eng.fb));
    for (int i = 0; i < 2000; ++i) {
        km_engine_inject_key(&g.eng, KM_KEY_PGUP, i % 2 == 0);
        SUMMA_TEST_ASSERT(km_cartridge_step(g.cart, 0.01f, false, g.err, sizeof(g.err)));
    }
    step(&g);
    const uint64_t top   = km_fb_checksum(&g.eng.fb);
    g.eng.input.scroll_y = 5.0f;
    step(&g);
    SUMMA_TEST_ASSERT_EQ(top, km_fb_checksum(&g.eng.fb));
    g.eng.input.scroll_y = -5.0f;
    step(&g);
    SUMMA_TEST_ASSERT(top != km_fb_checksum(&g.eng.fb));
    game_end(&g);
}

static void test_leaves_the_games_ui_and_clip_alone(void) {
    static const char* SRC = "(define name \"\")\n"
                             "(define (km-draw)\n"
                             "  (km/clear 0 0 0 255)\n"
                             "  (km/ui-theme-preset! \"paper\")\n"
                             "  (km/ui-begin-panel \"P\" 10 200 200 100)\n"
                             "  (km/ui-row 24 1)\n"
                             "  (set! name (km/ui-text-input \"name\" name))\n"
                             "  (km/ui-end-panel)\n"
                             "  (km/push-clip 0 340 4 4))\n";
    Game               g;
    game_start(&g, SRC);
    g.rasterize = true;
    step(&g);
    const uint64_t before = km_fb_checksum(&g.eng.fb);
    km_engine_inject_mouse(&g.eng, 60.0f, 250.0f, KM_MOUSE_LEFT, true);
    step(&g);
    km_engine_inject_mouse(&g.eng, 60.0f, 250.0f, KM_MOUSE_LEFT, false);
    step(&g);
    type(&g, "ab");
    SUMMA_TEST_ASSERT_EQ_STR("\"ab\"", eval(&g, "name"));
    tap(&g, KEY_TILDE);
    type(&g, "(+ 1 2)");
    SUMMA_TEST_ASSERT(km_fb_checksum(&g.eng.fb) != before);
    /* Drawn above the game's leftover clip: a console pixel is not the game's black. */
    const uint8_t* px = g.eng.fb.pixels + 4u * (100u * g.eng.fb.width + 300u);
    SUMMA_TEST_ASSERT(px[0] + px[1] + px[2] > 0);
    SUMMA_TEST_ASSERT_EQ_STR("\"ab\"", eval(&g, "name"));
    tap(&g, KEY_TILDE);
    type(&g, "c");
    SUMMA_TEST_ASSERT_EQ_STR("\"abc\"", eval(&g, "name"));
    game_end(&g);
}

static void test_replays_the_same(void) {
    KmReplayLog log = {0};
    km_replay_init(&log, 7);
    Game g;
    game_start(&g, GAME);
    g.record    = &log;
    g.rasterize = true;
    tap(&g, 'w');
    tap(&g, KEY_TILDE);
    enter(&g, "(begin (set! hp (+ hp 5)) (display hp) (km/set-state! \"typed\" hp))");
    tap(&g, KM_KEY_UP);
    const uint64_t open_sum = km_fb_checksum(&g.eng.fb);
    const size_t   open_at  = log.count;
    tap(&g, KM_KEY_ENTER);
    tap(&g, KEY_TILDE);
    tap(&g, 'w');
    char* state = km_engine_snapshot_dron(&g.eng, true, nullptr);
    SUMMA_TEST_ASSERT(state != nullptr && strstr(state, "20") != nullptr);
    char seen[512];
    snprintf(seen, sizeof(seen), "%s", eval(&g, "seen"));
    game_end(&g);

    Game r;
    game_start(&r, GAME);
    r.rasterize = true;
    for (size_t i = 0; i < log.count; ++i) {
        km_replay_apply_frame(&log, i, &r.eng);
        step(&r);
        if (i + 1u == open_at)
            SUMMA_TEST_ASSERT_EQ(open_sum, km_fb_checksum(&r.eng.fb));
    }
    char* again = km_engine_snapshot_dron(&r.eng, true, nullptr);
    SUMMA_TEST_ASSERT_EQ_STR(state, again);
    SUMMA_TEST_ASSERT_EQ_STR(seen, eval(&r, "seen"));
    free(again);
    free(state);
    game_end(&r);
    km_replay_free(&log);
}

int main(int argc, char** argv) {
    summa_test_begin("komodo_console", argc, argv);
    SUMMA_TEST_RUN(test_off_until_enabled);
    SUMMA_TEST_RUN(test_pauses_and_blocks_input);
    SUMMA_TEST_RUN(test_tilde_closes_and_stays_paused_if_paused);
    SUMMA_TEST_RUN(test_evaluates_in_the_game);
    SUMMA_TEST_RUN(test_errors_do_not_stop_the_game);
    SUMMA_TEST_RUN(test_history);
    SUMMA_TEST_RUN(test_mouse_capture);
    SUMMA_TEST_RUN(test_help_and_editor);
    SUMMA_TEST_RUN(test_exit);
    SUMMA_TEST_RUN(test_log_is_bounded_and_scrolls);
    SUMMA_TEST_RUN(test_leaves_the_games_ui_and_clip_alone);
    SUMMA_TEST_RUN(test_replays_the_same);
    return summa_test_end();
}
