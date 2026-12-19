#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#include <SDL3/SDL.h>
#include <komodo/km_cartridge.h>
#include <komodo/km_engine.h>
#include <komodo/km_mcp.h>
#include <komodo/km_sdl3.h>
#include <limits.h>
#include <spitball/spitball_kernel.h>
#include <spitball/spitball_scheme.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

typedef struct {
    const char* mode;
    const char* preset;
} SandboxHostConfig;

static void print_usage(void) {
    printf("Usage: sandbox [options]\n");
    printf("Options:\n");
    printf("  -h, --help         Show this help message and exit\n");
    printf("  --headless         Run without opening an SDL3 window\n");
    printf("  --frames N         Number of frames to step (headless default: 1)\n");
    printf("  --width W          Viewport width (default: 1200)\n");
    printf("  --height H         Viewport height (default: 760)\n");
    printf("  --dt F             Fixed timestep in seconds (default: 0.016667)\n");
    printf("  --mode 3d|2d       Initial simulation mode (default: 3d)\n");
    printf("  --preset NAME      Initial scene preset\n");
    printf("  --cartridge FILE   Override path to sandbox main.scm\n");
    printf("  --lib-path DIR     Add an R7RS .sld library search directory (repeatable)\n");
    printf("  --capture FILE     Write final rasterized frame to PNG\n");
    printf("  --dump-dron        Print final DRON state snapshot to stdout\n");
    printf("  --mcp              Run Spitball JSON-RPC MCP server on stdio\n");
}

static bool file_exists(const char* path) {
    if (!path || !*path) {
        return false;
    }
    FILE* f = fopen(path, "rb");
    if (!f) {
        return false;
    }
    fclose(f);
    return true;
}

static bool resolve_exe_path(char* out, size_t cap) {
    if (!out || cap == 0u) {
        return false;
    }
#if defined(__APPLE__)
    char     raw[PATH_MAX] = {0};
    uint32_t sz            = (uint32_t)sizeof(raw);
    if (_NSGetExecutablePath(raw, &sz) == 0) {
        char        resolved[PATH_MAX] = {0};
        const char* src                = realpath(raw, resolved) ? resolved : raw;
        size_t      len                = strlen(src);
        if (len < cap) {
            memcpy(out, src, len + 1u);
            return true;
        }
    }
    return false;
#elif defined(__linux__)
    ssize_t n = readlink("/proc/self/exe", out, cap - 1u);
    if (n > 0) {
        out[n] = '\0';
        return true;
    }
    return false;
#else
    (void)out;
    (void)cap;
    return false;
#endif
}

static void register_lib_paths(KmCartridge* cart, const char* argv0, const char* const* extra, size_t extra_count) {
    for (size_t i = 0u; i < extra_count; ++i) {
        km_cartridge_add_library_path(cart, extra[i]);
    }
    km_cartridge_add_library_path(cart, "spitball/lib");
    km_cartridge_add_library_path(cart, "lib");

    const char* env_dirs[2] = {getenv("TEST_SRCDIR"), getenv("RUNFILES_DIR")};
    for (size_t i = 0u; i < 2u; ++i) {
        if (!env_dirs[i] || !*env_dirs[i]) {
            continue;
        }
        char buf[1024] = {};
        snprintf(buf, sizeof(buf), "%.800s/_main/spitball/lib", env_dirs[i]);
        km_cartridge_add_library_path(cart, buf);
        snprintf(buf, sizeof(buf), "%.800s/spitball/lib", env_dirs[i]);
        km_cartridge_add_library_path(cart, buf);
    }

    char exe[1024] = {};
    if (resolve_exe_path(exe, sizeof(exe))) {
        char buf[1024] = {};
        snprintf(buf, sizeof(buf), "%.800s.runfiles/_main/spitball/lib", exe);
        km_cartridge_add_library_path(cart, buf);
        snprintf(buf, sizeof(buf), "%.800s.runfiles/__main__/spitball/lib", exe);
        km_cartridge_add_library_path(cart, buf);
    }

    if (argv0 && *argv0) {
        char buf[1024] = {};
        snprintf(buf, sizeof(buf), "%.800s.runfiles/_main/spitball/lib", argv0);
        km_cartridge_add_library_path(cart, buf);
    }
}

