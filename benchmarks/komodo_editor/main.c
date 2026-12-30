/* Script time of one frame of (komodo editor) on a 2,560 x 2,560 world with 10,000 entities, in a 1920 x 1080 window.
 * The goal is under 8 ms with --config=release on an M2 Pro. */
#include <komodo/km_cartridge.h>
#include <komodo/km_engine.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum {
    FRAMES = 120
};

static const char* const SRC =
    "(import (scheme base) (komodo world) (komodo editor))\n"
    "(define w (make-world 2560 2560 '((ground . #\\.) (height . #\\0))))\n"
    "(do ((i 0 (+ i 1))) ((= i 10000))\n"
    "  (world-put-entity! w (make-entity (+ i 1) (if (odd? i) 'goblin 'chest)\n"
    "    (+ 12.5 (* 25 (modulo i 100))) (+ 12.5 (* 25 (quotient i 100))) 0.0 90.0\n"
    "    (list (cons 'hp i) (cons 'name \"Bob\") (cons 'mood 'calm)))))\n"
    "(define ed (make-editor w '((layers (ground tiles (#\\. \"Grass\" 90 150 80) (#\\# \"Wall\" 120 120 120))\n"
    "                                    (height heights #\\0 #\\9))\n"
    "                            (kinds (goblin \"Goblin\" (200 60 60) (hp number 1) (name text \"\")\n"
    "                                           (mood choice calm angry))\n"
    "                                   (chest \"Chest\" (220 180 60) (hp number 1))))))\n"
    "(define (km-draw) (editor-draw! ed))\n"
    "(editor-open! ed)\n";

typedef struct {
    KmEngine     eng;
    KmCartridge* cart;
    double       ms[FRAMES];
} Bench;

static double now_ms(void) {
    struct timespec t = {0};
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

static double frame(Bench* b) {
    char         err[256] = {0};
    const double start    = now_ms();
    if (!km_cartridge_step(b->cart, 1.0f / 60.0f, false, err, sizeof(err))) {
        fprintf(stderr, "%s\n", err);
        exit(1);
    }
    return now_ms() - start;
}

static int compare(const void* a, const void* b) {
    const double x = *(const double*)a;
    const double y = *(const double*)b;
    return (x > y) - (x < y);
}

static void report(Bench* b, const char* name) {
    qsort(b->ms, FRAMES, sizeof(b->ms[0]), compare);
    printf("%-34s median %6.2f ms   worst %6.2f ms\n", name, b->ms[FRAMES / 2], b->ms[FRAMES - 1]);
}

static void tap(Bench* b, int key) {
    km_engine_inject_key(&b->eng, key, true);
    frame(b);
    km_engine_inject_key(&b->eng, key, false);
    frame(b);
}

static void zoom(Bench* b, float steps) {
    b->eng.input.scroll_y = steps;
    frame(b);
}

/* Holds a button and zigzags over the map. The first and last frames begin and end the stroke. */
static void hold(Bench* b, const char* name, int button) {
    km_engine_inject_mouse(&b->eng, 500.0f, 100.0f, -1, false);
    frame(b);
    for (int i = 0; i < FRAMES; ++i) {
        const float x = 500.0f + (float)(i * 97 % 900);
        const float y = 100.0f + (float)(i * 61 % 800);
        km_engine_inject_mouse(&b->eng, x, y, button, i + 1 < FRAMES);
        b->ms[i] = frame(b);
    }
    report(b, name);
}

int main(int argc, char** argv) {
    if (argc > 1) {
        printf("Usage: komodo_editor\nPrints the script time of a frame of the world editor for each case.\n");
        return strcmp(argv[1], "--help") != 0 && strcmp(argv[1], "-h") != 0;
    }
    Bench* const b        = calloc(1, sizeof(*b));
    char         err[256] = {0};
    if (!b || !km_engine_init(&b->eng, 1920, 1080, 1))
        return 1;
    b->cart = km_cartridge_create(&b->eng);
    if (!km_cartridge_load_cstr(b->cart, SRC, err, sizeof(err))) {
        fprintf(stderr, "%s\n", err);
        return 1;
    }
    printf("%-34s %.2f ms\n", "first frame", frame(b));
    for (int i = 0; i < FRAMES; ++i)
        b->ms[i] = frame(b);
    report(b, "whole world, still");
    hold(b, "whole world, small brush", KM_MOUSE_LEFT);
    for (int i = 0; i < 64; ++i)
        tap(b, ']');
    hold(b, "whole world, largest brush", KM_MOUSE_LEFT);
    tap(b, '4');
    hold(b, "whole world, raise, largest brush", KM_MOUSE_LEFT);
    tap(b, '3');
    hold(b, "whole world, fill rectangle", KM_MOUSE_LEFT);
    tap(b, '6');
    km_engine_inject_mouse(&b->eng, 960.0f, 520.0f, -1, false);
    zoom(b, 5.0f);
    hold(b, "about one pixel a cell, pan", KM_MOUSE_RIGHT);
    tap(b, '1');
    hold(b, "about one pixel a cell, paint", KM_MOUSE_LEFT);
    zoom(b, 11.0f);
    hold(b, "about 12 pixels a cell, pan", KM_MOUSE_RIGHT);
    hold(b, "about 12 pixels a cell, paint", KM_MOUSE_LEFT);
    tap(b, 'f');
    tap(b, '6');
    hold(b, "whole world, select and move", KM_MOUSE_LEFT);
    for (int i = 0; i < FRAMES; ++i) {
        b->eng.input.mods = i < FRAMES / 2 ? KM_MOD_CTRL : KM_MOD_CTRL | KM_MOD_SHIFT;
        km_engine_inject_key(&b->eng, 'z', false);
        frame(b);
        km_engine_inject_key(&b->eng, 'z', true);
        b->ms[i] = frame(b);
    }
    report(b, "undo and redo");
    km_cartridge_destroy(b->cart);
    km_engine_free(&b->eng);
    free(b);
    return 0;
}
