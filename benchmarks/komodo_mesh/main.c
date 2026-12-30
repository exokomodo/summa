/*
 * Frame rate of a cartridge drawing 3D meshes: 3,000 copies and 204,000 triangles, at 1280x720.
 *
 * Each case prints the average and slowest frame. "window" cases run a whole frame, from km-draw to handing it to the
 * GPU, with vsync off; the GPU holds the loop back once it falls behind, so its time counts too. Some desktops still
 * cap a window at the refresh rate of the display.
 */
#include <komodo/km_cartridge.h>
#include <komodo/km_engine.h>
#include <komodo/km_sdl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum {
    WIDTH  = 1280,
    HEIGHT = 720,
    WARMUP = 30, /* window frames left out: uploads, shader compilation */
};

/* The mesh is a column with 17 sides: 34 triangles around and 17 on each end. */
static const char* const SCENE =
    "(define sides 17)\n"
    "(define (flat-map f n) (let loop ((i (- n 1)) (acc '())) (if (< i 0) acc (loop (- i 1) (append (f i) acc)))))\n"
    "(define (turn i) (/ (* 2 3.14159265 i) sides))\n"
    "(define (ring y) (flat-map (lambda (i) (list (cos (turn i)) y (sin (turn i)))) sides))\n"
    "(define (next i) (modulo (+ i 1) sides))\n"
    "(define column\n"
    "  (let ((points (append (ring 0) (ring 1) '(0 0 0 0 1 0))) (top sides) (hub (* 2 sides)))\n"
    "    (km/create-mesh points points (map (lambda (p) 255) points)\n"
    "      (flat-map (lambda (i) (list i (next i) (+ top i) (next i) (+ top (next i)) (+ top i)\n"
    "                                  hub i (next i) (+ hub 1) (+ top i) (+ top (next i)))) sides))))\n"
    "(define transforms\n"
    "  (flat-map (lambda (i) (list (list (* 6 (- (modulo i 60) 30)) 0 (* -6 (quotient i 60)) 0 0 0\n"
    "                                    2 (+ 4 (modulo (* i 7) 23)) 2)))\n"
    "            3000))\n"
    "(define copies (map (lambda (t) (append t (list (+ 90 (* 6 (list-ref t 7))) 170 150 255))) transforms))\n"
    "(define one-call #t)\n"
    "(define angle 0.0)\n"
    "(define (km-draw)\n"
    "  (set! angle (+ angle 0.002))\n"
    "  (km/clear 170 190 210) (km/camera! (* 60 (sin angle)) 45 40 0 -0.4 -1 1.0) (km/haze! 50 500 170 190 210)\n"
    "  (if one-call\n"
    "      (km/draw-meshes column copies)\n"
    "      (for-each (lambda (t) (km/draw-mesh column t 200 170 150)) transforms))\n"
    "  (km/text \"HUD\" 10 10 2 255 255 255))\n";

static double now_ms(void) {
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

static bool run_case(const char* name, KmCartridge* cart, KmWindow* win, bool rasterize, int frames, int warmup) {
    KmEngine* eng      = km_cartridge_engine(cart);
    char      err[256] = {0};
    double    total    = 0.0;
    double    slowest  = 0.0;
    for (int f = -warmup; f < frames; ++f) {
        const double start = now_ms();
        if (win)
            km_window_poll(win, eng);
        if (!km_cartridge_step(cart, 1.0f / 60.0f, rasterize, err, sizeof(err)) ||
            (win && !km_window_present(win, eng, err, sizeof(err)))) {
            fprintf(stderr, "%s: %s\n", name, err);
            return false;
        }
        const double ms = now_ms() - start;
        if (f >= 0) {
            total += ms;
            slowest = ms > slowest ? ms : slowest;
        }
    }
    const double average = total / frames;
    printf("%-30s %8.2f ms/frame %8.2f ms slowest %6.0f fps%s\n",
           name,
           average,
           slowest,
           1000.0 / average,
           win ? (average <= 1000.0 / 60.0 ? "  60 fps: met" : "  60 fps: MISSED") : "");
    return true;
}

static void print_usage(void) {
    printf("Usage: komodo_mesh [--headless] [--frames N]\n"
           "Times a cartridge drawing 3,000 copies of a mesh, 204,000 triangles in all, at %dx%d.\n"
           "  --headless   Only the cases that need no window or GPU\n"
           "  --frames N   Frames to time in each window case (default: 300)\n"
           "For numbers worth quoting:\n"
           "  bazel run --config=release //benchmarks:komodo_mesh\n",
           WIDTH,
           HEIGHT);
}

int main(int argc, char** argv) {
    bool headless = false;
    int  frames   = 300;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--headless") == 0) {
            headless = true;
        } else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc && atoi(argv[i + 1]) > 0) {
            frames = atoi(argv[++i]);
        } else {
            print_usage();
            return strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0 ? 0 : 1;
        }
    }

    KmEngine  engine   = {0};
    KmWindow* win      = nullptr;
    char      err[256] = {0};
    char      out[64]  = {0};
    if (!km_engine_init(&engine, WIDTH, HEIGHT, 1))
        return 1;
    KmCartridge* cart = km_cartridge_create(&engine);
    bool         ok   = cart && km_cartridge_load_cstr(cart, SCENE, err, sizeof(err));
    if (ok && !headless) {
        win = km_window_open("komodo mesh benchmark", WIDTH, HEIGHT, err, sizeof(err));
        ok  = win != nullptr;
        if (!ok)
            fprintf(stderr, "Cannot open a window; run with --headless to skip the cases that need one.\n");
        else if (!km_window_set_vsync(win, false))
            printf("vsync cannot be turned off here: window cases stop at the display's refresh rate\n");
    }

    ok = ok && run_case("cartridge only, one call", cart, nullptr, false, 60, 2);
    ok = ok && (!win || run_case("window, one call", cart, win, false, frames, WARMUP));
    ok = ok && run_case("software renderer, one call", cart, nullptr, true, 5, 1);
    ok = ok && km_cartridge_eval(cart, "(set! one-call #f)", out, sizeof(out), err, sizeof(err));
    ok = ok && run_case("cartridge only, 3000 calls", cart, nullptr, false, 60, 2);
    ok = ok && (!win || run_case("window, 3000 calls", cart, win, false, frames, WARMUP));
    if (!ok && err[0])
        fprintf(stderr, "%s\n", err);

    km_window_close(win);
    km_cartridge_destroy(cart);
    km_engine_free(&engine);
    return ok ? 0 : 1;
}
