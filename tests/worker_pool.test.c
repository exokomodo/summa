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
#include <summa/worker_pool/worker_pool.h> /* verify include guard */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>

typedef SummaWorkerPool* ScopedPool;

static void destroy_scoped_pool(ScopedPool p) {
    summa_worker_pool_destroy(p);
}

#define SCOPED_POOL(var, cfg_ptr) \
    SUMMA_TEST_SCOPED_VALUE(ScopedPool, var, summa_worker_pool_create(cfg_ptr), destroy_scoped_pool)

typedef SummaWorkerFuture* ScopedFuture;

static void destroy_scoped_future(ScopedFuture f) {
    summa_worker_future_destroy(f);
}

#define SCOPED_FUTURE(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedFuture, var, (init), destroy_scoped_future)

typedef SummaWorkerFence* ScopedFencePtr;

static ScopedFencePtr make_scoped_fence(void) {
    ScopedFencePtr f = malloc(sizeof(*f));
    if (f)
        summa_worker_fence_init(f);
    return f;
}

static void destroy_scoped_fence(ScopedFencePtr f) {
    if (!f)
        return;
    summa_worker_fence_destroy(f);
    free(f);
}

#define SCOPED_FENCE(var) SUMMA_TEST_SCOPED_VALUE(ScopedFencePtr, var, make_scoped_fence(), destroy_scoped_fence)

static ScopedFencePtr make_scoped_pool_fence(SummaWorkerPool* pool) {
    ScopedFencePtr f = malloc(sizeof(*f));
    if (f)
        summa_worker_fence_init_pool(f, pool);
    return f;
}

#define SCOPED_POOL_FENCE(var, pool) \
    SUMMA_TEST_SCOPED_VALUE(ScopedFencePtr, var, make_scoped_pool_fence(pool), destroy_scoped_fence)

typedef SummaWorkerStrand* ScopedStrand;

static void destroy_scoped_strand(ScopedStrand s) {
    summa_worker_strand_destroy(s);
}

#define SCOPED_STRAND(var, pool) \
    SUMMA_TEST_SCOPED_VALUE(ScopedStrand, var, summa_worker_strand_create(pool), destroy_scoped_strand)

typedef int* ScopedIntPtr;

static void free_scoped_int(ScopedIntPtr p) {
    free(p);
}

#define SCOPED_INT_PTR(var, init) SUMMA_TEST_SCOPED_VALUE(ScopedIntPtr, var, (init), free_scoped_int)

typedef struct {
    atomic_int* counter;
    int         delta;
} CountJob;

static void count_job_fn(void* userdata, uint32_t worker_id, void* worker_tls) {
    (void)worker_id;
    (void)worker_tls;
    CountJob* j = userdata;
    atomic_fetch_add(j->counter, j->delta);
}

void test_worker_pool_parallel_and_fence(void) {
    SummaWorkerPoolConfig cfg = summa_worker_pool_config_default();
    cfg.thread_count          = 4u;

    SCOPED_POOL(pool, &cfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(pool);
        SCOPED_FENCE(fence) {
            atomic_int total = 0;
            CountJob   jobs[200];
            for (int i = 0; i < 200; ++i) {
                jobs[i] = (CountJob){.counter = &total, .delta = i + 1};
                SUMMA_TEST_ASSERT(summa_worker_pool_submit(pool, count_job_fn, &jobs[i], fence, SUMMA_WP_PRIO_NORMAL));
            }
            summa_worker_fence_wait(fence);
            SUMMA_TEST_ASSERT_EQ_INT(20100, atomic_load(&total));
        }

        SummaWorkerPoolStats st = summa_worker_pool_stats(pool);
        SUMMA_TEST_ASSERT_EQ(4u, st.thread_count);
        SUMMA_TEST_ASSERT_EQ(200ULL, st.submitted);
        SUMMA_TEST_ASSERT_EQ(200ULL, st.completed);
        SUMMA_TEST_ASSERT_EQ(0ULL, st.queue_depth);
    }
}

