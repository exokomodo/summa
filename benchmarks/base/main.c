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
#define SUMMA_BASE_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/base/base.h>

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

    uint8_t payload[64];
    for (size_t i = 0u; i < sizeof(payload); ++i) {
        payload[i] = (uint8_t)(i * 37u + 13u);
    }

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaBaseBuffer e = {0}, d = {0};
        if (summa_base64_encode(payload, sizeof(payload), SUMMA_BASE64_STD, &e) == SUMMA_BASE_OK &&
            summa_base64_decode((const char*)e.data, e.len, SUMMA_BASE64_STRICT_PAD, &d) == SUMMA_BASE_OK) {
            sink += d.len;
        }
        summa_base_buffer_free(&d);
        summa_base_buffer_free(&e);
    }
    printf("%-18s %8d iters  %8.2f ms\n", "base64-codec", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaBaseBuffer e = {0}, d = {0};
        if (summa_base32_encode(payload, sizeof(payload), SUMMA_BASE32_STANDARD, true, &e) == SUMMA_BASE_OK &&
            summa_base32_decode((const char*)e.data, e.len, SUMMA_BASE32_STANDARD, &d) == SUMMA_BASE_OK) {
            sink += d.len;
        }
        summa_base_buffer_free(&d);
        summa_base_buffer_free(&e);
    }
    printf("%-18s %8d iters  %8.2f ms\n", "base32-codec", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaBaseBuffer e = {0}, d = {0};
        if (summa_base58_encode(payload, 32u, &e) == SUMMA_BASE_OK &&
            summa_base58_decode((const char*)e.data, e.len, &d) == SUMMA_BASE_OK) {
            sink += d.len;
        }
        summa_base_buffer_free(&d);
        summa_base_buffer_free(&e);
    }
    printf("%-18s %8d iters  %8.2f ms\n", "base58-codec", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaBaseBuffer e = {0}, d = {0};
        if (summa_z85_encode(payload, sizeof(payload), &e) == SUMMA_BASE_OK &&
            summa_z85_decode((const char*)e.data, e.len, &d) == SUMMA_BASE_OK) {
            sink += d.len;
        }
        summa_base_buffer_free(&d);
        summa_base_buffer_free(&e);
    }
    printf("%-18s %8d iters  %8.2f ms\n", "z85-codec", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaBaseBuffer e = {0}, d = {0};
        char            hrp[16];
        if (summa_bech32_encode("bc", payload, 20u, SUMMA_BECH32_M, &e) == SUMMA_BASE_OK &&
            summa_bech32_decode((const char*)e.data, e.len, hrp, sizeof(hrp), &d, nullptr) == SUMMA_BASE_OK) {
            sink += d.len;
        }
        summa_base_buffer_free(&d);
        summa_base_buffer_free(&e);
    }
    printf("%-18s %8d iters  %8.2f ms\n", "bech32m-codec", iterations, summa_stopwatch_elapsed_ms(&sw));

    (void)sink;
    return 0;
}
