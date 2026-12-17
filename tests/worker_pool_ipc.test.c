#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_WORKER_POOL_IPC_IMPLEMENTATION
#include <summa/worker_pool/worker_pool_ipc.h>
#include <summa/worker_pool/worker_pool_ipc.h> /* verify include guard */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef SummaWorkerIpcPool* ScopedIpcPool;

static void destroy_scoped_ipc_pool(ScopedIpcPool p) {
    summa_worker_ipc_pool_destroy(p);
}

#define SCOPED_IPC_POOL(var, cfg_ptr) \
    SUMMA_TEST_SCOPED_VALUE(ScopedIpcPool, var, summa_worker_ipc_pool_create(cfg_ptr), destroy_scoped_ipc_pool)

typedef SummaDron* ScopedDronPtr;

static ScopedDronPtr alloc_dron(SummaDron v) {
    ScopedDronPtr p = malloc(sizeof(*p));
    if (p)
        *p = v;
    else
        summa_dron_free(&v);
    return p;
}

static void destroy_scoped_dron(ScopedDronPtr p) {
    if (!p)
        return;
    summa_dron_free(p);
    free(p);
}

#define SCOPED_DRON(var, val) SUMMA_TEST_SCOPED_VALUE(ScopedDronPtr, var, alloc_dron(val), destroy_scoped_dron)

typedef SummaWorkerIpcReply* ScopedReplyPtr;

static ScopedReplyPtr make_scoped_reply(void) {
    return calloc(1u, sizeof(SummaWorkerIpcReply));
}

static void destroy_scoped_reply(ScopedReplyPtr r) {
    if (!r)
        return;
    summa_worker_ipc_reply_free(r);
    free(r);
}

#define SCOPED_REPLY(var) SUMMA_TEST_SCOPED_VALUE(ScopedReplyPtr, var, make_scoped_reply(), destroy_scoped_reply)

typedef uint8_t* ScopedBytes;

static void free_scoped_bytes(ScopedBytes b) {
    free(b);
}

#define SCOPED_BYTES(var, n) SUMMA_TEST_SCOPED_VALUE(ScopedBytes, var, calloc((n), 1u), free_scoped_bytes)

/* ── IPC Test Worker Handler ──────────────────────────────────────────────── */

static SummaDron test_ipc_handler(const char*      op,
                                  const SummaDron* payload,
                                  uint32_t         worker_id,
                                  void*            worker_ctx,
                                  bool*            out_ok,
                                  char*            err_buf,
                                  size_t           err_cap) {
    (void)worker_ctx;
    if (strcmp(op, "square") == 0 && payload && payload->type == SummaDronInt) {
        int64_t x = payload->as.integer;
        *out_ok   = true;
        return summa_dron_make_int(x * x);
    }
    if (strcmp(op, "echo_bytes") == 0 && payload && payload->type == SummaDronBytes) {
        /* Compute checksum + return modified byte buffer to prove large zero-copy binary round-trip. */
        size_t   len = payload->as.slice.len;
        uint8_t* tmp = malloc(len);
        if (!tmp) {
            *out_ok = false;
            snprintf(err_buf, err_cap, "oom");
            return summa_dron_make_nil();
        }
        for (size_t i = 0u; i < len; ++i)
            tmp[i] = (uint8_t)(((const uint8_t*)payload->as.slice.data)[i] ^ 0x5Au);
        SummaDron res = summa_dron_make_bytes(tmp, len);
        free(tmp);
        *out_ok = true;
        return res;
    }
    if (strcmp(op, "who") == 0) {
        SummaDron m = summa_dron_make_map();
        summa_dron_map_set(&m, summa_dron_make_keyword("worker-id"), summa_dron_make_int((int64_t)worker_id));
        summa_dron_map_set(&m, summa_dron_make_keyword("pid"), summa_dron_make_int((int64_t)getpid()));
        *out_ok = true;
        return m;
    }
    if (strcmp(op, "fail") == 0) {
        *out_ok = false;
        snprintf(err_buf, err_cap, "intentional worker error");
        return summa_dron_make_nil();
    }
    if (strcmp(op, "crash") == 0) {
        raise(SIGKILL);
    }
    *out_ok = false;
    snprintf(err_buf, err_cap, "unknown op: %.64s", op ? op : "");
    return summa_dron_make_nil();
}

/* ── Tests ────────────────────────────────────────────────────────────────── */

