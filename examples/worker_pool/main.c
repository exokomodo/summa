#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_WORKER_POOL_IMPLEMENTATION
#include <summa/worker_pool/worker_pool.h>

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

static void* square_work(void* userdata, uint32_t worker_id, void* worker_tls) {
    (void)worker_tls;
    int  x   = *(int*)userdata;
    int* out = malloc(sizeof(int));
    if (out) {
        *out = x * x;
        printf("worker %u: %d^2 = %d\n", worker_id, x, *out);
    }
    return out;
}

typedef struct {
    int*                    log;
    size_t*                 count;
    int                     step;
    SummaWorkerCancelToken* tok;
    uint64_t                gen;
} StrandStep;

static void strand_step_fn(void* userdata, uint32_t worker_id, void* worker_tls) {
    (void)worker_id;
    (void)worker_tls;
    StrandStep* s = userdata;
    if (summa_worker_cancel_token_is_stale(s->tok, s->gen))
        return;
    s->log[(*s->count)++] = s->step;
}

int main(void) {
    SummaWorkerPoolConfig cfg = summa_worker_pool_config_default();
    cfg.thread_count          = 4u;
    SummaWorkerPool* pool     = summa_worker_pool_create(&cfg);
    if (!pool)
        return 1;

    /* 1. Parallel futures */
    int                inputs[6]  = {2, 3, 5, 7, 11, 13};
    SummaWorkerFuture* futures[6] = {nullptr};
    for (int i = 0; i < 6; ++i) {
        futures[i] = summa_worker_pool_submit_future(pool, square_work, &inputs[i], SUMMA_WP_PRIO_NORMAL);
    }

    int sum = 0;
    for (int i = 0; i < 6; ++i) {
        int* res = summa_worker_future_get(futures[i]);
        if (res) {
            sum += *res;
            free(res);
        }
        summa_worker_future_destroy(futures[i]);
    }

    /* 2. FIFO strand + cancel token + caller work-stealing fence */
    SummaWorkerCancelToken tok;
    summa_worker_cancel_token_init(&tok);
    uint64_t           gen    = summa_worker_cancel_token_generation(&tok);
    SummaWorkerStrand* strand = summa_worker_strand_create(pool);
    SummaWorkerFence   fence  = {0};
    summa_worker_fence_init_pool(&fence, pool);

    int        log[4]   = {0};
    size_t     log_len  = 0u;
    StrandStep steps[4] = {0};
    for (int i = 0; i < 4; ++i) {
        steps[i] = (StrandStep){.log = log, .count = &log_len, .step = i + 1, .tok = &tok, .gen = gen};
        summa_worker_strand_submit(strand, strand_step_fn, &steps[i], &fence, SUMMA_WP_PRIO_NORMAL);
    }
    summa_worker_fence_wait(&fence);
    summa_worker_fence_destroy(&fence);
    summa_worker_strand_destroy(strand);

    SummaWorkerPoolStats st = summa_worker_pool_stats(pool);
    printf("sum=%d strand_steps=%zu completed=%llu stolen=%llu busy_us=%llu\n",
           sum,
           log_len,
           (unsigned long long)st.completed,
           (unsigned long long)st.stolen,
           (unsigned long long)st.busy_us);
    summa_worker_pool_destroy(pool);
    return 0;
}