static void* square_future_fn(void* userdata, uint32_t worker_id, void* worker_tls) {
    (void)worker_id;
    int* tls = worker_tls;
    int* in  = userdata;
    int* out = malloc(sizeof(int));
    *out     = (*in) * (*in) + (tls ? *tls : 0);
    return out;
}

static void* tls_init_fn(uint32_t worker_id, void* hook_ctx) {
    atomic_int* init_cnt = hook_ctx;
    atomic_fetch_add(init_cnt, 1);
    int* slot = malloc(sizeof(int));
    *slot     = (int)(worker_id * 0u + 10u); /* uniform deterministic offset = 10 per worker */
    return slot;
}

static void tls_stop_fn(uint32_t worker_id, void* worker_tls, void* hook_ctx) {
    (void)worker_id;
    (void)hook_ctx;
    free(worker_tls);
}

void test_worker_pool_futures_and_tls_hooks(void) {
    atomic_int            tls_inits = 0;
    SummaWorkerPoolConfig cfg       = summa_worker_pool_config_default();
    cfg.thread_count                = 3u;
    cfg.on_worker_start             = tls_init_fn;
    cfg.on_worker_stop              = tls_stop_fn;
    cfg.hook_ctx                    = &tls_inits;

    SCOPED_POOL(pool, &cfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(pool);
        int arg = 7;
        SCOPED_FUTURE(fut, summa_worker_pool_submit_future(pool, square_future_fn, &arg, SUMMA_WP_PRIO_HIGH)) {
            SUMMA_TEST_ASSERT_NOT_NULL(fut);
            int* res = summa_worker_future_get(fut);
            SUMMA_TEST_ASSERT_NOT_NULL(res);
            SUMMA_TEST_ASSERT_EQ_INT(59, *res); /* 7*7 + 10 */
            free(res);
            SUMMA_TEST_ASSERT(summa_worker_future_ready(fut));
        }
    }
    SUMMA_TEST_ASSERT_EQ_INT(3, atomic_load(&tls_inits));
}

typedef struct {
    summa_wp_mutex_t* mu;
    summa_wp_cond_t*  cv;
    bool*             release;
    atomic_int*       ran;
} GateJob;

static void gated_job_fn(void* userdata, uint32_t worker_id, void* worker_tls) {
    (void)worker_id;
    (void)worker_tls;
    GateJob* g = userdata;
    summa_wp_mu_lock(g->mu);
    while (!*g->release)
        summa_wp_cv_wait(g->cv, g->mu);
    summa_wp_mu_unlock(g->mu);
    atomic_fetch_add(g->ran, 1);
}

