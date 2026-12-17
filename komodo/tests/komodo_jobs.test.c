#define _POSIX_C_SOURCE 200809L
#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_jobs.h>
#include <komodo/km_kernel.h>
#include <komodo/km_mcp.h>
#include <komodo/km_raster.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>
#include <time.h>

typedef struct {
    atomic_int*    in_flight;
    atomic_int*    max_concurrent;
    int*           log;
    size_t*        log_len;
    int            value;
    KmCancelToken* tok;
    uint64_t       snap;
    atomic_int*    cancelled_seen;
} StrandJobArg;

static void strand_worker_fn(void* ud, int worker_id) {
    (void)worker_id;
    StrandJobArg* a    = ud;
    int           cur  = atomic_fetch_add(a->in_flight, 1) + 1;
    int           prev = atomic_load(a->max_concurrent);
    while (cur > prev && !atomic_compare_exchange_weak(a->max_concurrent, &prev, cur)) {
    }
    a->log[(*a->log_len)++] = a->value;
    if (a->tok && km_cancel_token_is_cancelled(a->tok, a->snap)) {
        atomic_fetch_add(a->cancelled_seen, 1);
    }
    struct timespec ts = {0, 100000L};
    nanosleep(&ts, nullptr);
    atomic_fetch_sub(a->in_flight, 1);
}

typedef struct {
    KmAudioRing* ring;
    uint32_t     total_frames;
} RingProdArg;

static void* ring_producer_thread(void* ud) {
    RingProdArg* a = ud;
    float        chunk[64 * 2];
    uint32_t     sent = 0u;
    while (sent < a->total_frames) {
        uint32_t n = (a->total_frames - sent > 64u) ? 64u : (a->total_frames - sent);
        for (uint32_t i = 0; i < n; ++i) {
            float v           = (float)(sent + i + 1u);
            chunk[i * 2u]     = v;
            chunk[i * 2u + 1] = -v;
        }
        uint32_t w = km_audio_ring_write(a->ring, chunk, n);
        sent += w;
        if (w == 0u) {
            struct timespec ts = {0, 50000L};
            nanosleep(&ts, nullptr);
        }
    }
    return nullptr;
}

static void test_job_system_strand_cancellation_and_audio_ring(void) {
    KmJobSystem* sys = km_job_system_create(4u);
    SUMMA_TEST_ASSERT(sys != nullptr);
    SUMMA_TEST_ASSERT_EQ(4u, km_job_system_worker_count(sys));

    KmStrand* strand_a = km_strand_create(sys);
    KmStrand* strand_b = km_strand_create(sys);
    SUMMA_TEST_ASSERT(strand_a != nullptr && strand_b != nullptr);

    atomic_int    in_flight_a = 0, max_conc_a = 0, cancelled_a = 0;
    atomic_int    in_flight_b = 0, max_conc_b = 0, cancelled_b = 0;
    int           log_a[64] = {0}, log_b[64] = {0};
    size_t        len_a = 0, len_b = 0;
    KmCancelToken tok = {0};
    km_cancel_token_init(&tok);
    uint64_t snap = km_cancel_token_snapshot(&tok);

    StrandJobArg args_a[64];
    StrandJobArg args_b[64];
    KmJobFence   fence = {0};
    km_job_fence_init(&fence, sys);

    for (int i = 0; i < 64; ++i) {
        args_a[i] = (StrandJobArg){&in_flight_a, &max_conc_a, log_a, &len_a, i, &tok, snap, &cancelled_a};
        args_b[i] = (StrandJobArg){&in_flight_b, &max_conc_b, log_b, &len_b, i, &tok, snap, &cancelled_b};
        if (i == 32)
            km_cancel_token_bump(&tok);
        SUMMA_TEST_ASSERT(km_strand_submit(strand_a, KM_JOB_PRIO_FRAME, strand_worker_fn, &args_a[i], &fence));
        SUMMA_TEST_ASSERT(km_strand_submit(strand_b, KM_JOB_PRIO_FRAME, strand_worker_fn, &args_b[i], &fence));
    }
    km_job_fence_wait(&fence);

    /* Strands must guarantee strictly 1-at-a-time FIFO execution per strand */
    SUMMA_TEST_ASSERT_EQ(1, atomic_load(&max_conc_a));
    SUMMA_TEST_ASSERT_EQ(1, atomic_load(&max_conc_b));
    SUMMA_TEST_ASSERT_EQ(64u, len_a);
    SUMMA_TEST_ASSERT_EQ(64u, len_b);
    for (int i = 0; i < 64; ++i) {
        SUMMA_TEST_ASSERT_EQ(i, log_a[i]);
        SUMMA_TEST_ASSERT_EQ(i, log_b[i]);
    }
    SUMMA_TEST_ASSERT(atomic_load(&cancelled_a) > 0);

    km_strand_destroy(strand_a);
    km_strand_destroy(strand_b);
    km_job_system_destroy(sys);

    /* Lock-free SPSC KmAudioRing across threads */
    KmAudioRing ring = {0};
    SUMMA_TEST_ASSERT(km_audio_ring_init(&ring, 256u, 2u));
    RingProdArg pa = {.ring = &ring, .total_frames = 2048u};
    pthread_t   prod;
    SUMMA_TEST_ASSERT_EQ(0, pthread_create(&prod, nullptr, ring_producer_thread, &pa));

    uint32_t recvd = 0u;
    float    out[64 * 2];
    while (recvd < 2048u) {
        uint32_t r = km_audio_ring_read(&ring, out, 64u);
        for (uint32_t i = 0; i < r; ++i) {
            float exp_v = (float)(recvd + i + 1u);
            SUMMA_TEST_ASSERT(out[i * 2u] == exp_v);
            SUMMA_TEST_ASSERT(out[i * 2u + 1u] == -exp_v);
        }
        recvd += r;
        if (r == 0u) {
            struct timespec ts = {0, 50000L};
            nanosleep(&ts, nullptr);
        }
    }
    pthread_join(prod, nullptr);
    km_audio_ring_free(&ring);
}

