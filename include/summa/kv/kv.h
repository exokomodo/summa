#ifndef SUMMA_KV_H
#define SUMMA_KV_H

/*
 * summa/kv/kv.h — Zero-dependency C23 embedded transactional KV store.
 *
 * Features:
 *   - Crash-safe append-only Write-Ahead Log (WAL) with CRC-32 checksummed frames
 *   - Atomic multi-key write batches (all-or-nothing WAL frame commit & recovery)
 *   - Balanced AVL ordered index for binary keys/values, prefix & range scans,
 *     and lock-free snapshot iterators
 *   - Compare-And-Swap (CAS) and millisecond TTL expiration (with clock injection)
 *   - Optional ChaCha20-Poly1305 AEAD encryption-at-rest (frame seq/type AAD)
 *   - Crash-safe WAL compaction via temp rewrite + fsync + atomic rename
 *   - Thread-safe concurrent readers / serialized writers via pthread_rwlock_t
 *
 * Single-file STB-style C23 library. Built on summa/deflate/deflate.h and
 * summa/crypto/crypto.h.
 *
 * Define SUMMA_KV_IMPLEMENTATION in exactly one translation unit before
 * including this header. The linked binary must also compile
 * SUMMA_DEFLATE_IMPLEMENTATION and SUMMA_CRYPTO_IMPLEMENTATION.
 */

#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/crypto/crypto.h>
#include <summa/deflate/deflate.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_KV_KEY_SIZE_ENCRYPTION 32u
#define SUMMA_KV_DEFAULT_MAX_RECORD_BYTES (64u * 1024u * 1024u)

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef struct SummaKv      SummaKv;
typedef struct SummaKvBatch SummaKvBatch;
typedef struct SummaKvIter  SummaKvIter;

typedef enum SummaKvStatus {
    SUMMA_KV_OK = 0,
    SUMMA_KV_NOT_FOUND,
    SUMMA_KV_ERR_INVALID_ARG,
    SUMMA_KV_ERR_IO,
    SUMMA_KV_ERR_CORRUPT,
    SUMMA_KV_ERR_AUTH,
    SUMMA_KV_ERR_READ_ONLY,
    SUMMA_KV_ERR_TOO_LARGE,
    SUMMA_KV_ERR_MEM,
} SummaKvStatus;

typedef enum SummaKvSyncMode {
    SUMMA_KV_SYNC_NONE = 0, /* rely on OS page cache; fsync only on sync()/compact() */
    SUMMA_KV_SYNC_COMMIT,   /* fsync WAL on every committed write/batch/compaction */
    SUMMA_KV_SYNC_ALWAYS,   /* fsync WAL and parent directory on creation/compaction + commits */
} SummaKvSyncMode;

typedef int64_t (*SummaKvNowMsFn)(void* ctx);

typedef bool (*SummaKvScanCb)(const uint8_t* key, size_t key_len, const uint8_t* val, size_t val_len, void* ctx);

typedef struct SummaKvOptions {
    SummaKvSyncMode sync_mode;
    bool            read_only;
    bool            create_if_missing;
    bool            truncate_corrupt_tail; /* auto-truncate torn crash tail on open (default true) */
    bool            encrypted;             /* require/write ChaCha20-Poly1305 AEAD WAL frames */
    uint8_t         encryption_key[SUMMA_KV_KEY_SIZE_ENCRYPTION];
    size_t          max_record_bytes; /* 0 => SUMMA_KV_DEFAULT_MAX_RECORD_BYTES */
    SummaKvNowMsFn  now_ms_fn;        /* optional deterministic clock source (ms since epoch) */
    void*           now_ms_ctx;
} SummaKvOptions;

typedef struct SummaKvStats {
    size_t   live_keys;
    size_t   live_bytes;
    uint64_t wal_bytes;
    uint64_t dead_records; /* overwritten/deleted/expired WAL records reclaimable via compact() */
    uint64_t total_commits;
    uint64_t compactions;
    uint64_t recovered_torn_bytes; /* bytes truncated from torn tail on open() */
    bool     encrypted;
    bool     in_memory;
} SummaKvStats;

/* ── Lifecycle & Maintenance API ──────────────────────────────────────────── */

const char*    summa_kv_status_str(SummaKvStatus status);
SummaKvOptions summa_kv_options_default(void);

/* Opens (or creates) a WAL-backed store at `path`, or pure in-memory when
 * `path == nullptr` or `strcmp(path, ":memory:") == 0`. */
SummaKvStatus summa_kv_open(const char* path, const SummaKvOptions* opts, SummaKv** out_db);
void          summa_kv_close(SummaKv* db);

SummaKvStatus summa_kv_sync(SummaKv* db);
SummaKvStatus summa_kv_compact(SummaKv* db);
SummaKvStatus summa_kv_stats(SummaKv* db, SummaKvStats* out_stats);
SummaKvStatus summa_kv_purge_expired(SummaKv* db, size_t* out_purged);

/* ── Point CRUD & CAS API ─────────────────────────────────────────────────── */

SummaKvStatus summa_kv_put(SummaKv* db, const uint8_t* key, size_t key_len, const uint8_t* val, size_t val_len);

/* Stores a key/value expiring after `ttl_ms` (> 0). `ttl_ms <= 0` stores without expiry. */
SummaKvStatus
summa_kv_put_ttl(SummaKv* db, const uint8_t* key, size_t key_len, const uint8_t* val, size_t val_len, int64_t ttl_ms);

/* Reads value for `key`. Caller frees `*out_val` (always allocated as `*out_len + 1` with NUL). */
SummaKvStatus summa_kv_get(SummaKv* db, const uint8_t* key, size_t key_len, uint8_t** out_val, size_t* out_len);

SummaKvStatus summa_kv_exists(SummaKv* db, const uint8_t* key, size_t key_len, bool* out_exists);
SummaKvStatus summa_kv_delete(SummaKv* db, const uint8_t* key, size_t key_len);

/* Atomic Compare-And-Swap:
 * - If `has_expected == false`, inserts `(new_val, new_len)` iff `key` is absent/expired.
 * - If `has_expected == true`, replaces value iff `key` is present & equals `expected`.
 * Sets `*out_swapped` cleanly while returning `SUMMA_KV_OK` on comparison mismatch. */
SummaKvStatus summa_kv_cas(SummaKv*       db,
                           const uint8_t* key,
                           size_t         key_len,
                           bool           has_expected,
                           const uint8_t* expected_val,
                           size_t         expected_len,
                           const uint8_t* new_val,
                           size_t         new_len,
                           int64_t        ttl_ms,
                           bool*          out_swapped);

/* C-string convenience helpers. */
SummaKvStatus summa_kv_put_cstr(SummaKv* db, const char* key, const char* val);
SummaKvStatus summa_kv_get_cstr(SummaKv* db, const char* key, char** out_val);
SummaKvStatus summa_kv_delete_cstr(SummaKv* db, const char* key);

/* ── Atomic Write Batch API ───────────────────────────────────────────────── */

SummaKvBatch* summa_kv_batch_create(void);
void          summa_kv_batch_destroy(SummaKvBatch* batch);
void          summa_kv_batch_clear(SummaKvBatch* batch);
SummaKvStatus
summa_kv_batch_put(SummaKvBatch* batch, const uint8_t* key, size_t key_len, const uint8_t* val, size_t val_len);
SummaKvStatus summa_kv_batch_put_ttl(
    SummaKvBatch* batch, const uint8_t* key, size_t key_len, const uint8_t* val, size_t val_len, int64_t ttl_ms);
SummaKvStatus summa_kv_batch_delete(SummaKvBatch* batch, const uint8_t* key, size_t key_len);
size_t        summa_kv_batch_len(const SummaKvBatch* batch);
SummaKvStatus summa_kv_batch_commit(SummaKv* db, const SummaKvBatch* batch);

/* ── Ordered Range, Prefix Scans & Snapshot Iterators ─────────────────────── */

/* Visits live entries in `[start_key, end_key)` (nullptr = unbounded) in sorted byte order.
 * Stops after `max_items` (0 = unlimited) or if `cb` returns false. */
SummaKvStatus summa_kv_scan_range(SummaKv*       db,
                                  const uint8_t* start_key,
                                  size_t         start_len,
                                  const uint8_t* end_key,
                                  size_t         end_len,
                                  size_t         max_items,
                                  SummaKvScanCb  cb,
                                  void*          ctx);

/* Visits live entries starting with `prefix` in sorted byte order. */
SummaKvStatus summa_kv_scan_prefix(
    SummaKv* db, const uint8_t* prefix, size_t prefix_len, size_t max_items, SummaKvScanCb cb, void* ctx);

/* Snapshot iterator constructors (caller owns returned iterator via `summa_kv_iter_destroy`). */
SummaKvStatus summa_kv_iter_range(SummaKv*       db,
                                  const uint8_t* start_key,
                                  size_t         start_len,
                                  const uint8_t* end_key,
                                  size_t         end_len,
                                  size_t         max_items,
                                  SummaKvIter**  out_iter);

SummaKvStatus
summa_kv_iter_prefix(SummaKv* db, const uint8_t* prefix, size_t prefix_len, size_t max_items, SummaKvIter** out_iter);

bool summa_kv_iter_next(
    SummaKvIter* iter, const uint8_t** out_key, size_t* out_key_len, const uint8_t** out_val, size_t* out_val_len);
size_t summa_kv_iter_count(const SummaKvIter* iter);
void   summa_kv_iter_reset(SummaKvIter* iter);
void   summa_kv_iter_destroy(SummaKvIter* iter);

#endif /* SUMMA_KV_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_KV_IMPLEMENTATION
#ifndef SUMMA_KV_IMPLEMENTATION_ONCE
#define SUMMA_KV_IMPLEMENTATION_ONCE

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define SUMMA_KV_WAL_MAGIC "SUMMAKV\x01"
#define SUMMA_KV_WAL_VERSION UINT32_C(1)
#define SUMMA_KV_WAL_HEADER_SIZE 16u
#define SUMMA_KV_FRAME_HEADER_SIZE 12u
#define SUMMA_KV_FILE_FLAG_ENCRYPTED UINT32_C(1)
#define SUMMA_KV_FRAME_FLAG_ENCRYPTED UINT8_C(1)
#define SUMMA_KV_AEAD_OVERHEAD (12u + 16u) /* nonce(12) + Poly1305 tag(16) */

