#ifndef SUMMA_WORKER_POOL_H
#define SUMMA_WORKER_POOL_H

/*
 * summa/worker_pool/worker_pool.h — general-purpose C23 threaded worker pool.
 * Zero external dependencies. C23.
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

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if __has_include(<threads.h>)
#include <threads.h>
#define SUMMA_WP_C11_THREADS 1
typedef mtx_t  summa_wp_mutex_t;
typedef cnd_t  summa_wp_cond_t;
typedef thrd_t summa_wp_thread_t;
#define SUMMA_WP_THREAD_RET int
#define SUMMA_WP_THREAD_EXIT 0
#else
#include <pthread.h>
#define SUMMA_WP_C11_THREADS 0
typedef pthread_mutex_t summa_wp_mutex_t;
typedef pthread_cond_t  summa_wp_cond_t;
typedef pthread_t       summa_wp_thread_t;
#define SUMMA_WP_THREAD_RET void*
#define SUMMA_WP_THREAD_EXIT nullptr
#endif

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_WP_BLOCK = 0,
    SUMMA_WP_TRY_FAIL,
    SUMMA_WP_DROP_OLDEST,
} SummaWorkerBackpressure;

typedef enum {
    SUMMA_WP_PRIO_HIGH = 0,
    SUMMA_WP_PRIO_NORMAL,
    SUMMA_WP_PRIO_LOW,
    SUMMA_WP_PRIO_COUNT,
} SummaWorkerPriority;

typedef void (*SummaWorkerFn)(void* userdata, uint32_t worker_id, void* worker_tls);
typedef void* (*SummaWorkerFutureFn)(void* userdata, uint32_t worker_id, void* worker_tls);
typedef void* (*SummaWorkerInitFn)(uint32_t worker_id, void* hook_ctx);
typedef void (*SummaWorkerCleanupFn)(uint32_t worker_id, void* worker_tls, void* hook_ctx);

typedef struct SummaWorkerPoolConfig {
    uint32_t                thread_count;
    size_t                  queue_capacity; /* 0 = unbounded */
    SummaWorkerBackpressure backpressure;
    SummaWorkerInitFn       on_worker_start;
    SummaWorkerCleanupFn    on_worker_stop;
    void*                   hook_ctx;
} SummaWorkerPoolConfig;

/* Worker ID passed to tasks stolen and executed by a non-worker caller thread. */
#define SUMMA_WP_CALLER_WORKER_ID UINT32_MAX

typedef struct SummaWorkerPool   SummaWorkerPool;
typedef struct SummaWorkerFuture SummaWorkerFuture;
typedef struct SummaWorkerStrand SummaWorkerStrand;

typedef struct SummaWorkerCancelToken {
    atomic_uint_fast64_t generation;
    atomic_bool          cancelled;
} SummaWorkerCancelToken;

typedef struct SummaWorkerFence {
    summa_wp_mutex_t mu;
    summa_wp_cond_t  cv;
    size_t           pending;
    SummaWorkerPool* pool;
} SummaWorkerFence;

typedef struct SummaWorkerPoolStats {
    uint32_t thread_count;
    size_t   queue_depth;
    size_t   queue_capacity;
    uint64_t submitted;
    uint64_t completed;
    uint64_t rejected;
    uint64_t dropped;
    uint64_t busy_us;
    uint64_t stolen;
} SummaWorkerPoolStats;

/* ── API ──────────────────────────────────────────────────────────────────── */

SummaWorkerPoolConfig summa_worker_pool_config_default(void);
SummaWorkerPool*      summa_worker_pool_create(const SummaWorkerPoolConfig* cfg);
void                  summa_worker_pool_shutdown(SummaWorkerPool* pool, bool cancel_pending);
void                  summa_worker_pool_destroy(SummaWorkerPool* pool);

bool summa_worker_pool_submit(
    SummaWorkerPool* pool, SummaWorkerFn fn, void* userdata, SummaWorkerFence* fence, SummaWorkerPriority prio);

SummaWorkerFuture* summa_worker_pool_submit_future(SummaWorkerPool*    pool,
                                                   SummaWorkerFutureFn fn,
                                                   void*               userdata,
                                                   SummaWorkerPriority prio);
SummaWorkerFuture* summa_worker_pool_submit_future_fenced(
    SummaWorkerPool* pool, SummaWorkerFutureFn fn, void* userdata, SummaWorkerFence* fence, SummaWorkerPriority prio);

bool  summa_worker_future_ready(const SummaWorkerFuture* fut);
void* summa_worker_future_get(SummaWorkerFuture* fut);
bool  summa_worker_future_cancel(SummaWorkerFuture* fut);
void  summa_worker_future_destroy(SummaWorkerFuture* fut);

void summa_worker_fence_init(SummaWorkerFence* fence);
void summa_worker_fence_init_pool(SummaWorkerFence* fence, SummaWorkerPool* pool);
void summa_worker_fence_wait(SummaWorkerFence* fence);
void summa_worker_fence_wait_steal(SummaWorkerFence* fence, SummaWorkerPool* pool);
void summa_worker_fence_destroy(SummaWorkerFence* fence);

bool summa_worker_pool_try_steal_one(SummaWorkerPool* pool);
bool summa_worker_pool_try_steal_prio(SummaWorkerPool* pool, SummaWorkerPriority max_prio);

SummaWorkerStrand* summa_worker_strand_create(SummaWorkerPool* pool);
bool               summa_worker_strand_submit(
    SummaWorkerStrand* strand, SummaWorkerFn fn, void* userdata, SummaWorkerFence* fence, SummaWorkerPriority prio);
SummaWorkerFuture* summa_worker_strand_submit_future(SummaWorkerStrand*  strand,
                                                     SummaWorkerFutureFn fn,
                                                     void*               userdata,
                                                     SummaWorkerPriority prio);
SummaWorkerFuture* summa_worker_strand_submit_future_fenced(SummaWorkerStrand*  strand,
                                                            SummaWorkerFutureFn fn,
                                                            void*               userdata,
                                                            SummaWorkerFence*   fence,
                                                            SummaWorkerPriority prio);
