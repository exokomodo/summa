#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_DEFLATE_IMPLEMENTATION
#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_KV_IMPLEMENTATION

#include <summa/kv/kv.h>
#include <summa/kv/kv.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* ── Scoped Test Helpers ──────────────────────────────────────────────────── */

typedef SummaKv* ScopedKv;
static void      destroy_scoped_kv(ScopedKv db) {
    summa_kv_close(db);
}
#define SCOPED_KV(var, db_expr) SUMMA_TEST_SCOPED_VALUE(ScopedKv, var, (db_expr), destroy_scoped_kv)

typedef SummaKvBatch* ScopedBatch;
static void           destroy_scoped_batch(ScopedBatch b) {
    summa_kv_batch_destroy(b);
}
#define SCOPED_BATCH(var) SUMMA_TEST_SCOPED_VALUE(ScopedBatch, var, summa_kv_batch_create(), destroy_scoped_batch)

typedef SummaKvIter* ScopedIter;
static void          destroy_scoped_iter(ScopedIter it) {
    summa_kv_iter_destroy(it);
}
#define SCOPED_ITER(var, expr) SUMMA_TEST_SCOPED_VALUE(ScopedIter, var, (expr), destroy_scoped_iter)

typedef uint8_t* ScopedBytes;
static void      destroy_scoped_bytes(ScopedBytes p) {
    free(p);
}
#define SCOPED_BYTES(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedBytes, var, (init), destroy_scoped_bytes)

typedef char* ScopedCstr;
static void   destroy_scoped_cstr(ScopedCstr p) {
    free(p);
}
#define SCOPED_CSTR(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedCstr, var, (init), destroy_scoped_cstr)

static unsigned G_TMP_SEQ = 0u;

static char* make_temp_wal_path(const char* tag) {
    char* p = malloc(256u);
    if (p) {
        snprintf(p, 256u, "/tmp/summa_kv_test_%ld_%u_%s.wal", (long)getpid(), ++G_TMP_SEQ, tag);
        unlink(p);
    }
    return p;
}

static void destroy_temp_wal_path(ScopedCstr p) {
    if (p) {
        char tmp[300];
        snprintf(tmp, sizeof(tmp), "%s.compact.tmp", p);
        unlink(tmp);
        unlink(p);
        free(p);
    }
}
#define SCOPED_WAL_PATH(var, tag) \
    SUMMA_TEST_SCOPED_VALUE(ScopedCstr, var, make_temp_wal_path(tag), destroy_temp_wal_path)

/* ── Test 1: In-Memory CRUD, Binary Keys, Ordering, CAS & AVL Stress ──────── */

typedef struct {
    char keys[32][32];
    int  count;
} ScanCollect;

static bool collect_scan_cb(const uint8_t*                  key,
                            size_t                          key_len,
                            [[maybe_unused]] const uint8_t* val,
                            [[maybe_unused]] size_t         val_len,
                            void*                           ctx) {
    ScanCollect* sc = (ScanCollect*)ctx;
    if (sc->count < 32 && key_len < 32u) {
        if (key_len > 0u)
            memcpy(sc->keys[sc->count], key, key_len);
        sc->keys[sc->count][key_len] = '\0';
        sc->count++;
    }
    return true;
}