enum {
    SUMMA_KV_FRAME_PUT   = 1,
    SUMMA_KV_FRAME_DEL   = 2,
    SUMMA_KV_FRAME_BATCH = 3,
};

enum {
    SUMMA_KV_OP_PUT = 1,
    SUMMA_KV_OP_DEL = 2,
};

typedef struct SummaKvNode {
    uint8_t*            key;
    size_t              key_len;
    uint8_t*            val;
    size_t              val_len;
    int64_t             expires_ms; /* 0 = persistent (no expiry) */
    int                 height;
    struct SummaKvNode* left;
    struct SummaKvNode* right;
} SummaKvNode;

typedef struct SummaKvBatchOp {
    uint8_t  kind; /* SUMMA_KV_OP_PUT | SUMMA_KV_OP_DEL */
    uint8_t* key;
    size_t   key_len;
    uint8_t* val;
    size_t   val_len;
    int64_t  ttl_ms;
} SummaKvBatchOp;

struct SummaKvBatch {
    SummaKvBatchOp* ops;
    size_t          len;
    size_t          cap;
};

typedef struct SummaKvIterEntry {
    uint8_t* key;
    size_t   key_len;
    uint8_t* val;
    size_t   val_len;
} SummaKvIterEntry;

struct SummaKvIter {
    SummaKvIterEntry* items;
    size_t            count;
    size_t            cap;
    size_t            pos;
};

struct SummaKv {
    pthread_rwlock_t rwlock;
    bool             rwlock_init;
    SummaKvNode*     root;
    char*            path;
    int              fd;
    bool             in_memory;
    SummaKvOptions   opts;
    uint64_t         wal_bytes;
    uint64_t         frame_seq;
    size_t           live_keys;
    size_t           live_bytes;
    uint64_t         dead_records;
    uint64_t         total_commits;
    uint64_t         compactions;
    uint64_t         recovered_torn_bytes;
};

/* ── Little-Endian Serialization Helpers ──────────────────────────────────── */

static void summa_kv__put_u16_le(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8u);
}

static uint16_t summa_kv__get_u16_le(const uint8_t* p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8u);
}

static void summa_kv__put_u32_le(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8u);
    p[2] = (uint8_t)(v >> 16u);
    p[3] = (uint8_t)(v >> 24u);
}

static uint32_t summa_kv__get_u32_le(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8u) | ((uint32_t)p[2] << 16u) | ((uint32_t)p[3] << 24u);
}

static void summa_kv__put_u64_le(uint8_t* p, uint64_t v) {
    for (size_t i = 0u; i < 8u; ++i)
        p[i] = (uint8_t)(v >> (i * 8u));
}

static uint64_t summa_kv__get_u64_le(const uint8_t* p) {
    uint64_t v = 0u;
    for (size_t i = 0u; i < 8u; ++i)
        v |= ((uint64_t)p[i] << (i * 8u));
    return v;
}

static int64_t summa_kv__default_now_ms(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0)
        return 1;
    return (int64_t)ts.tv_sec * INT64_C(1000) + (int64_t)(ts.tv_nsec / 1000000L);
}

static int64_t summa_kv__now_ms(const SummaKvOptions* opts) {
    if (opts && opts->now_ms_fn)
        return opts->now_ms_fn(opts->now_ms_ctx);
    return summa_kv__default_now_ms();
}

static int64_t summa_kv__ttl_to_deadline(const SummaKvOptions* opts, int64_t ttl_ms) {
    if (ttl_ms <= 0)
        return 0;
    int64_t now = summa_kv__now_ms(opts);
    if (now > INT64_MAX - ttl_ms)
        return INT64_MAX;
    int64_t d = now + ttl_ms;
    return (d <= 0) ? 1 : d;
}

static bool summa_kv__is_expired(const SummaKvNode* n, int64_t now_ms) {
    return n->expires_ms > 0 && now_ms >= n->expires_ms;
}

/* ── POSIX I/O Helpers ────────────────────────────────────────────────────── */

static bool summa_kv__write_all(int fd, const void* buf, size_t len) {
    const uint8_t* p    = (const uint8_t*)buf;
    size_t         done = 0u;
    while (done < len) {
        ssize_t n = write(fd, p + done, len - done);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (n == 0)
            return false;
        done += (size_t)n;
    }
    return true;
}

static bool summa_kv__read_exact(int fd, void* buf, size_t len, size_t* out_read) {
    uint8_t* p    = (uint8_t*)buf;
    size_t   done = 0u;
    while (done < len) {
        ssize_t n = read(fd, p + done, len - done);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            if (out_read)
                *out_read = done;
            return false;
        }
        if (n == 0) {
            if (out_read)
                *out_read = done;
            return false;
        }
        done += (size_t)n;
    }
    if (out_read)
        *out_read = done;
    return true;
}

static bool summa_kv__sync_fd(int fd) {
    if (fd < 0)
        return true;
    while (fsync(fd) != 0) {
        if (errno == EINTR)
            continue;
        if (errno == EINVAL) /* filesystem doesn't support fsync */
            return true;
        return false;
    }
    return true;
}

static void summa_kv__sync_parent_dir(const char* path) {
    if (!path)
        return;
    const char* slash = strrchr(path, '/');
    char        dir_buf[4096];
    const char* dir = ".";
    if (slash) {
        size_t len = (size_t)(slash - path);
        if (len == 0u) {
            dir = "/";
        } else if (len < sizeof(dir_buf)) {
            memcpy(dir_buf, path, len);
            dir_buf[len] = '\0';
            dir          = dir_buf;
        } else {
            return;
        }
    }
    int dfd = open(dir, O_RDONLY);
    if (dfd >= 0) {
        (void)summa_kv__sync_fd(dfd);
        close(dfd);
    }
}

/* ── AVL Ordered Tree Index ───────────────────────────────────────────────── */

static int summa_kv__cmp_bytes(const uint8_t* a, size_t alen, const uint8_t* b, size_t blen) {
    size_t min_len = (alen < blen) ? alen : blen;
    if (min_len > 0u) {
        int c = memcmp(a, b, min_len);
        if (c != 0)
            return (c < 0) ? -1 : 1;
    }
    if (alen < blen)
        return -1;
    if (alen > blen)
        return 1;
    return 0;
}

static int summa_kv__node_height(const SummaKvNode* n) {
    return n ? n->height : 0;
}

static void summa_kv__node_update(SummaKvNode* n) {
    int hl    = summa_kv__node_height(n->left);
    int hr    = summa_kv__node_height(n->right);
    n->height = (hl > hr ? hl : hr) + 1;
}

static int summa_kv__node_balance(const SummaKvNode* n) {
    return n ? summa_kv__node_height(n->left) - summa_kv__node_height(n->right) : 0;
}

static SummaKvNode* summa_kv__rot_right(SummaKvNode* y) {
    SummaKvNode* x  = y->left;
    SummaKvNode* t2 = x->right;
    x->right        = y;
    y->left         = t2;
    summa_kv__node_update(y);
    summa_kv__node_update(x);
    return x;
}

static SummaKvNode* summa_kv__rot_left(SummaKvNode* x) {
    SummaKvNode* y  = x->right;
    SummaKvNode* t2 = y->left;
    y->left         = x;
    x->right        = t2;
    summa_kv__node_update(x);
    summa_kv__node_update(y);
    return y;
}

static SummaKvNode* summa_kv__rebalance(SummaKvNode* n) {
    if (!n)
        return nullptr;
    summa_kv__node_update(n);
    int bf = summa_kv__node_balance(n);
    if (bf > 1) {
        if (summa_kv__node_balance(n->left) < 0)
            n->left = summa_kv__rot_left(n->left);
        return summa_kv__rot_right(n);
    }
    if (bf < -1) {
        if (summa_kv__node_balance(n->right) > 0)
            n->right = summa_kv__rot_right(n->right);
        return summa_kv__rot_left(n);
    }
    return n;
}

static void summa_kv__free_node_payload(SummaKvNode* n, bool wipe_secret) {
    if (!n)
        return;
    if (wipe_secret) {
        if (n->key && n->key_len > 0u)
            summa_crypto_wipe(n->key, n->key_len);
        if (n->val && n->val_len > 0u)
            summa_crypto_wipe(n->val, n->val_len);
    }
    free(n->key);
    free(n->val);
    free(n);
}

static void summa_kv__free_tree(SummaKvNode* n, bool wipe_secret) {
    if (!n)
        return;
    summa_kv__free_tree(n->left, wipe_secret);
    summa_kv__free_tree(n->right, wipe_secret);
    summa_kv__free_node_payload(n, wipe_secret);
}

static SummaKvNode*
summa_kv__alloc_node(const uint8_t* key, size_t key_len, const uint8_t* val, size_t val_len, int64_t expires_ms) {
    SummaKvNode* n = calloc(1u, sizeof(*n));
    if (!n)
        return nullptr;
    n->key = malloc(key_len + 1u);
    n->val = malloc(val_len + 1u);
    if (!n->key || !n->val) {
        free(n->key);
        free(n->val);
        free(n);
        return nullptr;
    }
    if (key_len > 0u)
        memcpy(n->key, key, key_len);
    n->key[key_len] = '\0';
    if (val_len > 0u)
        memcpy(n->val, val, val_len);
    n->val[val_len] = '\0';
    n->key_len      = key_len;
    n->val_len      = val_len;
    n->expires_ms   = expires_ms;
    n->height       = 1;
    return n;
}

static const SummaKvNode* summa_kv__find_node(const SummaKvNode* n, const uint8_t* key, size_t key_len) {
    while (n) {
        int c = summa_kv__cmp_bytes(key, key_len, n->key, n->key_len);
        if (c == 0)
            return n;
        n = (c < 0) ? n->left : n->right;
    }
    return nullptr;
}

/* Inserts pre-allocated `fresh` into AVL tree; if key already exists, swaps value payload
 * onto existing node cleanly and frees the unused `fresh` node + old value buffer. */
