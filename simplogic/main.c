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
#include <simplogic/simplogic_canvas.h>
#include <simplogic/simplogic_kernel.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/dron/dron.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

typedef struct {
    const char* default_preset;
    const char* default_save_path;
    const char* default_part_path;
    const char* default_ic_path;
    const char* default_rom_path;
    const char* default_mano_asm_path;
    bool        default_waveform_open;
} SimplogicHostConfig;

static void print_usage(void) {
    printf("Usage: simplogic [options]\n");
    printf("Options:\n");
    printf("  -h, --help         Show this help message and exit\n");
    printf("  --headless         Run without opening an SDL3 window\n");
    printf("  --frames N         Number of frames to step (headless default: 1)\n");
    printf("  --width W          Viewport width (default: 1200)\n");
    printf("  --height H         Viewport height (default: 760)\n");
    printf("  --dt F             Fixed timestep in seconds (default: 0.016667)\n");
    printf("  --capture FILE     Write final rasterized frame to PNG\n");
    printf("  --preset NAME      Initial preset (half-adder, full-adder-ic, mux4, decoder24, sr-latch,\n");
    printf("                     repeater-oscillator, 16bit-computer, mano-computer)\n");
    printf("  --mano-asm FILE    Assemble and load Mano assembly source into Mano 16-bit Basic Computer\n");
    printf("  --waveform         Open docked bottom waveform / logic-analyzer trace panel on startup\n");
    printf("  --cartridge FILE   Override path to cartridge main.scm\n");
    printf("  --save-path FILE   Default DRON sheet save/load path (default: sheet.dron)\n");
    printf("  --part-path FILE   Default reusable DRON part path (default: part.dron)\n");
    printf("  --ic-path FILE     Default DRON sheet path for Import IC from DRON (default: part.dron)\n");
    printf("  --rom-path FILE    Default binary memory image path (default: program.bin)\n");
    printf("  --lib-path DIR     Add an R7RS .sld library search directory (repeatable)\n");
    printf("  --dump-dron        Print final DRON state snapshot to stdout\n");
    printf("  --mcp              Run Simplogic JSON-RPC MCP server on stdio\n");
}

static bool file_exists(const char* path) {
    if (!path || !*path)
        return false;
    FILE* f = fopen(path, "rb");
    if (!f)
        return false;
    fclose(f);
    return true;
}

static bool resolve_exe_path(char* out, size_t cap) {
    if (!out || cap == 0u)
        return false;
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
    for (size_t i = 0; i < extra_count; ++i) {
        km_cartridge_add_library_path(cart, extra[i]);
    }
    km_cartridge_add_library_path(cart, "simplogic/lib");
    km_cartridge_add_library_path(cart, "lib");

    const char* env_dirs[2] = {getenv("TEST_SRCDIR"), getenv("RUNFILES_DIR")};
    for (size_t i = 0; i < 2; ++i) {
        if (!env_dirs[i] || !*env_dirs[i])
            continue;
        char buf[1024] = {};
        snprintf(buf, sizeof(buf), "%.800s/_main/simplogic/lib", env_dirs[i]);
        km_cartridge_add_library_path(cart, buf);
        snprintf(buf, sizeof(buf), "%.800s/simplogic/lib", env_dirs[i]);
        km_cartridge_add_library_path(cart, buf);
    }

    char exe[1024] = {};
    if (resolve_exe_path(exe, sizeof(exe))) {
        char buf[1024] = {};
        snprintf(buf, sizeof(buf), "%.800s.runfiles/_main/simplogic/lib", exe);
        km_cartridge_add_library_path(cart, buf);
        snprintf(buf, sizeof(buf), "%.800s.runfiles/__main__/simplogic/lib", exe);
        km_cartridge_add_library_path(cart, buf);
    }

    if (argv0 && *argv0) {
        char buf[1024] = {};
        snprintf(buf, sizeof(buf), "%.800s.runfiles/_main/simplogic/lib", argv0);
        km_cartridge_add_library_path(cart, buf);
    }
}