void test_worker_pool_backpressure_try_fail_and_drop_oldest(void) {
    summa_wp_mutex_t gate_mu;
    summa_wp_cond_t  gate_cv;
    summa_wp_mu_init(&gate_mu);
    summa_wp_cv_init(&gate_cv);

    bool                  release = false;
    atomic_int            ran     = 0;
    SummaWorkerPoolConfig cfg     = {
        .thread_count   = 1u,
        .queue_capacity = 2u,
        .backpressure   = SUMMA_WP_TRY_FAIL,
    };

    SCOPED_POOL(pool, &cfg) {
        GateJob gj = {.mu = &gate_mu, .cv = &gate_cv, .release = &release, .ran = &ran};
        /* Fill the 1 worker + 2 queued slots; 4th submission must fail under TRY_FAIL. */
        SUMMA_TEST_ASSERT(summa_worker_pool_submit(pool, gated_job_fn, &gj, nullptr, SUMMA_WP_PRIO_NORMAL));
        /* Wait briefly until the 1st job is picked up by the worker or safely saturate queue:
         * submit until rejected proves capacity ceiling was reached cleanly. */
        bool saw_reject = false;
        for (int i = 0; i < 8; ++i) {
            if (!summa_worker_pool_submit(pool, gated_job_fn, &gj, nullptr, SUMMA_WP_PRIO_NORMAL)) {
                saw_reject = true;
                break;
            }
        }
        SUMMA_TEST_ASSERT(saw_reject);

        summa_wp_mu_lock(&gate_mu);
        release = true;
        summa_wp_cv_broadcast(&gate_cv);
        summa_wp_mu_unlock(&gate_mu);
        summa_worker_pool_drain(pool);
        SUMMA_TEST_ASSERT(summa_worker_pool_stats(pool).rejected >= 1ULL);
    }

    release = false;
    atomic_store(&ran, 0);
    SummaWorkerPoolConfig dcfg = {
        .thread_count   = 1u,
        .queue_capacity = 1u,
        .backpressure   = SUMMA_WP_DROP_OLDEST,
    };
    SCOPED_POOL(dpool, &dcfg) {
        GateJob gj = {.mu = &gate_mu, .cv = &gate_cv, .release = &release, .ran = &ran};
        SUMMA_TEST_ASSERT(summa_worker_pool_submit(dpool, gated_job_fn, &gj, nullptr, SUMMA_WP_PRIO_NORMAL));
        /* Multiple rapid submits on capacity=1 under DROP_OLDEST should never fail. */
        for (int i = 0; i < 6; ++i)
            SUMMA_TEST_ASSERT(summa_worker_pool_submit(dpool, gated_job_fn, &gj, nullptr, SUMMA_WP_PRIO_LOW));

        summa_wp_mu_lock(&gate_mu);
        release = true;
        summa_wp_cv_broadcast(&gate_cv);
        summa_wp_mu_unlock(&gate_mu);
        summa_worker_pool_drain(dpool);
    }

    summa_wp_cv_destroy(&gate_cv);
    summa_wp_mu_destroy(&gate_mu);
}

typedef struct {
    int*       order;
    atomic_int next_idx;
} PrioLog;

typedef struct {
    PrioLog* log;
    int      tag;
    GateJob* gate;
} PrioJob;

static void prio_worker_fn(void* userdata, uint32_t worker_id, void* worker_tls) {
    (void)worker_id;
    (void)worker_tls;
    PrioJob* pj         = userdata;
    int      idx        = atomic_fetch_add(&pj->log->next_idx, 1);
    pj->log->order[idx] = pj->tag;
}

void test_worker_pool_priority_and_cancel_shutdown(void) {
    summa_wp_mutex_t gate_mu;
    summa_wp_cond_t  gate_cv;
    summa_wp_mu_init(&gate_mu);
    summa_wp_cv_init(&gate_cv);

    bool                  release = false;
    atomic_int            ran     = 0;
    SummaWorkerPoolConfig cfg     = summa_worker_pool_config_default();
    cfg.thread_count              = 1u;

    int     order[4] = {0};
    PrioLog log      = {.order = order, .next_idx = 0};

    SCOPED_POOL(pool, &cfg) {
        GateJob gj = {.mu = &gate_mu, .cv = &gate_cv, .release = &release, .ran = &ran};
        SUMMA_TEST_ASSERT(summa_worker_pool_submit(pool, gated_job_fn, &gj, nullptr, SUMMA_WP_PRIO_HIGH));
        /* Give the single worker a chance to dequeue the gate job by spinning briefly, or accept
         * if all 3 priorities run after gate. Even better: poll stats.queue_depth == 0. */
        while (summa_worker_pool_stats(pool).queue_depth > 0u) {
            /* busy wait until worker enters gate */
        }

        PrioJob j_low  = {.log = &log, .tag = 3};
        PrioJob j_norm = {.log = &log, .tag = 2};
        PrioJob j_high = {.log = &log, .tag = 1};
        SUMMA_TEST_ASSERT(summa_worker_pool_submit(pool, prio_worker_fn, &j_low, nullptr, SUMMA_WP_PRIO_LOW));
        SUMMA_TEST_ASSERT(summa_worker_pool_submit(pool, prio_worker_fn, &j_norm, nullptr, SUMMA_WP_PRIO_NORMAL));
        SUMMA_TEST_ASSERT(summa_worker_pool_submit(pool, prio_worker_fn, &j_high, nullptr, SUMMA_WP_PRIO_HIGH));

        summa_wp_mu_lock(&gate_mu);
        release = true;
        summa_wp_cv_broadcast(&gate_cv);
        summa_wp_mu_unlock(&gate_mu);
        summa_worker_pool_drain(pool);

        SUMMA_TEST_ASSERT_EQ_INT(1, order[0]);
        SUMMA_TEST_ASSERT_EQ_INT(2, order[1]);
        SUMMA_TEST_ASSERT_EQ_INT(3, order[2]);

        /* Cancel shutdown drops unstarted tasks cleanly without crashing or leaking. */
        release = false;
        SUMMA_TEST_ASSERT(summa_worker_pool_submit(pool, gated_job_fn, &gj, nullptr, SUMMA_WP_PRIO_HIGH));
        while (summa_worker_pool_stats(pool).queue_depth > 0u) {
        }
        int arg = 5;
        SCOPED_FUTURE(f_cancelled, summa_worker_pool_submit_future(pool, square_future_fn, &arg, SUMMA_WP_PRIO_LOW)) {
            summa_wp_mu_lock(&gate_mu);
            release = true;
            summa_wp_cv_broadcast(&gate_cv);
            summa_wp_mu_unlock(&gate_mu);
            summa_worker_pool_shutdown(pool, true);
            void* got = summa_worker_future_get(f_cancelled);
            free(got);
        }
    }

    summa_wp_cv_destroy(&gate_cv);
    summa_wp_mu_destroy(&gate_mu);
}