void test_kv_in_memory_crud_ordering_and_avl_stress(void) {
    SummaKv* raw_db = nullptr;
    SUMMA_TEST_ASSERT(summa_kv_open(":memory:", nullptr, &raw_db) == SUMMA_KV_OK);

    SCOPED_KV(db, raw_db) {
        SUMMA_TEST_ASSERT(strcmp(summa_kv_status_str(SUMMA_KV_OK), "ok") == 0);
        SUMMA_TEST_ASSERT(summa_kv_put_cstr(db, "user:2", "bob") == SUMMA_KV_OK);
        SUMMA_TEST_ASSERT(summa_kv_put_cstr(db, "user:1", "alice") == SUMMA_KV_OK);
        SUMMA_TEST_ASSERT(summa_kv_put_cstr(db, "user:3", "carol") == SUMMA_KV_OK);
        SUMMA_TEST_ASSERT(summa_kv_put_cstr(db, "cfg:port", "8080") == SUMMA_KV_OK);

        /* Binary key & value with embedded NULs */
        const uint8_t bkey[4] = {'k', '\0', 1, 2};
        const uint8_t bval[4] = {9, 0, 8, 7};
        SUMMA_TEST_ASSERT(summa_kv_put(db, bkey, sizeof(bkey), bval, sizeof(bval)) == SUMMA_KV_OK);

        uint8_t* got_bin = nullptr;
        size_t   got_len = 0u;
        SUMMA_TEST_ASSERT(summa_kv_get(db, bkey, sizeof(bkey), &got_bin, &got_len) == SUMMA_KV_OK);
        SCOPED_BYTES(scoped_bin, got_bin) {
            SUMMA_TEST_ASSERT(got_len == sizeof(bval));
            SUMMA_TEST_ASSERT(memcmp(scoped_bin, bval, sizeof(bval)) == 0);
        }

        /* Overwrite & C-string get */
        SUMMA_TEST_ASSERT(summa_kv_put_cstr(db, "user:2", "bobby") == SUMMA_KV_OK);
        char* cval = nullptr;
        SUMMA_TEST_ASSERT(summa_kv_get_cstr(db, "user:2", &cval) == SUMMA_KV_OK);
        SCOPED_CSTR(scoped_cval, cval) {
            SUMMA_TEST_ASSERT_EQ_STR("bobby", scoped_cval);
        }

        /* CAS create-if-absent and replace-if-match */
        bool swapped = false;
        SUMMA_TEST_ASSERT(
            summa_kv_cas(db, (const uint8_t*)"cas:k", 5u, false, nullptr, 0u, (const uint8_t*)"v1", 2u, 0, &swapped) ==
            SUMMA_KV_OK);
        SUMMA_TEST_ASSERT(swapped);
        SUMMA_TEST_ASSERT(
            summa_kv_cas(db, (const uint8_t*)"cas:k", 5u, false, nullptr, 0u, (const uint8_t*)"v2", 2u, 0, &swapped) ==
            SUMMA_KV_OK);
        SUMMA_TEST_ASSERT(!swapped);
        SUMMA_TEST_ASSERT(summa_kv_cas(db,
                                       (const uint8_t*)"cas:k",
                                       5u,
                                       true,
                                       (const uint8_t*)"wrong",
                                       5u,
                                       (const uint8_t*)"v2",
                                       2u,
                                       0,
                                       &swapped) == SUMMA_KV_OK);
        SUMMA_TEST_ASSERT(!swapped);
        SUMMA_TEST_ASSERT(summa_kv_cas(db,
                                       (const uint8_t*)"cas:k",
                                       5u,
                                       true,
                                       (const uint8_t*)"v1",
                                       2u,
                                       (const uint8_t*)"v2",
                                       2u,
                                       0,
                                       &swapped) == SUMMA_KV_OK);
        SUMMA_TEST_ASSERT(swapped);

        /* Ordered prefix scan & snapshot iterator isolated from later mutation */
        ScanCollect sc = {0};
        SUMMA_TEST_ASSERT(summa_kv_scan_prefix(db, (const uint8_t*)"user:", 5u, 0u, collect_scan_cb, &sc) ==
                          SUMMA_KV_OK);
        SUMMA_TEST_ASSERT(sc.count == 3);
        SUMMA_TEST_ASSERT_EQ_STR("user:1", sc.keys[0]);
        SUMMA_TEST_ASSERT_EQ_STR("user:2", sc.keys[1]);
        SUMMA_TEST_ASSERT_EQ_STR("user:3", sc.keys[2]);

        SummaKvIter* raw_it = nullptr;
        SUMMA_TEST_ASSERT(
            summa_kv_iter_range(db, (const uint8_t*)"user:1", 6u, (const uint8_t*)"user:3", 6u, 0u, &raw_it) ==
            SUMMA_KV_OK);
        SCOPED_ITER(it, raw_it) {
            SUMMA_TEST_ASSERT(summa_kv_delete_cstr(db, "user:1") == SUMMA_KV_OK); /* snapshot stays valid */
            SUMMA_TEST_ASSERT(summa_kv_iter_count(it) == 2u);
            const uint8_t *ik = nullptr, *iv = nullptr;
            size_t         ikl = 0u, ivl = 0u;
            SUMMA_TEST_ASSERT(summa_kv_iter_next(it, &ik, &ikl, &iv, &ivl));
            SUMMA_TEST_ASSERT(ikl == 6u && memcmp(ik, "user:1", 6u) == 0);
            SUMMA_TEST_ASSERT(summa_kv_iter_next(it, &ik, &ikl, &iv, &ivl));
            SUMMA_TEST_ASSERT(ikl == 6u && memcmp(ik, "user:2", 6u) == 0);
            SUMMA_TEST_ASSERT(!summa_kv_iter_next(it, &ik, &ikl, &iv, &ivl));
            summa_kv_iter_reset(it);
            SUMMA_TEST_ASSERT(summa_kv_iter_next(it, &ik, &ikl, &iv, &ivl));
        }

        /* 1000-key deterministic permutation AVL stress test */
        uint32_t perm[1000];
        for (uint32_t i = 0u; i < 1000u; ++i)
            perm[i] = i;
        uint32_t rng = 0x12345678u;
        for (uint32_t i = 999u; i > 0u; --i) {
            rng          = rng * 1664525u + 1013904223u;
            uint32_t j   = rng % (i + 1u);
            uint32_t tmp = perm[i];
            perm[i]      = perm[j];
            perm[j]      = tmp;
        }
        for (uint32_t i = 0u; i < 1000u; ++i) {
            char kbuf[32], vbuf[32];
            snprintf(kbuf, sizeof(kbuf), "s:%04u", perm[i]);
            snprintf(vbuf, sizeof(vbuf), "val-%04u", perm[i]);
            SUMMA_TEST_ASSERT(summa_kv_put_cstr(db, kbuf, vbuf) == SUMMA_KV_OK);
        }
        for (uint32_t i = 0u; i < 1000u; i += 2u) {
            char kbuf[32];
            snprintf(kbuf, sizeof(kbuf), "s:%04u", perm[i]);
            SUMMA_TEST_ASSERT(summa_kv_delete_cstr(db, kbuf) == SUMMA_KV_OK);
        }

        SummaKvIter* stress_it = nullptr;
        SUMMA_TEST_ASSERT(summa_kv_iter_prefix(db, (const uint8_t*)"s:", 2u, 0u, &stress_it) == SUMMA_KV_OK);
        SCOPED_ITER(sit, stress_it) {
            SUMMA_TEST_ASSERT(summa_kv_iter_count(sit) == 500u);
            const uint8_t* prev_k   = nullptr;
            size_t         prev_len = 0u;
            const uint8_t *k = nullptr, *v = nullptr;
            size_t         kl = 0u, vl = 0u;
            size_t         n = 0u;
            while (summa_kv_iter_next(sit, &k, &kl, &v, &vl)) {
                if (prev_k)
                    SUMMA_TEST_ASSERT(memcmp(prev_k, k, kl < prev_len ? kl : prev_len) < 0);
                prev_k   = k;
                prev_len = kl;
                n++;
            }
            SUMMA_TEST_ASSERT(n == 500u);
        }
    }
}

