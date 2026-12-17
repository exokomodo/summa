#ifndef SUMMA_WORKER_POOL_IPC_H
#define SUMMA_WORKER_POOL_IPC_H

/*
 * summa/worker_pool/worker_pool_ipc.h — multi-process IPC worker pool backends (mq & shm)
 *                                       with tagged binary DRON (^WorkerJob / ^WorkerResult) framing.
 * Zero external dependencies. C23 + POSIX.
 *
 * Define SUMMA_DRON_IMPLEMENTATION and SUMMA_WORKER_POOL_IPC_IMPLEMENTATION in
 * exactly one translation unit before including this header.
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
#include <summa/dron/dron.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_WP_IPC_MQ = 0,
    SUMMA_WP_IPC_SHM,
} SummaWorkerIpcBackend;

typedef SummaDron (*SummaWorkerIpcHandlerFn)(const char*      op,
                                             const SummaDron* payload,
                                             uint32_t         worker_id,
                                             void*            worker_ctx,
                                             bool*            out_ok,
                                             char*            err_buf,
                                             size_t           err_cap);

typedef void* (*SummaWorkerIpcInitFn)(uint32_t worker_id, void* hook_ctx);
typedef void (*SummaWorkerIpcCleanupFn)(uint32_t worker_id, void* worker_ctx, void* hook_ctx);

typedef struct SummaWorkerIpcConfig {
    SummaWorkerIpcBackend   backend;
    uint32_t                worker_count;
    size_t                  queue_capacity;    /* ring slots (rounded to pow2 for shm; default 32) */
    size_t                  max_payload_bytes; /* max encoded frame bytes (default 65536 shm / 8192 mq) */
    int                     timeout_ms;        /* default recv timeout in ms (0 = infinite) */
    SummaWorkerIpcHandlerFn handler;
    SummaWorkerIpcInitFn    on_worker_start;
    SummaWorkerIpcCleanupFn on_worker_stop;
    void*                   hook_ctx;
} SummaWorkerIpcConfig;

typedef struct SummaWorkerIpcReply {
    uint64_t  job_id;
    bool      ok;
    SummaDron payload;
    char*     error;
    int64_t   worker_pid;
} SummaWorkerIpcReply;

typedef struct SummaWorkerIpcStats {
    SummaWorkerIpcBackend backend;
    bool                  using_native_mq;
    uint32_t              worker_count;
    uint32_t              alive_workers;
    uint64_t              submitted;
    uint64_t              completed;
    uint64_t              failed;
    uint64_t              crashed_workers;
} SummaWorkerIpcStats;

typedef struct SummaWorkerIpcPool SummaWorkerIpcPool;

/* ── Tagged DRON Framing Helpers (^WorkerJob / ^WorkerResult) ─────────────── */

/* Takes ownership of `payload` and wraps it in ^WorkerJob { :id ... :op ... :payload ... }. */
SummaDron summa_worker_ipc_job_make(uint64_t job_id, const char* op, SummaDron payload);

/* Unpacks a ^WorkerJob frame; returned pointers borrow from `frame`. */
bool summa_worker_ipc_job_unpack(const SummaDron*  frame,
                                 uint64_t*         out_id,
                                 const char**      out_op,
                                 const SummaDron** out_payload);

/* Takes ownership of `payload` and wraps it in ^WorkerResult { :id :ok :payload :error :worker-pid }. */
SummaDron
summa_worker_ipc_result_make(uint64_t job_id, bool ok, SummaDron payload, const char* error_msg, int64_t worker_pid);

/* Unpacks a ^WorkerResult frame; returned pointers borrow from `frame`. */
bool summa_worker_ipc_result_unpack(const SummaDron*  frame,
                                    uint64_t*         out_id,
                                    bool*             out_ok,
                                    const SummaDron** out_payload,
                                    const char**      out_error,
                                    int64_t*          out_worker_pid);

/* ── IPC Pool API ─────────────────────────────────────────────────────────── */

SummaWorkerIpcConfig summa_worker_ipc_config_default(void);
SummaWorkerIpcPool*  summa_worker_ipc_pool_create(const SummaWorkerIpcConfig* cfg);
void                 summa_worker_ipc_pool_destroy(SummaWorkerIpcPool* pool);

/* Submits a job; clones `payload` (or nil if nullptr). Returns job_id > 0 on success, 0 on error. */
uint64_t summa_worker_ipc_submit(SummaWorkerIpcPool* pool, const char* op, const SummaDron* payload);

/* Receives the next available reply (timeout_ms < 0: non-blocking, 0: pool default/infinite, >0: ms). */
bool summa_worker_ipc_recv(SummaWorkerIpcPool* pool, int timeout_ms, SummaWorkerIpcReply* out_reply);

/* Receives the reply matching `job_id`, buffering any out-of-order replies internally. */
bool summa_worker_ipc_recv_id(SummaWorkerIpcPool*  pool,
                              uint64_t             job_id,
                              int                  timeout_ms,
                              SummaWorkerIpcReply* out_reply);

/* Synchronous submit + wait for matching reply. */
bool summa_worker_ipc_call(SummaWorkerIpcPool*  pool,
                           const char*          op,
                           const SummaDron*     payload,
                           int                  timeout_ms,
                           SummaWorkerIpcReply* out_reply);

void                summa_worker_ipc_reply_free(SummaWorkerIpcReply* reply);
SummaWorkerIpcStats summa_worker_ipc_stats(SummaWorkerIpcPool* pool);

#endif /* SUMMA_WORKER_POOL_IPC_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_WORKER_POOL_IPC_IMPLEMENTATION
#ifndef SUMMA_WORKER_POOL_IPC_IMPLEMENTATION_ONCE
#define SUMMA_WORKER_POOL_IPC_IMPLEMENTATION_ONCE

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#if defined(__linux__) && __has_include(<mqueue.h>)
#include <mqueue.h>
#define SUMMA_WP_IPC_HAS_POSIX_MQ 1
#else
#define SUMMA_WP_IPC_HAS_POSIX_MQ 0
#endif

#ifndef MAP_ANONYMOUS
#define MAP_ANONYMOUS MAP_ANON
#endif

#define SUMMA_WP_IPC_MAX_WORKERS 64u
#define SUMMA_WP_IPC_SHM_MAGIC 0x53575049u /* "SWPI" */
#define SUMMA_WP_IPC_SHM_VERSION 1u
#define SUMMA_WP_IPC_MQ_STOP_MAGIC 0x53544F50u /* "STOP" */

/* ── Helpers ──────────────────────────────────────────────────────────────── */

static atomic_uint_fast32_t SUMMA_WP_IPC_NAME_SEQ = 0u;

static uint64_t summa_wp_ipc_now_ms(void) {
    struct timespec ts = {0};
    timespec_get(&ts, TIME_UTC);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

static char* summa_wp_ipc_strdup(const char* s) {
    if (!s)
        return nullptr;
    size_t n = strlen(s);
    char*  p = malloc(n + 1u);
    if (!p)
        return nullptr;
    memcpy(p, s, n + 1u);
    return p;
}

static size_t summa_wp_ipc_round_pow2(size_t v) {
    if (v <= 2u)
        return 2u;
    size_t p = 1u;
    while (p < v && p < (1u << 16))
        p <<= 1u;
    return p;
}

static size_t summa_wp_ipc_align64(size_t v) {
    return (v + 63u) & ~(size_t)63u;
}

static bool summa_wp_ipc_set_nonblock(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0)
        return false;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

static void summa_wp_ipc_wake_signal(int write_fd) {
    if (write_fd < 0)
        return;
    uint8_t b = 1u;
    ssize_t n = write(write_fd, &b, 1u);
    if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EPIPE && errno != EINTR) {
        /* non-fatal wakeup error */
    }
}

static void summa_wp_ipc_wake_drain(int read_fd) {
    if (read_fd < 0)
        return;
    uint8_t buf[64];
    for (;;) {
        ssize_t n = read(read_fd, buf, sizeof(buf));
        if (n <= 0)
            break;
    }
}

static bool summa_wp_ipc_send_all(int fd, const uint8_t* data, size_t len) {
    size_t off = 0u;
    int    flg = 0;
#ifdef MSG_NOSIGNAL
    flg = MSG_NOSIGNAL;
#endif
    while (off < len) {
        ssize_t n = send(fd, data + off, len - off, flg);
        if (n > 0) {
            off += (size_t)n;
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            return false;
        }
    }
    return true;
}