typedef struct {
    int        expected_seq;
    int*       observed;
    size_t*    count;
    atomic_int in_flight;
    atomic_int overlap_detected;
} StrandState;

typedef struct {
    StrandState* state;
    int          seq;
} StrandJob;

static void strand_fifo_fn(void* userdata, uint32_t worker_id, void* worker_tls) {
    (void)worker_id;
    (void)worker_tls;
    StrandJob*   j = userdata;
    StrandState* s = j->state;
    if (atomic_fetch_add(&s->in_flight, 1) != 0)
        atomic_fetch_add(&s->overlap_detected, 1);
    /* Non-atomic writes to s->observed / s->count are safe because strand serializes execution. */
    s->observed[(*s->count)++] = j->seq;
    atomic_fetch_sub(&s->in_flight, 1);
}

static void* strand_future_fn(void* userdata, uint32_t worker_id, void* worker_tls) {
    (void)worker_id;
    (void)worker_tls;
    int  x   = *(int*)userdata;
    int* out = malloc(sizeof(int));
    if (out)
        *out = x * 3 + 1;
    return out;
}

void test_worker_pool_strand_fifo_and_futures(void) {
    SummaWorkerPoolConfig cfg = summa_worker_pool_config_default();
    cfg.thread_count          = 4u;

    SCOPED_POOL(pool, &cfg) {
        SUMMA_TEST_ASSERT_NOT_NULL(pool);
        SCOPED_STRAND(strand, pool) {
            SUMMA_TEST_ASSERT_NOT_NULL(strand);
            int         observed[64] = {0};
            size_t      count        = 0u;
            StrandState state        = {
                .expected_seq     = 0,
                .observed         = observed,
                .count            = &count,
                .in_flight        = 0,
                .overlap_detected = 0,
            };
            StrandJob jobs[64];

            SCOPED_FENCE(fence) {
                for (int i = 0; i < 64; ++i) {
                    jobs[i] = (StrandJob){.state = &state, .seq = i};
                    SUMMA_TEST_ASSERT(
                        summa_worker_strand_submit(strand, strand_fifo_fn, &jobs[i], fence, SUMMA_WP_PRIO_NORMAL));
                }
                summa_worker_fence_wait(fence);
            }

            summa_worker_strand_drain(strand);
            SUMMA_TEST_ASSERT_EQ(0u, summa_worker_strand_pending(strand));
            SUMMA_TEST_ASSERT_EQ_INT(0, atomic_load(&state.overlap_detected));
            SUMMA_TEST_ASSERT_EQ(64u, count);
            for (int i = 0; i < 64; ++i)
                SUMMA_TEST_ASSERT_EQ_INT(i, observed[i]);

            int v = 13;
            SCOPED_FUTURE(fut, summa_worker_strand_submit_future(strand, strand_future_fn, &v, SUMMA_WP_PRIO_HIGH)) {
                SUMMA_TEST_ASSERT_NOT_NULL(fut);
                SCOPED_INT_PTR(res, summa_worker_future_get(fut)) {
                    SUMMA_TEST_ASSERT_NOT_NULL(res);
                    SUMMA_TEST_ASSERT_EQ_INT(40, *res);
                }
            }
        }
    }
}