void test_ipc_dron_tagged_framing(void) {
    SCOPED_DRON(job, summa_worker_ipc_job_make(77u, "render", summa_dron_make_int(1234))) {
        SummaDronBytesResult txt = summa_dron_format_text(job, false);
        SUMMA_TEST_ASSERT(txt.ok);
        SUMMA_TEST_ASSERT(strstr((const char*)txt.buffer.data, "^WorkerJob") != nullptr);
        summa_dron_buffer_free(&txt.buffer);

        SummaDronBytesResult bin = summa_dron_encode_binary(job);
        SUMMA_TEST_ASSERT(bin.ok);
        SummaDronResult dec = summa_dron_decode_binary(bin.buffer.data, bin.buffer.len);
        summa_dron_buffer_free(&bin.buffer);
        SUMMA_TEST_ASSERT(dec.ok);

        uint64_t         id = 0u;
        const char*      op = nullptr;
        const SummaDron* pl = nullptr;
        SUMMA_TEST_ASSERT(summa_worker_ipc_job_unpack(&dec.value, &id, &op, &pl));
        SUMMA_TEST_ASSERT_EQ(77ULL, id);
        SUMMA_TEST_ASSERT_EQ_STR("render", op);
        SUMMA_TEST_ASSERT_NOT_NULL(pl);
        SUMMA_TEST_ASSERT_EQ(SummaDronInt, pl->type);
        SUMMA_TEST_ASSERT_EQ(1234LL, pl->as.integer);
        summa_dron_free(&dec.value);
    }

    SCOPED_DRON(res, summa_worker_ipc_result_make(77u, true, summa_dron_make_string("done"), "", 9999)) {
        SummaDronBytesResult txt = summa_dron_format_text(res, false);
        SUMMA_TEST_ASSERT(txt.ok);
        SUMMA_TEST_ASSERT(strstr((const char*)txt.buffer.data, "^WorkerResult") != nullptr);
        summa_dron_buffer_free(&txt.buffer);

        SummaDronBytesResult bin = summa_dron_encode_binary(res);
        SUMMA_TEST_ASSERT(bin.ok);
        SummaDronResult dec = summa_dron_decode_binary(bin.buffer.data, bin.buffer.len);
        summa_dron_buffer_free(&bin.buffer);
        SUMMA_TEST_ASSERT(dec.ok);

        uint64_t         id   = 0u;
        bool             ok   = false;
        const SummaDron* pl   = nullptr;
        const char*      err  = nullptr;
        int64_t          wpid = 0;
        SUMMA_TEST_ASSERT(summa_worker_ipc_result_unpack(&dec.value, &id, &ok, &pl, &err, &wpid));
        SUMMA_TEST_ASSERT_EQ(77ULL, id);
        SUMMA_TEST_ASSERT(ok);
        SUMMA_TEST_ASSERT_NOT_NULL(pl);
        SUMMA_TEST_ASSERT_EQ_STR("done", pl->as.slice.data);
        SUMMA_TEST_ASSERT_EQ(9999LL, wpid);
        summa_dron_free(&dec.value);
    }
}

