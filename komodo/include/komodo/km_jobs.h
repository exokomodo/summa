#ifndef KOMODO_KM_JOBS_H
#define KOMODO_KM_JOBS_H

/*
 * komodo/km_jobs.h — thread-safe worker pool, fence work-stealing, per-pane strands,
 * cooperative cancellation tokens, and lock-free SPSC audio streaming rings.
 */

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/worker_pool/worker_pool.h>

enum {
    KM_JOB_MAX_WORKERS = 8,
};

typedef enum {
    KM_JOB_PRIO_FRAME = 0,
    KM_JOB_PRIO_ASYNC = 1,
} KmJobPrio;

typedef void (*KmJobFn)(void* userdata, int worker_id);

typedef struct KmJobSystem KmJobSystem;
typedef struct KmStrand    KmStrand;

typedef struct {
    KmJobSystem*         sys;
    atomic_uint_fast32_t pending;
} KmJobFence;

typedef struct {
    SummaWorkerCancelToken inner;
} KmCancelToken;

typedef struct KmAudioRing {
    float*        samples;
    uint32_t      capacity_frames;
    uint32_t      channels;
    atomic_size_t write_pos;
    atomic_size_t read_pos;
} KmAudioRing;

typedef struct {
    uint32_t worker_count;
    uint64_t frame_jobs_ran;
    uint64_t async_jobs_completed;
    uint64_t barrier_wait_us;
    uint64_t total_worker_busy_us;
} KmJobTelemetry;

KmJobSystem* km_job_system_create(uint32_t worker_count);
void         km_job_system_destroy(KmJobSystem* sys);
uint32_t     km_job_system_worker_count(const KmJobSystem* sys);
void         km_job_system_telemetry(const KmJobSystem* sys, KmJobTelemetry* out);
void         km_job_system_reset_telemetry(KmJobSystem* sys);

void km_job_fence_init(KmJobFence* fence, KmJobSystem* sys);
bool km_job_submit(KmJobSystem* sys, KmJobPrio prio, KmJobFn fn, void* userdata, KmJobFence* fence);
void km_job_fence_wait(KmJobFence* fence);

KmStrand* km_strand_create(KmJobSystem* sys);
void      km_strand_destroy(KmStrand* strand);
bool      km_strand_submit(KmStrand* strand, KmJobPrio prio, KmJobFn fn, void* userdata, KmJobFence* fence);

void     km_cancel_token_init(KmCancelToken* tok);
uint64_t km_cancel_token_bump(KmCancelToken* tok);
uint64_t km_cancel_token_snapshot(const KmCancelToken* tok);
bool     km_cancel_token_is_cancelled(const KmCancelToken* tok, uint64_t snapshot);

bool     km_audio_ring_init(KmAudioRing* ring, uint32_t capacity_frames, uint32_t channels);
void     km_audio_ring_free(KmAudioRing* ring);
uint32_t km_audio_ring_available_read(const KmAudioRing* ring);
uint32_t km_audio_ring_available_write(const KmAudioRing* ring);
uint32_t km_audio_ring_write(KmAudioRing* ring, const float* interleaved, uint32_t frames);
uint32_t km_audio_ring_read(KmAudioRing* ring, float* out_interleaved, uint32_t frames);
void     km_audio_ring_clear(KmAudioRing* ring);

uint64_t km_time_now_us(void);

#endif /* KOMODO_KM_JOBS_H */
