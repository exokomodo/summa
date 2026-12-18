#define SUMMA_TIME_IMPLEMENTATION
#include <summa/time/time.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int iterations = 100000;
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

    volatile int64_t sink = 0;

    SummaStopwatch sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        int32_t y = 0;
        uint8_t m = 0u, d = 0u;
        int64_t days = summa_time_days_from_civil(2024 + (i & 3), 2u, 28u);
        summa_time_civil_from_days(days, &y, &m, &d);
        sink += y;
    }
    double ms = summa_stopwatch_elapsed_ms(&sw);
    printf("%-20s %8d iters  %8.2f ms\n", "civil-roundtrip", iterations, ms);

    char         rfc_buf[SUMMA_TIME_RFC3339_BUF_SIZE];
    SummaInstant sample = {.sec = 1734500000, .nsec = 123456789};
    sw                  = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i)
        sink += (int64_t)summa_time_format_rfc3339(sample, -28800, 6u, rfc_buf, sizeof(rfc_buf));
    ms = summa_stopwatch_elapsed_ms(&sw);
    printf("%-20s %8d iters  %8.2f ms\n", "rfc3339-format", iterations, ms);

    const char* rfc_in  = "2026-12-18T06:30:45.123456Z";
    size_t      rfc_len = strlen(rfc_in);
    sw                  = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaInstant out = {0};
        (void)summa_time_parse_rfc3339(rfc_in, rfc_len, &out, nullptr);
        sink += out.sec;
    }
    ms = summa_stopwatch_elapsed_ms(&sw);
    printf("%-20s %8d iters  %8.2f ms\n", "rfc3339-parse", iterations, ms);

    char http_buf[SUMMA_TIME_HTTP_DATE_BUF_SIZE];
    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i)
        sink += (int64_t)summa_time_format_http_date(sample, http_buf, sizeof(http_buf));
    ms = summa_stopwatch_elapsed_ms(&sw);
    printf("%-20s %8d iters  %8.2f ms\n", "http-date-format", iterations, ms);

    const char* hd_in  = "Sun, 06 Nov 1994 08:49:37 GMT";
    size_t      hd_len = strlen(hd_in);
    sw                 = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaInstant out = {0};
        (void)summa_time_parse_http_date(hd_in, hd_len, &out);
        sink += out.sec;
    }
    ms = summa_stopwatch_elapsed_ms(&sw);
    printf("%-20s %8d iters  %8.2f ms\n", "http-date-parse", iterations, ms);

    const char* dur_in  = "2h15m30.25s";
    size_t      dur_len = strlen(dur_in);
    sw                  = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaDuration out = {0};
        (void)summa_duration_parse(dur_in, dur_len, &out);
        sink += out.sec;
    }
    ms = summa_stopwatch_elapsed_ms(&sw);
    printf("%-20s %8d iters  %8.2f ms  (sink=%lld)\n", "duration-parse", iterations, ms, (long long)sink);
    return 0;
}
