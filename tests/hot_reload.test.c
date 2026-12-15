#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <summa/hot_reload/hot_reload.h>
#define SUMMA_HOT_RELOAD_IMPLEMENTATION
#include <summa/hot_reload/hot_reload.h>

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    int (*step)(int* acc, int delta);
    const char* (*name)(void);
    int (*extra)(void);
} test_mod_api_t;

typedef struct {
    int      accumulator;
    size_t   before_unload_calls;
    size_t   after_load_calls;
    uint64_t last_generation;
} test_hook_state_t;

static void on_before_unload_hook(void* state, void* user_data) {
    (void)user_data;
    test_hook_state_t* hs = state;
    hs->before_unload_calls++;
}

static void on_after_load_hook(void* state, uint64_t generation, void* user_data) {
    (void)user_data;
    test_hook_state_t* hs = state;
    hs->after_load_calls++;
    hs->last_generation = generation;
}

typedef struct {
    char path[512];
} test_temp_dir_s;
typedef test_temp_dir_s* test_temp_dir_t;

static test_temp_dir_t make_temp_dir(void) {
    static uint64_t seq    = 0u;
    test_temp_dir_t dir    = calloc(1u, sizeof(test_temp_dir_s));
    const char*     tmpdir = getenv("TEST_TMPDIR");
    if (tmpdir == nullptr || tmpdir[0] == '\0') {
        tmpdir = "/tmp";
    }
    for (int attempt = 0; attempt < 64; attempt++) {
        seq++;
        snprintf(dir->path,
                 sizeof(dir->path),
                 "%s/summa_hot_reload_%ld_%llu",
                 tmpdir,
                 (long)getpid(),
                 (unsigned long long)seq);
        if (mkdir(dir->path, 0700) == 0) {
            return dir;
        }
    }
    SUMMA_TEST_ASSERT_MSG(false, "failed to create unique temporary directory");
    return dir;
}

static void free_temp_dir(test_temp_dir_t dir) {
    if (dir == nullptr) {
        return;
    }
    DIR* d = opendir(dir->path);
    if (d != nullptr) {
        for (struct dirent* ent = readdir(d); ent != nullptr; ent = readdir(d)) {
            if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
                continue;
            }
            char child[2048] = {};
            snprintf(child, sizeof(child), "%s/%s", dir->path, ent->d_name);
            remove(child);
        }
        closedir(d);
    }
    rmdir(dir->path);
    free(dir);
}

#define SCOPED_TEMP_DIR(var) SUMMA_TEST_SCOPED_VALUE(test_temp_dir_t, var, make_temp_dir(), free_temp_dir)
#define SCOPED_MODULE(var, init) SUMMA_TEST_SCOPED_VALUE(SummaHotReloadModule, var, init, summa_hot_reload_free)
#define SCOPED_REGISTRY(var, init) \
    SUMMA_TEST_SCOPED_VALUE(SummaHotReloadRegistry, var, init, summa_hot_reload_registry_free)

static bool file_exists(const char* path) {
    struct stat st = {};
    return path != nullptr && stat(path, &st) == 0;
}

static void resolve_fixture_path(const char* filename, char* out_path, size_t out_size) {
    const char* candidates[3] = {};
    char        c0[1024]      = {};
    char        c1[1024]      = {};
    char        c2[1024]      = {};

    snprintf(c0, sizeof(c0), "tests/hot_reload_fixtures/%s", filename);
    snprintf(c1, sizeof(c1), "bazel-bin/tests/hot_reload_fixtures/%s", filename);
    candidates[0] = c0;
    candidates[1] = c1;

    const char* srcdir = getenv("TEST_SRCDIR");
    if (srcdir != nullptr && srcdir[0] != '\0') {
        snprintf(c2, sizeof(c2), "%s/_main/tests/hot_reload_fixtures/%s", srcdir, filename);
        candidates[2] = c2;
    }

    for (size_t i = 0; i < 3; i++) {
        if (candidates[i] != nullptr && file_exists(candidates[i])) {
            snprintf(out_path, out_size, "%s", candidates[i]);
            return;
        }
    }
    SUMMA_TEST_ASSERT_MSG(false, "could not locate hot_reload fixture shared library");
}