static bool resolve_cartridge_path(const char* override_path, const char* argv0, char* out, size_t out_cap) {
    if (override_path && *override_path) {
        snprintf(out, out_cap, "%.900s", override_path);
        return file_exists(out);
    }
    const char* direct[] = {
        "simplogic/cartridges/simplogic/main.scm",
        "cartridges/simplogic/main.scm",
    };
    for (size_t i = 0; i < sizeof(direct) / sizeof(direct[0]); ++i) {
        if (file_exists(direct[i])) {
            snprintf(out, out_cap, "%.900s", direct[i]);
            return true;
        }
    }
    const char* env_dirs[2] = {getenv("TEST_SRCDIR"), getenv("RUNFILES_DIR")};
    for (size_t i = 0; i < 2; ++i) {
        if (!env_dirs[i] || !*env_dirs[i])
            continue;
        snprintf(out, out_cap, "%.800s/_main/simplogic/cartridges/simplogic/main.scm", env_dirs[i]);
        if (file_exists(out))
            return true;
    }
    char exe[1024] = {};
    if (resolve_exe_path(exe, sizeof(exe))) {
        snprintf(out, out_cap, "%.800s.runfiles/_main/simplogic/cartridges/simplogic/main.scm", exe);
        if (file_exists(out))
            return true;
        snprintf(out, out_cap, "%.800s.runfiles/__main__/simplogic/cartridges/simplogic/main.scm", exe);
        if (file_exists(out))
            return true;
    }
    if (argv0 && *argv0) {
        snprintf(out, out_cap, "%.800s.runfiles/_main/simplogic/cartridges/simplogic/main.scm", argv0);
        if (file_exists(out))
            return true;
    }
    return false;
}

static bool host_write_file(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)userdata;
    if (argc != 2 || argv[0].kind != KM_HOST_STRING || argv[1].kind != KM_HOST_STRING) {
        snprintf(err_buf, err_cap, "simplogic/write-file expects (path content)");
        return false;
    }
    const char* path    = argv[0].as.string;
    const char* content = argv[1].as.string;
    FILE*       f       = fopen(path, "wb");
    if (!f) {
        *out = km_host_bool(false);
        return true;
    }
    size_t len     = strlen(content);
    size_t written = fwrite(content, 1, len, f);
    int    rc      = fclose(f);
    *out           = km_host_bool(written == len && rc == 0);
    return true;
}

static bool
host_read_file(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)userdata;
    if (argc != 1 || argv[0].kind != KM_HOST_STRING) {
        snprintf(err_buf, err_cap, "simplogic/read-file expects (path)");
        return false;
    }
    FILE* f = fopen(argv[0].as.string, "rb");
    if (!f) {
        *out = km_host_bool(false);
        return true;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        *out = km_host_bool(false);
        return true;
    }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        *out = km_host_bool(false);
        return true;
    }
    char* buf = malloc((size_t)sz + 1u);
    if (!buf) {
        fclose(f);
        snprintf(err_buf, err_cap, "simplogic/read-file out of memory");
        return false;
    }
    size_t n = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[n] = '\0';
    *out   = km_host_string_take(buf);
    return true;
}

static bool host_read_binary_file(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)userdata;
    if (argc != 1 || argv[0].kind != KM_HOST_STRING) {
        snprintf(err_buf, err_cap, "simplogic/read-binary-file expects (path)");
        return false;
    }
    FILE* f = fopen(argv[0].as.string, "rb");
    if (!f) {
        *out = km_host_bool(false);
        return true;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        *out = km_host_bool(false);
        return true;
    }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        *out = km_host_bool(false);
        return true;
    }
    if (sz == 0) {
        fclose(f);
        *out = km_host_list_new(0);
        return true;
    }
    uint8_t* buf = malloc((size_t)sz);
    if (!buf) {
        fclose(f);
        snprintf(err_buf, err_cap, "simplogic/read-binary-file out of memory");
        return false;
    }
    size_t n = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    KmHostValue lv = km_host_list_new(n);
    for (size_t i = 0; i < n; ++i) {
        if (!km_host_list_push(&lv, km_host_int((int64_t)buf[i]))) {
            free(buf);
            km_host_value_free(&lv);
            snprintf(err_buf, err_cap, "simplogic/read-binary-file out of memory");
            return false;
        }
    }
    free(buf);
    *out = lv;
    return true;
}

