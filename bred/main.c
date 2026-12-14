#include <SDL3/SDL.h>
#include <bred/bred_editor.h>
#include <komodo/km_engine.h>
#include <komodo/km_sdl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(void) {
    printf("Usage: bred [options]\n");
    printf("  --headless       Run without opening an SDL3 window\n");
    printf("  --file PATH      Open file into initial buffer\n");
    printf("  --eval EXPR      Evaluate Scheme expression at startup\n");
    printf("  --font PATH      Optional TrueType (.ttf) font file\n");
    printf("  --font-size F    TrueType font height in px (default: 16)\n");
    printf("  --split-v        Start in horizontal side-by-side split (C-x 3)\n");
    printf("  --split-h        Start in vertical stacked split (C-x 2)\n");
    printf("  --width W        Window/framebuffer width (default: 900)\n");
    printf("  --height H       Window/framebuffer height (default: 600)\n");
    printf("  --frames N       Frames to run (headless default: 1)\n");
    printf("  --capture FILE   Write final rasterized frame to PNG\n");
}

int main(int argc, char** argv) {
    bool        headless     = false;
    bool        split_side   = false;
    bool        split_stack  = false;
    uint32_t    width        = 900;
    uint32_t    height       = 600;
    int64_t     frames       = -1;
    const char* file_path    = nullptr;
    const char* eval_expr    = nullptr;
    const char* capture_path = nullptr;
    const char* font_path    = nullptr;
    float       font_size    = 16.0f;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--headless") == 0) {
            headless = true;
        } else if (strcmp(argv[i], "--split-v") == 0) {
            split_side = true;
        } else if (strcmp(argv[i], "--split-h") == 0) {
            split_stack = true;
        } else if (strcmp(argv[i], "--file") == 0 && i + 1 < argc) {
            file_path = argv[++i];
        } else if (strcmp(argv[i], "--eval") == 0 && i + 1 < argc) {
            eval_expr = argv[++i];
        } else if (strcmp(argv[i], "--font") == 0 && i + 1 < argc) {
            font_path = argv[++i];
        } else if (strcmp(argv[i], "--font-size") == 0 && i + 1 < argc) {
            font_size = strtof(argv[++i], nullptr);
        } else if (strcmp(argv[i], "--capture") == 0 && i + 1 < argc) {
            capture_path = argv[++i];
        } else if (strcmp(argv[i], "--width") == 0 && i + 1 < argc) {
            width = (uint32_t)strtoul(argv[++i], nullptr, 10);
        } else if (strcmp(argv[i], "--height") == 0 && i + 1 < argc) {
            height = (uint32_t)strtoul(argv[++i], nullptr, 10);
        } else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            frames = strtoll(argv[++i], nullptr, 10);
        } else if (strcmp(argv[i], "--help") == 0) {
            print_usage();
            return 0;
        } else {
            fprintf(stderr, "Unknown option: %s\n", argv[i]);
            return 1;
        }
    }

    KmEngine engine = {0};
    if (!km_engine_init(&engine, width, height, 1)) {
        fprintf(stderr, "Failed to initialize Komodo engine\n");
        return 1;
    }

    BredEditor ed = {0};
    if (!bred_editor_init(&ed, &engine)) {
        km_engine_free(&engine);
        fprintf(stderr, "Failed to initialize Bred editor\n");
        return 1;
    }

    if (font_path && !bred_editor_load_font(&ed, &engine, font_path, font_size)) {
        fprintf(stderr, "Warning: failed to load TTF font: %s\n", font_path);
    }
    if (file_path)
        bred_editor_open_file(&ed, file_path);
    if (split_side)
        bred_editor_exec_command(&ed, "split-right");
    if (split_stack)
        bred_editor_exec_command(&ed, "split-below");
    if (eval_expr) {
        char out[256] = {0};
        bred_editor_eval_cstr(&ed, eval_expr, out, sizeof(out));
    }

    int exit_code = 0;
    if (headless) {
        if (frames <= 0)
            frames = 1;
        for (int64_t f = 0; f < frames; ++f) {
            km_engine_begin_step(&engine, 1.0f / 60.0f);
            bred_editor_update(&ed, &engine.input);
            bred_editor_render(&ed, &engine);
            km_engine_end_step(&engine, (f + 1 == frames) && (capture_path != nullptr));
        }
        if (capture_path && !km_png_write_file(&engine.fb, capture_path)) {
            fprintf(stderr, "Failed to write PNG: %s\n", capture_path);
            exit_code = 1;
        }
    } else {
        char      err[256] = {0};
        KmWindow* win      = km_window_open("bred", width, height, err, sizeof(err));
        if (!win) {
            fprintf(stderr, "Failed to open SDL3 window: %s\n", err);
            exit_code = 1;
        } else {
            int64_t f = 0;
            while (!engine.quit_requested && !ed.quit_requested && (frames < 0 || f < frames)) {
                km_window_poll(win, &engine);
                if (engine.quit_requested)
                    break;
                km_engine_begin_step(&engine, 1.0f / 60.0f);
                bred_editor_update(&ed, &engine.input);
                bred_editor_render(&ed, &engine);
                km_engine_end_step(&engine, false);
                if (!km_window_present(win, &engine, err, sizeof(err))) {
                    fprintf(stderr, "Present error: %s\n", err);
                    exit_code = 1;
                    break;
                }
                SDL_Delay(16);
                f++;
            }
            if (capture_path)
                km_engine_snapshot_png(&engine, capture_path);
            km_window_close(win);
        }
    }

    bred_editor_free(&ed);
    km_engine_free(&engine);
    return exit_code;
}
