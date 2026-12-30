#include <SDL3/SDL.h>
#include <komodo/km_cartridge.h>
#include <komodo/km_dron.h>
#include <komodo/km_engine.h>
#include <komodo/km_mcp.h>
#include <komodo/km_sdl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char* KM_BUILTIN_PAINT_SCM =
    "(define spv-words 0)\n"
    "(define strokes '())\n"
    "(define brush-size 10.0)\n"
    "(define mirror-mode #t)\n"
    "(define stroke-active #f)\n"
    "(define prev-x 0.0)\n"
    "(define prev-y 0.0)\n"
    "(define shader-src \"(shader :fragment (inputs (0 :vec4 v-color)) (outputs (0 :vec4 frag-color)) (body (set! "
    "frag-color v-color)))\")\n"
    "(define (seed-constellation!)\n"
    "  (define cx (+ 186.0 (* 0.5 (- (km/width) 194.0))))\n"
    "  (define cy (* 0.5 (km/height)))\n"
    "  (define (loop i has-p lx ly)\n"
    "    (when (< i 30)\n"
    "      (let* ((t (* i 0.3)) (rad (+ 20.0 (* i 4.0))) (px (+ cx (* rad (cos t)))) (py (+ cy (* rad (sin t)))))\n"
    "        (when has-p (set! strokes (cons (list 'seg lx ly px py 2.5 92 184 255) strokes)))\n"
    "        (set! strokes (cons (list 'dab px py (+ 4.0 (* 0.2 i)) 92 184 255) strokes))\n"
    "        (loop (+ i 1) #t px py))))\n"
    "  (loop 0 #f 0.0 0.0))\n"
    "(define (km-init) (set! spv-words (km/compile-spirv shader-src)) (seed-constellation!))\n"
    "(define (km-update dt)\n"
    "  (define mx (km/mouse-x))\n"
    "  (define my (km/mouse-y))\n"
    "  (if (and (km/mouse-down? 0) (not (km/ui-pointer-over?)) (> mx 186.0))\n"
    "      (if (not stroke-active)\n"
    "          (begin\n"
    "            (set! strokes (cons (list 'dab mx my brush-size 255 107 107) strokes))\n"
    "            (set! stroke-active #t)\n"
    "            (set! prev-x mx)\n"
    "            (set! prev-y my))\n"
    "          (let ((dx (- mx prev-x)) (dy (- my prev-y)))\n"
    "            (when (> (+ (* dx dx) (* dy dy)) 0.25)\n"
    "              (set! strokes (cons (list 'seg prev-x prev-y mx my (* 2.0 brush-size) 255 107 107) strokes))\n"
    "              (set! prev-x mx)\n"
    "              (set! prev-y my))))\n"
    "      (set! stroke-active #f))\n"
    "  (km/set-state! \"strokes\" (length strokes)))\n"
    "(define (draw-strokes xs)\n"
    "  (when (pair? xs)\n"
    "    (let ((d (car xs)))\n"
    "      (if (equal? (list-ref d 0) 'seg)\n"
    "          (let ((x0 (list-ref d 1)) (y0 (list-ref d 2)) (x1 (list-ref d 3)) (y1 (list-ref d 4)) (th (list-ref d "
    "5)))\n"
    "            (km/line x0 y0 x1 y1 th (list-ref d 6) (list-ref d 7) (list-ref d 8) 240)\n"
    "            (km/circle x0 y0 (* 0.5 th) (list-ref d 6) (list-ref d 7) (list-ref d 8) 240)\n"
    "            (km/circle x1 y1 (* 0.5 th) (list-ref d 6) (list-ref d 7) (list-ref d 8) 240))\n"
    "          (km/circle (list-ref d 1) (list-ref d 2) (list-ref d 3) (list-ref d 4) (list-ref d 5) (list-ref d 6) "
    "240))\n"
    "      (draw-strokes (cdr xs)))))\n"
    "(define (km-draw)\n"
    "  (km/clear 15 18 25 255)\n"
    "  (km/rect 186.0 8.0 (- (km/width) 194.0) (- (km/height) 16.0) 22 26 36 255)\n"
    "  (draw-strokes strokes)\n"
    "  (when (km/ui-begin-panel \"KOMODO PAINT\" 8.0 8.0 170.0 (- (km/height) 16.0))\n"
    "    (km/ui-row 24.0 1)\n"
    "    (set! brush-size (km/ui-slider \"brush\" \"Size\" brush-size 3.0 28.0))\n"
    "    (set! mirror-mode (km/ui-checkbox \"mirror\" \"Mirror-X\" mirror-mode))\n"
    "    (when (km/ui-button \"clear\" \"Clear\") (set! strokes '()))\n"
    "    (km/ui-label (string-append \"Strokes: \" (number->string (length strokes))))\n"
    "    (km/ui-end-panel))\n"
    "  (km/text \"Komodo Paint Showcase\" 196.0 16.0 2.0 210 225 245 255))\n";

