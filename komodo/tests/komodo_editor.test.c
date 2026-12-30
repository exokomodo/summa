#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_cartridge.h>
#include <komodo/km_console.h>
#include <komodo/km_engine.h>
#include <komodo/km_raster.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>
#include <time.h>

/* A small world with one of everything, behind the editor. */
static const char* GAME =
    "(import (scheme base) (scheme file) (summa dron) (komodo world) (komodo editor))"
    "(define path (string-append test-dir \"/input.dronb\"))"
    "(define (forget!) (for-each (lambda (p) (when (file-exists? p) (delete-file p)))"
    "  (list path (string-append test-dir \"/input.dron\"))))"
    "(define w (make-world \"Test\" 40 30 '((:tiles . #\\.))))"
    "(define guard-id (entity-id (world-add! w 'person 20.5 15.5 0.0 0 '((:name . \"Ilsa\") (:role . \"guard\")))))"
    "(define ed (make-editor `((world . ,w) (path . ,path)"
    "  (layers (:tiles tiles (#\\. \"Grass\" 70 110 60) (#\\# \"Wall\" 120 120 130)) (:height height #\\0 #\\9))"
    "  (kinds (person \"Person\" 220 180 90 (:name string \"Someone\") (:role choice \"guard\" \"guard\" \"smith\"))"
    "         (door \"Door\" 160 90 40 (:seed int 7) (:locked bool #f)))"
    "  (draw-view . ,(lambda (cam) (km/clear 10 10 10 255))))))"
    "(define (text) (dron-format (world->dron w) #t))"
    "(define start (text))"
    "(define (at x y) (world-ref w ':tiles x y))"
    "(define (it) (world-entity w guard-id))"
    "(define (where e) (list (entity-x e) (entity-y e) (entity-angle e)))"
    "(define (undo-all!) (let loop ((n 0)) (if (editor-dirty? ed) (begin (editor-undo! ed) (loop (+ n 1))) n)))"
    "(define (km-update dt) (editor-update! ed dt))"
    "(define (km-draw) (editor-draw ed))"
    "(define (editor) (editor-open! ed) (km/console-close!))"
    "(editor-open! ed 20 15 0)"
    "(editor-snap! ed #f)";

typedef struct {
    KmEngine     eng;
    KmCartridge* cart;
    char         err[1024];
} Game;

static const char* eval(Game* g, const char* expr) {
    static char out[4096];
    const bool  ok = km_cartridge_eval(g->cart, expr, out, sizeof(out), g->err, sizeof(g->err));
    if (!ok)
        fprintf(stderr, "%s\n  %s\n", expr, g->err);
    SUMMA_TEST_ASSERT(ok);
    return out;
}

static void game_open(Game* g, uint32_t width, uint32_t height) {
    memset(g, 0, sizeof(*g));
    SUMMA_TEST_ASSERT(km_engine_init(&g->eng, width, height, 7));
    g->cart = km_cartridge_create(&g->eng);
    SUMMA_TEST_ASSERT(km_cartridge_enable_console(g->cart));
    SUMMA_TEST_ASSERT(km_cartridge_add_library_path(g->cart, "komodo/lib"));
    const char* const tmp = getenv("TEST_TMPDIR");
    char              def[1100];
    snprintf(def, sizeof(def), "(define test-dir \"%s\")", tmp ? tmp : "/tmp");
    eval(g, def);
}

static void step(Game* g) {
    const bool ok = km_cartridge_step(g->cart, 1.0f / 60.0f, false, g->err, sizeof(g->err));
    if (!ok)
        fprintf(stderr, "%s\n", g->err);
    SUMMA_TEST_ASSERT(ok);
}

static void game_start(Game* g) {
    game_open(g, 800, 600);
    const bool ok = km_cartridge_load_cstr(g->cart, GAME, g->err, sizeof(g->err));
    if (!ok)
        fprintf(stderr, "%s\n", g->err);
    SUMMA_TEST_ASSERT(ok);
    step(g);
}

static void game_end(Game* g) {
    km_cartridge_destroy(g->cart);
    km_engine_free(&g->eng);
}

