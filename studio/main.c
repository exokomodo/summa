#define _POSIX_C_SOURCE 200809L

#include <SDL3/SDL.h>
#include <komodo/km_sdl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <studio/studio_app.h>
#include <studio/studio_export.h>
#include <studio/studio_settings.h>

static void print_usage(void) {
    printf("Summa Studio — Unified Application & Game Suite (built on Komodo)\n\n"
           "Because Komodo is both Summa's game engine and application engine, Studio lets both\n"
           "humans and AI agents (via unified JSON-RPC 2.0 MCP + Scheme REPL) build complete\n"
           "interactive applications and games, standardized on tagged .dron manifests and .zip\n"
           "cartridge bundles.\n\n"
           "Usage: studio [options]\n"
           "  --layout NAME          Dock preset: engine (default), starter, quad, scene+code,\n"
           "                         code+term, modeler+texture, pixelart+scene, daw+sfx\n"
           "  --project DIR          Load or scaffold Studio project directory\n"
           "  --settings PATH        Override user settings DRON path\n"
           "  --no-settings          Disable loading/saving user settings DRON\n"
           "  --width N              Window width (default: 1440)\n"
           "  --height N             Window height (default: 900)\n"
           "  --workers N            Parallel worker threads (default: 3, max: 4)\n"
           "  --headless             Run without opening an SDL3 window\n"
           "  --frames N             Step N frames and exit (headless default: 1)\n"
           "  --mcp                  Run unified stdio JSON-RPC 2.0 MCP server headlessly\n"
           "  --gui-mcp              Launch SDL3 GUI + non-blocking stdio MCP thread\n"
           "  --mcp-namespace CSV    Filter exposed MCP namespaces (e.g. 'studio,pixelart,bred')\n"
           "  --export-zip PATH      Export project as .zip (DRON + assets) and exit\n"
           "  --help                 Show this help\n");
}

