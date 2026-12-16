#define _POSIX_C_SOURCE 200809L

#include <komodo/km_jobs.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct {
    KmJobFn     fn;
    void*       userdata;
    KmJobFence* fence;
    KmJobPrio   prio;
} KmJobTask;

typedef struct {
    KmJobTask* items;
    size_t     head;
    size_t     tail;
    size_t     count;
    size_t     cap;
} KmJobQueue;

struct KmJobSystem {
    uint32_t        worker_count;
    pthread_t       threads[KM_JOB_MAX_WORKERS];
    int             worker_ids[KM_JOB_MAX_WORKERS];
    bool            shutdown;
    pthread_mutex_t mu;
    pthread_cond_t  work_cv;
    pthread_cond_t  fence_cv;
    KmJobQueue      queues[2]; /* 0 = FRAME, 1 = ASYNC */

    atomic_uint_fast64_t frame_jobs_ran;
    atomic_uint_fast64_t async_jobs_completed;
    atomic_uint_fast64_t barrier_wait_us;
    atomic_uint_fast64_t total_worker_busy_us;
};

struct KmStrand {
    KmJobSystem*    sys;
    pthread_mutex_t mu;
    pthread_cond_t  done_cv;
    KmJobQueue      queue;
    bool            scheduled;
};

typedef struct {
    KmJobSystem* sys;
    uint32_t     worker_id;
} KmWorkerArg;

static KmWorkerArg KM_WORKER_ARGS[KM_JOB_MAX_WORKERS];

uint64_t km_time_now_us(void) {
    struct timespec ts = {0};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000L);
}

static bool km_queue_push(KmJobQueue* q, KmJobTask task) {
    if (q->count == q->cap) {
        size_t     nc    = q->cap ? (q->cap * 2u) : 64u;
        KmJobTask* grown = malloc(nc * sizeof(KmJobTask));
        if (!grown)
            return false;
        for (size_t i = 0; i < q->count; ++i) {
            grown[i] = q->items[(q->head + i) % q->cap];
        }
        free(q->items);
        q->items = grown;
        q->head  = 0;
        q->tail  = q->count;
        q->cap   = nc;
    }
    q->items[q->tail] = task;
    q->tail           = (q->tail + 1u) % q->cap;
    q->count++;
    return true;
}

static bool km_queue_pop(KmJobQueue* q, KmJobTask* out) {
    if (q->count == 0)
        return false;
    *out    = q->items[q->head];
    q->head = (q->head + 1u) % q->cap;
    q->count--;
    return true;
}

static bool km_job_system_pop_locked(KmJobSystem* sys, bool frame_only, KmJobTask* out) {
    if (km_queue_pop(&sys->queues[KM_JOB_PRIO_FRAME], out))
        return true;
    if (!frame_only && km_queue_pop(&sys->queues[KM_JOB_PRIO_ASYNC], out))
        return true;
    return false;
}

static void km_strand_trampoline(void* ud, int worker_id);

static void km_job_exec(KmJobSystem* sys, const KmJobTask* task, int worker_id, bool count_telemetry) {
    uint64_t t0 = km_time_now_us();
    task->fn(task->userdata, worker_id);
    uint64_t dt = km_time_now_us() - t0;

    if (count_telemetry && sys && task->fn != km_strand_trampoline) {
        if (task->prio == KM_JOB_PRIO_FRAME) {
            atomic_fetch_add_explicit(&sys->frame_jobs_ran, 1u, memory_order_relaxed);
        } else {
            atomic_fetch_add_explicit(&sys->async_jobs_completed, 1u, memory_order_relaxed);
        }
        if (worker_id > 0) {
            atomic_fetch_add_explicit(&sys->total_worker_busy_us, dt, memory_order_relaxed);
        }
    }

    if (task->fence) {
        pthread_mutex_lock(&sys->mu);
        uint32_t prev = atomic_fetch_sub_explicit(&task->fence->pending, 1u, memory_order_acq_rel);
        if (prev == 1u) {
            pthread_cond_broadcast(&sys->fence_cv);
        }
        pthread_mutex_unlock(&sys->mu);
    }
}