static SummaKvNode* summa_kv__avl_upsert(SummaKv* db, SummaKvNode* cur, SummaKvNode* fresh) {
    if (!cur) {
        db->live_keys++;
        db->live_bytes += fresh->key_len + fresh->val_len;
        return fresh;
    }
    int c = summa_kv__cmp_bytes(fresh->key, fresh->key_len, cur->key, cur->key_len);
    if (c < 0) {
        cur->left = summa_kv__avl_upsert(db, cur->left, fresh);
        return summa_kv__rebalance(cur);
    }
    if (c > 0) {
        cur->right = summa_kv__avl_upsert(db, cur->right, fresh);
        return summa_kv__rebalance(cur);
    }

    /* Existing key: replace value and expiry atomically without extra allocations. */
    db->live_bytes -= cur->val_len;
    db->live_bytes += fresh->val_len;
    db->dead_records++;

    if (db->opts.encrypted && cur->val && cur->val_len > 0u)
        summa_crypto_wipe(cur->val, cur->val_len);
    free(cur->val);
    cur->val        = fresh->val;
    cur->val_len    = fresh->val_len;
    cur->expires_ms = fresh->expires_ms;

    if (db->opts.encrypted && fresh->key && fresh->key_len > 0u)
        summa_crypto_wipe(fresh->key, fresh->key_len);
    free(fresh->key);
    free(fresh);
    return cur;
}

static SummaKvNode* summa_kv__avl_pop_min(SummaKvNode* cur, SummaKvNode** out_min) {
    if (!cur->left) {
        *out_min = cur;
        return cur->right;
    }
    cur->left = summa_kv__avl_pop_min(cur->left, out_min);
    return summa_kv__rebalance(cur);
}

static SummaKvNode*
summa_kv__avl_remove(SummaKv* db, SummaKvNode* cur, const uint8_t* key, size_t key_len, bool* out_removed) {
    if (!cur)
        return nullptr;

    int c = summa_kv__cmp_bytes(key, key_len, cur->key, cur->key_len);
    if (c < 0) {
        cur->left = summa_kv__avl_remove(db, cur->left, key, key_len, out_removed);
        return summa_kv__rebalance(cur);
    }
    if (c > 0) {
        cur->right = summa_kv__avl_remove(db, cur->right, key, key_len, out_removed);
        return summa_kv__rebalance(cur);
    }

    *out_removed = true;
    db->live_keys--;
    db->live_bytes -= (cur->key_len + cur->val_len);
    db->dead_records++;

    SummaKvNode* left  = cur->left;
    SummaKvNode* right = cur->right;
    summa_kv__free_node_payload(cur, db->opts.encrypted);

    if (!left)
        return right;
    if (!right)
        return left;

    SummaKvNode* succ = nullptr;
    right             = summa_kv__avl_pop_min(right, &succ);
    succ->left        = left;
    succ->right       = right;
    return summa_kv__rebalance(succ);
}

/* ── Frame Payload Codec & Commit Preparation ─────────────────────────────── */

typedef struct SummaKvPreparedOp {
    uint8_t      kind;
    SummaKvNode* put_node;
    uint8_t*     del_key;
    size_t       del_key_len;
} SummaKvPreparedOp;

static size_t summa_kv__put_payload_size(size_t key_len, size_t val_len) {
    return 16u + key_len + val_len; /* key_len(4) + val_len(4) + expires_ms(8) */
}

static size_t summa_kv__del_payload_size(size_t key_len) {
    return 4u + key_len; /* key_len(4) */
}

static void summa_kv__encode_put_payload(
    uint8_t* dst, const uint8_t* key, size_t key_len, const uint8_t* val, size_t val_len, int64_t expires_ms) {
    summa_kv__put_u32_le(dst + 0u, (uint32_t)key_len);
    summa_kv__put_u32_le(dst + 4u, (uint32_t)val_len);
    summa_kv__put_u64_le(dst + 8u, (uint64_t)expires_ms);
    if (key_len > 0u)
        memcpy(dst + 16u, key, key_len);
    if (val_len > 0u)
        memcpy(dst + 16u + key_len, val, val_len);
}

static void summa_kv__encode_del_payload(uint8_t* dst, const uint8_t* key, size_t key_len) {
    summa_kv__put_u32_le(dst + 0u, (uint32_t)key_len);
    if (key_len > 0u)
        memcpy(dst + 4u, key, key_len);
}

static void summa_kv__build_aead_aad(uint8_t aad[10], uint64_t seq, uint8_t frame_type, uint8_t frame_flags) {
    summa_kv__put_u64_le(aad, seq);
    aad[8] = frame_type;
    aad[9] = frame_flags;
}

static SummaKvStatus
summa_kv__append_wal_frame(SummaKv* db, uint8_t frame_type, const uint8_t* plain, size_t plain_len) {
    if (db->in_memory)
        return SUMMA_KV_OK;

    bool    enc         = db->opts.encrypted;
    uint8_t frame_flags = enc ? SUMMA_KV_FRAME_FLAG_ENCRYPTED : 0u;
    size_t  max_rec     = db->opts.max_record_bytes ? db->opts.max_record_bytes : SUMMA_KV_DEFAULT_MAX_RECORD_BYTES;

    if (enc && plain_len > SIZE_MAX - SUMMA_KV_AEAD_OVERHEAD)
        return SUMMA_KV_ERR_TOO_LARGE;
    size_t payload_len = enc ? (plain_len + SUMMA_KV_AEAD_OVERHEAD) : plain_len;
    if (payload_len == 0u || payload_len > max_rec || payload_len > UINT32_MAX)
        return SUMMA_KV_ERR_TOO_LARGE;

    uint8_t* frame = malloc(SUMMA_KV_FRAME_HEADER_SIZE + payload_len);
    if (!frame)
        return SUMMA_KV_ERR_MEM;

    summa_kv__put_u32_le(frame + 0u, (uint32_t)payload_len);
    frame[4] = frame_type;
    frame[5] = frame_flags;
    summa_kv__put_u16_le(frame + 6u, 0u);

    if (enc) {
        uint8_t nonce[12];
        if (!summa_crypto_random_bytes(nonce, sizeof(nonce))) {
            summa_crypto_wipe(frame, SUMMA_KV_FRAME_HEADER_SIZE + payload_len);
            free(frame);
            return SUMMA_KV_ERR_IO;
        }
        uint8_t aad[10];
        summa_kv__build_aead_aad(aad, db->frame_seq, frame_type, frame_flags);
        uint8_t* dst = frame + SUMMA_KV_FRAME_HEADER_SIZE;
        memcpy(dst, nonce, sizeof(nonce));
        bool ok = summa_chacha20_poly1305_encrypt(
            db->opts.encryption_key, nonce, aad, sizeof(aad), plain, plain_len, dst + 12u, dst + 12u + plain_len);
        summa_crypto_wipe(nonce, sizeof(nonce));
        if (!ok) {
            summa_crypto_wipe(frame, SUMMA_KV_FRAME_HEADER_SIZE + payload_len);
            free(frame);
            return SUMMA_KV_ERR_IO;
        }
    } else {
        memcpy(frame + SUMMA_KV_FRAME_HEADER_SIZE, plain, plain_len);
    }

    uint32_t crc = summa_deflate_crc32(0u, frame, 8u);
    crc          = summa_deflate_crc32(crc, frame + SUMMA_KV_FRAME_HEADER_SIZE, payload_len);
    summa_kv__put_u32_le(frame + 8u, crc);

    if (lseek(db->fd, (off_t)db->wal_bytes, SEEK_SET) < 0 ||
        !summa_kv__write_all(db->fd, frame, SUMMA_KV_FRAME_HEADER_SIZE + payload_len)) {
        if (ftruncate(db->fd, (off_t)db->wal_bytes) != 0) {
            /* Best-effort rollback of partial WAL write before returning SUMMA_KV_ERR_IO. */
        }
        if (enc)
            summa_crypto_wipe(frame, SUMMA_KV_FRAME_HEADER_SIZE + payload_len);
        free(frame);
        return SUMMA_KV_ERR_IO;
    }

    if (db->opts.sync_mode != SUMMA_KV_SYNC_NONE && !summa_kv__sync_fd(db->fd)) {
        if (enc)
            summa_crypto_wipe(frame, SUMMA_KV_FRAME_HEADER_SIZE + payload_len);
        free(frame);
        return SUMMA_KV_ERR_IO;
    }

    if (enc)
        summa_crypto_wipe(frame, SUMMA_KV_FRAME_HEADER_SIZE + payload_len);
    free(frame);

    db->wal_bytes += (uint64_t)(SUMMA_KV_FRAME_HEADER_SIZE + payload_len);
    db->frame_seq++;
    db->total_commits++;
    return SUMMA_KV_OK;
}

static void summa_kv__apply_prepared_op(SummaKv* db, SummaKvPreparedOp* op) {
    if (op->kind == SUMMA_KV_OP_PUT) {
        db->root     = summa_kv__avl_upsert(db, db->root, op->put_node);
        op->put_node = nullptr;
    } else {
        bool removed = false;
        db->root     = summa_kv__avl_remove(db, db->root, op->del_key, op->del_key_len, &removed);
        if (!removed)
            db->dead_records++;
        free(op->del_key);
        op->del_key = nullptr;
    }
}

/* ── WAL Replay & Crash Recovery ──────────────────────────────────────────── */

static SummaKvStatus summa_kv__replay_single_put(SummaKv* db, const uint8_t* p, size_t len, size_t* out_consumed) {
    if (len < 16u)
        return SUMMA_KV_ERR_CORRUPT;
    uint32_t klen = summa_kv__get_u32_le(p + 0u);
    uint32_t vlen = summa_kv__get_u32_le(p + 4u);
    int64_t  exp  = (int64_t)summa_kv__get_u64_le(p + 8u);
    if ((size_t)klen > len - 16u || (size_t)vlen > len - 16u - (size_t)klen)
        return SUMMA_KV_ERR_CORRUPT;

    SummaKvNode* node = summa_kv__alloc_node(p + 16u, (size_t)klen, p + 16u + (size_t)klen, (size_t)vlen, exp);
    if (!node)
        return SUMMA_KV_ERR_MEM;

    db->root      = summa_kv__avl_upsert(db, db->root, node);
    *out_consumed = 16u + (size_t)klen + (size_t)vlen;
    return SUMMA_KV_OK;
}

