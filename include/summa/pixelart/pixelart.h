#ifndef SUMMA_PIXELART_H
#define SUMMA_PIXELART_H

/*
 * summa/pixelart/pixelart.h — multi-layer RGBA & indexed pixel canvas, cel timeline, palettes, atlas & DRON.
 * No external dependencies. C23.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/dron/dron.h>
#include <summa/json/json.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_PIXEL_BLEND_NORMAL   = 0,
    SUMMA_PIXEL_BLEND_MULTIPLY = 1,
    SUMMA_PIXEL_BLEND_ADD      = 2,
    SUMMA_PIXEL_BLEND_OVERLAY  = 3,
} SummaPixelBlendMode;

typedef enum {
    SUMMA_PIXEL_SYMMETRY_NONE     = 0,
    SUMMA_PIXEL_SYMMETRY_HORIZ    = 1,
    SUMMA_PIXEL_SYMMETRY_VERT     = 2,
    SUMMA_PIXEL_SYMMETRY_QUAD     = 3,
    SUMMA_PIXEL_SYMMETRY_RADIAL_4 = 4,
} SummaPixelSymmetry;

typedef enum {
    SUMMA_PIXEL_TILE_NONE = 0,
    SUMMA_PIXEL_TILE_X    = 1,
    SUMMA_PIXEL_TILE_Y    = 2,
    SUMMA_PIXEL_TILE_XY   = 3,
} SummaPixelTileMode;

typedef enum {
    SUMMA_PIXEL_CLIP_LOOP     = 0,
    SUMMA_PIXEL_CLIP_ONCE     = 1,
    SUMMA_PIXEL_CLIP_PINGPONG = 2,
} SummaPixelClipMode;

typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
} SummaPixelColor;

typedef struct {
    char                name[64];
    SummaPixelBlendMode blend;
    float               opacity;
    bool                visible;
    bool                locked;
} SummaPixelLayer;

typedef struct {
    uint32_t duration_ms;
} SummaPixelFrame;

typedef struct {
    int32_t   linked_to_frame; /* -1 = owns pixels; >= 0 = links to that frame on same layer */
    uint32_t* rgba;            /* packed R | (G<<8) | (B<<16) | (A<<24), width*height */
    uint8_t*  indexed;         /* palette indices when indexed_mode is true (width*height) */
} SummaPixelCel;

typedef struct {
    char               name[64];
    uint32_t           start_frame;
    uint32_t           end_frame;
    SummaPixelClipMode mode;
} SummaPixelTag;

typedef struct {
    bool     active;
    uint32_t width;
    uint32_t height;
    uint8_t* mask;
} SummaPixelSelection;

typedef struct {
    uint32_t  layer_idx;
    uint32_t  frame_idx;
    uint32_t  x;
    uint32_t  y;
    uint32_t  w;
    uint32_t  h;
    uint32_t* before_rgba;
    uint32_t* after_rgba;
    uint8_t*  before_idx;
    uint8_t*  after_idx;
} SummaPixelUndoEntry;

typedef struct {
    uint32_t width;
    uint32_t height;
    bool     indexed_mode;

    SummaPixelColor palette[256];
    uint32_t        palette_count;
    uint8_t         active_color_idx;
    SummaPixelColor active_color;

    SummaPixelLayer* layers;
    size_t           layer_count;
    size_t           layer_cap;

    SummaPixelFrame* frames;
    size_t           frame_count;
    size_t           frame_cap;

    SummaPixelCel* cels; /* row-major: layer_idx * frame_count + frame_idx */

    SummaPixelTag* tags;
    size_t         tag_count;
    size_t         tag_cap;

    SummaPixelSelection selection;

    SummaPixelUndoEntry* undo_stack;
    size_t               undo_len;
    size_t               undo_cursor;
    size_t               undo_cap;

    uint32_t           active_layer;
    uint32_t           active_frame;
    SummaPixelTileMode tile_mode;
    SummaPixelSymmetry symmetry;
} SummaPixelSprite;

typedef struct {
    uint32_t frame_idx;
    uint32_t x;
    uint32_t y;
    uint32_t w;
    uint32_t h;
    uint32_t duration_ms;
} SummaPixelAtlasFrame;

typedef struct {
    uint32_t              width;
    uint32_t              height;
    uint8_t*              rgba;
    SummaPixelAtlasFrame* frames;
    size_t                frame_count;
} SummaPixelAtlas;

/* ── Helpers ──────────────────────────────────────────────────────────────── */

inline static uint32_t summa_pixel_pack(SummaPixelColor c) {
    return (uint32_t)c.r | ((uint32_t)c.g << 8u) | ((uint32_t)c.b << 16u) | ((uint32_t)c.a << 24u);
}

inline static SummaPixelColor summa_pixel_unpack(uint32_t p) {
    return (SummaPixelColor){
        .r = (uint8_t)(p & 0xFFu),
        .g = (uint8_t)((p >> 8u) & 0xFFu),
        .b = (uint8_t)((p >> 16u) & 0xFFu),
        .a = (uint8_t)((p >> 24u) & 0xFFu),
    };
}

/* ── API ──────────────────────────────────────────────────────────────────── */

bool summa_pixelart_init(SummaPixelSprite* sp, uint32_t width, uint32_t height, bool indexed_mode);
void summa_pixelart_free(SummaPixelSprite* sp);
void summa_pixelart_free_ptr(void* ptr);
bool summa_pixelart_resize(SummaPixelSprite* sp, uint32_t new_w, uint32_t new_h);

int32_t summa_pixelart_add_layer(SummaPixelSprite* sp, const char* name, SummaPixelBlendMode blend, float opacity);
bool    summa_pixelart_remove_layer(SummaPixelSprite* sp, uint32_t layer_idx);
bool    summa_pixelart_merge_down(SummaPixelSprite* sp, uint32_t layer_idx);
bool    summa_pixelart_flatten(SummaPixelSprite* sp);

int32_t summa_pixelart_add_frame(SummaPixelSprite* sp, uint32_t duration_ms, int32_t clone_from_frame);
bool    summa_pixelart_remove_frame(SummaPixelSprite* sp, uint32_t frame_idx);
bool summa_pixelart_set_cel_link(SummaPixelSprite* sp, uint32_t layer_idx, uint32_t frame_idx, int32_t target_frame);

bool summa_pixelart_add_tag(
    SummaPixelSprite* sp, const char* name, uint32_t start_frame, uint32_t end_frame, SummaPixelClipMode mode);
uint32_t
summa_pixelart_step_frame(const SummaPixelSprite* sp, int32_t tag_idx_or_neg, uint32_t cur_frame, int32_t* io_dir);

/* Pixel read/write + undoable editing */
SummaPixelColor
summa_pixelart_get_pixel(const SummaPixelSprite* sp, uint32_t layer_idx, uint32_t frame_idx, int x, int y);
bool summa_pixelart_put_pixel(
    SummaPixelSprite* sp, int x, int y, SummaPixelColor color, uint8_t color_idx, bool record_undo);
bool summa_pixelart_draw_brush_stroke(
    SummaPixelSprite* sp, const int* xs, const int* ys, size_t count, int radius, bool pixel_perfect, bool eraser);
bool summa_pixelart_draw_line(
    SummaPixelSprite* sp, int x0, int y0, int x1, int y1, SummaPixelColor color, uint8_t color_idx);
bool summa_pixelart_draw_rect(
    SummaPixelSprite* sp, int x, int y, int w, int h, bool filled, SummaPixelColor color, uint8_t color_idx);
bool summa_pixelart_draw_ellipse(
    SummaPixelSprite* sp, int cx, int cy, int rx, int ry, bool filled, SummaPixelColor color, uint8_t color_idx);
bool summa_pixelart_flood_fill(
    SummaPixelSprite* sp, int x, int y, SummaPixelColor color, uint8_t color_idx, bool contiguous);
bool summa_pixelart_spray(SummaPixelSprite* sp,
                          int               cx,
                          int               cy,
                          int               radius,
                          uint32_t          count,
                          uint64_t          seed,
                          SummaPixelColor   color,
                          uint8_t           color_idx);
bool summa_pixelart_shade_pixel(SummaPixelSprite* sp, int x, int y, int delta_light);
bool summa_pixelart_bayer_dither_rect(
    SummaPixelSprite* sp, int x, int y, int w, int h, SummaPixelColor c0, SummaPixelColor c1, float ratio);

/* Selection & Crisp Transforms */
bool summa_pixelart_select_marquee(SummaPixelSprite* sp, int x, int y, int w, int h, bool additive);
bool summa_pixelart_select_magic_wand(SummaPixelSprite* sp, int x, int y, int tolerance);
bool summa_pixelart_select_lasso(SummaPixelSprite* sp, const int* xs, const int* ys, size_t count);
void summa_pixelart_clear_selection(SummaPixelSprite* sp);
bool summa_pixelart_transform(SummaPixelSprite* sp, int dx, int dy, int rotate_90_cw_steps, bool flip_h, bool flip_v);

bool summa_pixelart_undo(SummaPixelSprite* sp);
bool summa_pixelart_redo(SummaPixelSprite* sp);
void summa_pixelart_commit_undo_snapshot(SummaPixelSprite* sp,
                                         size_t            rewind_to_cursor,
                                         const uint32_t*   before_rgba,
                                         const uint8_t*    before_idx);

/* Compositing & Previews */
bool summa_pixelart_composite_frame(const SummaPixelSprite* sp, uint32_t frame_idx, uint8_t* out_rgba);
bool summa_pixelart_composite_with_onion(
    const SummaPixelSprite* sp, uint32_t frame_idx, uint32_t prev_count, uint32_t next_count, uint8_t* out_rgba);
bool summa_pixelart_composite_3x3(const SummaPixelSprite* sp, uint32_t frame_idx, uint8_t* out_rgba_3w_3h);

/* Palettes */
bool summa_pixelart_palette_load_preset(SummaPixelSprite* sp, const char* preset_name);
bool summa_pixelart_palette_generate_ramp(
    SummaPixelSprite* sp, uint8_t start_idx, uint32_t count, SummaPixelColor c0, SummaPixelColor c1);
void summa_pixelart_palette_swap_color(SummaPixelSprite* sp,
                                       uint8_t           from_idx,
                                       uint8_t           to_idx,
                                       SummaPixelColor   from_c,
                                       SummaPixelColor   to_c,
                                       bool              all_layers_and_frames);
bool summa_pixelart_palette_to_gpl(const SummaPixelSprite* sp, const char* name, char** out_text, size_t* out_len);
bool summa_pixelart_palette_from_gpl(SummaPixelSprite* sp, const char* text);
bool summa_pixelart_palette_to_hex(const SummaPixelSprite* sp, char** out_text, size_t* out_len);
bool summa_pixelart_palette_from_hex(SummaPixelSprite* sp, const char* text);

/* Serialization & Atlas Export */
bool summa_pixelart_to_dron_text(const SummaPixelSprite* sp, bool pretty, char** out_text, size_t* out_len);
bool summa_pixelart_from_dron_text(const char* text, SummaPixelSprite* out_sp, char* err_buf, size_t err_cap);
bool summa_pixelart_build_atlas(const SummaPixelSprite* sp,
                                bool                    horizontal_strip,
                                uint32_t                padding,
                                SummaPixelAtlas*        out_atlas);
void summa_pixelart_atlas_free(SummaPixelAtlas* atlas);
bool summa_pixelart_atlas_to_dron_text(
    const SummaPixelAtlas* atlas, const SummaPixelSprite* sp, bool pretty, char** out_text, size_t* out_len);
bool summa_pixelart_atlas_to_json_text(
    const SummaPixelAtlas* atlas, const SummaPixelSprite* sp, bool pretty, char** out_text, size_t* out_len);

#ifdef __cplusplus
}
#endif

#endif /* SUMMA_PIXELART_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_PIXELART_IMPLEMENTATION
#ifndef SUMMA_PIXELART_IMPLEMENTATION_ONCE
#define SUMMA_PIXELART_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t summa_pa__resolve_owner_frame(const SummaPixelSprite* sp, uint32_t layer_idx, uint32_t frame_idx) {
    if (!sp || layer_idx >= sp->layer_count || frame_idx >= sp->frame_count)
        return frame_idx;
    const SummaPixelCel* cel = &sp->cels[(size_t)layer_idx * sp->frame_count + frame_idx];
    if (cel->linked_to_frame >= 0 && (uint32_t)cel->linked_to_frame < sp->frame_count) {
        return (uint32_t)cel->linked_to_frame;
    }
    return frame_idx;
}

static SummaPixelCel* summa_pa__cel_mut(SummaPixelSprite* sp, uint32_t layer_idx, uint32_t frame_idx) {
    uint32_t owner = summa_pa__resolve_owner_frame(sp, layer_idx, frame_idx);
    if (!sp || layer_idx >= sp->layer_count || owner >= sp->frame_count)
        return nullptr;
    return &sp->cels[(size_t)layer_idx * sp->frame_count + owner];
}

