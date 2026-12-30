#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_cartridge.h>
#include <komodo/km_engine.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>

/* Every test edits this 20 x 10 world. The window makes the map view 400 x 200, so the whole world shows at 19.2
 * pixels a cell. The fly view draws the world flat, 10 pixels a cell from the corner of the view, whatever the camera.
 */
enum {
    WIDTH    = 840,
    HEIGHT   = 424,
    HEIGHT_2 = 900, /* tall enough to show both panels without scrolling */
};

static const char* const SRC =
    "(import (scheme base) (scheme file) (komodo world) (komodo editor))\n"
    "(define w (make-world 20 10 '((ground . #\\.) (height . #\\2) (roof . #\\space))))\n"
    "(world-add-entity! w 'goblin 4.5 4.5 0.0 0.0 '((hp . 10) (name . \"Bob\") (mood . calm) (boss . #f)))\n"
    "(world-add-entity! w 'chest 12.5 4.5 0.0 90.0 '((gold . 5) (note . \"old\")))\n"
    "(define cameras '())\n"
    "(define ed (make-editor w\n"
    "  `((path . \"unset.dron\")\n"
    "    (layers (ground tiles (#\\. \"Grass\" 90 150 80) (#\\# \"Wall\" 120 120 120) (#\\~ \"Water\" 40 80 200))\n"
    "            (height heights #\\0 #\\9)\n"
    "            (roof tiles (#\\space \"Open\" 0 0 0 0) (#\\r \"Tiled\" 200 80 60)))\n"
    "    (kinds (goblin \"Goblin\" (200 60 60) (hp number 10 0 100) (name text \"\") (mood choice calm angry asleep)\n"
    "                   (boss switch #f))\n"
    "           (chest \"Chest\" (220 180 60) (gold number 1)))\n"
    "    (draw . ,(lambda (c) (set! cameras (cons c cameras)) (km/clear 9 8 7) (km/text \"FLY\" 300 5 1 9 9 9)))\n"
    "    (screen->world . ,(lambda (c x y) (list (/ (- x 220) 10) (/ y 10) 1.5)))\n"
    "    (world->screen . ,(lambda (c x y z) (list (+ 220 (* 10 x)) (* 10 y)))))))\n"
    "(define (cell l x y) (string (integer->char (world-cell w l x y))))\n"
    "(define (ent id) (world-entity w id))\n"
    "(define (km-draw) (km/clear 1 2 3) (editor-draw! ed))\n"
    "(define start (world->string w))\n"
    "(define (at-start?) (string=? start (world->string w)))\n"
    "(define (undo-all!) (if (editor-can-undo? ed) (begin (editor-undo! ed) (+ 1 (undo-all!))) 0))\n"
    "(define (redo-all!) (when (editor-can-redo? ed) (editor-redo! ed) (redo-all!)))\n"
    "(editor-open! ed)\n";

typedef struct {
    KmEngine     eng;
    KmCartridge* cart;
} Game;

typedef Game* GamePtr;