typedef struct {
    KmJobSystem* sys;
    int          id;
} KmThreadCtx;

static void* km_worker_main(void* arg) {
    KmThreadCtx* ctx = arg;
    KmJobSystem* sys = ctx->sys;
    int          wid = ctx->id;
    free(ctx);

    for (;;) {
        KmJobTask task = {0};
        pthread_mutex_lock(&sys->mu);
        while (!sys->shutdown && !km_job_system_pop_locked(sys, false, &task)) {
            pthread_cond_wait(&sys->work_cv, &sys->mu);
        }
        if (sys->shutdown && sys->queues[0].count == 0 && sys->queues[1].count == 0) {
            pthread_mutex_unlock(&sys->mu);
            break;
        }
        if (!task.fn) {
            pthread_mutex_unlock(&sys->mu);
            continue;
        }
        pthread_mutex_unlock(&sys->mu);

        km_job_exec(sys, &task, wid, true);
    }
    (void)KM_WORKER_ARGS;
    return nullptr;
}

KmJobSystem* km_job_system_create(uint32_t worker_count) {
    if (worker_count > KM_JOB_MAX_WORKERS)
        worker_count = KM_JOB_MAX_WORKERS;
    KmJobSystem* sys = calloc(1u, sizeof(*sys));
    if (!sys)
        return nullptr;
    sys->worker_count = worker_count;
    pthread_mutex_init(&sys->mu, nullptr);
    pthread_cond_init(&sys->work_cv, nullptr);
    pthread_cond_init(&sys->fence_cv, nullptr);

    for (uint32_t i = 0; i < worker_count; ++i) {
        KmThreadCtx* ctx = malloc(sizeof(*ctx));
        if (!ctx) {
            sys->worker_count = i;
            break;
        }
        ctx->sys           = sys;
        ctx->id            = (int)(i + 1u);
        sys->worker_ids[i] = ctx->id;
        if (pthread_create(&sys->threads[i], nullptr, km_worker_main, ctx) != 0) {
            free(ctx);
            sys->worker_count = i;
            break;
        }
    }
    return sys;
}

void km_job_system_destroy(KmJobSystem* sys) {
    if (!sys)
        return;
    pthread_mutex_lock(&sys->mu);
    sys->shutdown = true;
    pthread_cond_broadcast(&sys->work_cv);
    pthread_cond_broadcast(&sys->fence_cv);
    pthread_mutex_unlock(&sys->mu);

    for (uint32_t i = 0; i < sys->worker_count; ++i) {
        pthread_join(sys->threads[i], nullptr);
    }

    free(sys->queues[0].items);
    free(sys->queues[1].items);
    pthread_cond_destroy(&sys->fence_cv);
    pthread_cond_destroy(&sys->work_cv);
    pthread_mutex_destroy(&sys->mu);
    free(sys);
}

uint32_t km_job_system_worker_count(const KmJobSystem* sys) {
    return sys ? sys->worker_count : 0u;
}

void km_job_system_telemetry(const KmJobSystem* sys, KmJobTelemetry* out) {
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    if (!sys)
        return;
    out->worker_count         = sys->worker_count;
    out->frame_jobs_ran       = atomic_load_explicit(&sys->frame_jobs_ran, memory_order_relaxed);
    out->async_jobs_completed = atomic_load_explicit(&sys->async_jobs_completed, memory_order_relaxed);
    out->barrier_wait_us      = atomic_load_explicit(&sys->barrier_wait_us, memory_order_relaxed);
    out->total_worker_busy_us = atomic_load_explicit(&sys->total_worker_busy_us, memory_order_relaxed);
}