static bool host_write_binary_file(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)userdata;
    if (argc != 2 || argv[0].kind != KM_HOST_STRING || argv[1].kind != KM_HOST_LIST) {
        snprintf(err_buf, err_cap, "simplogic/write-binary-file expects (path byte-list)");
        return false;
    }
    const char* path  = argv[0].as.string;
    size_t      count = argv[1].as.list.count;
    uint8_t*    buf   = nullptr;
    if (count > 0) {
        buf = malloc(count);
        if (!buf) {
            snprintf(err_buf, err_cap, "simplogic/write-binary-file out of memory");
            return false;
        }
        for (size_t i = 0; i < count; ++i) {
            const KmHostValue* item = &argv[1].as.list.items[i];
            if (item->kind != KM_HOST_INT) {
                free(buf);
                snprintf(err_buf, err_cap, "simplogic/write-binary-file expects integer bytes");
                return false;
            }
            buf[i] = (uint8_t)(item->as.integer & 0xFF);
        }
    }
    FILE* f = fopen(path, "wb");
    if (!f) {
        free(buf);
        *out = km_host_bool(false);
        return true;
    }
    size_t written = count > 0 ? fwrite(buf, 1, count, f) : 0;
    int    rc      = fclose(f);
    free(buf);
    *out = km_host_bool(written == count && rc == 0);
    return true;
}

static bool host_format_dron(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)userdata;
    if (argc != 1 || argv[0].kind != KM_HOST_STRING) {
        snprintf(err_buf, err_cap, "simplogic/format-dron expects (dron-text)");
        return false;
    }
    SummaDronResult parsed = summa_dron_parse_cstr(argv[0].as.string);
    if (!parsed.ok) {
        *out = km_host_bool(false);
        return true;
    }
    SummaDronBytesResult fmt = summa_dron_format_text(&parsed.value, true);
    summa_dron_free(&parsed.value);
    if (!fmt.ok || !fmt.buffer.data) {
        summa_dron_buffer_free(&fmt.buffer);
        *out = km_host_bool(false);
        return true;
    }
    *out = km_host_string_dup((const char*)fmt.buffer.data);
    summa_dron_buffer_free(&fmt.buffer);
    return true;
}

static bool host_write_dron_file(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)userdata;
    if (argc != 2 || argv[0].kind != KM_HOST_STRING || argv[1].kind != KM_HOST_STRING) {
        snprintf(err_buf, err_cap, "simplogic/write-dron-file expects (path dron-text)");
        return false;
    }
    SummaDronResult parsed = summa_dron_parse_cstr(argv[1].as.string);
    if (!parsed.ok) {
        *out = km_host_bool(false);
        return true;
    }
    SummaDronBytesResult fmt = summa_dron_format_text(&parsed.value, true);
    summa_dron_free(&parsed.value);
    if (!fmt.ok || !fmt.buffer.data) {
        summa_dron_buffer_free(&fmt.buffer);
        *out = km_host_bool(false);
        return true;
    }
    FILE* f = fopen(argv[0].as.string, "wb");
    if (!f) {
        summa_dron_buffer_free(&fmt.buffer);
        *out = km_host_bool(false);
        return true;
    }
    size_t written = fwrite(fmt.buffer.data, 1, fmt.buffer.len, f);
    bool   nl_ok   = fwrite("\n", 1, 1, f) == 1;
    int    rc      = fclose(f);
    bool   ok      = (written == fmt.buffer.len && nl_ok && rc == 0);
    summa_dron_buffer_free(&fmt.buffer);
    *out = km_host_bool(ok);
    return true;
}

static bool host_default_preset(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const SimplogicHostConfig* cfg = userdata;
    *out = km_host_string_dup(cfg && cfg->default_preset ? cfg->default_preset : "half-adder");
    return true;
}