static bool summa_wp_ipc_read_all(int fd, uint8_t* data, size_t len) {
    size_t off = 0u;
    while (off < len) {
        ssize_t n = read(fd, data + off, len - off);
        if (n > 0) {
            off += (size_t)n;
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            return false;
        }
    }
    return true;
}

static bool summa_wp_ipc_sock_send_frame(int fd, const uint8_t* payload, size_t len) {
    if (len > UINT32_MAX)
        return false;
    uint8_t hdr[4] = {
        (uint8_t)(len & 0xFFu),
        (uint8_t)((len >> 8u) & 0xFFu),
        (uint8_t)((len >> 16u) & 0xFFu),
        (uint8_t)((len >> 24u) & 0xFFu),
    };
    if (!summa_wp_ipc_send_all(fd, hdr, sizeof(hdr)))
        return false;
    if (len == 0u)
        return true;
    return summa_wp_ipc_send_all(fd, payload, len);
}

static bool summa_wp_ipc_sock_recv_frame(int fd, size_t max_bytes, uint8_t** out_buf, size_t* out_len) {
    uint8_t hdr[4] = {0};
    if (!summa_wp_ipc_read_all(fd, hdr, sizeof(hdr)))
        return false;
    uint32_t len = (uint32_t)hdr[0] | ((uint32_t)hdr[1] << 8u) | ((uint32_t)hdr[2] << 16u) | ((uint32_t)hdr[3] << 24u);
    if (len == 0u) {
        *out_buf = nullptr;
        *out_len = 0u;
        return true;
    }
    if (max_bytes > 0u && (size_t)len > max_bytes)
        return false;
    uint8_t* buf = malloc(len);
    if (!buf)
        return false;
    if (!summa_wp_ipc_read_all(fd, buf, len)) {
        free(buf);
        return false;
    }
    *out_buf = buf;
    *out_len = len;
    return true;
}

/* ── Tagged DRON Framing (^WorkerJob / ^WorkerResult) ─────────────────────── */

SummaDron summa_worker_ipc_job_make(uint64_t job_id, const char* op, SummaDron payload) {
    SummaDron m = summa_dron_make_map();
    summa_dron_map_set(&m, summa_dron_make_keyword("id"), summa_dron_make_int((int64_t)job_id));
    summa_dron_map_set(&m, summa_dron_make_keyword("op"), summa_dron_make_string(op ? op : ""));
    summa_dron_map_set(&m, summa_dron_make_keyword("payload"), payload);
    return summa_dron_make_tagged("WorkerJob", m);
}

bool summa_worker_ipc_job_unpack(const SummaDron*  frame,
                                 uint64_t*         out_id,
                                 const char**      out_op,
                                 const SummaDron** out_payload) {
    if (!frame || frame->type != SummaDronTagged || !frame->as.tagged.tag || !frame->as.tagged.inner)
        return false;
    if (strcmp(frame->as.tagged.tag, "WorkerJob") != 0)
        return false;
    const SummaDron* m = frame->as.tagged.inner;
    if (m->type != SummaDronMap)
        return false;
    const SummaDron* id_v = summa_dron_map_get_keyword(m, "id");
    const SummaDron* op_v = summa_dron_map_get_keyword(m, "op");
    const SummaDron* pl_v = summa_dron_map_get_keyword(m, "payload");
    if (!id_v || id_v->type != SummaDronInt || !op_v || op_v->type != SummaDronString)
        return false;
    if (out_id)
        *out_id = (uint64_t)id_v->as.integer;
    if (out_op)
        *out_op = op_v->as.slice.data ? op_v->as.slice.data : "";
    if (out_payload)
        *out_payload = pl_v;
    return true;
}

SummaDron
summa_worker_ipc_result_make(uint64_t job_id, bool ok, SummaDron payload, const char* error_msg, int64_t worker_pid) {
    SummaDron m = summa_dron_make_map();
    summa_dron_map_set(&m, summa_dron_make_keyword("id"), summa_dron_make_int((int64_t)job_id));
    summa_dron_map_set(&m, summa_dron_make_keyword("ok"), summa_dron_make_bool(ok));
    summa_dron_map_set(&m, summa_dron_make_keyword("payload"), payload);
    summa_dron_map_set(&m, summa_dron_make_keyword("error"), summa_dron_make_string(error_msg ? error_msg : ""));
    summa_dron_map_set(&m, summa_dron_make_keyword("worker-pid"), summa_dron_make_int(worker_pid));
    return summa_dron_make_tagged("WorkerResult", m);
}

bool summa_worker_ipc_result_unpack(const SummaDron*  frame,
                                    uint64_t*         out_id,
                                    bool*             out_ok,
                                    const SummaDron** out_payload,
                                    const char**      out_error,
                                    int64_t*          out_worker_pid) {
    if (!frame || frame->type != SummaDronTagged || !frame->as.tagged.tag || !frame->as.tagged.inner)
        return false;
    if (strcmp(frame->as.tagged.tag, "WorkerResult") != 0)
        return false;
    const SummaDron* m = frame->as.tagged.inner;
    if (m->type != SummaDronMap)
        return false;
    const SummaDron* id_v  = summa_dron_map_get_keyword(m, "id");
    const SummaDron* ok_v  = summa_dron_map_get_keyword(m, "ok");
    const SummaDron* pl_v  = summa_dron_map_get_keyword(m, "payload");
    const SummaDron* err_v = summa_dron_map_get_keyword(m, "error");
    const SummaDron* pid_v = summa_dron_map_get_keyword(m, "worker-pid");
    if (!id_v || id_v->type != SummaDronInt || !ok_v || ok_v->type != SummaDronBool)
        return false;
    if (out_id)
        *out_id = (uint64_t)id_v->as.integer;
    if (out_ok)
        *out_ok = ok_v->as.boolean;
    if (out_payload)
        *out_payload = pl_v;
    if (out_error)
        *out_error = (err_v && err_v->type == SummaDronString && err_v->as.slice.data) ? err_v->as.slice.data : "";
    if (out_worker_pid)
        *out_worker_pid = (pid_v && pid_v->type == SummaDronInt) ? pid_v->as.integer : 0;
    return true;
}

/* ── Shared Memory Cache-Line-Padded Atomic Ring Layout ───────────────────── */

typedef struct SummaWpShmSlotHdr {
    _Alignas(64) atomic_size_t seq;
    uint64_t job_id;
    uint32_t payload_len;
    uint32_t reserved;
} SummaWpShmSlotHdr;

typedef struct SummaWpShmHeader {
    uint32_t magic;
    uint32_t version;
    uint32_t worker_count;
    uint32_t slot_count;
    uint32_t slot_mask;
    uint32_t slot_stride;
    uint32_t max_payload_bytes;
    uint32_t reserved;

    _Alignas(64) atomic_bool shutdown;
    _Alignas(64) atomic_size_t req_enqueue_pos;
    _Alignas(64) atomic_size_t req_dequeue_pos;
    _Alignas(64) atomic_size_t res_enqueue_pos;
    _Alignas(64) atomic_size_t res_dequeue_pos;
    _Alignas(64) atomic_uint_fast64_t worker_active_job[SUMMA_WP_IPC_MAX_WORKERS];
} SummaWpShmHeader;

static uint8_t* summa_wp_shm_req_base(SummaWpShmHeader* hdr) {
    return (uint8_t*)hdr + summa_wp_ipc_align64(sizeof(SummaWpShmHeader));
}

static uint8_t* summa_wp_shm_res_base(SummaWpShmHeader* hdr) {
    return summa_wp_shm_req_base(hdr) + (size_t)hdr->slot_count * (size_t)hdr->slot_stride;
}

static SummaWpShmSlotHdr* summa_wp_shm_slot_at(uint8_t* base, size_t idx, size_t stride) {
    return (SummaWpShmSlotHdr*)(void*)(base + idx * stride);
}

static uint8_t* summa_wp_shm_slot_payload(SummaWpShmSlotHdr* slot) {
    return (uint8_t*)slot + summa_wp_ipc_align64(sizeof(SummaWpShmSlotHdr));
}

