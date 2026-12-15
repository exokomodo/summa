#include "km_stb_bridge.h"

#include <komodo/km_draw.h>
#include <komodo/km_ttf.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static float km_clamp_font_scale(float s) {
    if (!(s > 0.0f) || !isfinite(s))
        return 1.0f;
    if (s < 0.5f)
        return 0.5f;
    if (s > 4.0f)
        return 4.0f;
    return s;
}

bool km_ttf_bake_ascii_rgba(const uint8_t* ttf_bytes,
                            size_t         ttf_len,
                            float          pixel_height,
                            uint8_t**      out_rgba,
                            uint32_t*      out_w,
                            uint32_t*      out_h,
                            float*         out_ascent,
                            float*         out_descent,
                            float*         out_line_gap,
                            KmGlyph        out_glyphs[96]) {
    if (!out_glyphs)
        return false;
    KmBakedGlyphInfo baked[96] = {0};
    if (!km_stb_bake_ttf_ascii(
            ttf_bytes, ttf_len, pixel_height, out_rgba, out_w, out_h, out_ascent, out_descent, out_line_gap, baked)) {
        return false;
    }
    for (int i = 0; i < 96; ++i) {
        out_glyphs[i] = (KmGlyph){
            .x0       = baked[i].x0,
            .y0       = baked[i].y0,
            .x1       = baked[i].x1,
            .y1       = baked[i].y1,
            .xoff     = baked[i].xoff,
            .yoff     = baked[i].yoff,
            .xadvance = baked[i].xadvance,
        };
    }
    return true;
}

static bool km_font_bake_slot(KmFont*         f,
                              KmTextureStore* textures,
                              const uint8_t*  ttf_bytes,
                              size_t          ttf_len,
                              float           logical_height,
                              float           raster_scale) {
    if (!f || !textures || !ttf_bytes || ttf_len == 0u)
        return false;
    logical_height = logical_height > 1.0f ? logical_height : 16.0f;
    raster_scale   = km_clamp_font_scale(raster_scale);

    uint8_t* rgba      = nullptr;
    uint32_t atlas_w   = 0u;
    uint32_t atlas_h   = 0u;
    float    ascent    = 0.0f;
    float    descent   = 0.0f;
    float    line_gap  = 0.0f;
    KmGlyph  baked[96] = {0};
    if (!km_ttf_bake_ascii_rgba(ttf_bytes,
                                ttf_len,
                                logical_height * raster_scale,
                                &rgba,
                                &atlas_w,
                                &atlas_h,
                                &ascent,
                                &descent,
                                &line_gap,
                                baked)) {
        return false;
    }

    KmTextureId tex = km_texture_create_rgba(textures, atlas_w, atlas_h, rgba, KM_FILTER_NEAREST);
    free(rgba);
    if (tex == 0u)
        return false;

    if (f->atlas_tex != 0u)
        km_texture_destroy(textures, f->atlas_tex);

    float inv       = 1.0f / raster_scale;
    f->atlas_tex    = tex;
    f->pixel_height = logical_height;
    f->raster_scale = raster_scale;
    f->ascent       = ascent * inv;
    f->descent      = descent * inv;
    f->line_gap     = line_gap * inv;
    f->line_height  = f->ascent - f->descent + f->line_gap;
    if (f->line_height < f->pixel_height * 0.75f)
        f->line_height = f->pixel_height;
    for (int i = 0; i < 96; ++i) {
        f->glyphs[i] = (KmGlyph){
            .x0       = baked[i].x0,
            .y0       = baked[i].y0,
            .x1       = baked[i].x1,
            .y1       = baked[i].y1,
            .xoff     = baked[i].xoff * inv,
            .yoff     = baked[i].yoff * inv,
            .xadvance = baked[i].xadvance * inv,
        };
    }
    return true;
}

void km_font_store_init(KmFontStore* fonts) {
    if (!fonts)
        return;
    memset(fonts, 0, sizeof(*fonts));
    fonts->pixel_scale = 1.0f;
}

void km_font_store_free(KmFontStore* fonts) {
    if (!fonts)
        return;
    for (uint32_t i = 0; i < KM_MAX_FONTS; ++i) {
        free(fonts->slots[i].ttf_bytes);
    }
    memset(fonts, 0, sizeof(*fonts));
}