int main(int argc, char** argv) {
    const char* layout        = nullptr;
    const char* project_dir   = nullptr;
    const char* settings_path = nullptr;
    const char* mcp_ns        = nullptr;
    const char* export_zip    = nullptr;
    uint32_t    width         = 1440u;
    uint32_t    height        = 900u;
    bool        width_set     = false;
    bool        height_set    = false;
    bool        no_settings   = false;
    uint32_t    workers       = 3u;
    bool        headless      = false;
    bool        mcp_mode      = false;
    bool        gui_mcp       = false;
    uint64_t    max_frames    = 0u;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage();
            return 0;
        } else if (strcmp(argv[i], "--layout") == 0 && i + 1 < argc) {
            layout = argv[++i];
        } else if (strcmp(argv[i], "--project") == 0 && i + 1 < argc) {
            project_dir = argv[++i];
        } else if (strcmp(argv[i], "--settings") == 0 && i + 1 < argc) {
            settings_path = argv[++i];
        } else if (strcmp(argv[i], "--no-settings") == 0) {
            no_settings = true;
        } else if (strcmp(argv[i], "--width") == 0 && i + 1 < argc) {
            long w = strtol(argv[++i], nullptr, 10);
            if (w >= 320 && w <= 7680) {
                width     = (uint32_t)w;
                width_set = true;
            }
        } else if (strcmp(argv[i], "--height") == 0 && i + 1 < argc) {
            long h = strtol(argv[++i], nullptr, 10);
            if (h >= 240 && h <= 4320) {
                height     = (uint32_t)h;
                height_set = true;
            }
        } else if (strcmp(argv[i], "--workers") == 0 && i + 1 < argc) {
            long w = strtol(argv[++i], nullptr, 10);
            if (w >= 0 && w <= 4)
                workers = (uint32_t)w;
        } else if (strcmp(argv[i], "--headless") == 0) {
            headless = true;
        } else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            long long f = strtoll(argv[++i], nullptr, 10);
            if (f > 0)
                max_frames = (uint64_t)f;
        } else if (strcmp(argv[i], "--mcp") == 0) {
            mcp_mode = true;
        } else if (strcmp(argv[i], "--gui-mcp") == 0) {
            gui_mcp = true;
        } else if (strcmp(argv[i], "--mcp-namespace") == 0 && i + 1 < argc) {
            mcp_ns = argv[++i];
        } else if (strcmp(argv[i], "--export-zip") == 0 && i + 1 < argc) {
            export_zip = argv[++i];
        } else if (argv[i][0] != '-' && !project_dir) {
            project_dir = argv[i];
        }
    }

    if (no_settings) {
        setenv("SUMMA_STUDIO_NO_SETTINGS", "1", 1);
    } else if (settings_path && *settings_path) {
        setenv("SUMMA_STUDIO_SETTINGS_PATH", settings_path, 1);
    }

    if (!no_settings && (!width_set || !height_set)) {
        StudioUserSettings saved;
        studio_settings_init_defaults(&saved);
        if (studio_settings_load_file(&saved, nullptr, settings_path, nullptr, 0u)) {
            if (!width_set && saved.window_width >= 640u && saved.window_width <= 7680u)
                width = saved.window_width;
            if (!height_set && saved.window_height >= 400u && saved.window_height <= 4320u)
                height = saved.window_height;
        }
    }

    if (headless && max_frames == 0u)
        max_frames = 1u;
    if (mcp_mode && !gui_mcp)
        workers = 0u;

    StudioApp* app = calloc(1u, sizeof(*app));
    if (!app)
        return 1;
    char err[256] = {0};
    if (!studio_app_init(app, width, height, workers, project_dir, layout, err, sizeof(err))) {
        fprintf(stderr, "Failed to initialize Studio: %s\n", err[0] ? err : "unknown error");
        free(app);
        return 1;
    }

    if (mcp_ns)
        km_mcp_set_namespace_filter(&app->mcp, mcp_ns);

    if (export_zip) {
        bool ok = studio_export_zip_bundle(app, export_zip, err, sizeof(err));
        if (!ok)
            fprintf(stderr, "Export failed: %s\n", err);
        studio_app_destroy(app);
        free(app);
        return ok ? 0 : 1;
    }

    if (mcp_mode && !gui_mcp) {
        int rc = studio_app_run_mcp_stdio(app);
        studio_app_destroy(app);
        free(app);
        return rc;
    }

    if (gui_mcp)
        studio_app_start_gui_mcp_thread(app);

    KmWindow* win                   = nullptr;
    char      last_title_layout[64] = {0};
    if (!headless) {
        char title[256];
        snprintf(last_title_layout, sizeof(last_title_layout), "%.63s", app->dock.current_layout);
        snprintf(title, sizeof(title), "Summa Studio - %.120s [%.60s]", app->project.name, app->dock.current_layout);
        win = km_window_open(title, width, height, err, sizeof(err));
        if (!win) {
            fprintf(stderr, "Failed to open Studio window: %s\n", err[0] ? err : "unknown error");
            studio_app_destroy(app);
            free(app);
            return 1;
        }
        km_sdl3_attach_clipboard(&app->engine);
    }

    uint64_t prev_ns = win ? SDL_GetTicksNS() : 0u;
    uint64_t done    = 0u;
    while (!app->engine.quit_requested && (max_frames == 0u || done < max_frames)) {
        float dt = 1.0f / 60.0f;
        if (win) {
            uint64_t now = SDL_GetTicksNS();
            if (prev_ns > 0u && now > prev_ns) {
                double el = (double)(now - prev_ns) / 1000000000.0;
                if (el > 0.0 && el < 0.1)
                    dt = (float)el;
            }
            prev_ns = now;
            km_window_poll(win, &app->engine);
        }

        studio_app_step(app, dt, headless);
        if (win && strcmp(last_title_layout, app->dock.current_layout) != 0) {
            char title[256];
            snprintf(last_title_layout, sizeof(last_title_layout), "%.63s", app->dock.current_layout);
            snprintf(
                title, sizeof(title), "Summa Studio - %.120s [%.60s]", app->project.name, app->dock.current_layout);
            km_window_set_title(win, title);
        }

        if (win && !km_window_present(win, &app->engine, err, sizeof(err))) {
            fprintf(stderr, "Present failed: %s\n", err[0] ? err : "unknown error");
            break;
        }
        done++;
        if (win && max_frames == 0u)
            SDL_Delay(1);
    }

    if (win)
        km_window_close(win);
    studio_app_destroy(app);
    free(app);
    return 0;
}