static void run_script(const char* path) {
    Game g;
    game_open(&g, 800, 600);
    const bool ok = km_cartridge_load_file(g.cart, path, g.err, sizeof(g.err));
    if (!ok)
        fprintf(stderr, "%s: %s\n", path, g.err);
    SUMMA_TEST_ASSERT(ok);
    game_end(&g);
}

static void tap_with(Game* g, uint32_t mods, int key) {
    g->eng.input.mods = mods;
    km_engine_inject_key(&g->eng, key, true);
    step(g);
    km_engine_inject_key(&g->eng, key, false);
    g->eng.input.mods = 0;
    step(g);
}

static void tap(Game* g, int key) {
    tap_with(g, 0, key);
}

static void hold(Game* g, int key, int frames) {
    km_engine_inject_key(&g->eng, key, true);
    for (int i = 0; i < frames; ++i)
        step(g);
    km_engine_inject_key(&g->eng, key, false);
    step(g);
}

static void mouse(Game* g, float x, float y, int button, bool down) {
    km_engine_inject_mouse(&g->eng, x, y, button, down);
    step(g);
}

static void click(Game* g, float x, float y) {
    mouse(g, x, y, KM_MOUSE_LEFT, false);
    mouse(g, x, y, KM_MOUSE_LEFT, true);
    mouse(g, x, y, KM_MOUSE_LEFT, false);
    step(g); /* Buttons act while drawing, so what they changed shows a frame later. */
}

/* The screen position of a point in the world. */
static KmVec2 at(Game* g, double x, double y) {
    char expr[160];
    snprintf(expr, sizeof(expr), "(let ((s (editor-screen-at ed %f %f 0))) (list (car s) (cadr s)))", x, y);
    KmVec2 p = {0};
    SUMMA_TEST_ASSERT_EQ_INT(2, sscanf(eval(g, expr), "(%f %f)", &p.x, &p.y));
    return p;
}

static void drag(Game* g, double x0, double y0, double x1, double y1) {
    const KmVec2 a = at(g, x0, y0);
    const KmVec2 b = at(g, x1, y1);
    mouse(g, a.x, a.y, KM_MOUSE_LEFT, false);
    mouse(g, a.x, a.y, KM_MOUSE_LEFT, true);
    mouse(g, (a.x + b.x) / 2.0f, (a.y + b.y) / 2.0f, KM_MOUSE_LEFT, true);
    mouse(g, b.x, b.y, KM_MOUSE_LEFT, true);
    mouse(g, b.x, b.y, KM_MOUSE_LEFT, false);
}

static void click_cell(Game* g, double x, double y) {
    const KmVec2 p = at(g, x, y);
    click(g, p.x, p.y);
}

/* Finds text drawn last frame. */
static bool find_text(Game* g, const char* text, KmVec2* out) {
    for (size_t i = 0; i < g->eng.draw.count; ++i) {
        const KmDrawCmd* const cmd = &g->eng.draw.cmds[i];
        if (cmd->kind == KM_CMD_TEXT && strcmp(km_draw_cmd_text_ptr(&g->eng.draw, cmd), text) == 0) {
            *out = (KmVec2){cmd->as.text.x + 3.0f, cmd->as.text.y + 3.0f};
            return true;
        }
    }
    return false;
}

static void click_text(Game* g, const char* text) {
    KmVec2 p = {0};
    if (!find_text(g, text, &p))
        fprintf(stderr, "nothing on screen says \"%s\"\n", text);
    SUMMA_TEST_ASSERT(find_text(g, text, &p));
    click(g, p.x, p.y);
}

static bool shown(Game* g, const char* text) {
    KmVec2 p;
    return find_text(g, text, &p);
}