/* ── Test 2: WAL Persistence & Atomic Compaction ──────────────────────────── */

void test_kv_wal_persistence_and_compaction(void) {
    SCOPED_WAL_PATH(wal, "persist") {
        uint64_t wal_before_compact = 0u;

        SummaKv* d1 = nullptr;
        SUMMA_TEST_ASSERT(summa_kv_open(wal, nullptr, &d1) == SUMMA_KV_OK);
        SCOPED_KV(db, d1) {
            for (int i = 0; i < 60; ++i) {
                char k[32], v[128];
                snprintf(k, sizeof(k), "k:%02d", i % 10);
                snprintf(v, sizeof(v), "payload-revision-%04d-padding-text", i);
                SUMMA_TEST_ASSERT(summa_kv_put_cstr(db, k, v) == SUMMA_KV_OK);
            }
            SUMMA_TEST_ASSERT(summa_kv_delete_cstr(db, "k:03") == SUMMA_KV_OK);
            SUMMA_TEST_ASSERT(summa_kv_delete_cstr(db, "k:07") == SUMMA_KV_OK);

            SummaKvStats st = {0};
            SUMMA_TEST_ASSERT(summa_kv_stats(db, &st) == SUMMA_KV_OK);
            SUMMA_TEST_ASSERT(st.live_keys == 8u);
            SUMMA_TEST_ASSERT(st.dead_records >= 50u);
            wal_before_compact = st.wal_bytes;

            SUMMA_TEST_ASSERT(summa_kv_compact(db) == SUMMA_KV_OK);
            SUMMA_TEST_ASSERT(summa_kv_stats(db, &st) == SUMMA_KV_OK);
            SUMMA_TEST_ASSERT(st.live_keys == 8u);
            SUMMA_TEST_ASSERT(st.dead_records == 0u);
            SUMMA_TEST_ASSERT(st.compactions == 1u);
            SUMMA_TEST_ASSERT(st.wal_bytes < wal_before_compact);
        }

        /* Reopen after compaction in read-only mode */
        SummaKvOptions ro = summa_kv_options_default();
        ro.read_only      = true;
        SummaKv* d2       = nullptr;
        SUMMA_TEST_ASSERT(summa_kv_open(wal, &ro, &d2) == SUMMA_KV_OK);
        SCOPED_KV(db2, d2) {
            SUMMA_TEST_ASSERT(summa_kv_put_cstr(db2, "x", "y") == SUMMA_KV_ERR_READ_ONLY);

            char* val = nullptr;
            SUMMA_TEST_ASSERT(summa_kv_get_cstr(db2, "k:05", &val) == SUMMA_KV_OK);
            SCOPED_CSTR(sv, val) {
                SUMMA_TEST_ASSERT_EQ_STR("payload-revision-0055-padding-text", sv);
            }

            bool ex = true;
            SUMMA_TEST_ASSERT(summa_kv_exists(db2, (const uint8_t*)"k:03", 4u, &ex) == SUMMA_KV_OK);
            SUMMA_TEST_ASSERT(!ex);

            SummaKvStats st2 = {0};
            SUMMA_TEST_ASSERT(summa_kv_stats(db2, &st2) == SUMMA_KV_OK);
            SUMMA_TEST_ASSERT(st2.live_keys == 8u);
            SUMMA_TEST_ASSERT(st2.dead_records == 0u);
        }
    }
}

