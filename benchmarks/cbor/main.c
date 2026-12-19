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
#define SUMMA_CBOR_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/cbor/cbor.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int iterations = 2000;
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

    SummaCborValue doc = summa_cbor_map();
    summa_cbor_map_set_text(&doc, "service", summa_cbor_text("summa-api"));
    summa_cbor_map_set_text(&doc, "port", summa_cbor_uint(8080u));
    summa_cbor_map_set_text(&doc, "ratio", summa_cbor_float(1.5));
    summa_cbor_map_set_text(&doc, "active", summa_cbor_bool(true));
    const uint8_t key[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    summa_cbor_map_set_text(&doc, "token", summa_cbor_bytes(key, sizeof(key)));

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaCborEncodeResult e = summa_cbor_encode(&doc);
        if (e.status == SUMMA_CBOR_OK) {
            sink += e.len;
            summa_cbor_free_encode(&e);
        }
    }
    printf("%-20s %8d iters  %8.2f ms\n", "cbor-encode-det", iterations, summa_stopwatch_elapsed_ms(&sw));

    SummaCborEncodeResult  base   = summa_cbor_encode(&doc);
    SummaCborDecodeOptions strict = summa_cbor_default_decode_options();
    strict.require_deterministic  = true;
    strict.reject_duplicate_keys  = true;

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaCborDecodeResult d = summa_cbor_decode_opts(base.data, base.len, &strict);
        if (d.status == SUMMA_CBOR_OK) {
            sink += summa_cbor_map_len(&d.value);
            summa_cbor_free(&d.value);
        }
    }
    printf("%-20s %8d iters  %8.2f ms\n", "cbor-decode-strict", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        char*  diag = nullptr;
        size_t dlen = 0u;
        if (summa_cbor_to_diagnostic(&doc, &diag, &dlen)) {
            sink += dlen;
            free(diag);
        }
    }
    printf("%-20s %8d iters  %8.2f ms\n", "cbor-diagnostic", iterations, summa_stopwatch_elapsed_ms(&sw));

    summa_cbor_free_encode(&base);
    summa_cbor_free(&doc);
    (void)sink;
    return 0;
}