static void print_usage(void) {
    printf("Usage:\n");
    printf("  komodo run <cartridge.scm> [options]\n");
    printf("  komodo paint [options]\n");
    printf("  komodo mcp [--cartridge <file.scm>] [--seed N] [--width W] [--height H]\n");
    printf("  komodo dron <in> [out]   Convert DRON between text (.dron) and binary (.dronb)\n");
    printf("Options:\n");
    printf("  --headless       Run without opening an SDL3 window\n");
    printf("  --seed N         Deterministic RNG seed (default: 1)\n");
    printf("  --frames N       Number of frames to step (headless default: 1)\n");
    printf("  --width W        Viewport width (default: 800)\n");
    printf("  --height H       Viewport height (default: 600)\n");
    printf("  --dt F           Fixed timestep in seconds (default: 0.016667)\n");
    printf("  --capture FILE   Write final rasterized frame to PNG\n");
    printf("  --dump-dron      Print DRON state snapshot to stdout\n");
    printf("  --record FILE    Record frame inputs to DRON file\n");
    printf("  --replay FILE    Replay frame inputs from DRON file\n");
    printf("  --eval EXPR      Run EXPR at the ~ console once the cartridge has loaded (repeatable; run and paint)\n");
    printf("  --lib-path DIR   Add an R7RS .sld library search directory (repeatable)\n");
}

static bool load_paint_cartridge(KmCartridge* cart, char* err, size_t err_cap) {
    const char* candidates[] = {
        "komodo/cartridges/paint/main.scm",
        "cartridges/paint/main.scm",
    };
    for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); ++i) {
        FILE* f = fopen(candidates[i], "rb");
        if (f) {
            fclose(f);
            return km_cartridge_load_file(cart, candidates[i], err, err_cap);
        }
    }
    return km_cartridge_load_cstr(cart, KM_BUILTIN_PAINT_SCM, err, err_cap);
}

