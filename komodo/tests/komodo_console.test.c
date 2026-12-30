#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_cartridge.h>
#include <komodo/km_engine.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>

typedef struct {
    KmEngine     eng;
    KmCartridge* cart;
} Game;

static const char* const GAME_SRC = "(define updates 0)\n"
                                    "(define draws 0)\n"
                                    "(define seen '())\n"
                                    "(define typed \"\")\n"
                                    "(define (note! x) (set! seen (cons x seen)))\n"
                                    "(define (watch)\n"
                                    "  (when (km/key-pressed? 97) (note! 'a-pressed))\n"
                                    "  (when (km/key-released? 97) (note! 'a-released))\n"
                                    "  (when (km/key-down? 27) (note! 'escape))\n"
                                    "  (when (km/key-down? 96) (note! 'grave))\n"
                                    "  (when (km/mouse-pressed? 0) (note! 'click)))\n"
                                    "(define (km-update dt) (set! updates (+ updates 1)) (watch))\n"
                                    "(define (km-draw)\n"
                                    "  (set! draws (+ draws 1))\n"
                                    "  (watch)\n"
                                    "  (km/clear 1 2 3 255)\n"
                                    "  (km/ui-begin-panel \"G\" 0.0 400.0 300.0 80.0)\n"
                                    "  (set! typed (km/ui-text-input \"field\" typed))\n"
                                    "  (km/ui-end-panel))\n";