static void copy_fixture_file(const char* src_path, const char* dst_path) {
    FILE* in = fopen(src_path, "rb");
    SUMMA_TEST_ASSERT_NOT_NULL(in);
    FILE* out = fopen(dst_path, "wb");
    SUMMA_TEST_ASSERT_NOT_NULL(out);

    uint8_t buf[8192] = {};
    for (;;) {
        const size_t n = fread(buf, 1u, sizeof(buf), in);
        if (n > 0u) {
            SUMMA_TEST_ASSERT_EQ(n, fwrite(buf, 1u, n, out));
        }
        if (n < sizeof(buf)) {
            break;
        }
    }
    fclose(in);
    SUMMA_TEST_ASSERT_EQ(0, fclose(out));
}

void test_hot_reload_initial_load_and_call() {
    char v1_src[512] = {};
    resolve_fixture_path("libmod_v1.so", v1_src, sizeof(v1_src));

    SCOPED_TEMP_DIR(tmp) {
        char live_path[640] = {};
        snprintf(live_path, sizeof(live_path), "%s/live.so", tmp->path);
        copy_fixture_file(v1_src, live_path);

        test_mod_api_t           api    = {};
        test_hook_state_t        state  = {.accumulator = 10};
        SummaHotReloadSymbolSpec syms[] = {
            SUMMA_HOT_RELOAD_SYMBOL("mod_step", &api.step),
            SUMMA_HOT_RELOAD_SYMBOL("mod_name", &api.name),
            SUMMA_HOT_RELOAD_OPTIONAL_SYMBOL("mod_extra", &api.extra),
        };
        SummaHotReloadConfig cfg = {
            .path             = live_path,
            .abi_symbol       = "mod_abi_version",
            .expected_abi     = 1u,
            .symbols          = syms,
            .symbol_count     = 3u,
            .state            = &state,
            .on_before_unload = on_before_unload_hook,
            .on_after_load    = on_after_load_hook,
        };

        SCOPED_MODULE(mod, summa_hot_reload_make(&cfg)) {
            SUMMA_TEST_ASSERT_NOT_NULL(mod);
            SUMMA_TEST_ASSERT(!summa_hot_reload_is_loaded(mod));
            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_OK, summa_hot_reload_load(mod));
            SUMMA_TEST_ASSERT(summa_hot_reload_is_loaded(mod));
            SUMMA_TEST_ASSERT_EQ((uint64_t)1u, summa_hot_reload_generation(mod));
            SUMMA_TEST_ASSERT_EQ((size_t)0u, state.before_unload_calls);
            SUMMA_TEST_ASSERT_EQ((size_t)1u, state.after_load_calls);
            SUMMA_TEST_ASSERT_NOT_NULL(api.step);
            SUMMA_TEST_ASSERT_NOT_NULL(api.name);
            SUMMA_TEST_ASSERT_NOT_NULL(api.extra);
            SUMMA_TEST_ASSERT_EQ_STR("v1", api.name());
            SUMMA_TEST_ASSERT_EQ(16, api.step(&state.accumulator, 5));
            SUMMA_TEST_ASSERT_EQ(10, api.extra());
            SUMMA_TEST_ASSERT(file_exists(summa_hot_reload_staged_path(mod)));
        }
    }
}

