#include <SDL3/SDL.h>
#include <bred/bred_editor.h>
#include <bred/bred_kernel.h>
#include <komodo/km_engine.h>
#include <komodo/km_mcp.h>
#include <komodo/km_sdl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static void print_usage(void) {
    printf("Usage: bred [options] [file-or-directory ...]\n");
    printf("  -h, --help       Show this help message and exit\n");
    printf("  -q, --no-init    Skip user init (~/.config/bred/init.scm or ~/.bred.scm), extensions, and profiles\n");
    printf("  --init PATH      Load PATH as user init Scheme file\n");
    printf("  --lisp-dir DIR   Override runtime bred/lisp/ directory\n");
    printf("  --headless       Run without opening an SDL3 window\n");
    printf("  --file PATH      Open file into initial buffer (or pass positional file args)\n");
    printf("  --eval EXPR      Evaluate Scheme expression at startup\n");
    printf("  --font PATH      Optional TrueType/OpenType (.ttf/.ttc/.otf) font file\n");
    printf("  --font-size F    Font height in px (default: 16)\n");
    printf("  --bitmap-font    Use built-in 5x7 bitmap font instead of default system TTF\n");
    printf("  --split-right    Start split side-by-side (C-x 3; alias: --split-v)\n");
    printf("  --split-below    Start split stacked top/bottom (C-x 2; alias: --split-h)\n");
    printf("  --width W        Window/framebuffer width (default: 900)\n");
    printf("  --height H       Window/framebuffer height (default: 600)\n");
    printf("  --frames N       Frames to run (headless default: 1)\n");
    printf("  --capture FILE   Write final rasterized frame to PNG\n");
    printf("  --mcp            Run Bred JSON-RPC MCP server on stdio\n");
}

static void bred_load_default_system_font(BredEditor* ed, KmEngine* engine, float font_size) {
    const char* env_font = getenv("BRED_FONT");
    if (env_font && env_font[0] && bred_editor_load_font(ed, engine, env_font, font_size)) {
        km_font_attach_default_fallbacks(&engine->fonts, ed->font_id, env_font);
        return;
    }
    char path[1024] = {0};
    if (km_font_find_default_mono_path(path, sizeof(path)) && bred_editor_load_font(ed, engine, path, font_size)) {
        km_font_attach_default_fallbacks(&engine->fonts, ed->font_id, path);
        return;
    }
    KmFontId fid = km_font_load_default_mono(&engine->fonts, &engine->textures, font_size, path, sizeof(path));
    if (fid != 0u) {
        if (ed->font_id != 0u)
            km_font_destroy(&engine->fonts, &engine->textures, ed->font_id);
        ed->font_id        = fid;
        ed->font_size      = font_size;
        ed->base_font_size = font_size;
        ed->font_scale     = 2.0f;
        snprintf(ed->font_path, sizeof(ed->font_path), "%.511s", path);
        bred_editor_ensure_layout(ed);
    }
}