/* Clicks the field at an offset from its label and replaces what it says. */
static void fill_field(Game* g, const char* label, float dx, float dy, const char* text) {
    KmVec2 p = {0};
    SUMMA_TEST_ASSERT(find_text(g, label, &p));
    click(g, p.x + dx, p.y + dy);
    SUMMA_TEST_ASSERT_EQ_STR("#t", eval(g, "(km/ui-text-focused?)"));
    tap(g, KM_KEY_END);
    for (int i = 0; i < 24; ++i)
        tap(g, KM_KEY_BACKSPACE);
    for (const char* c = text; *c; ++c) {
        km_engine_inject_key(&g->eng, *c, true);
        km_engine_inject_text(&g->eng, (char[]){*c, '\0'});
        step(g);
        km_engine_inject_key(&g->eng, *c, false);
        step(g);
    }
}

static void test_world_library(void) {
    run_script("komodo/tests/world_test.scm");
}

static void test_editor_commands(void) {
    run_script("komodo/tests/editor_test.scm");
}

static void test_blit(void) {
    Game g;
    game_open(&g, 64, 64);
    eval(&g, "(define t (km/create-texture 4 4))");
    eval(&g, "(define pal (make-bytevector 1024 0))");
    eval(&g,
         "(define (color! c r) (bytevector-u8-set! pal (* 4 (char->integer c)) r)"
         "  (bytevector-u8-set! pal (+ 3 (* 4 (char->integer c))) 255))");
    eval(&g, "(begin (color! #\\a 10) (color! #\\b 20) (color! #\\c 30) (color! #\\d 40))");
    eval(&g, "(define grid (string->utf8 \"aabbaabbccddccdd\"))");
    SUMMA_TEST_ASSERT_EQ_STR("#t", eval(&g, "(km/texture-blit-grid! t 3 3 grid 4 -1 0 2 pal)"));
    const KmTexture* const t = km_texture_get(&g.eng.textures, (KmTextureId)strtol(eval(&g, "t"), nullptr, 10));
    const uint8_t          want[3][3] = {{0, 10, 20}, {0, 30, 40}, {0, 0, 0}};
    for (size_t y = 0; y < 3u; ++y) {
        for (size_t x = 0; x < 3u; ++x)
            SUMMA_TEST_ASSERT_EQ_INT(want[y][x], ((const uint8_t*)t->pixels)[(y * t->width + x) * 4u]);
    }
    static const char* const BAD[] = {
        "(km/texture-blit-grid! 99 3 3 grid 4 0 0 1 pal)",
        "(km/texture-blit-grid! 0 3 3 grid 4 0 0 1 pal)",
        "(km/texture-blit-grid! t 5 3 grid 4 0 0 1 pal)",
        "(km/texture-blit-grid! t 3 0 grid 4 0 0 1 pal)",
        "(km/texture-blit-grid! t 3 3 grid 5 0 0 1 pal)",
        "(km/texture-blit-grid! t 3 3 grid 0 0 0 1 pal)",
        "(km/texture-blit-grid! t 3 3 grid 4 0 0 0 pal)",
        "(km/texture-blit-grid! t 3 3 grid 4 9999999999999 0 1 pal)",
        "(km/texture-blit-grid! t 3 3 grid 4 0 0 1 (make-bytevector 1023 0))",
        "(km/texture-blit-grid! t 3 3 \"grid\" 4 0 0 1 pal)",
        "(km/texture-blit-grid! t 3 3 grid 4 0 0 1)",
    };
    for (size_t i = 0; i < sizeof(BAD) / sizeof(BAD[0]); ++i) {
        char out[64];
        SUMMA_TEST_ASSERT(!km_cartridge_eval(g.cart, BAD[i], out, sizeof(out), g.err, sizeof(g.err)));
        SUMMA_TEST_ASSERT(strstr(g.err, "km/texture-blit-grid!"));
    }
    SUMMA_TEST_ASSERT_EQ_STR("#t",
                             eval(&g, "(km/texture-blit-grid! t 4 4 grid 4 2000000000 -2000000000 1048576 pal)"));
    game_end(&g);
}