int main(int argc, char** argv) {
    if (argc < 2) {
        print_usage();
        return 1;
    }

    const char* cmd = argv[1];
    if (strcmp(cmd, "dron") == 0) {
        return km_dron_command(argc - 2, (const char* const*)(argv + 2), stdout, stderr);
    }
    bool is_paint = (strcmp(cmd, "paint") == 0);
    bool is_run   = (strcmp(cmd, "run") == 0);
    bool is_mcp   = (strcmp(cmd, "mcp") == 0);
    if (!is_paint && !is_run && !is_mcp) {
        print_usage();
        return 1;
    }

    const char* cart_path = nullptr;
    int         arg_start = 2;
    if (is_run) {
        if (argc < 3) {
            print_usage();
            return 1;
        }
        cart_path = argv[2];
        arg_start = 3;
    }

    bool        headless       = false;
    bool        dump_dron      = false;
    uint64_t    seed           = 1;
    int64_t     frames         = -1;
    uint32_t    width          = 800;
    uint32_t    height         = 600;
    float       dt             = 1.0f / 60.0f;
    const char* capture_path   = nullptr;
    const char* record_path    = nullptr;
    const char* replay_path    = nullptr;
    const char* lib_paths[16]  = {};
    size_t      lib_path_count = 0;
    char**      evals          = argv; /* reuses the front of argv, which has been read by then */
    size_t      eval_count     = 0;

    for (int i = arg_start; i < argc; ++i) {
        if (strcmp(argv[i], "--headless") == 0) {
            headless = true;
        } else if (strcmp(argv[i], "--dump-dron") == 0) {
            dump_dron = true;
        } else if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc) {
            seed = strtoull(argv[++i], nullptr, 10);
        } else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            frames = strtoll(argv[++i], nullptr, 10);
        } else if (strcmp(argv[i], "--width") == 0 && i + 1 < argc) {
            width = (uint32_t)strtoul(argv[++i], nullptr, 10);
        } else if (strcmp(argv[i], "--height") == 0 && i + 1 < argc) {
            height = (uint32_t)strtoul(argv[++i], nullptr, 10);
        } else if (strcmp(argv[i], "--dt") == 0 && i + 1 < argc) {
            dt = strtof(argv[++i], nullptr);
        } else if (strcmp(argv[i], "--capture") == 0 && i + 1 < argc) {
            capture_path = argv[++i];
        } else if (strcmp(argv[i], "--record") == 0 && i + 1 < argc) {
            record_path = argv[++i];
        } else if (strcmp(argv[i], "--replay") == 0 && i + 1 < argc) {
            replay_path = argv[++i];
        } else if (strcmp(argv[i], "--cartridge") == 0 && i + 1 < argc) {
            cart_path = argv[++i];
        } else if (strcmp(argv[i], "--eval") == 0 && i + 1 < argc) {
            evals[eval_count++] = argv[++i];
        } else if (strcmp(argv[i], "--eval") == 0) {
            fprintf(stderr, "--eval needs an expression, such as --eval \"(help)\"\n");
            return 1;
        } else if (strcmp(argv[i], "--lib-path") == 0 && i + 1 < argc) {
            if (lib_path_count < sizeof(lib_paths) / sizeof(lib_paths[0])) {
                lib_paths[lib_path_count++] = argv[++i];
            } else {
                ++i;
            }
        } else {
            fprintf(stderr, "Unknown option: %s\n", argv[i]);
            return 1;
        }
    }

    if (is_mcp && eval_count > 0) {
        fprintf(stderr, "--eval works with komodo run and komodo paint, not komodo mcp\n");
        return 1;
    }

    KmReplayLog replay_log = {0};
    bool        has_replay = false;
    if (replay_path) {
        if (!km_replay_load_dron(&replay_log, replay_path)) {
            fprintf(stderr, "Failed to load replay: %s\n", replay_path);
            return 1;
        }
        has_replay = true;
        seed       = replay_log.seed;
        if (frames <= 0)
            frames = (int64_t)replay_log.count;
    }
    KmReplayLog rec_log = {0};
    if (record_path)
        km_replay_init(&rec_log, seed);

    KmEngine engine = {0};
    if (!km_engine_init(&engine, width, height, seed)) {
        fprintf(stderr, "Failed to initialize Komodo engine\n");
        return 1;
    }
    KmCartridge* cart = km_cartridge_create(&engine);
    if (!cart) {
        km_engine_free(&engine);
        return 1;
    }
    for (size_t i = 0; i < lib_path_count; ++i) {
        km_cartridge_add_library_path(cart, lib_paths[i]);
    }

    if (!is_mcp)
        km_cartridge_enable_console(cart);

    char err[256] = {0};
    if (is_paint) {
        if (!load_paint_cartridge(cart, err, sizeof(err))) {
            fprintf(stderr, "Failed to load paint cartridge: %s\n", err);
            km_cartridge_destroy(cart);
            km_engine_free(&engine);
            return 1;
        }
    } else if (cart_path) {
        if (!km_cartridge_load_file(cart, cart_path, err, sizeof(err))) {
            fprintf(stderr, "Failed to load %s: %s\n", cart_path, err);
            km_cartridge_destroy(cart);
            km_engine_free(&engine);
            return 1;
        }
    }

    if (is_mcp) {
        KmMcpServer srv = {0};
        km_mcp_init(&srv, &engine, cart);
        int rc = km_mcp_run_stdio(&srv);
        km_cartridge_destroy(cart);
        km_engine_free(&engine);
        return rc;
    }

    /* A cartridge's (exit n) ends the run once the current hook returns; n becomes the process status. */
    int  exit_code   = 0;
    int  cart_code   = 0;
    bool cart_exited = km_cartridge_exit_requested(cart, &cart_code);
    for (size_t i = 0; i < eval_count && !cart_exited; ++i) {
        if (!km_cartridge_console_eval(cart, evals[i], err, sizeof(err))) {
            fprintf(stderr, "--eval %s: %s\n", evals[i], err);
            km_replay_free(&rec_log);
            km_replay_free(&replay_log);
            km_cartridge_destroy(cart);
            km_engine_free(&engine);
            return 1;
        }
        cart_exited = km_cartridge_exit_requested(cart, &cart_code);
    }
    if (headless) {
        if (frames <= 0)
            frames = 1;
        for (int64_t f = 0; f < frames && !cart_exited; ++f) {
            if (has_replay && (size_t)f < replay_log.count) {
                km_replay_apply_frame(&replay_log, (size_t)f, &engine);
            }
            if (record_path) {
                km_replay_record_frame(&rec_log, &engine.input);
            }
            bool rasterize = (f + 1 == frames) && (capture_path != nullptr);
            if (!km_cartridge_step(cart, dt, rasterize, err, sizeof(err))) {
                fprintf(stderr, "Cartridge error on frame %lld: %s\n", (long long)f, err);
                exit_code = 1;
                break;
            }
            cart_exited = km_cartridge_exit_requested(cart, &cart_code);
        }
        if (exit_code == 0 && capture_path) {
            if (!km_png_write_file(&engine.fb, capture_path)) {
                fprintf(stderr, "Failed to write PNG: %s\n", capture_path);
                exit_code = 1;
            }
        }
        if (exit_code == 0 && dump_dron) {
            char* snap = km_engine_snapshot_dron(&engine, true, nullptr);
            if (snap) {
                printf("%s\n", snap);
                free(snap);
            }
        }
    } else {
        KmWindow* win = km_window_open(is_paint ? "komodo paint" : "komodo", width, height, err, sizeof(err));
        if (!win) {
            fprintf(stderr, "Failed to open SDL3 GPU window: %s\n", err);
            exit_code = 1;
        } else {
            const char* c_vs = nullptr;
            const char* c_fs = nullptr;
            if (km_cartridge_has_custom_shader(cart, &c_vs, &c_fs)) {
                km_window_set_shaders(win, c_vs, c_fs, err, sizeof(err));
            }
            int64_t f = 0;
            while (!cart_exited && !engine.quit_requested && (frames < 0 || f < frames)) {
                km_window_poll(win, &engine);
                if (engine.quit_requested)
                    break;
                if (has_replay && (size_t)f < replay_log.count) {
                    km_replay_apply_frame(&replay_log, (size_t)f, &engine);
                }
                if (record_path) {
                    km_replay_record_frame(&rec_log, &engine.input);
                }
                if (!km_cartridge_step(cart, dt, false, err, sizeof(err))) {
                    fprintf(stderr, "Cartridge error: %s\n", err);
                    exit_code = 1;
                    break;
                }
                cart_exited = km_cartridge_exit_requested(cart, &cart_code);
                if (!km_window_present(win, &engine, err, sizeof(err))) {
                    fprintf(stderr, "Present error: %s\n", err);
                    exit_code = 1;
                    break;
                }
                SDL_Delay(16);
                f++;
            }
            if (exit_code == 0 && capture_path) {
                km_engine_snapshot_png(&engine, capture_path);
            }
            if (exit_code == 0 && dump_dron) {
                char* snap = km_engine_snapshot_dron(&engine, true, nullptr);
                if (snap) {
                    printf("%s\n", snap);
                    free(snap);
                }
            }
            km_window_close(win);
        }
    }

    if (record_path && exit_code == 0) {
        if (!km_replay_save_dron(&rec_log, record_path)) {
            fprintf(stderr, "Failed to write replay: %s\n", record_path);
            exit_code = 1;
        }
    }
    km_replay_free(&rec_log);
    km_replay_free(&replay_log);
    km_cartridge_destroy(cart);
    km_engine_free(&engine);
    return exit_code != 0 ? exit_code : cart_code;
}
