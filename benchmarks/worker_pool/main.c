#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

/* Benchmark for summa/worker_pool (threaded pool, work-stealing fence, strand, futures, and IPC mq/shm). */

#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_WORKER_POOL_IMPLEMENTATION
#define SUMMA_WORKER_POOL_IPC_IMPLEMENTATION
#include <summa/worker_pool/worker_pool.h>
#include <summa/worker_pool/worker_pool_ipc.h>

#include <stdatomic.h>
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

static void noop_count_fn(void* userdata, uint32_t worker_id, void* worker_tls) {
    (void)worker_id;
    (void)worker_tls;
    atomic_fetch_add_explicit((atomic_uint_fast64_t*)userdata, 1u, memory_order_relaxed);
}

static void* add_one_future_fn(void* userdata, uint32_t worker_id, void* worker_tls) {
    (void)worker_id;
    (void)worker_tls;
    return userdata;
}

static SummaDron bench_ipc_handler(const char*      op,
                                   const SummaDron* payload,
                                   uint32_t         worker_id,
                                   void*            worker_ctx,
                                   bool*            out_ok,
                                   char*            err_buf,
                                   size_t           err_cap) {
    (void)op;
    (void)worker_id;
    (void)worker_ctx;
    (void)err_buf;
    (void)err_cap;
    *out_ok = true;
    if (payload && payload->type == SummaDronInt)
        return summa_dron_make_int(payload->as.integer + 1);
    return summa_dron_make_int(0);
}

static void print_help(const char* const argv0) {
    printf("Usage: %s [--iterations N] [--threads N] [--help]\n", argv0);
    printf("Benchmarks summa/worker_pool threaded pool, work-stealing fence, strand, futures, and IPC (mq/shm).\n");
}