static const SummaPixelCel* summa_pa__cel_const(const SummaPixelSprite* sp, uint32_t layer_idx, uint32_t frame_idx) {
    uint32_t owner = summa_pa__resolve_owner_frame(sp, layer_idx, frame_idx);
    if (!sp || layer_idx >= sp->layer_count || owner >= sp->frame_count)
        return nullptr;
    return &sp->cels[(size_t)layer_idx * sp->frame_count + owner];
}

static void summa_pa__free_undo_entry(SummaPixelUndoEntry* e) {
    if (!e)
        return;
    free(e->before_rgba);
    free(e->after_rgba);
    free(e->before_idx);
    free(e->after_idx);
    memset(e, 0, sizeof(*e));
}

static void summa_pa__clear_undo_stack(SummaPixelSprite* sp) {
    if (!sp)
        return;
    for (size_t i = 0; i < sp->undo_len; ++i)
        summa_pa__free_undo_entry(&sp->undo_stack[i]);
    free(sp->undo_stack);
    sp->undo_stack  = nullptr;
    sp->undo_len    = 0u;
    sp->undo_cursor = 0u;
    sp->undo_cap    = 0u;
}

static uint32_t* summa_pa__alloc_cel_rgba(uint32_t w, uint32_t h) {
    size_t n = (size_t)w * (size_t)h;
    return n ? calloc(n, sizeof(uint32_t)) : nullptr;
}

static uint8_t* summa_pa__alloc_cel_idx(uint32_t w, uint32_t h) {
    size_t n = (size_t)w * (size_t)h;
    return n ? calloc(n, sizeof(uint8_t)) : nullptr;
}

void summa_pixelart_free_ptr(void* ptr) {
    free(ptr);
}

bool summa_pixelart_init(SummaPixelSprite* sp, uint32_t width, uint32_t height, bool indexed_mode) {
    if (!sp || width == 0u || height == 0u || width > 2048u || height > 2048u)
        return false;
    memset(sp, 0, sizeof(*sp));
    sp->width        = width;
    sp->height       = height;
    sp->indexed_mode = indexed_mode;
    summa_pixelart_palette_load_preset(sp, "pico8");
    sp->active_color_idx = 1u;
    sp->active_color     = sp->palette[1];

    sp->layer_cap = 4u;
    sp->layers    = calloc(sp->layer_cap, sizeof(SummaPixelLayer));
    sp->frame_cap = 4u;
    sp->frames    = calloc(sp->frame_cap, sizeof(SummaPixelFrame));
    if (!sp->layers || !sp->frames) {
        summa_pixelart_free(sp);
        return false;
    }
    sp->layer_count = 1u;
    snprintf(sp->layers[0].name, sizeof(sp->layers[0].name), "Layer 1");
    sp->layers[0].blend   = SUMMA_PIXEL_BLEND_NORMAL;
    sp->layers[0].opacity = 1.0f;
    sp->layers[0].visible = true;

    sp->frame_count           = 1u;
    sp->frames[0].duration_ms = 120u;

    sp->cels = calloc(1u, sizeof(SummaPixelCel));
    if (!sp->cels) {
        summa_pixelart_free(sp);
        return false;
    }
    sp->cels[0].linked_to_frame = -1;
    sp->cels[0].rgba            = summa_pa__alloc_cel_rgba(width, height);
    sp->cels[0].indexed         = indexed_mode ? summa_pa__alloc_cel_idx(width, height) : nullptr;
    sp->selection.width         = width;
    sp->selection.height        = height;
    sp->selection.mask          = calloc((size_t)width * (size_t)height, 1u);
    if (!sp->cels[0].rgba || (indexed_mode && !sp->cels[0].indexed) || !sp->selection.mask) {
        summa_pixelart_free(sp);
        return false;
    }
    return true;
}

void summa_pixelart_free(SummaPixelSprite* sp) {
    if (!sp)
        return;
    size_t total_cels = sp->layer_count * sp->frame_count;
    if (sp->cels) {
        for (size_t i = 0; i < total_cels; ++i) {
            free(sp->cels[i].rgba);
            free(sp->cels[i].indexed);
        }
        free(sp->cels);
    }
    free(sp->layers);
    free(sp->frames);
    free(sp->tags);
    free(sp->selection.mask);
    summa_pa__clear_undo_stack(sp);
    memset(sp, 0, sizeof(*sp));
}

bool summa_pixelart_resize(SummaPixelSprite* sp, uint32_t new_w, uint32_t new_h) {
    if (!sp || new_w == 0u || new_h == 0u || new_w > 2048u || new_h > 2048u)
        return false;
    if (new_w == sp->width && new_h == sp->height)
        return true;

    size_t   total_cels = sp->layer_count * sp->frame_count;
    uint32_t copy_w     = new_w < sp->width ? new_w : sp->width;
    uint32_t copy_h     = new_h < sp->height ? new_h : sp->height;

    for (size_t i = 0; i < total_cels; ++i) {
        if (sp->cels[i].linked_to_frame >= 0)
            continue;
        uint32_t* nr = summa_pa__alloc_cel_rgba(new_w, new_h);
        if (!nr)
            return false;
        for (uint32_t y = 0; y < copy_h; ++y)
            memcpy(
                nr + (size_t)y * new_w, sp->cels[i].rgba + (size_t)y * sp->width, (size_t)copy_w * sizeof(uint32_t));
        free(sp->cels[i].rgba);
        sp->cels[i].rgba = nr;

        if (sp->indexed_mode) {
            uint8_t* ni = summa_pa__alloc_cel_idx(new_w, new_h);
            if (!ni)
                return false;
            if (sp->cels[i].indexed) {
                for (uint32_t y = 0; y < copy_h; ++y)
                    memcpy(ni + (size_t)y * new_w, sp->cels[i].indexed + (size_t)y * sp->width, (size_t)copy_w);
            }
            free(sp->cels[i].indexed);
            sp->cels[i].indexed = ni;
        }
    }
    free(sp->selection.mask);
    sp->selection.width  = new_w;
    sp->selection.height = new_h;
    sp->selection.active = false;
    sp->selection.mask   = calloc((size_t)new_w * (size_t)new_h, 1u);
    sp->width            = new_w;
    sp->height           = new_h;
    summa_pa__clear_undo_stack(sp);
    return sp->selection.mask != nullptr;
}

int32_t summa_pixelart_add_layer(SummaPixelSprite* sp, const char* name, SummaPixelBlendMode blend, float opacity) {
    if (!sp)
        return -1;
    size_t old_lc = sp->layer_count;
    size_t new_lc = old_lc + 1u;
    if (new_lc > sp->layer_cap) {
        size_t           nc = sp->layer_cap ? sp->layer_cap * 2u : 4u;
        SummaPixelLayer* nl = realloc(sp->layers, nc * sizeof(SummaPixelLayer));
        if (!nl)
            return -1;
        sp->layers    = nl;
        sp->layer_cap = nc;
    }
    SummaPixelCel* ncels = calloc(new_lc * sp->frame_count, sizeof(SummaPixelCel));
    if (!ncels)
        return -1;
    memcpy(ncels, sp->cels, old_lc * sp->frame_count * sizeof(SummaPixelCel));
    for (size_t f = 0; f < sp->frame_count; ++f) {
        SummaPixelCel* c   = &ncels[old_lc * sp->frame_count + f];
        c->linked_to_frame = -1;
        c->rgba            = summa_pa__alloc_cel_rgba(sp->width, sp->height);
        c->indexed         = sp->indexed_mode ? summa_pa__alloc_cel_idx(sp->width, sp->height) : nullptr;
    }
    free(sp->cels);
    sp->cels        = ncels;
    sp->layer_count = new_lc;

    SummaPixelLayer* l = &sp->layers[old_lc];
    memset(l, 0, sizeof(*l));
    if (name && *name)
        snprintf(l->name, sizeof(l->name), "%.63s", name);
    else
        snprintf(l->name, sizeof(l->name), "Layer %zu", new_lc);
    l->blend         = blend;
    l->opacity       = opacity < 0.0f ? 0.0f : (opacity > 1.0f ? 1.0f : opacity);
    l->visible       = true;
    sp->active_layer = (uint32_t)old_lc;
    return (int32_t)old_lc;
}

bool summa_pixelart_remove_layer(SummaPixelSprite* sp, uint32_t layer_idx) {
    if (!sp || sp->layer_count <= 1u || layer_idx >= sp->layer_count)
        return false;
    for (size_t f = 0; f < sp->frame_count; ++f) {
        SummaPixelCel* c = &sp->cels[(size_t)layer_idx * sp->frame_count + f];
        free(c->rgba);
        free(c->indexed);
    }
    for (size_t l = layer_idx + 1u; l < sp->layer_count; ++l) {
        sp->layers[l - 1u] = sp->layers[l];
        memcpy(&sp->cels[(l - 1u) * sp->frame_count],
               &sp->cels[l * sp->frame_count],
               sp->frame_count * sizeof(SummaPixelCel));
    }
    sp->layer_count--;
    if (sp->active_layer >= sp->layer_count)
        sp->active_layer = (uint32_t)(sp->layer_count - 1u);
    summa_pa__clear_undo_stack(sp);
    return true;
}

static uint32_t summa_pa__blend_rgba_px(uint32_t dst_u, uint32_t src_u, SummaPixelBlendMode mode, float opacity) {
    SummaPixelColor s  = summa_pixel_unpack(src_u);
    float           sa = ((float)s.a / 255.0f) * opacity;
    if (sa <= 0.0001f)
        return dst_u;
    SummaPixelColor d  = summa_pixel_unpack(dst_u);
    float           da = (float)d.a / 255.0f;

    float sr = s.r / 255.0f, sg = s.g / 255.0f, sb = s.b / 255.0f;
    float dr = d.r / 255.0f, dg = d.g / 255.0f, db = d.b / 255.0f;
    float br = sr, bg = sg, bb = sb;

    switch (mode) {
    case SUMMA_PIXEL_BLEND_NORMAL:
        break;
    case SUMMA_PIXEL_BLEND_MULTIPLY:
        br = da > 0.0f ? sr * dr : sr;
        bg = da > 0.0f ? sg * dg : sg;
        bb = da > 0.0f ? sb * db : sb;
        break;
    case SUMMA_PIXEL_BLEND_ADD:
        br = sr + dr;
        bg = sg + dg;
        bb = sb + db;
        break;
    case SUMMA_PIXEL_BLEND_OVERLAY:
        br = dr < 0.5f ? (2.0f * dr * sr) : (1.0f - 2.0f * (1.0f - dr) * (1.0f - sr));
        bg = dg < 0.5f ? (2.0f * dg * sg) : (1.0f - 2.0f * (1.0f - dg) * (1.0f - sg));
        bb = db < 0.5f ? (2.0f * db * sb) : (1.0f - 2.0f * (1.0f - db) * (1.0f - sb));
        break;
    }
    if (da <= 0.0001f && mode != SUMMA_PIXEL_BLEND_NORMAL) {
        br = sr;
        bg = sg;
        bb = sb;
    }
    float out_a = sa + da * (1.0f - sa);
    float or_   = out_a > 0.0001f ? ((br * sa + dr * da * (1.0f - sa)) / out_a) : 0.0f;
    float og_   = out_a > 0.0001f ? ((bg * sa + dg * da * (1.0f - sa)) / out_a) : 0.0f;
    float ob_   = out_a > 0.0001f ? ((bb * sa + db * da * (1.0f - sa)) / out_a) : 0.0f;
    float rr    = or_ < 0.0f ? 0.0f : (or_ > 1.0f ? 1.0f : or_);
    float gg    = og_ < 0.0f ? 0.0f : (og_ > 1.0f ? 1.0f : og_);
    float bb2   = ob_ < 0.0f ? 0.0f : (ob_ > 1.0f ? 1.0f : ob_);
    float aa    = out_a < 0.0f ? 0.0f : (out_a > 1.0f ? 1.0f : out_a);
    return summa_pixel_pack((SummaPixelColor){
        (uint8_t)(rr * 255.0f + 0.5f),
        (uint8_t)(gg * 255.0f + 0.5f),
        (uint8_t)(bb2 * 255.0f + 0.5f),
        (uint8_t)(aa * 255.0f + 0.5f),
    });
}
bool summa_pixelart_merge_down(SummaPixelSprite* sp, uint32_t layer_idx) {
    if (!sp || layer_idx == 0u || layer_idx >= sp->layer_count)
        return false;
    const SummaPixelLayer* top = &sp->layers[layer_idx];
    size_t                 n   = (size_t)sp->width * (size_t)sp->height;
    for (size_t f = 0; f < sp->frame_count; ++f) {
        SummaPixelCel*       dst = summa_pa__cel_mut(sp, layer_idx - 1u, (uint32_t)f);
        const SummaPixelCel* src = summa_pa__cel_const(sp, layer_idx, (uint32_t)f);
        if (!dst || !src || !dst->rgba || !src->rgba)
            continue;
        for (size_t p = 0; p < n; ++p)
            dst->rgba[p] = summa_pa__blend_rgba_px(dst->rgba[p], src->rgba[p], top->blend, top->opacity);
    }
    return summa_pixelart_remove_layer(sp, layer_idx);
}