static bool host_default_save_path(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const SimplogicHostConfig* cfg = userdata;
    *out = km_host_string_dup(cfg && cfg->default_save_path ? cfg->default_save_path : "sheet.dron");
    return true;
}

static bool host_default_part_path(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const SimplogicHostConfig* cfg = userdata;
    *out = km_host_string_dup(cfg && cfg->default_part_path ? cfg->default_part_path : "part.dron");
    return true;
}

static bool host_default_ic_path(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const SimplogicHostConfig* cfg = userdata;
    const char*                p   = (cfg && cfg->default_ic_path && *cfg->default_ic_path)
                                         ? cfg->default_ic_path
                                         : (cfg && cfg->default_part_path ? cfg->default_part_path : "part.dron");
    *out                           = km_host_string_dup(p);
    return true;
}

static bool host_default_rom_path(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const SimplogicHostConfig* cfg = userdata;
    *out = km_host_string_dup(cfg && cfg->default_rom_path ? cfg->default_rom_path : "program.bin");
    return true;
}

static bool host_default_mano_asm_path(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const SimplogicHostConfig* cfg = userdata;
    *out = km_host_string_dup(cfg && cfg->default_mano_asm_path ? cfg->default_mano_asm_path : "");
    return true;
}

static bool host_default_waveform_open(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err_buf, size_t err_cap, void* userdata) {
    (void)argc;
    (void)argv;
    (void)err_buf;
    (void)err_cap;
    const SimplogicHostConfig* cfg = userdata;
    *out                           = km_host_bool(cfg && cfg->default_waveform_open);
    return true;
}