static bool mock_ns_ping(const SummaJsonValue* args, char* out, size_t cap, bool* err, void* ud) {
    const char* name = km_mcp_arg_str(args, "who");
    *err             = false;
    snprintf(out, cap, "pong:%s:%s", (const char*)ud, name ? name : "world");
    return true;
}

static void test_surface_sentinel_patching_and_mcp_router(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 128, 96, 1));
    KmPaneSurface surf = {0};
    km_pane_surface_init(&surf, (KmRect){0.0f, 0.0f, 128.0f, 96.0f}, &eng.fonts);

    KmTextureId persistent_id = 0u;
    uint8_t     px[4 * 4 * 4];
    memset(px, 255, sizeof(px));

    /* Frame 1: texture created lazily via sentinel + patched directly into surf.dl before rasterizing! */
    km_pane_surface_reset_frame(&surf, (KmRect){0.0f, 0.0f, 128.0f, 96.0f}, &eng.fonts, &eng.input, 1.0f, nullptr);
    KmTextureId tid = km_pane_surface_stage_texture_rgba8(&surf, &persistent_id, 4u, 4u, KM_FILTER_NEAREST, px);
    km_draw_sprite(&surf.dl,
                   tid,
                   (KmRect){0, 0, 1, 1},
                   (KmRect){10, 10, 16, 16},
                   0.0f,
                   false,
                   false,
                   km_color_rgb(255, 255, 255));
    km_ui_end(&surf.ui);
    km_pane_surface_commit_to_engine(&surf, &eng);
    SUMMA_TEST_ASSERT(persistent_id != 0u);
    SUMMA_TEST_ASSERT_EQ(persistent_id, surf.dl.cmds[0].as.sprite.texture);

    km_draw_list_append(&eng.draw, &surf.dl);
    km_raster_draw_list_ex(&eng.fb, &eng.draw, &eng.textures, &eng.fonts);
    SUMMA_TEST_ASSERT(km_fb_checksum(&eng.fb) != 0u);

    /* Frame 2: updates same persistent_id slot rather than leaking new texture slots */
    KmTextureId saved = persistent_id;
    km_pane_surface_reset_frame(&surf, (KmRect){0.0f, 0.0f, 128.0f, 96.0f}, &eng.fonts, &eng.input, 1.0f, nullptr);
    km_pane_surface_stage_texture_rgba8(&surf, &persistent_id, 4u, 4u, KM_FILTER_NEAREST, px);
    km_ui_end(&surf.ui);
    km_pane_surface_commit_to_engine(&surf, &eng);
    SUMMA_TEST_ASSERT_EQ(saved, persistent_id);

    km_pane_surface_free(&surf, &eng);
    km_engine_free(&eng);

    /* Composable multi-namespace MCP router */
    KmMcpServer mcp = {0};
    km_mcp_init(&mcp, nullptr, nullptr);
    km_mcp_register_tool(&mcp, "sfx/ping", "Ping SFX", nullptr, mock_ns_ping, "sfx");
    km_mcp_register_tool(&mcp, "daw/ping", "Ping DAW", nullptr, mock_ns_ping, "daw");

    char out[4096] = {0};
    km_mcp_set_namespace_filter(&mcp, "sfx/");
    SUMMA_TEST_ASSERT(
        km_mcp_handle_line(&mcp, "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\"}", out, sizeof(out)));
    SUMMA_TEST_ASSERT(strstr(out, "sfx/ping") != nullptr);
    SUMMA_TEST_ASSERT(strstr(out, "daw/ping") == nullptr);

    SUMMA_TEST_ASSERT(km_mcp_handle_line(
        &mcp,
        "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"daw/ping\",\"arguments\":{}}}",
        out,
        sizeof(out)));
    SUMMA_TEST_ASSERT(strstr(out, "unknown tool") != nullptr);

    SUMMA_TEST_ASSERT(
        km_mcp_handle_line(&mcp,
                           "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":\"sfx/"
                           "ping\",\"arguments\":{\"who\":\"agent\"}}}",
                           out,
                           sizeof(out)));
    SUMMA_TEST_ASSERT(strstr(out, "pong:sfx:agent") != nullptr);
}