bool summa_pixelart_flatten(SummaPixelSprite* sp) {
    if (!sp || sp->layer_count == 0u)
        return false;
    while (sp->layer_count > 1u) {
        if (!summa_pixelart_merge_down(sp, (uint32_t)(sp->layer_count - 1u)))
            return false;
    }
    sp->layers[0].blend   = SUMMA_PIXEL_BLEND_NORMAL;
    sp->layers[0].opacity = 1.0f;
    sp->layers[0].visible = true;
    return true;
}

int32_t summa_pixelart_add_frame(SummaPixelSprite* sp, uint32_t duration_ms, int32_t clone_from_frame) {
    if (!sp)
        return -1;
    size_t old_fc = sp->frame_count;
    size_t new_fc = old_fc + 1u;
    if (new_fc > sp->frame_cap) {
        size_t           nc = sp->frame_cap ? sp->frame_cap * 2u : 4u;
        SummaPixelFrame* nf = realloc(sp->frames, nc * sizeof(SummaPixelFrame));
        if (!nf)
            return -1;
        sp->frames    = nf;
        sp->frame_cap = nc;
    }
    SummaPixelCel* ncels = calloc(sp->layer_count * new_fc, sizeof(SummaPixelCel));
    if (!ncels)
        return -1;
    size_t n_px = (size_t)sp->width * (size_t)sp->height;
    for (size_t l = 0; l < sp->layer_count; ++l) {
        memcpy(&ncels[l * new_fc], &sp->cels[l * old_fc], old_fc * sizeof(SummaPixelCel));
        SummaPixelCel* dst   = &ncels[l * new_fc + old_fc];
        dst->linked_to_frame = -1;
        dst->rgba            = summa_pa__alloc_cel_rgba(sp->width, sp->height);
        dst->indexed         = sp->indexed_mode ? summa_pa__alloc_cel_idx(sp->width, sp->height) : nullptr;
        if (clone_from_frame >= 0 && (size_t)clone_from_frame < old_fc) {
            const SummaPixelCel* src = summa_pa__cel_const(sp, (uint32_t)l, (uint32_t)clone_from_frame);
            if (src && src->rgba && dst->rgba)
                memcpy(dst->rgba, src->rgba, n_px * sizeof(uint32_t));
            if (src && src->indexed && dst->indexed)
                memcpy(dst->indexed, src->indexed, n_px);
        }
    }
    free(sp->cels);
    sp->cels                       = ncels;
    sp->frame_count                = new_fc;
    sp->frames[old_fc].duration_ms = duration_ms ? duration_ms : 120u;
    sp->active_frame               = (uint32_t)old_fc;
    return (int32_t)old_fc;
}

bool summa_pixelart_remove_frame(SummaPixelSprite* sp, uint32_t frame_idx) {
    if (!sp || sp->frame_count <= 1u || frame_idx >= sp->frame_count)
        return false;
    size_t         old_fc = sp->frame_count;
    size_t         new_fc = old_fc - 1u;
    SummaPixelCel* ncels  = calloc(sp->layer_count * new_fc, sizeof(SummaPixelCel));
    if (!ncels)
        return false;
    for (size_t l = 0; l < sp->layer_count; ++l) {
        SummaPixelCel* rem = &sp->cels[l * old_fc + frame_idx];
        free(rem->rgba);
        free(rem->indexed);
        size_t dst_f = 0u;
        for (size_t f = 0; f < old_fc; ++f) {
            if (f == frame_idx)
                continue;
            SummaPixelCel c = sp->cels[l * old_fc + f];
            if (c.linked_to_frame == (int32_t)frame_idx) {
                c.linked_to_frame = -1;
                c.rgba            = summa_pa__alloc_cel_rgba(sp->width, sp->height);
                c.indexed         = sp->indexed_mode ? summa_pa__alloc_cel_idx(sp->width, sp->height) : nullptr;
            } else if (c.linked_to_frame > (int32_t)frame_idx) {
                c.linked_to_frame--;
            }
            ncels[l * new_fc + dst_f++] = c;
        }
    }
    free(sp->cels);
    sp->cels = ncels;
    for (size_t f = frame_idx + 1u; f < old_fc; ++f)
        sp->frames[f - 1u] = sp->frames[f];
    sp->frame_count = new_fc;
    if (sp->active_frame >= sp->frame_count)
        sp->active_frame = (uint32_t)(sp->frame_count - 1u);
    summa_pa__clear_undo_stack(sp);
    return true;
}

bool summa_pixelart_set_cel_link(SummaPixelSprite* sp, uint32_t layer_idx, uint32_t frame_idx, int32_t target_frame) {
    if (!sp || layer_idx >= sp->layer_count || frame_idx >= sp->frame_count)
        return false;
    if (target_frame == (int32_t)frame_idx)
        return false;
    SummaPixelCel* cel = &sp->cels[(size_t)layer_idx * sp->frame_count + frame_idx];
    if (target_frame < 0) {
        if (cel->linked_to_frame >= 0) {
            const SummaPixelCel* src = summa_pa__cel_const(sp, layer_idx, (uint32_t)cel->linked_to_frame);
            cel->linked_to_frame     = -1;
            cel->rgba                = summa_pa__alloc_cel_rgba(sp->width, sp->height);
            cel->indexed             = sp->indexed_mode ? summa_pa__alloc_cel_idx(sp->width, sp->height) : nullptr;
            size_t n                 = (size_t)sp->width * (size_t)sp->height;
            if (src && src->rgba && cel->rgba)
                memcpy(cel->rgba, src->rgba, n * sizeof(uint32_t));
            if (src && src->indexed && cel->indexed)
                memcpy(cel->indexed, src->indexed, n);
        }
        return true;
    }
    if ((uint32_t)target_frame >= sp->frame_count)
        return false;
    uint32_t owner = summa_pa__resolve_owner_frame(sp, layer_idx, (uint32_t)target_frame);
    if (owner == frame_idx)
        return false;
    free(cel->rgba);
    free(cel->indexed);
    cel->rgba            = nullptr;
    cel->indexed         = nullptr;
    cel->linked_to_frame = (int32_t)owner;
    return true;
}

bool summa_pixelart_add_tag(
    SummaPixelSprite* sp, const char* name, uint32_t start_frame, uint32_t end_frame, SummaPixelClipMode mode) {
    if (!sp || !name || !*name || sp->frame_count == 0u)
        return false;
    if (start_frame >= sp->frame_count)
        start_frame = (uint32_t)(sp->frame_count - 1u);
    if (end_frame >= sp->frame_count)
        end_frame = (uint32_t)(sp->frame_count - 1u);
    if (end_frame < start_frame) {
        uint32_t tmp = start_frame;
        start_frame  = end_frame;
        end_frame    = tmp;
    }
    if (sp->tag_count == sp->tag_cap) {
        size_t         nc = sp->tag_cap ? sp->tag_cap * 2u : 4u;
        SummaPixelTag* nt = realloc(sp->tags, nc * sizeof(SummaPixelTag));
        if (!nt)
            return false;
        sp->tags    = nt;
        sp->tag_cap = nc;
    }
    SummaPixelTag* t = &sp->tags[sp->tag_count++];
    memset(t, 0, sizeof(*t));
    snprintf(t->name, sizeof(t->name), "%.63s", name);
    t->start_frame = start_frame;
    t->end_frame   = end_frame;
    t->mode        = mode;
    return true;
}

uint32_t
summa_pixelart_step_frame(const SummaPixelSprite* sp, int32_t tag_idx_or_neg, uint32_t cur_frame, int32_t* io_dir) {
    if (!sp || sp->frame_count == 0u)
        return 0u;
    uint32_t           s    = 0u;
    uint32_t           e    = (uint32_t)(sp->frame_count - 1u);
    SummaPixelClipMode mode = SUMMA_PIXEL_CLIP_LOOP;
    if (tag_idx_or_neg >= 0 && (size_t)tag_idx_or_neg < sp->tag_count) {
        const SummaPixelTag* t = &sp->tags[tag_idx_or_neg];
        s                      = t->start_frame;
        e                      = t->end_frame < sp->frame_count ? t->end_frame : (uint32_t)(sp->frame_count - 1u);
        mode                   = t->mode;
    }
    if (s >= e)
        return s;
    if (cur_frame < s || cur_frame > e)
        return s;
    int32_t dir = io_dir ? (*io_dir >= 0 ? 1 : -1) : 1;
    if (mode == SUMMA_PIXEL_CLIP_ONCE)
        return cur_frame < e ? cur_frame + 1u : e;
    if (mode == SUMMA_PIXEL_CLIP_PINGPONG) {
        if (dir > 0) {
            if (cur_frame >= e) {
                if (io_dir)
                    *io_dir = -1;
                return e > s ? e - 1u : e;
            }
            return cur_frame + 1u;
        }
        if (cur_frame <= s) {
            if (io_dir)
                *io_dir = 1;
            return s < e ? s + 1u : s;
        }
        return cur_frame - 1u;
    }
    return cur_frame >= e ? s : (cur_frame + 1u);
}

static bool summa_pa__wrap_coord(const SummaPixelSprite* sp, int* io_x, int* io_y) {
    int w = (int)sp->width;
    int h = (int)sp->height;
    int x = *io_x;
    int y = *io_y;
    if (sp->tile_mode == SUMMA_PIXEL_TILE_X || sp->tile_mode == SUMMA_PIXEL_TILE_XY) {
        x %= w;
        if (x < 0)
            x += w;
    }
    if (sp->tile_mode == SUMMA_PIXEL_TILE_Y || sp->tile_mode == SUMMA_PIXEL_TILE_XY) {
        y %= h;
        if (y < 0)
            y += h;
    }
    if (x < 0 || y < 0 || x >= w || y >= h)
        return false;
    *io_x = x;
    *io_y = y;
    return true;
}

static void summa_pa__push_undo_bbox(SummaPixelSprite* sp,
                                     uint32_t          layer_idx,
                                     uint32_t          frame_idx,
                                     uint32_t          x,
                                     uint32_t          y,
                                     uint32_t          w,
                                     uint32_t          h,
                                     const uint32_t*   before_rgba,
                                     const uint8_t*    before_idx) {
    const SummaPixelCel* cel = summa_pa__cel_const(sp, layer_idx, frame_idx);
    if (!cel || w == 0u || h == 0u)
        return;

    /* Drop redo tail */
    for (size_t i = sp->undo_cursor; i < sp->undo_len; ++i)
        summa_pa__free_undo_entry(&sp->undo_stack[i]);
    sp->undo_len = sp->undo_cursor;

    if (sp->undo_len == sp->undo_cap) {
        size_t               nc = sp->undo_cap ? sp->undo_cap * 2u : 16u;
        SummaPixelUndoEntry* ns = realloc(sp->undo_stack, nc * sizeof(SummaPixelUndoEntry));
        if (!ns)
            return;
        sp->undo_stack = ns;
        sp->undo_cap   = nc;
    }
    size_t              box_n = (size_t)w * (size_t)h;
    SummaPixelUndoEntry e     = {
        .layer_idx   = layer_idx,
        .frame_idx   = summa_pa__resolve_owner_frame(sp, layer_idx, frame_idx),
        .x           = x,
        .y           = y,
        .w           = w,
        .h           = h,
        .before_rgba = malloc(box_n * sizeof(uint32_t)),
        .after_rgba  = malloc(box_n * sizeof(uint32_t)),
        .before_idx  = sp->indexed_mode ? malloc(box_n) : nullptr,
        .after_idx   = sp->indexed_mode ? malloc(box_n) : nullptr,
    };
    if (!e.before_rgba || !e.after_rgba || (sp->indexed_mode && (!e.before_idx || !e.after_idx))) {
        summa_pa__free_undo_entry(&e);
        return;
    }
    for (uint32_t row = 0; row < h; ++row) {
        size_t src_off = (size_t)(y + row) * sp->width + x;
        size_t dst_off = (size_t)row * w;
        memcpy(e.before_rgba + dst_off, before_rgba + src_off, (size_t)w * sizeof(uint32_t));
        memcpy(e.after_rgba + dst_off, cel->rgba + src_off, (size_t)w * sizeof(uint32_t));
        if (sp->indexed_mode && before_idx && cel->indexed) {
            memcpy(e.before_idx + dst_off, before_idx + src_off, w);
            memcpy(e.after_idx + dst_off, cel->indexed + src_off, w);
        }
    }
    sp->undo_stack[sp->undo_len++] = e;
    sp->undo_cursor                = sp->undo_len;
}

typedef struct {
    bool      has_diff;
    uint32_t  min_x, min_y, max_x, max_y;
    uint32_t* snap_rgba;
    uint8_t*  snap_idx;
} SummaPaEditSession;