static SummaKvStatus summa_kv__replay_single_del(SummaKv* db, const uint8_t* p, size_t len, size_t* out_consumed) {
    if (len < 4u)
        return SUMMA_KV_ERR_CORRUPT;
    uint32_t klen = summa_kv__get_u32_le(p + 0u);
    if ((size_t)klen > len - 4u)
        return SUMMA_KV_ERR_CORRUPT;

    bool removed = false;
    db->root     = summa_kv__avl_remove(db, db->root, p + 4u, (size_t)klen, &removed);
    if (!removed)
        db->dead_records++;
    *out_consumed = 4u + (size_t)klen;
    return SUMMA_KV_OK;
}

static SummaKvStatus summa_kv__replay_payload(SummaKv* db, uint8_t frame_type, const uint8_t* plain, size_t plen) {
    if (frame_type == SUMMA_KV_FRAME_PUT) {
        size_t        consumed = 0u;
        SummaKvStatus st       = summa_kv__replay_single_put(db, plain, plen, &consumed);
        if (st != SUMMA_KV_OK)
            return st;
        return (consumed == plen) ? SUMMA_KV_OK : SUMMA_KV_ERR_CORRUPT;
    }
    if (frame_type == SUMMA_KV_FRAME_DEL) {
        size_t        consumed = 0u;
        SummaKvStatus st       = summa_kv__replay_single_del(db, plain, plen, &consumed);
        if (st != SUMMA_KV_OK)
            return st;
        return (consumed == plen) ? SUMMA_KV_OK : SUMMA_KV_ERR_CORRUPT;
    }
    if (frame_type == SUMMA_KV_FRAME_BATCH) {
        if (plen < 4u)
            return SUMMA_KV_ERR_CORRUPT;
        uint32_t op_count = summa_kv__get_u32_le(plain);
        size_t   pos      = 4u;
        for (uint32_t i = 0u; i < op_count; ++i) {
            if (pos >= plen)
                return SUMMA_KV_ERR_CORRUPT;
            uint8_t       kind     = plain[pos++];
            size_t        consumed = 0u;
            SummaKvStatus st       = SUMMA_KV_ERR_CORRUPT;
            if (kind == SUMMA_KV_OP_PUT) {
                st = summa_kv__replay_single_put(db, plain + pos, plen - pos, &consumed);
            } else if (kind == SUMMA_KV_OP_DEL) {
                st = summa_kv__replay_single_del(db, plain + pos, plen - pos, &consumed);
            } else {
                return SUMMA_KV_ERR_CORRUPT;
            }
            if (st != SUMMA_KV_OK)
                return st;
            pos += consumed;
        }
        return (pos == plen) ? SUMMA_KV_OK : SUMMA_KV_ERR_CORRUPT;
    }
    return SUMMA_KV_ERR_CORRUPT;
}

static size_t summa_kv__purge_expired_unlocked(SummaKv* db, int64_t now_ms) {
    /* Collect expired keys cleanly into small dynamic list, then remove each. */
    typedef struct {
        uint8_t* key;
        size_t   len;
    } DeadKey;

    size_t   stack_cap = 128u;
    DeadKey* expired   = nullptr;
    size_t   exp_len   = 0u;
    size_t   exp_cap   = 0u;

    SummaKvNode** stack = malloc(stack_cap * sizeof(*stack));
    if (!stack)
        return 0u;
    size_t       sp  = 0u;
    SummaKvNode* cur = db->root;

    while (cur || sp > 0u) {
        while (cur) {
            if (sp == stack_cap) {
                size_t        ncap = stack_cap * 2u;
                SummaKvNode** ns   = realloc(stack, ncap * sizeof(*stack));
                if (!ns) {
                    sp  = 0u;
                    cur = nullptr;
                    break;
                }
                stack     = ns;
                stack_cap = ncap;
            }
            stack[sp++] = cur;
            cur         = cur->left;
        }
        if (sp == 0u)
            break;
        cur = stack[--sp];
        if (summa_kv__is_expired(cur, now_ms)) {
            if (exp_len == exp_cap) {
                size_t   ncap = exp_cap ? exp_cap * 2u : 16u;
                DeadKey* nk   = realloc(expired, ncap * sizeof(*expired));
                if (!nk) {
                    cur = nullptr;
                    break;
                }
                expired = nk;
                exp_cap = ncap;
            }
            uint8_t* kcopy = malloc(cur->key_len + 1u);
            if (kcopy) {
                if (cur->key_len > 0u)
                    memcpy(kcopy, cur->key, cur->key_len);
                kcopy[cur->key_len]  = '\0';
                expired[exp_len].key = kcopy;
                expired[exp_len].len = cur->key_len;
                exp_len++;
            }
        }
        cur = cur->right;
    }
    free(stack);

    size_t purged = 0u;
    for (size_t i = 0u; i < exp_len; ++i) {
        bool removed = false;
        db->root     = summa_kv__avl_remove(db, db->root, expired[i].key, expired[i].len, &removed);
        if (removed)
            purged++;
        free(expired[i].key);
    }
    free(expired);
    return purged;
}

static SummaKvStatus summa_kv__replay_wal(SummaKv* db, uint64_t file_size) {
    uint8_t hdr[SUMMA_KV_WAL_HEADER_SIZE];
    if (lseek(db->fd, 0, SEEK_SET) < 0 || !summa_kv__read_exact(db->fd, hdr, sizeof(hdr), nullptr))
        return SUMMA_KV_ERR_IO;

    if (memcmp(hdr, SUMMA_KV_WAL_MAGIC, 8u) != 0 || summa_kv__get_u32_le(hdr + 8u) != SUMMA_KV_WAL_VERSION)
        return SUMMA_KV_ERR_CORRUPT;

    uint32_t file_flags = summa_kv__get_u32_le(hdr + 12u);
    if ((file_flags & ~SUMMA_KV_FILE_FLAG_ENCRYPTED) != 0u)
        return SUMMA_KV_ERR_CORRUPT;

    bool file_encrypted = (file_flags & SUMMA_KV_FILE_FLAG_ENCRYPTED) != 0u;
    if (file_encrypted != db->opts.encrypted)
        return SUMMA_KV_ERR_AUTH;

    uint64_t offset  = SUMMA_KV_WAL_HEADER_SIZE;
    size_t   max_rec = db->opts.max_record_bytes ? db->opts.max_record_bytes : SUMMA_KV_DEFAULT_MAX_RECORD_BYTES;

    while (offset < file_size) {
        uint64_t last_good = offset;
        uint64_t remaining = file_size - offset;
        if (remaining < SUMMA_KV_FRAME_HEADER_SIZE) {
            if (!db->opts.truncate_corrupt_tail)
                return SUMMA_KV_ERR_CORRUPT;
            db->recovered_torn_bytes = remaining;
            if (!db->opts.read_only && ftruncate(db->fd, (off_t)last_good) != 0)
                return SUMMA_KV_ERR_IO;
            break;
        }

        uint8_t fhdr[SUMMA_KV_FRAME_HEADER_SIZE];
        if (!summa_kv__read_exact(db->fd, fhdr, sizeof(fhdr), nullptr))
            return SUMMA_KV_ERR_IO;

        uint32_t frame_len   = summa_kv__get_u32_le(fhdr + 0u);
        uint8_t  frame_type  = fhdr[4];
        uint8_t  frame_flags = fhdr[5];
        uint16_t reserved    = summa_kv__get_u16_le(fhdr + 6u);
        uint32_t expect_crc  = summa_kv__get_u32_le(fhdr + 8u);

        bool header_sane = (frame_len > 0u) && ((size_t)frame_len <= max_rec) &&
                           ((uint64_t)frame_len <= remaining - SUMMA_KV_FRAME_HEADER_SIZE) &&
                           (frame_type >= SUMMA_KV_FRAME_PUT && frame_type <= SUMMA_KV_FRAME_BATCH) &&
                           ((frame_flags & ~SUMMA_KV_FRAME_FLAG_ENCRYPTED) == 0u) && (reserved == 0u);

        if (!header_sane) {
            if (!db->opts.truncate_corrupt_tail)
                return SUMMA_KV_ERR_CORRUPT;
            db->recovered_torn_bytes = remaining;
            if (!db->opts.read_only && ftruncate(db->fd, (off_t)last_good) != 0)
                return SUMMA_KV_ERR_IO;
            break;
        }

        uint8_t* payload = malloc((size_t)frame_len);
        if (!payload)
            return SUMMA_KV_ERR_MEM;

        if (!summa_kv__read_exact(db->fd, payload, (size_t)frame_len, nullptr)) {
            free(payload);
            return SUMMA_KV_ERR_IO;
        }

        uint32_t actual_crc = summa_deflate_crc32(0u, fhdr, 8u);
        actual_crc          = summa_deflate_crc32(actual_crc, payload, (size_t)frame_len);

        if (actual_crc != expect_crc) {
            free(payload);
            if (!db->opts.truncate_corrupt_tail)
                return SUMMA_KV_ERR_CORRUPT;
            db->recovered_torn_bytes = remaining;
            if (!db->opts.read_only && ftruncate(db->fd, (off_t)last_good) != 0)
                return SUMMA_KV_ERR_IO;
            break;
        }

        bool frame_enc = (frame_flags & SUMMA_KV_FRAME_FLAG_ENCRYPTED) != 0u;
        if (frame_enc != db->opts.encrypted) {
            free(payload);
            return SUMMA_KV_ERR_AUTH;
        }

        SummaKvStatus st = SUMMA_KV_OK;
        if (frame_enc) {
            if ((size_t)frame_len < SUMMA_KV_AEAD_OVERHEAD) {
                free(payload);
                return SUMMA_KV_ERR_CORRUPT;
            }
            size_t   plain_len = (size_t)frame_len - SUMMA_KV_AEAD_OVERHEAD;
            uint8_t* plain     = malloc(plain_len + 1u);
            if (!plain) {
                free(payload);
                return SUMMA_KV_ERR_MEM;
            }
            uint8_t aad[10];
            summa_kv__build_aead_aad(aad, db->frame_seq, frame_type, frame_flags);
            bool aead_ok = summa_chacha20_poly1305_decrypt(db->opts.encryption_key,
                                                           payload,
                                                           aad,
                                                           sizeof(aad),
                                                           payload + 12u,
                                                           plain_len,
                                                           payload + 12u + plain_len,
                                                           plain);
            if (!aead_ok) {
                summa_crypto_wipe(plain, plain_len + 1u);
                free(plain);
                free(payload);
                return SUMMA_KV_ERR_AUTH;
            }
            st = summa_kv__replay_payload(db, frame_type, plain, plain_len);
            summa_crypto_wipe(plain, plain_len + 1u);
            free(plain);
        } else {
            st = summa_kv__replay_payload(db, frame_type, payload, (size_t)frame_len);
        }

        free(payload);
        if (st != SUMMA_KV_OK)
            return st;

        offset += SUMMA_KV_FRAME_HEADER_SIZE + (uint64_t)frame_len;
        db->frame_seq++;
        db->total_commits++;
    }

    db->wal_bytes = offset;
    if (db->recovered_torn_bytes > 0u && !db->opts.read_only && db->opts.sync_mode != SUMMA_KV_SYNC_NONE)
        (void)summa_kv__sync_fd(db->fd);

    /* Remove already-expired records from RAM so stats reflect live keys immediately on open. */
    (void)summa_kv__purge_expired_unlocked(db, summa_kv__now_ms(&db->opts));
    return SUMMA_KV_OK;
}