void test_hot_reload_poll_unchanged() {
    char v1_src[512] = {};
    resolve_fixture_path("libmod_v1.so", v1_src, sizeof(v1_src));

    SCOPED_TEMP_DIR(tmp) {
        char live_path[640] = {};
        snprintf(live_path, sizeof(live_path), "%s/live.so", tmp->path);
        copy_fixture_file(v1_src, live_path);

        test_mod_api_t           api    = {};
        SummaHotReloadSymbolSpec syms[] = {SUMMA_HOT_RELOAD_SYMBOL("mod_name", &api.name)};
        SummaHotReloadConfig     cfg    = {
            .path         = live_path,
            .abi_symbol   = "mod_abi_version",
            .expected_abi = 1u,
            .symbols      = syms,
            .symbol_count = 1u,
        };

        SCOPED_MODULE(mod, summa_hot_reload_make(&cfg)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_OK, summa_hot_reload_poll(mod));
            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_UNCHANGED, summa_hot_reload_poll(mod));
            SUMMA_TEST_ASSERT_EQ((uint64_t)1u, summa_hot_reload_generation(mod));
            SUMMA_TEST_ASSERT_EQ_STR("v1", api.name());
        }
    }
}

void test_hot_reload_live_reload_and_hooks() {
    char v1_src[512] = {};
    char v2_src[512] = {};
    resolve_fixture_path("libmod_v1.so", v1_src, sizeof(v1_src));
    resolve_fixture_path("libmod_v2.so", v2_src, sizeof(v2_src));

    SCOPED_TEMP_DIR(tmp) {
        char live_path[640] = {};
        snprintf(live_path, sizeof(live_path), "%s/live.so", tmp->path);
        copy_fixture_file(v1_src, live_path);

        test_mod_api_t           api    = {};
        test_hook_state_t        state  = {.accumulator = 0};
        SummaHotReloadSymbolSpec syms[] = {
            SUMMA_HOT_RELOAD_SYMBOL("mod_step", &api.step),
            SUMMA_HOT_RELOAD_SYMBOL("mod_name", &api.name),
            SUMMA_HOT_RELOAD_OPTIONAL_SYMBOL("mod_extra", &api.extra),
        };
        SummaHotReloadConfig cfg = {
            .path             = live_path,
            .abi_symbol       = "mod_abi_version",
            .expected_abi     = 1u,
            .symbols          = syms,
            .symbol_count     = 3u,
            .state            = &state,
            .on_before_unload = on_before_unload_hook,
            .on_after_load    = on_after_load_hook,
        };

        SCOPED_MODULE(mod, summa_hot_reload_make(&cfg)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_OK, summa_hot_reload_load(mod));
            SUMMA_TEST_ASSERT_EQ(4, api.step(&state.accumulator, 3));

            char prev_staged[640] = {};
            snprintf(prev_staged, sizeof(prev_staged), "%s", summa_hot_reload_staged_path(mod));
            SUMMA_TEST_ASSERT(file_exists(prev_staged));

            copy_fixture_file(v2_src, live_path);
            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_OK, summa_hot_reload_poll(mod));
            SUMMA_TEST_ASSERT_EQ((uint64_t)2u, summa_hot_reload_generation(mod));
            SUMMA_TEST_ASSERT_EQ((size_t)1u, state.before_unload_calls);
            SUMMA_TEST_ASSERT_EQ((size_t)2u, state.after_load_calls);
            SUMMA_TEST_ASSERT_EQ((uint64_t)2u, state.last_generation);
            SUMMA_TEST_ASSERT(!file_exists(prev_staged));
            SUMMA_TEST_ASSERT(file_exists(summa_hot_reload_staged_path(mod)));

            SUMMA_TEST_ASSERT_EQ_STR("v2", api.name());
            SUMMA_TEST_ASSERT_EQ(20, api.extra());
            /* v2 doubles delta (3 * 2 = 6) onto persistent accumulator (4). */
            SUMMA_TEST_ASSERT_EQ(10, api.step(&state.accumulator, 3));
        }
    }
}

