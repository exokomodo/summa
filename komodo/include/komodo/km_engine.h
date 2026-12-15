#ifndef KOMODO_KM_ENGINE_H
#define KOMODO_KM_ENGINE_H

/*
 * komodo/km_engine.h — OpenWomb-inspired deterministic engine core & DRON state.
 */

#include <komodo/km_audio.h>
#include <komodo/km_draw.h>
#include <komodo/km_raster.h>
#include <komodo/km_texture.h>
#include <komodo/km_ttf.h>
#include <komodo/km_types.h>
#include <komodo/km_ui.h>
#include <summa/dron/dron.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct KmEngine KmEngine;

typedef void (*KmEngineCallback)(KmEngine* engine, float dt, void* userdata);
typedef char* (*KmClipboardGetFn)(void* userdata);
typedef bool (*KmClipboardSetFn)(const char* text, void* userdata);

struct KmEngine {
    uint32_t       width;
    uint32_t       height;
    float          pixel_scale;
    uint64_t       seed;
    uint64_t       frame;
    double         elapsed;
    float          dt;
    bool           paused;
    bool           quit_requested;
    KmRng          rng;
    KmInputState   input;
    KmDrawList     draw;
    KmUiContext    ui;
    KmFramebuffer  fb;
    KmTextureStore textures;
    KmFontStore    fonts;
    KmAudioMixer   audio;
    SummaDron      world_state;

    KmEngineCallback on_update;
    KmEngineCallback on_draw;
    void*            callback_userdata;

    KmClipboardGetFn clipboard_get;
    KmClipboardSetFn clipboard_set;
    void*            clipboard_userdata;
};

bool km_engine_init(KmEngine* eng, uint32_t width, uint32_t height, uint64_t seed);
void km_engine_free(KmEngine* eng);
void km_engine_reset_seed(KmEngine* eng, uint64_t seed);
void km_engine_resize(KmEngine* eng, uint32_t width, uint32_t height);

void km_engine_begin_step(KmEngine* eng, float dt);
void km_engine_end_step(KmEngine* eng, bool rasterize);
bool km_engine_step(KmEngine* eng, float dt, bool rasterize);

void km_engine_inject_mouse(KmEngine* eng, float x, float y, int button, bool down);
void km_engine_inject_key(KmEngine* eng, int key, bool down);
void km_engine_inject_text(KmEngine* eng, const char* text);

bool             km_engine_set_state(KmEngine* eng, const char* key, SummaDron val);
const SummaDron* km_engine_get_state(const KmEngine* eng, const char* key);
char*            km_engine_snapshot_dron(const KmEngine* eng, bool pretty, size_t* out_len);
bool             km_engine_snapshot_png(KmEngine* eng, const char* path);

void  km_engine_set_clipboard_hooks(KmEngine* eng, KmClipboardGetFn get_fn, KmClipboardSetFn set_fn, void* userdata);
char* km_engine_clipboard_get(const KmEngine* eng);
bool  km_engine_clipboard_set(const KmEngine* eng, const char* text);

typedef struct {
    float  mouse_x;
    float  mouse_y;
    bool   mouse_down[KM_MOUSE_BUTTON_COUNT];
    bool   keys_down[KM_KEY_COUNT];
    char   text[KM_INPUT_TEXT_CAP];
    size_t text_len;
} KmReplayFrame;

void  km_engine_set_clipboard_hooks(KmEngine* eng, KmClipboardGetFn get_fn, KmClipboardSetFn set_fn, void* userdata);
char* km_engine_clipboard_get(const KmEngine* eng);
bool  km_engine_clipboard_set(const KmEngine* eng, const char* text);

typedef struct {
    uint64_t       seed;
    KmReplayFrame* frames;
    size_t         count;
    size_t         capacity;
} KmReplayLog;

void km_replay_init(KmReplayLog* log, uint64_t seed);
void km_replay_free(KmReplayLog* log);
bool km_replay_record_frame(KmReplayLog* log, const KmInputState* in);
void km_replay_apply_frame(const KmReplayLog* log, size_t idx, KmEngine* eng);
bool km_replay_save_dron(const KmReplayLog* log, const char* path);
bool km_replay_load_dron(KmReplayLog* log, const char* path);

#endif /* KOMODO_KM_ENGINE_H */
