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
#define SUMMA_STATS_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/stats/stats.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

static uint64_t xorshift64(uint64_t* state) {
    uint64_t x = *state;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    *state = x;
    return x;
}

int main(int argc, char** argv) {
    int iterations = 1000;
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

    enum {
        N = 1000
    };
    double   xs[N];
    double   ys[N];
    uint64_t rng = 0x9e3779b97f4a7c15ULL;
    for (size_t i = 0u; i < N; ++i) {
        xs[i] = (double)(xorshift64(&rng) & 0xffffu) / 256.0;
        ys[i] = 0.7 * xs[i] + (double)(xorshift64(&rng) & 0x3fffu) / 256.0;
    }

    volatile double sink = 0.0;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaStatsOnline s;
        summa_stats_online_init(&s);
        if (summa_stats_online_push_slice(&s, xs, N) == SUMMA_STATS_OK) {
            double k = 0.0;
            (void)summa_stats_online_kurtosis(&s, &k);
            sink += k;
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "stats-online", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaStatsSummary sum;
        if (summa_stats_summarize(xs, N, &sum) == SUMMA_STATS_OK) {
            sink += sum.iqr;
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "stats-summarize", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        double rho = 0.0;
        if (summa_stats_spearman(xs, ys, N, &rho) == SUMMA_STATS_OK) {
            sink += rho;
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "stats-spearman", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaStatsHistogram h;
        if (summa_stats_histogram_build(xs, N, 20u, &h) == SUMMA_STATS_OK) {
            sink += (double)h.counts[0];
            summa_stats_histogram_free(&h);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "stats-histogram", iterations, summa_stopwatch_elapsed_ms(&sw));

    (void)sink;
    return 0;
}