int main(int argc, char** argv) {
    size_t   iterations = 20u;
    uint32_t threads    = 4u;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_help(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--iterations") == 0 && i + 1 < argc) {
            iterations = (size_t)strtoull(argv[++i], nullptr, 10);
            if (iterations == 0u)
                iterations = 1u;
        } else if (strcmp(argv[i], "--threads") == 0 && i + 1 < argc) {
            unsigned long t = strtoul(argv[++i], nullptr, 10);
            if (t > 0ul && t <= 64ul)
                threads = (uint32_t)t;
        }
    }

    const size_t batch_size = 2000u;
    const size_t ipc_batch  = 64u;

    SummaWorkerPoolConfig cfg = summa_worker_pool_config_default();
    cfg.thread_count          = threads;
    SummaWorkerPool* pool     = summa_worker_pool_create(&cfg);
    if (!pool) {
        fprintf(stderr, "failed creating worker pool\n");
        return 1;
    }

    struct timespec t0, t1;

    /* 1. Batch submit + standard fence wait */
    atomic_uint_fast64_t counter = 0u;
    timespec_get(&t0, TIME_UTC);
    for (size_t it = 0u; it < iterations; ++it) {
        SummaWorkerFence fence;
        summa_worker_fence_init(&fence);
        for (size_t i = 0u; i < batch_size; ++i)
            summa_worker_pool_submit(pool, noop_count_fn, &counter, &fence, SUMMA_WP_PRIO_NORMAL);
        summa_worker_fence_wait(&fence);
        summa_worker_fence_destroy(&fence);
    }
    timespec_get(&t1, TIME_UTC);
    const double fence_ms = elapsed_ms(t0, t1) / (double)iterations;

    /* 2. Batch submit + caller work-stealing fence wait */
    timespec_get(&t0, TIME_UTC);
    for (size_t it = 0u; it < iterations; ++it) {
        SummaWorkerFence fence;
        summa_worker_fence_init_pool(&fence, pool);
        for (size_t i = 0u; i < batch_size; ++i)
            summa_worker_pool_submit(pool, noop_count_fn, &counter, &fence, SUMMA_WP_PRIO_NORMAL);
        summa_worker_fence_wait(&fence);
        summa_worker_fence_destroy(&fence);
    }
    timespec_get(&t1, TIME_UTC);
    const double steal_ms = elapsed_ms(t0, t1) / (double)iterations;

    /* 3. Serialized FIFO strand throughput */
    SummaWorkerStrand* strand = summa_worker_strand_create(pool);
    timespec_get(&t0, TIME_UTC);
    for (size_t it = 0u; it < iterations; ++it) {
        SummaWorkerFence fence;
        summa_worker_fence_init(&fence);
        for (size_t i = 0u; i < 500u; ++i)
            summa_worker_strand_submit(strand, noop_count_fn, &counter, &fence, SUMMA_WP_PRIO_NORMAL);
        summa_worker_fence_wait(&fence);
        summa_worker_fence_destroy(&fence);
    }
    timespec_get(&t1, TIME_UTC);
    const double strand_ms = elapsed_ms(t0, t1) / (double)iterations;
    summa_worker_strand_destroy(strand);

    /* 4. Future submit + get */
    SummaWorkerFuture** futs = calloc(500u, sizeof(*futs));
    timespec_get(&t0, TIME_UTC);
    for (size_t it = 0u; it < iterations; ++it) {
        for (size_t i = 0u; i < 500u; ++i)
            futs[i] = summa_worker_pool_submit_future(pool, add_one_future_fn, &counter, SUMMA_WP_PRIO_NORMAL);
        for (size_t i = 0u; i < 500u; ++i) {
            (void)summa_worker_future_get(futs[i]);
            summa_worker_future_destroy(futs[i]);
        }
    }
    timespec_get(&t1, TIME_UTC);
    const double future_ms = elapsed_ms(t0, t1) / (double)iterations;
    free(futs);
    summa_worker_pool_destroy(pool);

    /* 5. Multi-process IPC SHM round-trip */
    SummaWorkerIpcConfig shm_cfg = summa_worker_ipc_config_default();
    shm_cfg.backend              = SUMMA_WP_IPC_SHM;
    shm_cfg.worker_count         = 2u;
    shm_cfg.handler              = bench_ipc_handler;
    SummaWorkerIpcPool* shm_pool = summa_worker_ipc_pool_create(&shm_cfg);
    double              shm_ms   = 0.0;
    if (shm_pool) {
        SummaDron arg = summa_dron_make_int(41);
        timespec_get(&t0, TIME_UTC);
        for (size_t it = 0u; it < iterations; ++it) {
            for (size_t i = 0u; i < ipc_batch; ++i)
                summa_worker_ipc_submit(shm_pool, "inc", &arg);
            for (size_t i = 0u; i < ipc_batch; ++i) {
                SummaWorkerIpcReply rep = {0};
                if (summa_worker_ipc_recv(shm_pool, 5000, &rep))
                    summa_worker_ipc_reply_free(&rep);
            }
        }
        timespec_get(&t1, TIME_UTC);
        shm_ms = elapsed_ms(t0, t1) / (double)iterations;
        summa_dron_free(&arg);
        summa_worker_ipc_pool_destroy(shm_pool);
    }

    /* 6. Multi-process IPC MQ round-trip */
    SummaWorkerIpcConfig mq_cfg = summa_worker_ipc_config_default();
    mq_cfg.backend              = SUMMA_WP_IPC_MQ;
    mq_cfg.worker_count         = 2u;
    mq_cfg.handler              = bench_ipc_handler;
    SummaWorkerIpcPool* mq_pool = summa_worker_ipc_pool_create(&mq_cfg);
    double              mq_ms   = 0.0;
    if (mq_pool) {
        SummaDron arg = summa_dron_make_int(41);
        timespec_get(&t0, TIME_UTC);
        for (size_t it = 0u; it < iterations; ++it) {
            for (size_t i = 0u; i < ipc_batch; ++i)
                summa_worker_ipc_submit(mq_pool, "inc", &arg);
            for (size_t i = 0u; i < ipc_batch; ++i) {
                SummaWorkerIpcReply rep = {0};
                if (summa_worker_ipc_recv(mq_pool, 5000, &rep))
                    summa_worker_ipc_reply_free(&rep);
            }
        }
        timespec_get(&t1, TIME_UTC);
        mq_ms = elapsed_ms(t0, t1) / (double)iterations;
        summa_dron_free(&arg);
        summa_worker_ipc_pool_destroy(mq_pool);
    }

    printf("worker_pool/submit_fence       tasks=%zu  ms/iter=%.3f\n", batch_size, fence_ms);
    printf("worker_pool/work_steal_fence   tasks=%zu  ms/iter=%.3f\n", batch_size, steal_ms);
    printf("worker_pool/strand_fifo        tasks=500   ms/iter=%.3f\n", strand_ms);
    printf("worker_pool/futures            tasks=500   ms/iter=%.3f\n", future_ms);
    printf("worker_pool/ipc_shm            tasks=%zu    ms/iter=%.3f\n", ipc_batch, shm_ms);
    printf("worker_pool/ipc_mq             tasks=%zu    ms/iter=%.3f\n", ipc_batch, mq_ms);
    return 0;
}