static bool summa_wp_shm_ring_push(SummaWpShmHeader* hdr,
                                   uint8_t*          ring_base,
                                   atomic_size_t*    enqueue_pos,
                                   uint64_t          job_id,
                                   const uint8_t*    data,
                                   size_t            len) {
    if (len > (size_t)hdr->max_payload_bytes)
        return false;
    size_t pos = atomic_load_explicit(enqueue_pos, memory_order_relaxed);
    for (;;) {
        SummaWpShmSlotHdr* slot = summa_wp_shm_slot_at(ring_base, pos & hdr->slot_mask, hdr->slot_stride);
        size_t             seq  = atomic_load_explicit(&slot->seq, memory_order_acquire);
        intptr_t           diff = (intptr_t)seq - (intptr_t)pos;
        if (diff == 0) {
            if (atomic_compare_exchange_weak_explicit(
                    enqueue_pos, &pos, pos + 1u, memory_order_relaxed, memory_order_relaxed)) {
                slot->job_id      = job_id;
                slot->payload_len = (uint32_t)len;
                slot->reserved    = 0u;
                if (len > 0u && data)
                    memcpy(summa_wp_shm_slot_payload(slot), data, len);
                atomic_store_explicit(&slot->seq, pos + 1u, memory_order_release);
                return true;
            }
        } else if (diff < 0) {
            return false;
        } else {
            pos = atomic_load_explicit(enqueue_pos, memory_order_relaxed);
        }
    }
}

static bool summa_wp_shm_ring_pop(SummaWpShmHeader* hdr,
                                  uint8_t*          ring_base,
                                  atomic_size_t*    dequeue_pos,
                                  uint64_t*         out_job_id,
                                  uint8_t**         out_data,
                                  size_t*           out_len) {
    size_t pos = atomic_load_explicit(dequeue_pos, memory_order_relaxed);
    for (;;) {
        SummaWpShmSlotHdr* slot = summa_wp_shm_slot_at(ring_base, pos & hdr->slot_mask, hdr->slot_stride);
        size_t             seq  = atomic_load_explicit(&slot->seq, memory_order_acquire);
        intptr_t           diff = (intptr_t)seq - (intptr_t)(pos + 1u);
        if (diff == 0) {
            if (atomic_compare_exchange_weak_explicit(
                    dequeue_pos, &pos, pos + 1u, memory_order_relaxed, memory_order_relaxed)) {
                uint32_t len = slot->payload_len;
                uint64_t jid = slot->job_id;
                uint8_t* cp  = nullptr;
                if (len > 0u) {
                    cp = malloc(len);
                    if (cp)
                        memcpy(cp, summa_wp_shm_slot_payload(slot), len);
                }
                atomic_store_explicit(&slot->seq, pos + (size_t)hdr->slot_mask + 1u, memory_order_release);
                if (len > 0u && !cp)
                    return false;
                if (out_job_id)
                    *out_job_id = jid;
                *out_data = cp;
                *out_len  = len;
                return true;
            }
        } else if (diff < 0) {
            return false;
        } else {
            pos = atomic_load_explicit(dequeue_pos, memory_order_relaxed);
        }
    }
}

/* ── Shared Tracking State for MQ/Socketpair Workers ──────────────────────── */

typedef struct SummaWpIpcMqShared {
    _Alignas(64) atomic_bool shutdown;
    _Alignas(64) atomic_uint_fast64_t worker_active_job[SUMMA_WP_IPC_MAX_WORKERS];
} SummaWpIpcMqShared;

typedef struct SummaWpIpcWorkerSlot {
    pid_t     pid;
    bool      alive;
    int       parent_fd; /* socketpair fallback parent end (-1 if unused) */
    uint64_t* inflight_ids;
    size_t    inflight_len;
    size_t    inflight_cap;
} SummaWpIpcWorkerSlot;

struct SummaWorkerIpcPool {
    SummaWorkerIpcConfig cfg;
    pthread_mutex_t      mu;
    bool                 using_native_mq;
    bool                 shutting_down;
    uint64_t             next_job_id;
    uint32_t             rr_cursor;

    /* SHM state */
    SummaWpShmHeader* shm_hdr;
    size_t            shm_bytes;
    int               req_wake_pipe[2];
    int               res_wake_pipe[2];

    /* MQ / socketpair state */
    SummaWpIpcMqShared* mq_shared;
#if SUMMA_WP_IPC_HAS_POSIX_MQ
    mqd_t  mq_req;
    mqd_t  mq_res;
    size_t mq_msgsize;
#endif
    int res_notify_pipe[2]; /* unused when socketpair or posix mq uses direct poll */

    SummaWpIpcWorkerSlot workers[SUMMA_WP_IPC_MAX_WORKERS];

    /* Out-of-order reply buffer (for recv_id / call / crash synthesis) */
    SummaWorkerIpcReply* buffered;
    size_t               buf_len;
    size_t               buf_cap;

    /* Telemetry */
    uint64_t submitted;
    uint64_t completed;
    uint64_t failed;
    uint64_t crashed_workers;
};

static bool summa_wp_ipc_buf_push(SummaWorkerIpcPool* pool, SummaWorkerIpcReply reply) {
    if (pool->buf_len == pool->buf_cap) {
        size_t               nc  = pool->buf_cap ? pool->buf_cap * 2u : 16u;
        SummaWorkerIpcReply* arr = realloc(pool->buffered, nc * sizeof(*arr));
        if (!arr) {
            summa_worker_ipc_reply_free(&reply);
            return false;
        }
        pool->buffered = arr;
        pool->buf_cap  = nc;
    }
    pool->buffered[pool->buf_len++] = reply;
    return true;
}

static bool summa_wp_ipc_buf_pop_any(SummaWorkerIpcPool* pool, SummaWorkerIpcReply* out) {
    if (pool->buf_len == 0u)
        return false;
    *out = pool->buffered[0];
    if (pool->buf_len > 1u)
        memmove(&pool->buffered[0], &pool->buffered[1], (pool->buf_len - 1u) * sizeof(*pool->buffered));
    pool->buf_len--;
    return true;
}

static bool summa_wp_ipc_buf_pop_id(SummaWorkerIpcPool* pool, uint64_t job_id, SummaWorkerIpcReply* out) {
    for (size_t i = 0u; i < pool->buf_len; ++i) {
        if (pool->buffered[i].job_id == job_id) {
            *out = pool->buffered[i];
            if (i + 1u < pool->buf_len)
                memmove(
                    &pool->buffered[i], &pool->buffered[i + 1u], (pool->buf_len - i - 1u) * sizeof(*pool->buffered));
            pool->buf_len--;
            return true;
        }
    }
    return false;
}

static void summa_wp_ipc_worker_inflight_add(SummaWpIpcWorkerSlot* w, uint64_t job_id) {
    if (w->inflight_len == w->inflight_cap) {
        size_t    nc  = w->inflight_cap ? w->inflight_cap * 2u : 16u;
        uint64_t* arr = realloc(w->inflight_ids, nc * sizeof(*arr));
        if (!arr)
            return;
        w->inflight_ids = arr;
        w->inflight_cap = nc;
    }
    w->inflight_ids[w->inflight_len++] = job_id;
}

static void summa_wp_ipc_worker_inflight_remove(SummaWpIpcWorkerSlot* w, uint64_t job_id) {
    for (size_t i = 0u; i < w->inflight_len; ++i) {
        if (w->inflight_ids[i] == job_id) {
            if (i + 1u < w->inflight_len)
                memmove(&w->inflight_ids[i],
                        &w->inflight_ids[i + 1u],
                        (w->inflight_len - i - 1u) * sizeof(*w->inflight_ids));
            w->inflight_len--;
            return;
        }
    }
}

/* ── Worker Process Loops ─────────────────────────────────────────────────── */