/* ── Test 3: Atomic Multi-Key Batches & Torn-Tail Crash Recovery ──────────── */

void test_kv_atomic_batches_and_crash_recovery(void) {
    SCOPED_WAL_PATH(wal, "crash") {
        SummaKv* d1 = nullptr;
        SUMMA_TEST_ASSERT(summa_kv_open(wal, nullptr, &d1) == SUMMA_KV_OK);
        SCOPED_KV(db, d1) {
            SUMMA_TEST_ASSERT(summa_kv_put_cstr(db, "acct:a", "100") == SUMMA_KV_OK);
            SUMMA_TEST_ASSERT(summa_kv_put_cstr(db, "acct:b", "200") == SUMMA_KV_OK);
            SUMMA_TEST_ASSERT(summa_kv_put_cstr(db, "temp:x", "gone") == SUMMA_KV_OK);

            SCOPED_BATCH(b) {
                SUMMA_TEST_ASSERT(summa_kv_batch_put(b, (const uint8_t*)"acct:a", 6u, (const uint8_t*)"75", 2u) ==
                                  SUMMA_KV_OK);
                SUMMA_TEST_ASSERT(summa_kv_batch_put(b, (const uint8_t*)"acct:b", 6u, (const uint8_t*)"225", 3u) ==
                                  SUMMA_KV_OK);
                SUMMA_TEST_ASSERT(summa_kv_batch_delete(b, (const uint8_t*)"temp:x", 6u) == SUMMA_KV_OK);
                SUMMA_TEST_ASSERT(summa_kv_batch_len(b) == 3u);
                SUMMA_TEST_ASSERT(summa_kv_batch_commit(db, b) == SUMMA_KV_OK);
            }
        }

        /* Simulate crash: append partial torn WAL bytes */
        int fd = open(wal, O_WRONLY | O_APPEND);
        SUMMA_TEST_ASSERT(fd >= 0);
        const uint8_t torn[19] = {0x40,
                                  0x00,
                                  0x00,
                                  0x00,
                                  0x03,
                                  0x00,
                                  0x00,
                                  0x00,
                                  0xde,
                                  0xad,
                                  0xbe,
                                  0xef,
                                  0x01,
                                  0x02,
                                  0x03,
                                  0x04,
                                  0x05,
                                  0x06,
                                  0x07};
        SUMMA_TEST_ASSERT(write(fd, torn, sizeof(torn)) == (ssize_t)sizeof(torn));
        close(fd);

        /* Strict mode without tail truncation fails cleanly */
        SummaKvOptions strict_opts        = summa_kv_options_default();
        strict_opts.truncate_corrupt_tail = false;
        SummaKv* fail_db                  = nullptr;
        SUMMA_TEST_ASSERT(summa_kv_open(wal, &strict_opts, &fail_db) == SUMMA_KV_ERR_CORRUPT);
        SUMMA_TEST_ASSERT(fail_db == nullptr);

        /* Default recovery truncates torn tail while preserving committed atomic batch */
        SummaKv* d2 = nullptr;
        SUMMA_TEST_ASSERT(summa_kv_open(wal, nullptr, &d2) == SUMMA_KV_OK);
        SCOPED_KV(db2, d2) {
            SummaKvStats st = {0};
            SUMMA_TEST_ASSERT(summa_kv_stats(db2, &st) == SUMMA_KV_OK);
            SUMMA_TEST_ASSERT(st.recovered_torn_bytes == sizeof(torn));
            SUMMA_TEST_ASSERT(st.live_keys == 2u);

            char* va = nullptr;
            SUMMA_TEST_ASSERT(summa_kv_get_cstr(db2, "acct:a", &va) == SUMMA_KV_OK);
            SCOPED_CSTR(sva, va) {
                SUMMA_TEST_ASSERT_EQ_STR("75", sva);
            }
            char* vb = nullptr;
            SUMMA_TEST_ASSERT(summa_kv_get_cstr(db2, "acct:b", &vb) == SUMMA_KV_OK);
            SCOPED_CSTR(svb, vb) {
                SUMMA_TEST_ASSERT_EQ_STR("225", svb);
            }
        }
    }
}

