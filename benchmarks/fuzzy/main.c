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
#define SUMMA_FUZZY_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/fuzzy/fuzzy.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int iterations = 10000;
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

    static const char PAT[]  = "fzsh";
    static const char TEXT[] = "include/summa/fuzzy/fuzzy_scheme.h";

    volatile int32_t sink = 0;
    SummaStopwatch   sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaFuzzyMatch m = {0};
        if (summa_fuzzy_match(PAT, strlen(PAT), TEXT, strlen(TEXT), nullptr, &m) == SUMMA_FUZZY_OK) {
            sink += m.score;
            summa_fuzzy_match_free(&m);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "fuzzy-match", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        size_t d = 0u;
        if (summa_fuzzy_levenshtein("levenshtein", 11u, "frankenstein", 12u, &d) == SUMMA_FUZZY_OK) {
            sink += (int32_t)d;
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "fuzzy-levenshtein", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        sink += (int32_t)(summa_fuzzy_jaro_winkler("MARTHA", 6u, "MARHTA", 6u) * 100.0);
    }
    printf("%-18s %8d iters  %8.2f ms\n", "fuzzy-jaro-wink", iterations, summa_stopwatch_elapsed_ms(&sw));

    (void)sink;
    return 0;
}