void test_hot_reload_rollback_on_abi_mismatch() {
    char v1_src[512]      = {};
    char bad_abi_src[512] = {};
    resolve_fixture_path("libmod_v1.so", v1_src, sizeof(v1_src));
    resolve_fixture_path("libmod_bad_abi.so", bad_abi_src, sizeof(bad_abi_src));

    SCOPED_TEMP_DIR(tmp) {
        char live_path[640] = {};
        snprintf(live_path, sizeof(live_path), "%s/live.so", tmp->path);
        copy_fixture_file(v1_src, live_path);

        test_mod_api_t           api    = {};
        test_hook_state_t        state  = {.accumulator = 2};
        SummaHotReloadSymbolSpec syms[] = {
            SUMMA_HOT_RELOAD_SYMBOL("mod_step", &api.step),
            SUMMA_HOT_RELOAD_SYMBOL("mod_name", &api.name),
        };
        SummaHotReloadConfig cfg = {
            .path             = live_path,
            .abi_symbol       = "mod_abi_version",
            .expected_abi     = 1u,
            .symbols          = syms,
            .symbol_count     = 2u,
            .state            = &state,
            .on_before_unload = on_before_unload_hook,
            .on_after_load    = on_after_load_hook,
        };

        SCOPED_MODULE(mod, summa_hot_reload_make(&cfg)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_OK, summa_hot_reload_load(mod));
            void* step_before = nullptr;
            memcpy(&step_before, &api.step, sizeof(void*));

            copy_fixture_file(bad_abi_src, live_path);
            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_ERR_ABI_MISMATCH, summa_hot_reload_poll(mod));
            SUMMA_TEST_ASSERT(strlen(summa_hot_reload_last_error(mod)) > 0u);

            void* step_after = nullptr;
            memcpy(&step_after, &api.step, sizeof(void*));
            SUMMA_TEST_ASSERT_EQ(step_before, step_after);
            SUMMA_TEST_ASSERT_EQ((uint64_t)1u, summa_hot_reload_generation(mod));
            SUMMA_TEST_ASSERT_EQ((size_t)0u, state.before_unload_calls);
            SUMMA_TEST_ASSERT_EQ((size_t)1u, state.after_load_calls);
            SUMMA_TEST_ASSERT_EQ_STR("v1", api.name());
            SUMMA_TEST_ASSERT_EQ(5, api.step(&state.accumulator, 2));
        }
    }
}

void test_hot_reload_rollback_on_missing_required_symbol() {
    char v1_src[512]      = {};
    char partial_src[512] = {};
    resolve_fixture_path("libmod_v1.so", v1_src, sizeof(v1_src));
    resolve_fixture_path("libmod_missing_sym.so", partial_src, sizeof(partial_src));

    SCOPED_TEMP_DIR(tmp) {
        char live_path[640] = {};
        snprintf(live_path, sizeof(live_path), "%s/live.so", tmp->path);
        copy_fixture_file(v1_src, live_path);

        test_mod_api_t           api    = {};
        SummaHotReloadSymbolSpec syms[] = {
            SUMMA_HOT_RELOAD_SYMBOL("mod_step", &api.step),
            SUMMA_HOT_RELOAD_SYMBOL("mod_name", &api.name),
        };
        SummaHotReloadConfig cfg = {
            .path         = live_path,
            .abi_symbol   = "mod_abi_version",
            .expected_abi = 1u,
            .symbols      = syms,
            .symbol_count = 2u,
        };

        SCOPED_MODULE(mod, summa_hot_reload_make(&cfg)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_OK, summa_hot_reload_load(mod));

            copy_fixture_file(partial_src, live_path);
            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_ERR_SYMBOL, summa_hot_reload_poll(mod));
            SUMMA_TEST_ASSERT_EQ((uint64_t)1u, summa_hot_reload_generation(mod));
            SUMMA_TEST_ASSERT_NOT_NULL(api.step);
            SUMMA_TEST_ASSERT_EQ_STR("v1", api.name());
        }
    }
}