static bool summa_pa__edit_begin(SummaPixelSprite* sp, SummaPaEditSession* sess) {
    memset(sess, 0, sizeof(*sess));
    if (!sp || sp->active_layer >= sp->layer_count || sp->active_frame >= sp->frame_count)
        return false;
    if (sp->layers[sp->active_layer].locked)
        return false;
    const SummaPixelCel* cel = summa_pa__cel_const(sp, sp->active_layer, sp->active_frame);
    if (!cel || !cel->rgba)
        return false;
    size_t n        = (size_t)sp->width * (size_t)sp->height;
    sess->snap_rgba = malloc(n * sizeof(uint32_t));
    if (!sess->snap_rgba)
        return false;
    memcpy(sess->snap_rgba, cel->rgba, n * sizeof(uint32_t));
    if (sp->indexed_mode && cel->indexed) {
        sess->snap_idx = malloc(n);
        if (!sess->snap_idx) {
            free(sess->snap_rgba);
            sess->snap_rgba = nullptr;
            return false;
        }
        memcpy(sess->snap_idx, cel->indexed, n);
    }
    sess->min_x = sp->width;
    sess->min_y = sp->height;
    return true;
}

static void summa_pa__edit_end(SummaPixelSprite* sp, SummaPaEditSession* sess, bool record_undo) {
    if (record_undo && sess->has_diff && sess->max_x >= sess->min_x && sess->max_y >= sess->min_y) {
        summa_pa__push_undo_bbox(sp,
                                 sp->active_layer,
                                 sp->active_frame,
                                 sess->min_x,
                                 sess->min_y,
                                 sess->max_x - sess->min_x + 1u,
                                 sess->max_y - sess->min_y + 1u,
                                 sess->snap_rgba,
                                 sess->snap_idx);
    }
    free(sess->snap_rgba);
    free(sess->snap_idx);
    memset(sess, 0, sizeof(*sess));
}

void summa_pixelart_commit_undo_snapshot(SummaPixelSprite* sp,
                                         size_t            rewind_to_cursor,
                                         const uint32_t*   before_rgba,
                                         const uint8_t*    before_idx) {
    if (!sp || !before_rgba)
        return;
    const SummaPixelCel* cel = summa_pa__cel_const(sp, sp->active_layer, sp->active_frame);
    if (!cel || !cel->rgba)
        return;
    if (rewind_to_cursor > sp->undo_len)
        rewind_to_cursor = sp->undo_len;
    for (size_t i = rewind_to_cursor; i < sp->undo_len; ++i)
        summa_pa__free_undo_entry(&sp->undo_stack[i]);
    sp->undo_len    = rewind_to_cursor;
    sp->undo_cursor = rewind_to_cursor;

    bool     has_diff = false;
    uint32_t min_x = sp->width, min_y = sp->height, max_x = 0u, max_y = 0u;
    for (uint32_t y = 0u; y < sp->height; ++y) {
        for (uint32_t x = 0u; x < sp->width; ++x) {
            size_t off  = (size_t)y * sp->width + (size_t)x;
            bool   diff = (before_rgba[off] != cel->rgba[off]);
            if (!diff && sp->indexed_mode && before_idx && cel->indexed)
                diff = (before_idx[off] != cel->indexed[off]);
            if (diff) {
                if (!has_diff) {
                    has_diff = true;
                    min_x = max_x = x;
                    min_y = max_y = y;
                } else {
                    if (x < min_x)
                        min_x = x;
                    if (x > max_x)
                        max_x = x;
                    if (y < min_y)
                        min_y = y;
                    if (y > max_y)
                        max_y = y;
                }
            }
        }
    }
    if (has_diff && max_x >= min_x && max_y >= min_y) {
        summa_pa__push_undo_bbox(sp,
                                 sp->active_layer,
                                 sp->active_frame,
                                 min_x,
                                 min_y,
                                 max_x - min_x + 1u,
                                 max_y - min_y + 1u,
                                 before_rgba,
                                 before_idx);
    }
}

static void summa_pa__write_single_px(
    SummaPixelSprite* sp, SummaPixelCel* cel, SummaPaEditSession* sess, int x, int y, uint32_t packed, uint8_t idx) {
    if (!summa_pa__wrap_coord(sp, &x, &y))
        return;
    size_t off = (size_t)y * sp->width + (size_t)x;
    if (sp->selection.active && sp->selection.mask && sp->selection.mask[off] == 0u)
        return;
    cel->rgba[off] = packed;
    if (sp->indexed_mode && cel->indexed) {
        cel->indexed[off] = idx;
        if (idx < sp->palette_count)
            cel->rgba[off] = summa_pixel_pack(sp->palette[idx]);
    }
    if (sess) {
        if (!sess->has_diff) {
            sess->has_diff = true;
            sess->min_x = sess->max_x = (uint32_t)x;
            sess->min_y = sess->max_y = (uint32_t)y;
        } else {
            if ((uint32_t)x < sess->min_x)
                sess->min_x = (uint32_t)x;
            if ((uint32_t)x > sess->max_x)
                sess->max_x = (uint32_t)x;
            if ((uint32_t)y < sess->min_y)
                sess->min_y = (uint32_t)y;
            if ((uint32_t)y > sess->max_y)
                sess->max_y = (uint32_t)y;
        }
    }
}

static void summa_pa__plot_with_symmetry(
    SummaPixelSprite* sp, SummaPixelCel* cel, SummaPaEditSession* sess, int x, int y, uint32_t packed, uint8_t idx) {
    summa_pa__write_single_px(sp, cel, sess, x, y, packed, idx);
    int w  = (int)sp->width;
    int h  = (int)sp->height;
    int mx = w - 1 - x;
    int my = h - 1 - y;
    switch (sp->symmetry) {
    case SUMMA_PIXEL_SYMMETRY_NONE:
        break;
    case SUMMA_PIXEL_SYMMETRY_HORIZ:
        summa_pa__write_single_px(sp, cel, sess, mx, y, packed, idx);
        break;
    case SUMMA_PIXEL_SYMMETRY_VERT:
        summa_pa__write_single_px(sp, cel, sess, x, my, packed, idx);
        break;
    case SUMMA_PIXEL_SYMMETRY_QUAD:
        summa_pa__write_single_px(sp, cel, sess, mx, y, packed, idx);
        summa_pa__write_single_px(sp, cel, sess, x, my, packed, idx);
        summa_pa__write_single_px(sp, cel, sess, mx, my, packed, idx);
        break;
    case SUMMA_PIXEL_SYMMETRY_RADIAL_4: {
        int rx1 = (h - 1 - y) * w / h;
        int ry1 = x * h / w;
        int rx2 = w - 1 - rx1;
        int ry2 = h - 1 - ry1;
        summa_pa__write_single_px(sp, cel, sess, mx, my, packed, idx);
        summa_pa__write_single_px(sp, cel, sess, rx1, ry1, packed, idx);
        summa_pa__write_single_px(sp, cel, sess, rx2, ry2, packed, idx);
        break;
    }
    }
}

SummaPixelColor
summa_pixelart_get_pixel(const SummaPixelSprite* sp, uint32_t layer_idx, uint32_t frame_idx, int x, int y) {
    const SummaPixelCel* cel = summa_pa__cel_const(sp, layer_idx, frame_idx);
    if (!cel || !cel->rgba || x < 0 || y < 0 || (uint32_t)x >= sp->width || (uint32_t)y >= sp->height)
        return (SummaPixelColor){0};
    return summa_pixel_unpack(cel->rgba[(size_t)y * sp->width + (size_t)x]);
}

bool summa_pixelart_put_pixel(
    SummaPixelSprite* sp, int x, int y, SummaPixelColor color, uint8_t color_idx, bool record_undo) {
    SummaPixelCel* cel = summa_pa__cel_mut(sp, sp->active_layer, sp->active_frame);
    if (!cel)
        return false;
    SummaPaEditSession sess;
    if (record_undo) {
        if (!summa_pa__edit_begin(sp, &sess))
            return false;
    } else {
        if (sp->layers[sp->active_layer].locked)
            return false;
    }
    uint32_t packed = sp->indexed_mode && color_idx < sp->palette_count ? summa_pixel_pack(sp->palette[color_idx])
                                                                        : summa_pixel_pack(color);
    summa_pa__plot_with_symmetry(sp, cel, record_undo ? &sess : nullptr, x, y, packed, color_idx);
    if (record_undo)
        summa_pa__edit_end(sp, &sess, true);
    return true;
}