static void test_painting_tools(void) {
    Game g;
    game_start(&g);
    tap(&g, '3');
    SUMMA_TEST_ASSERT_EQ_STR("paint", eval(&g, "(editor-tool ed)"));
    click_text(&g, "#  Wall");
    drag(&g, 15.5, 12.5, 19.5, 12.5);
    SUMMA_TEST_ASSERT_EQ_STR("(#\\. #\\# #\\# #\\# #\\.)", eval(&g, "(map (lambda (x) (at x 12)) '(14 15 17 19 20))"));
    tap(&g, '5');
    click_cell(&g, 17.5, 12.5);
    SUMMA_TEST_ASSERT_EQ_STR("(#\\# #\\. #\\#)", eval(&g, "(map (lambda (x) (at x 12)) '(16 17 18))"));
    tap(&g, '4');
    drag(&g, 22.5, 18.5, 20.5, 16.5);
    SUMMA_TEST_ASSERT_EQ_STR("(#\\# #\\# #\\# #\\.)", eval(&g, "(map at '(20 22 21 23) '(16 18 17 18))"));
    /* The cell under the cursor, by key and by tool. */
    const KmVec2 grass = at(&g, 25.5, 18.5);
    mouse(&g, grass.x, grass.y, KM_MOUSE_LEFT, false);
    tap(&g, 'i');
    SUMMA_TEST_ASSERT_EQ_STR("(#\\. fill)", eval(&g, "(list (editor-char ed) (editor-tool ed))"));
    tap(&g, '8');
    click_cell(&g, 21.5, 17.5);
    SUMMA_TEST_ASSERT_EQ_STR("(#\\# paint)", eval(&g, "(list (editor-char ed) (editor-tool ed))"));
    tap(&g, ']');
    tap(&g, ']');
    SUMMA_TEST_ASSERT_EQ_STR("3", eval(&g, "(editor-brush ed)"));
    tap(&g, '[');
    tap(&g, ']');
    tap(&g, '6');
    drag(&g, 25.5, 15.5, 26.5, 15.5);
    SUMMA_TEST_ASSERT_EQ_STR(
        "(#\\0 #\\1 #\\1 #\\0)",
        eval(&g, "(map (lambda (x y) (world-ref w ':height x y)) '(23 24 27 28) '(15 14 16 15))"));
    tap(&g, '7');
    click_cell(&g, 25.5, 15.5);
    SUMMA_TEST_ASSERT_EQ_STR("#\\0", eval(&g, "(world-ref w ':height 25 15)"));

    /* One step for each stroke, and nothing left behind. */
    SUMMA_TEST_ASSERT_EQ_STR("(5 #t)", eval(&g, "(let ((n (undo-all!))) (list n (string=? start (text))))"));
    game_end(&g);
}

static void test_entity_tools(void) {
    Game g;
    game_start(&g);
    /* A click that wobbles selects without moving. */
    const KmVec2 p = at(&g, 20.5, 15.5);
    mouse(&g, p.x, p.y, KM_MOUSE_LEFT, true);
    mouse(&g, p.x + 2.0f, p.y, KM_MOUSE_LEFT, true);
    mouse(&g, p.x + 2.0f, p.y, KM_MOUSE_LEFT, false);
    SUMMA_TEST_ASSERT_EQ_STR("(#t #f)", eval(&g, "(list (eqv? guard-id (editor-selected ed)) (editor-dirty? ed))"));
    drag(&g, 20.5, 15.5, 24.5, 13.5);
    SUMMA_TEST_ASSERT_EQ_STR("(24.5 13.5 0)", eval(&g, "(map (lambda (v) (/ (round (* 100 v)) 100)) (where (it)))"));
    tap(&g, 'r');
    tap(&g, 'r');
    tap_with(&g, KM_MOD_SHIFT, 'r');
    SUMMA_TEST_ASSERT_EQ_STR("31", eval(&g, "(entity-angle (it))"));
    tap(&g, 'g');
    SUMMA_TEST_ASSERT_EQ_STR("#t", eval(&g, "(editor-snap? ed)"));
    tap_with(&g, KM_MOD_GUI, 'd');
    SUMMA_TEST_ASSERT_EQ_STR("2", eval(&g, "(world-entity-count w)"));
    tap(&g, KM_KEY_DELETE);
    SUMMA_TEST_ASSERT_EQ_STR("1", eval(&g, "(world-entity-count w)"));
    tap(&g, '2');
    click_text(&g, "Door");
    click_cell(&g, 17.2, 11.9);
    SUMMA_TEST_ASSERT_EQ_STR("(door 17.5 11.5 7)",
                             eval(&g,
                                  "(let ((e (world-entity w (editor-selected ed))))"
                                  "  (list (entity-kind e) (entity-x e) (entity-y e) (entity-prop e ':seed)))"));
    /* Clicking nothing selects nothing. */
    tap(&g, '1');
    click_cell(&g, 28.0, 20.0);
    SUMMA_TEST_ASSERT_EQ_STR("#f", eval(&g, "(editor-selected ed)"));

    tap_with(&g, KM_MOD_CTRL, 'z');
    SUMMA_TEST_ASSERT_EQ_STR("1", eval(&g, "(world-entity-count w)"));
    tap_with(&g, KM_MOD_CTRL | KM_MOD_SHIFT, 'z');
    SUMMA_TEST_ASSERT_EQ_STR("2", eval(&g, "(world-entity-count w)"));
    eval(&g, "(undo-all!)");
    SUMMA_TEST_ASSERT_EQ_STR("#t", eval(&g, "(string=? start (text))"));
    game_end(&g);
}