KmFontId km_font_load_ttf_memory(
    KmFontStore* fonts, KmTextureStore* textures, const uint8_t* ttf_bytes, size_t ttf_len, float pixel_height) {
    if (!fonts || !textures || !ttf_bytes || ttf_len == 0u)
        return 0u;
    uint32_t slot_idx = KM_MAX_FONTS;
    for (uint32_t i = 0; i < KM_MAX_FONTS; ++i) {
        if (!fonts->slots[i].in_use) {
            slot_idx = i;
            break;
        }
    }
    if (slot_idx >= KM_MAX_FONTS)
        return 0u;

    uint8_t* copy = malloc(ttf_len);
    if (!copy)
        return 0u;
    memcpy(copy, ttf_bytes, ttf_len);

    KmFont* f = &fonts->slots[slot_idx];
    memset(f, 0, sizeof(*f));
    float scale = fonts->pixel_scale > 0.0f ? km_clamp_font_scale(fonts->pixel_scale) : 1.0f;
    if (!km_font_bake_slot(f, textures, copy, ttf_len, pixel_height, scale)) {
        free(copy);
        memset(f, 0, sizeof(*f));
        return 0u;
    }
    f->ttf_bytes = copy;
    f->ttf_len   = ttf_len;
    f->in_use    = true;
    return slot_idx + 1u;
}

KmFontId km_font_load_ttf_file(KmFontStore* fonts, KmTextureStore* textures, const char* path, float pixel_height) {
    if (!fonts || !textures || !path)
        return 0u;
    FILE* f = fopen(path, "rb");
    if (!f)
        return 0u;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return 0u;
    }
    long sz = ftell(f);
    if (sz <= 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return 0u;
    }
    uint8_t* bytes = malloc((size_t)sz);
    if (!bytes) {
        fclose(f);
        return 0u;
    }
    size_t n = fread(bytes, 1u, (size_t)sz, f);
    fclose(f);
    if (n != (size_t)sz) {
        free(bytes);
        return 0u;
    }
    KmFontId id = km_font_load_ttf_memory(fonts, textures, bytes, n, pixel_height);
    free(bytes);
    return id;
}

void km_font_destroy(KmFontStore* fonts, KmTextureStore* textures, KmFontId id) {
    if (!fonts || id == 0u || id > KM_MAX_FONTS)
        return;
    KmFont* f = &fonts->slots[id - 1u];
    if (!f->in_use)
        return;
    if (textures && f->atlas_tex != 0u)
        km_texture_destroy(textures, f->atlas_tex);
    free(f->ttf_bytes);
    memset(f, 0, sizeof(*f));
}

bool km_font_store_set_pixel_scale(KmFontStore* fonts, KmTextureStore* textures, float pixel_scale) {
    if (!fonts || !textures)
        return false;
    float target       = km_clamp_font_scale(pixel_scale);
    fonts->pixel_scale = target;
    bool ok            = true;
    for (uint32_t i = 0; i < KM_MAX_FONTS; ++i) {
        KmFont* f = &fonts->slots[i];
        if (!f->in_use || !f->ttf_bytes || f->ttf_len == 0u)
            continue;
        if (fabsf(f->raster_scale - target) < 0.01f)
            continue;
        if (!km_font_bake_slot(f, textures, f->ttf_bytes, f->ttf_len, f->pixel_height, target)) {
            ok = false;
        }
    }
    return ok;
}

const KmFont* km_font_get(const KmFontStore* fonts, KmFontId id) {
    if (!fonts || id == 0u || id > KM_MAX_FONTS)
        return nullptr;
    const KmFont* f = &fonts->slots[id - 1u];
    return f->in_use ? f : nullptr;
}

KmVec2 km_font_measure_text(const KmFontStore* fonts, KmFontId font_id, const char* text) {
    if (!text || !*text)
        return (KmVec2){0.0f, 0.0f};
    if (font_id == 0u)
        return km_measure_text(text, 1.0f);
    const KmFont* f = km_font_get(fonts, font_id);
    if (!f)
        return km_measure_text(text, 1.0f);

    float max_w = 0.0f;
    float cur_w = 0.0f;
    int   lines = 1;
    for (const char* p = text; *p; ++p) {
        unsigned char uc = (unsigned char)*p;
        if (uc == '\n') {
            if (cur_w > max_w)
                max_w = cur_w;
            cur_w = 0.0f;
            lines++;
            continue;
        }
        int gi = (uc >= 32u && uc <= 126u) ? (int)(uc - 32u) : 95;
        cur_w += f->glyphs[gi].xadvance;
    }
    if (cur_w > max_w)
        max_w = cur_w;
    return (KmVec2){max_w, (float)lines * f->line_height};
}
