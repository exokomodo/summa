/* Benchmark for summa/utf8 RFC 3629 validation, counting, decoding, and display width. */

#define SUMMA_UTF8_IMPLEMENTATION
#include <summa/utf8/utf8.h>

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

static double throughput_mb_s(const size_t bytes, const double ms_per_iter) {
    if (ms_per_iter <= 0.0) {
        return 0.0;
    }
    return ((double)bytes / (1024.0 * 1024.0)) / (ms_per_iter / 1000.0);
}

static void print_help(const char* const argv0) {
    printf("Usage: %s [--iterations N] [--help]\n", argv0);
    printf("Benchmarks summa/utf8 validate, count, decode, and display_width throughput.\n");
}

int main(int argc, char** argv) {
    size_t iterations = 500u;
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
        TARGET_BYTES = 65536,
    };

    char* const ascii_buf = (char*)malloc((size_t)TARGET_BYTES + 1u);
    if (!ascii_buf) {
        fprintf(stderr, "setup failed\n");
        return 1;
    }
    for (size_t i = 0u; i < (size_t)TARGET_BYTES; i++) {
        ascii_buf[i] = (char)(' ' + (i % 95u));
    }
    ascii_buf[TARGET_BYTES] = '\0';

    const char* const mixed_chunk = "Hello, caf\xC3\xA9 \xE6\x97\xA5\xE6\x9C\xAC e\xCC\x81 \xF0\x9F\x98\x80! ";
    const size_t      chunk_len   = strlen(mixed_chunk);
    const size_t      chunks      = (size_t)TARGET_BYTES / chunk_len;
    const size_t      mixed_len   = chunks * chunk_len;
    char* const       mixed_buf   = (char*)malloc(mixed_len + 1u);
    if (!mixed_buf) {
        free(ascii_buf);
        fprintf(stderr, "setup failed\n");
        return 1;
    }
    for (size_t i = 0u; i < chunks; i++) {
        memcpy(mixed_buf + i * chunk_len, mixed_chunk, chunk_len);
    }
    mixed_buf[mixed_len] = '\0';

    volatile uint64_t sink = 0u;
    struct timespec   t0, t1;

    timespec_get(&t0, TIME_UTC);
    for (size_t it = 0u; it < iterations; it++) {
        size_t err_off = 0u;
        if (summa_utf8_validate(ascii_buf, (size_t)TARGET_BYTES, &err_off)) {
            sink += err_off;
        }
    }
    timespec_get(&t1, TIME_UTC);
    const double val_ascii_ms = elapsed_ms(t0, t1) / (double)iterations;

    timespec_get(&t0, TIME_UTC);
    for (size_t it = 0u; it < iterations; it++) {
        size_t err_off = 0u;
        if (summa_utf8_validate(mixed_buf, mixed_len, &err_off)) {
            sink += err_off;
        }
    }
    timespec_get(&t1, TIME_UTC);
    const double val_mixed_ms = elapsed_ms(t0, t1) / (double)iterations;

    timespec_get(&t0, TIME_UTC);
    for (size_t it = 0u; it < iterations; it++) {
        bool valid = false;
        sink += summa_utf8_count(mixed_buf, mixed_len, &valid);
    }
    timespec_get(&t1, TIME_UTC);
    const double count_mixed_ms = elapsed_ms(t0, t1) / (double)iterations;

    timespec_get(&t0, TIME_UTC);
    for (size_t it = 0u; it < iterations; it++) {
        size_t   off = 0u;
        uint32_t cp  = 0u;
        uint64_t acc = 0u;
        while (summa_utf8_decode(mixed_buf, mixed_len, &off, &cp)) {
            acc += cp;
        }
        sink += acc;
    }
    timespec_get(&t1, TIME_UTC);
    const double decode_mixed_ms = elapsed_ms(t0, t1) / (double)iterations;

    timespec_get(&t0, TIME_UTC);
    for (size_t it = 0u; it < iterations; it++) {
        sink += summa_utf8_display_width(ascii_buf, (size_t)TARGET_BYTES);
    }
    timespec_get(&t1, TIME_UTC);
    const double width_ascii_ms = elapsed_ms(t0, t1) / (double)iterations;

    timespec_get(&t0, TIME_UTC);
    for (size_t it = 0u; it < iterations; it++) {
        sink += summa_utf8_display_width(mixed_buf, mixed_len);
    }
    timespec_get(&t1, TIME_UTC);
    const double width_mixed_ms = elapsed_ms(t0, t1) / (double)iterations;

    (void)sink;
    printf("utf8/validate_ascii       bytes=%zu  ms/iter=%.4f  throughput=%.1f MB/s\n",
           (size_t)TARGET_BYTES,
           val_ascii_ms,
           throughput_mb_s((size_t)TARGET_BYTES, val_ascii_ms));
    printf("utf8/validate_mixed       bytes=%zu  ms/iter=%.4f  throughput=%.1f MB/s\n",
           mixed_len,
           val_mixed_ms,
           throughput_mb_s(mixed_len, val_mixed_ms));
    printf("utf8/count_mixed          bytes=%zu  ms/iter=%.4f  throughput=%.1f MB/s\n",
           mixed_len,
           count_mixed_ms,
           throughput_mb_s(mixed_len, count_mixed_ms));
    printf("utf8/decode_mixed         bytes=%zu  ms/iter=%.4f  throughput=%.1f MB/s\n",
           mixed_len,
           decode_mixed_ms,
           throughput_mb_s(mixed_len, decode_mixed_ms));
    printf("utf8/display_width_ascii  bytes=%zu  ms/iter=%.4f  throughput=%.1f MB/s\n",
           (size_t)TARGET_BYTES,
           width_ascii_ms,
           throughput_mb_s((size_t)TARGET_BYTES, width_ascii_ms));
    printf("utf8/display_width_mixed  bytes=%zu  ms/iter=%.4f  throughput=%.1f MB/s\n",
           mixed_len,
           width_mixed_ms,
           throughput_mb_s(mixed_len, width_mixed_ms));

    free(mixed_buf);
    free(ascii_buf);
    return 0;
}
