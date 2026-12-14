#ifndef KOMODO_KM_ENGINE_H
#define KOMODO_KM_ENGINE_H

/*
 * komodo/km_engine.h — OpenWomb-inspired deterministic engine core & DRON state.
 */

#include <komodo/km_draw.h>
#include <komodo/km_raster.h>
#include <komodo/km_types.h>
#include <komodo/km_ui.h>
#include <summa/dron/dron.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct KmEngine KmEngine;

typedef void (*KmEngineCallback)(KmEngine* engine, float dt, void* userdata);

struct KmEngine {
    uint32_t      width;
    uint32_t      height;
    uint64_t      seed;
    uint64_t      frame;
    double        elapsed;
    float         dt;
    bool          paused;
    bool          quit_requested;
    KmRng         rng;
    KmInputState  input;
    KmDrawList    draw;
    KmUiContext   ui;
    KmFramebuffer fb;
    SummaDron     world_state;

    KmEngineCallback on_update;
    KmEngineCallback on_draw;
    void*            callback_userdata;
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

#endif /* KOMODO_KM_ENGINE_H */