size_t             summa_worker_strand_pending(SummaWorkerStrand* strand);
void               summa_worker_strand_drain(SummaWorkerStrand* strand);
void               summa_worker_strand_destroy(SummaWorkerStrand* strand);

void     summa_worker_cancel_token_init(SummaWorkerCancelToken* tok);
void     summa_worker_cancel_token_cancel(SummaWorkerCancelToken* tok);
void     summa_worker_cancel_token_reset(SummaWorkerCancelToken* tok);
uint64_t summa_worker_cancel_token_bump(SummaWorkerCancelToken* tok);
bool     summa_worker_cancel_token_is_cancelled(const SummaWorkerCancelToken* tok);
uint64_t summa_worker_cancel_token_generation(const SummaWorkerCancelToken* tok);
bool     summa_worker_cancel_token_is_stale(const SummaWorkerCancelToken* tok, uint64_t expected_gen);

void                 summa_worker_pool_drain(SummaWorkerPool* pool);
SummaWorkerPoolStats summa_worker_pool_stats(SummaWorkerPool* pool);

#endif /* SUMMA_WORKER_POOL_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_WORKER_POOL_IMPLEMENTATION
#ifndef SUMMA_WORKER_POOL_IMPLEMENTATION_ONCE
#define SUMMA_WORKER_POOL_IMPLEMENTATION_ONCE

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

inline static void summa_wp_mu_init(summa_wp_mutex_t* mu) {
#if SUMMA_WP_C11_THREADS
    mtx_init(mu, mtx_plain);
#else
    pthread_mutex_init(mu, nullptr);
#endif
}

inline static void summa_wp_mu_destroy(summa_wp_mutex_t* mu) {
#if SUMMA_WP_C11_THREADS
    mtx_destroy(mu);
#else
    pthread_mutex_destroy(mu);
#endif
}

inline static void summa_wp_mu_lock(summa_wp_mutex_t* mu) {
#if SUMMA_WP_C11_THREADS
    mtx_lock(mu);
#else
    pthread_mutex_lock(mu);
#endif
}

inline static void summa_wp_mu_unlock(summa_wp_mutex_t* mu) {
#if SUMMA_WP_C11_THREADS
    mtx_unlock(mu);
#else
    pthread_mutex_unlock(mu);
#endif
}

inline static void summa_wp_cv_init(summa_wp_cond_t* cv) {
#if SUMMA_WP_C11_THREADS
    cnd_init(cv);
#else
    pthread_cond_init(cv, nullptr);
#endif
}

inline static void summa_wp_cv_destroy(summa_wp_cond_t* cv) {
#if SUMMA_WP_C11_THREADS
    cnd_destroy(cv);
#else
    pthread_cond_destroy(cv);
#endif
}

inline static void summa_wp_cv_wait(summa_wp_cond_t* cv, summa_wp_mutex_t* mu) {
#if SUMMA_WP_C11_THREADS
    cnd_wait(cv, mu);
#else
    pthread_cond_wait(cv, mu);
#endif
}

inline static void summa_wp_cv_signal(summa_wp_cond_t* cv) {
#if SUMMA_WP_C11_THREADS
    cnd_signal(cv);
#else
    pthread_cond_signal(cv);
#endif
}

inline static void summa_wp_cv_broadcast(summa_wp_cond_t* cv) {
#if SUMMA_WP_C11_THREADS
    cnd_broadcast(cv);
#else
    pthread_cond_broadcast(cv);
#endif
}

inline static void summa_wp_cv_timedwait_ms(summa_wp_cond_t* cv, summa_wp_mutex_t* mu, uint32_t ms) {
    struct timespec ts = {0};
    timespec_get(&ts, TIME_UTC);
    ts.tv_sec += (time_t)(ms / 1000u);
    ts.tv_nsec += (long)(ms % 1000u) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec += 1;
        ts.tv_nsec -= 1000000000L;
    }
#if SUMMA_WP_C11_THREADS
    cnd_timedwait(cv, mu, &ts);
#else
    pthread_cond_timedwait(cv, mu, &ts);
#endif
}

static _Thread_local SummaWorkerPool* SUMMA_WP_TLS_POOL = nullptr;
static _Thread_local uint32_t         SUMMA_WP_TLS_WID  = SUMMA_WP_CALLER_WORKER_ID;
static _Thread_local void*            SUMMA_WP_TLS_DATA = nullptr;

static uint64_t summa_wp_now_us(void) {
    struct timespec ts = {0};
    timespec_get(&ts, TIME_UTC);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000L);
}

struct SummaWorkerFuture {
    atomic_size_t       refs;
    summa_wp_mutex_t    mu;
    summa_wp_cond_t     cv;
    bool                done;
    bool                cancelled;
    bool                started;
    SummaWorkerFutureFn fn;
    void*               userdata;
    void*               result;
};

static SummaWorkerFuture* summa_wp_future_retain(SummaWorkerFuture* f) {
    if (f)
        atomic_fetch_add_explicit(&f->refs, 1u, memory_order_relaxed);
    return f;
}

static void summa_wp_future_release(SummaWorkerFuture* f) {
    if (!f)
        return;
    if (atomic_fetch_sub_explicit(&f->refs, 1u, memory_order_acq_rel) == 1u) {
        summa_wp_cv_destroy(&f->cv);
        summa_wp_mu_destroy(&f->mu);
        free(f);
    }
}

typedef void (*SummaWpAbortFn)(void* userdata);

typedef struct SummaWpTask {
    SummaWorkerFn      fn;
    void*              userdata;
    SummaWorkerFence*  fence;
    SummaWorkerFuture* future;
    SummaWpAbortFn     abort_fn;
} SummaWpTask;

typedef struct SummaWpQueue {
    SummaWpTask* items;
    size_t       head;
    size_t       tail;
    size_t       count;
    size_t       cap;
} SummaWpQueue;

typedef struct SummaWpWorkerArg {
    SummaWorkerPool* pool;
    uint32_t         worker_id;
} SummaWpWorkerArg;

struct SummaWorkerPool {
    SummaWorkerPoolConfig cfg;
    summa_wp_mutex_t      mu;
    summa_wp_cond_t       work_cv;
    summa_wp_cond_t       space_cv;
    summa_wp_cond_t       drain_cv;

