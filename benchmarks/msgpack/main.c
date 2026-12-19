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
#define SUMMA_MSGPACK_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/msgpack/msgpack.h>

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

    SummaMsgpackValue doc = summa_msgpack_map();
    SummaMsgpackValue k = {0}, v = {0};
    summa_msgpack_cstr("id", &k);
    summa_msgpack_map_set(&doc, k, summa_msgpack_uint(123456u));
    summa_msgpack_cstr("name", &k);
    summa_msgpack_cstr("summa-msgpack-bench", &v);
    summa_msgpack_map_set(&doc, k, v);
    summa_msgpack_cstr("ok", &k);
    summa_msgpack_map_set(&doc, k, summa_msgpack_bool(true));
    summa_msgpack_cstr("ts", &k);
    summa_msgpack_timestamp(1700000000LL, 500000u, &v);
    summa_msgpack_map_set(&doc, k, v);
    SummaMsgpackValue arr = summa_msgpack_array();
    for (int i = 0; i < 8; ++i) {
        summa_msgpack_array_push(&arr, summa_msgpack_float64((double)i * 1.25));
    }
    summa_msgpack_cstr("samples", &k);
    summa_msgpack_map_set(&doc, k, arr);

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaMsgpackWriter w;
        summa_msgpack_writer_init(&w);
        summa_msgpack_write_map_header(&w, 3u);
        summa_msgpack_write_cstr(&w, "id");
        summa_msgpack_write_uint(&w, (uint64_t)i);
        summa_msgpack_write_cstr(&w, "ok");
        summa_msgpack_write_bool(&w, true);
        summa_msgpack_write_cstr(&w, "v");
        summa_msgpack_write_float64(&w, 3.14159);
        sink += w.buf.len;
        summa_msgpack_writer_free(&w);
    }
    printf("%-18s %8d iters  %8.2f ms\n", "msgpack-stream-enc", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaMsgpackBuffer buf = {0};
        if (summa_msgpack_encode(&doc, &buf) == SUMMA_MSGPACK_OK) {
            sink += buf.len;
            summa_msgpack_buffer_free(&buf);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "msgpack-dom-encode", iterations, summa_stopwatch_elapsed_ms(&sw));

    SummaMsgpackBuffer encoded = {0};
    summa_msgpack_encode(&doc, &encoded);

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaMsgpackValue dec = {0};
        if (summa_msgpack_decode(encoded.data, encoded.len, &dec, nullptr) == SUMMA_MSGPACK_OK) {
            sink += dec.as.map.count;
            summa_msgpack_value_free(&dec);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "msgpack-dom-decode", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        sink += summa_msgpack_validate(encoded.data, encoded.len) ? 1u : 0u;
    }
    printf("%-18s %8d iters  %8.2f ms\n", "msgpack-validate", iterations, summa_stopwatch_elapsed_ms(&sw));

    summa_msgpack_buffer_free(&encoded);
    summa_msgpack_value_free(&doc);
    (void)sink;
    return 0;
}
