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
#define SUMMA_COLOR_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/color/color.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int iterations = 50000;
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

    SummaColorRgba  a    = summa_color_from_u32_rgb(0x663399u);
    SummaColorRgba  b    = summa_color_from_u32_rgb(0xffa500u);
    volatile double sink = 0.0;

    SummaStopwatch sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaColorRgba c = {0};
        (void)summa_color_parse("#663399cc", 9u, &c);
        sink += c.r;
    }
    printf("%-18s %8d iters  %8.2f ms\n", "color-parse-hex", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaColorRgba r = summa_color_from_oklab(summa_color_to_oklab(a));
        sink += r.g;
    }
    printf("%-18s %8d iters  %8.2f ms\n", "color-oklab-rt", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaColorRgba r = summa_color_from_oklch(summa_color_to_oklch(a));
        sink += r.b;
    }
    printf("%-18s %8d iters  %8.2f ms\n", "color-oklch-rt", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaColorRgba m = summa_color_mix_oklab(a, b, 0.5);
        sink += summa_color_contrast_ratio(m, b);
    }
    printf("%-18s %8d iters  %8.2f ms\n", "color-wcag-mix", iterations, summa_stopwatch_elapsed_ms(&sw));

    (void)sink;
    return 0;
}