    SummaWpQueue queues[SUMMA_WP_PRIO_COUNT];
    size_t       total_queued;
    uint32_t     active_workers;
    bool         accepting;
    bool         shutdown_started;
    bool         cancel_pending;
    bool         joined;

    uint64_t submitted;
    uint64_t completed;
    uint64_t rejected;
    uint64_t dropped;
    uint64_t busy_us;
    uint64_t stolen;

    summa_wp_thread_t* threads;
    SummaWpWorkerArg*  worker_args;
};

static void summa_wp_fence_inc(SummaWorkerFence* fence) {
    if (!fence)
        return;
    summa_wp_mu_lock(&fence->mu);
    fence->pending++;
    summa_wp_mu_unlock(&fence->mu);
}

static void summa_wp_fence_dec(SummaWorkerFence* fence) {
    if (!fence)
        return;
    summa_wp_mu_lock(&fence->mu);
    if (fence->pending > 0u)
        fence->pending--;
    if (fence->pending == 0u)
        summa_wp_cv_broadcast(&fence->cv);
    summa_wp_mu_unlock(&fence->mu);
}

static void summa_wp_task_abort(SummaWpTask* task) {
    if (task->abort_fn) {
        task->abort_fn(task->userdata);
        return;
    }
    if (task->future) {
        summa_wp_mu_lock(&task->future->mu);
        task->future->cancelled = true;
        task->future->done      = true;
        summa_wp_cv_broadcast(&task->future->cv);
        summa_wp_mu_unlock(&task->future->mu);
        summa_wp_future_release(task->future);
    }
    if (task->fence)
        summa_wp_fence_dec(task->fence);
}

static bool summa_wp_queue_push(SummaWpQueue* q, const SummaWpTask* task, bool allow_grow) {
    if (q->count == q->cap) {
        if (!allow_grow && q->cap > 0u)
            return false;
        size_t       nc    = q->cap ? (q->cap * 2u) : 64u;
        SummaWpTask* grown = malloc(nc * sizeof(SummaWpTask));
        if (!grown)
            return false;
        for (size_t i = 0u; i < q->count; ++i)
            grown[i] = q->items[(q->head + i) % q->cap];
        free(q->items);
        q->items = grown;
        q->head  = 0u;
        q->tail  = q->count;
        q->cap   = nc;
    }
    q->items[q->tail] = *task;
    q->tail           = (q->tail + 1u) % q->cap;
    q->count++;
    return true;
}

static bool summa_wp_queue_pop(SummaWpQueue* q, SummaWpTask* out) {
    if (q->count == 0u)
        return false;
    *out    = q->items[q->head];
    q->head = (q->head + 1u) % q->cap;
    q->count--;
    return true;
}

static bool summa_wp_pop_up_to_locked(SummaWorkerPool* pool, SummaWorkerPriority max_prio, SummaWpTask* out) {
    int limit = (int)max_prio;
    if (limit < 0)
        limit = 0;
    if (limit >= (int)SUMMA_WP_PRIO_COUNT)
        limit = (int)SUMMA_WP_PRIO_COUNT - 1;
    for (int p = 0; p <= limit; ++p) {
        if (summa_wp_queue_pop(&pool->queues[p], out)) {
            pool->total_queued--;
            return true;
        }
    }
    return false;
}

static bool summa_wp_pop_highest_locked(SummaWorkerPool* pool, SummaWpTask* out) {
    return summa_wp_pop_up_to_locked(pool, SUMMA_WP_PRIO_LOW, out);
}

static bool summa_wp_pop_oldest_for_drop_locked(SummaWorkerPool* pool, SummaWpTask* out) {
    for (int p = (int)SUMMA_WP_PRIO_COUNT - 1; p >= 0; --p) {
        if (summa_wp_queue_pop(&pool->queues[p], out)) {
            pool->total_queued--;
            return true;
        }
    }
    return false;
}

static void
summa_wp_execute_task(SummaWorkerPool* pool, const SummaWpTask* task, uint32_t wid, void* worker_tls, bool is_stolen) {
    uint64_t t0      = summa_wp_now_us();
    void*    fut_res = nullptr;
    bool     ran_fut = false;
    if (task->future) {
        SummaWorkerFuture* f      = task->future;
        bool               do_run = false;
        summa_wp_mu_lock(&f->mu);
        if (!f->cancelled) {
            f->started = true;
            do_run     = true;
        }
        summa_wp_mu_unlock(&f->mu);
        if (do_run) {
            fut_res = f->fn(f->userdata, wid, worker_tls);
            ran_fut = true;
        }
    } else if (task->fn) {
        task->fn(task->userdata, wid, worker_tls);
    }
    uint64_t dt = summa_wp_now_us() - t0;

    /* Update completed stats before signaling fence/future waiters so stats() immediately observes completion. */
    summa_wp_mu_lock(&pool->mu);
    pool->completed++;
    pool->busy_us += dt;
    if (is_stolen)
        pool->stolen++;
    summa_wp_mu_unlock(&pool->mu);

    if (task->future) {
        SummaWorkerFuture* f = task->future;
        if (ran_fut) {
            summa_wp_mu_lock(&f->mu);
            f->result = fut_res;
            f->done   = true;
            summa_wp_cv_broadcast(&f->cv);
            summa_wp_mu_unlock(&f->mu);
        }
        summa_wp_future_release(f);
    }
    if (task->fence)
        summa_wp_fence_dec(task->fence);
}