void test_hot_reload_rollback_on_empty_or_missing_file() {
    char v1_src[512] = {};
    resolve_fixture_path("libmod_v1.so", v1_src, sizeof(v1_src));

    SCOPED_TEMP_DIR(tmp) {
        char live_path[640] = {};
        snprintf(live_path, sizeof(live_path), "%s/live.so", tmp->path);
        copy_fixture_file(v1_src, live_path);

        test_mod_api_t           api    = {};
        SummaHotReloadSymbolSpec syms[] = {SUMMA_HOT_RELOAD_SYMBOL("mod_name", &api.name)};
        SummaHotReloadConfig     cfg    = {
            .path         = live_path,
            .symbols      = syms,
            .symbol_count = 1u,
        };

        SCOPED_MODULE(mod, summa_hot_reload_make(&cfg)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_OK, summa_hot_reload_load(mod));

            FILE* trunc = fopen(live_path, "wb");
            SUMMA_TEST_ASSERT_NOT_NULL(trunc);
            fclose(trunc);
            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_ERR_IO, summa_hot_reload_poll(mod));
            SUMMA_TEST_ASSERT(summa_hot_reload_is_loaded(mod));
            SUMMA_TEST_ASSERT_EQ_STR("v1", api.name());

            FILE* bad = fopen(live_path, "wb");
            SUMMA_TEST_ASSERT_NOT_NULL(bad);
            fputs("not-a-valid-shared-object-binary", bad);
            fclose(bad);
            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_ERR_OPEN, summa_hot_reload_poll(mod));
            SUMMA_TEST_ASSERT(summa_hot_reload_is_loaded(mod));
            SUMMA_TEST_ASSERT_EQ_STR("v1", api.name());

            SUMMA_TEST_ASSERT_EQ(0, remove(live_path));
            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_ERR_IO, summa_hot_reload_poll(mod));
            SUMMA_TEST_ASSERT(summa_hot_reload_is_loaded(mod));
            SUMMA_TEST_ASSERT_EQ_STR("v1", api.name());
        }
    }
}

void test_hot_reload_optional_symbol_and_manual_resolve() {
    char partial_src[512] = {};
    resolve_fixture_path("libmod_missing_sym.so", partial_src, sizeof(partial_src));

    SCOPED_TEMP_DIR(tmp) {
        char live_path[640] = {};
        snprintf(live_path, sizeof(live_path), "%s/live.so", tmp->path);
        copy_fixture_file(partial_src, live_path);

        test_mod_api_t           api    = {};
        SummaHotReloadSymbolSpec syms[] = {
            SUMMA_HOT_RELOAD_SYMBOL("mod_name", &api.name),
            SUMMA_HOT_RELOAD_OPTIONAL_SYMBOL("mod_extra", &api.extra),
        };
        SummaHotReloadConfig cfg = {
            .path         = live_path,
            .abi_symbol   = "mod_abi_version",
            .expected_abi = 1u,
            .symbols      = syms,
            .symbol_count = 2u,
        };

        SCOPED_MODULE(mod, summa_hot_reload_make(&cfg)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_OK, summa_hot_reload_load(mod));
            SUMMA_TEST_ASSERT_NOT_NULL(api.name);
            SUMMA_TEST_ASSERT_EQ_STR("partial", api.name());
            SUMMA_TEST_ASSERT_NULL(api.extra);

            const char* (*manual_name)(void) = nullptr;
            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_OK, SUMMA_HOT_RELOAD_RESOLVE(mod, "mod_name", &manual_name));
            SUMMA_TEST_ASSERT_NOT_NULL(manual_name);
            SUMMA_TEST_ASSERT_EQ_STR("partial", manual_name());

            int (*missing_fn)(void) = nullptr;
            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_ERR_SYMBOL,
                                 SUMMA_HOT_RELOAD_RESOLVE(mod, "does_not_exist", &missing_fn));
            SUMMA_TEST_ASSERT_NULL(missing_fn);
        }
    }
}