void km_job_system_reset_telemetry(KmJobSystem* sys) {
    if (!sys)
        return;
    atomic_store_explicit(&sys->frame_jobs_ran, 0u, memory_order_relaxed);
    atomic_store_explicit(&sys->async_jobs_completed, 0u, memory_order_relaxed);
    atomic_store_explicit(&sys->barrier_wait_us, 0u, memory_order_relaxed);
    atomic_store_explicit(&sys->total_worker_busy_us, 0u, memory_order_relaxed);
}

void km_job_fence_init(KmJobFence* fence, KmJobSystem* sys) {
    if (!fence)
        return;
    fence->sys = sys;
    atomic_init(&fence->pending, 0u);
}

bool km_job_submit(KmJobSystem* sys, KmJobPrio prio, KmJobFn fn, void* userdata, KmJobFence* fence) {
    if (!fn)
        return false;
    KmJobTask task = {.fn = fn, .userdata = userdata, .fence = fence, .prio = prio};
    if (fence) {
        fence->sys = sys;
        atomic_fetch_add_explicit(&fence->pending, 1u, memory_order_relaxed);
    }
    if (!sys || sys->worker_count == 0u) {
        uint64_t t0 = km_time_now_us();
        fn(userdata, 0);
        (void)(km_time_now_us() - t0);
        if (sys) {
            if (prio == KM_JOB_PRIO_FRAME)
                atomic_fetch_add_explicit(&sys->frame_jobs_ran, 1u, memory_order_relaxed);
            else
                atomic_fetch_add_explicit(&sys->async_jobs_completed, 1u, memory_order_relaxed);
        }
        if (fence) {
            atomic_fetch_sub_explicit(&fence->pending, 1u, memory_order_acq_rel);
        }
        return true;
    }

    pthread_mutex_lock(&sys->mu);
    if (sys->shutdown) {
        pthread_mutex_unlock(&sys->mu);
        if (fence)
            atomic_fetch_sub_explicit(&fence->pending, 1u, memory_order_acq_rel);
        return false;
    }
    bool ok = km_queue_push(&sys->queues[prio == KM_JOB_PRIO_FRAME ? 0 : 1], task);
    if (ok) {
        pthread_cond_signal(&sys->work_cv);
    } else if (fence) {
        atomic_fetch_sub_explicit(&fence->pending, 1u, memory_order_acq_rel);
    }
    pthread_mutex_unlock(&sys->mu);
    return ok;
}

void km_job_fence_wait(KmJobFence* fence) {
    if (!fence)
        return;
    KmJobSystem* sys = fence->sys;
    if (!sys || sys->worker_count == 0u)
        return;

    uint64_t t0 = km_time_now_us();
    for (;;) {
        pthread_mutex_lock(&sys->mu);
        if (atomic_load_explicit(&fence->pending, memory_order_acquire) == 0u) {
            pthread_mutex_unlock(&sys->mu);
            break;
        }
        KmJobTask stolen = {0};
        if (km_job_system_pop_locked(sys, true /* steal frame jobs first */, &stolen)) {
            pthread_mutex_unlock(&sys->mu);
            km_job_exec(sys, &stolen, 0, true);
            continue;
        }
        pthread_cond_wait(&sys->fence_cv, &sys->mu);
        pthread_mutex_unlock(&sys->mu);
    }
    uint64_t dt = km_time_now_us() - t0;
    atomic_fetch_add_explicit(&sys->barrier_wait_us, dt, memory_order_relaxed);
}

static void km_strand_trampoline(void* ud, int worker_id) {
    KmStrand* st = ud;
    for (;;) {
        pthread_mutex_lock(&st->mu);
        KmJobTask next = {0};
        if (!km_queue_pop(&st->queue, &next)) {
            st->scheduled = false;
            pthread_cond_broadcast(&st->done_cv);
            pthread_mutex_unlock(&st->mu);
            break;
        }
        pthread_mutex_unlock(&st->mu);

        km_job_exec(st->sys, &next, worker_id, true);
    }
}

