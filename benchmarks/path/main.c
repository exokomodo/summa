#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_TIME_IMPLEMENTATION
#define SUMMA_PATH_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/path/path.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int iterations = 5000;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--iterations") == 0 && i + 1 < argc) {
            iterations = atoi(argv[++i]);
            if (iterations <= 0) {
                fprintf(stderr, "error: --iterations must be positive\n");
                return 2;
            }
            continue;
        }
        fprintf(stderr, "unknown option: %s\n", argv[i]);
        print_usage(argv[0]);
        return 2;
    }

    static const char MESSY[] = "/srv/www/app/static/../assets/./img//icons/../../bundle.min.js";
    static const char ROOT[]  = "/srv/www/app";
    static const char REL[]   = "assets/../static/app.js";
    static const char BASE[]  = "/srv/www/app/src/core/engine";
    static const char TGT[]   = "/srv/www/app/assets/textures/ui/panel.png";

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaPathBuffer buf = {0};
        if (summa_path_clean(MESSY, sizeof(MESSY) - 1u, SUMMA_PATH_POSIX, &buf) == SUMMA_PATH_OK) {
            sink += buf.len;
            summa_path_buffer_free(&buf);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "path-clean", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaPathBuffer buf = {0};
        if (summa_path_join_safe(ROOT, sizeof(ROOT) - 1u, REL, sizeof(REL) - 1u, SUMMA_PATH_POSIX, &buf) ==
            SUMMA_PATH_OK) {
            sink += buf.len;
            summa_path_buffer_free(&buf);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "path-join-safe", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaPathBuffer buf = {0};
        if (summa_path_relative(BASE, sizeof(BASE) - 1u, TGT, sizeof(TGT) - 1u, SUMMA_PATH_POSIX, &buf) ==
            SUMMA_PATH_OK) {
            sink += buf.len;
            summa_path_buffer_free(&buf);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "path-relative", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaPathParts parts = {0};
        if (summa_path_split(TGT, sizeof(TGT) - 1u, SUMMA_PATH_POSIX, &parts) == SUMMA_PATH_OK) {
            sink += parts.count;
            summa_path_parts_free(&parts);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "path-split", iterations, summa_stopwatch_elapsed_ms(&sw));

    (void)sink;
    return 0;
}