static bool resolve_cartridge_path(const char* override_path, const char* argv0, char* out, size_t out_cap) {
    if (override_path && *override_path) {
        snprintf(out, out_cap, "%.900s", override_path);
        return file_exists(out);
    }
    const char* direct[] = {
        "spitball/cartridges/sandbox/main.scm",
        "cartridges/sandbox/main.scm",
    };
    for (size_t i = 0u; i < sizeof(direct) / sizeof(direct[0]); ++i) {
        if (file_exists(direct[i])) {
            snprintf(out, out_cap, "%.900s", direct[i]);
            return true;
        }
    }
    const char* env_dirs[2] = {getenv("TEST_SRCDIR"), getenv("RUNFILES_DIR")};
    for (size_t i = 0u; i < 2u; ++i) {
        if (!env_dirs[i] || !*env_dirs[i]) {
            continue;
        }
        snprintf(out, out_cap, "%.800s/_main/spitball/cartridges/sandbox/main.scm", env_dirs[i]);
        if (file_exists(out)) {
            return true;
        }
        snprintf(out, out_cap, "%.800s/spitball/cartridges/sandbox/main.scm", env_dirs[i]);
        if (file_exists(out)) {
            return true;
        }
    }
    char exe[1024] = {};
    if (resolve_exe_path(exe, sizeof(exe))) {
        snprintf(out, out_cap, "%.800s.runfiles/_main/spitball/cartridges/sandbox/main.scm", exe);
        if (file_exists(out)) {
            return true;
        }
        snprintf(out, out_cap, "%.800s.runfiles/__main__/spitball/cartridges/sandbox/main.scm", exe);
        if (file_exists(out)) {
            return true;
        }
    }
    if (argv0 && *argv0) {
        snprintf(out, out_cap, "%.800s.runfiles/_main/spitball/cartridges/sandbox/main.scm", argv0);
        if (file_exists(out)) {
            return true;
        }
    }
    return false;
}

static bool host_initial_mode(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const SandboxHostConfig* cfg = userdata;
    *out                         = km_host_string_dup(cfg && cfg->mode ? cfg->mode : "3d");
    return true;
}

static bool host_initial_preset(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const SandboxHostConfig* cfg = userdata;
    *out                         = km_host_string_dup(cfg && cfg->preset ? cfg->preset : "");
    return true;
}