static void run_backend_suite(SummaWorkerIpcBackend backend, size_t large_blob_bytes) {
    SummaWorkerIpcConfig cfg = summa_worker_ipc_config_default();
    cfg.backend              = backend;
    cfg.worker_count         = 2u;
    cfg.queue_capacity       = 32u;
    cfg.max_payload_bytes    = (large_blob_bytes > 0u) ? (large_blob_bytes + 4096u) : 8192u;
    cfg.timeout_ms           = 5000;
    cfg.handler              = test_ipc_handler;

    SCOPED_IPC_POOL(pool, &cfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(pool);

        /* 1. Verify execution happens in separate OS worker processes (worker_pid != parent pid). */
        SCOPED_REPLY(who_rep) {
            SUMMA_TEST_ASSERT(summa_worker_ipc_call(pool, "who", nullptr, 5000, who_rep));
            SUMMA_TEST_ASSERT(who_rep->ok);
            SUMMA_TEST_ASSERT(who_rep->worker_pid > 0);
            SUMMA_TEST_ASSERT(who_rep->worker_pid != (int64_t)getpid());
        }

        /* 2. Batch parallel submission + out-of-order recv_id verification. */
        uint64_t jids[24] = {0};
        for (int i = 0; i < 24; ++i) {
            SCOPED_DRON(arg, summa_dron_make_int(i + 1)) {
                jids[i] = summa_worker_ipc_submit(pool, "square", arg);
                SUMMA_TEST_ASSERT(jids[i] > 0u);
            }
        }
        /* Collect in reverse order to exercise internal reply buffering. */
        for (int i = 23; i >= 0; --i) {
            SCOPED_REPLY(rep) {
                SUMMA_TEST_ASSERT(summa_worker_ipc_recv_id(pool, jids[i], 5000, rep));
                SUMMA_TEST_ASSERT(rep->ok);
                SUMMA_TEST_ASSERT_EQ(jids[i], rep->job_id);
                SUMMA_TEST_ASSERT_EQ(SummaDronInt, rep->payload.type);
                SUMMA_TEST_ASSERT_EQ((int64_t)(i + 1) * (int64_t)(i + 1), rep->payload.as.integer);
            }
        }

        /* 3. Handler error propagation. */
        SCOPED_REPLY(err_rep) {
            SUMMA_TEST_ASSERT(summa_worker_ipc_call(pool, "fail", nullptr, 5000, err_rep));
            SUMMA_TEST_ASSERT(!err_rep->ok);
            SUMMA_TEST_ASSERT_NOT_NULL(err_rep->error);
            SUMMA_TEST_ASSERT(strstr(err_rep->error, "intentional worker error") != nullptr);
        }

        /* 4. Large binary payload round-trip (especially for SHM zero-copy ring). */
        if (large_blob_bytes > 0u) {
            SCOPED_BYTES(raw, large_blob_bytes) {
                for (size_t i = 0u; i < large_blob_bytes; ++i)
                    raw[i] = (uint8_t)((i * 37u + 13u) & 0xFFu);
                SCOPED_DRON(blob, summa_dron_make_bytes(raw, large_blob_bytes)) {
                    SCOPED_REPLY(brep) {
                        SUMMA_TEST_ASSERT(summa_worker_ipc_call(pool, "echo_bytes", blob, 5000, brep));
                        SUMMA_TEST_ASSERT(brep->ok);
                        SUMMA_TEST_ASSERT_EQ(SummaDronBytes, brep->payload.type);
                        SUMMA_TEST_ASSERT_EQ(large_blob_bytes, brep->payload.as.slice.len);
                        for (size_t i = 0u; i < large_blob_bytes; ++i) {
                            uint8_t exp = (uint8_t)(raw[i] ^ 0x5Au);
                            uint8_t got = (uint8_t)brep->payload.as.slice.data[i];
                            if (exp != got) {
                                SUMMA_TEST_ASSERT_EQ(exp, got);
                                break;
                            }
                        }
                    }
                }
            }
        }

        /* 5. Process-level crash isolation: crashing one worker returns error reply and pool recovers! */
        SCOPED_REPLY(crash_rep) {
            SUMMA_TEST_ASSERT(summa_worker_ipc_call(pool, "crash", nullptr, 5000, crash_rep));
            SUMMA_TEST_ASSERT(!crash_rep->ok);
            SUMMA_TEST_ASSERT_NOT_NULL(crash_rep->error);
        }
        SummaWorkerIpcStats st = summa_worker_ipc_stats(pool);
        SUMMA_TEST_ASSERT(st.crashed_workers >= 1ULL);

        /* Pool remains healthy and serves subsequent jobs after worker crash & respawn. */
        SCOPED_DRON(arg, summa_dron_make_int(12)) {
            SCOPED_REPLY(after_rep) {
                SUMMA_TEST_ASSERT(summa_worker_ipc_call(pool, "square", arg, 5000, after_rep));
                SUMMA_TEST_ASSERT(after_rep->ok);
                SUMMA_TEST_ASSERT_EQ(144LL, after_rep->payload.as.integer);
            }
        }
    }
}

void test_ipc_mq_backend(void) {
    run_backend_suite(SUMMA_WP_IPC_MQ, 0u);
}

void test_ipc_shm_backend(void) {
    run_backend_suite(SUMMA_WP_IPC_SHM, 32768u);
}

int main(int argc, char** argv) {
    summa_test_begin("worker_pool_ipc", argc, argv);
    SUMMA_TEST_RUN(test_ipc_dron_tagged_framing);
    SUMMA_TEST_RUN(test_ipc_mq_backend);
    SUMMA_TEST_RUN(test_ipc_shm_backend);
    return summa_test_end();
}
