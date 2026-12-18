#define SUMMA_DEFLATE_IMPLEMENTATION
#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_KV_IMPLEMENTATION
#include <summa/kv/kv.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static bool print_entry(const uint8_t* key, size_t klen, const uint8_t* val, size_t vlen, [[maybe_unused]] void* ctx) {
    printf("  %.*s = %.*s\n", (int)klen, (const char*)key, (int)vlen, (const char*)val);
    return true;
}

int main(void) {
    char wal_path[128];
    snprintf(wal_path, sizeof(wal_path), "/tmp/summa_kv_example_%ld.wal", (long)getpid());
    unlink(wal_path);

    SummaKv* db = nullptr;
    if (summa_kv_open(wal_path, nullptr, &db) != SUMMA_KV_OK) {
        fprintf(stderr, "failed opening %s\n", wal_path);
        return 1;
    }

    (void)summa_kv_put_cstr(db, "user:1", "alice");
    (void)summa_kv_put_cstr(db, "user:2", "bob");

    SummaKvBatch* b = summa_kv_batch_create();
    if (b) {
        (void)summa_kv_batch_put(b, (const uint8_t*)"user:3", 6u, (const uint8_t*)"carol", 5u);
        (void)summa_kv_batch_delete(b, (const uint8_t*)"user:2", 6u);
        (void)summa_kv_batch_commit(db, b);
        summa_kv_batch_destroy(b);
    }

    printf("Users with prefix 'user:':\n");
    (void)summa_kv_scan_prefix(db, (const uint8_t*)"user:", 5u, 0u, print_entry, nullptr);

    (void)summa_kv_compact(db);
    SummaKvStats stats = {0};
    if (summa_kv_stats(db, &stats) == SUMMA_KV_OK) {
        printf("Compacted: live_keys=%zu wal_bytes=%llu\n", stats.live_keys, (unsigned long long)stats.wal_bytes);
    }

    summa_kv_close(db);
    unlink(wal_path);
    return 0;
}
