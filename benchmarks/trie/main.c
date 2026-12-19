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
#define SUMMA_TRIE_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/trie/trie.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

static bool count_visit([[maybe_unused]] const uint8_t* key,
                        [[maybe_unused]] size_t         len,
                        [[maybe_unused]] uint64_t       val,
                        void*                           userdata) {
    *(size_t*)userdata += 1u;
    return true;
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

    static const char* KEYS[] = {
        "/api/v1/auth/login",
        "/api/v1/auth/logout",
        "/api/v1/users/list",
        "/api/v1/users/create",
        "/api/v2/items/search",
        "/api/v2/items/detail",
        "/api/v2/orders/open",
        "/api/v2/orders/close",
        "/assets/img/logo.png",
        "/assets/js/app.js",
        "/assets/css/main.css",
        "/health/live",
        "/health/ready",
        "/metrics/prom",
        "/static/index.html",
        "/static/robots.txt",
    };
    const size_t nkeys = sizeof(KEYS) / sizeof(KEYS[0]);

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaRadixTrie t;
        summa_radix_init(&t);
        for (size_t k = 0u; k < nkeys; ++k) {
            (void)summa_radix_put_cstr(&t, KEYS[k], (uint64_t)k, nullptr);
        }
        sink += summa_radix_count(&t);
        summa_radix_free(&t);
    }
    printf("%-18s %8d iters  %8.2f ms\n", "radix-build", iterations, summa_stopwatch_elapsed_ms(&sw));

    SummaRadixTrie trie;
    summa_radix_init(&trie);
    for (size_t k = 0u; k < nkeys; ++k) {
        (void)summa_radix_put_cstr(&trie, KEYS[k], (uint64_t)k, nullptr);
    }

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations * 10; ++i) {
        uint64_t v = 0u;
        if (summa_radix_get_cstr(&trie, KEYS[(size_t)i % nkeys], &v)) {
            sink += (size_t)v;
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "radix-lookup", iterations * 10, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations * 5; ++i) {
        size_t hits = 0u;
        (void)summa_radix_prefix_search_cstr(&trie, "/api/v2", count_visit, &hits);
        sink += hits;
    }
    printf("%-18s %8d iters  %8.2f ms\n", "radix-prefix", iterations * 5, summa_stopwatch_elapsed_ms(&sw));
    summa_radix_free(&trie);

    SummaAhoCorasick ac;
    summa_ac_init(&ac);
    for (size_t k = 0u; k < nkeys; ++k) {
        (void)summa_ac_add_pattern_cstr(&ac, KEYS[k], nullptr);
    }
    (void)summa_ac_compile(&ac);
    static const char HAYSTACK[] =
        "GET /api/v1/auth/login HTTP/1.1\nGET /assets/js/app.js HTTP/1.1\nGET /api/v2/items/detail HTTP/1.1\n"
        "GET /health/ready HTTP/1.1\nGET /metrics/prom HTTP/1.1\nGET /static/index.html HTTP/1.1\n";

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations * 5; ++i) {
        size_t count = 0u;
        (void)summa_ac_count(&ac, (const uint8_t*)HAYSTACK, sizeof(HAYSTACK) - 1u, &count);
        sink += count;
    }
    printf("%-18s %8d iters  %8.2f ms\n", "ac-scan", iterations * 5, summa_stopwatch_elapsed_ms(&sw));
    summa_ac_free(&ac);

    (void)sink;
    return 0;
}