static void
summa_pa__bresenham_collect(int x0, int y0, int x1, int y1, int* out_xs, int* out_ys, size_t* io_cnt, size_t cap) {
    int dx  = x1 > x0 ? (x1 - x0) : (x0 - x1);
    int sx  = x0 < x1 ? 1 : -1;
    int dy  = -(y1 > y0 ? (y1 - y0) : (y0 - y1));
    int sy  = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        if (*io_cnt < cap) {
            out_xs[*io_cnt] = x0;
            out_ys[*io_cnt] = y0;
            (*io_cnt)++;
        }
        if (x0 == x1 && y0 == y1)
            break;
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

bool summa_pixelart_draw_brush_stroke(
    SummaPixelSprite* sp, const int* xs, const int* ys, size_t count, int radius, bool pixel_perfect, bool eraser) {
    if (!sp || !xs || !ys || count == 0u)
        return false;
    SummaPixelCel* cel = summa_pa__cel_mut(sp, sp->active_layer, sp->active_frame);
    if (!cel)
        return false;
    SummaPaEditSession sess;
    if (!summa_pa__edit_begin(sp, &sess))
        return false;

    size_t raw_cap = count * 64u + 16u;
    int*   rxs     = malloc(raw_cap * sizeof(int));
    int*   rys     = malloc(raw_cap * sizeof(int));
    if (!rxs || !rys) {
        free(rxs);
        free(rys);
        summa_pa__edit_end(sp, &sess, false);
        return false;
    }
    size_t rcnt = 0u;
    for (size_t i = 0; i < count; ++i) {
        if (i == 0u) {
            rxs[rcnt] = xs[0];
            rys[rcnt] = ys[0];
            rcnt++;
        } else {
            size_t before = rcnt;
            summa_pa__bresenham_collect(xs[i - 1u], ys[i - 1u], xs[i], ys[i], rxs, rys, &rcnt, raw_cap);
            if (rcnt > before && before > 0u) {
                /* deduplicate shared segment endpoint */
                memmove(rxs + before, rxs + before + 1u, (rcnt - before - 1u) * sizeof(int));
                memmove(rys + before, rys + before + 1u, (rcnt - before - 1u) * sizeof(int));
                rcnt--;
            }
        }
    }

    uint32_t packed = eraser ? 0u : summa_pixel_pack(sp->active_color);
    uint8_t  idx    = eraser ? 0u : sp->active_color_idx;
    if (!eraser && sp->indexed_mode && idx < sp->palette_count)
        packed = summa_pixel_pack(sp->palette[idx]);

    int r = radius < 1 ? 0 : (radius - 1);
    for (size_t i = 0; i < rcnt; ++i) {
        if (pixel_perfect && r == 0 && i > 0u && i + 1u < rcnt) {
            int px = rxs[i - 1u], py = rys[i - 1u];
            int cx = rxs[i], cy = rys[i];
            int nx = rxs[i + 1u], ny = rys[i + 1u];
            if ((abs(px - nx) == 1 && abs(py - ny) == 1) && ((cx == px && cy == ny) || (cx == nx && cy == py)))
                continue;
        }
        for (int dy = -r; dy <= r; ++dy) {
            for (int dx = -r; dx <= r; ++dx) {
                if (dx * dx + dy * dy <= r * r)
                    summa_pa__plot_with_symmetry(sp, cel, &sess, rxs[i] + dx, rys[i] + dy, packed, idx);
            }
        }
    }

    free(rxs);
    free(rys);
    summa_pa__edit_end(sp, &sess, true);
    return true;
}

bool summa_pixelart_draw_line(
    SummaPixelSprite* sp, int x0, int y0, int x1, int y1, SummaPixelColor color, uint8_t color_idx) {
    SummaPixelCel* cel = summa_pa__cel_mut(sp, sp->active_layer, sp->active_frame);
    if (!cel)
        return false;
    SummaPaEditSession sess;
    if (!summa_pa__edit_begin(sp, &sess))
        return false;
    uint32_t packed = summa_pixel_pack(color);
    int      dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int      dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int      err = dx + dy;
    for (;;) {
        summa_pa__plot_with_symmetry(sp, cel, &sess, x0, y0, packed, color_idx);
        if (x0 == x1 && y0 == y1)
            break;
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
    summa_pa__edit_end(sp, &sess, true);
    return true;
}

bool summa_pixelart_draw_rect(
    SummaPixelSprite* sp, int x, int y, int w, int h, bool filled, SummaPixelColor color, uint8_t color_idx) {
    if (!sp || w <= 0 || h <= 0)
        return false;
    SummaPixelCel* cel = summa_pa__cel_mut(sp, sp->active_layer, sp->active_frame);
    if (!cel)
        return false;
    SummaPaEditSession sess;
    if (!summa_pa__edit_begin(sp, &sess))
        return false;
    uint32_t packed = summa_pixel_pack(color);
    for (int py = y; py < y + h; ++py) {
        for (int px = x; px < x + w; ++px) {
            if (filled || px == x || px == x + w - 1 || py == y || py == y + h - 1)
                summa_pa__plot_with_symmetry(sp, cel, &sess, px, py, packed, color_idx);
        }
    }
    summa_pa__edit_end(sp, &sess, true);
    return true;
}

bool summa_pixelart_draw_ellipse(
    SummaPixelSprite* sp, int cx, int cy, int rx, int ry, bool filled, SummaPixelColor color, uint8_t color_idx) {
    if (!sp || rx < 0 || ry < 0)
        return false;
    SummaPixelCel* cel = summa_pa__cel_mut(sp, sp->active_layer, sp->active_frame);
    if (!cel)
        return false;
    SummaPaEditSession sess;
    if (!summa_pa__edit_begin(sp, &sess))
        return false;
    uint32_t packed = summa_pixel_pack(color);
    float    frx    = (float)(rx > 0 ? rx : 1);
    float    fry    = (float)(ry > 0 ? ry : 1);
    for (int dy = -ry; dy <= ry; ++dy) {
        for (int dx = -rx; dx <= rx; ++dx) {
            float d = ((float)(dx * dx)) / (frx * frx) + ((float)(dy * dy)) / (fry * fry);
            if (filled ? (d <= 1.02f) : (d >= 0.78f && d <= 1.15f))
                summa_pa__plot_with_symmetry(sp, cel, &sess, cx + dx, cy + dy, packed, color_idx);
        }
    }
    summa_pa__edit_end(sp, &sess, true);
    return true;
}

bool summa_pixelart_flood_fill(
    SummaPixelSprite* sp, int x, int y, SummaPixelColor color, uint8_t color_idx, bool contiguous) {
    SummaPixelCel* cel = summa_pa__cel_mut(sp, sp->active_layer, sp->active_frame);
    if (!cel || x < 0 || y < 0 || (uint32_t)x >= sp->width || (uint32_t)y >= sp->height)
        return false;
    SummaPaEditSession sess;
    if (!summa_pa__edit_begin(sp, &sess))
        return false;

    uint32_t target = cel->rgba[(size_t)y * sp->width + (size_t)x];
    uint32_t repl   = sp->indexed_mode && color_idx < sp->palette_count ? summa_pixel_pack(sp->palette[color_idx])
                                                                        : summa_pixel_pack(color);
    if (target == repl &&
        (!sp->indexed_mode || !cel->indexed || cel->indexed[(size_t)y * sp->width + (size_t)x] == color_idx)) {
        summa_pa__edit_end(sp, &sess, false);
        return true;
    }

    size_t n = (size_t)sp->width * (size_t)sp->height;
    if (!contiguous) {
        for (uint32_t py = 0; py < sp->height; ++py) {
            for (uint32_t px = 0; px < sp->width; ++px) {
                if (cel->rgba[(size_t)py * sp->width + px] == target)
                    summa_pa__write_single_px(sp, cel, &sess, (int)px, (int)py, repl, color_idx);
            }
        }
    } else {
        int*     qx  = malloc(n * sizeof(int));
        int*     qy  = malloc(n * sizeof(int));
        uint8_t* vis = calloc(n, 1u);
        if (!qx || !qy || !vis) {
            free(qx);
            free(qy);
            free(vis);
            summa_pa__edit_end(sp, &sess, false);
            return false;
        }
        size_t head = 0u, tail = 0u;
        qx[tail] = x;
        qy[tail] = y;
        tail++;
        vis[(size_t)y * sp->width + (size_t)x] = 1u;
        while (head < tail) {
            int cx = qx[head];
            int cy = qy[head];
            head++;
            summa_pa__write_single_px(sp, cel, &sess, cx, cy, repl, color_idx);
            static const int DX[4] = {1, -1, 0, 0};
            static const int DY[4] = {0, 0, 1, -1};
            for (int d = 0; d < 4; ++d) {
                int nx = cx + DX[d];
                int ny = cy + DY[d];
                if (!summa_pa__wrap_coord(sp, &nx, &ny))
                    continue;
                size_t noff = (size_t)ny * sp->width + (size_t)nx;
                if (vis[noff])
                    continue;
                if (sp->selection.active && sp->selection.mask && sp->selection.mask[noff] == 0u)
                    continue;
                if (cel->rgba[noff] == target) {
                    vis[noff] = 1u;
                    qx[tail]  = nx;
                    qy[tail]  = ny;
                    tail++;
                }
            }
        }
        free(qx);
        free(qy);
        free(vis);
    }
    summa_pa__edit_end(sp, &sess, true);
    return true;
}

bool summa_pixelart_spray(SummaPixelSprite* sp,
                          int               cx,
                          int               cy,
                          int               radius,
                          uint32_t          count,
                          uint64_t          seed,
                          SummaPixelColor   color,
                          uint8_t           color_idx) {
    SummaPixelCel* cel = summa_pa__cel_mut(sp, sp->active_layer, sp->active_frame);
    if (!cel || radius < 1)
        return false;
    SummaPaEditSession sess;
    if (!summa_pa__edit_begin(sp, &sess))
        return false;
    uint32_t packed = summa_pixel_pack(color);
    uint64_t s      = seed ? seed : 0x9E3779B97F4A7C15ULL;
    for (uint32_t i = 0; i < count; ++i) {
        s ^= s >> 12;
        s ^= s << 25;
        s ^= s >> 27;
        uint64_t r  = s * 2685821657736338717ULL;
        int      dx = (int)(r % (uint64_t)(radius * 2 + 1)) - radius;
        int      dy = (int)((r >> 16u) % (uint64_t)(radius * 2 + 1)) - radius;
        if (dx * dx + dy * dy <= radius * radius)
            summa_pa__plot_with_symmetry(sp, cel, &sess, cx + dx, cy + dy, packed, color_idx);
    }
    summa_pa__edit_end(sp, &sess, true);
    return true;
}

bool summa_pixelart_shade_pixel(SummaPixelSprite* sp, int x, int y, int delta_light) {
    SummaPixelCel* cel = summa_pa__cel_mut(sp, sp->active_layer, sp->active_frame);
    if (!cel || !summa_pa__wrap_coord(sp, &x, &y))
        return false;
    SummaPixelColor cur = summa_pixel_unpack(cel->rgba[(size_t)y * sp->width + (size_t)x]);
    if (cur.a == 0u)
        return true;
    int nr = (int)cur.r + delta_light;
    int ng = (int)cur.g + delta_light;
    int nb = (int)cur.b + delta_light;
    cur.r  = (uint8_t)(nr < 0 ? 0 : (nr > 255 ? 255 : nr));
    cur.g  = (uint8_t)(ng < 0 ? 0 : (ng > 255 ? 255 : ng));
    cur.b  = (uint8_t)(nb < 0 ? 0 : (nb > 255 ? 255 : nb));
    return summa_pixelart_put_pixel(sp, x, y, cur, sp->active_color_idx, true);
}

bool summa_pixelart_bayer_dither_rect(
    SummaPixelSprite* sp, int x, int y, int w, int h, SummaPixelColor c0, SummaPixelColor c1, float ratio) {
    if (!sp || w <= 0 || h <= 0)
        return false;
    SummaPixelCel* cel = summa_pa__cel_mut(sp, sp->active_layer, sp->active_frame);
    if (!cel)
        return false;
    SummaPaEditSession sess;
    if (!summa_pa__edit_begin(sp, &sess))
        return false;
    static const uint8_t BAYER4[4][4] = {
        {0u, 8u, 2u, 10u},
        {12u, 4u, 14u, 6u},
        {3u, 11u, 1u, 9u},
        {15u, 7u, 13u, 5u},
    };
    uint32_t p0 = summa_pixel_pack(c0);
    uint32_t p1 = summa_pixel_pack(c1);
    for (int py = y; py < y + h; ++py) {
        for (int px = x; px < x + w; ++px) {
            float thresh = ((float)BAYER4[py & 3][px & 3] + 0.5f) / 16.0f;
            summa_pa__plot_with_symmetry(sp, cel, &sess, px, py, ratio >= thresh ? p1 : p0, sp->active_color_idx);
        }
    }
    summa_pa__edit_end(sp, &sess, true);
    return true;
}

void summa_pixelart_clear_selection(SummaPixelSprite* sp) {
    if (!sp || !sp->selection.mask)
        return;
    memset(sp->selection.mask, 0, (size_t)sp->width * (size_t)sp->height);
    sp->selection.active = false;
}

bool summa_pixelart_select_marquee(SummaPixelSprite* sp, int x, int y, int w, int h, bool additive) {
    if (!sp || !sp->selection.mask || w <= 0 || h <= 0)
        return false;
    if (!additive)
        memset(sp->selection.mask, 0, (size_t)sp->width * (size_t)sp->height);
    for (int py = y; py < y + h; ++py) {
        if (py < 0 || (uint32_t)py >= sp->height)
            continue;
        for (int px = x; px < x + w; ++px) {
            if (px < 0 || (uint32_t)px >= sp->width)
                continue;
            sp->selection.mask[(size_t)py * sp->width + (size_t)px] = 1u;
        }
    }
    sp->selection.active = true;
    return true;
}

bool summa_pixelart_select_magic_wand(SummaPixelSprite* sp, int x, int y, int tolerance) {
    const SummaPixelCel* cel = summa_pa__cel_const(sp, sp->active_layer, sp->active_frame);
    if (!cel || !sp->selection.mask || x < 0 || y < 0 || (uint32_t)x >= sp->width || (uint32_t)y >= sp->height)
        return false;
    size_t n = (size_t)sp->width * (size_t)sp->height;
    memset(sp->selection.mask, 0, n);
    SummaPixelColor seed = summa_pixel_unpack(cel->rgba[(size_t)y * sp->width + (size_t)x]);
    int*            qx   = malloc(n * sizeof(int));
    int*            qy   = malloc(n * sizeof(int));
    if (!qx || !qy) {
        free(qx);
        free(qy);
        return false;
    }
    size_t head = 0u, tail = 0u;
    qx[tail] = x;
    qy[tail] = y;
    tail++;
    sp->selection.mask[(size_t)y * sp->width + (size_t)x] = 1u;
    while (head < tail) {
        int cx = qx[head];
        int cy = qy[head];
        head++;
        static const int DX[4] = {1, -1, 0, 0};
        static const int DY[4] = {0, 0, 1, -1};
        for (int d = 0; d < 4; ++d) {
            int nx = cx + DX[d];
            int ny = cy + DY[d];
            if (nx < 0 || ny < 0 || (uint32_t)nx >= sp->width || (uint32_t)ny >= sp->height)
                continue;
            size_t noff = (size_t)ny * sp->width + (size_t)nx;
            if (sp->selection.mask[noff])
                continue;
            SummaPixelColor c  = summa_pixel_unpack(cel->rgba[noff]);
            int             dr = abs((int)c.r - (int)seed.r);
            int             dg = abs((int)c.g - (int)seed.g);
            int             db = abs((int)c.b - (int)seed.b);
            int             da = abs((int)c.a - (int)seed.a);
            if (dr <= tolerance && dg <= tolerance && db <= tolerance && da <= tolerance) {
                sp->selection.mask[noff] = 1u;
                qx[tail]                 = nx;
                qy[tail]                 = ny;
                tail++;
            }
        }
    }
    free(qx);
    free(qy);
    sp->selection.active = true;
    return true;
}

bool summa_pixelart_select_lasso(SummaPixelSprite* sp, const int* xs, const int* ys, size_t count) {
    if (!sp || !sp->selection.mask || !xs || !ys || count < 3u)
        return false;
    memset(sp->selection.mask, 0, (size_t)sp->width * (size_t)sp->height);
    for (uint32_t py = 0; py < sp->height; ++py) {
        float fy = (float)py + 0.5f;
        for (uint32_t px = 0; px < sp->width; ++px) {
            float fx     = (float)px + 0.5f;
            bool  inside = false;
            for (size_t i = 0, j = count - 1u; i < count; j = i++) {
                float xi = (float)xs[i], yi = (float)ys[i];
                float xj = (float)xs[j], yj = (float)ys[j];
                if (((yi > fy) != (yj > fy)) && (fx < (xj - xi) * (fy - yi) / ((yj - yi) + 1e-6f) + xi))
                    inside = !inside;
            }
            if (inside)
                sp->selection.mask[(size_t)py * sp->width + px] = 1u;
        }
    }
    sp->selection.active = true;
    return true;
}

bool summa_pixelart_transform(SummaPixelSprite* sp, int dx, int dy, int rotate_90_cw_steps, bool flip_h, bool flip_v) {
    SummaPixelCel* cel = summa_pa__cel_mut(sp, sp->active_layer, sp->active_frame);
    if (!cel)
        return false;
    SummaPaEditSession sess;
    if (!summa_pa__edit_begin(sp, &sess))
        return false;

    uint32_t min_x = 0u, min_y = 0u, max_x = sp->width - 1u, max_y = sp->height - 1u;
    if (sp->selection.active && sp->selection.mask) {
        bool found = false;
        min_x      = sp->width;
        min_y      = sp->height;
        max_x      = 0u;
        max_y      = 0u;
        for (uint32_t y = 0; y < sp->height; ++y) {
            for (uint32_t x = 0; x < sp->width; ++x) {
                if (sp->selection.mask[(size_t)y * sp->width + x]) {
                    found = true;
                    if (x < min_x)
                        min_x = x;
                    if (x > max_x)
                        max_x = x;
                    if (y < min_y)
                        min_y = y;
                    if (y > max_y)
                        max_y = y;
                }
            }
        }
        if (!found) {
            summa_pa__edit_end(sp, &sess, false);
            return true;
        }
    }

    uint32_t  rw       = max_x - min_x + 1u;
    uint32_t  rh       = max_y - min_y + 1u;
    size_t    rn       = (size_t)rw * (size_t)rh;
    uint32_t* buf_rgba = calloc(rn, sizeof(uint32_t));
    uint8_t*  buf_idx  = calloc(rn, 1u);
    uint8_t*  buf_mask = calloc(rn, 1u);
    if (!buf_rgba || !buf_idx || !buf_mask) {
        free(buf_rgba);
        free(buf_idx);
        free(buf_mask);
        summa_pa__edit_end(sp, &sess, false);
        return false;
    }
    for (uint32_t ry = 0; ry < rh; ++ry) {
        for (uint32_t rx = 0; rx < rw; ++rx) {
            size_t soff = (size_t)(min_y + ry) * sp->width + (min_x + rx);
            bool   in_m = !sp->selection.active || (sp->selection.mask && sp->selection.mask[soff] != 0u);
            if (!in_m)
                continue;
            buf_mask[(size_t)ry * rw + rx] = 1u;
            buf_rgba[(size_t)ry * rw + rx] = cel->rgba[soff];
            if (cel->indexed)
                buf_idx[(size_t)ry * rw + rx] = cel->indexed[soff];
            cel->rgba[soff] = 0u;
            if (cel->indexed)
                cel->indexed[soff] = 0u;
        }
    }
    /* Mark cleared source bounding box dirty */
    sess.has_diff = true;
    sess.min_x    = min_x;
    sess.min_y    = min_y;
    sess.max_x    = max_x;
    sess.max_y    = max_y;

    int steps = ((rotate_90_cw_steps % 4) + 4) % 4;
    for (uint32_t ry = 0; ry < rh; ++ry) {
        for (uint32_t rx = 0; rx < rw; ++rx) {
            if (!buf_mask[(size_t)ry * rw + rx])
                continue;
            int tx = flip_h ? (int)(rw - 1u - rx) : (int)rx;
            int ty = flip_v ? (int)(rh - 1u - ry) : (int)ry;
            int tw = (int)rw, th = (int)rh;
            for (int s = 0; s < steps; ++s) {
                int nx = th - 1 - ty;
                int ny = tx;
                int nt = tw;
                tw     = th;
                th     = nt;
                tx     = nx;
                ty     = ny;
            }
            int fx = (int)min_x + tx + dx;
            int fy = (int)min_y + ty + dy;
            if (fx >= 0 && fy >= 0 && (uint32_t)fx < sp->width && (uint32_t)fy < sp->height) {
                size_t doff     = (size_t)fy * sp->width + (size_t)fx;
                cel->rgba[doff] = buf_rgba[(size_t)ry * rw + rx];
                if (cel->indexed)
                    cel->indexed[doff] = buf_idx[(size_t)ry * rw + rx];
                if ((uint32_t)fx < sess.min_x)
                    sess.min_x = (uint32_t)fx;
                if ((uint32_t)fx > sess.max_x)
                    sess.max_x = (uint32_t)fx;
                if ((uint32_t)fy < sess.min_y)
                    sess.min_y = (uint32_t)fy;
                if ((uint32_t)fy > sess.max_y)
                    sess.max_y = (uint32_t)fy;
            }
        }
    }
    free(buf_rgba);
    free(buf_idx);
    free(buf_mask);
    summa_pa__edit_end(sp, &sess, true);
    return true;
}

static bool summa_pa__apply_undo_entry(SummaPixelSprite* sp, const SummaPixelUndoEntry* e, bool redo) {
    SummaPixelCel* cel = summa_pa__cel_mut(sp, e->layer_idx, e->frame_idx);
    if (!cel || !cel->rgba || e->x + e->w > sp->width || e->y + e->h > sp->height)
        return false;
    const uint32_t* src_rgba = redo ? e->after_rgba : e->before_rgba;
    const uint8_t*  src_idx  = redo ? e->after_idx : e->before_idx;
    for (uint32_t row = 0; row < e->h; ++row) {
        size_t dst_off = (size_t)(e->y + row) * sp->width + e->x;
        size_t src_off = (size_t)row * e->w;
        memcpy(cel->rgba + dst_off, src_rgba + src_off, (size_t)e->w * sizeof(uint32_t));
        if (sp->indexed_mode && cel->indexed && src_idx)
            memcpy(cel->indexed + dst_off, src_idx + src_off, e->w);
    }
    return true;
}

bool summa_pixelart_undo(SummaPixelSprite* sp) {
    if (!sp || sp->undo_cursor == 0u)
        return false;
    const SummaPixelUndoEntry* e = &sp->undo_stack[--sp->undo_cursor];
    return summa_pa__apply_undo_entry(sp, e, false);
}

bool summa_pixelart_redo(SummaPixelSprite* sp) {
    if (!sp || sp->undo_cursor >= sp->undo_len)
        return false;
    const SummaPixelUndoEntry* e = &sp->undo_stack[sp->undo_cursor++];
    return summa_pa__apply_undo_entry(sp, e, true);
}

bool summa_pixelart_composite_frame(const SummaPixelSprite* sp, uint32_t frame_idx, uint8_t* out_rgba) {
    if (!sp || !out_rgba || frame_idx >= sp->frame_count)
        return false;
    size_t n = (size_t)sp->width * (size_t)sp->height;
    memset(out_rgba, 0, n * 4u);
    uint32_t* acc = (uint32_t*)out_rgba;
    for (size_t l = 0; l < sp->layer_count; ++l) {
        const SummaPixelLayer* layer = &sp->layers[l];
        if (!layer->visible || layer->opacity <= 0.0f)
            continue;
        const SummaPixelCel* cel = summa_pa__cel_const(sp, (uint32_t)l, frame_idx);
        if (!cel || !cel->rgba)
            continue;
        for (size_t p = 0; p < n; ++p)
            acc[p] = summa_pa__blend_rgba_px(acc[p], cel->rgba[p], layer->blend, layer->opacity);
    }
    return true;
}

bool summa_pixelart_composite_with_onion(
    const SummaPixelSprite* sp, uint32_t frame_idx, uint32_t prev_count, uint32_t next_count, uint8_t* out_rgba) {
    if (!sp || !out_rgba || frame_idx >= sp->frame_count)
        return false;
    size_t n = (size_t)sp->width * (size_t)sp->height;
    memset(out_rgba, 0, n * 4u);
    uint8_t* tmp = malloc(n * 4u);
    if (!tmp)
        return false;

    for (uint32_t d = prev_count; d >= 1u; --d) {
        if (frame_idx >= d) {
            summa_pixelart_composite_frame(sp, frame_idx - d, tmp);
            float alpha = 0.28f / (float)d;
            for (size_t p = 0; p < n; ++p) {
                uint8_t a = tmp[p * 4u + 3u];
                if (a > 0u) {
                    uint32_t tint = summa_pixel_pack((SummaPixelColor){64u, 180u, 255u, (uint8_t)(a * alpha)});
                    ((uint32_t*)out_rgba)[p] =
                        summa_pa__blend_rgba_px(((uint32_t*)out_rgba)[p], tint, SUMMA_PIXEL_BLEND_NORMAL, 1.0f);
                }
            }
        }
    }
    for (uint32_t d = next_count; d >= 1u; --d) {
        if (frame_idx + d < sp->frame_count) {
            summa_pixelart_composite_frame(sp, frame_idx + d, tmp);
            float alpha = 0.25f / (float)d;
            for (size_t p = 0; p < n; ++p) {
                uint8_t a = tmp[p * 4u + 3u];
                if (a > 0u) {
                    uint32_t tint = summa_pixel_pack((SummaPixelColor){110u, 235u, 110u, (uint8_t)(a * alpha)});
                    ((uint32_t*)out_rgba)[p] =
                        summa_pa__blend_rgba_px(((uint32_t*)out_rgba)[p], tint, SUMMA_PIXEL_BLEND_NORMAL, 1.0f);
                }
            }
        }
    }
    summa_pixelart_composite_frame(sp, frame_idx, tmp);
    for (size_t p = 0; p < n; ++p)
        ((uint32_t*)out_rgba)[p] =
            summa_pa__blend_rgba_px(((uint32_t*)out_rgba)[p], ((uint32_t*)tmp)[p], SUMMA_PIXEL_BLEND_NORMAL, 1.0f);
    free(tmp);
    return true;
}

bool summa_pixelart_composite_3x3(const SummaPixelSprite* sp, uint32_t frame_idx, uint8_t* out_rgba_3w_3h) {
    if (!sp || !out_rgba_3w_3h)
        return false;
    uint8_t* single = malloc((size_t)sp->width * (size_t)sp->height * 4u);
    if (!single)
        return false;
    bool ok = summa_pixelart_composite_frame(sp, frame_idx, single);
    if (ok) {
        uint32_t w3 = sp->width * 3u;
        for (uint32_t ty = 0; ty < 3u; ++ty) {
            for (uint32_t tx = 0; tx < 3u; ++tx) {
                for (uint32_t y = 0; y < sp->height; ++y) {
                    uint32_t dy = ty * sp->height + y;
                    memcpy(out_rgba_3w_3h + ((size_t)dy * w3 + (size_t)tx * sp->width) * 4u,
                           single + (size_t)y * sp->width * 4u,
                           (size_t)sp->width * 4u);
                }
            }
        }
    }
    free(single);
    return ok;
}

bool summa_pixelart_palette_load_preset(SummaPixelSprite* sp, const char* preset_name) {
    if (!sp)
        return false;
    static const uint32_t PICO8[16] = {
        0x00000000u,
        0xFFF1E8C2u,
        0xFF532B1Du,
        0xFF53257Eu,
        0xFF518700u,
        0xFF3652ABu,
        0xFF4F575Fu,
        0xFFC7C3C2u,
        0xFFF1F1FFu,
        0xFF4D00FFu,
        0xFF00A3FFu,
        0xFF27ECFFu,
        0xFF36E400u,
        0xFFFFAD29u,
        0xFF9C7683u,
        0xFFA877FFu,
    };
    static const uint32_t GAMEBOY[4]    = {0xFFE0F8D0u, 0xFF88C070u, 0xFF346856u, 0xFF081820u};
    static const uint32_t SWEETIE16[16] = {
        0xFF1A1C2Cu,
        0xFF5D275Du,
        0xFFB13E53u,
        0xFFEF7D57u,
        0xFFFFCD75u,
        0xFFA7F070u,
        0xFF38B764u,
        0xFF257179u,
        0xFF29366Fu,
        0xFF3B5DC9u,
        0xFF41A6F6u,
        0xFF73EFF7u,
        0xFFF4F4F4u,
        0xFF94B0C2u,
        0xFF566C86u,
        0xFF333C57u,
    };

    const char* name = preset_name ? preset_name : "pico8";
    memset(sp->palette, 0, sizeof(sp->palette));
    if (strcmp(name, "gameboy") == 0) {
        sp->palette_count = 4u;
        for (uint32_t i = 0; i < 4u; ++i)
            sp->palette[i] = (SummaPixelColor){
                (uint8_t)((GAMEBOY[i] >> 16u) & 0xFFu),
                (uint8_t)((GAMEBOY[i] >> 8u) & 0xFFu),
                (uint8_t)(GAMEBOY[i] & 0xFFu),
                255u,
            };
        return true;
    }
    if (strcmp(name, "sweetie16") == 0) {
        sp->palette_count = 16u;
        for (uint32_t i = 0; i < 16u; ++i)
            sp->palette[i] = (SummaPixelColor){
                (uint8_t)((SWEETIE16[i] >> 16u) & 0xFFu),
                (uint8_t)((SWEETIE16[i] >> 8u) & 0xFFu),
                (uint8_t)(SWEETIE16[i] & 0xFFu),
                255u,
            };
        return true;
    }
    /* Default PICO-8 + slot 0 transparent */
    sp->palette_count = 16u;
    for (uint32_t i = 0; i < 16u; ++i) {
        if (i == 0u)
            sp->palette[0] = (SummaPixelColor){0, 0, 0, 0};
        else
            sp->palette[i] = summa_pixel_unpack(PICO8[i]);
    }
    return true;
}

bool summa_pixelart_palette_generate_ramp(
    SummaPixelSprite* sp, uint8_t start_idx, uint32_t count, SummaPixelColor c0, SummaPixelColor c1) {
    if (!sp || count == 0u || (uint32_t)start_idx + count > 256u)
        return false;
    for (uint32_t i = 0; i < count; ++i) {
        float t                    = count > 1u ? (float)i / (float)(count - 1u) : 0.0f;
        sp->palette[start_idx + i] = (SummaPixelColor){
            (uint8_t)((float)c0.r + ((float)c1.r - (float)c0.r) * t + 0.5f),
            (uint8_t)((float)c0.g + ((float)c1.g - (float)c0.g) * t + 0.5f),
            (uint8_t)((float)c0.b + ((float)c1.b - (float)c0.b) * t + 0.5f),
            (uint8_t)((float)c0.a + ((float)c1.a - (float)c0.a) * t + 0.5f),
        };
    }
    if ((uint32_t)start_idx + count > sp->palette_count)
        sp->palette_count = (uint32_t)start_idx + count;
    return true;
}

void summa_pixelart_palette_swap_color(SummaPixelSprite* sp,
                                       uint8_t           from_idx,
                                       uint8_t           to_idx,
                                       SummaPixelColor   from_c,
                                       SummaPixelColor   to_c,
                                       bool              all_layers_and_frames) {
    if (!sp)
        return;
    uint32_t pfrom = summa_pixel_pack(from_c);
    uint32_t pto   = summa_pixel_pack(to_c);
    size_t   n     = (size_t)sp->width * (size_t)sp->height;
    for (size_t l = 0; l < sp->layer_count; ++l) {
        if (!all_layers_and_frames && l != sp->active_layer)
            continue;
        for (size_t f = 0; f < sp->frame_count; ++f) {
            if (!all_layers_and_frames && f != sp->active_frame)
                continue;
            SummaPixelCel* cel = &sp->cels[l * sp->frame_count + f];
            if (cel->linked_to_frame >= 0 || !cel->rgba)
                continue;
            for (size_t i = 0; i < n; ++i) {
                if (sp->indexed_mode && cel->indexed) {
                    if (cel->indexed[i] == from_idx) {
                        cel->indexed[i] = to_idx;
                        cel->rgba[i]    = pto;
                    }
                } else if (cel->rgba[i] == pfrom) {
                    cel->rgba[i] = pto;
                }
            }
        }
    }
}

bool summa_pixelart_palette_to_gpl(const SummaPixelSprite* sp, const char* name, char** out_text, size_t* out_len) {
    if (!sp || !out_text)
        return false;
    size_t cap = 256u + (size_t)sp->palette_count * 40u;
    char*  buf = malloc(cap);
    if (!buf)
        return false;
    int pos = snprintf(buf, cap, "GIMP Palette\nName: %s\n#\n", name && *name ? name : "Summa");
    for (uint32_t i = 0; i < sp->palette_count && (size_t)pos + 40u < cap; ++i) {
        pos += snprintf(buf + pos,
                        cap - (size_t)pos,
                        "%3u %3u %3u c%u\n",
                        sp->palette[i].r,
                        sp->palette[i].g,
                        sp->palette[i].b,
                        i);
    }
    *out_text = buf;
    if (out_len)
        *out_len = (size_t)pos;
    return true;
}

bool summa_pixelart_palette_from_gpl(SummaPixelSprite* sp, const char* text) {
    if (!sp || !text)
        return false;
    uint32_t    cnt = 0u;
    const char* p   = text;
    while (*p && cnt < 256u) {
        while (*p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n'))
            ++p;
        if (!*p)
            break;
        if (isdigit((unsigned char)*p)) {
            int r = 0, g = 0, b = 0;
            if (sscanf(p, "%d %d %d", &r, &g, &b) == 3) {
                sp->palette[cnt++] = (SummaPixelColor){
                    (uint8_t)(r < 0 ? 0 : (r > 255 ? 255 : r)),
                    (uint8_t)(g < 0 ? 0 : (g > 255 ? 255 : g)),
                    (uint8_t)(b < 0 ? 0 : (b > 255 ? 255 : b)),
                    255u,
                };
            }
        }
        while (*p && *p != '\n')
            ++p;
    }
    if (cnt == 0u)
        return false;
    sp->palette_count = cnt;
    return true;
}

bool summa_pixelart_palette_to_hex(const SummaPixelSprite* sp, char** out_text, size_t* out_len) {
    if (!sp || !out_text)
        return false;
    size_t cap = (size_t)sp->palette_count * 12u + 8u;
    char*  buf = malloc(cap);
    if (!buf)
        return false;
    int pos = 0;
    for (uint32_t i = 0; i < sp->palette_count && (size_t)pos + 12u < cap; ++i)
        pos += snprintf(
            buf + pos, cap - (size_t)pos, "%02x%02x%02x\n", sp->palette[i].r, sp->palette[i].g, sp->palette[i].b);
    *out_text = buf;
    if (out_len)
        *out_len = (size_t)pos;
    return true;
}

bool summa_pixelart_palette_from_hex(SummaPixelSprite* sp, const char* text) {
    if (!sp || !text)
        return false;
    uint32_t    cnt = 0u;
    const char* p   = text;
    while (*p && cnt < 256u) {
        while (*p && !isxdigit((unsigned char)*p))
            ++p;
        if (!*p)
            break;
        unsigned rgb = 0u;
        if (sscanf(p, "%6x", &rgb) == 1) {
            sp->palette[cnt++] = (SummaPixelColor){
                (uint8_t)((rgb >> 16u) & 0xFFu),
                (uint8_t)((rgb >> 8u) & 0xFFu),
                (uint8_t)(rgb & 0xFFu),
                255u,
            };
        }
        while (*p && *p != '\n' && *p != ' ' && *p != ',')
            ++p;
    }
    if (cnt == 0u)
        return false;
    sp->palette_count = cnt;
    return true;
}

bool summa_pixelart_to_dron_text(const SummaPixelSprite* sp, bool pretty, char** out_text, size_t* out_len) {
    if (!sp || !out_text)
        return false;
    SummaDron root = summa_dron_make_map();
    summa_dron_map_set(&root, summa_dron_make_keyword("version"), summa_dron_make_int(1));
    summa_dron_map_set(&root, summa_dron_make_keyword("width"), summa_dron_make_int((int64_t)sp->width));
    summa_dron_map_set(&root, summa_dron_make_keyword("height"), summa_dron_make_int((int64_t)sp->height));
    summa_dron_map_set(&root, summa_dron_make_keyword("indexed"), summa_dron_make_bool(sp->indexed_mode));
    summa_dron_map_set(&root, summa_dron_make_keyword("tile-mode"), summa_dron_make_int((int64_t)sp->tile_mode));
    summa_dron_map_set(&root, summa_dron_make_keyword("symmetry"), summa_dron_make_int((int64_t)sp->symmetry));

    SummaDron pal = summa_dron_make_list();
    for (uint32_t i = 0; i < sp->palette_count; ++i)
        summa_dron_list_push(&pal, summa_dron_make_int((int64_t)summa_pixel_pack(sp->palette[i])));
    summa_dron_map_set(&root, summa_dron_make_keyword("palette"), pal);

    SummaDron frames = summa_dron_make_list();
    for (size_t f = 0; f < sp->frame_count; ++f) {
        SummaDron fm = summa_dron_make_map();
        summa_dron_map_set(
            &fm, summa_dron_make_keyword("duration-ms"), summa_dron_make_int((int64_t)sp->frames[f].duration_ms));
        summa_dron_list_push(&frames, fm);
    }
    summa_dron_map_set(&root, summa_dron_make_keyword("frames"), frames);

    SummaDron layers = summa_dron_make_list();
    size_t    n_px   = (size_t)sp->width * (size_t)sp->height;
    for (size_t l = 0; l < sp->layer_count; ++l) {
        const SummaPixelLayer* lay = &sp->layers[l];
        SummaDron              lm  = summa_dron_make_map();
        summa_dron_map_set(&lm, summa_dron_make_keyword("name"), summa_dron_make_string(lay->name));
        summa_dron_map_set(&lm, summa_dron_make_keyword("blend"), summa_dron_make_int((int64_t)lay->blend));
        summa_dron_map_set(&lm, summa_dron_make_keyword("opacity"), summa_dron_make_float(lay->opacity));
        summa_dron_map_set(&lm, summa_dron_make_keyword("visible"), summa_dron_make_bool(lay->visible));
        summa_dron_map_set(&lm, summa_dron_make_keyword("locked"), summa_dron_make_bool(lay->locked));
        SummaDron cels = summa_dron_make_list();
        for (size_t f = 0; f < sp->frame_count; ++f) {
            const SummaPixelCel* cel = &sp->cels[l * sp->frame_count + f];
            SummaDron            cm  = summa_dron_make_map();
            summa_dron_map_set(
                &cm, summa_dron_make_keyword("linked-to"), summa_dron_make_int((int64_t)cel->linked_to_frame));
            if (cel->linked_to_frame < 0 && cel->rgba) {
                summa_dron_map_set(&cm,
                                   summa_dron_make_keyword("rgba"),
                                   summa_dron_make_bytes((const uint8_t*)cel->rgba, n_px * sizeof(uint32_t)));
                if (sp->indexed_mode && cel->indexed) {
                    summa_dron_map_set(&cm, summa_dron_make_keyword("idx"), summa_dron_make_bytes(cel->indexed, n_px));
                }
            }
            summa_dron_list_push(&cels, cm);
        }
        summa_dron_map_set(&lm, summa_dron_make_keyword("cels"), cels);
        summa_dron_list_push(&layers, lm);
    }
    summa_dron_map_set(&root, summa_dron_make_keyword("layers"), layers);

    SummaDron tags = summa_dron_make_list();
    for (size_t t = 0; t < sp->tag_count; ++t) {
        const SummaPixelTag* tg = &sp->tags[t];
        SummaDron            tm = summa_dron_make_map();
        summa_dron_map_set(&tm, summa_dron_make_keyword("name"), summa_dron_make_string(tg->name));
        summa_dron_map_set(&tm, summa_dron_make_keyword("start"), summa_dron_make_int((int64_t)tg->start_frame));
        summa_dron_map_set(&tm, summa_dron_make_keyword("end"), summa_dron_make_int((int64_t)tg->end_frame));
        summa_dron_map_set(&tm, summa_dron_make_keyword("mode"), summa_dron_make_int((int64_t)tg->mode));
        summa_dron_list_push(&tags, tm);
    }
    summa_dron_map_set(&root, summa_dron_make_keyword("tags"), tags);

    SummaDron            tagged = summa_dron_make_tagged("PixelSprite", root);
    SummaDronBytesResult res    = summa_dron_format_text(&tagged, pretty);
    summa_dron_free(&tagged);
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

bool summa_pixelart_from_dron_text(const char* text, SummaPixelSprite* out_sp, char* err_buf, size_t err_cap) {
    if (!text || !out_sp)
        return false;
    SummaDronResult parsed = summa_dron_parse_text(text, strlen(text));
    if (!parsed.ok) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "pixelart dron parse: %.160s", parsed.error.message);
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
    const SummaDron* wv   = summa_dron_map_get_keyword(m, "width");
    const SummaDron* hv   = summa_dron_map_get_keyword(m, "height");
    const SummaDron* idxv = summa_dron_map_get_keyword(m, "indexed");
    uint32_t         w    = (wv && wv->type == SummaDronInt && wv->as.integer > 0) ? (uint32_t)wv->as.integer : 16u;
    uint32_t         h    = (hv && hv->type == SummaDronInt && hv->as.integer > 0) ? (uint32_t)hv->as.integer : 16u;
    bool             idxm = (idxv && idxv->type == SummaDronBool) ? idxv->as.boolean : false;

    if (!summa_pixelart_init(out_sp, w, h, idxm)) {
        summa_dron_free(&parsed.value);
        return false;
    }
    const SummaDron* tmv = summa_dron_map_get_keyword(m, "tile-mode");
    const SummaDron* syv = summa_dron_map_get_keyword(m, "symmetry");
    if (tmv && tmv->type == SummaDronInt)
        out_sp->tile_mode = (SummaPixelTileMode)tmv->as.integer;
    if (syv && syv->type == SummaDronInt)
        out_sp->symmetry = (SummaPixelSymmetry)syv->as.integer;

    const SummaDron* palv = summa_dron_map_get_keyword(m, "palette");
    if (palv && palv->type == SummaDronList && palv->as.list.len > 0u) {
        uint32_t cnt          = palv->as.list.len > 256u ? 256u : (uint32_t)palv->as.list.len;
        out_sp->palette_count = cnt;
        for (uint32_t i = 0; i < cnt; ++i) {
            if (palv->as.list.items[i].type == SummaDronInt)
                out_sp->palette[i] = summa_pixel_unpack((uint32_t)palv->as.list.items[i].as.integer);
        }
    }

    const SummaDron* fv = summa_dron_map_get_keyword(m, "frames");
    if (fv && fv->type == SummaDronList && fv->as.list.len > 0u) {
        if (fv->as.list.items[0].type == SummaDronMap) {
            const SummaDron* dv = summa_dron_map_get_keyword(&fv->as.list.items[0], "duration-ms");
            if (dv && dv->type == SummaDronInt && dv->as.integer > 0)
                out_sp->frames[0].duration_ms = (uint32_t)dv->as.integer;
        }
        for (size_t f = 1u; f < fv->as.list.len; ++f) {
            uint32_t dur = 120u;
            if (fv->as.list.items[f].type == SummaDronMap) {
                const SummaDron* dv = summa_dron_map_get_keyword(&fv->as.list.items[f], "duration-ms");
                if (dv && dv->type == SummaDronInt && dv->as.integer > 0)
                    dur = (uint32_t)dv->as.integer;
            }
            summa_pixelart_add_frame(out_sp, dur, -1);
        }
    }

    const SummaDron* lv = summa_dron_map_get_keyword(m, "layers");
    if (lv && lv->type == SummaDronList && lv->as.list.len > 0u) {
        size_t n_px = (size_t)w * (size_t)h;
        for (size_t l = 0; l < lv->as.list.len; ++l) {
            if (l > 0u)
                summa_pixelart_add_layer(out_sp, nullptr, SUMMA_PIXEL_BLEND_NORMAL, 1.0f);
            const SummaDron* lm = &lv->as.list.items[l];
            if (lm->type != SummaDronMap)
                continue;
            SummaPixelLayer* lay = &out_sp->layers[l];
            const SummaDron* nv  = summa_dron_map_get_keyword(lm, "name");
            const SummaDron* bv  = summa_dron_map_get_keyword(lm, "blend");
            const SummaDron* ov  = summa_dron_map_get_keyword(lm, "opacity");
            const SummaDron* vv  = summa_dron_map_get_keyword(lm, "visible");
            const SummaDron* kv  = summa_dron_map_get_keyword(lm, "locked");
            if (nv && nv->type == SummaDronString && nv->as.slice.data)
                snprintf(lay->name, sizeof(lay->name), "%.*s", (int)nv->as.slice.len, nv->as.slice.data);
            if (bv && bv->type == SummaDronInt)
                lay->blend = (SummaPixelBlendMode)bv->as.integer;
            if (ov && (ov->type == SummaDronFloat || ov->type == SummaDronInt))
                lay->opacity = ov->type == SummaDronFloat ? (float)ov->as.floating : (float)ov->as.integer;
            if (vv && vv->type == SummaDronBool)
                lay->visible = vv->as.boolean;
            if (kv && kv->type == SummaDronBool)
                lay->locked = kv->as.boolean;

            const SummaDron* cv = summa_dron_map_get_keyword(lm, "cels");
            if (cv && cv->type == SummaDronList) {
                for (size_t f = 0; f < cv->as.list.len && f < out_sp->frame_count; ++f) {
                    const SummaDron* cm = &cv->as.list.items[f];
                    if (cm->type != SummaDronMap)
                        continue;
                    const SummaDron* ltv = summa_dron_map_get_keyword(cm, "linked-to");
                    if (ltv && ltv->type == SummaDronInt && ltv->as.integer >= 0) {
                        summa_pixelart_set_cel_link(out_sp, (uint32_t)l, (uint32_t)f, (int32_t)ltv->as.integer);
                        continue;
                    }
                    SummaPixelCel*   cel = &out_sp->cels[l * out_sp->frame_count + f];
                    const SummaDron* rb  = summa_dron_map_get_keyword(cm, "rgba");
                    if (rb && rb->type == SummaDronBytes && rb->as.slice.len >= n_px * sizeof(uint32_t) && cel->rgba)
                        memcpy(cel->rgba, rb->as.slice.data, n_px * sizeof(uint32_t));
                    const SummaDron* ib = summa_dron_map_get_keyword(cm, "idx");
                    if (ib && ib->type == SummaDronBytes && ib->as.slice.len >= n_px && cel->indexed)
                        memcpy(cel->indexed, ib->as.slice.data, n_px);
                }
            }
        }
    }

    const SummaDron* tv = summa_dron_map_get_keyword(m, "tags");
    if (tv && tv->type == SummaDronList) {
        for (size_t t = 0; t < tv->as.list.len; ++t) {
            const SummaDron* tm = &tv->as.list.items[t];
            if (tm->type != SummaDronMap)
                continue;
            const SummaDron* nv = summa_dron_map_get_keyword(tm, "name");
            const SummaDron* sv = summa_dron_map_get_keyword(tm, "start");
            const SummaDron* ev = summa_dron_map_get_keyword(tm, "end");
            const SummaDron* mv = summa_dron_map_get_keyword(tm, "mode");
            if (nv && nv->type == SummaDronString && nv->as.slice.data) {
                char nm[64];
                snprintf(nm, sizeof(nm), "%.*s", (int)nv->as.slice.len, nv->as.slice.data);
                uint32_t           st_f = (sv && sv->type == SummaDronInt) ? (uint32_t)sv->as.integer : 0u;
                uint32_t           en_f = (ev && ev->type == SummaDronInt) ? (uint32_t)ev->as.integer : 0u;
                SummaPixelClipMode md   = (mv && mv->type == SummaDronInt) ? (SummaPixelClipMode)mv->as.integer : 0;
                summa_pixelart_add_tag(out_sp, nm, st_f, en_f, md);
            }
        }
    }

    out_sp->active_frame = 0u;
    out_sp->active_layer = 0u;
    summa_dron_free(&parsed.value);
    return true;
}

bool summa_pixelart_build_atlas(const SummaPixelSprite* sp,
                                bool                    horizontal_strip,
                                uint32_t                padding,
                                SummaPixelAtlas*        out_atlas) {
    if (!sp || !out_atlas || sp->frame_count == 0u)
        return false;
    memset(out_atlas, 0, sizeof(*out_atlas));
    size_t fc   = sp->frame_count;
    size_t cols = horizontal_strip ? fc : 1u;
    if (!horizontal_strip) {
        while (cols * cols < fc)
            cols++;
    }
    size_t   rows = (fc + cols - 1u) / cols;
    uint32_t cw   = sp->width + padding * 2u;
    uint32_t ch   = sp->height + padding * 2u;
    uint32_t aw   = (uint32_t)(cols * cw);
    uint32_t ah   = (uint32_t)(rows * ch);

    out_atlas->width       = aw;
    out_atlas->height      = ah;
    out_atlas->frame_count = fc;
    out_atlas->rgba        = calloc((size_t)aw * (size_t)ah, 4u);
    out_atlas->frames      = calloc(fc, sizeof(SummaPixelAtlasFrame));
    uint8_t* tmp           = malloc((size_t)sp->width * (size_t)sp->height * 4u);
    if (!out_atlas->rgba || !out_atlas->frames || !tmp) {
        free(tmp);
        summa_pixelart_atlas_free(out_atlas);
        return false;
    }

    for (size_t f = 0; f < fc; ++f) {
        size_t   col = f % cols;
        size_t   row = f / cols;
        uint32_t ox  = (uint32_t)col * cw + padding;
        uint32_t oy  = (uint32_t)row * ch + padding;
        summa_pixelart_composite_frame(sp, (uint32_t)f, tmp);
        for (uint32_t y = 0; y < sp->height; ++y) {
            memcpy(out_atlas->rgba + ((size_t)(oy + y) * aw + ox) * 4u,
                   tmp + (size_t)y * sp->width * 4u,
                   (size_t)sp->width * 4u);
        }
        out_atlas->frames[f] = (SummaPixelAtlasFrame){
            .frame_idx   = (uint32_t)f,
            .x           = ox,
            .y           = oy,
            .w           = sp->width,
            .h           = sp->height,
            .duration_ms = sp->frames[f].duration_ms,
        };
    }
    free(tmp);
    return true;
}

void summa_pixelart_atlas_free(SummaPixelAtlas* atlas) {
    if (!atlas)
        return;
    free(atlas->rgba);
    free(atlas->frames);
    memset(atlas, 0, sizeof(*atlas));
}

bool summa_pixelart_atlas_to_dron_text(
    const SummaPixelAtlas* atlas, const SummaPixelSprite* sp, bool pretty, char** out_text, size_t* out_len) {
    if (!atlas || !sp || !out_text)
        return false;
    SummaDron m = summa_dron_make_map();
    summa_dron_map_set(&m, summa_dron_make_keyword("atlas-width"), summa_dron_make_int((int64_t)atlas->width));
    summa_dron_map_set(&m, summa_dron_make_keyword("atlas-height"), summa_dron_make_int((int64_t)atlas->height));
    SummaDron fl = summa_dron_make_list();
    for (size_t i = 0; i < atlas->frame_count; ++i) {
        SummaDron fm = summa_dron_make_map();
        summa_dron_map_set(
            &fm, summa_dron_make_keyword("frame"), summa_dron_make_int((int64_t)atlas->frames[i].frame_idx));
        summa_dron_map_set(&fm, summa_dron_make_keyword("x"), summa_dron_make_int((int64_t)atlas->frames[i].x));
        summa_dron_map_set(&fm, summa_dron_make_keyword("y"), summa_dron_make_int((int64_t)atlas->frames[i].y));
        summa_dron_map_set(&fm, summa_dron_make_keyword("w"), summa_dron_make_int((int64_t)atlas->frames[i].w));
        summa_dron_map_set(&fm, summa_dron_make_keyword("h"), summa_dron_make_int((int64_t)atlas->frames[i].h));
        summa_dron_map_set(
            &fm, summa_dron_make_keyword("duration-ms"), summa_dron_make_int((int64_t)atlas->frames[i].duration_ms));
        summa_dron_list_push(&fl, fm);
    }
    summa_dron_map_set(&m, summa_dron_make_keyword("frames"), fl);
    SummaDron tl = summa_dron_make_list();
    for (size_t i = 0; i < sp->tag_count; ++i) {
        SummaDron tm = summa_dron_make_map();
        summa_dron_map_set(&tm, summa_dron_make_keyword("name"), summa_dron_make_string(sp->tags[i].name));
        summa_dron_map_set(
            &tm, summa_dron_make_keyword("start"), summa_dron_make_int((int64_t)sp->tags[i].start_frame));
        summa_dron_map_set(&tm, summa_dron_make_keyword("end"), summa_dron_make_int((int64_t)sp->tags[i].end_frame));
        summa_dron_map_set(&tm, summa_dron_make_keyword("mode"), summa_dron_make_int((int64_t)sp->tags[i].mode));
        summa_dron_list_push(&tl, tm);
    }
    summa_dron_map_set(&m, summa_dron_make_keyword("tags"), tl);

    SummaDron            t   = summa_dron_make_tagged("SpriteAtlas", m);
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

bool summa_pixelart_atlas_to_json_text(
    const SummaPixelAtlas* atlas, const SummaPixelSprite* sp, bool pretty, char** out_text, size_t* out_len) {
    if (!atlas || !sp || !out_text)
        return false;
    SummaJsonValue root = summa_json_object();
    summa_json_object_set(&root, "atlasWidth", summa_json_number((double)atlas->width));
    summa_json_object_set(&root, "atlasHeight", summa_json_number((double)atlas->height));
    SummaJsonValue frames = summa_json_array();
    for (size_t i = 0; i < atlas->frame_count; ++i) {
        SummaJsonValue f = summa_json_object();
        summa_json_object_set(&f, "frame", summa_json_number((double)atlas->frames[i].frame_idx));
        summa_json_object_set(&f, "x", summa_json_number((double)atlas->frames[i].x));
        summa_json_object_set(&f, "y", summa_json_number((double)atlas->frames[i].y));
        summa_json_object_set(&f, "w", summa_json_number((double)atlas->frames[i].w));
        summa_json_object_set(&f, "h", summa_json_number((double)atlas->frames[i].h));
        summa_json_object_set(&f, "durationMs", summa_json_number((double)atlas->frames[i].duration_ms));
        summa_json_array_push(&frames, f);
    }
    summa_json_object_set(&root, "frames", frames);
    SummaJsonValue tags = summa_json_array();
    for (size_t i = 0; i < sp->tag_count; ++i) {
        SummaJsonValue t = summa_json_object();
        summa_json_object_set(&t, "name", summa_json_string(sp->tags[i].name));
        summa_json_object_set(&t, "start", summa_json_number((double)sp->tags[i].start_frame));
        summa_json_object_set(&t, "end", summa_json_number((double)sp->tags[i].end_frame));
        summa_json_object_set(&t, "mode", summa_json_number((double)sp->tags[i].mode));
        summa_json_array_push(&tags, t);
    }
    summa_json_object_set(&root, "tags", tags);
    SummaJsonStringResult res = summa_json_stringify(&root, pretty);
    summa_json_free(&root);
    if (!res.ok)
        return false;
    *out_text = res.data;
    if (out_len)
        *out_len = res.len;
    return true;
}

#endif /* SUMMA_PIXELART_IMPLEMENTATION_ONCE */
#endif /* SUMMA_PIXELART_IMPLEMENTATION */