typedef struct {
    SummaWorkerCancelToken* tok;
    uint64_t                gen;
    atomic_int*             completed;
    atomic_int*             skipped;
} CancelJob;

static void cancel_token_fn(void* userdata, uint32_t worker_id, void* worker_tls) {
    (void)worker_id;
    (void)worker_tls;
    CancelJob* j = userdata;
    if (summa_worker_cancel_token_is_stale(j->tok, j->gen)) {
        atomic_fetch_add(j->skipped, 1);
        return;
    }
    atomic_fetch_add(j->completed, 1);
}

void test_worker_pool_cancel_token(void) {
    SummaWorkerCancelToken tok;
    summa_worker_cancel_token_init(&tok);
    uint64_t g1 = summa_worker_cancel_token_generation(&tok);
    SUMMA_TEST_ASSERT(g1 >= 1u);
    SUMMA_TEST_ASSERT(!summa_worker_cancel_token_is_cancelled(&tok));
    SUMMA_TEST_ASSERT(!summa_worker_cancel_token_is_stale(&tok, g1));

    summa_worker_cancel_token_cancel(&tok);
    SUMMA_TEST_ASSERT(summa_worker_cancel_token_is_cancelled(&tok));
    SUMMA_TEST_ASSERT(summa_worker_cancel_token_is_stale(&tok, g1));

    summa_worker_cancel_token_reset(&tok);
    uint64_t g2 = summa_worker_cancel_token_generation(&tok);
    SUMMA_TEST_ASSERT(!summa_worker_cancel_token_is_cancelled(&tok));
    SUMMA_TEST_ASSERT(g2 > g1);
    SUMMA_TEST_ASSERT(summa_worker_cancel_token_is_stale(&tok, g1));
    SUMMA_TEST_ASSERT(!summa_worker_cancel_token_is_stale(&tok, g2));

    uint64_t g3 = summa_worker_cancel_token_bump(&tok);
    SUMMA_TEST_ASSERT(g3 > g2);
    SUMMA_TEST_ASSERT(!summa_worker_cancel_token_is_cancelled(&tok));
    SUMMA_TEST_ASSERT(summa_worker_cancel_token_is_stale(&tok, g2));
    SUMMA_TEST_ASSERT(!summa_worker_cancel_token_is_stale(&tok, g3));

    SummaWorkerPoolConfig cfg = summa_worker_pool_config_default();
    cfg.thread_count          = 2u;
    SCOPED_POOL(pool, &cfg) {
        atomic_int completed = 0;
        atomic_int skipped   = 0;
        CancelJob  stale_j   = {.tok = &tok, .gen = g1, .completed = &completed, .skipped = &skipped};
        CancelJob  fresh_j   = {.tok = &tok, .gen = g3, .completed = &completed, .skipped = &skipped};

        SCOPED_FENCE(fence) {
            SUMMA_TEST_ASSERT(summa_worker_pool_submit(pool, cancel_token_fn, &stale_j, fence, SUMMA_WP_PRIO_NORMAL));
            SUMMA_TEST_ASSERT(summa_worker_pool_submit(pool, cancel_token_fn, &fresh_j, fence, SUMMA_WP_PRIO_NORMAL));
            summa_worker_fence_wait(fence);
        }
        SUMMA_TEST_ASSERT_EQ_INT(1, atomic_load(&skipped));
        SUMMA_TEST_ASSERT_EQ_INT(1, atomic_load(&completed));
    }
}