void test_hot_reload_unload_clears_slots_and_staged_file() {
    char v1_src[512] = {};
    resolve_fixture_path("libmod_v1.so", v1_src, sizeof(v1_src));

    SCOPED_TEMP_DIR(tmp) {
        char live_path[640] = {};
        snprintf(live_path, sizeof(live_path), "%s/live.so", tmp->path);
        copy_fixture_file(v1_src, live_path);

        test_mod_api_t           api    = {};
        test_hook_state_t        state  = {};
        SummaHotReloadSymbolSpec syms[] = {
            SUMMA_HOT_RELOAD_SYMBOL("mod_step", &api.step),
            SUMMA_HOT_RELOAD_SYMBOL("mod_name", &api.name),
        };
        SummaHotReloadConfig cfg = {
            .path             = live_path,
            .symbols          = syms,
            .symbol_count     = 2u,
            .state            = &state,
            .on_before_unload = on_before_unload_hook,
        };

        SCOPED_MODULE(mod, summa_hot_reload_make(&cfg)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_OK, summa_hot_reload_load(mod));
            char staged[640] = {};
            snprintf(staged, sizeof(staged), "%s", summa_hot_reload_staged_path(mod));
            SUMMA_TEST_ASSERT(file_exists(staged));

            summa_hot_reload_unload(mod);
            SUMMA_TEST_ASSERT(!summa_hot_reload_is_loaded(mod));
            SUMMA_TEST_ASSERT_NULL(summa_hot_reload_staged_path(mod));
            SUMMA_TEST_ASSERT(!file_exists(staged));
            SUMMA_TEST_ASSERT_NULL(api.step);
            SUMMA_TEST_ASSERT_NULL(api.name);
            SUMMA_TEST_ASSERT_EQ((size_t)1u, state.before_unload_calls);
        }
    }
}

void test_hot_reload_registry_polls_multiple_modules() {
    char v1_src[512]      = {};
    char v2_src[512]      = {};
    char bad_abi_src[512] = {};
    resolve_fixture_path("libmod_v1.so", v1_src, sizeof(v1_src));
    resolve_fixture_path("libmod_v2.so", v2_src, sizeof(v2_src));
    resolve_fixture_path("libmod_bad_abi.so", bad_abi_src, sizeof(bad_abi_src));

    SCOPED_TEMP_DIR(tmp) {
        char path_a[640] = {};
        char path_b[640] = {};
        snprintf(path_a, sizeof(path_a), "%s/mod_a.so", tmp->path);
        snprintf(path_b, sizeof(path_b), "%s/mod_b.so", tmp->path);
        copy_fixture_file(v1_src, path_a);
        copy_fixture_file(v1_src, path_b);

        test_mod_api_t           api_a    = {};
        test_mod_api_t           api_b    = {};
        SummaHotReloadSymbolSpec syms_a[] = {SUMMA_HOT_RELOAD_SYMBOL("mod_name", &api_a.name)};
        SummaHotReloadSymbolSpec syms_b[] = {SUMMA_HOT_RELOAD_SYMBOL("mod_name", &api_b.name)};

        SummaHotReloadConfig cfg_a = {
            .path         = path_a,
            .abi_symbol   = "mod_abi_version",
            .expected_abi = 1u,
            .symbols      = syms_a,
            .symbol_count = 1u,
        };
        SummaHotReloadConfig cfg_b = {
            .path         = path_b,
            .abi_symbol   = "mod_abi_version",
            .expected_abi = 1u,
            .symbols      = syms_b,
            .symbol_count = 1u,
        };

        SCOPED_REGISTRY(reg, summa_hot_reload_registry_make(true)) {
            SummaHotReloadModule mod_a = summa_hot_reload_make(&cfg_a);
            SummaHotReloadModule mod_b = summa_hot_reload_make(&cfg_b);
            SUMMA_TEST_ASSERT(summa_hot_reload_registry_add(reg, mod_a));
            SUMMA_TEST_ASSERT(summa_hot_reload_registry_add(reg, mod_b));
            SUMMA_TEST_ASSERT(!summa_hot_reload_registry_add(reg, mod_a));
            SUMMA_TEST_ASSERT_EQ((size_t)2u, summa_hot_reload_registry_count(reg));

            size_t reloaded = 0u;
            size_t errors   = 0u;
            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_OK, summa_hot_reload_registry_poll_all(reg, &reloaded, &errors));
            SUMMA_TEST_ASSERT_EQ((size_t)2u, reloaded);
            SUMMA_TEST_ASSERT_EQ((size_t)0u, errors);
            SUMMA_TEST_ASSERT_EQ_STR("v1", api_a.name());
            SUMMA_TEST_ASSERT_EQ_STR("v1", api_b.name());

            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_OK, summa_hot_reload_registry_poll_all(reg, &reloaded, &errors));
            SUMMA_TEST_ASSERT_EQ((size_t)0u, reloaded);
            SUMMA_TEST_ASSERT_EQ((size_t)0u, errors);

            copy_fixture_file(v2_src, path_a);
            copy_fixture_file(bad_abi_src, path_b);
            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_ERR_ABI_MISMATCH,
                                 summa_hot_reload_registry_poll_all(reg, &reloaded, &errors));
            SUMMA_TEST_ASSERT_EQ((size_t)1u, reloaded);
            SUMMA_TEST_ASSERT_EQ((size_t)1u, errors);
            SUMMA_TEST_ASSERT_EQ_STR("v2", api_a.name());
            SUMMA_TEST_ASSERT_EQ_STR("v1", api_b.name());

            summa_hot_reload_registry_unload_all(reg);
            SUMMA_TEST_ASSERT_NULL(api_a.name);
            SUMMA_TEST_ASSERT_NULL(api_b.name);
        }
    }
}