int main(int argc, char** argv) {
    bool            mcp_mode     = false;
    bool            headless     = false;
    bool            bitmap_font  = false;
    bool            split_side   = false;
    bool            split_stack  = false;
    uint32_t        width        = 900;
    uint32_t        height       = 600;
    int64_t         frames       = -1;
    const char*     eval_expr    = nullptr;
    const char*     capture_path = nullptr;
    const char*     font_path    = nullptr;
    float           font_size    = 16.0f;
    BredInitOptions init_opts    = {0};

    const char** files      = argc > 1 ? calloc((size_t)argc, sizeof(const char*)) : nullptr;
    size_t       file_count = 0;
    bool         end_opts   = false;

    for (int i = 1; i < argc; ++i) {
        if (!end_opts && strcmp(argv[i], "--") == 0) {
            end_opts = true;
        } else if (!end_opts && (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0)) {
            free(files);
            print_usage();
            return 0;
        } else if (!end_opts && (strcmp(argv[i], "-q") == 0 || strcmp(argv[i], "--no-init") == 0)) {
            init_opts.no_init = true;
        } else if (!end_opts && strcmp(argv[i], "--init") == 0 && i + 1 < argc) {
            init_opts.init_file = argv[++i];
        } else if (!end_opts && strcmp(argv[i], "--lisp-dir") == 0 && i + 1 < argc) {
            init_opts.lisp_dir = argv[++i];
        } else if (!end_opts && strcmp(argv[i], "--headless") == 0) {
            headless = true;
        } else if (!end_opts && strcmp(argv[i], "--mcp") == 0) {
            mcp_mode = true;
        } else if (!end_opts && (strcmp(argv[i], "--split-right") == 0 || strcmp(argv[i], "--split-v") == 0)) {
            split_side = true;
        } else if (!end_opts && (strcmp(argv[i], "--split-below") == 0 || strcmp(argv[i], "--split-h") == 0)) {
            split_stack = true;
        } else if (!end_opts && strcmp(argv[i], "--file") == 0 && i + 1 < argc) {
            if (files)
                files[file_count++] = argv[++i];
        } else if (!end_opts && strcmp(argv[i], "--eval") == 0 && i + 1 < argc) {
            eval_expr = argv[++i];
        } else if (!end_opts && strcmp(argv[i], "--font") == 0 && i + 1 < argc) {
            font_path = argv[++i];
        } else if (!end_opts && strcmp(argv[i], "--font-size") == 0 && i + 1 < argc) {
            font_size = strtof(argv[++i], nullptr);
        } else if (!end_opts && strcmp(argv[i], "--bitmap-font") == 0) {
            bitmap_font = true;
        } else if (!end_opts && strcmp(argv[i], "--capture") == 0 && i + 1 < argc) {
            capture_path = argv[++i];
        } else if (!end_opts && strcmp(argv[i], "--width") == 0 && i + 1 < argc) {
            width = (uint32_t)strtoul(argv[++i], nullptr, 10);
        } else if (!end_opts && strcmp(argv[i], "--height") == 0 && i + 1 < argc) {
            height = (uint32_t)strtoul(argv[++i], nullptr, 10);
        } else if (!end_opts && strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            frames = strtoll(argv[++i], nullptr, 10);
        } else if (!end_opts && argv[i][0] == '-') {
            fprintf(stderr, "Unknown option: %s\n", argv[i]);
            free(files);
            return 1;
        } else {
            if (files)
                files[file_count++] = argv[i];
        }
    }

    KmEngine engine = {0};
    if (!km_engine_init(&engine, width, height, 1)) {
        free(files);
        fprintf(stderr, "Failed to initialize Komodo engine\n");
        return 1;
    }

    if (mcp_mode) {
        free(files);
        void* bst = bred_kernel_vtable()->create(&engine, nullptr);
        if (!bst) {
            km_engine_free(&engine);
            return 1;
        }
        KmMcpServer mcp = {0};
        km_mcp_init(&mcp, nullptr, nullptr); /* no engine: that would add the komodo_* tools */
        km_mcp_set_server_name(&mcp, "bred");
        km_mcp_set_instructions(
            &mcp,
            "1. Read bred/extension_guide to learn how Bred is extended in Scheme.\n"
            "2. Find what already exists with bred/list_commands and bred/list_extensions.\n"
            "3. Save code with bred/write_extension, load it with bred/reload_extension, fix any error it reports, "
            "then try it with bred/run_command.");
        bred_kernel_register_mcp(&mcp, bst, "bred");
        int rc = km_mcp_run_stdio(&mcp);
        bred_kernel_vtable()->destroy(bst);
        km_engine_free(&engine);
        return rc;
    }

    BredEditor ed = {0};
    if (!bred_editor_init_with_options(&ed, &engine, &init_opts)) {
        free(files);
        km_engine_free(&engine);
        fprintf(stderr, "Failed to initialize Bred editor\n");
        return 1;
    }

    /* A directory argument names the workspace whose profile to restore; files open on top of the restored layout. */
    const char* profile_dir = nullptr;
    struct stat st;
    for (size_t i = 0; i < file_count && !profile_dir; ++i) {
        if (stat(files[i], &st) == 0 && S_ISDIR(st.st_mode))
            profile_dir = files[i];
    }
    const bool profile_loaded = bred_editor_load_startup_profile(&ed, profile_dir);

    size_t first_idx = BRED_INVALID_IDX;
    for (size_t i = 0; i < file_count; ++i) {
        if (profile_loaded && files[i] == profile_dir)
            continue;
        size_t opened = bred_editor_open_file(&ed, files[i]);
        if (first_idx == BRED_INVALID_IDX)
            first_idx = opened;
    }
    if (file_count > 1u && first_idx != BRED_INVALID_IDX) {
        bred_editor_switch_to_buffer_idx(&ed, first_idx);
    }
    free(files);
    if (split_side)
        bred_editor_exec_command(&ed, "split-window-right");
    if (split_stack)
        bred_editor_exec_command(&ed, "split-window-below");
    if (eval_expr) {
        char out[256] = {0};
        bred_editor_eval_cstr(&ed, eval_expr, out, sizeof(out));
    }

    int exit_code = 0;
    if (headless) {
        if (!bitmap_font && font_path) {
            if (bred_editor_load_font(&ed, &engine, font_path, font_size)) {
                km_font_attach_default_fallbacks(&engine.fonts, ed.font_id, font_path);
            } else {
                fprintf(stderr, "Warning: failed to load font: %s\n", font_path);
            }
        }
        if (frames <= 0)
            frames = 1;
        for (int64_t f = 0; f < frames; ++f) {
            km_engine_begin_step(&engine, 1.0f / 60.0f);
            bred_editor_update(&ed, &engine.input);
            bred_editor_render(&ed, &engine);
            km_engine_end_step(&engine, (f + 1 == frames) && (capture_path != nullptr));
            if (ed.processes || ed.timers) /* unpaced frames would all be over before either could fire */
                SDL_Delay(16);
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
            km_sdl3_attach_clipboard(&engine);
            km_window_unbind_cmd_w(win);
            if (!bitmap_font) {
                if (font_path) {
                    if (bred_editor_load_font(&ed, &engine, font_path, font_size)) {
                        km_font_attach_default_fallbacks(&engine.fonts, ed.font_id, font_path);
                    } else {
                        fprintf(stderr, "Warning: failed to load font: %s\n", font_path);
                    }
                } else {
                    bred_load_default_system_font(&ed, &engine, font_size);
                }
            }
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