static SummaDronBytesResult summa_wp_ipc_run_job_bytes(const SummaWorkerIpcConfig* cfg,
                                                       uint32_t                    worker_id,
                                                       void*                       worker_ctx,
                                                       const uint8_t*              req_bytes,
                                                       size_t                      req_len,
                                                       atomic_uint_fast64_t*       active_job_slot) {
    SummaDronResult  decoded = summa_dron_decode_binary(req_bytes, req_len);
    uint64_t         job_id  = 0u;
    const char*      op      = "";
    const SummaDron* pl      = nullptr;

    bool      ok       = false;
    char      err[256] = {0};
    SummaDron res_pl   = summa_dron_make_nil();
    int64_t   my_pid   = (int64_t)getpid();

    if (!decoded.ok || !summa_worker_ipc_job_unpack(&decoded.value, &job_id, &op, &pl)) {
        snprintf(err, sizeof(err), "invalid ^WorkerJob binary DRON frame");
    } else {
        if (active_job_slot)
            atomic_store_explicit(active_job_slot, job_id, memory_order_release);
        if (cfg->handler) {
            ok     = true;
            res_pl = cfg->handler(op, pl, worker_id, worker_ctx, &ok, err, sizeof(err));
        } else {
            snprintf(err, sizeof(err), "no IPC worker handler registered");
        }
        if (active_job_slot)
            atomic_store_explicit(active_job_slot, 0u, memory_order_release);
    }

    summa_dron_free(&decoded.value);

    SummaDron            res_frame = summa_worker_ipc_result_make(job_id, ok, res_pl, err, my_pid);
    SummaDronBytesResult encoded   = summa_dron_encode_binary(&res_frame);
    summa_dron_free(&res_frame);
    return encoded;
}

static void summa_wp_ipc_shm_worker_loop(SummaWorkerIpcPool* pool, uint32_t worker_id) {
    SummaWpShmHeader* hdr = pool->shm_hdr;
    void* worker_ctx  = pool->cfg.on_worker_start ? pool->cfg.on_worker_start(worker_id, pool->cfg.hook_ctx) : nullptr;
    uint8_t* req_base = summa_wp_shm_req_base(hdr);
    uint8_t* res_base = summa_wp_shm_res_base(hdr);

    for (;;) {
        uint64_t job_id  = 0u;
        uint8_t* req_buf = nullptr;
        size_t   req_len = 0u;
        if (summa_wp_shm_ring_pop(hdr, req_base, &hdr->req_dequeue_pos, &job_id, &req_buf, &req_len)) {
            SummaDronBytesResult enc = summa_wp_ipc_run_job_bytes(
                &pool->cfg, worker_id, worker_ctx, req_buf, req_len, &hdr->worker_active_job[worker_id]);
            free(req_buf);

            if (enc.ok) {
                while (!summa_wp_shm_ring_push(
                    hdr, res_base, &hdr->res_enqueue_pos, job_id, enc.buffer.data, enc.buffer.len)) {
                    if (atomic_load_explicit(&hdr->shutdown, memory_order_acquire))
                        break;
                    struct timespec ts = {.tv_sec = 0, .tv_nsec = 200000L};
                    nanosleep(&ts, nullptr);
                }
                summa_wp_ipc_wake_signal(pool->res_wake_pipe[1]);
                summa_dron_buffer_free(&enc.buffer);
            }
            continue;
        }

        if (atomic_load_explicit(&hdr->shutdown, memory_order_acquire))
            break;

        struct pollfd pfd = {.fd = pool->req_wake_pipe[0], .events = POLLIN};
        int           pr  = poll(&pfd, 1u, 10);
        if (pr > 0) {
            if (pfd.revents & POLLIN)
                summa_wp_ipc_wake_drain(pool->req_wake_pipe[0]);
            if ((pfd.revents & (POLLHUP | POLLERR | POLLNVAL)) &&
                atomic_load_explicit(&hdr->shutdown, memory_order_acquire)) {
                break;
            }
        }
    }

    if (pool->cfg.on_worker_stop)
        pool->cfg.on_worker_stop(worker_id, worker_ctx, pool->cfg.hook_ctx);
    _exit(0);
}

static void summa_wp_ipc_sock_worker_loop(SummaWorkerIpcPool* pool, uint32_t worker_id, int child_fd) {
    void* worker_ctx = pool->cfg.on_worker_start ? pool->cfg.on_worker_start(worker_id, pool->cfg.hook_ctx) : nullptr;
    atomic_uint_fast64_t* active_slot = pool->mq_shared ? &pool->mq_shared->worker_active_job[worker_id] : nullptr;

    for (;;) {
        uint8_t* req_buf = nullptr;
        size_t   req_len = 0u;
        if (!summa_wp_ipc_sock_recv_frame(child_fd, pool->cfg.max_payload_bytes, &req_buf, &req_len))
            break;
        if (req_len == 0u) {
            free(req_buf);
            break;
        }

        SummaDronBytesResult enc =
            summa_wp_ipc_run_job_bytes(&pool->cfg, worker_id, worker_ctx, req_buf, req_len, active_slot);
        free(req_buf);

        if (enc.ok) {
            bool sent = summa_wp_ipc_sock_send_frame(child_fd, enc.buffer.data, enc.buffer.len);
            summa_dron_buffer_free(&enc.buffer);
            if (!sent)
                break;
        }
    }

    close(child_fd);
    if (pool->cfg.on_worker_stop)
        pool->cfg.on_worker_stop(worker_id, worker_ctx, pool->cfg.hook_ctx);
    _exit(0);
}

#if SUMMA_WP_IPC_HAS_POSIX_MQ
static void summa_wp_ipc_posix_mq_worker_loop(SummaWorkerIpcPool* pool, uint32_t worker_id) {
    void* worker_ctx = pool->cfg.on_worker_start ? pool->cfg.on_worker_start(worker_id, pool->cfg.hook_ctx) : nullptr;
    uint8_t* buf     = malloc(pool->mq_msgsize);
    if (!buf)
        _exit(1);
    atomic_uint_fast64_t* active_slot = pool->mq_shared ? &pool->mq_shared->worker_active_job[worker_id] : nullptr;

    for (;;) {
        unsigned prio = 0u;
        ssize_t  n    = mq_receive(pool->mq_req, (char*)buf, pool->mq_msgsize, &prio);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (n == 4) {
            uint32_t magic =
                (uint32_t)buf[0] | ((uint32_t)buf[1] << 8u) | ((uint32_t)buf[2] << 16u) | ((uint32_t)buf[3] << 24u);
            if (magic == SUMMA_WP_IPC_MQ_STOP_MAGIC && pool->mq_shared &&
                atomic_load_explicit(&pool->mq_shared->shutdown, memory_order_acquire)) {
                break;
            }
        }
        if (n == 0)
            continue;

        SummaDronBytesResult enc =
            summa_wp_ipc_run_job_bytes(&pool->cfg, worker_id, worker_ctx, buf, (size_t)n, active_slot);
        if (enc.ok) {
            if (enc.buffer.len <= pool->mq_msgsize) {
                while (mq_send(pool->mq_res, (const char*)enc.buffer.data, enc.buffer.len, 0u) < 0) {
                    if (errno != EINTR)
                        break;
                }
            }
            summa_dron_buffer_free(&enc.buffer);
        }
    }

    free(buf);
    if (pool->cfg.on_worker_stop)
        pool->cfg.on_worker_stop(worker_id, worker_ctx, pool->cfg.hook_ctx);
    _exit(0);
}
#endif

/* ── Worker Spawn & Crash Detection ───────────────────────────────────────── */

static bool summa_wp_ipc_spawn_worker(SummaWorkerIpcPool* pool, uint32_t i) {
    SummaWpIpcWorkerSlot* slot = &pool->workers[i];
    slot->pid                  = -1;
    slot->alive                = false;
    slot->parent_fd            = -1;

    if (pool->cfg.backend == SUMMA_WP_IPC_SHM) {
        fflush(nullptr);
        pid_t pid = fork();
        if (pid < 0)
            return false;
        if (pid == 0) {
            close(pool->req_wake_pipe[1]);
            close(pool->res_wake_pipe[0]);
            summa_wp_ipc_shm_worker_loop(pool, i);
        }
        slot->pid   = pid;
        slot->alive = true;
        return true;
    }

#if SUMMA_WP_IPC_HAS_POSIX_MQ
    if (pool->using_native_mq) {
        fflush(nullptr);
        pid_t pid = fork();
        if (pid < 0)
            return false;
        if (pid == 0) {
            summa_wp_ipc_posix_mq_worker_loop(pool, i);
        }
        slot->pid   = pid;
        slot->alive = true;
        return true;
    }
#endif

    /* Portable UNIX-domain socketpair fallback for MQ */
    int sv[2] = {-1, -1};
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0)
        return false;
