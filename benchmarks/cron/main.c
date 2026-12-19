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
#define SUMMA_CRON_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/cron/cron.h>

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

    static const char EXPR[] = "*/5 9-17 * JAN-DEC MON-FRI";
    static const char FROM[] = "2026-06-12T18:00:00Z";
    SummaCronExpr     ce     = {0};
    int64_t           ts     = 0;
    (void)summa_cron_parse_cstr(EXPR, &ce);
    (void)summa_cron_parse_iso8601(FROM, strlen(FROM), &ts);

    volatile int64_t sink = 0;
    SummaStopwatch   sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaCronExpr tmp = {0};
        if (summa_cron_parse_cstr(EXPR, &tmp) == SUMMA_CRON_OK) {
            sink += (int64_t)tmp.hours;
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "cron-parse", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        int64_t nxt = 0;
        if (summa_cron_next(&ce, ts, &nxt) == SUMMA_CRON_OK) {
            sink += nxt;
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "cron-next", iterations, summa_stopwatch_elapsed_ms(&sw));

    (void)sink;
    return 0;
}