typedef KmJobSystem* ScopedKmJobs;
typedef KmStrand*    ScopedKmStrand;

static void destroy_scoped_km_jobs(ScopedKmJobs s) {
    km_job_system_destroy(s);
}

static void destroy_scoped_km_strand(ScopedKmStrand s) {
    km_strand_destroy(s);
}

#define SCOPED_KM_JOBS(var, n) \
    SUMMA_TEST_SCOPED_VALUE(ScopedKmJobs, var, km_job_system_create(n), destroy_scoped_km_jobs)
#define SCOPED_KM_STRAND(var, sys) \
    SUMMA_TEST_SCOPED_VALUE(ScopedKmStrand, var, km_strand_create(sys), destroy_scoped_km_strand)

typedef struct {
    atomic_int* count;
    atomic_int* last_worker;
} KmSyncArg;

static void km_record_worker_fn(void* ud, int worker_id) {
    KmSyncArg* a = ud;
    atomic_fetch_add(a->count, 1);
    atomic_store(a->last_worker, worker_id);
}

typedef struct {
    pthread_mutex_t* mu;
    pthread_cond_t*  cv;
    atomic_bool*     entered;
    bool*            release;
} KmGateArg;

static void km_gate_fn(void* ud, int worker_id) {
    (void)worker_id;
    KmGateArg* g = ud;
    pthread_mutex_lock(g->mu);
    atomic_store(g->entered, true);
    while (!*g->release)
        pthread_cond_wait(g->cv, g->mu);
    pthread_mutex_unlock(g->mu);
}