/* ── Test 4: TTL Expiration & Clock Injection ─────────────────────────────── */

static int64_t test_clock_fn(void* ctx) {
    return *(const int64_t*)ctx;
}

void test_kv_ttl_expiration(void) {
    SCOPED_WAL_PATH(wal, "ttl") {
        int64_t        fake_now = 10000;
        SummaKvOptions opts     = summa_kv_options_default();
        opts.now_ms_fn          = test_clock_fn;
        opts.now_ms_ctx         = &fake_now;

        SummaKv* d1 = nullptr;
        SUMMA_TEST_ASSERT(summa_kv_open(wal, &opts, &d1) == SUMMA_KV_OK);
        SCOPED_KV(db, d1) {
            SUMMA_TEST_ASSERT(summa_kv_put_ttl(db, (const uint8_t*)"short", 5u, (const uint8_t*)"a", 1u, 500) ==
                              SUMMA_KV_OK);
            SUMMA_TEST_ASSERT(summa_kv_put_ttl(db, (const uint8_t*)"keep", 4u, (const uint8_t*)"b", 1u, 0) ==
                              SUMMA_KV_OK);

            fake_now = 10499;
            bool ex  = false;
            SUMMA_TEST_ASSERT(summa_kv_exists(db, (const uint8_t*)"short", 5u, &ex) == SUMMA_KV_OK);
            SUMMA_TEST_ASSERT(ex);

            fake_now = 10500;
            SUMMA_TEST_ASSERT(summa_kv_exists(db, (const uint8_t*)"short", 5u, &ex) == SUMMA_KV_OK);
            SUMMA_TEST_ASSERT(!ex);
            uint8_t* v  = nullptr;
            size_t   vl = 0u;
            SUMMA_TEST_ASSERT(summa_kv_get(db, (const uint8_t*)"short", 5u, &v, &vl) == SUMMA_KV_NOT_FOUND);

            size_t purged = 0u;
            SUMMA_TEST_ASSERT(summa_kv_purge_expired(db, &purged) == SUMMA_KV_OK);
            SUMMA_TEST_ASSERT(purged == 1u);
            SUMMA_TEST_ASSERT(summa_kv_compact(db) == SUMMA_KV_OK);
        }

        /* Advance clock even further & reopen after inserting another short TTL key */
        fake_now    = 20000;
        SummaKv* d2 = nullptr;
        SUMMA_TEST_ASSERT(summa_kv_open(wal, &opts, &d2) == SUMMA_KV_OK);
        SCOPED_KV(db2, d2) {
            SUMMA_TEST_ASSERT(summa_kv_put_ttl(db2, (const uint8_t*)"ephem", 5u, (const uint8_t*)"z", 1u, 100) ==
                              SUMMA_KV_OK);
        }

        fake_now    = 20150;
        SummaKv* d3 = nullptr;
        SUMMA_TEST_ASSERT(summa_kv_open(wal, &opts, &d3) == SUMMA_KV_OK);
        SCOPED_KV(db3, d3) {
            SummaKvStats st = {0};
            SUMMA_TEST_ASSERT(summa_kv_stats(db3, &st) == SUMMA_KV_OK);
            SUMMA_TEST_ASSERT(st.live_keys == 1u); /* only "keep" */
        }
    }
}