KmStrand* km_strand_create(KmJobSystem* sys) {
    KmStrand* st = calloc(1u, sizeof(*st));
    if (!st)
        return nullptr;
    st->sys = sys;
    pthread_mutex_init(&st->mu, nullptr);
    pthread_cond_init(&st->done_cv, nullptr);
    return st;
}

void km_strand_destroy(KmStrand* strand) {
    if (!strand)
        return;
    pthread_mutex_lock(&strand->mu);
    while (strand->scheduled || strand->queue.count > 0) {
        pthread_cond_wait(&strand->done_cv, &strand->mu);
    }
    pthread_mutex_unlock(&strand->mu);
    free(strand->queue.items);
    pthread_cond_destroy(&strand->done_cv);
    pthread_mutex_destroy(&strand->mu);
    free(strand);
}

bool km_strand_submit(KmStrand* strand, KmJobPrio prio, KmJobFn fn, void* userdata, KmJobFence* fence) {
    if (!fn)
        return false;
    if (!strand || !strand->sys || strand->sys->worker_count == 0u) {
        return km_job_submit(strand ? strand->sys : nullptr, prio, fn, userdata, fence);
    }
    KmJobSystem* sys  = strand->sys;
    KmJobTask    task = {.fn = fn, .userdata = userdata, .fence = fence, .prio = prio};
    if (fence) {
        fence->sys = sys;
        atomic_fetch_add_explicit(&fence->pending, 1u, memory_order_relaxed);
    }

    bool need_dispatch = false;
    pthread_mutex_lock(&strand->mu);
    bool pushed = km_queue_push(&strand->queue, task);
    if (pushed && !strand->scheduled) {
        strand->scheduled = true;
        need_dispatch     = true;
    }
    pthread_mutex_unlock(&strand->mu);

    if (!pushed) {
        if (fence)
            atomic_fetch_sub_explicit(&fence->pending, 1u, memory_order_acq_rel);
        return false;
    }
    if (need_dispatch) {
        if (!km_job_submit(sys, prio, km_strand_trampoline, strand, nullptr)) {
            pthread_mutex_lock(&strand->mu);
            /* unwind safely if system shut down */
            KmJobTask dropped = {0};
            while (km_queue_pop(&strand->queue, &dropped)) {
                if (dropped.fence) {
                    atomic_fetch_sub_explicit(&dropped.fence->pending, 1u, memory_order_acq_rel);
                }
            }
            strand->scheduled = false;
            pthread_cond_broadcast(&strand->done_cv);
            pthread_mutex_unlock(&strand->mu);
            return false;
        }
    }
    return true;
}

void km_cancel_token_init(KmCancelToken* tok) {
    if (tok)
        atomic_init(&tok->gen, 1u);
}

uint64_t km_cancel_token_bump(KmCancelToken* tok) {
    if (!tok)
        return 0u;
    return atomic_fetch_add_explicit(&tok->gen, 1u, memory_order_acq_rel) + 1u;
}

uint64_t km_cancel_token_snapshot(const KmCancelToken* tok) {
    if (!tok)
        return 0u;
    return atomic_load_explicit(&tok->gen, memory_order_acquire);
}

bool km_cancel_token_is_cancelled(const KmCancelToken* tok, uint64_t snapshot) {
    if (!tok)
        return false;
    return atomic_load_explicit(&tok->gen, memory_order_acquire) != snapshot;
}

bool km_audio_ring_init(KmAudioRing* ring, uint32_t capacity_frames, uint32_t channels) {
    if (!ring || capacity_frames == 0u || channels == 0u || channels > 8u)
        return false;
    memset(ring, 0, sizeof(*ring));
    ring->samples = calloc((size_t)capacity_frames * (size_t)channels, sizeof(float));
    if (!ring->samples)
        return false;
    ring->capacity_frames = capacity_frames;
    ring->channels        = channels;
    atomic_init(&ring->write_pos, 0u);
    atomic_init(&ring->read_pos, 0u);
    return true;
}

