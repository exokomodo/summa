#ifndef KOMODO_KM_KERNEL_H
#define KOMODO_KM_KERNEL_H

/*
 * komodo/km_kernel.h — reusable App Kernel abstraction and thread-isolated KmPaneSurface.
 *
 * Pure C23 / C23+pthread kernels declaring KM_KERNEL_THREAD_PARALLEL touch ONLY their own
 * state and KmPaneSurface during Phase 2 worker execution; KmEngine mutations happen
 * deterministically on T_MAIN during km_pane_surface_commit_to_engine().
 * Kernels that execute summa/scheme (whose symbol/GC/port state is global) declare
 * KM_KERNEL_THREAD_MAIN_ONLY.
 */

#include <komodo/km_draw.h>
#include <komodo/km_engine.h>
#include <komodo/km_jobs.h>
#include <komodo/km_ui.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct KmCartridge;
struct KmMcpServer;

typedef enum {
    KM_KERNEL_THREAD_MAIN_ONLY = 0,
    KM_KERNEL_THREAD_PARALLEL  = 1,
} KmKernelThreadPolicy;

enum {
    KM_SURFACE_MAX_TEX_OPS   = 32,
    KM_SURFACE_MAX_AUDIO_OPS = 16,
    KM_SURFACE_MAX_ASSETS    = 16,
    KM_SURFACE_PREVIEW_SLOTS = 8,
};

typedef void (*KmAssetPayloadFreeFn)(void* payload);

typedef struct {
    KmTextureId*    id_ptr;
    KmTextureId     sentinel;
    uint32_t        width;
    uint32_t        height;
    KmTextureFilter filter;
    uint8_t*        rgba;
    bool            destroy;
    KmTextureId     destroy_id;
} KmStagedTexOp;

typedef struct {
    float*   samples;
    uint32_t frame_count;
    uint32_t channels;
    uint32_t sample_rate;
    float    volume;
    float    pan;
} KmStagedAudioOp;

typedef struct {
    char                 kind[32];
    char                 name[128];
    uint64_t             version;
    void*                payload;
    size_t               payload_size;
    KmAssetPayloadFreeFn free_fn;
} KmStagedAssetEvent;

typedef struct {
    KmDrawList         dl;
    KmUiContext        ui;
    KmInputState       input;
    KmRect             viewport;
    const KmFontStore* fonts;

    char clipboard_snapshot[4096];
    bool has_clipboard_write;
    char clipboard_write[4096];

    KmStagedTexOp staged_tex[KM_SURFACE_MAX_TEX_OPS];
    size_t        staged_tex_count;

    KmStagedAudioOp staged_audio[KM_SURFACE_MAX_AUDIO_OPS];
    size_t          staged_audio_count;
    KmSoundId       preview_sounds[KM_SURFACE_PREVIEW_SLOTS];
    uint32_t        preview_sound_cursor;
    KmAudioRing*    audio_stream;

    KmStagedAssetEvent staged_assets[KM_SURFACE_MAX_ASSETS];
    size_t             staged_asset_count;

    bool has_open_request;
    char open_request_kind[32];
    char open_request_path[512];
    char status_line[256];
    bool pane_focused;

    atomic_uint_fast64_t last_tick_us;
    atomic_int           last_worker_id;
} KmPaneSurface;

typedef struct KmAppKernelVTable {
    const char*          name;
    const char*          display_name;
    const char*          extension;
    KmKernelThreadPolicy thread_policy;

    void* (*create)(KmEngine* host_engine_or_null, KmJobSystem* jobs_or_null);
    void (*destroy)(void* state);

    bool (*open_file)(void* state, const char* path, char* err_buf, size_t err_cap);
    bool (*save_file)(void* state, const char* path, char* err_buf, size_t err_cap);
    bool (*serialize_dron)(const void* state, char** out_text, size_t* out_len);
    bool (*deserialize_dron)(void* state, const char* text, char* err_buf, size_t err_cap);

    void (*tick_and_draw)(void* state, KmPaneSurface* surf, float dt, const KmCancelToken* cancel);
    void (*on_asset_event)(
        void* state, const char* kind, const char* name, uint64_t version, const void* payload, size_t payload_size);

    void (*register_mcp)(struct KmMcpServer* srv, void* state, const char* prefix);
    bool (*register_scheme)(struct KmCartridge* cart, void* state_or_null, char* err_buf, size_t err_cap);
} KmAppKernelVTable;

typedef struct {
    const KmAppKernelVTable* vt;
    void*                    state;
    KmStrand*                strand;
    KmCancelToken            cancel;
} KmAppKernel;

void km_pane_surface_init(KmPaneSurface* surf, KmRect viewport, const KmFontStore* fonts);
void km_pane_surface_reset_frame(KmPaneSurface*      surf,
                                 KmRect              viewport,
                                 const KmFontStore*  fonts,
                                 const KmInputState* input,
                                 float               pixel_scale,
                                 const char*         clipboard_snap);
void km_pane_surface_free(KmPaneSurface* surf, KmEngine* eng_for_cleanup);

KmTextureId km_pane_surface_stage_texture_rgba8(KmPaneSurface*  surf,
                                                KmTextureId*    persistent_id,
                                                uint32_t        width,
                                                uint32_t        height,
                                                KmTextureFilter filter,
                                                const uint8_t*  rgba);
void        km_pane_surface_stage_texture_destroy(KmPaneSurface* surf, KmTextureId id);

bool km_pane_surface_stage_audio_play(KmPaneSurface* surf,
                                      const float*   samples,
                                      uint32_t       frame_count,
                                      uint32_t       channels,
                                      uint32_t       sample_rate,
                                      float          volume,
                                      float          pan);

bool km_pane_surface_stage_asset_publish(KmPaneSurface*       surf,
                                         const char*          kind,
                                         const char*          name,
                                         uint64_t             version,
                                         void*                owned_payload,
                                         size_t               payload_size,
                                         KmAssetPayloadFreeFn free_fn);
void km_pane_surface_clear_staged_assets(KmPaneSurface* surf);

void km_pane_surface_set_clipboard(KmPaneSurface* surf, const char* text);
void km_pane_surface_request_open(KmPaneSurface* surf, const char* kind, const char* path);
void km_pane_surface_commit_to_engine(KmPaneSurface* surf, KmEngine* eng);

bool km_app_kernel_init(KmAppKernel* out, const KmAppKernelVTable* vt, KmEngine* host_engine, KmJobSystem* jobs);
void km_app_kernel_destroy(KmAppKernel* kernel);

#endif /* KOMODO_KM_KERNEL_H */
