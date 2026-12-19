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
#define SUMMA_PDF_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/pdf/pdf.h>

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

    static const uint8_t RGB[48] = {
        255, 0,   0,   0,   255, 0,  0,  0,  255, 255, 255, 0,  0,   255, 255, 255,
        0,   255, 128, 0,   128, 64, 64, 64, 200, 100, 50,  50, 100, 200, 10,  200,
        10,  220, 220, 220, 100, 0,  0,  0,  100, 0,   0,   0,  100, 255, 128, 0,
    };

    volatile size_t sink = 0u;
    SummaStopwatch  sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaPdfDoc doc;
        summa_pdf_init(&doc);
        (void)summa_pdf_add_page(&doc, SUMMA_PDF_LETTER_WIDTH, SUMMA_PDF_LETTER_HEIGHT, nullptr);
        (void)summa_pdf_rect(&doc, 72.0, 700.0, 200.0, 30.0, true, true);
        (void)summa_pdf_text(&doc, SUMMA_PDF_FONT_HELVETICA, 12.0, 72.0, 660.0, "Benchmark line");
        SummaPdfBuffer buf = {0};
        if (summa_pdf_write(&doc, &buf) == SUMMA_PDF_OK) {
            sink += buf.len;
            summa_pdf_buffer_free(&buf);
        }
        summa_pdf_free(&doc);
    }
    printf("%-18s %8d iters  %8.2f ms\n", "pdf-single-page", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaPdfDoc doc;
        summa_pdf_init(&doc);
        for (int p = 0; p < 5; ++p) {
            (void)summa_pdf_add_page(&doc, SUMMA_PDF_A4_WIDTH, SUMMA_PDF_A4_HEIGHT, nullptr);
            (void)summa_pdf_circle(&doc, 200.0, 400.0, 40.0, true, false);
            (void)summa_pdf_text(&doc, SUMMA_PDF_FONT_TIMES_ROMAN, 11.0, 72.0, 720.0, "Multi-page sample");
        }
        SummaPdfBuffer buf = {0};
        if (summa_pdf_write(&doc, &buf) == SUMMA_PDF_OK) {
            sink += buf.len;
            summa_pdf_buffer_free(&buf);
        }
        summa_pdf_free(&doc);
    }
    printf("%-18s %8d iters  %8.2f ms\n", "pdf-multi-page", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaPdfDoc doc;
        summa_pdf_init(&doc);
        (void)summa_pdf_add_page(&doc, SUMMA_PDF_LETTER_WIDTH, SUMMA_PDF_LETTER_HEIGHT, nullptr);
        size_t id = 0u;
        (void)summa_pdf_add_image_rgb(&doc, 4u, 4u, RGB, &id);
        (void)summa_pdf_draw_image(&doc, id, 100.0, 500.0, 128.0, 128.0);
        SummaPdfBuffer buf = {0};
        if (summa_pdf_write(&doc, &buf) == SUMMA_PDF_OK) {
            sink += buf.len;
            summa_pdf_buffer_free(&buf);
        }
        summa_pdf_free(&doc);
    }
    printf("%-18s %8d iters  %8.2f ms\n", "pdf-image-embed", iterations, summa_stopwatch_elapsed_ms(&sw));

    (void)sink;
    return 0;
}