void km_audio_ring_free(KmAudioRing* ring) {
    if (!ring)
        return;
    free(ring->samples);
    memset(ring, 0, sizeof(*ring));
}

uint32_t km_audio_ring_available_read(const KmAudioRing* ring) {
    if (!ring || !ring->samples || ring->capacity_frames == 0u)
        return 0u;
    size_t w = atomic_load_explicit(&ring->write_pos, memory_order_acquire);
    size_t r = atomic_load_explicit(&ring->read_pos, memory_order_relaxed);
    return (w >= r) ? (uint32_t)(w - r) : 0u;
}

uint32_t km_audio_ring_available_write(const KmAudioRing* ring) {
    if (!ring || !ring->samples || ring->capacity_frames == 0u)
        return 0u;
    size_t   w    = atomic_load_explicit(&ring->write_pos, memory_order_relaxed);
    size_t   r    = atomic_load_explicit(&ring->read_pos, memory_order_acquire);
    uint32_t used = (w >= r) ? (uint32_t)(w - r) : ring->capacity_frames;
    return (used < ring->capacity_frames) ? (ring->capacity_frames - used) : 0u;
}

uint32_t km_audio_ring_write(KmAudioRing* ring, const float* interleaved, uint32_t frames) {
    if (!ring || !ring->samples || !interleaved || frames == 0u || ring->capacity_frames == 0u)
        return 0u;
    size_t   r     = atomic_load_explicit(&ring->read_pos, memory_order_acquire);
    size_t   w     = atomic_load_explicit(&ring->write_pos, memory_order_relaxed);
    uint32_t used  = (w >= r) ? (uint32_t)(w - r) : ring->capacity_frames;
    uint32_t avail = (used < ring->capacity_frames) ? (ring->capacity_frames - used) : 0u;
    uint32_t n     = frames < avail ? frames : avail;
    if (n == 0u)
        return 0u;

    uint32_t cap = ring->capacity_frames;
    uint32_t ch  = ring->channels;
    uint32_t idx = (uint32_t)(w % cap);
    uint32_t p1  = (idx + n <= cap) ? n : (cap - idx);
    memcpy(ring->samples + (size_t)idx * ch, interleaved, (size_t)p1 * ch * sizeof(float));
    if (n > p1) {
        memcpy(ring->samples, interleaved + (size_t)p1 * ch, (size_t)(n - p1) * ch * sizeof(float));
    }
    atomic_store_explicit(&ring->write_pos, w + n, memory_order_release);
    return n;
}

uint32_t km_audio_ring_read(KmAudioRing* ring, float* out_interleaved, uint32_t frames) {
    if (!ring || !ring->samples || !out_interleaved || frames == 0u || ring->capacity_frames == 0u)
        return 0u;
    size_t   w     = atomic_load_explicit(&ring->write_pos, memory_order_acquire);
    size_t   r     = atomic_load_explicit(&ring->read_pos, memory_order_relaxed);
    uint32_t avail = (w >= r) ? (uint32_t)(w - r) : 0u;
    uint32_t n     = frames < avail ? frames : avail;
    if (n == 0u)
        return 0u;

    uint32_t cap = ring->capacity_frames;
    uint32_t ch  = ring->channels;
    uint32_t idx = (uint32_t)(r % cap);
    uint32_t p1  = (idx + n <= cap) ? n : (cap - idx);
    memcpy(out_interleaved, ring->samples + (size_t)idx * ch, (size_t)p1 * ch * sizeof(float));
    if (n > p1) {
        memcpy(out_interleaved + (size_t)p1 * ch, ring->samples, (size_t)(n - p1) * ch * sizeof(float));
    }
    atomic_store_explicit(&ring->read_pos, r + n, memory_order_release);
    return n;
}

void km_audio_ring_clear(KmAudioRing* ring) {
    if (!ring)
        return;
    size_t w = atomic_load_explicit(&ring->write_pos, memory_order_acquire);
    atomic_store_explicit(&ring->read_pos, w, memory_order_release);
}