#ifdef SO_NOSIGPIPE
    {
        int one = 1;
        setsockopt(sv[0], SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
        setsockopt(sv[1], SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
    }
#endif

    fflush(nullptr);
    pid_t pid = fork();
    if (pid < 0) {
        close(sv[0]);
        close(sv[1]);
        return false;
    }
    if (pid == 0) {
        close(sv[0]);
        for (uint32_t j = 0u; j < pool->cfg.worker_count; ++j) {
            if (j != i && pool->workers[j].parent_fd >= 0)
                close(pool->workers[j].parent_fd);
        }
        summa_wp_ipc_sock_worker_loop(pool, i, sv[1]);
    }
    close(sv[1]);
    slot->pid       = pid;
    slot->alive     = true;
    slot->parent_fd = sv[0];
    return true;
}

static bool summa_wp_ipc_decode_reply_bytes(const uint8_t* data, size_t len, SummaWorkerIpcReply* out_reply) {
    memset(out_reply, 0, sizeof(*out_reply));
    out_reply->payload = summa_dron_make_nil();

    SummaDronResult dec = summa_dron_decode_binary(data, len);
    if (!dec.ok) {
        out_reply->ok    = false;
        out_reply->error = summa_wp_ipc_strdup("failed decoding ^WorkerResult binary DRON");
        return false;
    }

    uint64_t         jid  = 0u;
    bool             ok   = false;
    const SummaDron* pl   = nullptr;
    const char*      err  = "";
    int64_t          wpid = 0;

    bool unpacked = summa_worker_ipc_result_unpack(&dec.value, &jid, &ok, &pl, &err, &wpid);
    if (!unpacked) {
        summa_dron_free(&dec.value);
        out_reply->ok    = false;
        out_reply->error = summa_wp_ipc_strdup("malformed ^WorkerResult frame");
        return false;
    }

    out_reply->job_id     = jid;
    out_reply->ok         = ok;
    out_reply->payload    = pl ? summa_dron_clone(pl) : summa_dron_make_nil();
    out_reply->error      = (err && *err) ? summa_wp_ipc_strdup(err) : nullptr;
    out_reply->worker_pid = wpid;
    summa_dron_free(&dec.value);
    return true;
}

/* Reaps any crashed worker processes, synthesizes error replies for in-flight jobs, and respawns. */
static bool summa_wp_ipc_reap_crashed_locked(SummaWorkerIpcPool* pool) {
    bool synthesized = false;
    for (uint32_t i = 0u; i < pool->cfg.worker_count; ++i) {
        SummaWpIpcWorkerSlot* w = &pool->workers[i];
        if (!w->alive || w->pid <= 0)
            continue;
        int   status = 0;
        pid_t r      = waitpid(w->pid, &status, WNOHANG);
        if (r <= 0)
            continue;

        pid_t dead_pid = w->pid;
        w->alive       = false;
        w->pid         = -1;
        if (w->parent_fd >= 0) {
            close(w->parent_fd);
            w->parent_fd = -1;
        }
        pool->crashed_workers++;

        /* Emit error reply for the active job tracked in shared memory (SHM / POSIX MQ). */
        atomic_uint_fast64_t* active_slot = nullptr;
        if (pool->cfg.backend == SUMMA_WP_IPC_SHM && pool->shm_hdr)
            active_slot = &pool->shm_hdr->worker_active_job[i];
        else if (pool->mq_shared)
            active_slot = &pool->mq_shared->worker_active_job[i];

        uint64_t crashed_jid =
            active_slot ? (uint64_t)atomic_exchange_explicit(active_slot, 0u, memory_order_acq_rel) : 0u;
        if (crashed_jid != 0u) {
            SummaWorkerIpcReply err_rep = {
                .job_id     = crashed_jid,
                .ok         = false,
                .payload    = summa_dron_make_nil(),
                .error      = summa_wp_ipc_strdup("worker process crashed while executing job"),
                .worker_pid = (int64_t)dead_pid,
            };
            summa_wp_ipc_worker_inflight_remove(w, crashed_jid);
            summa_wp_ipc_buf_push(pool, err_rep);
            pool->failed++;
            synthesized = true;
        }

        /* For socketpair mode, also emit error replies for any other jobs queued on that worker's fd. */
        for (size_t k = 0u; k < w->inflight_len; ++k) {
            SummaWorkerIpcReply err_rep = {
                .job_id     = w->inflight_ids[k],
                .ok         = false,
                .payload    = summa_dron_make_nil(),
                .error      = summa_wp_ipc_strdup("worker process exited unexpectedly"),
                .worker_pid = (int64_t)dead_pid,
            };
            summa_wp_ipc_buf_push(pool, err_rep);
            pool->failed++;
            synthesized = true;
        }
        w->inflight_len = 0u;

        if (!pool->shutting_down)
            summa_wp_ipc_spawn_worker(pool, i);
    }
    return synthesized;
}

/* ── Public API ───────────────────────────────────────────────────────────── */

SummaWorkerIpcConfig summa_worker_ipc_config_default(void) {
    return (SummaWorkerIpcConfig){
        .backend           = SUMMA_WP_IPC_SHM,
        .worker_count      = 2u,
        .queue_capacity    = 32u,
        .max_payload_bytes = 65536u,
        .timeout_ms        = 5000,
        .handler           = nullptr,
        .on_worker_start   = nullptr,
        .on_worker_stop    = nullptr,
        .hook_ctx          = nullptr,
    };
}

SummaWorkerIpcPool* summa_worker_ipc_pool_create(const SummaWorkerIpcConfig* cfg) {
    if (!cfg || !cfg->handler)
        return nullptr;

    SummaWorkerIpcConfig c = *cfg;
    if (c.worker_count == 0u)
        c.worker_count = 2u;
    if (c.worker_count > SUMMA_WP_IPC_MAX_WORKERS)
        c.worker_count = SUMMA_WP_IPC_MAX_WORKERS;
    if (c.queue_capacity == 0u)
        c.queue_capacity = 32u;
    if (c.max_payload_bytes == 0u)
        c.max_payload_bytes = (c.backend == SUMMA_WP_IPC_SHM) ? 65536u : 8192u;

    SummaWorkerIpcPool* pool = calloc(1u, sizeof(*pool));
    if (!pool)
        return nullptr;

    pool->cfg                = c;
    pool->next_job_id        = 1u;
    pool->req_wake_pipe[0]   = -1;
    pool->req_wake_pipe[1]   = -1;
    pool->res_wake_pipe[0]   = -1;
    pool->res_wake_pipe[1]   = -1;
    pool->res_notify_pipe[0] = -1;
    pool->res_notify_pipe[1] = -1;
#if SUMMA_WP_IPC_HAS_POSIX_MQ
    pool->mq_req = (mqd_t)-1;
    pool->mq_res = (mqd_t)-1;
#endif
    for (uint32_t i = 0u; i < SUMMA_WP_IPC_MAX_WORKERS; ++i) {
        pool->workers[i].pid       = -1;
        pool->workers[i].parent_fd = -1;
    }
    pthread_mutex_init(&pool->mu, nullptr);

    if (c.backend == SUMMA_WP_IPC_SHM) {
        size_t slot_count = summa_wp_ipc_round_pow2(c.queue_capacity);
        size_t slot_stride =
            summa_wp_ipc_align64(summa_wp_ipc_align64(sizeof(SummaWpShmSlotHdr)) + c.max_payload_bytes);
        size_t total_bytes = summa_wp_ipc_align64(sizeof(SummaWpShmHeader)) + 2u * slot_count * slot_stride;

        char     shm_name[32];
        uint32_t seq = (uint32_t)atomic_fetch_add(&SUMMA_WP_IPC_NAME_SEQ, 1u) + 1u;
        snprintf(shm_name, sizeof(shm_name), "/swp_%u_%u", (unsigned)getpid(), (unsigned)seq);

        int shm_fd = shm_open(shm_name, O_RDWR | O_CREAT | O_EXCL, 0600);
        if (shm_fd < 0) {
            summa_worker_ipc_pool_destroy(pool);
            return nullptr;
        }
        if (ftruncate(shm_fd, (off_t)total_bytes) != 0) {
            close(shm_fd);
            shm_unlink(shm_name);
            summa_worker_ipc_pool_destroy(pool);
            return nullptr;
        }
        void* mapped = mmap(nullptr, total_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);
        close(shm_fd);
        /* Immediately unlink so OS reclaims the segment automatically even if a process crashes. */
        shm_unlink(shm_name);
        if (mapped == MAP_FAILED) {
            summa_worker_ipc_pool_destroy(pool);
            return nullptr;
        }

        memset(mapped, 0, total_bytes);
        SummaWpShmHeader* hdr  = mapped;
        hdr->magic             = SUMMA_WP_IPC_SHM_MAGIC;
        hdr->version           = SUMMA_WP_IPC_SHM_VERSION;
        hdr->worker_count      = c.worker_count;
        hdr->slot_count        = (uint32_t)slot_count;
        hdr->slot_mask         = (uint32_t)(slot_count - 1u);
        hdr->slot_stride       = (uint32_t)slot_stride;
        hdr->max_payload_bytes = (uint32_t)c.max_payload_bytes;
        atomic_init(&hdr->shutdown, false);
        atomic_init(&hdr->req_enqueue_pos, 0u);
        atomic_init(&hdr->req_dequeue_pos, 0u);
        atomic_init(&hdr->res_enqueue_pos, 0u);
        atomic_init(&hdr->res_dequeue_pos, 0u);
        for (uint32_t i = 0u; i < SUMMA_WP_IPC_MAX_WORKERS; ++i)
            atomic_init(&hdr->worker_active_job[i], 0u);

        uint8_t* req_base = summa_wp_shm_req_base(hdr);
        uint8_t* res_base = summa_wp_shm_res_base(hdr);
        for (size_t i = 0u; i < slot_count; ++i) {
            atomic_init(&summa_wp_shm_slot_at(req_base, i, slot_stride)->seq, i);
            atomic_init(&summa_wp_shm_slot_at(res_base, i, slot_stride)->seq, i);
        }

        pool->shm_hdr   = hdr;
        pool->shm_bytes = total_bytes;

        if (pipe(pool->req_wake_pipe) != 0 || pipe(pool->res_wake_pipe) != 0) {
            summa_worker_ipc_pool_destroy(pool);
            return nullptr;
        }
        summa_wp_ipc_set_nonblock(pool->req_wake_pipe[0]);
        summa_wp_ipc_set_nonblock(pool->req_wake_pipe[1]);
        summa_wp_ipc_set_nonblock(pool->res_wake_pipe[0]);
        summa_wp_ipc_set_nonblock(pool->res_wake_pipe[1]);
    } else {
        /* MQ backend: shared page for crash tracking + POSIX mq on Linux (fallback to AF_UNIX socketpair). */
        void* mshared =
            mmap(nullptr, sizeof(SummaWpIpcMqShared), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
        if (mshared != MAP_FAILED) {
            memset(mshared, 0, sizeof(SummaWpIpcMqShared));
            pool->mq_shared = mshared;
            atomic_init(&pool->mq_shared->shutdown, false);
            for (uint32_t i = 0u; i < SUMMA_WP_IPC_MAX_WORKERS; ++i)
                atomic_init(&pool->mq_shared->worker_active_job[i], 0u);
        }

#if SUMMA_WP_IPC_HAS_POSIX_MQ
        /* Only attempt POSIX mq when max_payload_bytes fits within standard Linux default 8192-byte msgsize. */
        if (c.max_payload_bytes <= 8192u) {
            char     q_req[48];
            char     q_res[48];
            uint32_t seq = (uint32_t)atomic_fetch_add(&SUMMA_WP_IPC_NAME_SEQ, 1u) + 1u;
            snprintf(q_req, sizeof(q_req), "/swpq_%u_%u", (unsigned)getpid(), (unsigned)seq);
            snprintf(q_res, sizeof(q_res), "/swpr_%u_%u", (unsigned)getpid(), (unsigned)seq);

            struct mq_attr attr = {0};
            attr.mq_flags       = 0;
            attr.mq_maxmsg      = (c.queue_capacity < 10u) ? (long)c.queue_capacity : 10L;
            if (attr.mq_maxmsg < 2L)
                attr.mq_maxmsg = 2L;
            attr.mq_msgsize = (long)c.max_payload_bytes;
            if (attr.mq_msgsize < 256L)
                attr.mq_msgsize = 256L;

            mqd_t rq = mq_open(q_req, O_RDWR | O_CREAT | O_EXCL, 0600, &attr);
            if (rq != (mqd_t)-1) {
                mq_unlink(q_req);
                mqd_t rs = mq_open(q_res, O_RDWR | O_CREAT | O_EXCL, 0600, &attr);
                if (rs != (mqd_t)-1) {
                    mq_unlink(q_res);
                    pool->mq_req          = rq;
                    pool->mq_res          = rs;
                    pool->mq_msgsize      = (size_t)attr.mq_msgsize;
                    pool->using_native_mq = true;
                } else {
                    mq_close(rq);
                }
            }
        }
#endif
    }

    for (uint32_t i = 0u; i < c.worker_count; ++i) {
        if (!summa_wp_ipc_spawn_worker(pool, i)) {
            summa_worker_ipc_pool_destroy(pool);
            return nullptr;
        }
    }

    return pool;
}

static bool summa_wp_ipc_poll_one_locked(SummaWorkerIpcPool* pool, int slice_ms, SummaWorkerIpcReply* out_reply);

#if SUMMA_WP_IPC_HAS_POSIX_MQ
static struct timespec summa_wp_ipc_abs_ts_ms(uint32_t add_ms) {
    struct timespec ts = {0};
    timespec_get(&ts, TIME_UTC);
    ts.tv_sec += (time_t)(add_ms / 1000u);
    ts.tv_nsec += (long)(add_ms % 1000u) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec += 1;
        ts.tv_nsec -= 1000000000L;
    }
    return ts;
}
#endif

static void summa_wp_ipc_drain_ready_replies_locked(SummaWorkerIpcPool* pool) {
    SummaWorkerIpcReply got = {0};
    while (summa_wp_ipc_poll_one_locked(pool, 0, &got)) {
        summa_wp_ipc_buf_push(pool, got);
    }
}

uint64_t summa_worker_ipc_submit(SummaWorkerIpcPool* pool, const char* op, const SummaDron* payload) {
    if (!pool || !op)
        return 0u;

    pthread_mutex_lock(&pool->mu);
    if (pool->shutting_down) {
        pthread_mutex_unlock(&pool->mu);
        return 0u;
    }

    summa_wp_ipc_reap_crashed_locked(pool);

    uint64_t  job_id = pool->next_job_id++;
    SummaDron pl     = payload ? summa_dron_clone(payload) : summa_dron_make_nil();
    SummaDron frame  = summa_worker_ipc_job_make(job_id, op, pl);

    SummaDronBytesResult enc = summa_dron_encode_binary(&frame);
    summa_dron_free(&frame);
    if (!enc.ok) {
        pthread_mutex_unlock(&pool->mu);
        return 0u;
    }

    if (enc.buffer.len > pool->cfg.max_payload_bytes) {
        summa_dron_buffer_free(&enc.buffer);
        pthread_mutex_unlock(&pool->mu);
        return 0u;
    }

    bool ok = false;
    if (pool->cfg.backend == SUMMA_WP_IPC_SHM) {
        SummaWpShmHeader* hdr      = pool->shm_hdr;
        uint8_t*          req_base = summa_wp_shm_req_base(hdr);
        uint64_t deadline = summa_wp_ipc_now_ms() + (uint64_t)(pool->cfg.timeout_ms > 0 ? pool->cfg.timeout_ms : 5000);
        for (;;) {
            if (summa_wp_shm_ring_push(
                    hdr, req_base, &hdr->req_enqueue_pos, job_id, enc.buffer.data, enc.buffer.len)) {
                summa_wp_ipc_wake_signal(pool->req_wake_pipe[1]);
                ok = true;
                break;
            }
            /* Drain completion ring into parent buffer so workers blocked on res ring can make progress. */
            summa_wp_ipc_drain_ready_replies_locked(pool);
            summa_wp_ipc_reap_crashed_locked(pool);
            if (summa_wp_ipc_now_ms() >= deadline)
                break;
            struct timespec ts = {.tv_sec = 0, .tv_nsec = 500000L};
            nanosleep(&ts, nullptr);
        }
    }
#if SUMMA_WP_IPC_HAS_POSIX_MQ
    else if (pool->using_native_mq) {
        if (enc.buffer.len <= pool->mq_msgsize) {
            uint64_t deadline =
                summa_wp_ipc_now_ms() + (uint64_t)(pool->cfg.timeout_ms > 0 ? pool->cfg.timeout_ms : 5000);
            for (;;) {
                struct timespec ts = summa_wp_ipc_abs_ts_ms(5u);
                if (mq_timedsend(pool->mq_req, (const char*)enc.buffer.data, enc.buffer.len, 0u, &ts) == 0) {
                    ok = true;
                    break;
                }
                if (errno == EINTR)
                    continue;
                if (errno == ETIMEDOUT || errno == EAGAIN) {
                    /* Drain completed messages from mq_res to prevent producer/consumer queue deadlock. */
                    summa_wp_ipc_drain_ready_replies_locked(pool);
                    summa_wp_ipc_reap_crashed_locked(pool);
                    if (summa_wp_ipc_now_ms() >= deadline)
                        break;
                    continue;
                }
                break;
            }
        }
    }
#endif
    else {
        /* Choose the least-loaded alive socketpair worker (tie-breaking with round-robin). */
        uint32_t best_idx = SUMMA_WP_IPC_MAX_WORKERS;
        size_t   best_inf = SIZE_MAX;
        for (uint32_t k = 0u; k < pool->cfg.worker_count; ++k) {
            uint32_t idx = (pool->rr_cursor + k) % pool->cfg.worker_count;
            if (pool->workers[idx].alive && pool->workers[idx].parent_fd >= 0 &&
                pool->workers[idx].inflight_len < best_inf) {
                best_inf = pool->workers[idx].inflight_len;
                best_idx = idx;
            }
        }
        if (best_idx < pool->cfg.worker_count) {
            pool->rr_cursor = (best_idx + 1u) % pool->cfg.worker_count;
            if (summa_wp_ipc_sock_send_frame(pool->workers[best_idx].parent_fd, enc.buffer.data, enc.buffer.len)) {
                summa_wp_ipc_worker_inflight_add(&pool->workers[best_idx], job_id);
                ok = true;
            }
        }
    }

    summa_dron_buffer_free(&enc.buffer);
    if (ok)
        pool->submitted++;
    pthread_mutex_unlock(&pool->mu);
    return ok ? job_id : 0u;
}

static bool summa_wp_ipc_poll_one_locked(SummaWorkerIpcPool* pool, int slice_ms, SummaWorkerIpcReply* out_reply) {
    if (pool->cfg.backend == SUMMA_WP_IPC_SHM) {
        SummaWpShmHeader* hdr      = pool->shm_hdr;
        uint8_t*          res_base = summa_wp_shm_res_base(hdr);
        uint64_t          jid      = 0u;
        uint8_t*          buf      = nullptr;
        size_t            len      = 0u;
        if (summa_wp_shm_ring_pop(hdr, res_base, &hdr->res_dequeue_pos, &jid, &buf, &len)) {
            bool dec_ok = summa_wp_ipc_decode_reply_bytes(buf, len, out_reply);
            free(buf);
            if (dec_ok && out_reply->ok)
                pool->completed++;
            else
                pool->failed++;
            return true;
        }
        if (slice_ms == 0)
            return false;

        struct pollfd pfd = {.fd = pool->res_wake_pipe[0], .events = POLLIN};
        int           pr  = poll(&pfd, 1u, slice_ms);
        if (pr > 0 && (pfd.revents & POLLIN))
            summa_wp_ipc_wake_drain(pool->res_wake_pipe[0]);

        if (summa_wp_shm_ring_pop(hdr, res_base, &hdr->res_dequeue_pos, &jid, &buf, &len)) {
            bool dec_ok = summa_wp_ipc_decode_reply_bytes(buf, len, out_reply);
            free(buf);
            if (dec_ok && out_reply->ok)
                pool->completed++;
            else
                pool->failed++;
            return true;
        }
        return false;
    }

#if SUMMA_WP_IPC_HAS_POSIX_MQ
    if (pool->using_native_mq) {
        /* On Linux, mqd_t is a pollable file descriptor! */
        struct pollfd pfd = {.fd = (int)pool->mq_res, .events = POLLIN};
        int           pr  = poll(&pfd, 1u, slice_ms);
        if (pr > 0 && (pfd.revents & POLLIN)) {
            uint8_t* buf = malloc(pool->mq_msgsize);
            if (!buf)
                return false;
            unsigned prio = 0u;
            ssize_t  n    = mq_receive(pool->mq_res, (char*)buf, pool->mq_msgsize, &prio);
            if (n > 0) {
                bool dec_ok = summa_wp_ipc_decode_reply_bytes(buf, (size_t)n, out_reply);
                free(buf);
                if (dec_ok && out_reply->ok)
                    pool->completed++;
                else
                    pool->failed++;
                return true;
            }
            free(buf);
        }
        return false;
    }
#endif

    /* Socketpair fallback: poll all alive worker fds */
    struct pollfd pfds[SUMMA_WP_IPC_MAX_WORKERS];
    uint32_t      map[SUMMA_WP_IPC_MAX_WORKERS];
    nfds_t        nfds = 0u;
    for (uint32_t i = 0u; i < pool->cfg.worker_count; ++i) {
        if (pool->workers[i].alive && pool->workers[i].parent_fd >= 0) {
            pfds[nfds].fd      = pool->workers[i].parent_fd;
            pfds[nfds].events  = POLLIN;
            pfds[nfds].revents = 0;
            map[nfds]          = i;
            nfds++;
        }
    }
    if (nfds == 0u)
        return false;

    int pr = poll(pfds, nfds, slice_ms);
    if (pr <= 0)
        return false;

    for (nfds_t k = 0u; k < nfds; ++k) {
        if (pfds[k].revents & (POLLIN | POLLHUP | POLLERR)) {
            uint32_t widx = map[k];
            uint8_t* buf  = nullptr;
            size_t   len  = 0u;
            if (summa_wp_ipc_sock_recv_frame(pool->workers[widx].parent_fd, pool->cfg.max_payload_bytes, &buf, &len) &&
                len > 0u) {
                bool dec_ok = summa_wp_ipc_decode_reply_bytes(buf, len, out_reply);
                free(buf);
                summa_wp_ipc_worker_inflight_remove(&pool->workers[widx], out_reply->job_id);
                if (dec_ok && out_reply->ok)
                    pool->completed++;
                else
                    pool->failed++;
                return true;
            }
            free(buf);
            /* EOF / error on worker socket: reap immediately on next pass */
            if (pool->workers[widx].parent_fd >= 0) {
                close(pool->workers[widx].parent_fd);
                pool->workers[widx].parent_fd = -1;
            }
            summa_wp_ipc_reap_crashed_locked(pool);
            if (summa_wp_ipc_buf_pop_any(pool, out_reply))
                return true;
        }
    }
    return false;
}

bool summa_worker_ipc_recv(SummaWorkerIpcPool* pool, int timeout_ms, SummaWorkerIpcReply* out_reply) {
    if (!pool || !out_reply)
        return false;
    memset(out_reply, 0, sizeof(*out_reply));
    out_reply->payload = summa_dron_make_nil();

    int      eff_ms   = (timeout_ms == 0) ? pool->cfg.timeout_ms : timeout_ms;
    bool     nonblock = (timeout_ms < 0);
    uint64_t deadline = (eff_ms > 0) ? (summa_wp_ipc_now_ms() + (uint64_t)eff_ms) : UINT64_MAX;

    pthread_mutex_lock(&pool->mu);
    for (;;) {
        if (summa_wp_ipc_buf_pop_any(pool, out_reply)) {
            pthread_mutex_unlock(&pool->mu);
            return true;
        }
        if (summa_wp_ipc_reap_crashed_locked(pool) && summa_wp_ipc_buf_pop_any(pool, out_reply)) {
            pthread_mutex_unlock(&pool->mu);
            return true;
        }

        int slice = 0;
        if (!nonblock) {
            uint64_t now = summa_wp_ipc_now_ms();
            if (now >= deadline) {
                pthread_mutex_unlock(&pool->mu);
                return false;
            }
            uint64_t rem = deadline - now;
            slice        = (rem > 10u) ? 10 : (int)rem;
        }

        if (summa_wp_ipc_poll_one_locked(pool, slice, out_reply)) {
            pthread_mutex_unlock(&pool->mu);
            return true;
        }
        if (nonblock) {
            pthread_mutex_unlock(&pool->mu);
            return false;
        }
    }
}

bool summa_worker_ipc_recv_id(SummaWorkerIpcPool*  pool,
                              uint64_t             job_id,
                              int                  timeout_ms,
                              SummaWorkerIpcReply* out_reply) {
    if (!pool || !out_reply || job_id == 0u)
        return false;
    memset(out_reply, 0, sizeof(*out_reply));
    out_reply->payload = summa_dron_make_nil();

    int      eff_ms   = (timeout_ms == 0) ? pool->cfg.timeout_ms : timeout_ms;
    bool     nonblock = (timeout_ms < 0);
    uint64_t deadline = (eff_ms > 0) ? (summa_wp_ipc_now_ms() + (uint64_t)eff_ms) : UINT64_MAX;

    pthread_mutex_lock(&pool->mu);
    for (;;) {
        if (summa_wp_ipc_buf_pop_id(pool, job_id, out_reply)) {
            pthread_mutex_unlock(&pool->mu);
            return true;
        }
        if (summa_wp_ipc_reap_crashed_locked(pool) && summa_wp_ipc_buf_pop_id(pool, job_id, out_reply)) {
            pthread_mutex_unlock(&pool->mu);
            return true;
        }

        int slice = 0;
        if (!nonblock) {
            uint64_t now = summa_wp_ipc_now_ms();
            if (now >= deadline) {
                pthread_mutex_unlock(&pool->mu);
                return false;
            }
            uint64_t rem = deadline - now;
            slice        = (rem > 10u) ? 10 : (int)rem;
        }

        SummaWorkerIpcReply got = {0};
        if (summa_wp_ipc_poll_one_locked(pool, slice, &got)) {
            if (got.job_id == job_id) {
                *out_reply = got;
                pthread_mutex_unlock(&pool->mu);
                return true;
            }
            summa_wp_ipc_buf_push(pool, got);
            continue;
        }
        if (nonblock) {
            pthread_mutex_unlock(&pool->mu);
            return false;
        }
    }
}

bool summa_worker_ipc_call(SummaWorkerIpcPool*  pool,
                           const char*          op,
                           const SummaDron*     payload,
                           int                  timeout_ms,
                           SummaWorkerIpcReply* out_reply) {
    uint64_t jid = summa_worker_ipc_submit(pool, op, payload);
    if (jid == 0u)
        return false;
    return summa_worker_ipc_recv_id(pool, jid, timeout_ms, out_reply);
}

void summa_worker_ipc_reply_free(SummaWorkerIpcReply* reply) {
    if (!reply)
        return;
    summa_dron_free(&reply->payload);
    free(reply->error);
    memset(reply, 0, sizeof(*reply));
}

SummaWorkerIpcStats summa_worker_ipc_stats(SummaWorkerIpcPool* pool) {
    SummaWorkerIpcStats st = {0};
    if (!pool)
        return st;
    pthread_mutex_lock(&pool->mu);
    st.backend         = pool->cfg.backend;
    st.using_native_mq = pool->using_native_mq;
    st.worker_count    = pool->cfg.worker_count;
    st.submitted       = pool->submitted;
    st.completed       = pool->completed;
    st.failed          = pool->failed;
    st.crashed_workers = pool->crashed_workers;
    for (uint32_t i = 0u; i < pool->cfg.worker_count; ++i) {
        if (pool->workers[i].alive)
            st.alive_workers++;
    }
    pthread_mutex_unlock(&pool->mu);
    return st;
}

void summa_worker_ipc_pool_destroy(SummaWorkerIpcPool* pool) {
    if (!pool)
        return;

    pthread_mutex_lock(&pool->mu);
    pool->shutting_down = true;
    pthread_mutex_unlock(&pool->mu);

    if (pool->shm_hdr)
        atomic_store_explicit(&pool->shm_hdr->shutdown, true, memory_order_release);
    if (pool->mq_shared)
        atomic_store_explicit(&pool->mq_shared->shutdown, true, memory_order_release);

    if (pool->req_wake_pipe[1] >= 0) {
        close(pool->req_wake_pipe[1]);
        pool->req_wake_pipe[1] = -1;
    }

#if SUMMA_WP_IPC_HAS_POSIX_MQ
    if (pool->using_native_mq && pool->mq_req != (mqd_t)-1) {
        uint8_t stop_msg[4] = {
            (uint8_t)(SUMMA_WP_IPC_MQ_STOP_MAGIC & 0xFFu),
            (uint8_t)((SUMMA_WP_IPC_MQ_STOP_MAGIC >> 8u) & 0xFFu),
            (uint8_t)((SUMMA_WP_IPC_MQ_STOP_MAGIC >> 16u) & 0xFFu),
            (uint8_t)((SUMMA_WP_IPC_MQ_STOP_MAGIC >> 24u) & 0xFFu),
        };
        struct timespec ts = {0};
        timespec_get(&ts, TIME_UTC);
        ts.tv_sec += 1;
        for (uint32_t i = 0u; i < pool->cfg.worker_count; ++i) {
            if (mq_timedsend(pool->mq_req, (const char*)stop_msg, sizeof(stop_msg), 1u, &ts) < 0) {
                /* best-effort wakeup; child will be signaled below if still stuck */
            }
        }
    }
#endif

    /* Close socketpair parent fds to signal EOF cleanly to socketpair workers. */
    for (uint32_t i = 0u; i < pool->cfg.worker_count; ++i) {
        if (pool->workers[i].parent_fd >= 0) {
            close(pool->workers[i].parent_fd);
            pool->workers[i].parent_fd = -1;
        }
    }

    /* Reap all worker children (graceful wait with short deadline, then SIGTERM/SIGKILL fallback). */
    for (uint32_t i = 0u; i < pool->cfg.worker_count; ++i) {
        if (pool->workers[i].pid <= 0)
            continue;
        pid_t    pid      = pool->workers[i].pid;
        int      status   = 0;
        uint64_t deadline = summa_wp_ipc_now_ms() + 1000u;
        bool     reaped   = false;
        while (summa_wp_ipc_now_ms() < deadline) {
            pid_t r = waitpid(pid, &status, WNOHANG);
            if (r == pid || r < 0) {
                reaped = true;
                break;
            }
            struct timespec ts = {.tv_sec = 0, .tv_nsec = 2000000L};
            nanosleep(&ts, nullptr);
        }
        if (!reaped) {
            kill(pid, SIGTERM);
            uint64_t kdead = summa_wp_ipc_now_ms() + 300u;
            while (summa_wp_ipc_now_ms() < kdead) {
                pid_t r = waitpid(pid, &status, WNOHANG);
                if (r == pid || r < 0) {
                    reaped = true;
                    break;
                }
                struct timespec ts = {.tv_sec = 0, .tv_nsec = 2000000L};
                nanosleep(&ts, nullptr);
            }
            if (!reaped) {
                kill(pid, SIGKILL);
                pid_t wr = waitpid(pid, &status, 0);
                if (wr < 0) {
                    /* already reaped */
                }
            }
        }
        pool->workers[i].pid   = -1;
        pool->workers[i].alive = false;
    }

    for (uint32_t i = 0u; i < SUMMA_WP_IPC_MAX_WORKERS; ++i)
        free(pool->workers[i].inflight_ids);

    for (size_t i = 0u; i < pool->buf_len; ++i)
        summa_worker_ipc_reply_free(&pool->buffered[i]);
    free(pool->buffered);

    if (pool->req_wake_pipe[0] >= 0)
        close(pool->req_wake_pipe[0]);
    if (pool->res_wake_pipe[0] >= 0)
        close(pool->res_wake_pipe[0]);
    if (pool->res_wake_pipe[1] >= 0)
        close(pool->res_wake_pipe[1]);
    if (pool->res_notify_pipe[0] >= 0)
        close(pool->res_notify_pipe[0]);
    if (pool->res_notify_pipe[1] >= 0)
        close(pool->res_notify_pipe[1]);

#if SUMMA_WP_IPC_HAS_POSIX_MQ
    if (pool->mq_req != (mqd_t)-1)
        mq_close(pool->mq_req);
    if (pool->mq_res != (mqd_t)-1)
        mq_close(pool->mq_res);
#endif

    if (pool->shm_hdr)
        munmap(pool->shm_hdr, pool->shm_bytes);
    if (pool->mq_shared)
        munmap(pool->mq_shared, sizeof(SummaWpIpcMqShared));

    pthread_mutex_destroy(&pool->mu);
    free(pool);
}

#endif /* SUMMA_WORKER_POOL_IPC_IMPLEMENTATION_ONCE */
#endif /* SUMMA_WORKER_POOL_IPC_IMPLEMENTATION */
