/* Benchmark for summa/regex PikeVM literal scan, alternation+captures, and ReDoS immunity. */

#define SUMMA_REGEX_IMPLEMENTATION
#include <summa/regex/regex.h>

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

static void print_help(const char* const argv0) {
    printf("Usage: %s [--iterations N] [--help]\n", argv0);
    printf("Benchmarks summa/regex literal scan, alternation+captures, and ReDoS a?^25 a^25.\n");
}

int main(int argc, char** argv) {
    size_t iterations = 200u;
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
        HAYSTACK_BYTES = 65536,
        LOG_LINES      = 128,
        REDOS_N        = 25,
    };

    char* const haystack = (char*)malloc((size_t)HAYSTACK_BYTES + 1u);
    if (!haystack) {
        fprintf(stderr, "setup failed\n");
        return 1;
    }
    memset(haystack, 'x', (size_t)HAYSTACK_BYTES);
    memcpy(haystack + HAYSTACK_BYTES - 12, "needle_token", 12u);
    haystack[HAYSTACK_BYTES] = '\0';

    const char* const sample_line = "[WARN] 2026-12-15 service=auth latency=14ms status=ok\n";
    const size_t      sample_len  = strlen(sample_line);
    const size_t      log_bytes   = sample_len * (size_t)LOG_LINES;
    char* const       log_buf     = (char*)malloc(log_bytes + 1u);
    if (!log_buf) {
        free(haystack);
        fprintf(stderr, "setup failed\n");
        return 1;
    }
    for (size_t i = 0u; i < (size_t)LOG_LINES; i++) {
        memcpy(log_buf + i * sample_len, sample_line, sample_len);
    }
    log_buf[log_bytes] = '\0';

    char pat25[REDOS_N * 3 + 1];
    char txt25[REDOS_N + 1];
    for (int i = 0; i < REDOS_N; i++) {
        pat25[i * 2]           = 'a';
        pat25[i * 2 + 1]       = '?';
        pat25[REDOS_N * 2 + i] = 'a';
        txt25[i]               = 'a';
    }
    pat25[REDOS_N * 3] = '\0';
    txt25[REDOS_N]     = '\0';

    SummaRegexError err    = {};
    SummaRegex*     lit_re = summa_regex_compile("needle_token", SUMMA_REGEX_NONE, &err);
    SummaRegex*     alt_re = summa_regex_compile(
        "\\[(INFO|WARN|ERROR)\\]\\s+(\\d{4}-\\d{2}-\\d{2})\\s+service=(\\w+)", SUMMA_REGEX_NONE, &err);
    SummaRegex* redos_re = summa_regex_compile(pat25, SUMMA_REGEX_NONE, &err);
    if (!lit_re || !alt_re || !redos_re) {
        fprintf(stderr, "compile failed: %s\n", err.message);
        summa_regex_free(redos_re);
        summa_regex_free(alt_re);
        summa_regex_free(lit_re);
        free(log_buf);
        free(haystack);
        return 1;
    }

    volatile size_t sink = 0u;
    struct timespec t0, t1;

    timespec_get(&t0, TIME_UTC);
    for (size_t it = 0u; it < iterations; it++) {
        SummaRegexMatch m = {};
        if (summa_regex_find(lit_re, haystack, (size_t)HAYSTACK_BYTES, nullptr, 0u, &m)) {
            sink += m.start;
        }
    }
    timespec_get(&t1, TIME_UTC);
    const double lit_ms = elapsed_ms(t0, t1) / (double)iterations;

    timespec_get(&t0, TIME_UTC);
    for (size_t it = 0u; it < iterations; it++) {
        sink += summa_regex_find_all(alt_re, log_buf, log_bytes, nullptr, 0u);
    }
    timespec_get(&t1, TIME_UTC);
    const double alt_ms = elapsed_ms(t0, t1) / (double)iterations;

    timespec_get(&t0, TIME_UTC);
    for (size_t it = 0u; it < iterations; it++) {
        SummaRegexMatch m = {};
        if (summa_regex_full_match(redos_re, txt25, (size_t)REDOS_N, nullptr, 0u, &m)) {
            sink += m.end;
        }
    }
    timespec_get(&t1, TIME_UTC);
    const double redos_ms = elapsed_ms(t0, t1) / (double)iterations;

    (void)sink;
    printf("regex/literal_scan   bytes=%zu  ms/iter=%.4f\n", (size_t)HAYSTACK_BYTES, lit_ms);
    printf("regex/alt_captures   bytes=%zu  ms/iter=%.4f\n", log_bytes, alt_ms);
    printf("regex/redos_a25      bytes=%zu  ms/iter=%.4f\n", (size_t)REDOS_N, redos_ms);

    summa_regex_free(redos_re);
    summa_regex_free(alt_re);
    summa_regex_free(lit_re);
    free(log_buf);
    free(haystack);
    return 0;
}
