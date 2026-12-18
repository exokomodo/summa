#define SUMMA_TIME_IMPLEMENTATION
#define SUMMA_LOG_IMPLEMENTATION
#include <summa/log/log.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char* prog) {
    printf("Usage: %s [--iterations N] [--help]\n", prog);
}

static SummaInstant fixed_bench_clock([[maybe_unused]] void* ctx) {
    return (SummaInstant){.sec = 1766039400, .nsec = 500000000};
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

    SummaLogConfig cfg = summa_log_config_default("bench");
    cfg.min_level      = SUMMA_LOG_INFO;
    cfg.now_fn         = fixed_bench_clock;

    SummaLogger*  log  = summa_log_create(&cfg);
    SummaLogRing* ring = summa_log_ring_create(1024u);
    (void)summa_log_add_ring_sink(log, ring, SUMMA_LOG_INFO, SUMMA_LOG_FMT_TEXT, true);

    SummaStopwatch sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i)
        SUMMA_LOG_DEBUG_F(log, "filtered", SUMMA_LOG_I64("i", i));
    double ms = summa_stopwatch_elapsed_ms(&sw);
    printf("%-20s %8d iters  %8.2f ms\n", "filtered-noop", iterations, ms);

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i)
        SUMMA_LOG_INFO_F(log, "request handled", SUMMA_LOG_STR("path", "/api/items"), SUMMA_LOG_I64("status", 200));
    ms = summa_stopwatch_elapsed_ms(&sw);
    printf("%-20s %8d iters  %8.2f ms\n", "text-ring", iterations, ms);
    summa_log_destroy(log);

    SummaLogger*  jlog  = summa_log_create(&cfg);
    SummaLogRing* jring = summa_log_ring_create(1024u);
    (void)summa_log_add_ring_sink(jlog, jring, SUMMA_LOG_INFO, SUMMA_LOG_FMT_JSON, true);

    sw = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i)
        SUMMA_LOG_INFO_F(jlog, "request handled", SUMMA_LOG_STR("path", "/api/items"), SUMMA_LOG_I64("status", 200));
    ms = summa_stopwatch_elapsed_ms(&sw);
    printf("%-20s %8d iters  %8.2f ms\n", "json-ring", iterations, ms);

    const SummaLogField bound[] = {SUMMA_LOG_STR("svc", "edge"), SUMMA_LOG_I64("shard", 3)};
    SummaLogger*        child   = summa_log_child(jlog, "worker", bound, 2u);
    sw                          = summa_stopwatch_start();
    for (int i = 0; i < iterations; ++i)
        SUMMA_LOG_INFO_F(child, "child work", SUMMA_LOG_I64("step", i));
    ms = summa_stopwatch_elapsed_ms(&sw);
    printf("%-20s %8d iters  %8.2f ms\n", "child-json-ring", iterations, ms);

    summa_log_destroy(child);
    summa_log_destroy(jlog);
    return 0;
}
