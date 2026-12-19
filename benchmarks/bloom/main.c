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
#define SUMMA_BLOOM_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/bloom/bloom.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int iterations = 100000;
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

    SummaBloomFilter bf = {0};
    if (summa_bloom_init(&bf, (size_t)iterations, 0.01, 42u) != SUMMA_BLOOM_OK) {
        return 1;
    }
    SummaHyperLogLog hll = {0};
    if (summa_hll_init(&hll, 12u, 42u) != SUMMA_BLOOM_OK) {
        summa_bloom_free(&bf);
        return 1;
    }
    SummaCountMinSketch cms = {0};
    if (summa_cms_init(&cms, 0.001, 0.01, 42u) != SUMMA_BLOOM_OK) {
        summa_hll_free(&hll);
        summa_bloom_free(&bf);
        return 1;
    }

    volatile uint64_t sink = 0u;

    SummaStopwatch sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        uint64_t k = (uint64_t)i;
        summa_bloom_add(&bf, &k, sizeof(k));
    }
    printf("%-18s %8d iters  %8.2f ms\n", "bloom-add", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        uint64_t k = (uint64_t)i;
        sink += summa_bloom_contains(&bf, &k, sizeof(k)) ? 1u : 0u;
    }
    printf("%-18s %8d iters  %8.2f ms\n", "bloom-contains", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        uint64_t k = (uint64_t)i;
        summa_hll_add(&hll, &k, sizeof(k));
    }
    printf("%-18s %8d iters  %8.2f ms\n", "hll-add", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        uint64_t k = (uint64_t)i;
        summa_cms_add(&cms, &k, sizeof(k), 1u);
        sink += summa_cms_query(&cms, &k, sizeof(k));
    }
    printf("%-18s %8d iters  %8.2f ms\n", "cms-add-query", iterations, summa_stopwatch_elapsed_ms(&sw));

    summa_cms_free(&cms);
    summa_hll_free(&hll);
    summa_bloom_free(&bf);
    (void)sink;
    return 0;
}