static SUMMA_WP_THREAD_RET summa_wp_worker_main(void* raw) {
    SummaWpWorkerArg* arg  = raw;
    SummaWorkerPool*  pool = arg->pool;
    uint32_t          wid  = arg->worker_id;
    void* worker_tls       = pool->cfg.on_worker_start ? pool->cfg.on_worker_start(wid, pool->cfg.hook_ctx) : nullptr;

    SUMMA_WP_TLS_POOL = pool;
    SUMMA_WP_TLS_WID  = wid;
    SUMMA_WP_TLS_DATA = worker_tls;

    for (;;) {
        SummaWpTask task = {0};
        summa_wp_mu_lock(&pool->mu);
        while (pool->accepting && pool->total_queued == 0u)
            summa_wp_cv_wait(&pool->work_cv, &pool->mu);

        if (!pool->accepting && (pool->cancel_pending || pool->total_queued == 0u)) {
            while (pool->cancel_pending && summa_wp_pop_oldest_for_drop_locked(pool, &task)) {
                pool->dropped++;
                summa_wp_mu_unlock(&pool->mu);
                summa_wp_task_abort(&task);
                summa_wp_mu_lock(&pool->mu);
            }
            if (pool->total_queued == 0u) {
                summa_wp_cv_broadcast(&pool->drain_cv);
                summa_wp_mu_unlock(&pool->mu);
                break;
            }
        }

        if (!summa_wp_pop_highest_locked(pool, &task)) {
            summa_wp_mu_unlock(&pool->mu);
            continue;
        }

        pool->active_workers++;
        summa_wp_cv_signal(&pool->space_cv);
        summa_wp_mu_unlock(&pool->mu);

        summa_wp_execute_task(pool, &task, wid, worker_tls, false);

        summa_wp_mu_lock(&pool->mu);
        pool->active_workers--;
        if (pool->total_queued == 0u && pool->active_workers == 0u)
            summa_wp_cv_broadcast(&pool->drain_cv);
        summa_wp_mu_unlock(&pool->mu);
    }

    SUMMA_WP_TLS_POOL = nullptr;
    SUMMA_WP_TLS_WID  = SUMMA_WP_CALLER_WORKER_ID;
    SUMMA_WP_TLS_DATA = nullptr;

    if (pool->cfg.on_worker_stop)
        pool->cfg.on_worker_stop(wid, worker_tls, pool->cfg.hook_ctx);
    return SUMMA_WP_THREAD_EXIT;
}

SummaWorkerPoolConfig summa_worker_pool_config_default(void) {
    return (SummaWorkerPoolConfig){
        .thread_count    = 4u,
        .queue_capacity  = 0u,
        .backpressure    = SUMMA_WP_BLOCK,
        .on_worker_start = nullptr,
        .on_worker_stop  = nullptr,
        .hook_ctx        = nullptr,
    };
}

SummaWorkerPool* summa_worker_pool_create(const SummaWorkerPoolConfig* cfg) {
    SummaWorkerPoolConfig c = cfg ? *cfg : summa_worker_pool_config_default();
    if (c.thread_count == 0u)
        c.thread_count = 4u;

    SummaWorkerPool* pool = calloc(1u, sizeof(*pool));
    if (!pool)
        return nullptr;

    pool->cfg       = c;
    pool->accepting = true;
    summa_wp_mu_init(&pool->mu);
    summa_wp_cv_init(&pool->work_cv);
    summa_wp_cv_init(&pool->space_cv);
    summa_wp_cv_init(&pool->drain_cv);

    pool->threads     = calloc(c.thread_count, sizeof(*pool->threads));
    pool->worker_args = calloc(c.thread_count, sizeof(*pool->worker_args));
    if (!pool->threads || !pool->worker_args) {
        free(pool->threads);
        free(pool->worker_args);
        summa_wp_cv_destroy(&pool->drain_cv);
        summa_wp_cv_destroy(&pool->space_cv);
        summa_wp_cv_destroy(&pool->work_cv);
        summa_wp_mu_destroy(&pool->mu);
        free(pool);
        return nullptr;
    }

    uint32_t spawned = 0u;
    for (uint32_t i = 0u; i < c.thread_count; ++i) {
        pool->worker_args[i].pool      = pool;
        pool->worker_args[i].worker_id = i;
#if SUMMA_WP_C11_THREADS
        if (thrd_create(&pool->threads[i], summa_wp_worker_main, &pool->worker_args[i]) != thrd_success)
            break;
#else
        if (pthread_create(&pool->threads[i], nullptr, summa_wp_worker_main, &pool->worker_args[i]) != 0)
            break;
#endif
        spawned++;
    }

    if (spawned < c.thread_count) {
        summa_wp_mu_lock(&pool->mu);
        pool->accepting      = false;
        pool->cancel_pending = true;
        summa_wp_cv_broadcast(&pool->work_cv);
        summa_wp_mu_unlock(&pool->mu);
        for (uint32_t i = 0u; i < spawned; ++i) {
#if SUMMA_WP_C11_THREADS
            thrd_join(pool->threads[i], nullptr);
#else
            pthread_join(pool->threads[i], nullptr);
#endif
        }
        free(pool->threads);
        free(pool->worker_args);
        summa_wp_cv_destroy(&pool->drain_cv);
        summa_wp_cv_destroy(&pool->space_cv);
        summa_wp_cv_destroy(&pool->work_cv);
        summa_wp_mu_destroy(&pool->mu);
        free(pool);
        return nullptr;
    }

    return pool;
}

static bool summa_wp_enqueue_task(SummaWorkerPool* pool, const SummaWpTask* task, SummaWorkerPriority prio) {
    if (!pool)
        return false;
    int p = (int)prio;
    if (p < 0 || p >= (int)SUMMA_WP_PRIO_COUNT)
        p = (int)SUMMA_WP_PRIO_NORMAL;

    summa_wp_mu_lock(&pool->mu);
    if (!pool->accepting) {
        pool->rejected++;
        summa_wp_mu_unlock(&pool->mu);
        return false;
    }

    if (pool->cfg.queue_capacity > 0u) {
        while (pool->total_queued >= pool->cfg.queue_capacity) {
            if (!pool->accepting) {
                pool->rejected++;
                summa_wp_mu_unlock(&pool->mu);
                return false;
            }
            if (pool->cfg.backpressure == SUMMA_WP_TRY_FAIL) {
                pool->rejected++;
                summa_wp_mu_unlock(&pool->mu);
                return false;
            }
            if (pool->cfg.backpressure == SUMMA_WP_DROP_OLDEST) {
                SummaWpTask dropped = {0};
                if (summa_wp_pop_oldest_for_drop_locked(pool, &dropped)) {
                    pool->dropped++;
                    summa_wp_mu_unlock(&pool->mu);
                    summa_wp_task_abort(&dropped);
                    summa_wp_mu_lock(&pool->mu);
                    if (!pool->accepting) {
                        pool->rejected++;
                        summa_wp_mu_unlock(&pool->mu);
                        return false;
                    }
                    continue;
                }
            }
            summa_wp_cv_wait(&pool->space_cv, &pool->mu);
        }
    }

    if (task->fence)
        summa_wp_fence_inc(task->fence);
    if (task->future)
        summa_wp_future_retain(task->future);

    bool ok = summa_wp_queue_push(&pool->queues[p], task, true);
    if (!ok) {
        pool->rejected++;
        summa_wp_mu_unlock(&pool->mu);
        if (task->future)
            summa_wp_future_release(task->future);
        if (task->fence)
            summa_wp_fence_dec(task->fence);
        return false;
    }

    pool->total_queued++;
    pool->submitted++;
    summa_wp_cv_signal(&pool->work_cv);
    summa_wp_mu_unlock(&pool->mu);
    return true;
}