/* ── Test 5: ChaCha20-Poly1305 Encryption at Rest ─────────────────────────── */

static bool file_contains_bytes(const char* path, const char* needle) {
    FILE* f = fopen(path, "rb");
    if (!f)
        return false;
    uint8_t buf[8192];
    size_t  n = fread(buf, 1u, sizeof(buf), f);
    fclose(f);
    size_t nlen = strlen(needle);
    if (nlen == 0u || n < nlen)
        return false;
    for (size_t i = 0u; i + nlen <= n; ++i) {
        if (memcmp(buf + i, needle, nlen) == 0)
            return true;
    }
    return false;
}

void test_kv_encryption_at_rest(void) {
    static const uint8_t KEY_A[32] = {
        0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0x00,
        0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10,
    };
    static const uint8_t KEY_B[32] = {0xff};

    SCOPED_WAL_PATH(wal, "enc") {
        SummaKvOptions opts = summa_kv_options_default();
        opts.encrypted      = true;
        memcpy(opts.encryption_key, KEY_A, sizeof(KEY_A));

        SummaKv* d1 = nullptr;
        SUMMA_TEST_ASSERT(summa_kv_open(wal, &opts, &d1) == SUMMA_KV_OK);
        SCOPED_KV(db, d1) {
            SUMMA_TEST_ASSERT(summa_kv_put_cstr(db, "secret_key_marker", "top_secret_plaintext_value") == SUMMA_KV_OK);
            SUMMA_TEST_ASSERT(summa_kv_compact(db) == SUMMA_KV_OK);
        }

        /* Plaintext strings must NOT exist in the raw WAL file. */
        SUMMA_TEST_ASSERT(!file_contains_bytes(wal, "secret_key_marker"));
        SUMMA_TEST_ASSERT(!file_contains_bytes(wal, "top_secret_plaintext_value"));

        /* Wrong key / unencrypted open rejected with SUMMA_KV_ERR_AUTH */
        SummaKv*       bad_db     = nullptr;
        SummaKvOptions plain_opts = summa_kv_options_default();
        SUMMA_TEST_ASSERT(summa_kv_open(wal, &plain_opts, &bad_db) == SUMMA_KV_ERR_AUTH);

        SummaKvOptions wrong_opts = summa_kv_options_default();
        wrong_opts.encrypted      = true;
        memcpy(wrong_opts.encryption_key, KEY_B, sizeof(KEY_B));
        SUMMA_TEST_ASSERT(summa_kv_open(wal, &wrong_opts, &bad_db) == SUMMA_KV_ERR_AUTH);

        /* Right key reopens & reads plaintext */
        SummaKv* d2 = nullptr;
        SUMMA_TEST_ASSERT(summa_kv_open(wal, &opts, &d2) == SUMMA_KV_OK);
        SCOPED_KV(db2, d2) {
            char* val = nullptr;
            SUMMA_TEST_ASSERT(summa_kv_get_cstr(db2, "secret_key_marker", &val) == SUMMA_KV_OK);
            SCOPED_CSTR(sv, val) {
                SUMMA_TEST_ASSERT_EQ_STR("top_secret_plaintext_value", sv);
            }
        }
    }
}