static void test_inspector(void) {
    Game g;
    game_start(&g);
    click_cell(&g, 20.5, 15.5);
    /* Typing must not trigger the shortcuts for g, r, i, or Backspace. */
    fill_field(&g, "Name", 20.0f, 24.0f, "grim wasd");
    SUMMA_TEST_ASSERT_EQ_STR("(\"grim wasd\" 0 #f)",
                             eval(&g, "(list (entity-prop (it) ':name) (entity-angle (it)) (editor-snap? ed))"));
    SUMMA_TEST_ASSERT_EQ_STR(
        "#t", eval(&g, "(and (= 20 (vector-ref (editor-camera ed) 0)) (= 15 (vector-ref (editor-camera ed) 1)))"));
    fill_field(&g, "X", 100.0f, 0.0f, "22.25");
    SUMMA_TEST_ASSERT_EQ_STR("22.25", eval(&g, "(entity-x (it))"));
    SUMMA_TEST_ASSERT(shown(&g, "22.25"));
    fill_field(&g, "Height", 100.0f, 0.0f, "-1.5");
    SUMMA_TEST_ASSERT_EQ_STR("-1.5", eval(&g, "(entity-z (it))"));
    fill_field(&g, "Height", 100.0f, 0.0f, "1/4"); /* files have no exact fractions */
    SUMMA_TEST_ASSERT_EQ_STR("0.25", eval(&g, "(entity-z (it))"));
    fill_field(&g, "Angle", 100.0f, 0.0f, "1/2");
    SUMMA_TEST_ASSERT_EQ_STR("0.5", eval(&g, "(entity-angle (it))"));
    fill_field(&g, "Angle", 100.0f, 0.0f, "450");
    SUMMA_TEST_ASSERT_EQ_STR("90", eval(&g, "(entity-angle (it))"));
    SUMMA_TEST_ASSERT(shown(&g, "450")); /* as typed, until the field is left */
    /* Escape leaves the field, then closes the editor. */
    tap(&g, KM_KEY_ESCAPE);
    SUMMA_TEST_ASSERT_EQ_STR("(#t #f)", eval(&g, "(list (editor-open? ed) (km/ui-text-focused?))"));
    SUMMA_TEST_ASSERT(shown(&g, "90"));
    click_text(&g, "guard");
    SUMMA_TEST_ASSERT_EQ_STR("\"smith\"", eval(&g, "(entity-prop (it) ':role)"));
    click_text(&g, "+15");
    SUMMA_TEST_ASSERT_EQ_STR("105", eval(&g, "(entity-angle (it))"));

    tap(&g, '2');
    click_text(&g, "Door");
    click_cell(&g, 17.5, 11.5);
    fill_field(&g, "Seed", 100.0f, 0.0f, "4x2");
    SUMMA_TEST_ASSERT_EQ_STR("4", eval(&g, "(entity-prop (world-entity w (editor-selected ed)) ':seed)"));
    tap(&g, KM_KEY_ESCAPE);
    click_text(&g, "Locked");
    SUMMA_TEST_ASSERT_EQ_STR("#t", eval(&g, "(entity-prop (world-entity w (editor-selected ed)) ':locked)"));

    /* A name typed into one field is one step. */
    SUMMA_TEST_ASSERT_EQ_STR("(11 #t)", eval(&g, "(let ((n (undo-all!))) (list n (string=? start (text))))"));
    tap(&g, KM_KEY_ESCAPE);
    SUMMA_TEST_ASSERT_EQ_STR("#f", eval(&g, "(editor-open? ed)"));
    game_end(&g);
}