bool summa_worker_pool_submit(
    SummaWorkerPool* pool, SummaWorkerFn fn, void* userdata, SummaWorkerFence* fence, SummaWorkerPriority prio) {
    if (!pool || !fn)
        return false;
    SummaWpTask t = {
        .fn       = fn,
        .userdata = userdata,
        .fence    = fence,
        .future   = nullptr,
    };
    return summa_wp_enqueue_task(pool, &t, prio);
}

SummaWorkerFuture* summa_worker_pool_submit_future_fenced(
    SummaWorkerPool* pool, SummaWorkerFutureFn fn, void* userdata, SummaWorkerFence* fence, SummaWorkerPriority prio) {
    if (!pool || !fn)
        return nullptr;
    SummaWorkerFuture* f = calloc(1u, sizeof(*f));
    if (!f)
        return nullptr;
    atomic_init(&f->refs, 1u);
    summa_wp_mu_init(&f->mu);
    summa_wp_cv_init(&f->cv);
    f->fn       = fn;
    f->userdata = userdata;

    SummaWpTask t = {
        .fn       = nullptr,
        .userdata = nullptr,
        .fence    = fence,
        .future   = f,
        .abort_fn = nullptr,
    };
    if (!summa_wp_enqueue_task(pool, &t, prio)) {
        summa_wp_future_release(f);
        return nullptr;
    }
    return f;
}

SummaWorkerFuture* summa_worker_pool_submit_future(SummaWorkerPool*    pool,
                                                   SummaWorkerFutureFn fn,
                                                   void*               userdata,
                                                   SummaWorkerPriority prio) {
    return summa_worker_pool_submit_future_fenced(pool, fn, userdata, nullptr, prio);
}

bool summa_worker_future_ready(const SummaWorkerFuture* fut) {
    if (!fut)
        return true;
    SummaWorkerFuture* mf = (SummaWorkerFuture*)(void*)fut;
    summa_wp_mu_lock(&mf->mu);
    bool r = mf->done;
    summa_wp_mu_unlock(&mf->mu);
    return r;
}

void* summa_worker_future_get(SummaWorkerFuture* fut) {
    if (!fut)
        return nullptr;
    summa_wp_mu_lock(&fut->mu);
    while (!fut->done)
        summa_wp_cv_wait(&fut->cv, &fut->mu);
    void* res = fut->cancelled ? nullptr : fut->result;
    summa_wp_mu_unlock(&fut->mu);
    return res;
}

bool summa_worker_future_cancel(SummaWorkerFuture* fut) {
    if (!fut)
        return false;
    summa_wp_mu_lock(&fut->mu);
    bool cancelled_now = false;
    if (!fut->started && !fut->done) {
        fut->cancelled = true;
        fut->done      = true;
        cancelled_now  = true;
        summa_wp_cv_broadcast(&fut->cv);
    }
    summa_wp_mu_unlock(&fut->mu);
    return cancelled_now;
}

void summa_worker_future_destroy(SummaWorkerFuture* fut) {
    summa_wp_future_release(fut);
}

void summa_worker_fence_init(SummaWorkerFence* fence) {
    if (!fence)
        return;
    memset(fence, 0, sizeof(*fence));
    summa_wp_mu_init(&fence->mu);
    summa_wp_cv_init(&fence->cv);
}

void summa_worker_fence_init_pool(SummaWorkerFence* fence, SummaWorkerPool* pool) {
    if (!fence)
        return;
    summa_worker_fence_init(fence);
    fence->pool = pool;
}

bool summa_worker_pool_try_steal_prio(SummaWorkerPool* pool, SummaWorkerPriority max_prio) {
    if (!pool)
        return false;
    const bool is_same_pool_worker = (SUMMA_WP_TLS_POOL == pool);
    if (!is_same_pool_worker && pool->cfg.on_worker_start != nullptr)
        return false;

    SummaWpTask task = {0};
    summa_wp_mu_lock(&pool->mu);
    if (pool->cancel_pending && !pool->accepting) {
        summa_wp_mu_unlock(&pool->mu);
        return false;
    }
    if (!summa_wp_pop_up_to_locked(pool, max_prio, &task)) {
        summa_wp_mu_unlock(&pool->mu);
        return false;
    }
    pool->active_workers++;
    summa_wp_cv_signal(&pool->space_cv);
    summa_wp_mu_unlock(&pool->mu);

    uint32_t wid        = is_same_pool_worker ? SUMMA_WP_TLS_WID : SUMMA_WP_CALLER_WORKER_ID;
    void*    worker_tls = is_same_pool_worker ? SUMMA_WP_TLS_DATA : nullptr;
    summa_wp_execute_task(pool, &task, wid, worker_tls, true);

    summa_wp_mu_lock(&pool->mu);
    pool->active_workers--;
    if (pool->total_queued == 0u && pool->active_workers == 0u)
        summa_wp_cv_broadcast(&pool->drain_cv);
    summa_wp_mu_unlock(&pool->mu);
    return true;
}

bool summa_worker_pool_try_steal_one(SummaWorkerPool* pool) {
    return summa_worker_pool_try_steal_prio(pool, SUMMA_WP_PRIO_LOW);
}