static void frame(Game* g) {
    char err[256] = {0};
    SUMMA_TEST_ASSERT(km_cartridge_step(g->cart, 1.0f / 60.0f, false, err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("", err);
}

static Game* game_new(const char* src, uint32_t width, uint32_t height) {
    Game* g = calloc(1, sizeof(*g));
    if (!g || !km_engine_init(&g->eng, width, height, 7))
        abort();
    g->cart       = km_cartridge_create(&g->eng);
    char err[256] = {0};
    SUMMA_TEST_ASSERT(km_cartridge_load_cstr(g->cart, src, err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_STR("", err);
    frame(g);
    return g;
}

static void game_free(Game* g) {
    km_cartridge_destroy(g->cart);
    km_engine_free(&g->eng);
    free(g);
}

#define SCOPED_GAME(var) SUMMA_TEST_SCOPED_VALUE(GamePtr, var, game_new(SRC, WIDTH, HEIGHT), game_free)
#define SCOPED_TALL_GAME(var) SUMMA_TEST_SCOPED_VALUE(GamePtr, var, game_new(SRC, WIDTH, HEIGHT_2), game_free)

static bool is(Game* g, const char* expr, const char* expected) {
    char       out[512] = {0};
    char       err[256] = {0};
    const bool ok       = km_cartridge_eval(g->cart, expr, out, sizeof(out), err, sizeof(err));
    if (!ok || strcmp(out, expected) != 0)
        fprintf(stderr, "%s: expected %s, got %s%s\n", expr, expected, out, err);
    return ok && strcmp(out, expected) == 0;
}

#define IS(expr, expected) SUMMA_TEST_ASSERT(is(g, expr, expected))
#define DO(expr) IS("(begin " expr " 'done)", "done")

/* Undoes everything, checks the world and the count of steps, then does it all again. */
static void check_undo(Game* g, const char* steps) {
    DO("(define edited (world->string w))");
    IS("(string=? edited start)", "#f");
    IS("(undo-all!)", steps);
    IS("(at-start?)", "#t");
    IS("(editor-dirty? ed)", "#f");
    IS("(begin (redo-all!) (string=? edited (world->string w)))", "#t");
    IS("(editor-dirty? ed)", "#t");
}

static void mouse(Game* g, KmVec2 at, int button, bool down) {
    km_engine_inject_mouse(&g->eng, at.x, at.y, button, down);
    frame(g);
}

static void click(Game* g, KmVec2 at) {
    mouse(g, at, KM_MOUSE_LEFT, true);
    mouse(g, at, KM_MOUSE_LEFT, false);
}

static void drag(Game* g, KmVec2 from, KmVec2 to) {
    const KmVec2 mid = {(from.x + to.x) * 0.5f, (from.y + to.y) * 0.5f};
    mouse(g, from, KM_MOUSE_LEFT, true);
    mouse(g, mid, KM_MOUSE_LEFT, true);
    mouse(g, to, KM_MOUSE_LEFT, true);
    mouse(g, to, KM_MOUSE_LEFT, false);
}

/* The pixel of a world point in the map view, before any pan or zoom. */
static KmVec2 map(const Game* g, float x, float y) {
    const float vw = (float)g->eng.width - 440.0f;
    const float vh = (float)g->eng.height - 24.0f;
    const float s  = 0.96f * fminf(vw / 20.0f, vh / 10.0f);
    return (KmVec2){220.0f + vw * 0.5f + (x - 10.0f) * s, vh * 0.5f + (y - 5.0f) * s};
}

static void tap(Game* g, int key) {
    km_engine_inject_key(&g->eng, key, true);
    frame(g);
    km_engine_inject_key(&g->eng, key, false);
    frame(g);
}

static void chord(Game* g, uint32_t mods, int key) {
    g->eng.input.mods = mods;
    tap(g, key);
    g->eng.input.mods = 0;
}

static const KmDrawCmd* find_text(const Game* g, const char* text, float from_x) {
    for (size_t i = 0; i < g->eng.draw.count; ++i) {
        const KmDrawCmd* const cmd = &g->eng.draw.cmds[i];
        if (cmd->kind == KM_CMD_TEXT && cmd->as.text.x >= from_x && cmd->as.text.len == strlen(text) &&
            memcmp(km_draw_cmd_text_ptr(&g->eng.draw, cmd), text, cmd->as.text.len) == 0)
            return cmd;
    }
    return nullptr;
}

static bool drawn(const Game* g, const char* text) {
    return find_text(g, text, 0.0f) != nullptr;
}

/* Clicks the first widget right of `from_x` with this text on it. `dx` reaches the field beside a label. */
static void press_from(Game* g, const char* text, float from_x, float dx) {
    const KmDrawCmd* const cmd = find_text(g, text, from_x);
    if (!cmd)
        fprintf(stderr, "no widget says %s\n", text);
    SUMMA_TEST_ASSERT(cmd != nullptr);
    if (cmd)
        click(g, (KmVec2){cmd->as.text.x + 4.0f + dx, cmd->as.text.y + 4.0f});
    frame(g); /* a widget shows what a click did in the next frame */
}

static void press(Game* g, const char* text) {
    press_from(g, text, 0.0f, 0.0f);
}

/* Replaces the text of the inspector field labeled `label`, one character a frame. */
static void type_field(Game* g, const char* label, const char* text) {
    press_from(g, label, (float)g->eng.width - 220.0f, 100.0f);
    chord(g, KM_MOD_CTRL, 'a');
    for (size_t i = 0; text[i]; ++i) {
        const char one[2] = {text[i], '\0'};
        km_engine_inject_text(&g->eng, one);
        frame(g);
    }
}

/* ── (komodo world) ───────────────────────────────────────────────────────── */

static void test_world_text(void) {
    SCOPED_GAME(g) {
        IS("(begin (set! w (make-world 5 5 '((ground . #\\.) (height . 48))))"
           " (world-cell-set! w 'ground 2 1 (char->integer #\\#))"
           " (world-cell-set! w 'ground 4 4 233)"
           " (world-add-entity! w 'goblin 1.5 2.25 0.0 90 '((hp . 7) (mood . calm) (boss . #t) (name . \"A "
           "\\\"b\\\"\")))"
           " (string=? (world->string w)"
           "  (string-append \"^World {\\n  :width 5\\n  :height 5\\n  :layers {\\n    :ground (\\n\""
           "   \"      \\\".....\\\"\\n      \\\"..#..\\\"\\n      \\\".....\\\"\\n      \\\".....\\\"\\n"
           "      \\\"....\\xe9;\\\"\\n    )\\n\""
           "   \"    :height (\\n      \\\"00000\\\"\\n      \\\"00000\\\"\\n      \\\"00000\\\"\\n      "
           "\\\"00000\\\"\\n"
           "      \\\"00000\\\"\\n    )\\n  }\\n\""
           "   \"  :entities (\\n    {\\n      :id 1\\n      :kind goblin\\n      :x 1.5\\n      :y 2.25\\n      :z "
           "0.0\\n\""
           "   \"      :angle 90\\n      :props {\\n        :hp 7\\n        :mood calm\\n        :boss #t\\n\""
           "   \"        :name \\\"A \\\\\\\"b\\\\\\\"\\\"\\n      }\\n    }\\n  )\\n}\\n\")))",
           "#t");
        IS("(string=? (world->string w) (world->string (string->world (world->string w))))", "#t");
        /* Every byte is one character of a row and survives both formats. */
        IS("(let ((b (make-world 256 1 '((all . 0)))))"
           " (do ((i 0 (+ i 1))) ((= i 256)) (world-cell-set! b 'all i 0 i))"
           " (world-save b \"bytes.dron\") (world-save b \"bytes.dronb\")"
           " (list (equal? (world-layer b 'all) (world-layer (world-load \"bytes.dron\") 'all))"
           "  (equal? (world-layer b 'all) (world-layer (world-load \"bytes.dronb\") 'all))))",
           "(#t #t)");
    }
}

static void test_world_api(void) {
    SCOPED_GAME(g) {
        IS("(list (world-width w) (world-height w) (world-layer-names w))", "(20 10 (ground height roof))");
        IS("(list (world-cell w 'ground -1 0) (world-cell w 'ground 20 0) (world-cell w 'ground 0 10))", "(#f #f #f)");
        IS("(let ((r (world-revision w))) (world-cell-set! w 'ground 0 0 35) (< r (world-revision w)))", "#t");
        IS("(entity-prop (ent 1) 'hp)", "10");
        IS("(list (entity-prop (ent 1) 'none) (entity-prop (ent 1) 'none 3))", "(#f 3)");
        IS("(let ((e (entity-with (ent 1) 'x 2.0 'angle 45)))"
           " (list (entity-x e) (entity-angle e) (entity-x (ent 1))))",
           "(2.0 45 4.5)");
        IS("(entity-props (entity-with-prop (entity-with-prop (ent 2) 'gold 9) 'new #t))",
           "((gold . 9) (note . \"old\") (new . #t))");
        IS("(list (world-remove-entity! w 1) (world-remove-entity! w 1) (world-entity-count w) (world-next-id w))",
           "(#t #f 1 3)");
        IS("(begin (world-put-entity! w (make-entity 9 'chest 1 1 0 0 '()) 0) (map entity-id (vector->list "
           "(world-entities w))))",
           "(9 2)");
        /* A library of the cartridge's own can use the engine's bindings. */
        IS("(begin (define-library (mine) (export wide) (import (scheme base) (komodo))"
           " (begin (define (wide) (km/width)))) (import (mine)) (wide))",
           "840");
    }
}

static void test_world_errors(void) {
    static const struct {
        const char* expr;
        const char* message;
    } CASES[] = {
        {"(string->world \"(1 2)\")", "not a ^World"},
        {"(string->world \"^World {:width 2 :height 1 :layers {:a (\\\"...\\\")}}\")",
         "layer a: row 0 has 3 cells, expected 2"},
        {"(string->world \"^World {:width 2 :height 2 :layers {:a (\\\"..\\\")}}\")",
         "layer a: expected 2 rows, got 1"},
        {"(string->world \"^World {:width 1 :height 1 :layers {:a (\\\"\\x20ac;\\\")}}\")", "above U+00FF"},
        {"(string->world \"^World {:width 1 :height 1 :layers {:a (7)}}\")", "row 0 is not a string"},
        {"(string->world \"^World {:width 0 :height 1 :layers {}}\")", "1 to 32768"},
        {"(string->world \"^World {:width 1 :height 1 :layers {} :extra 1}\")", "unknown key"},
        {"(string->world \"^World {:width 1 :height 1}\")", "missing a key"},
        {"(string->world \"^World {:width 1 :height 1 :layers {} :entities ({:id 1 :kind a :x 0 :y 0} {:id 1 :kind a "
         ":x 0 :y 0})}\")",
         "same ID"},
        {"(string->world \"^World {:width 1 :height 1 :layers {} :entities ({:id 0 :kind a :x 0 :y 0})}\")",
         "positive integer"},
        {"(string->world \"^World {:width 1 :height 1 :layers {} :entities ({:id 1 :kind a :x b :y 0})}\")",
         "finite number"},
        {"(world-load \"no-such-file.dron\")", "no-such-file.dron"},
        {"(world-cell-set! w 'ground 20 0 1)", "outside the world"},
        {"(world-layer w 'none)", "no such layer"},
        {"(make-editor w '((layers (none tiles (#\\. \"A\" 1 2 3)))))", "no layer"},
        {"(make-editor w '((layers (ground tiles (#\\. \"A\")))))", "a tile must be"},
        {"(make-editor w '((kinds (goblin \"G\" (1 2 3) (hp float 1)))))", "a property must be"},
    };
    SCOPED_GAME(g) {
        for (size_t i = 0; i < sizeof(CASES) / sizeof(CASES[0]); ++i) {
            char       out[64]  = {0};
            char       err[512] = {0};
            const bool ok       = km_cartridge_eval(g->cart, CASES[i].expr, out, sizeof(out), err, sizeof(err));
            if (ok || !strstr(err, CASES[i].message))
                fprintf(stderr, "%s: expected %s, got %s%s\n", CASES[i].expr, CASES[i].message, out, err);
            SUMMA_TEST_ASSERT(!ok && strstr(err, CASES[i].message));
        }
    }
}

/* ── Terrain ──────────────────────────────────────────────────────────────── */

static void test_paint_and_erase(void) {
    SCOPED_GAME(g) {
        IS("(editor-dirty? ed)", "#f");
        SUMMA_TEST_ASSERT(drawn(g, "WORLD EDITOR"));
        drag(g, map(g, 2.5f, 1.5f), map(g, 9.5f, 1.5f));
        IS("(list (cell 'ground 1 1) (cell 'ground 2 1) (cell 'ground 6 1) (cell 'ground 9 1) (cell 'ground 10 1))",
           "(\".\" \"#\" \"#\" \"#\" \".\")");
        IS("(list (cell 'ground 5 0) (cell 'ground 5 2))", "(\".\" \".\")");
        IS("(editor-dirty? ed)", "#t");
        frame(g);
        SUMMA_TEST_ASSERT(drawn(g, "WORLD EDITOR *"));
        tap(g, '2');
        IS("(editor-tool ed)", "erase");
        click(g, map(g, 6.5f, 1.5f));
        IS("(cell 'ground 6 1)", "\".\"");
        check_undo(g, "2");
        chord(g, KM_MOD_CTRL, 'z');
        IS("(cell 'ground 6 1)", "\"#\"");
        chord(g, KM_MOD_CTRL | KM_MOD_SHIFT, 'z');
        IS("(cell 'ground 6 1)", "\".\"");
        chord(g, KM_MOD_GUI, 'z');
        chord(g, KM_MOD_CTRL, 'y');
        IS("(cell 'ground 6 1)", "\".\"");
        /* A new edit drops what was undone. */
        chord(g, KM_MOD_CTRL, 'z');
        tap(g, '1');
        click(g, map(g, 1.5f, 8.5f));
        IS("(editor-can-redo? ed)", "#f");
    }
}

static void test_brush_size_and_edges(void) {
    SCOPED_GAME(g) {
        tap(g, ']');
        click(g, map(g, 5.5f, 5.5f));
        IS("(let loop ((x 0) (n 0)) (if (= x 200) n (loop (+ x 1) (if (= 35 (bytevector-u8-ref (world-layer w "
           "'ground) "
           "x)) (+ n 1) n))))",
           "9");
        IS("(map (lambda (c) (cell 'ground (car c) (cdr c))) '((4 . 4) (6 . 6) (3 . 5) (7 . 5)))",
           "(\"#\" \"#\" \".\" \".\")");
        click(g, map(g, 0.5f, 0.5f));
        IS("(list (cell 'ground 1 1) (cell 'ground 19 0))", "(\"#\" \".\")");
        /* A diagonal stroke leaves no gaps in any column. */
        tap(g, '[');
        drag(g, map(g, 1.5f, 8.5f), map(g, 18.5f, 6.5f));
        IS("(let loop ((x 1)) (or (> x 18) (and (memv 35 (map (lambda (y) (world-cell w 'ground x y)) '(6 7 8))) "
           "(loop "
           "(+ x 1)))))",
           "#t");
        check_undo(g, "3");
    }
}

static void test_fill_rectangle(void) {
    SCOPED_GAME(g) {
        tap(g, '3');
        drag(g, map(g, 8.5f, 6.5f), map(g, 3.5f, 2.5f));
        IS("(map (lambda (c) (cell 'ground (car c) (cdr c))) '((3 . 2) (8 . 6) (8 . 2) (5 . 4) (2 . 2) (9 . 6) (3 . "
           "7)))",
           "(\"#\" \"#\" \"#\" \"#\" \".\" \".\" \".\")");
        check_undo(g, "1");
        /* Escape drops a rectangle or stroke that is not finished. */
        mouse(g, map(g, 1.5f, 1.5f), KM_MOUSE_LEFT, true);
        mouse(g, map(g, 1.5f, 8.5f), KM_MOUSE_LEFT, true);
        tap(g, KM_KEY_ESCAPE);
        mouse(g, map(g, 1.5f, 8.5f), KM_MOUSE_LEFT, false);
        IS("(string=? edited (world->string w))", "#t");
        tap(g, '1');
        mouse(g, map(g, 1.5f, 1.5f), KM_MOUSE_LEFT, true);
        IS("(cell 'ground 1 1)", "\"#\"");
        tap(g, KM_KEY_ESCAPE);
        mouse(g, map(g, 1.5f, 1.5f), KM_MOUSE_LEFT, false);
        IS("(string=? edited (world->string w))", "#t");
    }
}

static void test_raise_and_lower(void) {
    SCOPED_GAME(g) {
        tap(g, '4');
        IS("(editor-tool ed)", "raise");
        /* Going back over cells in one stroke raises them once. */
        mouse(g, map(g, 2.5f, 3.5f), KM_MOUSE_LEFT, true);
        mouse(g, map(g, 8.5f, 3.5f), KM_MOUSE_LEFT, true);
        mouse(g, map(g, 2.5f, 3.5f), KM_MOUSE_LEFT, true);
        mouse(g, map(g, 2.5f, 3.5f), KM_MOUSE_LEFT, false);
        IS("(list (cell 'height 2 3) (cell 'height 5 3) (cell 'height 9 3))", "(\"3\" \"3\" \"2\")");
        click(g, map(g, 5.5f, 3.5f));
        IS("(cell 'height 5 3)", "\"4\"");
        tap(g, '5');
        for (int i = 0; i < 4; ++i)
            click(g, map(g, 15.5f, 3.5f));
        IS("(cell 'height 15 3)", "\"0\"");
        /* The last two clicks changed nothing, so they are not steps. */
        check_undo(g, "4");
    }
}

static void test_layers_and_tiles(void) {
    SCOPED_TALL_GAME(g) {
        press(g, "Water");
        click(g, map(g, 1.5f, 1.5f));
        IS("(cell 'ground 1 1)", "\"~\"");
        press(g, "roof");
        click(g, map(g, 2.5f, 1.5f));
        IS("(list (cell 'roof 2 1) (cell 'ground 2 1))", "(\"r\" \".\")");
        press(g, "Raise");
        IS("(editor-tool ed)", "raise");
        click(g, map(g, 3.5f, 1.5f));
        IS("(cell 'height 3 1)", "\"3\"");
        press(g, "ground");
        IS("(editor-tool ed)", "paint");
        press(g, "Rect");
        IS("(editor-tool ed)", "rect");
        press(g, "Erase");
        click(g, map(g, 1.5f, 1.5f));
        IS("(cell 'ground 1 1)", "\".\"");
        check_undo(g, "4");
        press(g, "Undo");
        IS("(cell 'ground 1 1)", "\"~\"");
        press(g, "Redo");
        IS("(cell 'ground 1 1)", "\".\"");
    }
}

/* ── Entities ─────────────────────────────────────────────────────────────── */

static void test_place_and_delete(void) {
    SCOPED_TALL_GAME(g) {
        press(g, "Chest");
        IS("(editor-tool ed)", "place");
        click(g, map(g, 7.2f, 2.9f));
        IS("(ent 3)", "#(3 chest 7.5 2.5 0.0 0.0 ((gold . 1)))");
        IS("(editor-selected ed)", "3");
        tap(g, 'g'); /* snapping off */
        click(g, map(g, 9.25f, 2.75f));
        IS("(< 9.2 (entity-x (ent 4)) 9.3)", "#t");
        /* Outside the world there is nothing to place on. */
        click(g, map(g, -0.3f, 2.0f));
        IS("(world-entity-count w)", "4");
        tap(g, KM_KEY_DELETE);
        IS("(list (world-entity-count w) (editor-selected ed))", "(3 #f)");
        tap(g, '6');
        click(g, map(g, 4.5f, 4.5f));
        IS("(editor-selected ed)", "1");
        press(g, "Delete");
        IS("(map entity-id (vector->list (world-entities w)))", "(2 3)");
        check_undo(g, "4");
    }
}

static void test_select_and_move(void) {
    SCOPED_GAME(g) {
        tap(g, '6');
        click(g, map(g, 4.7f, 4.3f));
        IS("(editor-selected ed)", "1");
        frame(g);
        SUMMA_TEST_ASSERT(drawn(g, "Goblin #1"));
        IS("(editor-can-undo? ed)", "#f");
        drag(g, map(g, 4.5f, 4.5f), map(g, 8.6f, 7.4f));
        IS("(list (entity-x (ent 1)) (entity-y (ent 1)))", "(8.5 7.5)");
        IS("(entity-x (ent 2))", "12.5");
        /* Dragging out of the world stops at its edge. */
        drag(g, map(g, 8.5f, 7.5f), map(g, 20.3f, 7.5f));
        IS("(entity-x (ent 1))", "19.5");
        check_undo(g, "2");
        IS("(editor-selected ed)", "1");
        click(g, map(g, 15.5f, 1.5f));
        IS("(editor-selected ed)", "#f");
        /* Escape puts an entity back in the middle of a drag. */
        mouse(g, map(g, 12.5f, 4.5f), KM_MOUSE_LEFT, true);
        mouse(g, map(g, 16.5f, 4.5f), KM_MOUSE_LEFT, true);
        IS("(entity-x (ent 2))", "16.5");
        tap(g, KM_KEY_ESCAPE);
        mouse(g, map(g, 16.5f, 4.5f), KM_MOUSE_LEFT, false);
        IS("(entity-x (ent 2))", "12.5");
    }
}

static void test_rotate_and_duplicate(void) {
    SCOPED_GAME(g) {
        tap(g, '8');
        drag(g, map(g, 4.5f, 4.5f), map(g, 4.6f, 8.0f));
        IS("(= (entity-angle (ent 1)) 90)", "#t");
        drag(g, map(g, 4.5f, 4.5f), map(g, 7.5f, 1.4f));
        IS("(entity-angle (ent 1))", "315.0");
        tap(g, 'g');
        drag(g, map(g, 4.5f, 4.5f), map(g, 0.5f, 4.0f));
        IS("(entity-angle (ent 1))", "187.0");
        chord(g, KM_MOD_CTRL, 'd');
        IS("(ent 3)", "#(3 goblin 5.5 4.5 0.0 187.0 ((hp . 10) (name . \"Bob\") (mood . calm) (boss . #f)))");
        IS("(editor-selected ed)", "3");
        frame(g);
        press(g, "Duplicate");
        IS("(world-entity-count w)", "4");
        check_undo(g, "5");
    }
}

static void test_inspector(void) {
    SCOPED_GAME(g) {
        tap(g, '6');
        click(g, map(g, 4.5f, 4.5f));
        frame(g);
        type_field(g, "x", "12.25");
        type_field(g, "height", "-3");
        type_field(g, "angle", "45");
        IS("(ent 1)", "#(1 goblin 12.25 4.5 -3 45 ((hp . 10) (name . \"Bob\") (mood . calm) (boss . #f)))");
        SUMMA_TEST_ASSERT(drawn(g, "12.25") && drawn(g, "4.5"));
        type_field(g, "hp", "250"); /* above its highest */
        IS("(entity-prop (ent 1) 'hp)", "100");
        type_field(g, "name", "Al 1");
        IS("(entity-prop (ent 1) 'name)", "\"Al 1\"");
        IS("(editor-tool ed)", "select"); /* the 1 was text, not the paint tool */
        press(g, "mood: calm");
        IS("(entity-prop (ent 1) 'mood)", "angry");
        press(g, "mood: angry");
        press(g, "mood: asleep");
        IS("(entity-prop (ent 1) 'mood)", "calm");
        press(g, "boss");
        IS("(entity-prop (ent 1) 'boss)", "#t");
        /* Typing in one field is one step: five fields, three choices, and a switch. */
        check_undo(g, "9");
        /* Text that is not a number yet stays in the field and changes nothing. */
        type_field(g, "y", "-");
        frame(g);
        SUMMA_TEST_ASSERT(drawn(g, "-"));
        IS("(entity-y (ent 1))", "4.5");
    }
}

static void test_inspector_undescribed_property(void) {
    SCOPED_GAME(g) {
        tap(g, '6');
        click(g, map(g, 12.5f, 4.5f));
        frame(g);
        SUMMA_TEST_ASSERT(drawn(g, "90.0")); /* not 9e+01 */
        type_field(g, "gold", "77");
        type_field(g, "note", "new");
        IS("(entity-props (ent 2))", "((gold . 77) (note . \"new\"))");
        check_undo(g, "2");
    }
}

/* ── Views ────────────────────────────────────────────────────────────────── */

static KmRect sprite_rect(const Game* g) {
    for (size_t i = 0; i < g->eng.draw.count; ++i) {
        if (g->eng.draw.cmds[i].kind == KM_CMD_SPRITE)
            return g->eng.draw.cmds[i].as.sprite.dst;
    }
    return (KmRect){0};
}

static void test_map_view(void) {
    SCOPED_GAME(g) {
        char err[256] = {0};
        SUMMA_TEST_ASSERT(km_cartridge_step(g->cart, 0.016f, true, err, sizeof(err)));
        const KmVec2   grass = map(g, 1.25f, 1.25f);
        const uint8_t* px    = g->eng.fb.pixels + ((size_t)grass.y * WIDTH + (size_t)grass.x) * 4u;
        SUMMA_TEST_ASSERT_EQ_INT(90, px[0]);
        SUMMA_TEST_ASSERT_EQ_INT(150, px[1]);
        /* Zooming in stops at one cell to the view, and the cell under the pointer stays there. */
        const KmVec2 at = map(g, 3.5f, 2.5f);
        km_engine_inject_mouse(&g->eng, at.x, at.y, -1, false);
        for (int i = 0; i < 40; ++i) {
            g->eng.input.scroll_y = 2.0f;
            frame(g);
        }
        SUMMA_TEST_ASSERT(sprite_rect(g).w >= 400.0f * 2.0f);
        click(g, at);
        IS("(cell 'ground 3 2)", "\"#\"");
        for (int i = 0; i < 40; ++i) {
            g->eng.input.scroll_y = -2.0f;
            frame(g);
        }
        tap(g, 'f');
        /* Panning by 38.4 pixels moves two cells. */
        const KmVec2 from = map(g, 10.0f, 5.0f);
        mouse(g, from, KM_MOUSE_RIGHT, true);
        mouse(g, (KmVec2){from.x + 38.4f, from.y}, KM_MOUSE_RIGHT, true);
        mouse(g, (KmVec2){from.x + 38.4f, from.y}, KM_MOUSE_RIGHT, false);
        click(g, map(g, 10.5f, 8.5f));
        IS("(cell 'ground 8 8)", "\"#\"");
        IS("(undo-all!)", "2");
        IS("(at-start?)", "#t");
    }
}

static void test_fly_view(void) {
    SCOPED_GAME(g) {
        tap(g, KM_KEY_TAB);
        IS("(editor-view ed)", "fly");
        frame(g);
        SUMMA_TEST_ASSERT(drawn(g, "FLY"));
        IS("(equal? (car cameras) (editor-camera ed))", "#t");
        /* Forward follows where the camera looks, so looking down it also goes down. */
        DO("(define c0 (editor-camera ed))");
        km_engine_inject_key(&g->eng, 'w', true);
        for (int i = 0; i < 30; ++i)
            frame(g);
        km_engine_inject_key(&g->eng, 'w', false);
        frame(g);
        IS("(let ((c (editor-camera ed))) (list (> (car c) (car c0)) (< (caddr c) (caddr c0))))", "(#t #t)");
        tap(g, 'd');
        IS("(> (cadr (editor-camera ed)) (cadr c0))", "#t");
        DO("(define c1 (editor-camera ed))");
        tap(g, 'e');
        IS("(> (caddr (editor-camera ed)) (caddr c1))", "#t");
        mouse(g, (KmVec2){400.0f, 200.0f}, KM_MOUSE_RIGHT, true);
        mouse(g, (KmVec2){440.0f, 180.0f}, KM_MOUSE_RIGHT, true);
        mouse(g, (KmVec2){440.0f, 180.0f}, KM_MOUSE_RIGHT, false);
        IS("(equal? (list-tail (editor-camera ed) 3) '(10.0 -30.0))", "#t");
        /* The same tools work through the cartridge's conversions. */
        tap(g, '1');
        click(g, (KmVec2){220.0f + 65.0f, 85.0f});
        IS("(cell 'ground 6 8)", "\"#\"");
        tap(g, '7');
        click(g, (KmVec2){220.0f + 172.0f, 23.0f});
        IS("(list (entity-kind (ent 3)) (entity-x (ent 3)) (entity-y (ent 3)) (entity-z (ent 3)))",
           "(goblin 17.5 2.5 1.5)");
        tap(g, '6');
        drag(g, (KmVec2){220.0f + 125.0f, 45.0f}, (KmVec2){220.0f + 145.0f, 65.0f});
        IS("(list (editor-selected ed) (entity-x (ent 2)) (entity-y (ent 2)))", "(2 14.5 6.5)");
        check_undo(g, "3");
    }
}

/* ── Files and opening ────────────────────────────────────────────────────── */

static void test_files(void) {
    SCOPED_TALL_GAME(g) {
        click(g, map(g, 1.5f, 1.5f));
        IS("(editor-save! ed \"saved.dronb\")", "#t");
        IS("(editor-dirty? ed)", "#f");
        IS("(string=? (world->string w) (world->string (world-load \"saved.dronb\")))", "#t");
        IS("(editor-export! ed)", "#t");
        IS("(string=? (world->string w) (call-with-input-file \"saved.dron\" (lambda (p) (read-string 100000 p))))",
           "#t");
        click(g, map(g, 2.5f, 1.5f));
        IS("(editor-dirty? ed)", "#t");
        SUMMA_TEST_ASSERT((frame(g), drawn(g, "File: unsaved changes")));
        /* Undo to what was saved is not a change, but undo past it is. */
        chord(g, KM_MOD_CTRL, 'z');
        IS("(editor-dirty? ed)", "#f");
        chord(g, KM_MOD_CTRL, 'z');
        IS("(editor-dirty? ed)", "#t");
        chord(g, KM_MOD_CTRL, 'y');
        IS("(editor-dirty? ed)", "#f");
        /* Loading is undone like any edit, and redone after later edits were undone. */
        chord(g, KM_MOD_CTRL, 'y');
        press(g, "Load");
        IS("(list (editor-dirty? ed) (cell 'ground 1 1) (cell 'ground 2 1))", "(#f \"#\" \".\")");
        DO("(define loaded (world->string w))");
        tap(g, '6');
        drag(g, map(g, 4.5f, 4.5f), map(g, 8.5f, 4.5f));
        chord(g, KM_MOD_CTRL, 'd');
        IS("(begin (editor-undo! ed) (editor-undo! ed) (editor-undo! ed) (cell 'ground 2 1))", "\"#\"");
        IS("(begin (editor-redo! ed) (string=? loaded (world->string w)))", "#t");
        IS("(undo-all!)", "3");
        IS("(at-start?)", "#t");
        /* Failures leave the world alone and say why. */
        IS("(editor-load! ed \"missing.dron\")", "#f");
        IS("(at-start?)", "#t");
        IS("(> (string-length (editor-message ed)) 10)", "#t");
        IS("(begin (world-save (make-world 3 3 '((other . 46))) \"other.dron\") (editor-load! ed \"other.dron\"))",
           "#f");
        IS("(at-start?)", "#t");
        IS("(editor-save! ed \"bad.txt\")", "#f");
        IS("(editor-dirty? ed)", "#t");
        /* A world of another size loads and shows. */
        IS("(begin (world-save (make-world 200 300 '((ground . 46) (height . 48) (roof . 32))) \"big.dron\")"
           " (editor-load! ed \"big.dron\"))",
           "#t");
        frame(g);
        IS("(begin (editor-undo! ed) (at-start?))", "#t");
        frame(g);
    }
}

static void test_open_and_close(void) {
    SCOPED_TALL_GAME(g) {
        click(g, map(g, 1.5f, 1.5f));
        press(g, "Close");
        IS("(editor-open? ed)", "#f");
        SUMMA_TEST_ASSERT(!drawn(g, "Close"));
        click(g, map(g, 3.5f, 1.5f));
        IS("(cell 'ground 3 1)", "\".\"");
        IS("(begin (km/mouse-capture! #t) (editor-open! ed) (km/mouse-captured?))", "#f");
        frame(g);
        SUMMA_TEST_ASSERT(drawn(g, "WORLD EDITOR *"));
        IS("(cell 'ground 1 1)", "\"#\"");
        IS("(begin (editor-close! ed) (km/mouse-captured?))", "#t");
        DO("(editor-open! ed)");
        check_undo(g, "1");
        /* Closing in the middle of a stroke keeps the stroke as one step. */
        mouse(g, map(g, 5.5f, 5.5f), KM_MOUSE_LEFT, true);
        DO("(editor-close! ed)");
        IS("(undo-all!)", "2");
        IS("(at-start?)", "#t");
    }
}

static void test_ignores_the_games_style(void) {
    SCOPED_GAME(g) {
        IS("(km/ui-set-theme! '((preset . \"amber\") (font-scale . 3.0)))", "#t");
        frame(g);
        SUMMA_TEST_ASSERT(find_text(g, "Undo", 0.0f)->as.text.scale == 1.5f);
        IS("(cdr (assq 'font-scale (km/ui-get-theme)))", "3.0");
    }
}

static void test_example_cartridge(void) {
    SUMMA_TEST_SCOPED_VALUE(GamePtr, g, game_new("(define nothing 0)", 800, 600), game_free) {
        char err[256] = {0};
        SUMMA_TEST_ASSERT(km_cartridge_load_file(g->cart, "komodo/cartridges/editor/main.scm", err, sizeof(err)));
        SUMMA_TEST_ASSERT_EQ_STR("", err);
        frame(g);
        SUMMA_TEST_ASSERT(drawn(g, "Press E to edit the world"));
        tap(g, 'e');
        IS("(list (editor-open? ed) (editor-view ed))", "(#t map)");
        frame(g);
        SUMMA_TEST_ASSERT(sprite_rect(g).w > 0.0f);
        tap(g, KM_KEY_TAB);
        IS("(editor-view ed)", "fly");
        /* The conversions agree: the ground under a pixel is drawn at that pixel. */
        IS("(let* ((c (editor-camera ed)) (p (screen->world c 420 330)) (s (apply world->screen c p)))"
           " (and (< (abs (- (car s) 420)) 8) (< (abs (- (cadr s) 330)) 8)))",
           "#t");
        DO("(define before (world->string world))");
        tap(g, '2');
        click(g, (KmVec2){420.0f, 330.0f});
        IS("(string=? before (world->string world))", "#f");
        IS("(begin (editor-undo! ed) (string=? before (world->string world)))", "#t");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("komodo_editor", argc, argv);
    SUMMA_TEST_RUN(test_world_text);
    SUMMA_TEST_RUN(test_world_api);
    SUMMA_TEST_RUN(test_world_errors);
    SUMMA_TEST_RUN(test_paint_and_erase);
    SUMMA_TEST_RUN(test_brush_size_and_edges);
    SUMMA_TEST_RUN(test_fill_rectangle);
    SUMMA_TEST_RUN(test_raise_and_lower);
    SUMMA_TEST_RUN(test_layers_and_tiles);
    SUMMA_TEST_RUN(test_place_and_delete);
    SUMMA_TEST_RUN(test_select_and_move);
    SUMMA_TEST_RUN(test_rotate_and_duplicate);
    SUMMA_TEST_RUN(test_inspector);
    SUMMA_TEST_RUN(test_inspector_undescribed_property);
    SUMMA_TEST_RUN(test_map_view);
    SUMMA_TEST_RUN(test_fly_view);
    SUMMA_TEST_RUN(test_files);
    SUMMA_TEST_RUN(test_open_and_close);
    SUMMA_TEST_RUN(test_ignores_the_games_style);
    SUMMA_TEST_RUN(test_example_cartridge);
    return summa_test_end();
}