/* Looking at an entity must not change it, whatever its properties hold. */
static void test_inspecting_odd_data(void) {
    Game g;
    game_start(&g);
    eval(&g, "(define book (make-string 3000 #\\b))");
    eval(
        &g,
        "(define odd (list"
        "  (world-add! w 'person 18.5 12.5 0 33.3333333 `((:name . ,book) (:role . nil)))"
        "  (world-add! w 'door 19.5 12.5 0.5 0 '((:seed . \"seven\") (:locked . 3) (:notes . (1 2)) (:owner . ghost)))"
        "  (world-add! w 'ghost 20.5 12.5 0 0 '((:name . 5)))"
        "  (world-add! w 'door 21.5 12.5 0 0 '())))");
    eval(&g, "(define start (text))");
    for (int i = 0; i < 4; ++i) {
        char expr[80];
        snprintf(expr, sizeof(expr), "(editor-select! ed (entity-id (list-ref odd %d)))", i);
        eval(&g, expr);
        step(&g);
        step(&g);
    }
    SUMMA_TEST_ASSERT_EQ_STR("(#f #t)", eval(&g, "(list (editor-dirty? ed) (string=? start (text)))"));
    game_end(&g);
}

static void test_panels_and_files(void) {
    Game g;
    game_start(&g);
    eval(&g, "(forget!)");
    click_text(&g, "Paint");
    click_text(&g, "#  Wall");
    SUMMA_TEST_ASSERT_EQ_STR("(#f #\\#)", eval(&g, "(list (editor-dirty? ed) (editor-char ed))"));
    /* Clicks on the panels and status bar do not reach the world behind them. */
    click(&g, 80.0f, 590.0f);
    click(&g, 170.0f, 560.0f);
    click(&g, 700.0f, 560.0f);
    SUMMA_TEST_ASSERT_EQ_STR("#f", eval(&g, "(editor-dirty? ed)"));
    /* A stroke may end over a panel. */
    const KmVec2 a = at(&g, 14.5, 12.5);
    mouse(&g, a.x, a.y, KM_MOUSE_LEFT, true);
    mouse(&g, 60.0f, a.y, KM_MOUSE_LEFT, true);
    mouse(&g, 60.0f, a.y, KM_MOUSE_LEFT, false);
    SUMMA_TEST_ASSERT_EQ_STR("(1 #t)", eval(&g, "(let ((n (undo-all!))) (list n (string=? start (text))))"));

    click_cell(&g, 20.5, 12.5);
    SUMMA_TEST_ASSERT(shown(&g, "Test *"));
    click_text(&g, "Undo");
    SUMMA_TEST_ASSERT(shown(&g, "Test"));
    click_text(&g, "Redo");
    click_text(&g, "Save");
    SUMMA_TEST_ASSERT_EQ_STR("(#t #f)", eval(&g, "(list (file-exists? path) (editor-dirty? ed))"));
    click_text(&g, "Export as text");
    eval(&g, "(define saved (text))");
    SUMMA_TEST_ASSERT_EQ_STR(
        "#t", eval(&g, "(string=? saved (dron-format (dron-read-file (string-append test-dir \"/input.dron\")) #t))"));
    click_cell(&g, 22.5, 12.5);
    click_text(&g, "Load");
    SUMMA_TEST_ASSERT_EQ_STR("#t", eval(&g, "(editor-dirty? ed)"));
    click_text(&g, "Load?");
    SUMMA_TEST_ASSERT_EQ_STR("(#t #f)", eval(&g, "(list (string=? saved (text)) (editor-dirty? ed))"));
    click_cell(&g, 23.5, 12.5);
    tap_with(&g, KM_MOD_GUI, 's');
    SUMMA_TEST_ASSERT_EQ_STR("#f", eval(&g, "(editor-dirty? ed)"));

    /* Closing keeps edits; the console opens it again. */
    click_cell(&g, 24.5, 12.5);
    click_text(&g, "Close editor");
    SUMMA_TEST_ASSERT_EQ_STR("(#f #\\#)", eval(&g, "(list (editor-open? ed) (at 24 12))"));
    tap(&g, '`');
    km_engine_inject_text(&g.eng, "(editor)");
    step(&g);
    tap(&g, KM_KEY_ENTER);
    SUMMA_TEST_ASSERT_EQ_STR("(#t #f #t)", eval(&g, "(list (editor-open? ed) (km/console-open?) (editor-dirty? ed))"));
    eval(&g, "(forget!)");
    game_end(&g);
}

