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
#define SUMMA_SEMVER_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/semver/semver.h>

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

    static const char VER[]   = "2.4.1-beta.12+exp.sha.5114f85";
    static const char RANGE[] = ">=1.0.0 <2.0.0 || ^2.3.0";

    SummaSemver       base = {0};
    SummaSemverRange* rng  = nullptr;
    (void)summa_semver_parse_cstr(VER, &base);
    (void)summa_semver_range_parse(RANGE, strlen(RANGE), &rng);

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaSemver v = {0};
        if (summa_semver_parse(VER, strlen(VER), &v) == SUMMA_SEMVER_OK) {
            sink += (size_t)v.major;
            summa_semver_free(&v);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "semver-parse", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        sink += summa_semver_range_satisfies_ex(rng, &base, true) ? 1u : 0u;
    }
    printf("%-18s %8d iters  %8.2f ms\n", "semver-satisfies", iterations, summa_stopwatch_elapsed_ms(&sw));

    summa_semver_range_free(rng);
    summa_semver_free(&base);
    (void)sink;
    return 0;
}