void summa_worker_fence_wait_steal(SummaWorkerFence* fence, SummaWorkerPool* pool) {
    if (!fence)
        return;
    if (!pool) {
        summa_wp_mu_lock(&fence->mu);
        while (fence->pending > 0u)
            summa_wp_cv_wait(&fence->cv, &fence->mu);
        summa_wp_mu_unlock(&fence->mu);
        return;
    }

    const bool can_steal = (SUMMA_WP_TLS_POOL == pool) || (pool->cfg.on_worker_start == nullptr);
    for (;;) {
        summa_wp_mu_lock(&fence->mu);
        if (fence->pending == 0u) {
            summa_wp_mu_unlock(&fence->mu);
            return;
        }
        if (!can_steal) {
            summa_wp_cv_wait(&fence->cv, &fence->mu);
            summa_wp_mu_unlock(&fence->mu);
            continue;
        }
        summa_wp_mu_unlock(&fence->mu);

        if (summa_worker_pool_try_steal_one(pool))
            continue;

        summa_wp_mu_lock(&fence->mu);
        if (fence->pending > 0u)
            summa_wp_cv_timedwait_ms(&fence->cv, &fence->mu, 1u);
        summa_wp_mu_unlock(&fence->mu);
    }
}

void summa_worker_fence_wait(SummaWorkerFence* fence) {
    if (!fence)
        return;
    if (fence->pool) {
        summa_worker_fence_wait_steal(fence, fence->pool);
        return;
    }
    summa_wp_mu_lock(&fence->mu);
    while (fence->pending > 0u)
        summa_wp_cv_wait(&fence->cv, &fence->mu);
    summa_wp_mu_unlock(&fence->mu);
}

void summa_worker_fence_destroy(SummaWorkerFence* fence) {
    if (!fence)
        return;
    summa_wp_cv_destroy(&fence->cv);
    summa_wp_mu_destroy(&fence->mu);
}

/* ── SummaWorkerStrand (per-resource FIFO serialized queue) ───────────────── */

typedef struct SummaWpStrandItem {
    SummaWpTask         task;
    SummaWorkerPriority prio;
} SummaWpStrandItem;

struct SummaWorkerStrand {
    atomic_size_t      refs;
    SummaWorkerPool*   pool;
    summa_wp_mutex_t   mu;
    summa_wp_cond_t    drain_cv;
    SummaWpStrandItem* items;
    size_t             head;
    size_t             tail;
    size_t             count;
    size_t             cap;
    bool               scheduled;
    bool               accepting;
};

static SummaWorkerStrand* summa_wp_strand_retain(SummaWorkerStrand* s) {
    if (s)
        atomic_fetch_add_explicit(&s->refs, 1u, memory_order_relaxed);
    return s;
}

static void summa_wp_strand_release(SummaWorkerStrand* s) {
    if (!s)
        return;
    if (atomic_fetch_sub_explicit(&s->refs, 1u, memory_order_acq_rel) == 1u) {
        free(s->items);
        summa_wp_cv_destroy(&s->drain_cv);
        summa_wp_mu_destroy(&s->mu);
        free(s);
    }
}

static bool summa_wp_strand_q_push(SummaWorkerStrand* s, const SummaWpStrandItem* item) {
    if (s->count == s->cap) {
        size_t             nc    = s->cap ? (s->cap * 2u) : 16u;
        SummaWpStrandItem* grown = malloc(nc * sizeof(*grown));
        if (!grown)
            return false;
        for (size_t i = 0u; i < s->count; ++i)
            grown[i] = s->items[(s->head + i) % s->cap];
        free(s->items);
        s->items = grown;
        s->head  = 0u;
        s->tail  = s->count;
        s->cap   = nc;
    }
    s->items[s->tail] = *item;
    s->tail           = (s->tail + 1u) % s->cap;
    s->count++;
    return true;
}

static bool summa_wp_strand_q_pop(SummaWorkerStrand* s, SummaWpStrandItem* out) {
    if (s->count == 0u)
        return false;
    *out    = s->items[s->head];
    s->head = (s->head + 1u) % s->cap;
    s->count--;
    return true;
}

static void summa_wp_strand_abort_all_and_release(SummaWorkerStrand* s) {
    for (;;) {
        SummaWpStrandItem item = {0};
        summa_wp_mu_lock(&s->mu);
        bool has = summa_wp_strand_q_pop(s, &item);
        if (!has) {
            s->scheduled = false;
            summa_wp_cv_broadcast(&s->drain_cv);
            summa_wp_mu_unlock(&s->mu);
            break;
        }
        summa_wp_mu_unlock(&s->mu);
        summa_wp_task_abort(&item.task);
    }
    summa_wp_strand_release(s);
}

static void summa_wp_strand_trampoline_abort(void* userdata) {
    SummaWorkerStrand* s = userdata;
    if (s)
        summa_wp_strand_abort_all_and_release(s);
}

static void summa_wp_strand_run_item(const SummaWpTask* task, uint32_t worker_id, void* worker_tls) {
    void* fut_res = nullptr;
    bool  ran_fut = false;
    if (task->future) {
        SummaWorkerFuture* f      = task->future;
        bool               do_run = false;
        summa_wp_mu_lock(&f->mu);
        if (!f->cancelled) {
            f->started = true;
            do_run     = true;
        }
        summa_wp_mu_unlock(&f->mu);
        if (do_run) {
            fut_res = f->fn(f->userdata, worker_id, worker_tls);
            ran_fut = true;
        }
    } else if (task->fn) {
        task->fn(task->userdata, worker_id, worker_tls);
    }

    if (task->future) {
        SummaWorkerFuture* f = task->future;
        if (ran_fut) {
            summa_wp_mu_lock(&f->mu);
            f->result = fut_res;
            f->done   = true;
            summa_wp_cv_broadcast(&f->cv);
            summa_wp_mu_unlock(&f->mu);
        }
        summa_wp_future_release(f);
    }
    if (task->fence)
        summa_wp_fence_dec(task->fence);
}