static void test_cameras(void) {
    Game g;
    game_start(&g);
    const char* const camera = "(let ((c (editor-camera ed))) (map (lambda (i) (vector-ref c i)) '(0 1 2 3 4)))";
    float             x0 = 0, y0 = 0, z0 = 0, yaw0 = 0, pitch0 = 0;
    float             x = 0, y = 0, z = 0, yaw = 0, pitch = 0;
    SUMMA_TEST_ASSERT_EQ_INT(5, sscanf(eval(&g, camera), "(%f %f %f %f %f)", &x0, &y0, &z0, &yaw0, &pitch0));
    hold(&g, 'd', 10);
    hold(&g, KM_KEY_DOWN, 10);
    sscanf(eval(&g, camera), "(%f %f", &x, &y);
    SUMMA_TEST_ASSERT(x > x0 + 1.0f && y > y0 + 1.0f);

    /* The wheel keeps the spot under the cursor where it is. */
    const KmVec2 spot = at(&g, 26.0, 18.0);
    mouse(&g, spot.x, spot.y, KM_MOUSE_LEFT, false);
    for (int i = 0; i < 3; ++i) {
        g.eng.input.scroll_y = 1.0f;
        step(&g);
    }
    KmVec2 now = at(&g, 26.0, 18.0);
    SUMMA_TEST_ASSERT(fabsf(now.x - spot.x) < 0.1f && fabsf(now.y - spot.y) < 0.1f);
    SUMMA_TEST_ASSERT_EQ_STR("#t", eval(&g, "(> (editor-zoom ed) 40)"));

    mouse(&g, 400.0f, 300.0f, KM_MOUSE_MIDDLE, false);
    now = at(&g, 26.0, 18.0);
    mouse(&g, 400.0f, 300.0f, KM_MOUSE_MIDDLE, true);
    mouse(&g, 430.0f, 280.0f, KM_MOUSE_MIDDLE, true);
    mouse(&g, 430.0f, 280.0f, KM_MOUSE_MIDDLE, false);
    const KmVec2 after = at(&g, 26.0, 18.0);
    SUMMA_TEST_ASSERT(fabsf(after.x - now.x - 30.0f) < 0.1f && fabsf(after.y - now.y + 20.0f) < 0.1f);

    /* Tab keeps the place. */
    sscanf(eval(&g, camera), "(%f %f", &x0, &y0);
    tap(&g, KM_KEY_TAB);
    SUMMA_TEST_ASSERT_EQ_STR("fly", eval(&g, "(editor-view ed)"));
    sscanf(eval(&g, camera), "(%f %f", &x, &y);
    SUMMA_TEST_ASSERT(fabsf(x - x0) < 0.001f && fabsf(y - y0) < 0.001f);

    /* Moving the mouse turns the view only while the right button is down. */
    mouse(&g, 450.0f, 280.0f, KM_MOUSE_RIGHT, true);
    SUMMA_TEST_ASSERT(g.eng.mouse_captured);
    mouse(&g, 550.0f, 240.0f, KM_MOUSE_RIGHT, true);
    mouse(&g, 550.0f, 240.0f, KM_MOUSE_RIGHT, false);
    SUMMA_TEST_ASSERT(!g.eng.mouse_captured);
    sscanf(eval(&g, camera), "(%f %f %f %f %f)", &x, &y, &z, &yaw, &pitch);
    SUMMA_TEST_ASSERT(yaw > yaw0 + 0.2f && pitch > pitch0 + 0.1f);
    mouse(&g, 300.0f, 300.0f, KM_MOUSE_RIGHT, false);
    float yaw2 = 0;
    sscanf(eval(&g, camera), "(%f %f %f %f", &x, &y, &z, &yaw2);
    SUMMA_TEST_ASSERT(fabsf(yaw2 - yaw) < 0.0001f);

    /* W goes where the camera looks, E goes up. */
    eval(&g, "(editor-camera-set! ed 20 15 2 1.5707963 0)");
    hold(&g, 'w', 20);
    sscanf(eval(&g, camera), "(%f %f %f", &x, &y, &z);
    SUMMA_TEST_ASSERT(fabsf(x - 20.0f) < 0.01f && y > 16.0f && fabsf(z - 2.0f) < 0.01f);
    hold(&g, 'e', 20);
    sscanf(eval(&g, camera), "(%f %f %f", &x, &y, &z);
    SUMMA_TEST_ASSERT(z > 3.0f);

    /* The tools work here too. */
    eval(&g, "(editor-camera-set! ed 16 15.5 4 0 -0.7)");
    tap(&g, '3');
    click_text(&g, "#  Wall");
    click_cell(&g, 20.5, 14.5);
    SUMMA_TEST_ASSERT_EQ_STR("#\\#", eval(&g, "(at 20 14)"));
    tap(&g, '1');
    drag(&g, 20.5, 15.5, 21.5, 16.5);
    SUMMA_TEST_ASSERT_EQ_STR("(21.5 16.5 0)", eval(&g, "(map (lambda (v) (/ (round (* 50 v)) 50)) (where (it)))"));
    SUMMA_TEST_ASSERT_EQ_STR("(2 #t)", eval(&g, "(let ((n (undo-all!))) (list n (string=? start (text))))"));
    game_end(&g);
}

