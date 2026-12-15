#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_HOT_RELOAD_IMPLEMENTATION
#include <summa/hot_reload/hot_reload.h>

#include <stdio.h>
#include <string.h>

typedef struct {
    int (*step)(int* acc, int delta);
    const char* (*name)(void);
} module_api_t;

int main(int argc, char** argv) {
    if (argc != 2 || strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0) {
        printf("Usage: %s <module.so|.dylib>\n", argv[0]);
        return argc == 2 ? 0 : 1;
    }

    module_api_t             api    = {};
    int                      acc    = 0;
    SummaHotReloadSymbolSpec syms[] = {
        SUMMA_HOT_RELOAD_SYMBOL("mod_step", &api.step),
        SUMMA_HOT_RELOAD_SYMBOL("mod_name", &api.name),
    };
    SummaHotReloadConfig cfg = {
        .path         = argv[1],
        .abi_symbol   = "mod_abi_version",
        .expected_abi = 1u,
        .symbols      = syms,
        .symbol_count = 2u,
    };

    SummaHotReloadModule mod = summa_hot_reload_make(&cfg);
    if (mod == nullptr) {
        fprintf(stderr, "invalid module configuration\n");
        return 1;
    }

    const SummaHotReloadStatus st = summa_hot_reload_load(mod);
    if (st != SUMMA_HOT_RELOAD_OK) {
        fprintf(
            stderr, "load failed (%s): %s\n", summa_hot_reload_status_string(st), summa_hot_reload_last_error(mod));
        summa_hot_reload_free(mod);
        return 1;
    }

    printf("loaded %s (gen=%llu): step=%d\n",
           api.name(),
           (unsigned long long)summa_hot_reload_generation(mod),
           api.step(&acc, 5));

    if (summa_hot_reload_poll(mod) == SUMMA_HOT_RELOAD_UNCHANGED) {
        printf("poll confirmed module is unchanged\n");
    }

    summa_hot_reload_free(mod);
    return 0;
}