typedef struct {
    SummaWorkerPool* pool;
    atomic_int*      child_sum;
} NestedParentJob;

static void nested_parent_fn(void* userdata, uint32_t worker_id, void* worker_tls) {
    (void)worker_id;
    (void)worker_tls;
    NestedParentJob* p = userdata;
    /* Running on a 1-thread pool: waiting on child fence without work-stealing would deadlock. */
    SCOPED_POOL_FENCE(child_fence, p->pool) {
        CountJob children[8];
        for (int i = 0; i < 8; ++i) {
            children[i] = (CountJob){.counter = p->child_sum, .delta = i + 1};
            summa_worker_pool_submit(p->pool, count_job_fn, &children[i], child_fence, SUMMA_WP_PRIO_HIGH);
        }
        summa_worker_fence_wait(child_fence);
    }
}

void test_worker_pool_fence_work_stealing(void) {
    /* 1. Single-threaded pool nested fence wait proves work-stealing avoids deadlock. */
    SummaWorkerPoolConfig cfg = summa_worker_pool_config_default();
    cfg.thread_count          = 1u;
    SCOPED_POOL(pool, &cfg) {
        atomic_int      child_sum = 0;
        NestedParentJob pj        = {.pool = pool, .child_sum = &child_sum};
        SCOPED_FENCE(top_fence) {
            SUMMA_TEST_ASSERT(summa_worker_pool_submit(pool, nested_parent_fn, &pj, top_fence, SUMMA_WP_PRIO_NORMAL));
            /* Caller waits normally so the single pool worker owns nested_parent_fn and must steal all 8 children. */
            summa_worker_fence_wait(top_fence);
        }
        SUMMA_TEST_ASSERT_EQ_INT(36, atomic_load(&child_sum));
        SummaWorkerPoolStats st = summa_worker_pool_stats(pool);
        SUMMA_TEST_ASSERT(st.stolen >= 8ULL);
    }

    /* 2. External caller thread steals queued tasks while waiting on pool-bound fence. */
    summa_wp_mutex_t gate_mu;
    summa_wp_cond_t  gate_cv;
    summa_wp_mu_init(&gate_mu);
    summa_wp_cv_init(&gate_cv);
    bool       release = false;
    atomic_int ran     = 0;

    SCOPED_POOL(pool2, &cfg) {
        GateJob gj = {.mu = &gate_mu, .cv = &gate_cv, .release = &release, .ran = &ran};
        SUMMA_TEST_ASSERT(summa_worker_pool_submit(pool2, gated_job_fn, &gj, nullptr, SUMMA_WP_PRIO_HIGH));
        while (summa_worker_pool_stats(pool2).queue_depth > 0u) {
        }

        atomic_int total = 0;
        CountJob   jobs[16];
        SCOPED_POOL_FENCE(fence, pool2) {
            for (int i = 0; i < 16; ++i) {
                jobs[i] = (CountJob){.counter = &total, .delta = 1};
                SUMMA_TEST_ASSERT(
                    summa_worker_pool_submit(pool2, count_job_fn, &jobs[i], fence, SUMMA_WP_PRIO_NORMAL));
            }
            /* Single worker is blocked in gate, so caller MUST steal all 16 tasks! */
            summa_worker_fence_wait(fence);
            SUMMA_TEST_ASSERT_EQ_INT(16, atomic_load(&total));
        }
        SUMMA_TEST_ASSERT(summa_worker_pool_stats(pool2).stolen >= 16ULL);

        summa_wp_mu_lock(&gate_mu);
        release = true;
        summa_wp_cv_broadcast(&gate_cv);
        summa_wp_mu_unlock(&gate_mu);
        summa_worker_pool_drain(pool2);
    }

    summa_wp_cv_destroy(&gate_cv);
    summa_wp_mu_destroy(&gate_mu);
}

typedef struct {
    summa_wp_mutex_t* mu;
    summa_wp_cond_t*  cv;
    atomic_bool*      entered;
    bool*             release;
} EnteredGateJob;

