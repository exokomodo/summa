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
#define SUMMA_DEFLATE_IMPLEMENTATION
#define SUMMA_TAR_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/tar/tar.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

static bool noop_cb(const SummaTarEntry* entry, const uint8_t* data, size_t size, void* user_ctx) {
    (void)entry;
    (void)data;
    volatile size_t* sink = (volatile size_t*)user_ctx;
    *sink += size;
    return true;
}

int main(int argc, char** argv) {
    int iterations = 200;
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

    SummaTarArchive ar;
    summa_tar_archive_init(&ar);
    uint8_t payload[2048];
    for (size_t i = 0u; i < sizeof(payload); ++i) {
        payload[i] = (uint8_t)('a' + (i % 26u));
    }
    char name[64];
    for (int i = 0; i < 32; ++i) {
        snprintf(name, sizeof(name), "pkg/module_%02d/data.txt", i);
        if (summa_tar_archive_add_file(&ar, name, payload, sizeof(payload), 0644u, 1700000000 + i) != SUMMA_TAR_OK) {
            summa_tar_archive_free(&ar);
            return 1;
        }
    }

    volatile size_t sink = 0u;
    SummaTarBuffer  wire = {0};
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaTarBuffer tmp = {0};
        if (summa_tar_encode(&ar, nullptr, &tmp) == SUMMA_TAR_OK) {
            sink += tmp.len;
            if (i == 0) {
                wire = tmp;
            } else {
                summa_tar_buffer_free(&tmp);
            }
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "tar-encode-ustar", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaTarArchive dec;
        if (summa_tar_decode(wire.data, wire.len, nullptr, &dec) == SUMMA_TAR_OK) {
            sink += summa_tar_archive_count(&dec);
            summa_tar_archive_free(&dec);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "tar-decode-ustar", iterations, summa_stopwatch_elapsed_ms(&sw));

    SummaTarBuffer tgz = {0};
    sw                 = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaTarBuffer tmp = {0};
        if (summa_tar_gz_encode(&ar, nullptr, &tmp) == SUMMA_TAR_OK) {
            sink += tmp.len;
            if (i == 0) {
                tgz = tmp;
            } else {
                summa_tar_buffer_free(&tmp);
            }
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "tar-gz-encode", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaTarArchive dec;
        if (summa_tar_gz_decode(tgz.data, tgz.len, nullptr, &dec) == SUMMA_TAR_OK) {
            sink += summa_tar_archive_count(&dec);
            summa_tar_archive_free(&dec);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "tar-gz-decode", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        (void)summa_tar_read_stream(wire.data, wire.len, nullptr, noop_cb, (void*)&sink);
    }
    printf("%-18s %8d iters  %8.2f ms\n", "tar-stream-read", iterations, summa_stopwatch_elapsed_ms(&sw));

    summa_tar_buffer_free(&tgz);
    summa_tar_buffer_free(&wire);
    summa_tar_archive_free(&ar);
    return 0;
}