static Game* game_new(const char* src, bool console) {
    Game* g = calloc(1, sizeof(*g));
    if (!g || !km_engine_init(&g->eng, 640, 480, 7))
        abort();
    g->cart = km_cartridge_create(&g->eng);
    if (console)
        SUMMA_TEST_ASSERT(km_cartridge_enable_console(g->cart));
    char err[256] = {0};
    SUMMA_TEST_ASSERT(km_cartridge_load_cstr(g->cart, src, err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("", err);
    return g;
}

static void game_free(Game* g) {
    km_cartridge_destroy(g->cart);
    km_engine_free(&g->eng);
    free(g);
}

typedef Game* GamePtr;
#define SCOPED_GAME(var, src) SUMMA_TEST_SCOPED_VALUE(GamePtr, var, game_new(src, true), game_free)

static void frame(Game* g) {
    char err[256] = {0};
    SUMMA_TEST_ASSERT(km_cartridge_step(g->cart, 1.0f / 60.0f, false, err, sizeof(err)));
}

static void tap(Game* g, int key) {
    km_engine_inject_key(&g->eng, key, true);
    if (key == '`')
        km_engine_inject_text(&g->eng, "`");
    frame(g);
    km_engine_inject_key(&g->eng, key, false);
    frame(g);
}

static void type(Game* g, const char* text) {
    for (size_t i = 0; text[i]; i += strlen(text + i) < 32u ? strlen(text + i) : 32u) {
        char part[33];
        snprintf(part, sizeof(part), "%.32s", text + i);
        km_engine_inject_text(&g->eng, part);
        frame(g);
    }
}

static void enter(Game* g, const char* line) {
    type(g, line);
    tap(g, KM_KEY_ENTER);
}

/* Reads game state from outside, the way a host would. */
static bool game_is(Game* g, const char* expr, const char* expected) {
    char       out[512] = {0};
    char       err[256] = {0};
    const bool ok       = km_cartridge_eval(g->cart, expr, out, sizeof(out), err, sizeof(err));
    if (!ok || strcmp(out, expected) != 0)
        fprintf(stderr, "%s: expected %s, got %s%s\n", expr, expected, out, err);
    return ok && strcmp(out, expected) == 0;
}

static bool logged(const Game* g, const char* text) {
    return strstr(km_cartridge_console_log(g->cart), text) != nullptr;
}

static bool drawn(const Game* g, const char* text) {
    for (size_t i = 0; i < g->eng.draw.count; ++i) {
        const KmDrawCmd* cmd = &g->eng.draw.cmds[i];
        if (cmd->kind == KM_CMD_TEXT && cmd->as.text.len == strlen(text) &&
            memcmp(km_draw_cmd_text_ptr(&g->eng.draw, cmd), text, cmd->as.text.len) == 0)
            return true;
    }
    return false;
}

static void test_toggle_and_escape(void) {
    SCOPED_GAME(g, GAME_SRC) {
        SUMMA_TEST_ASSERT(!km_cartridge_console_is_open(g->cart));
        tap(g, '`');
        SUMMA_TEST_ASSERT(km_cartridge_console_is_open(g->cart));
        SUMMA_TEST_ASSERT_EQ_STR("", km_cartridge_console_line(g->cart));
        tap(g, '`');
        SUMMA_TEST_ASSERT(!km_cartridge_console_is_open(g->cart));
        tap(g, '`');
        tap(g, KM_KEY_ESCAPE);
        SUMMA_TEST_ASSERT(!km_cartridge_console_is_open(g->cart));
        SUMMA_TEST_ASSERT(game_is(g, "seen", "()"));
        /* Held with a modifier, the key is the game's. */
        g->eng.input.mods = KM_MOD_CTRL;
        tap(g, '`');
        SUMMA_TEST_ASSERT(!km_cartridge_console_is_open(g->cart));
        SUMMA_TEST_ASSERT(game_is(g, "seen", "(grave grave)"));
    }
}

static void test_off_unless_enabled(void) {
    SUMMA_TEST_SCOPED_VALUE(GamePtr, g, game_new(GAME_SRC, false), game_free) {
        km_engine_inject_mouse(&g->eng, 100.0f, 445.0f, KM_MOUSE_LEFT, true);
        frame(g);
        tap(g, '`');
        SUMMA_TEST_ASSERT(!km_cartridge_console_is_open(g->cart));
        SUMMA_TEST_ASSERT_EQ_STR("", km_cartridge_console_log(g->cart));
        SUMMA_TEST_ASSERT(game_is(g, "typed", "\"`\""));
        SUMMA_TEST_ASSERT(game_is(g, "(km/console-close!)", "#f"));
    }
}

static void test_blocks_input_and_pauses(void) {
    SCOPED_GAME(g, GAME_SRC) {
        /* The game's own text field has the focus. */
        km_engine_inject_mouse(&g->eng, 100.0f, 445.0f, KM_MOUSE_LEFT, true);
        frame(g);
        km_engine_inject_mouse(&g->eng, 100.0f, 445.0f, KM_MOUSE_LEFT, false);
        frame(g);
        type(g, "hi");
        SUMMA_TEST_ASSERT(game_is(g, "typed", "\"hi\""));
        const uint64_t focus = g->eng.ui.focus_id;
        SUMMA_TEST_ASSERT(focus != 0u);
        SUMMA_TEST_ASSERT(game_is(g, "(begin (set! seen '()) (set! updates 0) (set! draws 0) 'ok)", "ok"));

        const uint64_t at      = g->eng.frame;
        const double   elapsed = g->eng.elapsed;
        tap(g, '`');
        tap(g, 'a');
        type(g, "zzz");
        km_engine_inject_mouse(&g->eng, 10.0f, 10.0f, KM_MOUSE_LEFT, true);
        frame(g);
        km_engine_inject_mouse(&g->eng, 10.0f, 10.0f, KM_MOUSE_LEFT, false);
        frame(g);
        SUMMA_TEST_ASSERT(game_is(g, "updates", "0"));
        SUMMA_TEST_ASSERT(game_is(g, "draws", "7"));
        SUMMA_TEST_ASSERT(game_is(g, "seen", "()"));
        SUMMA_TEST_ASSERT(game_is(g, "typed", "\"hi\""));
        SUMMA_TEST_ASSERT_EQ(at, g->eng.frame);
        SUMMA_TEST_ASSERT(elapsed == g->eng.elapsed);
        SUMMA_TEST_ASSERT(focus == g->eng.ui.focus_id);
        SUMMA_TEST_ASSERT_EQ_STR("zzz", km_cartridge_console_line(g->cart));

        /* The key that closes it stays the console's until it is let go. */
        km_engine_inject_key(&g->eng, KM_KEY_ESCAPE, true);
        frame(g);
        frame(g);
        SUMMA_TEST_ASSERT(!km_cartridge_console_is_open(g->cart));
        SUMMA_TEST_ASSERT(game_is(g, "updates", "2"));
        SUMMA_TEST_ASSERT(game_is(g, "seen", "()"));
        SUMMA_TEST_ASSERT(focus == g->eng.ui.focus_id);
        km_engine_inject_key(&g->eng, KM_KEY_ESCAPE, false);
        frame(g);
        type(g, "!");
        SUMMA_TEST_ASSERT(game_is(g, "typed", "\"hi!\""));
    }
}

static void test_key_released_while_open_reaches_game(void) {
    SCOPED_GAME(g,
                "(define seen '())\n"
                "(define (km-update dt)\n"
                "  (when (km/key-pressed? 97) (set! seen (cons 'down seen)))\n"
                "  (when (km/key-released? 97) (set! seen (cons 'up seen))))\n") {
        km_engine_inject_key(&g->eng, 'a', true);
        frame(g);
        tap(g, '`');
        km_engine_inject_key(&g->eng, 'a', false);
        frame(g);
        SUMMA_TEST_ASSERT(game_is(g, "seen", "(down)"));
        tap(g, '`');
        SUMMA_TEST_ASSERT(game_is(g, "seen", "(up down)"));
    }
}

static void test_evaluates_in_game_environment(void) {
    SCOPED_GAME(g, GAME_SRC) {
        tap(g, '`');
        enter(g, "(+ 40 2)");
        SUMMA_TEST_ASSERT(logged(g, "> (+ 40 2)\n42\n"));
        SUMMA_TEST_ASSERT(drawn(g, "42"));
        SUMMA_TEST_ASSERT_EQ_STR("", km_cartridge_console_line(g->cart));
        enter(g, "(begin (display \"printed\") 'result)");
        SUMMA_TEST_ASSERT(logged(g, "printed\nresult\n"));
        /* Redefines what the game defined, for the game's own procedures too. */
        enter(g, "(define (watch) (note! 'mine))");
        enter(g, "(set! updates 1000)");
        SUMMA_TEST_ASSERT(!logged(g, "unspecified"));
        tap(g, '`');
        SUMMA_TEST_ASSERT(game_is(g, "(car seen)", "mine"));
        SUMMA_TEST_ASSERT(game_is(g, "(> updates 1000)", "#t"));
    }
}

static void test_errors_do_not_stop_game(void) {
    SCOPED_GAME(g, GAME_SRC) {
        tap(g, '`');
        static const char* const BAD[] = {"(car 1)", "nope", "(+ 1", "(raise 'boom)", "(error \"bad\" 1 2)", ")"};
        for (size_t i = 0; i < sizeof(BAD) / sizeof(BAD[0]); ++i) {
            const size_t before = strlen(km_cartridge_console_log(g->cart));
            enter(g, BAD[i]);
            SUMMA_TEST_ASSERT(strstr(km_cartridge_console_log(g->cart) + before, "error: ") != nullptr);
        }
        SUMMA_TEST_ASSERT(km_cartridge_console_is_open(g->cart));
        SUMMA_TEST_ASSERT(!km_cartridge_exit_requested(g->cart, nullptr));

        /* Nor does a hook broken from the console: the console comes back with the error, once. */
        enter(g, "(define old-update km-update)");
        enter(g, "(define (km-update dt) (car 'broken-hook))");
        tap(g, '`');
        SUMMA_TEST_ASSERT(km_cartridge_console_is_open(g->cart));
        const char* const hook = strstr(km_cartridge_console_log(g->cart), "error: km-update: ");
        SUMMA_TEST_ASSERT(hook != nullptr);
        SUMMA_TEST_ASSERT(hook && strstr(hook + 1, "error: km-update: ") == nullptr);
        enter(g, "(set! km-update old-update)");
        tap(g, KM_KEY_ESCAPE);
        SUMMA_TEST_ASSERT(!km_cartridge_console_is_open(g->cart));
        enter(g, "");
        SUMMA_TEST_ASSERT(game_is(g, "(> updates 1)", "#t"));
    }
    /* A game that fails on its own still stops. */
    SCOPED_GAME(g, "(define (km-update dt) (car 1))") {
        char err[256] = {0};
        SUMMA_TEST_ASSERT(!km_cartridge_step(g->cart, 0.1f, false, err, sizeof(err)));
        SUMMA_TEST_ASSERT(err[0] != '\0');
    }
}

static void test_exit_ends_run(void) {
    SCOPED_GAME(g, "(import (scheme base) (scheme process-context))") {
        tap(g, '`');
        enter(g, "(exit 3)");
        int code = 0;
        SUMMA_TEST_ASSERT(km_cartridge_exit_requested(g->cart, &code));
        SUMMA_TEST_ASSERT_EQ(3, code);
    }
}

static void test_history_and_draft(void) {
    SCOPED_GAME(g, GAME_SRC) {
        tap(g, '`');
        tap(g, KM_KEY_UP);
        SUMMA_TEST_ASSERT_EQ_STR("", km_cartridge_console_line(g->cart));
        enter(g, "1");
        enter(g, "2");
        enter(g, "2");
        enter(g, "");
        type(g, "half");
        tap(g, KM_KEY_UP);
        SUMMA_TEST_ASSERT_EQ_STR("2", km_cartridge_console_line(g->cart));
        tap(g, KM_KEY_UP);
        SUMMA_TEST_ASSERT_EQ_STR("1", km_cartridge_console_line(g->cart));
        tap(g, KM_KEY_UP);
        SUMMA_TEST_ASSERT_EQ_STR("1", km_cartridge_console_line(g->cart));
        /* The caret is at the end of a recalled line. */
        type(g, "0");
        SUMMA_TEST_ASSERT_EQ_STR("10", km_cartridge_console_line(g->cart));
        tap(g, KM_KEY_DOWN);
        tap(g, KM_KEY_DOWN);
        SUMMA_TEST_ASSERT_EQ_STR("half", km_cartridge_console_line(g->cart));
        tap(g, KM_KEY_DOWN);
        SUMMA_TEST_ASSERT_EQ_STR("half", km_cartridge_console_line(g->cart));

        tap(g, KM_KEY_ESCAPE);
        type(g, "to the game");
        tap(g, '`');
        SUMMA_TEST_ASSERT_EQ_STR("half", km_cartridge_console_line(g->cart));

        /* A long session drops the oldest lines. */
        tap(g, KM_KEY_BACKSPACE);
        for (int i = 0; i < 4; ++i)
            tap(g, KM_KEY_BACKSPACE);
        for (int i = 0; i < 150; ++i) {
            char line[16];
            snprintf(line, sizeof(line), "%d", 1000 + i);
            enter(g, line);
        }
        for (int i = 0; i < 200; ++i)
            tap(g, KM_KEY_UP);
        SUMMA_TEST_ASSERT(atoi(km_cartridge_console_line(g->cart)) > 1000);
    }
}

static void test_scrolls_log(void) {
    SCOPED_GAME(g, GAME_SRC) {
        tap(g, '`');
        enter(g, "'first-line");
        enter(g, "(let loop ((i 0)) (when (< i 60) (display i) (newline) (loop (+ i 1))))");
        SUMMA_TEST_ASSERT(drawn(g, "59"));
        SUMMA_TEST_ASSERT(!drawn(g, "first-line"));
        for (int i = 0; i < 20; ++i)
            tap(g, KM_KEY_PGUP);
        SUMMA_TEST_ASSERT(drawn(g, "first-line"));
        SUMMA_TEST_ASSERT(!drawn(g, "59"));
        /* Scrolling stops at the top, so the way down is as long as the log. */
        for (int i = 0; i < 12; ++i)
            tap(g, KM_KEY_PGDN);
        SUMMA_TEST_ASSERT(drawn(g, "59"));
        /* Output larger than the log, and lines wider than the window. */
        enter(g, "(let loop ((i 0)) (when (< i 9000) (display 'xyzzy) (loop (+ i 1))))");
        for (int i = 0; i < 12; ++i)
            enter(g, "(make-string 8000 #\\w)");
        enter(g, "'last");
        SUMMA_TEST_ASSERT(logged(g, "> 'last\nlast\n"));
        SUMMA_TEST_ASSERT(!logged(g, "first-line"));
        SUMMA_TEST_ASSERT(drawn(g, "last"));
    }
}

static void test_help_editor_and_close(void) {
    SCOPED_GAME(g, GAME_SRC) {
        tap(g, '`');
        enter(g, "(help)");
        SUMMA_TEST_ASSERT(logged(g, "Page Up"));
        SUMMA_TEST_ASSERT(logged(g, "(editor)"));
        SUMMA_TEST_ASSERT(logged(g, "(km/console-close!)"));
        enter(g, "(editor)");
        SUMMA_TEST_ASSERT(logged(g, "no editor"));
        enter(g, "(km/console-close!)");
        SUMMA_TEST_ASSERT(!km_cartridge_console_is_open(g->cart));
        SUMMA_TEST_ASSERT(game_is(g, "(km/console-close!)", "#f"));
        tap(g, '`');
        SUMMA_TEST_ASSERT(km_cartridge_console_is_open(g->cart));
    }
    SCOPED_GAME(g, "(define editing #f)\n(define (editor) (set! editing #t) (km/console-close!))") {
        tap(g, '`');
        enter(g, "(editor)");
        SUMMA_TEST_ASSERT(game_is(g, "editing", "#t"));
        SUMMA_TEST_ASSERT(!km_cartridge_console_is_open(g->cart));
    }
    /* Turned on after loading, it leaves the cartridge's own definitions alone. */
    SUMMA_TEST_SCOPED_VALUE(GamePtr, g, game_new("(define (editor) 'mine)", false), game_free) {
        SUMMA_TEST_ASSERT(km_cartridge_enable_console(g->cart));
        SUMMA_TEST_ASSERT(km_cartridge_enable_console(g->cart));
        SUMMA_TEST_ASSERT(game_is(g, "(editor)", "mine"));
    }
}

static void test_mouse_capture(void) {
    SCOPED_GAME(g, "(define (km-init) (km/mouse-capture! #t))") {
        SUMMA_TEST_ASSERT(g->eng.mouse_captured);
        tap(g, '`');
        SUMMA_TEST_ASSERT(!g->eng.mouse_captured);
        /* The game still sees what it asked for. */
        enter(g, "(km/mouse-captured?)");
        SUMMA_TEST_ASSERT(logged(g, "\n#t\n"));
        SUMMA_TEST_ASSERT(!g->eng.mouse_captured);
        tap(g, KM_KEY_ESCAPE);
        SUMMA_TEST_ASSERT(g->eng.mouse_captured);
        /* A change made at the console holds after closing. */
        tap(g, '`');
        enter(g, "(km/mouse-capture! #f)");
        tap(g, '`');
        SUMMA_TEST_ASSERT(!g->eng.mouse_captured);
        tap(g, '`');
        enter(g, "(km/mouse-capture! #t)");
        SUMMA_TEST_ASSERT(!g->eng.mouse_captured);
        enter(g, "(km/console-close!)");
        SUMMA_TEST_ASSERT(g->eng.mouse_captured);
    }
}

/* The console's part of the draw list must not depend on the theme, clips, or panels the game left behind. */
static void test_same_look_in_every_game(void) {
    static const char* const GAMES[] = {
        "(define (km-draw) (km/clear 0 0 0 255))",
        ("(define (km-init) (km/ui-theme-preset! \"paper\"))"
         " (define (km-draw) (km/clear 0 0 0 255) (km/push-clip 0.0 0.0 5.0 5.0) (km/push-clip 0.0 0.0 1.0 1.0))"),
        "(define (km-draw) (km/clear 0 0 0 255) (km/ui-begin-panel \"p\" 0.0 0.0 4.0 4.0))",
    };
    KmColor at[3] = {};
    for (size_t i = 0; i < 3u; ++i) {
        SCOPED_GAME(g, GAMES[i]) {
            const KmUiTheme theme = km_ui_get_theme(&g->eng.ui);
            tap(g, '`');
            char err[256] = {0};
            SUMMA_TEST_ASSERT(km_cartridge_step(g->cart, 0.1f, true, err, sizeof(err)));
            at[i] = km_fb_get_pixel(&g->eng.fb, 500, 100);
            SUMMA_TEST_ASSERT(memcmp(&theme.accent, &g->eng.ui.theme.accent, sizeof(KmColor)) == 0);
        }
    }
    SUMMA_TEST_ASSERT(at[0].b > 0u);
    SUMMA_TEST_ASSERT(memcmp(&at[0], &at[1], sizeof(KmColor)) == 0);
    SUMMA_TEST_ASSERT(memcmp(&at[0], &at[2], sizeof(KmColor)) == 0);
}

static void test_tiny_window(void) {
    SCOPED_GAME(g, GAME_SRC) {
        km_engine_resize(&g->eng, 8u, 8u);
        tap(g, '`');
        enter(g, "(+ 1 2)");
        tap(g, KM_KEY_PGUP);
        SUMMA_TEST_ASSERT(logged(g, "\n3\n"));
    }
}

typedef struct {
    uint64_t checksum;
    char*    state;
    char*    log;
} Outcome;

static Outcome finish(Game* g) {
    char err[256] = {0};
    SUMMA_TEST_ASSERT(km_cartridge_step(g->cart, 1.0f / 60.0f, true, err, sizeof(err)));
    const char* const log  = km_cartridge_console_log(g->cart);
    char* const       copy = malloc(strlen(log) + 1u);
    if (!copy)
        abort();
    memcpy(copy, log, strlen(log) + 1u);
    return (Outcome){km_fb_checksum(&g->eng.fb), km_engine_snapshot_dron(&g->eng, true, nullptr), copy};
}

static void outcome_free(Outcome o) {
    free(o.state);
    free(o.log);
}

static void test_recorded_session_replays(void) {
    static const char* const SRC =
        "(define x 0.0)\n"
        "(define (km-init) (km/mouse-capture! #t))\n"
        "(define (km-update dt)\n"
        "  (set! x (+ x (km/rand) (km/mouse-dx) (km/scroll-y) (if (km/key-down? 97) 1.0 0.0)))\n"
        "  (km/set-state! \"x\" x))\n"
        "(define (km-draw) (km/clear 9 9 9 255) (km/circle x 300.0 9.0 255 0 0))\n";
    /* One entry a frame: a key to press or let go, a modifier held, and text typed. */
    static const struct {
        int         key;
        bool        down;
        uint32_t    mods;
        const char* text;
        bool        repeat;
    } EVENTS[] = {
        {'a', true, 0, "a", false},
        {'`', true, 0, "`", false},
        {'`', false, 0, "", false},
        {'x', true, 0, "(set! x 123.5)", false},
        {'x', false, 0, "zz", false},
        /* Auto-repeat presses again with no release, and a modifier changes what a key does. */
        {KM_KEY_BACKSPACE, true, 0, "", false},
        {KM_KEY_BACKSPACE, true, 0, "", true},
        {KM_KEY_BACKSPACE, false, 0, "", false},
        {KM_KEY_ENTER, true, 0, "", false},
        {KM_KEY_ENTER, false, 0, "(km/rand)", false},
        {KM_KEY_LEFT, true, KM_MOD_GUI, "", false},
        {KM_KEY_LEFT, false, 0, "(list ", false},
        {KM_KEY_END, true, 0, "", false},
        {KM_KEY_END, false, 0, ")", false},
        {KM_KEY_ENTER, true, 0, "", false},
        {KM_KEY_ENTER, false, 0, "half", false},
        {'`', true, 0, "`", false},
        {'`', false, 0, "", false},
        {'a', false, 0, "", false},
        {'`', true, 0, "`", false},
    };
    const char* const path = "komodo_console_replay.dron";
    KmReplayLog       rec  = {0};
    km_replay_init(&rec, 7u);
    Outcome live = {};
    SCOPED_GAME(g, SRC) {
        for (size_t i = 0; i < sizeof(EVENTS) / sizeof(EVENTS[0]); ++i) {
            km_engine_inject_mouse(&g->eng, (float)i * 1.1f, 5.0f, -1, false);
            g->eng.input.mouse_dx += 0.3f; /* relative motion need not match the position */
            g->eng.input.scroll_y = (float)(i % 3u);
            g->eng.input.mods     = EVENTS[i].mods;
            km_engine_inject_key(&g->eng, EVENTS[i].key, EVENTS[i].down);
            if (EVENTS[i].repeat)
                g->eng.input.keys_pressed[EVENTS[i].key] = true;
            km_engine_inject_text(&g->eng, EVENTS[i].text);
            SUMMA_TEST_ASSERT(km_replay_record_frame(&rec, &g->eng.input));
            frame(g);
        }
        SUMMA_TEST_ASSERT(km_replay_record_frame(&rec, &g->eng.input));
        live = finish(g);
        SUMMA_TEST_ASSERT(strstr(live.log, "> (set! x 123.5)\n") != nullptr);
        SUMMA_TEST_ASSERT(strstr(live.log, "> (list (km/rand))\n(0.") != nullptr);
        SUMMA_TEST_ASSERT_EQ_STR("half", km_cartridge_console_line(g->cart));
    }
    SUMMA_TEST_ASSERT(km_replay_save_dron(&rec, path));
    km_replay_free(&rec);

    KmReplayLog loaded = {0};
    SUMMA_TEST_ASSERT(km_replay_load_dron(&loaded, path));
    remove(path);
    SCOPED_GAME(g, SRC) {
        for (size_t i = 0; i + 1u < loaded.count; ++i) {
            km_replay_apply_frame(&loaded, i, &g->eng);
            frame(g);
        }
        km_replay_apply_frame(&loaded, loaded.count - 1u, &g->eng);
        SUMMA_TEST_SCOPED_VALUE(Outcome, again, finish(g), outcome_free) {
            SUMMA_TEST_ASSERT_EQ(live.checksum, again.checksum);
            SUMMA_TEST_ASSERT_EQ_STR(live.state, again.state);
            SUMMA_TEST_ASSERT_EQ_STR(live.log, again.log);
        }
        SUMMA_TEST_ASSERT_EQ_STR("half", km_cartridge_console_line(g->cart));
    }
    /* Made by the first game and compared inside the second, so no one scope fits. */
    outcome_free(live);
    km_replay_free(&loaded);
}

/* Recordings made before frames held key and button edges still press and release. */
static void test_old_recording_loads(void) {
    const char* const path = "komodo_console_old.dron";
    FILE* const       f    = fopen(path, "wb");
    SUMMA_TEST_ASSERT(f != nullptr);
    if (!f)
        return;
    fputs("{:seed 7 :frames ({:mx 0.0 :my 0.0 :mb () :keys () :text \"\"}"
          " {:mx 5.0 :my 2.0 :mb (0) :keys (97) :text \"a\"}"
          " {:mx 5.0 :my 2.0 :mb () :keys () :text \"\"})}",
          f);
    fclose(f);
    KmReplayLog log = {0};
    SUMMA_TEST_ASSERT(km_replay_load_dron(&log, path));
    remove(path);
    SUMMA_TEST_ASSERT_EQ(3u, log.count);
    SCOPED_GAME(g, GAME_SRC) {
        km_replay_apply_frame(&log, 0u, &g->eng);
        frame(g);
        km_replay_apply_frame(&log, 1u, &g->eng);
        SUMMA_TEST_ASSERT(g->eng.input.keys_pressed['a'] && g->eng.input.mouse_pressed[0]);
        SUMMA_TEST_ASSERT(g->eng.input.mouse_dx == 5.0f && g->eng.input.mouse_dy == 2.0f);
        frame(g);
        km_replay_apply_frame(&log, 2u, &g->eng);
        SUMMA_TEST_ASSERT(g->eng.input.keys_released['a'] && g->eng.input.mouse_released[0]);
        SUMMA_TEST_ASSERT(!g->eng.input.keys_pressed['a'] && g->eng.input.mouse_dx == 0.0f);
    }
    km_replay_free(&log);
}

static const char* const CLOCK_SRC = "(define updates 0)\n"
                                     "(define presses 0)\n"
                                     "(define wheel 0.0)\n"
                                     "(define draw-presses 0)\n"
                                     "(define (km-update dt)\n"
                                     "  (set! updates (+ updates 1))\n"
                                     "  (set! wheel (+ wheel (km/scroll-y)))\n"
                                     "  (when (km/key-pressed? 97) (set! presses (+ presses 1))))\n"
                                     "(define (km-draw)\n"
                                     "  (when (km/key-pressed? 97) (set! draw-presses (+ draw-presses 1)))\n"
                                     "  (km/clear 0 0 0 255)\n"
                                     "  (km/rect 1.0 2.0 3.0 4.0 9 9 9))\n";

static void frames(Game* g, int n) {
    for (int i = 0; i < n; ++i)
        frame(g);
}

static void test_speed(void) {
    SCOPED_GAME(g, CLOCK_SRC) {
        SUMMA_TEST_ASSERT(game_is(g, "(= (km/speed) 1)", "#t"));
        frames(g, 10);
        SUMMA_TEST_ASSERT(game_is(g, "updates", "10"));
        SUMMA_TEST_ASSERT_EQ(10u, g->eng.frame);

        SUMMA_TEST_ASSERT(game_is(g, "(begin (set! updates 0) (km/speed! 0.5))", "0.5"));
        SUMMA_TEST_ASSERT(game_is(g, "(km/speed)", "0.5"));
        frames(g, 10);
        SUMMA_TEST_ASSERT(game_is(g, "updates", "5"));
        SUMMA_TEST_ASSERT_EQ(15u, g->eng.frame);

        SUMMA_TEST_ASSERT(game_is(g, "(begin (set! updates 0) (km/speed! 8) (< 0.0166 (km/dt) 0.0167))", "#t"));
        const double before = g->eng.elapsed;
        frames(g, 10);
        SUMMA_TEST_ASSERT(game_is(g, "updates", "80"));
        const double ran = g->eng.elapsed - before;
        SUMMA_TEST_ASSERT(ran > 1.333 && ran < 1.334);

        SUMMA_TEST_ASSERT(game_is(g, "(begin (set! updates 0) (km/speed! 0.1) 'ok)", "ok"));
        frames(g, 100);
        SUMMA_TEST_ASSERT(game_is(g, "updates", "10"));

        static const char* const BAD[] = {"(km/speed! 0)",
                                          "(km/speed! 0.09)",
                                          "(km/speed! 8.1)",
                                          "(km/speed! +nan.0)",
                                          "(km/speed! 'x)",
                                          "(km/speed!)"};
        for (size_t i = 0; i < sizeof(BAD) / sizeof(BAD[0]); ++i) {
            char err[256] = {0};
            SUMMA_TEST_ASSERT(!km_cartridge_eval(g->cart, BAD[i], nullptr, 0u, err, sizeof(err)));
            SUMMA_TEST_ASSERT(strstr(err, "km/speed!") != nullptr);
        }
        SUMMA_TEST_ASSERT(game_is(g, "(km/speed)", "0.1"));

        /* The console still pauses it. */
        tap(g, '`');
        SUMMA_TEST_ASSERT(game_is(g, "(begin (set! updates 0) (km/speed! 8) 'ok)", "ok"));
        frames(g, 5);
        SUMMA_TEST_ASSERT(game_is(g, "updates", "0"));
    }
}

/* Each press, wheel turn, and so on reaches exactly one km-update, however many run in a frame. */
static void test_speed_keeps_input(void) {
    static const char* const SPEEDS[] = {"(km/speed! 0.1)", "(km/speed! 1)", "(km/speed! 8)"};
    for (size_t i = 0; i < sizeof(SPEEDS) / sizeof(SPEEDS[0]); ++i) {
        SCOPED_GAME(g, CLOCK_SRC) {
            char err[256] = {0};
            SUMMA_TEST_ASSERT(km_cartridge_eval(g->cart, SPEEDS[i], nullptr, 0u, err, sizeof(err)));
            g->eng.input.scroll_y = 2.0f;
            tap(g, 'a');
            g->eng.input.scroll_y = 1.0f;
            frames(g, 20);
            SUMMA_TEST_ASSERT(game_is(g, "presses", "1"));
            SUMMA_TEST_ASSERT(game_is(g, "draw-presses", "1"));
            SUMMA_TEST_ASSERT(game_is(g, "(= wheel 3)", "#t"));
        }
    }
}

static void test_step(void) {
    SCOPED_GAME(g, CLOCK_SRC) {
        tap(g, '`');
        SUMMA_TEST_ASSERT(game_is(g, "(set! updates 0)", "#<unspecified>"));
        const uint64_t at = g->eng.frame;
        enter(g, "(km/step! 1)");
        SUMMA_TEST_ASSERT(km_cartridge_console_is_open(g->cart));
        SUMMA_TEST_ASSERT(game_is(g, "updates", "1"));
        frames(g, 5);
        SUMMA_TEST_ASSERT(game_is(g, "updates", "1"));
        /* Speed does not change how far a step goes. */
        enter(g, "(km/speed! 0.1)");
        enter(g, "(km/step! 30)");
        SUMMA_TEST_ASSERT(game_is(g, "updates", "31"));
        SUMMA_TEST_ASSERT_EQ(at + 31u, g->eng.frame);
        SUMMA_TEST_ASSERT(game_is(g, "presses", "0"));

        static const char* const BAD[] = {
            "(km/step! 0)", "(km/step! -1)", "(km/step! 10001)", "(km/step! 'x)", "(km/step!)"};
        for (size_t i = 0; i < sizeof(BAD) / sizeof(BAD[0]); ++i) {
            const size_t before = strlen(km_cartridge_console_log(g->cart));
            enter(g, BAD[i]);
            SUMMA_TEST_ASSERT(strstr(km_cartridge_console_log(g->cart) + before, "error: km/step!") != nullptr);
        }
        SUMMA_TEST_ASSERT(game_is(g, "updates", "31"));

        /* Stops at the first failure. */
        enter(g, "(define (km-update dt) (set! updates (+ updates 1)) (car 1))");
        enter(g, "(km/step! 5)");
        SUMMA_TEST_ASSERT(game_is(g, "updates", "32"));
        SUMMA_TEST_ASSERT(logged(g, "error: km-update: "));
    }
    /* From the game's own menu, with the game paused by its host or running. */
    SCOPED_GAME(g,
                "(define updates 0)\n"
                "(define (km-update dt) (set! updates (+ updates 1)))\n"
                "(define (km-draw) (when (km/key-pressed? 97) (km/step! 2)))\n") {
        g->eng.paused = true;
        frames(g, 3);
        SUMMA_TEST_ASSERT(game_is(g, "updates", "0"));
        tap(g, 'a');
        frames(g, 3);
        SUMMA_TEST_ASSERT(game_is(g, "updates", "2"));
        g->eng.paused = false;
        tap(g, 'a');
        SUMMA_TEST_ASSERT(game_is(g, "updates", "6"));
    }
}

static void test_stats(void) {
    SCOPED_GAME(g, CLOCK_SRC) {
        SUMMA_TEST_ASSERT(game_is(g, "(map car (km/stats))", "(frame-ms script-ms draw-commands draw-instances)"));
        SUMMA_TEST_ASSERT(game_is(g, "(= 0 (cdr (assq 'draw-commands (km/stats))))", "#t"));
        frames(g, 2);
        SUMMA_TEST_ASSERT(game_is(g, "(cdr (assq 'draw-commands (km/stats)))", "2"));
        SUMMA_TEST_ASSERT(game_is(g, "(> (cdr (assq 'frame-ms (km/stats))) 0)", "#t"));
        /* What the console draws is not the game's. */
        tap(g, '`');
        enter(g, "(cdr (assq 'draw-commands (km/stats)))");
        SUMMA_TEST_ASSERT(logged(g, "\n2\n"));
        enter(g,
              "(define (km-draw) (km/draw-rects-instanced"
              " '((1.0 1.0 1.0 1.0 1 1 1) (2.0 2.0 1.0 1.0 1 1 1) (3.0 3.0 1.0 1.0 1 1 1))))");
        SUMMA_TEST_ASSERT(game_is(g, "(cdr (assq 'draw-instances (km/stats)))", "3"));
    }
    /* Enough work to register on a clock that counts whole microseconds. */
    SCOPED_GAME(g, "(define (km-update dt) (let loop ((i 0)) (when (< i 10000) (loop (+ i 1)))))") {
        frames(g, 2);
        SUMMA_TEST_ASSERT(game_is(g, "(> (cdr (assq 'script-ms (km/stats))) 0)", "#t"));
    }
}

static void test_added_help(void) {
    SCOPED_GAME(g,
                "(km/console-help! \"(spawn n)\" \"add n monsters\")\n"
                "(km/console-help! \"(god)\" \"take no damage\")\n"
                "(km/console-help! \"(god)\" \"take no damage\")\n") {
        tap(g, '`');
        enter(g, "(help)");
        SUMMA_TEST_ASSERT(logged(g, "Page Up"));
        SUMMA_TEST_ASSERT(logged(g, "(km/speed! 0.5)"));
        SUMMA_TEST_ASSERT(logged(g, "(km/step! 1)"));
        SUMMA_TEST_ASSERT(logged(g, "(km/stats)"));
        SUMMA_TEST_ASSERT(logged(g,
                                 "(exit)               quit the game\n"
                                 "(spawn n)            add n monsters\n"
                                 "(god)                take no damage\n"));
        SUMMA_TEST_ASSERT(game_is(
            g, "(km/console-help)", "\"(spawn n)            add n monsters\n(god)                take no damage\n\""));
        enter(g, "(km/console-help! \"(x)\")");
        SUMMA_TEST_ASSERT(logged(g, "error: km/console-help!"));
    }
}

static void test_console_eval(void) {
    SCOPED_GAME(
        g, "(import (scheme base) (scheme process-context))\n(define x 1)\n(define (km-update dt) (set! x (+ x 1)))") {
        char err[256] = {0};
        SUMMA_TEST_ASSERT(km_cartridge_console_eval(g->cart, "(begin (set! x 5) (km/step! 2) x)", err, sizeof(err)));
        SUMMA_TEST_ASSERT(logged(g, "> (begin (set! x 5) (km/step! 2) x)\n5\n"));
        SUMMA_TEST_ASSERT(!km_cartridge_console_is_open(g->cart));
        frame(g);
        SUMMA_TEST_ASSERT(game_is(g, "x", "8"));
        SUMMA_TEST_ASSERT(!km_cartridge_console_eval(g->cart, "(car 1)", err, sizeof(err)));
        SUMMA_TEST_ASSERT(err[0] != '\0');
        SUMMA_TEST_ASSERT(logged(g, "error: "));
        /* A hook it breaks fails the step, so that an unattended run does not carry on. */
        SUMMA_TEST_ASSERT(km_cartridge_console_eval(g->cart, "(define (km-update dt) (car 1))", err, sizeof(err)));
        SUMMA_TEST_ASSERT(!km_cartridge_step(g->cart, 0.1f, false, err, sizeof(err)));
        SUMMA_TEST_ASSERT(km_cartridge_console_eval(g->cart, "(exit 4)", err, sizeof(err)));
        int code = 0;
        SUMMA_TEST_ASSERT(km_cartridge_exit_requested(g->cart, &code));
        SUMMA_TEST_ASSERT_EQ(4, code);
    }
    SUMMA_TEST_SCOPED_VALUE(GamePtr, g, game_new("(define x 1)", false), game_free) {
        char err[256] = {0};
        SUMMA_TEST_ASSERT(!km_cartridge_console_eval(g->cart, "x", err, sizeof(err)));
        SUMMA_TEST_ASSERT(err[0] != '\0');
    }
}

/* Runs the real program on a small cartridge; returns whether it succeeded, and what it printed. */
static bool komodo_run(const char* args, char* out, size_t cap) {
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "komodo/komodo run komodo_eval.scm --headless %s > komodo_eval.txt 2>&1", args);
    const bool ok = system(cmd) == 0;
    out[0]        = '\0';
    FILE* const f = fopen("komodo_eval.txt", "rb");
    if (f) {
        out[fread(out, 1u, cap - 1u, f)] = '\0';
        fclose(f);
    }
    remove("komodo_eval.txt");
    return ok;
}

static void test_eval_flag(void) {
    FILE* const f = fopen("komodo_eval.scm", "wb");
    SUMMA_TEST_ASSERT(f != nullptr);
    if (!f)
        return;
    fputs("(define x 1)\n"
          "(define (km-update dt) (set! x (+ x 1)) (km/set-state! \"x\" x))\n"
          "(define (km-draw) (km/clear x 0 0 255))\n",
          f);
    fclose(f);
    char out[4096];
    SUMMA_TEST_ASSERT(komodo_run(
        "--eval '(set! x 40)' --eval '(set! x (* x 2))' --capture komodo_eval.png --dump-dron", out, sizeof(out)));
    SUMMA_TEST_ASSERT_MSG(strstr(out, "81") != nullptr, out);
    FILE* const png = fopen("komodo_eval.png", "rb");
    SUMMA_TEST_ASSERT(png != nullptr);
    if (png)
        fclose(png);
    remove("komodo_eval.png");

    SUMMA_TEST_ASSERT(!komodo_run("--eval '(car 1)' --capture komodo_eval.png", out, sizeof(out)));
    SUMMA_TEST_ASSERT_MSG(strstr(out, "--eval (car 1): ") != nullptr, out);
    SUMMA_TEST_ASSERT(remove("komodo_eval.png") != 0);
    SUMMA_TEST_ASSERT(!komodo_run("--eval", out, sizeof(out)));
    remove("komodo_eval.scm");
}

static void test_speed_and_steps_replay(void) {
    static const char* const SRC     = "(define x 0.0)\n"
                                       "(define (km-update dt)\n"
                                       "  (set! x (+ x (km/rand) (km/mouse-dx) (if (km/key-pressed? 97) 100.0 0.0)))\n"
                                       "  (km/set-state! \"x\" x))\n"
                                       "(define (km-draw)\n"
                                       "  (when (km/key-pressed? 98) (km/speed! 0.3))\n"
                                       "  (km/clear 9 9 9 255) (km/circle x 300.0 9.0 255 0 0))\n";
    static const char* const TYPED[] = {"(km/speed! 2.5)", "(km/step! 7)"};
    const char* const        path    = "komodo_console_speed.dron";
    KmReplayLog              rec     = {0};
    km_replay_init(&rec, 7u);
    Outcome live = {};
    SCOPED_GAME(g, SRC) {
        for (int i = 0; i < 60; ++i) {
            km_engine_inject_mouse(&g->eng, (float)i * 1.1f, 5.0f, -1, false);
            km_engine_inject_key(&g->eng, '`', i == 5 || i == 12);
            km_engine_inject_key(&g->eng, KM_KEY_ENTER, i == 7 || i == 9);
            km_engine_inject_key(&g->eng, 'b', i == 20);
            km_engine_inject_key(&g->eng, 'a', i == 15 || i == 31 || i == 40);
            if (i == 6 || i == 8)
                km_engine_inject_text(&g->eng, TYPED[(i - 6) / 2]);
            SUMMA_TEST_ASSERT(km_replay_record_frame(&rec, &g->eng.input));
            frame(g);
        }
        SUMMA_TEST_ASSERT(km_replay_record_frame(&rec, &g->eng.input));
        live = finish(g);
        SUMMA_TEST_ASSERT(game_is(g, "(> x 300)", "#t"));
        SUMMA_TEST_ASSERT(game_is(g, "(km/speed)", "0.3"));
        SUMMA_TEST_ASSERT(strstr(live.log, "> (km/step! 7)\n") != nullptr);
    }
    SUMMA_TEST_ASSERT(km_replay_save_dron(&rec, path));
    km_replay_free(&rec);

    KmReplayLog loaded = {0};
    SUMMA_TEST_ASSERT(km_replay_load_dron(&loaded, path));
    remove(path);
    SCOPED_GAME(g, SRC) {
        for (size_t i = 0; i + 1u < loaded.count; ++i) {
            km_replay_apply_frame(&loaded, i, &g->eng);
            frame(g);
        }
        km_replay_apply_frame(&loaded, loaded.count - 1u, &g->eng);
        SUMMA_TEST_SCOPED_VALUE(Outcome, again, finish(g), outcome_free) {
            SUMMA_TEST_ASSERT_EQ(live.checksum, again.checksum);
            SUMMA_TEST_ASSERT_EQ_STR(live.state, again.state);
            SUMMA_TEST_ASSERT_EQ_STR(live.log, again.log);
        }
    }
    /* Made by the first game and compared inside the second, so no one scope fits. */
    outcome_free(live);
    km_replay_free(&loaded);
}

int main(int argc, char** argv) {
    summa_test_begin("komodo_console", argc, argv);
    SUMMA_TEST_RUN(test_toggle_and_escape);
    SUMMA_TEST_RUN(test_off_unless_enabled);
    SUMMA_TEST_RUN(test_blocks_input_and_pauses);
    SUMMA_TEST_RUN(test_key_released_while_open_reaches_game);
    SUMMA_TEST_RUN(test_evaluates_in_game_environment);
    SUMMA_TEST_RUN(test_errors_do_not_stop_game);
    SUMMA_TEST_RUN(test_exit_ends_run);
    SUMMA_TEST_RUN(test_history_and_draft);
    SUMMA_TEST_RUN(test_scrolls_log);
    SUMMA_TEST_RUN(test_help_editor_and_close);
    SUMMA_TEST_RUN(test_mouse_capture);
    SUMMA_TEST_RUN(test_same_look_in_every_game);
    SUMMA_TEST_RUN(test_tiny_window);
    SUMMA_TEST_RUN(test_recorded_session_replays);
    SUMMA_TEST_RUN(test_old_recording_loads);
    SUMMA_TEST_RUN(test_speed);
    SUMMA_TEST_RUN(test_speed_keeps_input);
    SUMMA_TEST_RUN(test_step);
    SUMMA_TEST_RUN(test_stats);
    SUMMA_TEST_RUN(test_added_help);
    SUMMA_TEST_RUN(test_console_eval);
    SUMMA_TEST_RUN(test_eval_flag);
    SUMMA_TEST_RUN(test_speed_and_steps_replay);
    return summa_test_end();
}