void test_hot_reload_custom_staging_dir() {
    char v1_src[512] = {};
    resolve_fixture_path("libmod_v1.so", v1_src, sizeof(v1_src));

    SCOPED_TEMP_DIR(src_dir)
    SCOPED_TEMP_DIR(stage_dir) {
        char live_path[640] = {};
        snprintf(live_path, sizeof(live_path), "%s/live.so", src_dir->path);
        copy_fixture_file(v1_src, live_path);

        test_mod_api_t           api    = {};
        SummaHotReloadSymbolSpec syms[] = {SUMMA_HOT_RELOAD_SYMBOL("mod_name", &api.name)};
        SummaHotReloadConfig     cfg    = {
            .path         = live_path,
            .staging_dir  = stage_dir->path,
            .abi_symbol   = "mod_abi_version",
            .expected_abi = 1u,
            .symbols      = syms,
            .symbol_count = 1u,
        };

        SCOPED_MODULE(mod, summa_hot_reload_make(&cfg)) {
            SUMMA_TEST_ASSERT_EQ(SUMMA_HOT_RELOAD_OK, summa_hot_reload_load(mod));
            const char* staged = summa_hot_reload_staged_path(mod);
            SUMMA_TEST_ASSERT_NOT_NULL(staged);
            SUMMA_TEST_ASSERT(strncmp(staged, stage_dir->path, strlen(stage_dir->path)) == 0);
            SUMMA_TEST_ASSERT(file_exists(staged));
            SUMMA_TEST_ASSERT_EQ_STR("v1", api.name());
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("hot_reload", argc, argv);
    SUMMA_TEST_RUN(test_hot_reload_initial_load_and_call);
    SUMMA_TEST_RUN(test_hot_reload_poll_unchanged);
    SUMMA_TEST_RUN(test_hot_reload_live_reload_and_hooks);
    SUMMA_TEST_RUN(test_hot_reload_rollback_on_abi_mismatch);
    SUMMA_TEST_RUN(test_hot_reload_rollback_on_missing_required_symbol);
    SUMMA_TEST_RUN(test_hot_reload_rollback_on_empty_or_missing_file);
    SUMMA_TEST_RUN(test_hot_reload_optional_symbol_and_manual_resolve);
    SUMMA_TEST_RUN(test_hot_reload_unload_clears_slots_and_staged_file);
    SUMMA_TEST_RUN(test_hot_reload_registry_polls_multiple_modules);
    SUMMA_TEST_RUN(test_hot_reload_custom_staging_dir);
    return summa_test_end();
}