static void entered_gate_fn(void* userdata, uint32_t worker_id, void* worker_tls) {
    (void)worker_id;
    (void)worker_tls;
    EnteredGateJob* g = userdata;
    summa_wp_mu_lock(g->mu);
    atomic_store(g->entered, true);
    while (!*g->release)
        summa_wp_cv_wait(g->cv, g->mu);
    summa_wp_mu_unlock(g->mu);
}

void test_worker_pool_try_steal_prio(void) {
    summa_wp_mutex_t gate_mu;
    summa_wp_cond_t  gate_cv;
    summa_wp_mu_init(&gate_mu);
    summa_wp_cv_init(&gate_cv);

    atomic_bool           entered = false;
    bool                  release = false;
    SummaWorkerPoolConfig cfg     = summa_worker_pool_config_default();
    cfg.thread_count              = 1u;

    SCOPED_POOL(pool, &cfg) {
        EnteredGateJob gate = {.mu = &gate_mu, .cv = &gate_cv, .entered = &entered, .release = &release};
        SUMMA_TEST_ASSERT(summa_worker_pool_submit(pool, entered_gate_fn, &gate, nullptr, SUMMA_WP_PRIO_LOW));
        while (!atomic_load(&entered)) {
        }

        atomic_int low_sum  = 0;
        atomic_int high_sum = 0;
        CountJob   low_jobs[4];
        CountJob   high_jobs[4];
        for (int i = 0; i < 4; ++i) {
            low_jobs[i]  = (CountJob){.counter = &low_sum, .delta = 1};
            high_jobs[i] = (CountJob){.counter = &high_sum, .delta = 1};
            SUMMA_TEST_ASSERT(summa_worker_pool_submit(pool, count_job_fn, &low_jobs[i], nullptr, SUMMA_WP_PRIO_LOW));
            SUMMA_TEST_ASSERT(
                summa_worker_pool_submit(pool, count_job_fn, &high_jobs[i], nullptr, SUMMA_WP_PRIO_HIGH));
        }

        int stolen_high = 0;
        while (summa_worker_pool_try_steal_prio(pool, SUMMA_WP_PRIO_HIGH))
            stolen_high++;
        SUMMA_TEST_ASSERT_EQ_INT(4, stolen_high);
        SUMMA_TEST_ASSERT_EQ_INT(4, atomic_load(&high_sum));
        SUMMA_TEST_ASSERT_EQ_INT(0, atomic_load(&low_sum));

        int stolen_low = 0;
        while (summa_worker_pool_try_steal_prio(pool, SUMMA_WP_PRIO_LOW))
            stolen_low++;
        SUMMA_TEST_ASSERT_EQ_INT(4, stolen_low);
        SUMMA_TEST_ASSERT_EQ_INT(4, atomic_load(&low_sum));

        summa_wp_mu_lock(&gate_mu);
        release = true;
        summa_wp_cv_broadcast(&gate_cv);
        summa_wp_mu_unlock(&gate_mu);
        summa_worker_pool_drain(pool);
    }

    summa_wp_cv_destroy(&gate_cv);
    summa_wp_mu_destroy(&gate_mu);
}

int main(int argc, char** argv) {
    summa_test_begin("worker_pool", argc, argv);
    SUMMA_TEST_RUN(test_worker_pool_parallel_and_fence);
    SUMMA_TEST_RUN(test_worker_pool_futures_and_tls_hooks);
    SUMMA_TEST_RUN(test_worker_pool_backpressure_try_fail_and_drop_oldest);
    SUMMA_TEST_RUN(test_worker_pool_priority_and_cancel_shutdown);
    SUMMA_TEST_RUN(test_worker_pool_strand_fifo_and_futures);
    SUMMA_TEST_RUN(test_worker_pool_cancel_token);
    SUMMA_TEST_RUN(test_worker_pool_fence_work_stealing);
    SUMMA_TEST_RUN(test_worker_pool_try_steal_prio);
    return summa_test_end();
}