/* ── Public Lifecycle & Maintenance API ───────────────────────────────────── */

const char* summa_kv_status_str(SummaKvStatus status) {
    switch (status) {
    case SUMMA_KV_OK:
        return "ok";
    case SUMMA_KV_NOT_FOUND:
        return "not_found";
    case SUMMA_KV_ERR_INVALID_ARG:
        return "invalid_argument";
    case SUMMA_KV_ERR_IO:
        return "io_error";
    case SUMMA_KV_ERR_CORRUPT:
        return "corrupt_wal";
    case SUMMA_KV_ERR_AUTH:
        return "auth_failed";
    case SUMMA_KV_ERR_READ_ONLY:
        return "read_only";
    case SUMMA_KV_ERR_TOO_LARGE:
        return "record_too_large";
    case SUMMA_KV_ERR_MEM:
        return "out_of_memory";
    default:
        return "unknown_error";
    }
}

SummaKvOptions summa_kv_options_default(void) {
    return (SummaKvOptions){
        .sync_mode             = SUMMA_KV_SYNC_COMMIT,
        .read_only             = false,
        .create_if_missing     = true,
        .truncate_corrupt_tail = true,
        .encrypted             = false,
        .encryption_key        = {0},
        .max_record_bytes      = SUMMA_KV_DEFAULT_MAX_RECORD_BYTES,
        .now_ms_fn             = nullptr,
        .now_ms_ctx            = nullptr,
    };
}

SummaKvStatus summa_kv_open(const char* path, const SummaKvOptions* opts, SummaKv** out_db) {
    if (!out_db)
        return SUMMA_KV_ERR_INVALID_ARG;
    *out_db = nullptr;

    SummaKvOptions eff = opts ? *opts : summa_kv_options_default();
    if (eff.max_record_bytes == 0u)
        eff.max_record_bytes = SUMMA_KV_DEFAULT_MAX_RECORD_BYTES;

    SummaKv* db = calloc(1u, sizeof(*db));
    if (!db)
        return SUMMA_KV_ERR_MEM;
    db->fd   = -1;
    db->opts = eff;

    if (pthread_rwlock_init(&db->rwlock, nullptr) != 0) {
        summa_crypto_wipe(db->opts.encryption_key, sizeof(db->opts.encryption_key));
        free(db);
        return SUMMA_KV_ERR_MEM;
    }
    db->rwlock_init = true;

    bool is_mem = (!path || strcmp(path, ":memory:") == 0);
    if (is_mem) {
        db->in_memory = true;
        *out_db       = db;
        return SUMMA_KV_OK;
    }
    if (!*path) {
        summa_kv_close(db);
        return SUMMA_KV_ERR_INVALID_ARG;
    }

    size_t plen = strlen(path);
    db->path    = malloc(plen + 1u);
    if (!db->path) {
        summa_kv_close(db);
        return SUMMA_KV_ERR_MEM;
    }
    memcpy(db->path, path, plen + 1u);

    int oflags = eff.read_only ? O_RDONLY : (eff.create_if_missing ? (O_RDWR | O_CREAT) : O_RDWR);
    db->fd     = open(db->path, oflags, 0600);
    if (db->fd < 0) {
        summa_kv_close(db);
        return SUMMA_KV_ERR_IO;
    }

    off_t end_off = lseek(db->fd, 0, SEEK_END);
    if (end_off < 0) {
        summa_kv_close(db);
        return SUMMA_KV_ERR_IO;
    }
    uint64_t fsize = (uint64_t)end_off;

    if (fsize == 0u) {
        if (eff.read_only) {
            summa_kv_close(db);
            return SUMMA_KV_ERR_CORRUPT;
        }
        uint8_t hdr[SUMMA_KV_WAL_HEADER_SIZE];
        memcpy(hdr, SUMMA_KV_WAL_MAGIC, 8u);
        summa_kv__put_u32_le(hdr + 8u, SUMMA_KV_WAL_VERSION);
        summa_kv__put_u32_le(hdr + 12u, eff.encrypted ? SUMMA_KV_FILE_FLAG_ENCRYPTED : 0u);
        if (!summa_kv__write_all(db->fd, hdr, sizeof(hdr))) {
            summa_kv_close(db);
            return SUMMA_KV_ERR_IO;
        }
        if (eff.sync_mode != SUMMA_KV_SYNC_NONE && !summa_kv__sync_fd(db->fd)) {
            summa_kv_close(db);
            return SUMMA_KV_ERR_IO;
        }
        if (eff.sync_mode == SUMMA_KV_SYNC_ALWAYS)
            summa_kv__sync_parent_dir(db->path);
        db->wal_bytes = SUMMA_KV_WAL_HEADER_SIZE;
    } else if (fsize < SUMMA_KV_WAL_HEADER_SIZE) {
        summa_kv_close(db);
        return SUMMA_KV_ERR_CORRUPT;
    } else {
        SummaKvStatus st = summa_kv__replay_wal(db, fsize);
        if (st != SUMMA_KV_OK) {
            summa_kv_close(db);
            return st;
        }
    }

    *out_db = db;
    return SUMMA_KV_OK;
}

void summa_kv_close(SummaKv* db) {
    if (!db)
        return;
    if (db->fd >= 0) {
        close(db->fd);
        db->fd = -1;
    }
    summa_kv__free_tree(db->root, db->opts.encrypted);
    db->root = nullptr;
    free(db->path);
    db->path = nullptr;
    if (db->rwlock_init) {
        pthread_rwlock_destroy(&db->rwlock);
        db->rwlock_init = false;
    }
    summa_crypto_wipe(db->opts.encryption_key, sizeof(db->opts.encryption_key));
    free(db);
}

SummaKvStatus summa_kv_sync(SummaKv* db) {
    if (!db)
        return SUMMA_KV_ERR_INVALID_ARG;
    pthread_rwlock_wrlock(&db->rwlock);
    SummaKvStatus st = SUMMA_KV_OK;
    if (!db->in_memory && db->opts.read_only) {
        st = SUMMA_KV_ERR_READ_ONLY;
    } else if (!db->in_memory && !summa_kv__sync_fd(db->fd)) {
        st = SUMMA_KV_ERR_IO;
    }
    pthread_rwlock_unlock(&db->rwlock);
    return st;
}

static bool summa_kv__compact_write_tree(const SummaKvNode* n, SummaKv* tmp_db, SummaKvStatus* out_err) {
    if (!n)
        return true;
    if (!summa_kv__compact_write_tree(n->left, tmp_db, out_err))
        return false;

    size_t   plain_len = summa_kv__put_payload_size(n->key_len, n->val_len);
    uint8_t* plain     = malloc(plain_len);
    if (!plain) {
        *out_err = SUMMA_KV_ERR_MEM;
        return false;
    }
    summa_kv__encode_put_payload(plain, n->key, n->key_len, n->val, n->val_len, n->expires_ms);
    SummaKvStatus st = summa_kv__append_wal_frame(tmp_db, SUMMA_KV_FRAME_PUT, plain, plain_len);
    if (tmp_db->opts.encrypted)
        summa_crypto_wipe(plain, plain_len);
    free(plain);
    if (st != SUMMA_KV_OK) {
        *out_err = st;
        return false;
    }

    return summa_kv__compact_write_tree(n->right, tmp_db, out_err);
}