/* ── Test 6: Concurrent Multi-Threaded Readers & Writers ──────────────────── */

typedef struct {
    SummaKv* db;
    int      tid;
    int      iters;
    bool     ok;
} WorkerArg;

static void* worker_thread(void* arg) {
    WorkerArg* w = (WorkerArg*)arg;
    w->ok        = true;
    for (int i = 0; i < w->iters; ++i) {
        char k[32], v[64];
        snprintf(k, sizeof(k), "t%d:%03d", w->tid, i);
        snprintf(v, sizeof(v), "val-%d-%d", w->tid, i);
        if (summa_kv_put_cstr(w->db, k, v) != SUMMA_KV_OK) {
            w->ok = false;
            return nullptr;
        }
        char* got = nullptr;
        if (summa_kv_get_cstr(w->db, k, &got) != SUMMA_KV_OK) {
            w->ok = false;
            return nullptr;
        }
        bool match = got && (strcmp(got, v) == 0);
        free(got);
        if (!match) {
            w->ok = false;
            return nullptr;
        }
    }
    return nullptr;
}

void test_kv_concurrent_readers_and_writers(void) {
    SCOPED_WAL_PATH(wal, "conc") {
        SummaKvOptions opts = summa_kv_options_default();
        opts.sync_mode      = SUMMA_KV_SYNC_NONE;

        SummaKv* d1 = nullptr;
        SUMMA_TEST_ASSERT(summa_kv_open(wal, &opts, &d1) == SUMMA_KV_OK);
        SCOPED_KV(db, d1) {
            pthread_t th[4];
            WorkerArg args[4];
            for (int t = 0; t < 4; ++t) {
                args[t] = (WorkerArg){.db = db, .tid = t, .iters = 100, .ok = false};
                SUMMA_TEST_ASSERT(pthread_create(&th[t], nullptr, worker_thread, &args[t]) == 0);
            }
            for (int t = 0; t < 4; ++t) {
                pthread_join(th[t], nullptr);
                SUMMA_TEST_ASSERT(args[t].ok);
            }

            SummaKvStats st = {0};
            SUMMA_TEST_ASSERT(summa_kv_stats(db, &st) == SUMMA_KV_OK);
            SUMMA_TEST_ASSERT(st.live_keys == 400u);
        }

        SummaKv* d2 = nullptr;
        SUMMA_TEST_ASSERT(summa_kv_open(wal, &opts, &d2) == SUMMA_KV_OK);
        SCOPED_KV(db2, d2) {
            SummaKvStats st = {0};
            SUMMA_TEST_ASSERT(summa_kv_stats(db2, &st) == SUMMA_KV_OK);
            SUMMA_TEST_ASSERT(st.live_keys == 400u);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("kv", argc, argv);
    SUMMA_TEST_RUN(test_kv_in_memory_crud_ordering_and_avl_stress);
    SUMMA_TEST_RUN(test_kv_wal_persistence_and_compaction);
    SUMMA_TEST_RUN(test_kv_atomic_batches_and_crash_recovery);
    SUMMA_TEST_RUN(test_kv_ttl_expiration);
    SUMMA_TEST_RUN(test_kv_encryption_at_rest);
    SUMMA_TEST_RUN(test_kv_concurrent_readers_and_writers);
    return summa_test_end();
}