static void summa_wp_strand_trampoline(void* userdata, uint32_t worker_id, void* worker_tls) {
    SummaWorkerStrand* s             = userdata;
    bool               ran_first_via = false;
    for (;;) {
        SummaWpStrandItem item = {0};
        summa_wp_mu_lock(&s->mu);
        if (!summa_wp_strand_q_pop(s, &item)) {
            s->scheduled = false;
            summa_wp_cv_broadcast(&s->drain_cv);
            summa_wp_mu_unlock(&s->mu);
            summa_wp_strand_release(s);
            return;
        }
        summa_wp_mu_unlock(&s->mu);

        summa_wp_strand_run_item(&item.task, worker_id, worker_tls);
        if (ran_first_via) {
            summa_wp_mu_lock(&s->pool->mu);
            s->pool->completed++;
            summa_wp_mu_unlock(&s->pool->mu);
        }
        ran_first_via = true;

        summa_wp_mu_lock(&s->mu);
        if (s->count == 0u) {
            s->scheduled = false;
            summa_wp_cv_broadcast(&s->drain_cv);
            summa_wp_mu_unlock(&s->mu);
            summa_wp_strand_release(s);
            return;
        }
        SummaWorkerPriority next_prio = s->items[s->head].prio;
        summa_wp_mu_unlock(&s->mu);

        summa_wp_mu_lock(&s->pool->mu);
        bool cancelling = (!s->pool->accepting && s->pool->cancel_pending);
        summa_wp_mu_unlock(&s->pool->mu);
        if (cancelling) {
            summa_wp_strand_abort_all_and_release(s);
            return;
        }

        /* Transfer our active trampoline reference to a re-enqueued trampoline for fairness.
         * If re-enqueue fails (e.g. graceful shutdown or TRY_FAIL), continue draining in-place. */
        SummaWpTask next_tramp = {
            .fn       = summa_wp_strand_trampoline,
            .userdata = s,
            .fence    = nullptr,
            .future   = nullptr,
            .abort_fn = summa_wp_strand_trampoline_abort,
        };
        if (summa_wp_enqueue_task(s->pool, &next_tramp, next_prio))
            return;
    }
}

SummaWorkerStrand* summa_worker_strand_create(SummaWorkerPool* pool) {
    if (!pool)
        return nullptr;
    SummaWorkerStrand* s = calloc(1u, sizeof(*s));
    if (!s)
        return nullptr;
    atomic_init(&s->refs, 1u);
    s->pool      = pool;
    s->accepting = true;
    summa_wp_mu_init(&s->mu);
    summa_wp_cv_init(&s->drain_cv);
    return s;
}

static bool summa_wp_strand_enqueue(SummaWorkerStrand* s, const SummaWpTask* task, SummaWorkerPriority prio) {
    if (!s || !s->pool)
        return false;

    summa_wp_mu_lock(&s->mu);
    if (!s->accepting) {
        summa_wp_mu_unlock(&s->mu);
        return false;
    }
    SummaWpStrandItem item = {.task = *task, .prio = prio};
    if (!summa_wp_strand_q_push(s, &item)) {
        summa_wp_mu_unlock(&s->mu);
        return false;
    }
    if (task->fence)
        summa_wp_fence_inc(task->fence);
    if (task->future)
        summa_wp_future_retain(task->future);

    bool need_kick = !s->scheduled;
    if (need_kick) {
        s->scheduled = true;
        summa_wp_strand_retain(s);
    }
    summa_wp_mu_unlock(&s->mu);

    if (need_kick) {
        SummaWpTask tramp = {
            .fn       = summa_wp_strand_trampoline,
            .userdata = s,
            .fence    = nullptr,
            .future   = nullptr,
            .abort_fn = summa_wp_strand_trampoline_abort,
        };
        if (!summa_wp_enqueue_task(s->pool, &tramp, prio)) {
            /* Backing pool rejected the kick (shutting down or TRY_FAIL full).
             * Pop our item if it is the sole entry; if other items raced in, abort all. */
            SummaWpStrandItem solo   = {0};
            bool              is_one = false;
            summa_wp_mu_lock(&s->mu);
            if (s->count == 1u) {
                summa_wp_strand_q_pop(s, &solo);
                s->scheduled = false;
                summa_wp_cv_broadcast(&s->drain_cv);
                is_one = true;
            }
            summa_wp_mu_unlock(&s->mu);
            if (is_one) {
                if (solo.task.future)
                    summa_wp_future_release(solo.task.future);
                if (solo.task.fence)
                    summa_wp_fence_dec(solo.task.fence);
                summa_wp_strand_release(s);
            } else {
                summa_wp_strand_abort_all_and_release(s);
            }
            return false;
        }
    }
    return true;
}

bool summa_worker_strand_submit(
    SummaWorkerStrand* strand, SummaWorkerFn fn, void* userdata, SummaWorkerFence* fence, SummaWorkerPriority prio) {
    if (!strand || !fn)
        return false;
    SummaWpTask t = {
        .fn       = fn,
        .userdata = userdata,
        .fence    = fence,
        .future   = nullptr,
        .abort_fn = nullptr,
    };
    return summa_wp_strand_enqueue(strand, &t, prio);
}

SummaWorkerFuture* summa_worker_strand_submit_future_fenced(SummaWorkerStrand*  strand,
                                                            SummaWorkerFutureFn fn,
                                                            void*               userdata,
                                                            SummaWorkerFence*   fence,
                                                            SummaWorkerPriority prio) {
    if (!strand || !fn)
        return nullptr;
    SummaWorkerFuture* f = calloc(1u, sizeof(*f));
    if (!f)
        return nullptr;
    atomic_init(&f->refs, 1u);
    summa_wp_mu_init(&f->mu);
    summa_wp_cv_init(&f->cv);
    f->fn       = fn;
    f->userdata = userdata;

    SummaWpTask t = {
        .fn       = nullptr,
        .userdata = nullptr,
        .fence    = fence,
        .future   = f,
        .abort_fn = nullptr,
    };
    if (!summa_wp_strand_enqueue(strand, &t, prio)) {
        summa_wp_future_release(f);
        return nullptr;
    }
    return f;
}