SummaKvStatus summa_kv_compact(SummaKv* db) {
    if (!db)
        return SUMMA_KV_ERR_INVALID_ARG;
    pthread_rwlock_wrlock(&db->rwlock);
    if (db->opts.read_only) {
        pthread_rwlock_unlock(&db->rwlock);
        return SUMMA_KV_ERR_READ_ONLY;
    }

    (void)summa_kv__purge_expired_unlocked(db, summa_kv__now_ms(&db->opts));

    if (db->in_memory) {
        db->dead_records = 0u;
        db->compactions++;
        pthread_rwlock_unlock(&db->rwlock);
        return SUMMA_KV_OK;
    }

    size_t plen     = strlen(db->path);
    char*  tmp_path = malloc(plen + 32u);
    if (!tmp_path) {
        pthread_rwlock_unlock(&db->rwlock);
        return SUMMA_KV_ERR_MEM;
    }
    snprintf(tmp_path, plen + 32u, "%s.compact.tmp", db->path);

    int tfd = open(tmp_path, O_RDWR | O_CREAT | O_TRUNC, 0600);
    if (tfd < 0) {
        free(tmp_path);
        pthread_rwlock_unlock(&db->rwlock);
        return SUMMA_KV_ERR_IO;
    }

    uint8_t hdr[SUMMA_KV_WAL_HEADER_SIZE];
    memcpy(hdr, SUMMA_KV_WAL_MAGIC, 8u);
    summa_kv__put_u32_le(hdr + 8u, SUMMA_KV_WAL_VERSION);
    summa_kv__put_u32_le(hdr + 12u, db->opts.encrypted ? SUMMA_KV_FILE_FLAG_ENCRYPTED : 0u);
    if (!summa_kv__write_all(tfd, hdr, sizeof(hdr))) {
        close(tfd);
        unlink(tmp_path);
        free(tmp_path);
        pthread_rwlock_unlock(&db->rwlock);
        return SUMMA_KV_ERR_IO;
    }

    SummaKv tmp_db = {
        .fd        = tfd,
        .in_memory = false,
        .opts      = db->opts,
        .wal_bytes = SUMMA_KV_WAL_HEADER_SIZE,
        .frame_seq = 0u,
    };
    tmp_db.opts.sync_mode = SUMMA_KV_SYNC_NONE; /* fsync once at the end before rename */

    SummaKvStatus st = SUMMA_KV_OK;
    if (!summa_kv__compact_write_tree(db->root, &tmp_db, &st)) {
        summa_crypto_wipe(tmp_db.opts.encryption_key, sizeof(tmp_db.opts.encryption_key));
        close(tfd);
        unlink(tmp_path);
        free(tmp_path);
        pthread_rwlock_unlock(&db->rwlock);
        return st;
    }

    if (!summa_kv__sync_fd(tfd)) {
        summa_crypto_wipe(tmp_db.opts.encryption_key, sizeof(tmp_db.opts.encryption_key));
        close(tfd);
        unlink(tmp_path);
        free(tmp_path);
        pthread_rwlock_unlock(&db->rwlock);
        return SUMMA_KV_ERR_IO;
    }
    close(tfd);

    if (db->fd >= 0) {
        close(db->fd);
        db->fd = -1;
    }
    if (rename(tmp_path, db->path) != 0) {
        summa_crypto_wipe(tmp_db.opts.encryption_key, sizeof(tmp_db.opts.encryption_key));
        unlink(tmp_path);
        free(tmp_path);
        db->fd = open(db->path, O_RDWR, 0600);
        pthread_rwlock_unlock(&db->rwlock);
        return SUMMA_KV_ERR_IO;
    }
    free(tmp_path);

    if (db->opts.sync_mode != SUMMA_KV_SYNC_NONE)
        summa_kv__sync_parent_dir(db->path);

    db->fd = open(db->path, O_RDWR, 0600);
    if (db->fd < 0) {
        summa_crypto_wipe(tmp_db.opts.encryption_key, sizeof(tmp_db.opts.encryption_key));
        pthread_rwlock_unlock(&db->rwlock);
        return SUMMA_KV_ERR_IO;
    }

    db->wal_bytes    = tmp_db.wal_bytes;
    db->frame_seq    = tmp_db.frame_seq;
    db->dead_records = 0u;
    db->compactions++;
    summa_crypto_wipe(tmp_db.opts.encryption_key, sizeof(tmp_db.opts.encryption_key));
    pthread_rwlock_unlock(&db->rwlock);
    return SUMMA_KV_OK;
}

SummaKvStatus summa_kv_stats(SummaKv* db, SummaKvStats* out_stats) {
    if (!db || !out_stats)
        return SUMMA_KV_ERR_INVALID_ARG;
    pthread_rwlock_rdlock(&db->rwlock);
    *out_stats = (SummaKvStats){
        .live_keys            = db->live_keys,
        .live_bytes           = db->live_bytes,
        .wal_bytes            = db->wal_bytes,
        .dead_records         = db->dead_records,
        .total_commits        = db->total_commits,
        .compactions          = db->compactions,
        .recovered_torn_bytes = db->recovered_torn_bytes,
        .encrypted            = db->opts.encrypted,
        .in_memory            = db->in_memory,
    };
    pthread_rwlock_unlock(&db->rwlock);
    return SUMMA_KV_OK;
}

SummaKvStatus summa_kv_purge_expired(SummaKv* db, size_t* out_purged) {
    if (out_purged)
        *out_purged = 0u;
    if (!db)
        return SUMMA_KV_ERR_INVALID_ARG;
    pthread_rwlock_wrlock(&db->rwlock);
    if (db->opts.read_only) {
        pthread_rwlock_unlock(&db->rwlock);
        return SUMMA_KV_ERR_READ_ONLY;
    }
    size_t n = summa_kv__purge_expired_unlocked(db, summa_kv__now_ms(&db->opts));
    if (out_purged)
        *out_purged = n;
    pthread_rwlock_unlock(&db->rwlock);
    return SUMMA_KV_OK;
}

/* ── Point CRUD & CAS Implementation ──────────────────────────────────────── */

static SummaKvStatus summa_kv__put_unlocked(
    SummaKv* db, const uint8_t* key, size_t key_len, const uint8_t* val, size_t val_len, int64_t ttl_ms) {
    if (db->opts.read_only)
        return SUMMA_KV_ERR_READ_ONLY;

    int64_t      expires_ms = summa_kv__ttl_to_deadline(&db->opts, ttl_ms);
    SummaKvNode* fresh      = summa_kv__alloc_node(key, key_len, val, val_len, expires_ms);
    if (!fresh)
        return SUMMA_KV_ERR_MEM;

    if (!db->in_memory) {
        size_t   plain_len = summa_kv__put_payload_size(key_len, val_len);
        uint8_t* plain     = malloc(plain_len);
        if (!plain) {
            summa_kv__free_node_payload(fresh, db->opts.encrypted);
            return SUMMA_KV_ERR_MEM;
        }
        summa_kv__encode_put_payload(plain, key, key_len, val, val_len, expires_ms);
        SummaKvStatus st = summa_kv__append_wal_frame(db, SUMMA_KV_FRAME_PUT, plain, plain_len);
        if (db->opts.encrypted)
            summa_crypto_wipe(plain, plain_len);
        free(plain);
        if (st != SUMMA_KV_OK) {
            summa_kv__free_node_payload(fresh, db->opts.encrypted);
            return st;
        }
    } else {
        db->total_commits++;
    }

    db->root = summa_kv__avl_upsert(db, db->root, fresh);
    return SUMMA_KV_OK;
}

SummaKvStatus
summa_kv_put_ttl(SummaKv* db, const uint8_t* key, size_t key_len, const uint8_t* val, size_t val_len, int64_t ttl_ms) {
    if (!db || (key_len > 0u && !key) || (val_len > 0u && !val))
        return SUMMA_KV_ERR_INVALID_ARG;
    pthread_rwlock_wrlock(&db->rwlock);
    SummaKvStatus st = summa_kv__put_unlocked(db, key, key_len, val, val_len, ttl_ms);
    pthread_rwlock_unlock(&db->rwlock);
    return st;
}

SummaKvStatus summa_kv_put(SummaKv* db, const uint8_t* key, size_t key_len, const uint8_t* val, size_t val_len) {
    return summa_kv_put_ttl(db, key, key_len, val, val_len, 0);
}

SummaKvStatus summa_kv_get(SummaKv* db, const uint8_t* key, size_t key_len, uint8_t** out_val, size_t* out_len) {
    if (out_val)
        *out_val = nullptr;
    if (out_len)
        *out_len = 0u;
    if (!db || (key_len > 0u && !key) || !out_val)
        return SUMMA_KV_ERR_INVALID_ARG;

    pthread_rwlock_rdlock(&db->rwlock);
    const SummaKvNode* n = summa_kv__find_node(db->root, key, key_len);
    if (!n || summa_kv__is_expired(n, summa_kv__now_ms(&db->opts))) {
        pthread_rwlock_unlock(&db->rwlock);
        return SUMMA_KV_NOT_FOUND;
    }

    uint8_t* copy = malloc(n->val_len + 1u);
    if (!copy) {
        pthread_rwlock_unlock(&db->rwlock);
        return SUMMA_KV_ERR_MEM;
    }
    if (n->val_len > 0u)
        memcpy(copy, n->val, n->val_len);
    copy[n->val_len] = '\0';
    size_t len       = n->val_len;
    pthread_rwlock_unlock(&db->rwlock);

    *out_val = copy;
    if (out_len)
        *out_len = len;
    return SUMMA_KV_OK;
}

SummaKvStatus summa_kv_exists(SummaKv* db, const uint8_t* key, size_t key_len, bool* out_exists) {
    if (out_exists)
        *out_exists = false;
    if (!db || (key_len > 0u && !key) || !out_exists)
        return SUMMA_KV_ERR_INVALID_ARG;

    pthread_rwlock_rdlock(&db->rwlock);
    const SummaKvNode* n = summa_kv__find_node(db->root, key, key_len);
    *out_exists          = (n != nullptr) && !summa_kv__is_expired(n, summa_kv__now_ms(&db->opts));
    pthread_rwlock_unlock(&db->rwlock);
    return SUMMA_KV_OK;
}

SummaKvStatus summa_kv_delete(SummaKv* db, const uint8_t* key, size_t key_len) {
    if (!db || (key_len > 0u && !key))
        return SUMMA_KV_ERR_INVALID_ARG;

    pthread_rwlock_wrlock(&db->rwlock);
    if (db->opts.read_only) {
        pthread_rwlock_unlock(&db->rwlock);
        return SUMMA_KV_ERR_READ_ONLY;
    }

    const SummaKvNode* existing = summa_kv__find_node(db->root, key, key_len);
    bool               was_live = existing && !summa_kv__is_expired(existing, summa_kv__now_ms(&db->opts));
    if (!existing) {
        pthread_rwlock_unlock(&db->rwlock);
        return SUMMA_KV_NOT_FOUND;
    }

    if (!db->in_memory) {
        size_t   plain_len = summa_kv__del_payload_size(key_len);
        uint8_t* plain     = malloc(plain_len);
        if (!plain) {
            pthread_rwlock_unlock(&db->rwlock);
            return SUMMA_KV_ERR_MEM;
        }
        summa_kv__encode_del_payload(plain, key, key_len);
        SummaKvStatus st = summa_kv__append_wal_frame(db, SUMMA_KV_FRAME_DEL, plain, plain_len);
        if (db->opts.encrypted)
            summa_crypto_wipe(plain, plain_len);
        free(plain);
        if (st != SUMMA_KV_OK) {
            pthread_rwlock_unlock(&db->rwlock);
            return st;
        }
    } else {
        db->total_commits++;
    }

    bool removed = false;
    db->root     = summa_kv__avl_remove(db, db->root, key, key_len, &removed);
    pthread_rwlock_unlock(&db->rwlock);
    return was_live ? SUMMA_KV_OK : SUMMA_KV_NOT_FOUND;
}

