#define _POSIX_C_SOURCE 200809L

#include <komodo/km_jobs.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

struct KmJobSystem {
    uint32_t             worker_count;
    SummaWorkerPool*     pool;
    pthread_mutex_t      fence_mu;
    pthread_cond_t       fence_cv;
    atomic_uint_fast64_t frame_jobs_ran;
    atomic_uint_fast64_t async_jobs_completed;
    atomic_uint_fast64_t barrier_wait_us;
    atomic_uint_fast64_t total_worker_busy_us;
};

struct KmStrand {
    KmJobSystem*       sys;
    SummaWorkerStrand* strand;
};

typedef struct {
    KmJobSystem* sys;
    KmJobFn      fn;
    void*        userdata;
    KmJobFence*  fence;
    KmJobPrio    prio;
} KmJobClosure;

static SummaWorkerPriority km_prio_to_wp(KmJobPrio prio) {
    return (prio == KM_JOB_PRIO_FRAME) ? SUMMA_WP_PRIO_HIGH : SUMMA_WP_PRIO_LOW;
}

static void km_fence_signal_dec(KmJobSystem* sys, KmJobFence* fence) {
    if (!fence)
        return;
    uint32_t prev = atomic_fetch_sub_explicit(&fence->pending, 1u, memory_order_acq_rel);
    if (prev == 1u && sys) {
        pthread_mutex_lock(&sys->fence_mu);
        pthread_cond_broadcast(&sys->fence_cv);
        pthread_mutex_unlock(&sys->fence_mu);
    }
}

static void km_record_job_telemetry(KmJobSystem* sys, KmJobPrio prio, int worker_id, uint64_t dt_us) {
    if (!sys)
        return;
    if (prio == KM_JOB_PRIO_FRAME) {
        atomic_fetch_add_explicit(&sys->frame_jobs_ran, 1u, memory_order_relaxed);
    } else {
        atomic_fetch_add_explicit(&sys->async_jobs_completed, 1u, memory_order_relaxed);
    }
    if (worker_id > 0) {
        atomic_fetch_add_explicit(&sys->total_worker_busy_us, dt_us, memory_order_relaxed);
    }
}

static void km_job_trampoline(void* ud, uint32_t wp_wid, void* worker_tls) {
    (void)worker_tls;
    KmJobClosure* cl  = ud;
    KmJobClosure  job = *cl;
    free(cl);

    const int worker_id = (wp_wid == SUMMA_WP_CALLER_WORKER_ID) ? 0 : (int)(wp_wid + 1u);
    uint64_t  t0        = km_time_now_us();
    job.fn(job.userdata, worker_id);
    uint64_t dt = km_time_now_us() - t0;

    km_record_job_telemetry(job.sys, job.prio, worker_id, dt);
    km_fence_signal_dec(job.sys, job.fence);
}

uint64_t km_time_now_us(void) {
    struct timespec ts = {0};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000L);
}

KmJobSystem* km_job_system_create(uint32_t worker_count) {
    if (worker_count > KM_JOB_MAX_WORKERS)
        worker_count = KM_JOB_MAX_WORKERS;
    KmJobSystem* sys = calloc(1u, sizeof(*sys));
    if (!sys)
        return nullptr;

    sys->worker_count = worker_count;
    pthread_mutex_init(&sys->fence_mu, nullptr);
    pthread_cond_init(&sys->fence_cv, nullptr);

    if (worker_count > 0u) {
        SummaWorkerPoolConfig cfg = summa_worker_pool_config_default();
        cfg.thread_count          = worker_count;
        cfg.queue_capacity        = 0u;
        sys->pool                 = summa_worker_pool_create(&cfg);
        if (!sys->pool) {
            pthread_cond_destroy(&sys->fence_cv);
            pthread_mutex_destroy(&sys->fence_mu);
            free(sys);
            return nullptr;
        }
    }
    return sys;
}

