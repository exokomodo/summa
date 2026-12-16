#ifndef SUMMA_TEXTURE_H
#define SUMMA_TEXTURE_H

/*
 * summa/texture/texture.h — tileable C23 procedural PBR node-graph, seamless paint layer, baker & .tex.dron.
 * No external dependencies. C23.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/dron/dron.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_TEX_NODE_UNIFORM          = 0,
    SUMMA_TEX_NODE_VALUE_NOISE      = 1,
    SUMMA_TEX_NODE_PERLIN_NOISE     = 2,
    SUMMA_TEX_NODE_SIMPLEX_NOISE    = 3,
    SUMMA_TEX_NODE_FBM              = 4,
    SUMMA_TEX_NODE_RIDGED           = 5,
    SUMMA_TEX_NODE_TURBULENCE       = 6,
    SUMMA_TEX_NODE_WORLEY           = 7,
    SUMMA_TEX_NODE_BRICK            = 8,
    SUMMA_TEX_NODE_CHECKER          = 9,
    SUMMA_TEX_NODE_GRID             = 10,
    SUMMA_TEX_NODE_WAVE             = 11,
    SUMMA_TEX_NODE_GRADIENT         = 12,
    SUMMA_TEX_NODE_WARP             = 13,
    SUMMA_TEX_NODE_DIRECTIONAL_WARP = 14,
    SUMMA_TEX_NODE_BLUR             = 15,
    SUMMA_TEX_NODE_SHARPEN          = 16,
    SUMMA_TEX_NODE_LEVELS           = 17,
    SUMMA_TEX_NODE_CURVE            = 18,
    SUMMA_TEX_NODE_COLOR_RAMP       = 19,
    SUMMA_TEX_NODE_BLEND            = 20,
    SUMMA_TEX_NODE_HEIGHT_TO_NORMAL = 21,
    SUMMA_TEX_NODE_CURVATURE_AO     = 22,
} SummaTexNodeKind;

typedef enum {
    SUMMA_TEX_BLEND_MIX      = 0,
    SUMMA_TEX_BLEND_ADD      = 1,
    SUMMA_TEX_BLEND_MULTIPLY = 2,
    SUMMA_TEX_BLEND_SCREEN   = 3,
    SUMMA_TEX_BLEND_OVERLAY  = 4,
} SummaTexBlendOp;

typedef enum {
    SUMMA_TEX_CH_ALBEDO    = 0,
    SUMMA_TEX_CH_HEIGHT    = 1,
    SUMMA_TEX_CH_NORMAL    = 2,
    SUMMA_TEX_CH_ROUGHNESS = 3,
    SUMMA_TEX_CH_METALLIC  = 4,
    SUMMA_TEX_CH_AO        = 5,
    SUMMA_TEX_CH_EMISSIVE  = 6,
    SUMMA_TEX_CH_COUNT     = 7,
} SummaTexChannel;

typedef enum {
    SUMMA_TEX_PRIM_SPHERE   = 0,
    SUMMA_TEX_PRIM_CUBE     = 1,
    SUMMA_TEX_PRIM_CYLINDER = 2,
    SUMMA_TEX_PRIM_PLANE    = 3,
} SummaTexPreviewPrimitive;

enum {
    SUMMA_TEX_MAX_NODES = 64,
    SUMMA_TEX_MAX_STOPS = 6,
};

typedef struct {
    float pos;
    float r, g, b, a;
} SummaTexRampStop;

typedef struct {
    bool             active;
    SummaTexNodeKind kind;
    char             name[32];
    int32_t          inputs[2]; /* -1 if unconnected */
    uint32_t         seed;
    float            scale;
    float            detail; /* octaves / thickness / sharpness / blur radius */
    float            param_a;
    float            param_b;
    float            param_c;
    float            color[4];
    SummaTexBlendOp  blend_op;
    bool             use_scharr;
    SummaTexRampStop stops[SUMMA_TEX_MAX_STOPS];
    uint32_t         stop_count;

    float pos_x;
    float pos_y;

    /* Lazy cache */
    bool     dirty;
    uint32_t cache_w;
    uint32_t cache_h;
    float*   cache_rgba; /* cache_w * cache_h * 4 floats */
} SummaTexNode;

typedef struct {
    SummaTexNode nodes[SUMMA_TEX_MAX_NODES];
    size_t       node_count;
    int32_t      outputs[SUMMA_TEX_CH_COUNT]; /* node index or -1 */

    /* Seamless wrap-around paint layer over Albedo / Emissive boost */
    uint32_t paint_w;
    uint32_t paint_h;
    uint8_t* paint_rgba; /* RGBA8 */
    bool     paint_enabled;
    float    paint_opacity;
} SummaTexGraph;

typedef struct {
    uint32_t width;
    uint32_t height;
    uint8_t* channels[SUMMA_TEX_CH_COUNT]; /* RGBA8 buffers (NULL if empty, or valid for baked) */
} SummaTexBakeResult;

typedef bool (*SummaTexCancelFn)(void* userdata);

/* ── API ──────────────────────────────────────────────────────────────────── */

void    summa_texture_graph_init(SummaTexGraph* g);
void    summa_texture_graph_free(SummaTexGraph* g);
void    summa_texture_free_ptr(void* p);
int32_t summa_texture_add_node(SummaTexGraph* g, SummaTexNodeKind kind, const char* name, float x, float y);
bool    summa_texture_connect(SummaTexGraph* g, int32_t from_node, int32_t to_node, uint32_t input_slot);
void    summa_texture_mark_dirty(SummaTexGraph* g, int32_t node_idx);
void    summa_texture_load_preset_stone(SummaTexGraph* g);
void    summa_texture_load_preset_metal_plates(SummaTexGraph* g);

void summa_texture_paint_clear(SummaTexGraph* g);
void summa_texture_paint_dab(
    SummaTexGraph* g, float u, float v, float radius_uv, uint8_t r, uint8_t gr, uint8_t b, uint8_t a, bool eraser);

bool summa_texture_eval_node(
    SummaTexGraph* g, int32_t node_idx, uint32_t w, uint32_t h, SummaTexCancelFn cancel_fn, void* cancel_ud);

bool summa_texture_bake(SummaTexGraph*      g,
                        uint32_t            width,
                        uint32_t            height,
                        SummaTexBakeResult* out_bake,
                        SummaTexCancelFn    cancel_fn,
                        void*               cancel_ud);
void summa_texture_bake_free(SummaTexBakeResult* bake);

bool summa_texture_render_3x3(const SummaTexBakeResult* bake, SummaTexChannel ch, uint8_t* out_rgba_3w_3h);
bool summa_texture_render_lit_preview(const SummaTexBakeResult* bake,
                                      SummaTexPreviewPrimitive  prim,
                                      float                     yaw,
                                      float                     pitch,
                                      uint32_t                  out_w,
                                      uint32_t                  out_h,
                                      uint8_t*                  out_rgba);

const char* summa_texture_channel_name(SummaTexChannel ch);
const char* summa_texture_node_kind_name(SummaTexNodeKind kind);

bool summa_texture_to_dron_text(const SummaTexGraph* g, bool pretty, char** out_text, size_t* out_len);
bool summa_texture_from_dron_text(const char* text, SummaTexGraph* out_g, char* err_buf, size_t err_cap);

#ifdef __cplusplus
}
#endif

#endif /* SUMMA_TEXTURE_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_TEXTURE_IMPLEMENTATION
#ifndef SUMMA_TEXTURE_IMPLEMENTATION_ONCE
#define SUMMA_TEXTURE_IMPLEMENTATION_ONCE

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static float summa_tex__clampf(float x, float lo, float hi) {
    return x < lo ? lo : (x > hi ? hi : x);
}

static uint32_t summa_tex__hash2i(int32_t x, int32_t y, uint32_t seed) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + seed * 1442695041u;
    h          = (h ^ (h >> 13u)) * 1274126177u;
    return h ^ (h >> 16u);
}

static float summa_tex__hash2f(int32_t x, int32_t y, uint32_t seed) {
    return (float)(summa_tex__hash2i(x, y, seed) & 0x00FFFFFFu) / 16777215.0f;
}

static int32_t summa_tex__pmod(int32_t a, int32_t p) {
    if (p <= 0)
        return 0;
    int32_t r = a % p;
    return r < 0 ? r + p : r;
}