SummaKvStatus summa_kv_cas(SummaKv*       db,
                           const uint8_t* key,
                           size_t         key_len,
                           bool           has_expected,
                           const uint8_t* expected_val,
                           size_t         expected_len,
                           const uint8_t* new_val,
                           size_t         new_len,
                           int64_t        ttl_ms,
                           bool*          out_swapped) {
    if (out_swapped)
        *out_swapped = false;
    if (!db || (key_len > 0u && !key) || (has_expected && expected_len > 0u && !expected_val) ||
        (new_len > 0u && !new_val) || !out_swapped) {
        return SUMMA_KV_ERR_INVALID_ARG;
    }

    pthread_rwlock_wrlock(&db->rwlock);
    if (db->opts.read_only) {
        pthread_rwlock_unlock(&db->rwlock);
        return SUMMA_KV_ERR_READ_ONLY;
    }

    int64_t            now_ms   = summa_kv__now_ms(&db->opts);
    const SummaKvNode* existing = summa_kv__find_node(db->root, key, key_len);
    bool               live     = (existing != nullptr) && !summa_kv__is_expired(existing, now_ms);

    bool matches = false;
    if (!has_expected) {
        matches = !live;
    } else if (live && existing->val_len == expected_len) {
        matches = (expected_len == 0u) || (memcmp(existing->val, expected_val, expected_len) == 0);
    }

    if (!matches) {
        pthread_rwlock_unlock(&db->rwlock);
        *out_swapped = false;
        return SUMMA_KV_OK;
    }

    SummaKvStatus st = summa_kv__put_unlocked(db, key, key_len, new_val, new_len, ttl_ms);
    pthread_rwlock_unlock(&db->rwlock);
    if (st == SUMMA_KV_OK)
        *out_swapped = true;
    return st;
}

SummaKvStatus summa_kv_put_cstr(SummaKv* db, const char* key, const char* val) {
    if (!key || !val)
        return SUMMA_KV_ERR_INVALID_ARG;
    return summa_kv_put(db, (const uint8_t*)key, strlen(key), (const uint8_t*)val, strlen(val));
}

SummaKvStatus summa_kv_get_cstr(SummaKv* db, const char* key, char** out_val) {
    if (out_val)
        *out_val = nullptr;
    if (!key || !out_val)
        return SUMMA_KV_ERR_INVALID_ARG;
    uint8_t*      raw = nullptr;
    size_t        len = 0u;
    SummaKvStatus st  = summa_kv_get(db, (const uint8_t*)key, strlen(key), &raw, &len);
    if (st == SUMMA_KV_OK)
        *out_val = (char*)raw;
    return st;
}

SummaKvStatus summa_kv_delete_cstr(SummaKv* db, const char* key) {
    if (!key)
        return SUMMA_KV_ERR_INVALID_ARG;
    return summa_kv_delete(db, (const uint8_t*)key, strlen(key));
}

/* ── Atomic Write Batch Implementation ────────────────────────────────────── */

SummaKvBatch* summa_kv_batch_create(void) {
    return calloc(1u, sizeof(SummaKvBatch));
}

void summa_kv_batch_clear(SummaKvBatch* batch) {
    if (!batch)
        return;
    for (size_t i = 0u; i < batch->len; ++i) {
        free(batch->ops[i].key);
        free(batch->ops[i].val);
    }
    batch->len = 0u;
}

void summa_kv_batch_destroy(SummaKvBatch* batch) {
    if (!batch)
        return;
    summa_kv_batch_clear(batch);
    free(batch->ops);
    free(batch);
}

static SummaKvStatus summa_kv__batch_push(SummaKvBatch*  batch,
                                          uint8_t        kind,
                                          const uint8_t* key,
                                          size_t         key_len,
                                          const uint8_t* val,
                                          size_t         val_len,
                                          int64_t        ttl_ms) {
    if (!batch || (key_len > 0u && !key) || (kind == SUMMA_KV_OP_PUT && val_len > 0u && !val))
        return SUMMA_KV_ERR_INVALID_ARG;

    if (batch->len == batch->cap) {
        size_t          ncap = batch->cap ? batch->cap * 2u : 16u;
        SummaKvBatchOp* nops = realloc(batch->ops, ncap * sizeof(*nops));
        if (!nops)
            return SUMMA_KV_ERR_MEM;
        batch->ops = nops;
        batch->cap = ncap;
    }

    uint8_t* kcopy = malloc(key_len + 1u);
    if (!kcopy)
        return SUMMA_KV_ERR_MEM;
    if (key_len > 0u)
        memcpy(kcopy, key, key_len);
    kcopy[key_len] = '\0';

    uint8_t* vcopy = nullptr;
    if (kind == SUMMA_KV_OP_PUT) {
        vcopy = malloc(val_len + 1u);
        if (!vcopy) {
            free(kcopy);
            return SUMMA_KV_ERR_MEM;
        }
        if (val_len > 0u)
            memcpy(vcopy, val, val_len);
        vcopy[val_len] = '\0';
    }

    batch->ops[batch->len++] = (SummaKvBatchOp){
        .kind    = kind,
        .key     = kcopy,
        .key_len = key_len,
        .val     = vcopy,
        .val_len = val_len,
        .ttl_ms  = ttl_ms,
    };
    return SUMMA_KV_OK;
}

SummaKvStatus
summa_kv_batch_put(SummaKvBatch* batch, const uint8_t* key, size_t key_len, const uint8_t* val, size_t val_len) {
    return summa_kv__batch_push(batch, SUMMA_KV_OP_PUT, key, key_len, val, val_len, 0);
}

SummaKvStatus summa_kv_batch_put_ttl(
    SummaKvBatch* batch, const uint8_t* key, size_t key_len, const uint8_t* val, size_t val_len, int64_t ttl_ms) {
    return summa_kv__batch_push(batch, SUMMA_KV_OP_PUT, key, key_len, val, val_len, ttl_ms);
}

SummaKvStatus summa_kv_batch_delete(SummaKvBatch* batch, const uint8_t* key, size_t key_len) {
    return summa_kv__batch_push(batch, SUMMA_KV_OP_DEL, key, key_len, nullptr, 0u, 0);
}

size_t summa_kv_batch_len(const SummaKvBatch* batch) {
    return batch ? batch->len : 0u;
}

static void summa_kv__free_prepared_ops(SummaKvPreparedOp* prep, size_t count, bool wipe_secret) {
    if (!prep)
        return;
    for (size_t i = 0u; i < count; ++i) {
        if (prep[i].put_node)
            summa_kv__free_node_payload(prep[i].put_node, wipe_secret);
        free(prep[i].del_key);
    }
    free(prep);
}

SummaKvStatus summa_kv_batch_commit(SummaKv* db, const SummaKvBatch* batch) {
    if (!db || !batch)
        return SUMMA_KV_ERR_INVALID_ARG;
    if (batch->len > UINT32_MAX)
        return SUMMA_KV_ERR_TOO_LARGE;

    pthread_rwlock_wrlock(&db->rwlock);
    if (db->opts.read_only) {
        pthread_rwlock_unlock(&db->rwlock);
        return SUMMA_KV_ERR_READ_ONLY;
    }
    if (batch->len == 0u) {
        pthread_rwlock_unlock(&db->rwlock);
        return SUMMA_KV_OK;
    }

    /* Phase 1: Pre-allocate every in-memory mutation BEFORE writing WAL so commit cannot split on OOM. */
    SummaKvPreparedOp* prep = calloc(batch->len, sizeof(*prep));
    if (!prep) {
        pthread_rwlock_unlock(&db->rwlock);
        return SUMMA_KV_ERR_MEM;
    }

    size_t plain_len = 4u; /* op_count:u32 */
    for (size_t i = 0u; i < batch->len; ++i) {
        const SummaKvBatchOp* op = &batch->ops[i];
        prep[i].kind             = op->kind;
        if (op->kind == SUMMA_KV_OP_PUT) {
            int64_t exp      = summa_kv__ttl_to_deadline(&db->opts, op->ttl_ms);
            prep[i].put_node = summa_kv__alloc_node(op->key, op->key_len, op->val, op->val_len, exp);
            if (!prep[i].put_node) {
                summa_kv__free_prepared_ops(prep, batch->len, db->opts.encrypted);
                pthread_rwlock_unlock(&db->rwlock);
                return SUMMA_KV_ERR_MEM;
            }
            size_t need = 1u + summa_kv__put_payload_size(op->key_len, op->val_len);
            if (plain_len > SIZE_MAX - need) {
                summa_kv__free_prepared_ops(prep, batch->len, db->opts.encrypted);
                pthread_rwlock_unlock(&db->rwlock);
                return SUMMA_KV_ERR_TOO_LARGE;
            }
            plain_len += need;
        } else {
            prep[i].del_key = malloc(op->key_len + 1u);
            if (!prep[i].del_key) {
                summa_kv__free_prepared_ops(prep, batch->len, db->opts.encrypted);
                pthread_rwlock_unlock(&db->rwlock);
                return SUMMA_KV_ERR_MEM;
            }
            if (op->key_len > 0u)
                memcpy(prep[i].del_key, op->key, op->key_len);
            prep[i].del_key[op->key_len] = '\0';
            prep[i].del_key_len          = op->key_len;
            size_t need                  = 1u + summa_kv__del_payload_size(op->key_len);
            if (plain_len > SIZE_MAX - need) {
                summa_kv__free_prepared_ops(prep, batch->len, db->opts.encrypted);
                pthread_rwlock_unlock(&db->rwlock);
                return SUMMA_KV_ERR_TOO_LARGE;
            }
            plain_len += need;
        }
    }

    /* Phase 2: Serialize and durably append the single atomic WAL BATCH frame. */
    if (!db->in_memory) {
        uint8_t* plain = malloc(plain_len);
        if (!plain) {
            summa_kv__free_prepared_ops(prep, batch->len, db->opts.encrypted);
            pthread_rwlock_unlock(&db->rwlock);
            return SUMMA_KV_ERR_MEM;
        }
        summa_kv__put_u32_le(plain, (uint32_t)batch->len);
        size_t pos = 4u;
        for (size_t i = 0u; i < batch->len; ++i) {
            plain[pos++] = prep[i].kind;
            if (prep[i].kind == SUMMA_KV_OP_PUT) {
                const SummaKvNode* pn = prep[i].put_node;
                summa_kv__encode_put_payload(plain + pos, pn->key, pn->key_len, pn->val, pn->val_len, pn->expires_ms);
                pos += summa_kv__put_payload_size(pn->key_len, pn->val_len);
            } else {
                summa_kv__encode_del_payload(plain + pos, prep[i].del_key, prep[i].del_key_len);
                pos += summa_kv__del_payload_size(prep[i].del_key_len);
            }
        }
        SummaKvStatus st = summa_kv__append_wal_frame(db, SUMMA_KV_FRAME_BATCH, plain, plain_len);
        if (db->opts.encrypted)
            summa_crypto_wipe(plain, plain_len);
        free(plain);
        if (st != SUMMA_KV_OK) {
            summa_kv__free_prepared_ops(prep, batch->len, db->opts.encrypted);
            pthread_rwlock_unlock(&db->rwlock);
            return st;
        }
    } else {
        db->total_commits++;
    }

    /* Phase 3: Apply all pre-allocated operations atomically in memory (cannot fail). */
    for (size_t i = 0u; i < batch->len; ++i)
        summa_kv__apply_prepared_op(db, &prep[i]);

    free(prep);
    pthread_rwlock_unlock(&db->rwlock);
    return SUMMA_KV_OK;
}

