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
#define SUMMA_DIFF_IMPLEMENTATION
#include <summa/time/time.h>

#include <summa/diff/diff.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

static char* build_doc(size_t lines, int variant) {
    SummaDiffBuffer buf = {0};
    char            ln[64];
    for (size_t i = 0u; i < lines; ++i) {
        if (variant == 1 && (i % 17u == 3u)) {
            int n = snprintf(ln, sizeof(ln), "line %04zu edited by ours\n", i);
            if (n > 0) {
                (void)summa_diff__buf_append(&buf, ln, (size_t)n);
            }
        } else if (variant == 2 && (i % 19u == 7u)) {
            int n = snprintf(ln, sizeof(ln), "line %04zu edited by theirs\n", i);
            if (n > 0) {
                (void)summa_diff__buf_append(&buf, ln, (size_t)n);
            }
        } else {
            int n = snprintf(ln, sizeof(ln), "line %04zu common payload\n", i);
            if (n > 0) {
                (void)summa_diff__buf_append(&buf, ln, (size_t)n);
            }
        }
    }
    return buf.data;
}

int main(int argc, char** argv) {
    int iterations = 300;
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

    char*  base   = build_doc(200u, 0);
    char*  ours   = build_doc(200u, 1);
    char*  theirs = build_doc(200u, 2);
    size_t blen   = strlen(base);
    size_t olen   = strlen(ours);
    size_t tlen   = strlen(theirs);

    volatile size_t  sink = 0u;
    SummaDiffOptions opt  = summa_diff_options_default();
    SummaStopwatch   sw   = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaDiffScript sc = {0};
        if (summa_diff_lines(base, blen, ours, olen, &opt, &sc) == SUMMA_DIFF_OK) {
            sink += sc.count;
            summa_diff_script_free(&sc);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "diff-myers", iterations, summa_stopwatch_elapsed_ms(&sw));

    opt.algo = SUMMA_DIFF_ALGO_PATIENCE;
    sw       = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaDiffScript sc = {0};
        if (summa_diff_lines(base, blen, ours, olen, &opt, &sc) == SUMMA_DIFF_OK) {
            sink += sc.count;
            summa_diff_script_free(&sc);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "diff-patience", iterations, summa_stopwatch_elapsed_ms(&sw));

    opt.algo              = SUMMA_DIFF_ALGO_MYERS;
    SummaDiffBuffer patch = {0};
    sw                    = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaDiffBuffer tmp = {0};
        if (summa_diff_unified(base, blen, ours, olen, "a", "b", &opt, &tmp) == SUMMA_DIFF_OK) {
            sink += tmp.len;
            if (i == 0) {
                patch = tmp;
            } else {
                summa_diff_buffer_free(&tmp);
            }
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "diff-unified", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaDiffBuffer out = {0};
        if (summa_diff_apply_unified(base, blen, patch.data, patch.len, false, &out) == SUMMA_DIFF_OK) {
            sink += out.len;
            summa_diff_buffer_free(&out);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "diff-apply-patch", iterations, summa_stopwatch_elapsed_ms(&sw));

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i) {
        SummaDiffMergeResult m = {0};
        if (summa_diff_merge3(base, blen, ours, olen, theirs, tlen, nullptr, &m) == SUMMA_DIFF_OK) {
            sink += m.output.len;
            summa_diff_merge_result_free(&m);
        }
    }
    printf("%-18s %8d iters  %8.2f ms\n", "diff-merge3", iterations, summa_stopwatch_elapsed_ms(&sw));

    summa_diff_buffer_free(&patch);
    free(base);
    free(ours);
    free(theirs);
    (void)sink;
    return 0;
}