static float summa_tex__fade(float t) {
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

static float summa_tex__lerp(float a, float b, float t) {
    return a + (b - a) * t;
}

static float summa_tex__periodic_value(float u, float v, int32_t period, uint32_t seed) {
    float   x   = u * (float)period;
    float   y   = v * (float)period;
    int32_t x0  = (int32_t)floorf(x);
    int32_t y0  = (int32_t)floorf(y);
    float   fx  = summa_tex__fade(x - (float)x0);
    float   fy  = summa_tex__fade(y - (float)y0);
    int32_t ix0 = summa_tex__pmod(x0, period), ix1 = summa_tex__pmod(x0 + 1, period);
    int32_t iy0 = summa_tex__pmod(y0, period), iy1 = summa_tex__pmod(y0 + 1, period);
    float   n00 = summa_tex__hash2f(ix0, iy0, seed);
    float   n10 = summa_tex__hash2f(ix1, iy0, seed);
    float   n01 = summa_tex__hash2f(ix0, iy1, seed);
    float   n11 = summa_tex__hash2f(ix1, iy1, seed);
    return summa_tex__lerp(summa_tex__lerp(n00, n10, fx), summa_tex__lerp(n01, n11, fx), fy);
}

static float summa_tex__grad_dot(int32_t ix, int32_t iy, float dx, float dy, uint32_t seed) {
    static const float GX[8] = {1.0f, -1.0f, 1.0f, -1.0f, 1.0f, -1.0f, 0.0f, 0.0f};
    static const float GY[8] = {1.0f, 1.0f, -1.0f, -1.0f, 0.0f, 0.0f, 1.0f, -1.0f};
    uint32_t           h     = summa_tex__hash2i(ix, iy, seed) & 7u;
    return GX[h] * dx + GY[h] * dy;
}

static float summa_tex__periodic_perlin(float u, float v, int32_t period, uint32_t seed) {
    float   x   = u * (float)period;
    float   y   = v * (float)period;
    int32_t x0  = (int32_t)floorf(x);
    int32_t y0  = (int32_t)floorf(y);
    float   fx  = x - (float)x0;
    float   fy  = y - (float)y0;
    float   tx  = summa_tex__fade(fx);
    float   ty  = summa_tex__fade(fy);
    int32_t ix0 = summa_tex__pmod(x0, period), ix1 = summa_tex__pmod(x0 + 1, period);
    int32_t iy0 = summa_tex__pmod(y0, period), iy1 = summa_tex__pmod(y0 + 1, period);
    float   n00 = summa_tex__grad_dot(ix0, iy0, fx, fy, seed);
    float   n10 = summa_tex__grad_dot(ix1, iy0, fx - 1.0f, fy, seed);
    float   n01 = summa_tex__grad_dot(ix0, iy1, fx, fy - 1.0f, seed);
    float   n11 = summa_tex__grad_dot(ix1, iy1, fx - 1.0f, fy - 1.0f, seed);
    float   val = summa_tex__lerp(summa_tex__lerp(n00, n10, tx), summa_tex__lerp(n01, n11, tx), ty);
    return summa_tex__clampf(val * 0.5f + 0.5f, 0.0f, 1.0f);
}

/* Periodic triangular/simplex-like 2D tileable gradient lattice */
static float summa_tex__periodic_simplex(float u, float v, int32_t period, uint32_t seed) {
    int32_t p2 = period < 2 ? 2 : period;
    if (p2 & 1)
        p2++;
    float a = summa_tex__periodic_perlin(u, v, p2, seed);
    float b = summa_tex__periodic_perlin(u + 0.5f / (float)p2, v + 0.5f / (float)p2, p2, seed ^ 0xA511E9B3u);
    return summa_tex__clampf(0.55f * a + 0.45f * b, 0.0f, 1.0f);
}

static float summa_tex__periodic_worley(float u, float v, int32_t period, uint32_t seed, float mode_mix) {
    float   x  = u * (float)period;
    float   y  = v * (float)period;
    int32_t cx = (int32_t)floorf(x);
    int32_t cy = (int32_t)floorf(y);
    float   f1 = 99.0f;
    float   f2 = 99.0f;
    for (int32_t oy = -1; oy <= 1; ++oy) {
        for (int32_t ox = -1; ox <= 1; ++ox) {
            int32_t px = cx + ox;
            int32_t py = cy + oy;
            int32_t wx = summa_tex__pmod(px, period);
            int32_t wy = summa_tex__pmod(py, period);
            float   jx = (float)px + summa_tex__hash2f(wx, wy, seed) * 0.85f + 0.075f;
            float   jy = (float)py + summa_tex__hash2f(wx, wy, seed ^ 0x51F7A321u) * 0.85f + 0.075f;
            float   d  = sqrtf((jx - x) * (jx - x) + (jy - y) * (jy - y));
            if (d < f1) {
                f2 = f1;
                f1 = d;
            } else if (d < f2) {
                f2 = d;
            }
        }
    }
    float d1 = summa_tex__clampf(f1, 0.0f, 1.0f);
    float d2 = summa_tex__clampf(f2 - f1, 0.0f, 1.0f);
    return summa_tex__lerp(d1, d2, summa_tex__clampf(mode_mix, 0.0f, 1.0f));
}

static void summa_tex__sample_wrapped(const float* buf, uint32_t w, uint32_t h, float u, float v, float out[4]) {
    float        fu  = u - floorf(u);
    float        fv  = v - floorf(v);
    float        sx  = fu * (float)w - 0.5f;
    float        sy  = fv * (float)h - 0.5f;
    int          x0  = (int)floorf(sx);
    int          y0  = (int)floorf(sy);
    float        tx  = sx - (float)x0;
    float        ty  = sy - (float)y0;
    int          ix0 = summa_tex__pmod(x0, (int32_t)w), ix1 = summa_tex__pmod(x0 + 1, (int32_t)w);
    int          iy0 = summa_tex__pmod(y0, (int32_t)h), iy1 = summa_tex__pmod(y0 + 1, (int32_t)h);
    const float* p00 = buf + ((size_t)iy0 * w + (size_t)ix0) * 4u;
    const float* p10 = buf + ((size_t)iy0 * w + (size_t)ix1) * 4u;
    const float* p01 = buf + ((size_t)iy1 * w + (size_t)ix0) * 4u;
    const float* p11 = buf + ((size_t)iy1 * w + (size_t)ix1) * 4u;
    for (int c = 0; c < 4; ++c) {
        out[c] = summa_tex__lerp(summa_tex__lerp(p00[c], p10[c], tx), summa_tex__lerp(p01[c], p11[c], tx), ty);
    }
}

void summa_texture_free_ptr(void* p) {
    free(p);
}

void summa_texture_graph_init(SummaTexGraph* g) {
    if (!g)
        return;
    memset(g, 0, sizeof(*g));
    for (int i = 0; i < SUMMA_TEX_CH_COUNT; ++i)
        g->outputs[i] = -1;
    g->paint_w       = 128u;
    g->paint_h       = 128u;
    g->paint_rgba    = calloc((size_t)g->paint_w * g->paint_h, 4u);
    g->paint_enabled = true;
    g->paint_opacity = 1.0f;
}

void summa_texture_graph_free(SummaTexGraph* g) {
    if (!g)
        return;
    for (size_t i = 0; i < SUMMA_TEX_MAX_NODES; ++i)
        free(g->nodes[i].cache_rgba);
    free(g->paint_rgba);
    memset(g, 0, sizeof(*g));
}

int32_t summa_texture_add_node(SummaTexGraph* g, SummaTexNodeKind kind, const char* name, float x, float y) {
    if (!g || g->node_count >= SUMMA_TEX_MAX_NODES)
        return -1;
    int32_t       idx = (int32_t)g->node_count++;
    SummaTexNode* n   = &g->nodes[idx];
    memset(n, 0, sizeof(*n));
    n->active     = true;
    n->kind       = kind;
    n->inputs[0]  = -1;
    n->inputs[1]  = -1;
    n->seed       = 1337u + (uint32_t)idx * 97u;
    n->scale      = 4.0f;
    n->detail     = 4.0f;
    n->param_a    = 0.5f;
    n->param_b    = 1.0f;
    n->param_c    = 0.0f;
    n->color[0]   = 0.8f;
    n->color[1]   = 0.8f;
    n->color[2]   = 0.8f;
    n->color[3]   = 1.0f;
    n->stop_count = 2u;
    n->stops[0]   = (SummaTexRampStop){0.0f, 0.12f, 0.14f, 0.16f, 1.0f};
    n->stops[1]   = (SummaTexRampStop){1.0f, 0.86f, 0.84f, 0.80f, 1.0f};
    n->pos_x      = x;
    n->pos_y      = y;
    n->dirty      = true;
    if (name && *name)
        snprintf(n->name, sizeof(n->name), "%.31s", name);
    else
        snprintf(n->name, sizeof(n->name), "%.31s", summa_texture_node_kind_name(kind));
    return idx;
}

void summa_texture_mark_dirty(SummaTexGraph* g, int32_t node_idx) {
    if (!g || node_idx < 0 || (size_t)node_idx >= g->node_count)
        return;
    bool queue[SUMMA_TEX_MAX_NODES] = {false};
    queue[node_idx]                 = true;
    g->nodes[node_idx].dirty        = true;
    bool changed                    = true;
    while (changed) {
        changed = false;
        for (size_t i = 0; i < g->node_count; ++i) {
            if (!g->nodes[i].active || g->nodes[i].dirty)
                continue;
            int32_t in0 = g->nodes[i].inputs[0];
            int32_t in1 = g->nodes[i].inputs[1];
            if ((in0 >= 0 && (size_t)in0 < g->node_count && queue[in0]) ||
                (in1 >= 0 && (size_t)in1 < g->node_count && queue[in1])) {
                g->nodes[i].dirty = true;
                queue[i]          = true;
                changed           = true;
            }
        }
    }
}

bool summa_texture_connect(SummaTexGraph* g, int32_t from_node, int32_t to_node, uint32_t input_slot) {
    if (!g || from_node < 0 || to_node < 0 || from_node == to_node || input_slot > 1u)
        return false;
    if ((size_t)from_node >= g->node_count || (size_t)to_node >= g->node_count)
        return false;
    g->nodes[to_node].inputs[input_slot] = from_node;
    summa_texture_mark_dirty(g, to_node);
    return true;
}

void summa_texture_load_preset_stone(SummaTexGraph* g) {
    if (!g)
        return;
    for (size_t i = 0; i < SUMMA_TEX_MAX_NODES; ++i)
        free(g->nodes[i].cache_rgba);
    memset(g->nodes, 0, sizeof(g->nodes));
    g->node_count = 0u;
    for (int i = 0; i < SUMMA_TEX_CH_COUNT; ++i)
        g->outputs[i] = -1;

    int32_t n_worley           = summa_texture_add_node(g, SUMMA_TEX_NODE_WORLEY, "CobbleCells", 40, 40);
    g->nodes[n_worley].scale   = 4.0f;
    g->nodes[n_worley].param_a = 0.75f; /* cell borders */

    int32_t n_fbm          = summa_texture_add_node(g, SUMMA_TEX_NODE_FBM, "GrainFBM", 40, 140);
    g->nodes[n_fbm].scale  = 6.0f;
    g->nodes[n_fbm].detail = 4.0f;

    int32_t n_height            = summa_texture_add_node(g, SUMMA_TEX_NODE_BLEND, "StoneHeight", 210, 80);
    g->nodes[n_height].blend_op = SUMMA_TEX_BLEND_MIX;
    g->nodes[n_height].param_a  = 0.35f;
    summa_texture_connect(g, n_worley, n_height, 0u);
    summa_texture_connect(g, n_fbm, n_height, 1u);

    int32_t n_albedo              = summa_texture_add_node(g, SUMMA_TEX_NODE_COLOR_RAMP, "StoneAlbedo", 380, 40);
    g->nodes[n_albedo].stop_count = 3u;
    g->nodes[n_albedo].stops[0]   = (SummaTexRampStop){0.0f, 0.14f, 0.13f, 0.13f, 1.0f};
    g->nodes[n_albedo].stops[1]   = (SummaTexRampStop){0.45f, 0.44f, 0.43f, 0.40f, 1.0f};
    g->nodes[n_albedo].stops[2]   = (SummaTexRampStop){1.0f, 0.72f, 0.70f, 0.64f, 1.0f};
    summa_texture_connect(g, n_height, n_albedo, 0u);

    int32_t n_normal           = summa_texture_add_node(g, SUMMA_TEX_NODE_HEIGHT_TO_NORMAL, "StoneNormal", 380, 140);
    g->nodes[n_normal].param_a = 4.5f;
    g->nodes[n_normal].use_scharr = true;
    summa_texture_connect(g, n_height, n_normal, 0u);

    int32_t n_rough           = summa_texture_add_node(g, SUMMA_TEX_NODE_LEVELS, "StoneRough", 380, 240);
    g->nodes[n_rough].param_a = 0.2f;
    g->nodes[n_rough].param_b = 0.85f;
    g->nodes[n_rough].param_c = 1.1f;
    summa_texture_connect(g, n_height, n_rough, 0u);

    int32_t n_metal            = summa_texture_add_node(g, SUMMA_TEX_NODE_UNIFORM, "NonMetal", 210, 260);
    g->nodes[n_metal].color[0] = g->nodes[n_metal].color[1] = g->nodes[n_metal].color[2] = 0.04f;

    int32_t n_ao           = summa_texture_add_node(g, SUMMA_TEX_NODE_CURVATURE_AO, "StoneAO", 380, 320);
    g->nodes[n_ao].param_a = 2.0f;
    summa_texture_connect(g, n_height, n_ao, 0u);

    int32_t n_emit            = summa_texture_add_node(g, SUMMA_TEX_NODE_UNIFORM, "ZeroEmit", 210, 340);
    g->nodes[n_emit].color[0] = g->nodes[n_emit].color[1] = g->nodes[n_emit].color[2] = 0.0f;

    g->outputs[SUMMA_TEX_CH_ALBEDO]    = n_albedo;
    g->outputs[SUMMA_TEX_CH_HEIGHT]    = n_height;
    g->outputs[SUMMA_TEX_CH_NORMAL]    = n_normal;
    g->outputs[SUMMA_TEX_CH_ROUGHNESS] = n_rough;
    g->outputs[SUMMA_TEX_CH_METALLIC]  = n_metal;
    g->outputs[SUMMA_TEX_CH_AO]        = n_ao;
    g->outputs[SUMMA_TEX_CH_EMISSIVE]  = n_emit;
}

void summa_texture_load_preset_metal_plates(SummaTexGraph* g) {
    if (!g)
        return;
    for (size_t i = 0; i < SUMMA_TEX_MAX_NODES; ++i)
        free(g->nodes[i].cache_rgba);
    memset(g->nodes, 0, sizeof(g->nodes));
    g->node_count = 0u;
    for (int i = 0; i < SUMMA_TEX_CH_COUNT; ++i)
        g->outputs[i] = -1;

    int32_t n_brick           = summa_texture_add_node(g, SUMMA_TEX_NODE_BRICK, "Plates", 40, 40);
    g->nodes[n_brick].scale   = 4.0f;
    g->nodes[n_brick].param_a = 0.06f;

    int32_t n_noise          = summa_texture_add_node(g, SUMMA_TEX_NODE_RIDGED, "Scratches", 40, 140);
    g->nodes[n_noise].scale  = 8.0f;
    g->nodes[n_noise].detail = 3.0f;

    int32_t n_height            = summa_texture_add_node(g, SUMMA_TEX_NODE_BLEND, "PlateHeight", 210, 80);
    g->nodes[n_height].blend_op = SUMMA_TEX_BLEND_MIX;
    g->nodes[n_height].param_a  = 0.25f;
    summa_texture_connect(g, n_brick, n_height, 0u);
    summa_texture_connect(g, n_noise, n_height, 1u);

    int32_t n_albedo              = summa_texture_add_node(g, SUMMA_TEX_NODE_COLOR_RAMP, "SteelRamp", 380, 40);
    g->nodes[n_albedo].stop_count = 2u;
    g->nodes[n_albedo].stops[0]   = (SummaTexRampStop){0.0f, 0.16f, 0.19f, 0.24f, 1.0f};
    g->nodes[n_albedo].stops[1]   = (SummaTexRampStop){1.0f, 0.62f, 0.67f, 0.74f, 1.0f};
    summa_texture_connect(g, n_height, n_albedo, 0u);

    int32_t n_normal           = summa_texture_add_node(g, SUMMA_TEX_NODE_HEIGHT_TO_NORMAL, "PlateNormal", 380, 140);
    g->nodes[n_normal].param_a = 5.0f;
    g->nodes[n_normal].use_scharr = true;
    summa_texture_connect(g, n_height, n_normal, 0u);

    int32_t n_rough            = summa_texture_add_node(g, SUMMA_TEX_NODE_UNIFORM, "SteelRough", 210, 220);
    g->nodes[n_rough].color[0] = g->nodes[n_rough].color[1] = g->nodes[n_rough].color[2] = 0.28f;

    int32_t n_metal            = summa_texture_add_node(g, SUMMA_TEX_NODE_UNIFORM, "SteelMetal", 210, 300);
    g->nodes[n_metal].color[0] = g->nodes[n_metal].color[1] = g->nodes[n_metal].color[2] = 0.92f;

    int32_t n_ao           = summa_texture_add_node(g, SUMMA_TEX_NODE_CURVATURE_AO, "PlateAO", 380, 260);
    g->nodes[n_ao].param_a = 1.6f;
    summa_texture_connect(g, n_height, n_ao, 0u);

    int32_t n_emit            = summa_texture_add_node(g, SUMMA_TEX_NODE_UNIFORM, "ZeroEmit", 210, 360);
    g->nodes[n_emit].color[0] = g->nodes[n_emit].color[1] = g->nodes[n_emit].color[2] = 0.0f;

    g->outputs[SUMMA_TEX_CH_ALBEDO]    = n_albedo;
    g->outputs[SUMMA_TEX_CH_HEIGHT]    = n_height;
    g->outputs[SUMMA_TEX_CH_NORMAL]    = n_normal;
    g->outputs[SUMMA_TEX_CH_ROUGHNESS] = n_rough;
    g->outputs[SUMMA_TEX_CH_METALLIC]  = n_metal;
    g->outputs[SUMMA_TEX_CH_AO]        = n_ao;
    g->outputs[SUMMA_TEX_CH_EMISSIVE]  = n_emit;
}

void summa_texture_paint_clear(SummaTexGraph* g) {
    if (!g || !g->paint_rgba)
        return;
    memset(g->paint_rgba, 0, (size_t)g->paint_w * g->paint_h * 4u);
}

void summa_texture_paint_dab(
    SummaTexGraph* g, float u, float v, float radius_uv, uint8_t r, uint8_t gr, uint8_t b, uint8_t a, bool eraser) {
    if (!g || !g->paint_rgba || g->paint_w == 0u || g->paint_h == 0u)
        return;
    int32_t pw  = (int32_t)g->paint_w;
    int32_t ph  = (int32_t)g->paint_h;
    int32_t cx  = (int32_t)((u - floorf(u)) * (float)pw);
    int32_t cy  = (int32_t)((v - floorf(v)) * (float)ph);
    int32_t rad = (int32_t)(radius_uv * (float)pw);
    if (rad < 1)
        rad = 1;
    for (int32_t dy = -rad; dy <= rad; ++dy) {
        for (int32_t dx = -rad; dx <= rad; ++dx) {
            float dist2 = (float)(dx * dx + dy * dy) / (float)(rad * rad + 1);
            if (dist2 > 1.0f)
                continue;
            int32_t  wx = summa_tex__pmod(cx + dx, pw);
            int32_t  wy = summa_tex__pmod(cy + dy, ph);
            uint8_t* p  = g->paint_rgba + ((size_t)wy * g->paint_w + (size_t)wx) * 4u;
            if (eraser) {
                p[0] = p[1] = p[2] = p[3] = 0u;
            } else {
                float w = (1.0f - sqrtf(dist2)) * ((float)a / 255.0f);
                if (w > 0.0f) {
                    p[0]       = (uint8_t)summa_tex__lerp((float)p[0], (float)r, w);
                    p[1]       = (uint8_t)summa_tex__lerp((float)p[1], (float)gr, w);
                    p[2]       = (uint8_t)summa_tex__lerp((float)p[2], (float)b, w);
                    uint8_t na = (uint8_t)summa_tex__clampf((float)p[3] + w * 255.0f, 0.0f, 255.0f);
                    p[3]       = na;
                }
            }
        }
    }
}

static bool summa_tex__eval_depth(
    SummaTexGraph* g, int32_t idx, uint32_t w, uint32_t h, int depth, SummaTexCancelFn cancel_fn, void* cancel_ud) {
    if (!g || idx < 0 || (size_t)idx >= g->node_count || depth > 32)
        return false;
    SummaTexNode* n = &g->nodes[idx];
    if (!n->active)
        return false;
    if (!n->dirty && n->cache_rgba && n->cache_w == w && n->cache_h == h)
        return true;
    if (cancel_fn && cancel_fn(cancel_ud))
        return false;

    const float* in0 = nullptr;
    const float* in1 = nullptr;
    if (n->inputs[0] >= 0) {
        if (!summa_tex__eval_depth(g, n->inputs[0], w, h, depth + 1, cancel_fn, cancel_ud))
            return false;
        in0 = g->nodes[n->inputs[0]].cache_rgba;
    }
    if (n->inputs[1] >= 0) {
        if (!summa_tex__eval_depth(g, n->inputs[1], w, h, depth + 1, cancel_fn, cancel_ud))
            return false;
        in1 = g->nodes[n->inputs[1]].cache_rgba;
    }

    size_t px_n = (size_t)w * (size_t)h;
    if (n->cache_w != w || n->cache_h != h || !n->cache_rgba) {
        float* buf = realloc(n->cache_rgba, px_n * 4u * sizeof(float));
        if (!buf)
            return false;
        n->cache_rgba = buf;
        n->cache_w    = w;
        n->cache_h    = h;
    }

    int32_t period = (int32_t)floorf(n->scale < 1.0f ? 1.0f : n->scale);
    int     octs   = (int)floorf(n->detail < 1.0f ? 1.0f : (n->detail > 6.0f ? 6.0f : n->detail));

    for (uint32_t y = 0; y < h; ++y) {
        if ((y & 63u) == 0u && cancel_fn && cancel_fn(cancel_ud))
            return false;
        float v = ((float)y + 0.5f) / (float)h;
        for (uint32_t x = 0; x < w; ++x) {
            float  u   = ((float)x + 0.5f) / (float)w;
            float* out = n->cache_rgba + ((size_t)y * w + x) * 4u;
            float  r = 0.0f, gg = 0.0f, b = 0.0f, a = 1.0f;

            switch (n->kind) {
            case SUMMA_TEX_NODE_UNIFORM:
                r  = n->color[0];
                gg = n->color[1];
                b  = n->color[2];
                a  = n->color[3];
                break;
            case SUMMA_TEX_NODE_VALUE_NOISE:
                r = gg = b = summa_tex__periodic_value(u, v, period, n->seed);
                break;
            case SUMMA_TEX_NODE_PERLIN_NOISE:
                r = gg = b = summa_tex__periodic_perlin(u, v, period, n->seed);
                break;
            case SUMMA_TEX_NODE_SIMPLEX_NOISE:
                r = gg = b = summa_tex__periodic_simplex(u, v, period, n->seed);
                break;
            case SUMMA_TEX_NODE_FBM:
            case SUMMA_TEX_NODE_RIDGED:
            case SUMMA_TEX_NODE_TURBULENCE: {
                float   sum = 0.0f, amp = 0.5f, norm = 0.0f;
                int32_t p = period;
                for (int o = 0; o < octs; ++o) {
                    float s = summa_tex__periodic_perlin(u, v, p, n->seed + (uint32_t)o * 31u);
                    if (n->kind == SUMMA_TEX_NODE_RIDGED)
                        s = 1.0f - fabsf(s * 2.0f - 1.0f);
                    else if (n->kind == SUMMA_TEX_NODE_TURBULENCE)
                        s = fabsf(s * 2.0f - 1.0f);
                    sum += s * amp;
                    norm += amp;
                    amp *= 0.5f;
                    p *= 2;
                }
                r = gg = b = norm > 0.0f ? summa_tex__clampf(sum / norm, 0.0f, 1.0f) : 0.0f;
                break;
            }
            case SUMMA_TEX_NODE_WORLEY:
                r = gg = b = summa_tex__periodic_worley(u, v, period, n->seed, n->param_a);
                break;
            case SUMMA_TEX_NODE_BRICK: {
                float gap    = n->param_a > 0.01f ? n->param_a : 0.06f;
                float ry     = v * (float)period;
                int   row    = (int)floorf(ry);
                float fy     = ry - (float)row;
                float rx     = u * (float)period + ((row & 1) ? 0.5f : 0.0f);
                float fx     = rx - floorf(rx);
                bool  mortar = fx < gap || fy < gap;
                float jv     = 0.72f + 0.25f * summa_tex__hash2f((int32_t)floorf(rx), row, n->seed);
                r = gg = b = mortar ? 0.12f : jv;
                break;
            }
            case SUMMA_TEX_NODE_CHECKER: {
                int cx = (int)floorf(u * (float)period);
                int cy = (int)floorf(v * (float)period);
                r = gg = b = ((cx + cy) & 1) ? 0.88f : 0.14f;
                break;
            }
            case SUMMA_TEX_NODE_GRID: {
                float gw = n->param_a > 0.01f ? n->param_a : 0.08f;
                float gx = u * (float)period - floorf(u * (float)period);
                float gy = v * (float)period - floorf(v * (float)period);
                r = gg = b = (gx < gw || gy < gw) ? 0.9f : 0.12f;
                break;
            }
            case SUMMA_TEX_NODE_WAVE: {
                float t = 0.5f + 0.5f * sinf((u * (float)period + n->param_a * v) * 6.2831853f);
                r = gg = b = t;
                break;
            }
            case SUMMA_TEX_NODE_GRADIENT:
                r = gg = b = summa_tex__clampf(0.5f + 0.5f * cosf(u * 6.2831853f * n->param_a), 0.0f, 1.0f);
                break;
            case SUMMA_TEX_NODE_WARP:
            case SUMMA_TEX_NODE_DIRECTIONAL_WARP: {
                if (in0) {
                    float d[4] = {0.5f, 0.5f, 0.5f, 1.0f};
                    if (in1)
                        summa_tex__sample_wrapped(in1, w, h, u, v, d);
                    float strength = n->param_a * 0.25f;
                    float nu       = u + (d[0] - 0.5f) * strength;
                    float nv = v + ((n->kind == SUMMA_TEX_NODE_DIRECTIONAL_WARP ? 0.0f : (d[1] - 0.5f)) * strength);
                    float s[4];
                    summa_tex__sample_wrapped(in0, w, h, nu, nv, s);
                    r  = s[0];
                    gg = s[1];
                    b  = s[2];
                    a  = s[3];
                }
                break;
            }
            case SUMMA_TEX_NODE_BLUR:
            case SUMMA_TEX_NODE_SHARPEN: {
                if (in0) {
                    float du = 1.0f / (float)w;
                    float dv = 1.0f / (float)h;
                    float c0[4], c1[4], c2[4], c3[4], c4[4];
                    summa_tex__sample_wrapped(in0, w, h, u, v, c0);
                    summa_tex__sample_wrapped(in0, w, h, u - du, v, c1);
                    summa_tex__sample_wrapped(in0, w, h, u + du, v, c2);
                    summa_tex__sample_wrapped(in0, w, h, u, v - dv, c3);
                    summa_tex__sample_wrapped(in0, w, h, u, v + dv, c4);
                    if (n->kind == SUMMA_TEX_NODE_BLUR) {
                        r  = 0.2f * (c0[0] + c1[0] + c2[0] + c3[0] + c4[0]);
                        gg = 0.2f * (c0[1] + c1[1] + c2[1] + c3[1] + c4[1]);
                        b  = 0.2f * (c0[2] + c1[2] + c2[2] + c3[2] + c4[2]);
                    } else {
                        float amt = n->param_a > 0.0f ? n->param_a : 0.6f;
                        r         = summa_tex__clampf(
                            c0[0] * (1.0f + 4.0f * amt) - amt * (c1[0] + c2[0] + c3[0] + c4[0]), 0.0f, 1.0f);
                        gg = summa_tex__clampf(
                            c0[1] * (1.0f + 4.0f * amt) - amt * (c1[1] + c2[1] + c3[1] + c4[1]), 0.0f, 1.0f);
                        b = summa_tex__clampf(
                            c0[2] * (1.0f + 4.0f * amt) - amt * (c1[2] + c2[2] + c3[2] + c4[2]), 0.0f, 1.0f);
                    }
                    a = c0[3];
                }
                break;
            }
            case SUMMA_TEX_NODE_LEVELS:
            case SUMMA_TEX_NODE_CURVE: {
                if (in0) {
                    const float* s  = in0 + ((size_t)y * w + x) * 4u;
                    float        lo = n->param_a;
                    float        hi = n->param_b > lo + 0.01f ? n->param_b : 1.0f;
                    float        gm = n->param_c > 0.1f ? n->param_c : 1.0f;
                    r               = powf(summa_tex__clampf((s[0] - lo) / (hi - lo), 0.0f, 1.0f), gm);
                    gg              = powf(summa_tex__clampf((s[1] - lo) / (hi - lo), 0.0f, 1.0f), gm);
                    b               = powf(summa_tex__clampf((s[2] - lo) / (hi - lo), 0.0f, 1.0f), gm);
                    a               = s[3];
                }
                break;
            }
            case SUMMA_TEX_NODE_COLOR_RAMP: {
                float lum = 0.5f;
                if (in0) {
                    const float* s = in0 + ((size_t)y * w + x) * 4u;
                    lum            = summa_tex__clampf(0.299f * s[0] + 0.587f * s[1] + 0.114f * s[2], 0.0f, 1.0f);
                }
                uint32_t sc = n->stop_count > 0u ? n->stop_count : 1u;
                if (lum <= n->stops[0].pos) {
                    r  = n->stops[0].r;
                    gg = n->stops[0].g;
                    b  = n->stops[0].b;
                    a  = n->stops[0].a;
                } else {
                    r  = n->stops[sc - 1u].r;
                    gg = n->stops[sc - 1u].g;
                    b  = n->stops[sc - 1u].b;
                    a  = n->stops[sc - 1u].a;
                    for (uint32_t s = 0; s + 1u < sc; ++s) {
                        if (lum >= n->stops[s].pos && lum <= n->stops[s + 1u].pos) {
                            float span = n->stops[s + 1u].pos - n->stops[s].pos;
                            float t    = span > 1e-5f ? (lum - n->stops[s].pos) / span : 0.0f;
                            r          = summa_tex__lerp(n->stops[s].r, n->stops[s + 1u].r, t);
                            gg         = summa_tex__lerp(n->stops[s].g, n->stops[s + 1u].g, t);
                            b          = summa_tex__lerp(n->stops[s].b, n->stops[s + 1u].b, t);
                            a          = summa_tex__lerp(n->stops[s].a, n->stops[s + 1u].a, t);
                            break;
                        }
                    }
                }
                break;
            }
            case SUMMA_TEX_NODE_BLEND: {
                const float* s0 = in0 ? (in0 + ((size_t)y * w + x) * 4u) : nullptr;
                const float* s1 = in1 ? (in1 + ((size_t)y * w + x) * 4u) : nullptr;
                float        ar = s0 ? s0[0] : 0.0f, ag = s0 ? s0[1] : 0.0f, ab = s0 ? s0[2] : 0.0f;
                float        br = s1 ? s1[0] : 0.0f, bg = s1 ? s1[1] : 0.0f, bb = s1 ? s1[2] : 0.0f;
                float        t = summa_tex__clampf(n->param_a, 0.0f, 1.0f);
                if (n->blend_op == SUMMA_TEX_BLEND_ADD) {
                    r  = summa_tex__clampf(ar + br * t, 0.0f, 1.0f);
                    gg = summa_tex__clampf(ag + bg * t, 0.0f, 1.0f);
                    b  = summa_tex__clampf(ab + bb * t, 0.0f, 1.0f);
                } else if (n->blend_op == SUMMA_TEX_BLEND_MULTIPLY) {
                    r  = summa_tex__lerp(ar, ar * br, t);
                    gg = summa_tex__lerp(ag, ag * bg, t);
                    b  = summa_tex__lerp(ab, ab * bb, t);
                } else if (n->blend_op == SUMMA_TEX_BLEND_SCREEN) {
                    r  = summa_tex__lerp(ar, 1.0f - (1.0f - ar) * (1.0f - br), t);
                    gg = summa_tex__lerp(ag, 1.0f - (1.0f - ag) * (1.0f - bg), t);
                    b  = summa_tex__lerp(ab, 1.0f - (1.0f - ab) * (1.0f - bb), t);
                } else {
                    r  = summa_tex__lerp(ar, br, t);
                    gg = summa_tex__lerp(ag, bg, t);
                    b  = summa_tex__lerp(ab, bb, t);
                }
                break;
            }
            case SUMMA_TEX_NODE_HEIGHT_TO_NORMAL: {
                if (in0) {
                    float du = 1.0f / (float)w;
                    float dv = 1.0f / (float)h;
                    float h_l[4], h_r[4], h_u[4], h_d[4], h_ul[4], h_ur[4], h_dl[4], h_dr[4];
                    summa_tex__sample_wrapped(in0, w, h, u - du, v, h_l);
                    summa_tex__sample_wrapped(in0, w, h, u + du, v, h_r);
                    summa_tex__sample_wrapped(in0, w, h, u, v - dv, h_u);
                    summa_tex__sample_wrapped(in0, w, h, u, v + dv, h_d);
                    summa_tex__sample_wrapped(in0, w, h, u - du, v - dv, h_ul);
                    summa_tex__sample_wrapped(in0, w, h, u + du, v - dv, h_ur);
                    summa_tex__sample_wrapped(in0, w, h, u - du, v + dv, h_dl);
                    summa_tex__sample_wrapped(in0, w, h, u + du, v + dv, h_dr);
                    float k1  = n->use_scharr ? 10.0f : 2.0f;
                    float k2  = n->use_scharr ? 3.0f : 1.0f;
                    float dx  = (h_r[0] - h_l[0]) * k1 + (h_ur[0] + h_dr[0] - h_ul[0] - h_dl[0]) * k2;
                    float dy  = (h_d[0] - h_u[0]) * k1 + (h_dl[0] + h_dr[0] - h_ul[0] - h_ur[0]) * k2;
                    float str = (n->param_a > 0.1f ? n->param_a : 2.5f) / (k1 + 2.0f * k2);
                    float nx  = -dx * str;
                    float ny  = -dy * str;
                    float nz  = 1.0f;
                    float len = sqrtf(nx * nx + ny * ny + nz * nz);
                    r         = (nx / len) * 0.5f + 0.5f;
                    gg        = (ny / len) * 0.5f + 0.5f;
                    b         = (nz / len) * 0.5f + 0.5f;
                } else {
                    r  = 0.5f;
                    gg = 0.5f;
                    b  = 1.0f;
                }
                break;
            }
            case SUMMA_TEX_NODE_CURVATURE_AO: {
                if (in0) {
                    float du = 1.0f / (float)w;
                    float dv = 1.0f / (float)h;
                    float c[4], l[4], rt[4], up[4], dn[4];
                    summa_tex__sample_wrapped(in0, w, h, u, v, c);
                    summa_tex__sample_wrapped(in0, w, h, u - du, v, l);
                    summa_tex__sample_wrapped(in0, w, h, u + du, v, rt);
                    summa_tex__sample_wrapped(in0, w, h, u, v - dv, up);
                    summa_tex__sample_wrapped(in0, w, h, u, v + dv, dn);
                    float avg = 0.25f * (l[0] + rt[0] + up[0] + dn[0]);
                    float ao  = summa_tex__clampf(
                        1.0f - (avg - c[0]) * (n->param_a * 4.0f) - (0.5f - c[0]) * 0.35f, 0.2f, 1.0f);
                    r = gg = b = ao;
                } else {
                    r = gg = b = 1.0f;
                }
                break;
            }
            }
            out[0] = r;
            out[1] = gg;
            out[2] = b;
            out[3] = a;
        }
    }

    n->dirty = false;
    return true;
}

bool summa_texture_eval_node(
    SummaTexGraph* g, int32_t node_idx, uint32_t w, uint32_t h, SummaTexCancelFn cancel_fn, void* cancel_ud) {
    return summa_tex__eval_depth(g, node_idx, w, h, 0, cancel_fn, cancel_ud);
}

bool summa_texture_bake(SummaTexGraph*      g,
                        uint32_t            width,
                        uint32_t            height,
                        SummaTexBakeResult* out_bake,
                        SummaTexCancelFn    cancel_fn,
                        void*               cancel_ud) {
    if (!g || !out_bake || width == 0u || height == 0u || width > 2048u || height > 2048u)
        return false;
    memset(out_bake, 0, sizeof(*out_bake));
    out_bake->width  = width;
    out_bake->height = height;
    size_t n_px      = (size_t)width * (size_t)height;

    for (int ch = 0; ch < SUMMA_TEX_CH_COUNT; ++ch) {
        if (cancel_fn && cancel_fn(cancel_ud)) {
            summa_texture_bake_free(out_bake);
            return false;
        }
        int32_t  nidx = g->outputs[ch];
        uint8_t* dst  = malloc(n_px * 4u);
        if (!dst) {
            summa_texture_bake_free(out_bake);
            return false;
        }
        out_bake->channels[ch] = dst;
        if (nidx >= 0 && (size_t)nidx < g->node_count) {
            if (!summa_texture_eval_node(g, nidx, width, height, cancel_fn, cancel_ud)) {
                summa_texture_bake_free(out_bake);
                return false;
            }
            const float* src = g->nodes[nidx].cache_rgba;
            for (size_t i = 0; i < n_px * 4u; ++i)
                dst[i] = (uint8_t)(summa_tex__clampf(src[i], 0.0f, 1.0f) * 255.0f + 0.5f);
        } else {
            uint8_t dr = 200u, dg = 200u, db = 200u;
            if (ch == SUMMA_TEX_CH_NORMAL) {
                dr = 128u;
                dg = 128u;
                db = 255u;
            } else if (ch == SUMMA_TEX_CH_METALLIC || ch == SUMMA_TEX_CH_EMISSIVE) {
                dr = dg = db = 0u;
            } else if (ch == SUMMA_TEX_CH_AO) {
                dr = dg = db = 255u;
            }
            for (size_t i = 0; i < n_px; ++i) {
                dst[i * 4u + 0u] = dr;
                dst[i * 4u + 1u] = dg;
                dst[i * 4u + 2u] = db;
                dst[i * 4u + 3u] = 255u;
            }
        }
    }

    /* Composite seamless hand-painted layer into Albedo */
    if (g->paint_enabled && g->paint_rgba && g->paint_w > 0u && g->paint_h > 0u &&
        out_bake->channels[SUMMA_TEX_CH_ALBEDO]) {
        uint8_t* alb = out_bake->channels[SUMMA_TEX_CH_ALBEDO];
        for (uint32_t y = 0; y < height; ++y) {
            uint32_t py = (uint32_t)(((uint64_t)y * g->paint_h) / height);
            for (uint32_t x = 0; x < width; ++x) {
                uint32_t       px = (uint32_t)(((uint64_t)x * g->paint_w) / width);
                const uint8_t* p  = g->paint_rgba + ((size_t)py * g->paint_w + px) * 4u;
                float          pa = ((float)p[3] / 255.0f) * g->paint_opacity;
                if (pa > 0.001f) {
                    uint8_t* d = alb + ((size_t)y * width + x) * 4u;
                    d[0]       = (uint8_t)summa_tex__lerp((float)d[0], (float)p[0], pa);
                    d[1]       = (uint8_t)summa_tex__lerp((float)d[1], (float)p[1], pa);
                    d[2]       = (uint8_t)summa_tex__lerp((float)d[2], (float)p[2], pa);
                }
            }
        }
    }
    return true;
}

void summa_texture_bake_free(SummaTexBakeResult* bake) {
    if (!bake)
        return;
    for (int i = 0; i < SUMMA_TEX_CH_COUNT; ++i)
        free(bake->channels[i]);
    memset(bake, 0, sizeof(*bake));
}

bool summa_texture_render_3x3(const SummaTexBakeResult* bake, SummaTexChannel ch, uint8_t* out_rgba_3w_3h) {
    if (!bake || !out_rgba_3w_3h || ch < 0 || ch >= SUMMA_TEX_CH_COUNT || !bake->channels[ch])
        return false;
    const uint8_t* src = bake->channels[ch];
    uint32_t       w3  = bake->width * 3u;
    for (uint32_t ty = 0; ty < 3u; ++ty) {
        for (uint32_t tx = 0; tx < 3u; ++tx) {
            for (uint32_t y = 0; y < bake->height; ++y) {
                memcpy(out_rgba_3w_3h + ((size_t)(ty * bake->height + y) * w3 + tx * bake->width) * 4u,
                       src + (size_t)y * bake->width * 4u,
                       (size_t)bake->width * 4u);
            }
        }
    }
    return true;
}

static void summa_tex__sample_u8(const uint8_t* buf, uint32_t w, uint32_t h, float u, float v, float out[3]) {
    if (!buf || w == 0u || h == 0u) {
        out[0] = out[1] = out[2] = 0.5f;
        return;
    }
    float          fu = u - floorf(u);
    float          fv = v - floorf(v);
    uint32_t       x  = (uint32_t)(fu * (float)w) % w;
    uint32_t       y  = (uint32_t)(fv * (float)h) % h;
    const uint8_t* p  = buf + ((size_t)y * w + x) * 4u;
    out[0]            = (float)p[0] / 255.0f;
    out[1]            = (float)p[1] / 255.0f;
    out[2]            = (float)p[2] / 255.0f;
}

bool summa_texture_render_lit_preview(const SummaTexBakeResult* bake,
                                      SummaTexPreviewPrimitive  prim,
                                      float                     yaw,
                                      float                     pitch,
                                      uint32_t                  out_w,
                                      uint32_t                  out_h,
                                      uint8_t*                  out_rgba) {
    if (!bake || !out_rgba || out_w == 0u || out_h == 0u)
        return false;
    float cy = cosf(yaw), sy = sinf(yaw);
    float cp = cosf(pitch), sp = sinf(pitch);
    float lx = 0.577f, ly = 0.577f, lz = 0.577f;

    for (uint32_t y = 0; y < out_h; ++y) {
        float ny = 1.0f - 2.0f * (((float)y + 0.5f) / (float)out_h);
        for (uint32_t x = 0; x < out_w; ++x) {
            float nx  = 2.0f * (((float)x + 0.5f) / (float)out_w) - 1.0f;
            bool  hit = false;
            float px = 0.0f, py = 0.0f, pz = 0.0f, u = 0.0f, v = 0.0f;

            if (prim == SUMMA_TEX_PRIM_PLANE) {
                hit = true;
                px  = 0.0f;
                py  = 0.0f;
                pz  = 1.0f;
                u   = (nx * 0.5f + 0.5f) + yaw * 0.05f;
                v   = (ny * 0.5f + 0.5f) + pitch * 0.05f;
            } else if (prim == SUMMA_TEX_PRIM_CUBE) {
                if (fabsf(nx) < 0.72f && fabsf(ny) < 0.72f) {
                    hit = true;
                    px  = nx * 0.2f;
                    py  = ny * 0.2f;
                    pz  = 0.96f;
                    u   = (nx / 1.44f) + 0.5f;
                    v   = (ny / 1.44f) + 0.5f;
                }
            } else if (prim == SUMMA_TEX_PRIM_CYLINDER) {
                if (fabsf(nx) < 0.68f && fabsf(ny) < 0.85f) {
                    hit      = true;
                    float sx = nx / 0.68f;
                    px       = sx;
                    py       = 0.0f;
                    pz       = sqrtf(summa_tex__clampf(1.0f - sx * sx, 0.0f, 1.0f));
                    u        = atan2f(px, pz) / 6.2831853f + 0.5f + yaw * 0.15f;
                    v        = (ny / 1.7f) + 0.5f;
                }
            } else {
                float r2 = nx * nx + ny * ny;
                if (r2 <= 0.88f * 0.88f) {
                    hit      = true;
                    float sx = nx / 0.88f, sy_ = ny / 0.88f;
                    float sz = sqrtf(summa_tex__clampf(1.0f - sx * sx - sy_ * sy_, 0.0f, 1.0f));
                    px       = sx;
                    py       = sy_;
                    pz       = sz;
                    float rx = px * cy + pz * sy;
                    float rz = -px * sy + pz * cy;
                    float ry = py * cp - rz * sp;
                    u        = atan2f(rx, rz) / 6.2831853f + 0.5f;
                    v        = asinf(summa_tex__clampf(ry, -1.0f, 1.0f)) / 3.1415926f + 0.5f;
                }
            }

            uint8_t* o = out_rgba + ((size_t)y * out_w + x) * 4u;
            if (!hit) {
                o[0] = 22u;
                o[1] = 26u;
                o[2] = 34u;
                o[3] = 255u;
                continue;
            }
            float alb[3], nrm[3], rgh[3], met[3], ao[3], emi[3];
            summa_tex__sample_u8(bake->channels[SUMMA_TEX_CH_ALBEDO], bake->width, bake->height, u, v, alb);
            summa_tex__sample_u8(bake->channels[SUMMA_TEX_CH_NORMAL], bake->width, bake->height, u, v, nrm);
            summa_tex__sample_u8(bake->channels[SUMMA_TEX_CH_ROUGHNESS], bake->width, bake->height, u, v, rgh);
            summa_tex__sample_u8(bake->channels[SUMMA_TEX_CH_METALLIC], bake->width, bake->height, u, v, met);
            summa_tex__sample_u8(bake->channels[SUMMA_TEX_CH_AO], bake->width, bake->height, u, v, ao);
            summa_tex__sample_u8(bake->channels[SUMMA_TEX_CH_EMISSIVE], bake->width, bake->height, u, v, emi);

            float tnx = px + (nrm[0] * 2.0f - 1.0f) * 0.45f;
            float tny = py + (nrm[1] * 2.0f - 1.0f) * 0.45f;
            float tnz = pz + (nrm[2] * 2.0f - 1.0f) * 0.45f;
            float nl  = sqrtf(tnx * tnx + tny * tny + tnz * tnz);
            if (nl > 1e-5f) {
                tnx /= nl;
                tny /= nl;
                tnz /= nl;
            }
            float ndl = summa_tex__clampf(tnx * lx + tny * ly + tnz * lz, 0.0f, 1.0f);
            float hx = lx, hy = ly, hz = lz + 1.0f;
            float hl = sqrtf(hx * hx + hy * hy + hz * hz);
            hx /= hl;
            hy /= hl;
            hz /= hl;
            float ndh   = summa_tex__clampf(tnx * hx + tny * hy + tnz * hz, 0.0f, 1.0f);
            float rough = summa_tex__clampf(rgh[0], 0.05f, 1.0f);
            float shin  = 2.0f / (rough * rough) - 1.0f;
            float spec  = powf(ndh, shin > 64.0f ? 64.0f : shin) * (1.0f - rough * 0.7f);
            float metal = summa_tex__clampf(met[0], 0.0f, 1.0f);
            float occ   = summa_tex__clampf(ao[0], 0.0f, 1.0f);
            for (int c = 0; c < 3; ++c) {
                float f0   = summa_tex__lerp(0.04f, alb[c], metal);
                float diff = alb[c] * (1.0f - metal) * (ndl * 0.9f + 0.22f) * occ;
                float lit  = diff + spec * f0 + emi[c];
                o[c]       = (uint8_t)(summa_tex__clampf(lit, 0.0f, 1.0f) * 255.0f + 0.5f);
            }
            o[3] = 255u;
        }
    }
    return true;
}

const char* summa_texture_channel_name(SummaTexChannel ch) {
    static const char* const N[SUMMA_TEX_CH_COUNT] = {
        "Albedo", "Height", "Normal", "Roughness", "Metallic", "AO", "Emissive"};
    return (ch >= 0 && ch < SUMMA_TEX_CH_COUNT) ? N[ch] : "Unknown";
}

const char* summa_texture_node_kind_name(SummaTexNodeKind kind) {
    switch (kind) {
    case SUMMA_TEX_NODE_UNIFORM:
        return "uniform";
    case SUMMA_TEX_NODE_VALUE_NOISE:
        return "value-noise";
    case SUMMA_TEX_NODE_PERLIN_NOISE:
        return "perlin-noise";
    case SUMMA_TEX_NODE_SIMPLEX_NOISE:
        return "simplex-noise";
    case SUMMA_TEX_NODE_FBM:
        return "fbm";
    case SUMMA_TEX_NODE_RIDGED:
        return "ridged";
    case SUMMA_TEX_NODE_TURBULENCE:
        return "turbulence";
    case SUMMA_TEX_NODE_WORLEY:
        return "worley";
    case SUMMA_TEX_NODE_BRICK:
        return "brick";
    case SUMMA_TEX_NODE_CHECKER:
        return "checker";
    case SUMMA_TEX_NODE_GRID:
        return "grid";
    case SUMMA_TEX_NODE_WAVE:
        return "wave";
    case SUMMA_TEX_NODE_GRADIENT:
        return "gradient";
    case SUMMA_TEX_NODE_WARP:
        return "warp";
    case SUMMA_TEX_NODE_DIRECTIONAL_WARP:
        return "directional-warp";
    case SUMMA_TEX_NODE_BLUR:
        return "blur";
    case SUMMA_TEX_NODE_SHARPEN:
        return "sharpen";
    case SUMMA_TEX_NODE_LEVELS:
        return "levels";
    case SUMMA_TEX_NODE_CURVE:
        return "curve";
    case SUMMA_TEX_NODE_COLOR_RAMP:
        return "color-ramp";
    case SUMMA_TEX_NODE_BLEND:
        return "blend";
    case SUMMA_TEX_NODE_HEIGHT_TO_NORMAL:
        return "height-to-normal";
    case SUMMA_TEX_NODE_CURVATURE_AO:
        return "curvature-ao";
    }
    return "uniform";
}

bool summa_texture_to_dron_text(const SummaTexGraph* g, bool pretty, char** out_text, size_t* out_len) {
    if (!g || !out_text)
        return false;
    SummaDron root = summa_dron_make_map();
    summa_dron_map_set(&root, summa_dron_make_keyword("version"), summa_dron_make_int(1));

    SummaDron outs = summa_dron_make_list();
    for (int i = 0; i < SUMMA_TEX_CH_COUNT; ++i)
        summa_dron_list_push(&outs, summa_dron_make_int((int64_t)g->outputs[i]));
    summa_dron_map_set(&root, summa_dron_make_keyword("outputs"), outs);

    SummaDron nlist = summa_dron_make_list();
    for (size_t i = 0; i < g->node_count; ++i) {
        const SummaTexNode* n = &g->nodes[i];
        SummaDron           m = summa_dron_make_map();
        summa_dron_map_set(&m, summa_dron_make_keyword("kind"), summa_dron_make_int((int64_t)n->kind));
        summa_dron_map_set(&m, summa_dron_make_keyword("name"), summa_dron_make_string(n->name));
        summa_dron_map_set(&m, summa_dron_make_keyword("in0"), summa_dron_make_int((int64_t)n->inputs[0]));
        summa_dron_map_set(&m, summa_dron_make_keyword("in1"), summa_dron_make_int((int64_t)n->inputs[1]));
        summa_dron_map_set(&m, summa_dron_make_keyword("seed"), summa_dron_make_int((int64_t)n->seed));
        summa_dron_map_set(&m, summa_dron_make_keyword("scale"), summa_dron_make_float(n->scale));
        summa_dron_map_set(&m, summa_dron_make_keyword("detail"), summa_dron_make_float(n->detail));
        summa_dron_map_set(&m, summa_dron_make_keyword("pa"), summa_dron_make_float(n->param_a));
        summa_dron_map_set(&m, summa_dron_make_keyword("pb"), summa_dron_make_float(n->param_b));
        summa_dron_map_set(&m, summa_dron_make_keyword("pc"), summa_dron_make_float(n->param_c));
        summa_dron_map_set(&m, summa_dron_make_keyword("blend"), summa_dron_make_int((int64_t)n->blend_op));
        summa_dron_map_set(&m, summa_dron_make_keyword("scharr"), summa_dron_make_bool(n->use_scharr));
        SummaDron col = summa_dron_make_list();
        for (int c = 0; c < 4; ++c)
            summa_dron_list_push(&col, summa_dron_make_float(n->color[c]));
        summa_dron_map_set(&m, summa_dron_make_keyword("color"), col);
        SummaDron stops = summa_dron_make_list();
        for (uint32_t s = 0; s < n->stop_count && s < SUMMA_TEX_MAX_STOPS; ++s) {
            SummaDron sl = summa_dron_make_list();
            summa_dron_list_push(&sl, summa_dron_make_float(n->stops[s].pos));
            summa_dron_list_push(&sl, summa_dron_make_float(n->stops[s].r));
            summa_dron_list_push(&sl, summa_dron_make_float(n->stops[s].g));
            summa_dron_list_push(&sl, summa_dron_make_float(n->stops[s].b));
            summa_dron_list_push(&sl, summa_dron_make_float(n->stops[s].a));
            summa_dron_list_push(&stops, sl);
        }
        summa_dron_map_set(&m, summa_dron_make_keyword("stops"), stops);
        summa_dron_list_push(&nlist, m);
    }
    summa_dron_map_set(&root, summa_dron_make_keyword("nodes"), nlist);
    if (g->paint_rgba) {
        summa_dron_map_set(&root, summa_dron_make_keyword("paint-w"), summa_dron_make_int((int64_t)g->paint_w));
        summa_dron_map_set(&root, summa_dron_make_keyword("paint-h"), summa_dron_make_int((int64_t)g->paint_h));
        summa_dron_map_set(&root,
                           summa_dron_make_keyword("paint"),
                           summa_dron_make_bytes(g->paint_rgba, (size_t)g->paint_w * g->paint_h * 4u));
    }

    SummaDron            t   = summa_dron_make_tagged("TextureGraph", root);
    SummaDronBytesResult res = summa_dron_format_text(&t, pretty);
    summa_dron_free(&t);
    if (!res.ok)
        return false;
    *out_text = malloc(res.buffer.len + 1u);
    if (!*out_text) {
        summa_dron_buffer_free(&res.buffer);
        return false;
    }
    memcpy(*out_text, res.buffer.data, res.buffer.len);
    (*out_text)[res.buffer.len] = '\0';
    if (out_len)
        *out_len = res.buffer.len;
    summa_dron_buffer_free(&res.buffer);
    return true;
}

static double summa_tex__dron_num(const SummaDron* v, double fb) {
    if (!v)
        return fb;
    if (v->type == SummaDronFloat)
        return v->as.floating;
    if (v->type == SummaDronInt)
        return (double)v->as.integer;
    return fb;
}

bool summa_texture_from_dron_text(const char* text, SummaTexGraph* out_g, char* err_buf, size_t err_cap) {
    if (!text || !out_g)
        return false;
    SummaDronResult parsed = summa_dron_parse_text(text, strlen(text));
    if (!parsed.ok) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "texture dron parse: %.160s", parsed.error.message);
        summa_dron_free(&parsed.value);
        return false;
    }
    const SummaDron* m = &parsed.value;
    if (m->type == SummaDronTagged && m->as.tagged.inner)
        m = m->as.tagged.inner;
    if (m->type != SummaDronMap) {
        summa_dron_free(&parsed.value);
        return false;
    }
    summa_texture_graph_init(out_g);

    const SummaDron* ov = summa_dron_map_get_keyword(m, "outputs");
    if (ov && ov->type == SummaDronList) {
        for (size_t i = 0; i < ov->as.list.len && i < SUMMA_TEX_CH_COUNT; ++i) {
            if (ov->as.list.items[i].type == SummaDronInt)
                out_g->outputs[i] = (int32_t)ov->as.list.items[i].as.integer;
        }
    }
    const SummaDron* nl = summa_dron_map_get_keyword(m, "nodes");
    if (nl && nl->type == SummaDronList) {
        for (size_t i = 0; i < nl->as.list.len && i < SUMMA_TEX_MAX_NODES; ++i) {
            const SummaDron* nm = &nl->as.list.items[i];
            if (nm->type != SummaDronMap)
                continue;
            const SummaDron* kv        = summa_dron_map_get_keyword(nm, "kind");
            const SummaDron* namv      = summa_dron_map_get_keyword(nm, "name");
            char             nname[32] = "node";
            if (namv && namv->type == SummaDronString && namv->as.slice.data)
                snprintf(nname, sizeof(nname), "%.*s", (int)namv->as.slice.len, namv->as.slice.data);
            int32_t nid = summa_texture_add_node(
                out_g, kv && kv->type == SummaDronInt ? (SummaTexNodeKind)kv->as.integer : 0, nname, 0.0f, 0.0f);
            if (nid < 0)
                continue;
            SummaTexNode*    nd = &out_g->nodes[nid];
            const SummaDron* v0 = summa_dron_map_get_keyword(nm, "in0");
            const SummaDron* v1 = summa_dron_map_get_keyword(nm, "in1");
            const SummaDron* sd = summa_dron_map_get_keyword(nm, "seed");
            const SummaDron* bl = summa_dron_map_get_keyword(nm, "blend");
            const SummaDron* sc = summa_dron_map_get_keyword(nm, "scharr");
            if (v0 && v0->type == SummaDronInt)
                nd->inputs[0] = (int32_t)v0->as.integer;
            if (v1 && v1->type == SummaDronInt)
                nd->inputs[1] = (int32_t)v1->as.integer;
            if (sd && sd->type == SummaDronInt)
                nd->seed = (uint32_t)sd->as.integer;
            if (bl && bl->type == SummaDronInt)
                nd->blend_op = (SummaTexBlendOp)bl->as.integer;
            if (sc && sc->type == SummaDronBool)
                nd->use_scharr = sc->as.boolean;
            nd->scale            = (float)summa_tex__dron_num(summa_dron_map_get_keyword(nm, "scale"), 4.0);
            nd->detail           = (float)summa_tex__dron_num(summa_dron_map_get_keyword(nm, "detail"), 4.0);
            nd->param_a          = (float)summa_tex__dron_num(summa_dron_map_get_keyword(nm, "pa"), 0.5);
            nd->param_b          = (float)summa_tex__dron_num(summa_dron_map_get_keyword(nm, "pb"), 1.0);
            nd->param_c          = (float)summa_tex__dron_num(summa_dron_map_get_keyword(nm, "pc"), 0.0);
            const SummaDron* col = summa_dron_map_get_keyword(nm, "color");
            if (col && col->type == SummaDronList) {
                for (size_t c = 0; c < 4u && c < col->as.list.len; ++c)
                    nd->color[c] = (float)summa_tex__dron_num(&col->as.list.items[c], nd->color[c]);
            }
            const SummaDron* stp = summa_dron_map_get_keyword(nm, "stops");
            if (stp && stp->type == SummaDronList) {
                nd->stop_count =
                    (uint32_t)(stp->as.list.len > SUMMA_TEX_MAX_STOPS ? SUMMA_TEX_MAX_STOPS : stp->as.list.len);
                for (uint32_t s = 0; s < nd->stop_count; ++s) {
                    const SummaDron* sl = &stp->as.list.items[s];
                    if (sl->type == SummaDronList && sl->as.list.len >= 5u) {
                        nd->stops[s].pos = (float)summa_tex__dron_num(&sl->as.list.items[0], 0.0);
                        nd->stops[s].r   = (float)summa_tex__dron_num(&sl->as.list.items[1], 1.0);
                        nd->stops[s].g   = (float)summa_tex__dron_num(&sl->as.list.items[2], 1.0);
                        nd->stops[s].b   = (float)summa_tex__dron_num(&sl->as.list.items[3], 1.0);
                        nd->stops[s].a   = (float)summa_tex__dron_num(&sl->as.list.items[4], 1.0);
                    }
                }
            }
        }
    }
    const SummaDron* pb = summa_dron_map_get_keyword(m, "paint");
    if (pb && pb->type == SummaDronBytes && out_g->paint_rgba) {
        size_t want = (size_t)out_g->paint_w * out_g->paint_h * 4u;
        size_t copy = pb->as.slice.len < want ? pb->as.slice.len : want;
        memcpy(out_g->paint_rgba, pb->as.slice.data, copy);
    }
    summa_dron_free(&parsed.value);
    return true;
}

#endif /* SUMMA_TEXTURE_IMPLEMENTATION_ONCE */
#endif /* SUMMA_TEXTURE_IMPLEMENTATION */