/* ── Ordered Scans & Snapshot Iterators ───────────────────────────────────── */

static bool summa_kv__scan_walk(const SummaKvNode* n,
                                const uint8_t*     start_key,
                                size_t             start_len,
                                const uint8_t*     end_key,
                                size_t             end_len,
                                bool               prefix_mode,
                                int64_t            now_ms,
                                size_t             max_items,
                                size_t*            seen,
                                SummaKvScanCb      cb,
                                void*              ctx) {
    if (!n)
        return true;

    bool visit_left = !start_key || summa_kv__cmp_bytes(n->key, n->key_len, start_key, start_len) > 0;
    if (visit_left) {
        if (!summa_kv__scan_walk(
                n->left, start_key, start_len, end_key, end_len, prefix_mode, now_ms, max_items, seen, cb, ctx)) {
            return false;
        }
    }

    bool ge_start = !start_key || summa_kv__cmp_bytes(n->key, n->key_len, start_key, start_len) >= 0;
    if (prefix_mode) {
        if (ge_start) {
            bool has_prefix =
                (n->key_len >= start_len) && (start_len == 0u || memcmp(n->key, start_key, start_len) == 0);
            if (!has_prefix)
                return false; /* All subsequent keys sort after prefix lexicographically. */
        }
    } else if (end_key && summa_kv__cmp_bytes(n->key, n->key_len, end_key, end_len) >= 0) {
        return false; /* Reached half-open upper bound. */
    }

    if (ge_start && !summa_kv__is_expired(n, now_ms)) {
        if (!cb(n->key, n->key_len, n->val, n->val_len, ctx))
            return false;
        (*seen)++;
        if (max_items > 0u && *seen >= max_items)
            return false;
    }

    return summa_kv__scan_walk(
        n->right, start_key, start_len, end_key, end_len, prefix_mode, now_ms, max_items, seen, cb, ctx);
}

SummaKvStatus summa_kv_scan_range(SummaKv*       db,
                                  const uint8_t* start_key,
                                  size_t         start_len,
                                  const uint8_t* end_key,
                                  size_t         end_len,
                                  size_t         max_items,
                                  SummaKvScanCb  cb,
                                  void*          ctx) {
    if (!db || !cb || (start_len > 0u && !start_key) || (end_len > 0u && !end_key))
        return SUMMA_KV_ERR_INVALID_ARG;

    pthread_rwlock_rdlock(&db->rwlock);
    size_t  seen   = 0u;
    int64_t now_ms = summa_kv__now_ms(&db->opts);
    (void)summa_kv__scan_walk(
        db->root, start_key, start_len, end_key, end_len, false, now_ms, max_items, &seen, cb, ctx);
    pthread_rwlock_unlock(&db->rwlock);
    return SUMMA_KV_OK;
}

SummaKvStatus summa_kv_scan_prefix(
    SummaKv* db, const uint8_t* prefix, size_t prefix_len, size_t max_items, SummaKvScanCb cb, void* ctx) {
    if (!db || !cb || (prefix_len > 0u && !prefix))
        return SUMMA_KV_ERR_INVALID_ARG;

    pthread_rwlock_rdlock(&db->rwlock);
    size_t         seen   = 0u;
    int64_t        now_ms = summa_kv__now_ms(&db->opts);
    const uint8_t* p      = prefix ? prefix : (const uint8_t*)"";
    (void)summa_kv__scan_walk(db->root, p, prefix_len, nullptr, 0u, true, now_ms, max_items, &seen, cb, ctx);
    pthread_rwlock_unlock(&db->rwlock);
    return SUMMA_KV_OK;
}

typedef struct SummaKvIterBuilder {
    SummaKvIter* iter;
    bool         oom;
} SummaKvIterBuilder;

static bool
summa_kv__iter_collect_cb(const uint8_t* key, size_t key_len, const uint8_t* val, size_t val_len, void* ctx) {
    SummaKvIterBuilder* b  = (SummaKvIterBuilder*)ctx;
    SummaKvIter*        it = b->iter;

    if (it->count == it->cap) {
        size_t            ncap = it->cap ? it->cap * 2u : 16u;
        SummaKvIterEntry* ni   = realloc(it->items, ncap * sizeof(*ni));
        if (!ni) {
            b->oom = true;
            return false;
        }
        it->items = ni;
        it->cap   = ncap;
    }

    uint8_t* kc = malloc(key_len + 1u);
    uint8_t* vc = malloc(val_len + 1u);
    if (!kc || !vc) {
        free(kc);
        free(vc);
        b->oom = true;
        return false;
    }
    if (key_len > 0u)
        memcpy(kc, key, key_len);
    kc[key_len] = '\0';
    if (val_len > 0u)
        memcpy(vc, val, val_len);
    vc[val_len] = '\0';

    it->items[it->count++] = (SummaKvIterEntry){
        .key     = kc,
        .key_len = key_len,
        .val     = vc,
        .val_len = val_len,
    };
    return true;
}

SummaKvStatus summa_kv_iter_range(SummaKv*       db,
                                  const uint8_t* start_key,
                                  size_t         start_len,
                                  const uint8_t* end_key,
                                  size_t         end_len,
                                  size_t         max_items,
                                  SummaKvIter**  out_iter) {
    if (out_iter)
        *out_iter = nullptr;
    if (!db || !out_iter || (start_len > 0u && !start_key) || (end_len > 0u && !end_key))
        return SUMMA_KV_ERR_INVALID_ARG;

    SummaKvIter* it = calloc(1u, sizeof(*it));
    if (!it)
        return SUMMA_KV_ERR_MEM;

    SummaKvIterBuilder b = {.iter = it, .oom = false};
    SummaKvStatus      st =
        summa_kv_scan_range(db, start_key, start_len, end_key, end_len, max_items, summa_kv__iter_collect_cb, &b);
    if (st != SUMMA_KV_OK || b.oom) {
        summa_kv_iter_destroy(it);
        return b.oom ? SUMMA_KV_ERR_MEM : st;
    }
    *out_iter = it;
    return SUMMA_KV_OK;
}

SummaKvStatus
summa_kv_iter_prefix(SummaKv* db, const uint8_t* prefix, size_t prefix_len, size_t max_items, SummaKvIter** out_iter) {
    if (out_iter)
        *out_iter = nullptr;
    if (!db || !out_iter || (prefix_len > 0u && !prefix))
        return SUMMA_KV_ERR_INVALID_ARG;

    SummaKvIter* it = calloc(1u, sizeof(*it));
    if (!it)
        return SUMMA_KV_ERR_MEM;

    SummaKvIterBuilder b  = {.iter = it, .oom = false};
    SummaKvStatus      st = summa_kv_scan_prefix(db, prefix, prefix_len, max_items, summa_kv__iter_collect_cb, &b);
    if (st != SUMMA_KV_OK || b.oom) {
        summa_kv_iter_destroy(it);
        return b.oom ? SUMMA_KV_ERR_MEM : st;
    }
    *out_iter = it;
    return SUMMA_KV_OK;
}

bool summa_kv_iter_next(
    SummaKvIter* iter, const uint8_t** out_key, size_t* out_key_len, const uint8_t** out_val, size_t* out_val_len) {
    if (!iter || iter->pos >= iter->count) {
        if (out_key)
            *out_key = nullptr;
        if (out_key_len)
            *out_key_len = 0u;
        if (out_val)
            *out_val = nullptr;
        if (out_val_len)
            *out_val_len = 0u;
        return false;
    }
    const SummaKvIterEntry* e = &iter->items[iter->pos++];
    if (out_key)
        *out_key = e->key;
    if (out_key_len)
        *out_key_len = e->key_len;
    if (out_val)
        *out_val = e->val;
    if (out_val_len)
        *out_val_len = e->val_len;
    return true;
}

size_t summa_kv_iter_count(const SummaKvIter* iter) {
    return iter ? iter->count : 0u;
}

void summa_kv_iter_reset(SummaKvIter* iter) {
    if (iter)
        iter->pos = 0u;
}

void summa_kv_iter_destroy(SummaKvIter* iter) {
    if (!iter)
        return;
    for (size_t i = 0u; i < iter->count; ++i) {
        free(iter->items[i].key);
        free(iter->items[i].val);
    }
    free(iter->items);
    free(iter);
}

#endif /* SUMMA_KV_IMPLEMENTATION_ONCE */
#endif /* SUMMA_KV_IMPLEMENTATION */