SummaWorkerFuture* summa_worker_strand_submit_future(SummaWorkerStrand*  strand,
                                                     SummaWorkerFutureFn fn,
                                                     void*               userdata,
                                                     SummaWorkerPriority prio) {
    return summa_worker_strand_submit_future_fenced(strand, fn, userdata, nullptr, prio);
}

size_t summa_worker_strand_pending(SummaWorkerStrand* strand) {
    if (!strand)
        return 0u;
    summa_wp_mu_lock(&strand->mu);
    size_t n = strand->count + (strand->scheduled ? 1u : 0u);
    summa_wp_mu_unlock(&strand->mu);
    return n;
}

void summa_worker_strand_drain(SummaWorkerStrand* strand) {
    if (!strand)
        return;
    summa_wp_mu_lock(&strand->mu);
    while (strand->scheduled || strand->count > 0u)
        summa_wp_cv_wait(&strand->drain_cv, &strand->mu);
    summa_wp_mu_unlock(&strand->mu);
}

void summa_worker_strand_destroy(SummaWorkerStrand* strand) {
    if (!strand)
        return;
    summa_wp_mu_lock(&strand->mu);
    strand->accepting = false;
    while (strand->scheduled || strand->count > 0u)
        summa_wp_cv_wait(&strand->drain_cv, &strand->mu);
    summa_wp_mu_unlock(&strand->mu);
    summa_wp_strand_release(strand);
}

/* ── SummaWorkerCancelToken (cooperative atomic generation/cancel token) ──── */

void summa_worker_cancel_token_init(SummaWorkerCancelToken* tok) {
    if (!tok)
        return;
    atomic_init(&tok->generation, 1u);
    atomic_init(&tok->cancelled, false);
}

void summa_worker_cancel_token_cancel(SummaWorkerCancelToken* tok) {
    if (!tok)
        return;
    atomic_store_explicit(&tok->cancelled, true, memory_order_release);
    atomic_fetch_add_explicit(&tok->generation, 1u, memory_order_acq_rel);
}

uint64_t summa_worker_cancel_token_bump(SummaWorkerCancelToken* tok) {
    if (!tok)
        return 0u;
    uint64_t next = (uint64_t)atomic_fetch_add_explicit(&tok->generation, 1u, memory_order_acq_rel) + 1u;
    atomic_store_explicit(&tok->cancelled, false, memory_order_release);
    return next;
}

void summa_worker_cancel_token_reset(SummaWorkerCancelToken* tok) {
    (void)summa_worker_cancel_token_bump(tok);
}

bool summa_worker_cancel_token_is_cancelled(const SummaWorkerCancelToken* tok) {
    if (!tok)
        return false;
    return atomic_load_explicit(&tok->cancelled, memory_order_acquire);
}

uint64_t summa_worker_cancel_token_generation(const SummaWorkerCancelToken* tok) {
    if (!tok)
        return 0u;
    return (uint64_t)atomic_load_explicit(&tok->generation, memory_order_acquire);
}

bool summa_worker_cancel_token_is_stale(const SummaWorkerCancelToken* tok, uint64_t expected_gen) {
    if (!tok)
        return false;
    if (atomic_load_explicit(&tok->cancelled, memory_order_acquire))
        return true;
    return (uint64_t)atomic_load_explicit(&tok->generation, memory_order_acquire) != expected_gen;
}

void summa_worker_pool_drain(SummaWorkerPool* pool) {
    if (!pool)
        return;
    summa_wp_mu_lock(&pool->mu);
    while (pool->total_queued > 0u || pool->active_workers > 0u)
        summa_wp_cv_wait(&pool->drain_cv, &pool->mu);
    summa_wp_mu_unlock(&pool->mu);
}

void summa_worker_pool_shutdown(SummaWorkerPool* pool, bool cancel_pending) {
    if (!pool)
        return;
    summa_wp_mu_lock(&pool->mu);
    if (pool->shutdown_started) {
        if (cancel_pending) {
            pool->cancel_pending = true;
            summa_wp_cv_broadcast(&pool->work_cv);
        }
        summa_wp_mu_unlock(&pool->mu);
        return;
    }
    pool->shutdown_started = true;
    pool->accepting        = false;
    if (cancel_pending)
        pool->cancel_pending = true;
    summa_wp_cv_broadcast(&pool->work_cv);
    summa_wp_cv_broadcast(&pool->space_cv);
    summa_wp_mu_unlock(&pool->mu);

    for (uint32_t i = 0u; i < pool->cfg.thread_count; ++i) {
#if SUMMA_WP_C11_THREADS
        thrd_join(pool->threads[i], nullptr);
#else
        pthread_join(pool->threads[i], nullptr);
#endif
    }

    summa_wp_mu_lock(&pool->mu);
    pool->joined = true;
    summa_wp_mu_unlock(&pool->mu);
}

void summa_worker_pool_destroy(SummaWorkerPool* pool) {
    if (!pool)
        return;
    summa_worker_pool_shutdown(pool, false);
    for (int p = 0; p < (int)SUMMA_WP_PRIO_COUNT; ++p)
        free(pool->queues[p].items);
    free(pool->threads);
    free(pool->worker_args);
    summa_wp_cv_destroy(&pool->drain_cv);
    summa_wp_cv_destroy(&pool->space_cv);
    summa_wp_cv_destroy(&pool->work_cv);
    summa_wp_mu_destroy(&pool->mu);
    free(pool);
}

SummaWorkerPoolStats summa_worker_pool_stats(SummaWorkerPool* pool) {
    SummaWorkerPoolStats s = {0};
    if (!pool)
        return s;
    summa_wp_mu_lock(&pool->mu);
    s.thread_count   = pool->cfg.thread_count;
    s.queue_depth    = pool->total_queued;
    s.queue_capacity = pool->cfg.queue_capacity;
    s.submitted      = pool->submitted;
    s.completed      = pool->completed;
    s.rejected       = pool->rejected;
    s.dropped        = pool->dropped;
    s.busy_us        = pool->busy_us;
    s.stolen         = pool->stolen;
    summa_wp_mu_unlock(&pool->mu);
    return s;
}

#endif /* SUMMA_WORKER_POOL_IMPLEMENTATION_ONCE */
#endif /* SUMMA_WORKER_POOL_IMPLEMENTATION */
