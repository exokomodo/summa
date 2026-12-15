/* Benchmark for summa/arena bump allocation, sprintf, and fixed-size pool vs malloc/free. */

#define SUMMA_ARENA_IMPLEMENTATION
#include <summa/arena/arena.h>

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double elapsed_ms(const struct timespec start, const struct timespec end) {
    const double s  = (double)(end.tv_sec - start.tv_sec) * 1000.0;
    const double ns = (double)(end.tv_nsec - start.tv_nsec) / 1000000.0;
    return s + ns;
}

static char* malloc_sprintf(const char* prefix, size_t idx) {
    const int needed = snprintf(nullptr, 0u, "%s/%zu/%zu", prefix, idx, idx * 3u);
    if (needed < 0) {
        return nullptr;
    }
    const size_t size = (size_t)needed + 1u;
    char* const  buf  = (char*)malloc(size);
    if (buf == nullptr) {
        return nullptr;
    }
    snprintf(buf, size, "%s/%zu/%zu", prefix, idx, idx * 3u);
    return buf;
}

static void print_help(const char* const argv0) {
    printf("Usage: %s [--iterations N] [--help]\n", argv0);
    printf("Benchmarks SummaArena small bursts, sprintf, and SummaPool churn vs malloc/free.\n");
}

int main(int argc, char** argv) {
    size_t iterations = 200u;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_help(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--iterations") == 0 && i + 1 < argc) {
            iterations = (size_t)strtoull(argv[++i], nullptr, 10);
            if (iterations == 0u) {
                iterations = 1u;
            }
        }
    }

    enum {
        BURST_COUNT   = 4096,
        SPRINTF_COUNT = 1024,
        POOL_COUNT    = 2048,
    };

    SummaArena* arena = summa_arena_create(65536u);
    SummaPool*  pool  = summa_pool_create(64u, 16u, 256u);
    void**      ptrs  = (void**)calloc((size_t)BURST_COUNT, sizeof(void*));
    char**      strs  = (char**)calloc((size_t)SPRINTF_COUNT, sizeof(char*));
    if (arena == nullptr || pool == nullptr || ptrs == nullptr || strs == nullptr) {
        fprintf(stderr, "setup failed\n");
        free(strs);
        free(ptrs);
        summa_pool_free(pool);
        summa_arena_free(arena);
        return 1;
    }

    volatile uint64_t sink = 0u;
    struct timespec   t0, t1;

    /* Warm up arena blocks once before measuring frame reuse. */
    for (size_t j = 0u; j < BURST_COUNT; j++) {
        uint8_t* p = (uint8_t*)summa_arena_alloc(arena, 32u);
        p[0]       = (uint8_t)j;
    }
    summa_arena_reset(arena);

    timespec_get(&t0, TIME_UTC);
    for (size_t it = 0u; it < iterations; it++) {
        for (size_t j = 0u; j < BURST_COUNT; j++) {
            uint8_t* p = (uint8_t*)summa_arena_alloc(arena, 32u);
            p[0]       = (uint8_t)(it + j);
            sink += p[0];
        }
        summa_arena_reset(arena);
    }
    timespec_get(&t1, TIME_UTC);
    const double arena_burst_ms = elapsed_ms(t0, t1) / (double)iterations;

    timespec_get(&t0, TIME_UTC);
    for (size_t it = 0u; it < iterations; it++) {
        for (size_t j = 0u; j < BURST_COUNT; j++) {
            uint8_t* p = (uint8_t*)malloc(32u);
            p[0]       = (uint8_t)(it + j);
            sink += p[0];
            ptrs[j] = p;
        }
        for (size_t j = 0u; j < BURST_COUNT; j++) {
            free(ptrs[j]);
        }
    }
    timespec_get(&t1, TIME_UTC);
    const double malloc_burst_ms = elapsed_ms(t0, t1) / (double)iterations;

    timespec_get(&t0, TIME_UTC);
    for (size_t it = 0u; it < iterations; it++) {
        for (size_t j = 0u; j < SPRINTF_COUNT; j++) {
            char* s = summa_arena_sprintf(arena, "node/%zu/%zu", j, j * 3u);
            sink += (uint8_t)s[0];
        }
        summa_arena_reset(arena);
    }
    timespec_get(&t1, TIME_UTC);
    const double arena_sprintf_ms = elapsed_ms(t0, t1) / (double)iterations;

    timespec_get(&t0, TIME_UTC);
    for (size_t it = 0u; it < iterations; it++) {
        for (size_t j = 0u; j < SPRINTF_COUNT; j++) {
            char* s = malloc_sprintf("node", j);
            sink += (uint8_t)s[0];
            strs[j] = s;
        }
        for (size_t j = 0u; j < SPRINTF_COUNT; j++) {
            free(strs[j]);
        }
    }
    timespec_get(&t1, TIME_UTC);
    const double malloc_sprintf_ms = elapsed_ms(t0, t1) / (double)iterations;

    /* Warm up pool slabs once before churn loop. */
    for (size_t j = 0u; j < POOL_COUNT; j++) {
        ptrs[j] = summa_pool_alloc(pool);
    }
    summa_pool_reset(pool);

    timespec_get(&t0, TIME_UTC);
    for (size_t it = 0u; it < iterations; it++) {
        for (size_t j = 0u; j < POOL_COUNT; j++) {
            uint64_t* slot = (uint64_t*)summa_pool_alloc(pool);
            *slot          = (uint64_t)(it + j);
            ptrs[j]        = slot;
        }
        for (size_t j = 0u; j < POOL_COUNT; j += 2u) {
            summa_pool_release(pool, ptrs[j]);
        }
        for (size_t j = 0u; j < POOL_COUNT; j += 2u) {
            uint64_t* slot = (uint64_t*)summa_pool_alloc(pool);
            *slot          = (uint64_t)(it ^ j);
            sink += *slot;
            ptrs[j] = slot;
        }
        summa_pool_reset(pool);
    }
    timespec_get(&t1, TIME_UTC);
    const double pool_churn_ms = elapsed_ms(t0, t1) / (double)iterations;

    timespec_get(&t0, TIME_UTC);
    for (size_t it = 0u; it < iterations; it++) {
        for (size_t j = 0u; j < POOL_COUNT; j++) {
            uint64_t* slot = (uint64_t*)malloc(64u);
            *slot          = (uint64_t)(it + j);
            ptrs[j]        = slot;
        }
        for (size_t j = 0u; j < POOL_COUNT; j += 2u) {
            free(ptrs[j]);
        }
        for (size_t j = 0u; j < POOL_COUNT; j += 2u) {
            uint64_t* slot = (uint64_t*)malloc(64u);
            *slot          = (uint64_t)(it ^ j);
            sink += *slot;
            ptrs[j] = slot;
        }
        for (size_t j = 0u; j < POOL_COUNT; j++) {
            free(ptrs[j]);
        }
    }
    timespec_get(&t1, TIME_UTC);
    const double malloc_churn_ms = elapsed_ms(t0, t1) / (double)iterations;

    printf("arena/small_burst   count=%d  ms/iter=%.4f\n", BURST_COUNT, arena_burst_ms);
    printf("malloc/small_burst  count=%d  ms/iter=%.4f\n", BURST_COUNT, malloc_burst_ms);
    printf("arena/sprintf       count=%d  ms/iter=%.4f\n", SPRINTF_COUNT, arena_sprintf_ms);
    printf("malloc/sprintf      count=%d  ms/iter=%.4f\n", SPRINTF_COUNT, malloc_sprintf_ms);
    printf("pool/churn          count=%d  ms/iter=%.4f\n", POOL_COUNT, pool_churn_ms);
    printf("malloc/pool_churn   count=%d  ms/iter=%.4f\n", POOL_COUNT, malloc_churn_ms);
    (void)sink;

    free(strs);
    free(ptrs);
    summa_pool_free(pool);
    summa_arena_free(arena);
    return 0;
}