int main(int argc, char** argv) {
    bool        mcp_mode       = false;
    bool        headless       = false;
    bool        dump_dron      = false;
    int64_t     frames         = -1;
    uint32_t    width          = 1200u;
    uint32_t    height         = 760u;
    float       dt             = 1.0f / 60.0f;
    const char* mode           = "3d";
    const char* preset         = "";
    const char* cart_override  = nullptr;
    const char* capture_path   = nullptr;
    const char* lib_paths[16]  = {};
    size_t      lib_path_count = 0u;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage();
            return 0;
        } else if (strcmp(argv[i], "--headless") == 0) {
            headless = true;
        } else if (strcmp(argv[i], "--mcp") == 0) {
            mcp_mode = true;
        } else if (strcmp(argv[i], "--dump-dron") == 0) {
            dump_dron = true;
        } else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            frames = strtoll(argv[++i], nullptr, 10);
        } else if (strcmp(argv[i], "--width") == 0 && i + 1 < argc) {
            width = (uint32_t)strtoul(argv[++i], nullptr, 10);
        } else if (strcmp(argv[i], "--height") == 0 && i + 1 < argc) {
            height = (uint32_t)strtoul(argv[++i], nullptr, 10);
        } else if (strcmp(argv[i], "--dt") == 0 && i + 1 < argc) {
            dt = strtof(argv[++i], nullptr);
        } else if (strcmp(argv[i], "--mode") == 0 && i + 1 < argc) {
            mode = argv[++i];
        } else if (strcmp(argv[i], "--preset") == 0 && i + 1 < argc) {
            preset = argv[++i];
        } else if (strcmp(argv[i], "--cartridge") == 0 && i + 1 < argc) {
            cart_override = argv[++i];
        } else if (strcmp(argv[i], "--capture") == 0 && i + 1 < argc) {
            capture_path = argv[++i];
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

    if (strcmp(mode, "3d") != 0 && strcmp(mode, "2d") != 0) {
        fprintf(stderr, "Invalid --mode '%s' (expected 3d or 2d)\n", mode);
        return 1;
    }

    char resolved_cart[1024] = {};
    if (mcp_mode) {
        KmEngine eng = {0};
        if (!km_engine_init(&eng, width, height, 1u))
            return 1;
        void* pst = spitball_kernel_vtable()->create(&eng, nullptr);
        if (!pst) {
            km_engine_free(&eng);
            return 1;
        }
        KmMcpServer mcp = {0};
        km_mcp_init(&mcp, &eng, nullptr);
        km_mcp_set_server_name(&mcp, "spitball");
        spitball_kernel_register_mcp(&mcp, pst, "spitball");
        int rc = km_mcp_run_stdio(&mcp);
        spitball_kernel_vtable()->destroy(pst);
        km_engine_free(&eng);
        return rc;
    }

    if (!resolve_cartridge_path(cart_override, argc > 0 ? argv[0] : nullptr, resolved_cart, sizeof(resolved_cart))) {
        fprintf(stderr, "Failed to locate spitball sandbox cartridge main.scm\n");
        return 1;
    }

    KmEngine engine = {};
    if (!km_engine_init(&engine, width, height, 1)) {
        fprintf(stderr, "Failed to initialize Komodo engine\n");
        return 1;
    }

    KmCartridge* cart = km_cartridge_create(&engine);
    if (!cart) {
        km_engine_free(&engine);
        return 1;
    }

    SpitballSchemeContext* phys_ctx = spitball_scheme_context_create();
    if (!phys_ctx) {
        km_cartridge_destroy(cart);
        km_engine_free(&engine);
        return 1;
    }

    register_lib_paths(cart, argc > 0 ? argv[0] : nullptr, lib_paths, lib_path_count);
    if (!spitball_scheme_register(cart, phys_ctx)) {
        fprintf(stderr, "Failed to register spitball/spitflat Scheme libraries\n");
        km_cartridge_destroy(cart);
        spitball_scheme_context_destroy(phys_ctx);
        km_engine_free(&engine);
        return 1;
    }

    SandboxHostConfig cfg = {
        .mode   = mode,
        .preset = preset,
    };
    km_cartridge_define_native(cart, "sandbox/initial-mode", host_initial_mode, &cfg);
    km_cartridge_define_native(cart, "sandbox/initial-preset", host_initial_preset, &cfg);

    char err[256] = {};
    if (!km_cartridge_load_file(cart, resolved_cart, err, sizeof(err))) {
        fprintf(stderr, "Failed to load %s: %s\n", resolved_cart, err);
        km_cartridge_destroy(cart);
        spitball_scheme_context_destroy(phys_ctx);
        km_engine_free(&engine);
        return 1;
    }

    int exit_code = 0;
    if (headless) {
        if (frames <= 0) {
            frames = 1;
        }
        for (int64_t f = 0; f < frames; ++f) {
            bool rasterize = (f + 1 == frames) && (capture_path != nullptr);
            if (!km_cartridge_step(cart, dt, rasterize, err, sizeof(err))) {
                fprintf(stderr, "Cartridge error on frame %lld: %s\n", (long long)f, err);
                exit_code = 1;
                break;
            }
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
        KmWindow* win = km_window_open("Spitball Physics Sandbox", width, height, err, sizeof(err));
        if (!win) {
            fprintf(stderr, "Failed to open SDL3 window: %s\n", err);
            exit_code = 1;
        } else {
            int64_t f = 0;
            while (!engine.quit_requested && (frames < 0 || f < frames)) {
                km_window_poll(win, &engine);
                if (engine.quit_requested) {
                    break;
                }
                if (!km_cartridge_step(cart, dt, false, err, sizeof(err))) {
                    fprintf(stderr, "Cartridge error: %s\n", err);
                    exit_code = 1;
                    break;
                }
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

    km_cartridge_destroy(cart);
    spitball_scheme_context_destroy(phys_ctx);
    km_engine_free(&engine);
    return exit_code;
}
