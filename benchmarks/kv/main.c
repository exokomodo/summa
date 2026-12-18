#define SUMMA_DEFLATE_IMPLEMENTATION
#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_KV_IMPLEMENTATION
#include <summa/kv/kv.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static double elapsed_ms(struct timespec a, struct timespec b) {
    return (double)(b.tv_sec - a.tv_sec) * 1000.0 + (double)(b.tv_nsec - a.tv_nsec) / 1.0e6;
}

static bool count_cb([[maybe_unused]] const uint8_t* k,
                     [[maybe_unused]] size_t         kl,
                     [[maybe_unused]] const uint8_t* v,
                     [[maybe_unused]] size_t         vl,
                     void*                           ctx) {
    (*(size_t*)ctx)++;
    return true;
}

static void print_usage(const char* prog) {
    printf("Usage: %s [--count N] [--help]\n", prog);
}

int main(int argc, char** argv) {
    int count = 5000;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--count") == 0 && i + 1 < argc) {
            count = atoi(argv[++i]);
            if (count <= 0) {
                fprintf(stderr, "error: --count must be positive\n");
                return 2;
            }
            continue;
        }
        fprintf(stderr, "unknown option: %s\n", argv[i]);
        print_usage(argv[0]);
        return 2;
    }

    struct timespec t0, t1;
    SummaKv*        mem = nullptr;
    if (summa_kv_open(":memory:", nullptr, &mem) != SUMMA_KV_OK)
        return 1;

    timespec_get(&t0, TIME_UTC);
    for (int i = 0; i < count; ++i) {
        char k[32], v[64];
        snprintf(k, sizeof(k), "item:%06d", i);
        snprintf(v, sizeof(v), "value-payload-%06d-benchmark", i);
        (void)summa_kv_put_cstr(mem, k, v);
    }
    timespec_get(&t1, TIME_UTC);
    double ms = elapsed_ms(t0, t1);
    printf("%-22s %8d ops  %8.2f ms  %10.0f ops/s\n", "put-memory", count, ms, ms > 0.0 ? count / (ms / 1000.0) : 0.0);

    size_t sink = 0u;
    timespec_get(&t0, TIME_UTC);
    for (int i = 0; i < count; ++i) {
        char k[32];
        snprintf(k, sizeof(k), "item:%06d", i);
        char* got = nullptr;
        if (summa_kv_get_cstr(mem, k, &got) == SUMMA_KV_OK) {
            sink += strlen(got);
            free(got);
        }
    }
    timespec_get(&t1, TIME_UTC);
    ms = elapsed_ms(t0, t1);
    printf("%-22s %8d ops  %8.2f ms  %10.0f ops/s\n", "get-memory", count, ms, ms > 0.0 ? count / (ms / 1000.0) : 0.0);

    size_t scanned = 0u;
    timespec_get(&t0, TIME_UTC);
    (void)summa_kv_scan_prefix(mem, (const uint8_t*)"item:001", 8u, 0u, count_cb, &scanned);
    timespec_get(&t1, TIME_UTC);
    ms = elapsed_ms(t0, t1);
    printf("%-22s %8zu ops  %8.2f ms\n", "prefix-scan", scanned, ms);
    summa_kv_close(mem);

    char wal_path[128];
    snprintf(wal_path, sizeof(wal_path), "/tmp/summa_kv_bench_%ld.wal", (long)getpid());
    unlink(wal_path);

    SummaKvOptions wopts = summa_kv_options_default();
    wopts.sync_mode      = SUMMA_KV_SYNC_NONE;
    SummaKv* wal         = nullptr;
    if (summa_kv_open(wal_path, &wopts, &wal) != SUMMA_KV_OK)
        return 1;

    timespec_get(&t0, TIME_UTC);
    for (int i = 0; i < count; ++i) {
        char k[32], v[64];
        snprintf(k, sizeof(k), "w:%06d", i % 500);
        snprintf(v, sizeof(v), "wal-payload-%06d", i);
        (void)summa_kv_put_cstr(wal, k, v);
    }
    timespec_get(&t1, TIME_UTC);
    ms = elapsed_ms(t0, t1);
    printf("%-22s %8d ops  %8.2f ms  %10.0f ops/s\n",
           "put-wal-nosync",
           count,
           ms,
           ms > 0.0 ? count / (ms / 1000.0) : 0.0);

    int batch_rounds = (count / 100) > 0 ? (count / 100) : 1;
    timespec_get(&t0, TIME_UTC);
    SummaKvBatch* b = summa_kv_batch_create();
    for (int r = 0; r < batch_rounds; ++r) {
        summa_kv_batch_clear(b);
        for (int j = 0; j < 100; ++j) {
            char k[32], v[64];
            snprintf(k, sizeof(k), "b:%06d", (r * 100 + j) % 1000);
            snprintf(v, sizeof(v), "batch-%06d", r * 100 + j);
            (void)summa_kv_batch_put(b, (const uint8_t*)k, strlen(k), (const uint8_t*)v, strlen(v));
        }
        (void)summa_kv_batch_commit(wal, b);
    }
    summa_kv_batch_destroy(b);
    timespec_get(&t1, TIME_UTC);
    ms = elapsed_ms(t0, t1);
    printf("%-22s %8d ops  %8.2f ms\n", "batch-100-wal", batch_rounds, ms);

    timespec_get(&t0, TIME_UTC);
    (void)summa_kv_compact(wal);
    timespec_get(&t1, TIME_UTC);
    ms = elapsed_ms(t0, t1);
    printf("%-22s %8d ops  %8.2f ms  (sink=%zu)\n", "compact-wal", 1, ms, sink);

    summa_kv_close(wal);
    unlink(wal_path);
    return 0;
}