static void test_example_cartridge(void) {
    Game g;
    game_open(&g, 1280, 720);
    const bool ok = km_cartridge_load_file(g.cart, "komodo/cartridges/editor/main.scm", g.err, sizeof(g.err));
    if (!ok)
        fprintf(stderr, "%s\n", g.err);
    SUMMA_TEST_ASSERT(ok);
    step(&g);
    tap(&g, '`');
    km_engine_inject_text(&g.eng, "(editor)");
    step(&g);
    tap(&g, KM_KEY_ENTER);
    SUMMA_TEST_ASSERT_EQ_STR("(#t #f)", eval(&g, "(list (editor-open? ed) (km/console-open?))"));
    tap(&g, KM_KEY_TAB);
    SUMMA_TEST_ASSERT_EQ_STR("fly", eval(&g, "(editor-view ed)"));
    tap(&g, KM_KEY_ESCAPE);
    SUMMA_TEST_ASSERT_EQ_STR("#f", eval(&g, "(editor-open? ed)"));
    game_end(&g);
}

int main(int argc, char** argv) {
    summa_test_begin("komodo_editor", argc, argv);
    SUMMA_TEST_RUN(test_world_library);
    SUMMA_TEST_RUN(test_blit);
    SUMMA_TEST_RUN(test_editor_commands);
    SUMMA_TEST_RUN(test_painting_tools);
    SUMMA_TEST_RUN(test_entity_tools);
    SUMMA_TEST_RUN(test_inspector);
    SUMMA_TEST_RUN(test_inspecting_odd_data);
    SUMMA_TEST_RUN(test_panels_and_files);
    SUMMA_TEST_RUN(test_cameras);
    SUMMA_TEST_RUN(test_example_cartridge);
    return summa_test_end();
}