static void test_job_system_sync_mode_priority_stealing_and_telemetry(void) {
    /* 1. Zero-worker synchronous mode */
    SCOPED_KM_JOBS(sync_sys, 0u) {
        SUMMA_TEST_ASSERT_NOT_NULL(sync_sys);
        SUMMA_TEST_ASSERT_EQ(0u, km_job_system_worker_count(sync_sys));
        SCOPED_KM_STRAND(sync_strand, sync_sys) {
            SUMMA_TEST_ASSERT_NOT_NULL(sync_strand);
            atomic_int frame_cnt = 0;
            atomic_int frame_wid = -1;
            atomic_int async_cnt = 0;
            atomic_int async_wid = -1;
            KmSyncArg  farg      = {.count = &frame_cnt, .last_worker = &frame_wid};
            KmSyncArg  aarg      = {.count = &async_cnt, .last_worker = &async_wid};

            KmJobFence fence = {0};
            km_job_fence_init(&fence, sync_sys);
            SUMMA_TEST_ASSERT(km_job_submit(sync_sys, KM_JOB_PRIO_FRAME, km_record_worker_fn, &farg, &fence));
            SUMMA_TEST_ASSERT(km_strand_submit(sync_strand, KM_JOB_PRIO_ASYNC, km_record_worker_fn, &aarg, &fence));
            km_job_fence_wait(&fence);

            SUMMA_TEST_ASSERT_EQ(1, atomic_load(&frame_cnt));
            SUMMA_TEST_ASSERT_EQ(0, atomic_load(&frame_wid));
            SUMMA_TEST_ASSERT_EQ(1, atomic_load(&async_cnt));
            SUMMA_TEST_ASSERT_EQ(0, atomic_load(&async_wid));

            KmJobTelemetry tel = {0};
            km_job_system_telemetry(sync_sys, &tel);
            SUMMA_TEST_ASSERT_EQ(0u, tel.worker_count);
            SUMMA_TEST_ASSERT_EQ(1ULL, tel.frame_jobs_ran);
            SUMMA_TEST_ASSERT_EQ(1ULL, tel.async_jobs_completed);

            km_job_system_reset_telemetry(sync_sys);
            km_job_system_telemetry(sync_sys, &tel);
            SUMMA_TEST_ASSERT_EQ(0ULL, tel.frame_jobs_ran);
            SUMMA_TEST_ASSERT_EQ(0ULL, tel.async_jobs_completed);
        }
    }

    /* 2. Priority-bounded work-stealing during km_job_fence_wait (FRAME stolen, ASYNC untouched) */
    pthread_mutex_t mu;
    pthread_cond_t  cv;
    pthread_mutex_init(&mu, nullptr);
    pthread_cond_init(&cv, nullptr);
    atomic_bool entered = false;
    bool        release = false;

    SCOPED_KM_JOBS(sys, 1u) {
        SUMMA_TEST_ASSERT_NOT_NULL(sys);
        KmGateArg gate = {.mu = &mu, .cv = &cv, .entered = &entered, .release = &release};
        SUMMA_TEST_ASSERT(km_job_submit(sys, KM_JOB_PRIO_ASYNC, km_gate_fn, &gate, nullptr));
        while (!atomic_load(&entered)) {
        }

        atomic_int queued_async_cnt = 0;
        atomic_int queued_async_wid = -1;
        KmSyncArg  qasync           = {.count = &queued_async_cnt, .last_worker = &queued_async_wid};
        KmJobFence async_fence      = {0};
        km_job_fence_init(&async_fence, sys);
        SUMMA_TEST_ASSERT(km_job_submit(sys, KM_JOB_PRIO_ASYNC, km_record_worker_fn, &qasync, &async_fence));

        atomic_int frame_cnt = 0;
        atomic_int frame_wid = -1;
        KmSyncArg  fargs[4];
        KmJobFence frame_fence = {0};
        km_job_fence_init(&frame_fence, sys);
        for (int i = 0; i < 4; ++i) {
            fargs[i] = (KmSyncArg){.count = &frame_cnt, .last_worker = &frame_wid};
            SUMMA_TEST_ASSERT(km_job_submit(sys, KM_JOB_PRIO_FRAME, km_record_worker_fn, &fargs[i], &frame_fence));
        }

        km_job_fence_wait(&frame_fence);
        SUMMA_TEST_ASSERT_EQ(4, atomic_load(&frame_cnt));
        SUMMA_TEST_ASSERT_EQ(0, atomic_load(&frame_wid));
        SUMMA_TEST_ASSERT_EQ(0, atomic_load(&queued_async_cnt));

        pthread_mutex_lock(&mu);
        release = true;
        pthread_cond_broadcast(&cv);
        pthread_mutex_unlock(&mu);

        km_job_fence_wait(&async_fence);
        SUMMA_TEST_ASSERT_EQ(1, atomic_load(&queued_async_cnt));
        SUMMA_TEST_ASSERT_EQ(1, atomic_load(&queued_async_wid));

        KmJobTelemetry tel = {0};
        km_job_system_telemetry(sys, &tel);
        SUMMA_TEST_ASSERT_EQ(1u, tel.worker_count);
        SUMMA_TEST_ASSERT_EQ(4ULL, tel.frame_jobs_ran);
        SUMMA_TEST_ASSERT_EQ(2ULL, tel.async_jobs_completed);
    }

    pthread_cond_destroy(&cv);
    pthread_mutex_destroy(&mu);
}

int main(int argc, char** argv) {
    summa_test_begin("komodo_jobs", argc, argv);
    SUMMA_TEST_RUN(test_job_system_strand_cancellation_and_audio_ring);
    SUMMA_TEST_RUN(test_surface_sentinel_patching_and_mcp_router);
    SUMMA_TEST_RUN(test_job_system_sync_mode_priority_stealing_and_telemetry);
    return summa_test_end();
}
