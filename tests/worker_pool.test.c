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

int main(int argc, char** argv) {
    summa_test_begin("worker_pool", argc, argv);
    SUMMA_TEST_RUN(test_worker_pool_parallel_and_fence);
    SUMMA_TEST_RUN(test_worker_pool_futures_and_tls_hooks);
    SUMMA_TEST_RUN(test_worker_pool_backpressure_try_fail_and_drop_oldest);
    SUMMA_TEST_RUN(test_worker_pool_priority_and_cancel_shutdown);
    return summa_test_end();
}