int main(int argc, char** argv) {
    bool        mcp_mode        = false;
    bool        headless        = false;
    bool        dump_dron       = false;
    bool        preset_explicit = false;
    bool        waveform_open   = false;
    int64_t     frames          = -1;
    uint32_t    width           = 1200;
    uint32_t    height          = 760;
    float       dt              = 1.0f / 60.0f;
    const char* capture_path    = nullptr;
    const char* cart_override   = nullptr;
    const char* preset_name     = "half-adder";
    const char* save_path       = "sheet.dron";
    const char* part_path       = "part.dron";
    const char* ic_path         = "";
    const char* rom_path        = "program.bin";
    const char* mano_asm_path   = "";
    const char* lib_paths[16]   = {};
    size_t      lib_path_count  = 0;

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
        } else if (strcmp(argv[i], "--capture") == 0 && i + 1 < argc) {
            capture_path = argv[++i];
        } else if (strcmp(argv[i], "--preset") == 0 && i + 1 < argc) {
            preset_name     = argv[++i];
            preset_explicit = true;
        } else if (strcmp(argv[i], "--mano-asm") == 0 && i + 1 < argc) {
            mano_asm_path = argv[++i];
        } else if (strcmp(argv[i], "--waveform") == 0) {
            waveform_open = true;
        } else if (strcmp(argv[i], "--cartridge") == 0 && i + 1 < argc) {
            cart_override = argv[++i];
        } else if (strcmp(argv[i], "--save-path") == 0 && i + 1 < argc) {
            save_path = argv[++i];
        } else if (strcmp(argv[i], "--part-path") == 0 && i + 1 < argc) {
            part_path = argv[++i];
        } else if (strcmp(argv[i], "--ic-path") == 0 && i + 1 < argc) {
            ic_path = argv[++i];
        } else if (strcmp(argv[i], "--rom-path") == 0 && i + 1 < argc) {
            rom_path = argv[++i];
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

    if (mano_asm_path && *mano_asm_path) {
        if (!file_exists(mano_asm_path)) {
            fprintf(stderr, "Failed to open Mano assembly file: %s\n", mano_asm_path);
            return 1;
        }
        if (!preset_explicit) {
            preset_name = "mano-computer";
        }
    }

    char resolved_cart[1024] = {};
    if (mcp_mode) {
        KmEngine eng = {0};
        if (!km_engine_init(&eng, width, height, 1u))
            return 1;
        void* sst = simplogic_kernel_vtable()->create(&eng, nullptr);
        if (!sst) {
            km_engine_free(&eng);
            return 1;
        }
        KmMcpServer mcp = {0};
        km_mcp_init(&mcp, &eng, nullptr);
        km_mcp_set_server_name(&mcp, "simplogic");
        simplogic_kernel_register_mcp(&mcp, sst, "simplogic");
        int rc = km_mcp_run_stdio(&mcp);
        simplogic_kernel_vtable()->destroy(sst);
        km_engine_free(&eng);
        return rc;
    }

    if (!resolve_cartridge_path(cart_override, argc > 0 ? argv[0] : nullptr, resolved_cart, sizeof(resolved_cart))) {
        fprintf(stderr, "Failed to locate simplogic cartridge main.scm\n");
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

    SimplogicCanvasContext* canvas = simplogic_canvas_create(&engine);
    if (!canvas || !simplogic_canvas_register(cart, canvas)) {
        fprintf(stderr, "Failed to initialize simplogic canvas\n");
        km_cartridge_destroy(cart);
        simplogic_canvas_destroy(canvas);
        km_engine_free(&engine);
        return 1;
    }

    register_lib_paths(cart, argc > 0 ? argv[0] : nullptr, lib_paths, lib_path_count);

    SimplogicHostConfig cfg = {
        .default_preset        = preset_name,
        .default_save_path     = save_path,
        .default_part_path     = part_path,
        .default_ic_path       = ic_path,
        .default_rom_path      = rom_path,
        .default_mano_asm_path = mano_asm_path,
        .default_waveform_open = waveform_open,
    };
    km_cartridge_define_native(cart, "simplogic/write-file", host_write_file, nullptr);
    km_cartridge_define_native(cart, "simplogic/read-file", host_read_file, nullptr);
    km_cartridge_define_native(cart, "simplogic/read-binary-file", host_read_binary_file, nullptr);
    km_cartridge_define_native(cart, "simplogic/write-binary-file", host_write_binary_file, nullptr);
    km_cartridge_define_native(cart, "simplogic/format-dron", host_format_dron, nullptr);
    km_cartridge_define_native(cart, "simplogic/write-dron-file", host_write_dron_file, nullptr);
    km_cartridge_define_native(cart, "simplogic/default-preset", host_default_preset, &cfg);
    km_cartridge_define_native(cart, "simplogic/default-save-path", host_default_save_path, &cfg);
    km_cartridge_define_native(cart, "simplogic/default-part-path", host_default_part_path, &cfg);
    km_cartridge_define_native(cart, "simplogic/default-ic-path", host_default_ic_path, &cfg);
    km_cartridge_define_native(cart, "simplogic/default-rom-path", host_default_rom_path, &cfg);
    km_cartridge_define_native(cart, "simplogic/default-mano-asm-path", host_default_mano_asm_path, &cfg);
    km_cartridge_define_native(cart, "simplogic/default-waveform-open", host_default_waveform_open, &cfg);

    char err[256] = {};
    if (!km_cartridge_load_file(cart, resolved_cart, err, sizeof(err))) {
        fprintf(stderr, "Failed to load %s: %s\n", resolved_cart, err);
        km_cartridge_destroy(cart);
        simplogic_canvas_destroy(canvas);
        km_engine_free(&engine);
        return 1;
    }

    int exit_code = 0;
    if (headless) {
        if (frames <= 0)
            frames = 1;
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
        KmWindow* win = km_window_open("Simplogic", width, height, err, sizeof(err));
        if (!win) {
            fprintf(stderr, "Failed to open SDL3 window: %s\n", err);
            exit_code = 1;
        } else {
            int64_t f = 0;
            while (!engine.quit_requested && (frames < 0 || f < frames)) {
                km_window_poll(win, &engine);
                if (engine.quit_requested)
                    break;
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
    simplogic_canvas_destroy(canvas);
    km_engine_free(&engine);
    return exit_code;
}
