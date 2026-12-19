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
#define SUMMA_QRCODE_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/qrcode/qrcode.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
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

    static const char URL[] = "https://github.com/exokomodo/summa";
    SummaQrCode       base  = {0};
    (void)summa_qr_encode_text(URL, strlen(URL), SUMMA_QR_ECC_MEDIUM, &base);

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaQrCode qr = {0};
        if (summa_qr_encode_text(URL, strlen(URL), SUMMA_QR_ECC_MEDIUM, &qr) == SUMMA_QR_OK) {
            sink += (size_t)qr.size;
            summa_qr_free(&qr);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "qr-encode", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaQrBuffer svg = {0};
        if (summa_qr_to_svg(&base, 4, &svg) == SUMMA_QR_OK) {
            sink += svg.len;
            summa_qr_buffer_free(&svg);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "qr-to-svg", iterations, summa_stopwatch_elapsed_ms(&sw));

    summa_qr_free(&base);
    (void)sink;
    return 0;
}