void km_job_system_destroy(KmJobSystem* sys) {
    if (!sys)
        return;
    summa_worker_pool_destroy(sys->pool);
    pthread_cond_destroy(&sys->fence_cv);
    pthread_mutex_destroy(&sys->fence_mu);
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
    if (fence) {
        fence->sys = sys;
        atomic_fetch_add_explicit(&fence->pending, 1u, memory_order_relaxed);
    }
    if (!sys || !sys->pool) {
        uint64_t t0 = km_time_now_us();
        fn(userdata, 0);
        uint64_t dt = km_time_now_us() - t0;
        km_record_job_telemetry(sys, prio, 0, dt);
        if (fence) {
            atomic_fetch_sub_explicit(&fence->pending, 1u, memory_order_acq_rel);
        }
        return true;
    }

    KmJobClosure* cl = malloc(sizeof(*cl));
    if (!cl) {
        km_fence_signal_dec(sys, fence);
        return false;
    }
    *cl = (KmJobClosure){.sys = sys, .fn = fn, .userdata = userdata, .fence = fence, .prio = prio};
    if (!summa_worker_pool_submit(sys->pool, km_job_trampoline, cl, nullptr, km_prio_to_wp(prio))) {
        free(cl);
        km_fence_signal_dec(sys, fence);
        return false;
    }
    return true;
}

void km_job_fence_wait(KmJobFence* fence) {
    if (!fence)
        return;
    KmJobSystem* sys = fence->sys;
    if (!sys || !sys->pool)
        return;

    uint64_t t0 = km_time_now_us();
    for (;;) {
        if (atomic_load_explicit(&fence->pending, memory_order_acquire) == 0u)
            break;
        if (summa_worker_pool_try_steal_prio(sys->pool, SUMMA_WP_PRIO_HIGH))
            continue;
        pthread_mutex_lock(&sys->fence_mu);
        if (atomic_load_explicit(&fence->pending, memory_order_acquire) > 0u) {
            pthread_cond_wait(&sys->fence_cv, &sys->fence_mu);
        }
        pthread_mutex_unlock(&sys->fence_mu);
    }
    uint64_t dt = km_time_now_us() - t0;
    atomic_fetch_add_explicit(&sys->barrier_wait_us, dt, memory_order_relaxed);
}

KmStrand* km_strand_create(KmJobSystem* sys) {
    KmStrand* st = calloc(1u, sizeof(*st));
    if (!st)
        return nullptr;
    st->sys = sys;
    if (sys && sys->pool) {
        st->strand = summa_worker_strand_create(sys->pool);
        if (!st->strand) {
            free(st);
            return nullptr;
        }
    }
    return st;
}

void km_strand_destroy(KmStrand* strand) {
    if (!strand)
        return;
    summa_worker_strand_destroy(strand->strand);
    free(strand);
}

bool km_strand_submit(KmStrand* strand, KmJobPrio prio, KmJobFn fn, void* userdata, KmJobFence* fence) {
    if (!fn)
        return false;
    if (!strand || !strand->sys || !strand->strand) {
        return km_job_submit(strand ? strand->sys : nullptr, prio, fn, userdata, fence);
    }
    if (fence) {
        fence->sys = strand->sys;
        atomic_fetch_add_explicit(&fence->pending, 1u, memory_order_relaxed);
    }
    KmJobClosure* cl = malloc(sizeof(*cl));
    if (!cl) {
        km_fence_signal_dec(strand->sys, fence);
        return false;
    }
    *cl = (KmJobClosure){.sys = strand->sys, .fn = fn, .userdata = userdata, .fence = fence, .prio = prio};
    if (!summa_worker_strand_submit(strand->strand, km_job_trampoline, cl, nullptr, km_prio_to_wp(prio))) {
        free(cl);
        km_fence_signal_dec(strand->sys, fence);
        return false;
    }
    return true;
}

void km_cancel_token_init(KmCancelToken* tok) {
    if (tok)
        summa_worker_cancel_token_init(&tok->inner);
}

uint64_t km_cancel_token_bump(KmCancelToken* tok) {
    return tok ? summa_worker_cancel_token_bump(&tok->inner) : 0u;
}

uint64_t km_cancel_token_snapshot(const KmCancelToken* tok) {
    return tok ? summa_worker_cancel_token_generation(&tok->inner) : 0u;
}

bool km_cancel_token_is_cancelled(const KmCancelToken* tok, uint64_t snapshot) {
    return tok ? summa_worker_cancel_token_is_stale(&tok->inner, snapshot) : false;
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
