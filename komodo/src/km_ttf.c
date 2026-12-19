#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <dirent.h>
#include <komodo/km_draw.h>
#include <komodo/km_ttf.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

enum {
    KM_FONT_MAX_FILE_BYTES = 32 * 1024 * 1024,
    KM_FONT_MAX_GLYPH_DIM  = 512,
    KM_FONT_MAX_ATLAS_DIM  = 4096u,
    KM_FONT_SCAN_MAX_DEPTH = 3,
    KM_FONT_PATH_CAP       = 1024,
};

static const char* const KM_CURATED_MONO_PATHS[] = {
    "/System/Library/Fonts/SFNSMono.ttf",
    "/System/Library/Fonts/Monaco.ttf",
    "/System/Library/Fonts/Supplemental/Andale Mono.ttf",
    "/System/Library/Fonts/Menlo.ttc",
    "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
    "/usr/share/fonts/truetype/noto/NotoSansMono-Regular.ttf",
    "/usr/share/fonts/TTF/DejaVuSansMono.ttf",
    "/usr/share/fonts/liberation-mono/LiberationMono-Regular.ttf",
    "/usr/share/fonts/noto/NotoSansMono-Regular.ttf",
};

static const char* const KM_CURATED_SYMBOL_FALLBACK_PATHS[] = {
    "/System/Library/Fonts/Apple Symbols.ttf",
    "/System/Library/Fonts/SFNSMono.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
    "/usr/share/fonts/TTF/DejaVuSansMono.ttf",
    "/usr/share/fonts/truetype/noto/NotoSansMono-Regular.ttf",
    "/usr/share/fonts/noto/NotoSansMono-Regular.ttf",
};

static float km_clamp_font_scale(float s) {
    if (!(s > 0.0f) || !isfinite(s))
        return 1.0f;
    if (s < 0.5f)
        return 0.5f;
    if (s > 4.0f)
        return 4.0f;
    return s;
}

static uint32_t km_hash_cp(uint32_t cp) {
    uint32_t h = cp * 2654435761u;
    h ^= h >> 16u;
    return h;
}

static uint8_t* km_font_read_file_bytes(const char* path, size_t* out_len) {
    if (out_len)
        *out_len = 0u;
    if (!path || !path[0])
        return nullptr;
    FILE* f = fopen(path, "rb");
    if (!f)
        return nullptr;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return nullptr;
    }
    long sz = ftell(f);
    if (sz <= 12 || sz > (long)KM_FONT_MAX_FILE_BYTES || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return nullptr;
    }
    uint8_t* bytes = malloc((size_t)sz);
    if (!bytes) {
        fclose(f);
        return nullptr;
    }
    size_t n = fread(bytes, 1u, (size_t)sz, f);
    fclose(f);
    if (n != (size_t)sz) {
        free(bytes);
        return nullptr;
    }
    if (out_len)
        *out_len = n;
    return bytes;
}

static bool km_font_is_cell_fill_cp(uint32_t cp) {
    return (cp >= 0xE0B0u && cp <= 0xE0D7u) || (cp >= 0x2500u && cp <= 0x259Fu);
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
    if (!ttf_bytes || ttf_len < 12u || !out_rgba || !out_w || !out_h || !out_glyphs)
        return false;
    if (pixel_height <= 1.0f)
        pixel_height = 16.0f;

    SummaTtfFont font = {0};
    if (summa_ttf_init(&font, ttf_bytes, ttf_len, 0u) != SUMMA_TTF_OK)
        return false;

    SummaTtfAtlas atlas = summa_ttf_bake_range(&font, pixel_height, 32u, 95u, 4u);
    if (atlas.error != SUMMA_TTF_OK || !atlas.pixels || !atlas.glyphs) {
        summa_ttf_atlas_free(&atlas);
        return false;
    }

    if (out_ascent)
        *out_ascent = atlas.ascent;
    if (out_descent)
        *out_descent = atlas.descent;
    if (out_line_gap)
        *out_line_gap = atlas.line_gap;

    for (uint32_t i = 0u; i < 95u; ++i) {
        out_glyphs[i] = (KmGlyph){
            .x0       = atlas.glyphs[i].x0,
            .y0       = atlas.glyphs[i].y0,
            .x1       = atlas.glyphs[i].x1,
            .y1       = atlas.glyphs[i].y1,
            .xoff     = atlas.glyphs[i].xoff,
            .yoff     = atlas.glyphs[i].yoff,
            .xadvance = atlas.glyphs[i].xadvance,
        };
    }
    /* Slot 95 serves as fallback ('?') */
    out_glyphs[95] = out_glyphs['?' - 32];

    *out_rgba = atlas.pixels;
    *out_w    = atlas.width;
    *out_h    = atlas.height;
    free(atlas.glyphs);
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

    SummaTtfFont parsed = {0};
    if (summa_ttf_init(&parsed, ttf_bytes, ttf_len, 0u) != SUMMA_TTF_OK)
        return false;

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

    float    inv    = 1.0f / raster_scale;
    uint32_t max_y  = 0u;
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
        if (baked[i].y1 > (float)max_y)
            max_y = (uint32_t)ceilf(baked[i].y1);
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
    f->ttf       = parsed;
    f->ttf_ready = true;
    f->atlas_w   = atlas_w;
    f->atlas_h   = atlas_h;
    f->shelf_x   = 1u;
    f->shelf_y   = max_y + 2u;
    f->shelf_h   = 0u;
    if (f->unicode_glyphs && f->unicode_cap > 0u) {
        memset(f->unicode_glyphs, 0, f->unicode_cap * sizeof(KmUnicodeGlyphEntry));
        f->unicode_count = 0u;
    }
    return true;
}

static void km_font_free_slot_allocs(KmFont* f) {
    free(f->ttf_bytes);
    f->ttf_bytes = nullptr;
    f->ttf_len   = 0u;
    free(f->unicode_glyphs);
    f->unicode_glyphs = nullptr;
    f->unicode_cap    = 0u;
    f->unicode_count  = 0u;
    for (uint32_t i = 0u; i < f->fallback_count && i < KM_FONT_MAX_FALLBACKS; ++i) {
        free(f->fallbacks[i].ttf_bytes);
        f->fallbacks[i].ttf_bytes = nullptr;
        f->fallbacks[i].ttf_len   = 0u;
    }
    f->fallback_count = 0u;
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
        km_font_free_slot_allocs(&fonts->slots[i]);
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
    size_t   len   = 0u;
    uint8_t* bytes = km_font_read_file_bytes(path, &len);
    if (!bytes)
        return 0u;
    KmFontId id = km_font_load_ttf_memory(fonts, textures, bytes, len, pixel_height);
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
    km_font_free_slot_allocs(f);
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

static KmFont* km_font_get_mut(KmFontStore* fonts, KmFontId id) {
    if (!fonts || id == 0u || id > KM_MAX_FONTS)
        return nullptr;
    KmFont* f = &fonts->slots[id - 1u];
    return f->in_use ? f : nullptr;
}

static void km_font_clear_unicode_cache(KmFont* f) {
    if (f && f->unicode_glyphs && f->unicode_cap > 0u) {
        memset(f->unicode_glyphs, 0, f->unicode_cap * sizeof(KmUnicodeGlyphEntry));
        f->unicode_count = 0u;
    }
}

bool km_font_add_fallback_memory(KmFontStore* fonts, KmFontId id, const uint8_t* bytes, size_t len) {
    KmFont* f = km_font_get_mut(fonts, id);
    if (!f || !bytes || len < 12u || f->fallback_count >= KM_FONT_MAX_FALLBACKS)
        return false;
    uint8_t* copy = malloc(len);
    if (!copy)
        return false;
    memcpy(copy, bytes, len);
    SummaTtfFont parsed = {0};
    if (summa_ttf_init(&parsed, copy, len, 0u) != SUMMA_TTF_OK) {
        free(copy);
        return false;
    }
    KmFontFallback* fb = &f->fallbacks[f->fallback_count++];
    fb->ttf_bytes      = copy;
    fb->ttf_len        = len;
    fb->ttf            = parsed;
    /* Invalidate cached negative/fallback lookups so the new face takes effect. */
    km_font_clear_unicode_cache(f);
    return true;
}

bool km_font_add_fallback_file(KmFontStore* fonts, KmFontId id, const char* path) {
    if (!fonts || id == 0u || !path || !path[0])
        return false;
    size_t   len   = 0u;
    uint8_t* bytes = km_font_read_file_bytes(path, &len);
    if (!bytes)
        return false;
    bool ok = km_font_add_fallback_memory(fonts, id, bytes, len);
    free(bytes);
    return ok;
}

bool km_font_copy_fallbacks(KmFontStore* fonts, KmFontId dst_id, KmFontId src_id) {
    KmFont*       dst = km_font_get_mut(fonts, dst_id);
    const KmFont* src = km_font_get(fonts, src_id);
    if (!dst || !src || dst == src)
        return false;
    bool ok = true;
    for (uint32_t i = 0u; i < src->fallback_count; ++i) {
        if (dst->fallback_count >= KM_FONT_MAX_FALLBACKS)
            break;
        if (!km_font_add_fallback_memory(fonts, dst_id, src->fallbacks[i].ttf_bytes, src->fallbacks[i].ttf_len)) {
            ok = false;
        }
    }
    return ok;
}

static bool km_font_resolve_face(
    const KmFont* f, uint32_t cp, const SummaTtfFont** out_face, uint32_t* out_gid, uint8_t* out_idx) {
    if (!f || cp == 0u)
        return false;
    if (f->ttf_ready) {
        uint32_t gid = summa_ttf_find_glyph(&f->ttf, cp);
        if (gid != 0u) {
            if (out_face)
                *out_face = &f->ttf;
            if (out_gid)
                *out_gid = gid;
            if (out_idx)
                *out_idx = 0u;
            return true;
        }
    }
    for (uint32_t i = 0u; i < f->fallback_count; ++i) {
        uint32_t gid = summa_ttf_find_glyph(&f->fallbacks[i].ttf, cp);
        if (gid != 0u) {
            if (out_face)
                *out_face = &f->fallbacks[i].ttf;
            if (out_gid)
                *out_gid = gid;
            if (out_idx)
                *out_idx = (uint8_t)(i + 1u);
            return true;
        }
    }
    return false;
}

bool km_font_has_glyph(const KmFont* f, uint32_t cp) {
    if (!f || cp < 32u)
        return false;
    if (cp <= 126u)
        return true;
    return km_font_resolve_face(f, cp, nullptr, nullptr, nullptr);
}

static const KmUnicodeGlyphEntry* km_font_find_unicode_entry(const KmFont* f, uint32_t cp) {
    if (!f || !f->unicode_glyphs || f->unicode_cap == 0u)
        return nullptr;
    size_t mask = f->unicode_cap - 1u;
    size_t idx  = (size_t)km_hash_cp(cp) & mask;
    for (size_t step = 0u; step < f->unicode_cap; ++step) {
        const KmUnicodeGlyphEntry* e = &f->unicode_glyphs[idx];
        if (e->state == 0u)
            return nullptr;
        if (e->cp == cp)
            return e;
        idx = (idx + 1u) & mask;
    }
    return nullptr;
}

static bool km_font_unicode_insert(KmFont* f, uint32_t cp, const KmGlyph* glyph, uint8_t state, uint8_t face_idx) {
    if (!f)
        return false;
    if (f->unicode_cap == 0u || (f->unicode_count + 1u) * 10u >= f->unicode_cap * 7u) {
        size_t               new_cap = f->unicode_cap ? f->unicode_cap * 2u : 128u;
        KmUnicodeGlyphEntry* table   = calloc(new_cap, sizeof(KmUnicodeGlyphEntry));
        if (!table)
            return false;
        size_t mask = new_cap - 1u;
        for (size_t i = 0u; i < f->unicode_cap; ++i) {
            if (f->unicode_glyphs[i].state == 0u)
                continue;
            size_t slot = (size_t)km_hash_cp(f->unicode_glyphs[i].cp) & mask;
            while (table[slot].state != 0u)
                slot = (slot + 1u) & mask;
            table[slot] = f->unicode_glyphs[i];
        }
        free(f->unicode_glyphs);
        f->unicode_glyphs = table;
        f->unicode_cap    = new_cap;
    }
    size_t mask = f->unicode_cap - 1u;
    size_t idx  = (size_t)km_hash_cp(cp) & mask;
    while (f->unicode_glyphs[idx].state != 0u) {
        if (f->unicode_glyphs[idx].cp == cp) {
            f->unicode_glyphs[idx].glyph    = glyph ? *glyph : (KmGlyph){0};
            f->unicode_glyphs[idx].state    = state;
            f->unicode_glyphs[idx].face_idx = face_idx;
            return true;
        }
        idx = (idx + 1u) & mask;
    }
    f->unicode_glyphs[idx] = (KmUnicodeGlyphEntry){
        .cp       = cp,
        .glyph    = glyph ? *glyph : (KmGlyph){0},
        .state    = state,
        .face_idx = face_idx,
    };
    f->unicode_count++;
    return true;
}

const KmGlyph* km_font_lookup_glyph(const KmFont* f, uint32_t cp, bool* out_found) {
    if (!f) {
        if (out_found)
            *out_found = false;
        return nullptr;
    }
    if (cp >= 32u && cp <= 126u) {
        if (out_found)
            *out_found = true;
        return &f->glyphs[cp - 32u];
    }
    const KmUnicodeGlyphEntry* e = km_font_find_unicode_entry(f, cp);
    if (e && e->state == 1u) {
        if (out_found)
            *out_found = true;
        return &e->glyph;
    }
    if (out_found)
        *out_found = false;
    return &f->glyphs[95];
}

float km_font_codepoint_advance(const KmFont* f, uint32_t cp) {
    if (!f)
        return 0.0f;
    if (cp == '\t')
        return f->glyphs[0].xadvance;
    if (cp >= 32u && cp <= 126u)
        return f->glyphs[cp - 32u].xadvance;
    const KmUnicodeGlyphEntry* e = km_font_find_unicode_entry(f, cp);
    if (e && e->state == 1u)
        return e->glyph.xadvance;
    const SummaTtfFont* face     = nullptr;
    uint32_t            gid      = 0u;
    uint8_t             face_idx = 0u;
    if (km_font_resolve_face(f, cp, &face, &gid, &face_idx)) {
        if (face_idx > 0u) {
            return f->glyphs['M' - 32].xadvance > 1.0f ? f->glyphs['M' - 32].xadvance : f->pixel_height * 0.6f;
        }
        float            rs = f->raster_scale > 0.0f ? f->raster_scale : 1.0f;
        float            s  = summa_ttf_scale_for_pixel_height(face, f->pixel_height * rs);
        SummaTtfHMetrics hm = summa_ttf_glyph_hmetrics(face, gid);
        return ((float)hm.advance_width * s) / rs;
    }
    return f->glyphs[95].xadvance;
}

bool km_font_ensure_codepoint(KmFontStore* fonts, KmTextureStore* textures, KmFontId font_id, uint32_t cp) {
    KmFont* f = km_font_get_mut(fonts, font_id);
    if (!f || !textures || cp < 32u)
        return false;
    if (cp <= 126u)
        return true;

    const KmUnicodeGlyphEntry* existing = km_font_find_unicode_entry(f, cp);
    if (existing)
        return existing->state == 1u;

    const SummaTtfFont* face     = nullptr;
    uint32_t            gid      = 0u;
    uint8_t             face_idx = 0u;
    if (!km_font_resolve_face(f, cp, &face, &gid, &face_idx)) {
        km_font_unicode_insert(f, cp, nullptr, 2u, 0u);
        return false;
    }

    float rs             = f->raster_scale > 0.0f ? f->raster_scale : 1.0f;
    float logical_cell_w = f->glyphs['M' - 32].xadvance > 1.0f ? f->glyphs['M' - 32].xadvance : f->pixel_height * 0.6f;
    float logical_line_h = (f->ascent - f->descent) > 1.0f ? (f->ascent - f->descent) : f->pixel_height;
    float cell_w_px      = logical_cell_w * rs;
    float line_h_px      = logical_line_h * rs;
    float asc_px         = f->ascent * rs;
    float desc_px        = f->descent * rs;
    SummaTtfHMetrics hm  = summa_ttf_glyph_hmetrics(face, gid);

    float       sx      = summa_ttf_scale_for_pixel_height(face, f->pixel_height * rs);
    float       sy      = sx;
    SummaTtfBox raw_box = {0};
    bool        has_raw = summa_ttf_glyph_box(face, gid, &raw_box);
    float       xoff_px = 0.0f;
    float       yoff_px = 0.0f;
    float       xadv_px = (face_idx > 0u) ? cell_w_px : ((float)hm.advance_width * sx);

    if (!has_raw) {
        KmGlyph empty = {.xadvance = xadv_px / rs};
        km_font_unicode_insert(f, cp, &empty, 1u, face_idx);
        return true;
    }

    SummaTtfBox box = {0};
    if (face_idx > 0u) {
        if (km_font_is_cell_fill_cp(cp)) {
            float face_lh = (float)((int32_t)face->ascent - (int32_t)face->descent);
            float face_w  = hm.advance_width > 0 ? (float)hm.advance_width : (float)(raw_box.x1 - raw_box.x0);
            if (face_w < 1.0f)
                face_w = (float)(face->units_per_em ? face->units_per_em : 1000u);
            if (face_lh < 1.0f)
                face_lh = (float)(face->units_per_em ? face->units_per_em : 1000u);
            sx = cell_w_px / face_w;
            sy = line_h_px / face_lh;
            if (!summa_ttf_glyph_bitmap_box(face, gid, sx, sy, &box)) {
                KmGlyph empty = {.xadvance = xadv_px / rs};
                km_font_unicode_insert(f, cp, &empty, 1u, face_idx);
                return true;
            }
            xoff_px = (float)box.x0;
            yoff_px = (float)box.y0;
        } else {
            if (!summa_ttf_glyph_bitmap_box(face, gid, sx, sy, &box)) {
                KmGlyph empty = {.xadvance = xadv_px / rs};
                km_font_unicode_insert(f, cp, &empty, 1u, face_idx);
                return true;
            }
            int32_t gw0 = box.x1 - box.x0;
            int32_t gh0 = box.y1 - box.y0;
            if ((float)gw0 > cell_w_px * 1.05f || (float)gh0 > line_h_px * 1.05f) {
                float kx = (gw0 > 0) ? (cell_w_px / (float)gw0) : 1.0f;
                float ky = (gh0 > 0) ? (line_h_px / (float)gh0) : 1.0f;
                float k  = kx < ky ? kx : ky;
                if (k > 0.0f && k < 1.0f) {
                    sx *= k;
                    sy *= k;
                    summa_ttf_glyph_bitmap_box(face, gid, sx, sy, &box);
                }
            }
            float gw_f = (float)(box.x1 - box.x0);
            float gh_f = (float)(box.y1 - box.y0);
            xoff_px    = (cell_w_px - gw_f) * 0.5f;
            yoff_px    = -0.5f * (asc_px + desc_px) - 0.5f * gh_f;
        }
    } else {
        if (!summa_ttf_glyph_bitmap_box(face, gid, sx, sy, &box)) {
            KmGlyph empty = {.xadvance = xadv_px / rs};
            km_font_unicode_insert(f, cp, &empty, 1u, face_idx);
            return true;
        }
        xoff_px = (float)box.x0;
        yoff_px = (float)box.y0;
    }

    int32_t gw = box.x1 - box.x0;
    int32_t gh = box.y1 - box.y0;
    if (gw <= 0 || gh <= 0) {
        KmGlyph empty = {.xadvance = xadv_px / rs};
        km_font_unicode_insert(f, cp, &empty, 1u, face_idx);
        return true;
    }
    if (gw > KM_FONT_MAX_GLYPH_DIM || gh > KM_FONT_MAX_GLYPH_DIM) {
        float k = (float)KM_FONT_MAX_GLYPH_DIM / (float)(gw > gh ? gw : gh);
        sx *= k;
        sy *= k;
        if (!summa_ttf_glyph_bitmap_box(face, gid, sx, sy, &box)) {
            km_font_unicode_insert(f, cp, nullptr, 2u, face_idx);
            return false;
        }
        gw = box.x1 - box.x0;
        gh = box.y1 - box.y0;
        if (gw <= 0 || gh <= 0 || gw > KM_FONT_MAX_GLYPH_DIM || gh > KM_FONT_MAX_GLYPH_DIM) {
            km_font_unicode_insert(f, cp, nullptr, 2u, face_idx);
            return false;
        }
        if (face_idx == 0u) {
            xoff_px = (float)box.x0;
            yoff_px = (float)box.y0;
        } else {
            xoff_px = (cell_w_px - (float)gw) * 0.5f;
            yoff_px = -0.5f * (asc_px + desc_px) - 0.5f * (float)gh;
        }
    }

    uint32_t ugw = (uint32_t)gw;
    uint32_t ugh = (uint32_t)gh;
    if (f->shelf_x + ugw + 1u > f->atlas_w) {
        f->shelf_x = 1u;
        f->shelf_y += f->shelf_h + 1u;
        f->shelf_h = 0u;
    }
    while (f->shelf_y + ugh + 1u > f->atlas_h || ugw + 2u > f->atlas_w) {
        uint32_t cur_dim = f->atlas_w > f->atlas_h ? f->atlas_w : f->atlas_h;
        uint32_t new_dim = cur_dim ? cur_dim * 2u : 256u;
        if (new_dim > KM_FONT_MAX_ATLAS_DIM) {
            km_font_unicode_insert(f, cp, nullptr, 2u, face_idx);
            return false;
        }
        if (!km_texture_resize_preserve_rgba(textures, f->atlas_tex, new_dim, new_dim)) {
            km_font_unicode_insert(f, cp, nullptr, 2u, face_idx);
            return false;
        }
        f->atlas_w = new_dim;
        f->atlas_h = new_dim;
        if (f->shelf_x + ugw + 1u > f->atlas_w) {
            f->shelf_x = 1u;
            f->shelf_y += f->shelf_h + 1u;
            f->shelf_h = 0u;
        }
    }

    size_t   npx   = (size_t)ugw * (size_t)ugh;
    uint8_t* alpha = calloc(npx, 1u);
    uint8_t* rgba  = malloc(npx * 4u);
    if (!alpha || !rgba) {
        free(alpha);
        free(rgba);
        return false;
    }
    if (!summa_ttf_rasterize_glyph(face, gid, sx, sy, alpha, gw, gh, gw)) {
        free(alpha);
        free(rgba);
        km_font_unicode_insert(f, cp, nullptr, 2u, face_idx);
        return false;
    }
    for (size_t p = 0u; p < npx; ++p) {
        rgba[p * 4u + 0u] = 255u;
        rgba[p * 4u + 1u] = 255u;
        rgba[p * 4u + 2u] = 255u;
        rgba[p * 4u + 3u] = alpha[p];
    }
    free(alpha);

    uint32_t px = f->shelf_x;
    uint32_t py = f->shelf_y;
    bool     ok = km_texture_update_rgba(textures, f->atlas_tex, px, py, ugw, ugh, rgba);
    free(rgba);
    if (!ok) {
        km_font_unicode_insert(f, cp, nullptr, 2u, face_idx);
        return false;
    }

    float   inv = 1.0f / rs;
    KmGlyph gl  = {
        .x0       = (float)px,
        .y0       = (float)py,
        .x1       = (float)(px + ugw),
        .y1       = (float)(py + ugh),
        .xoff     = xoff_px * inv,
        .yoff     = yoff_px * inv,
        .xadvance = xadv_px * inv,
    };
    f->shelf_x += ugw + 1u;
    if (ugh > f->shelf_h)
        f->shelf_h = ugh;
    return km_font_unicode_insert(f, cp, &gl, 1u, face_idx);
}

void km_font_ensure_text(
    KmFontStore* fonts, KmTextureStore* textures, KmFontId font_id, const char* utf8, size_t len) {
    if (!fonts || !textures || font_id == 0u || !utf8 || len == 0u)
        return;
    bool has_non_ascii = false;
    for (size_t i = 0u; i < len; ++i) {
        if ((unsigned char)utf8[i] >= 0x80u) {
            has_non_ascii = true;
            break;
        }
    }
    if (!has_non_ascii)
        return;
    size_t i = 0u;
    while (i < len) {
        uint32_t cp = km_utf8_next_codepoint(utf8, len, &i);
        if (cp >= 0x80u)
            km_font_ensure_codepoint(fonts, textures, font_id, cp);
    }
}

void km_font_prepare_draw_list(KmFontStore* fonts, KmTextureStore* textures, const KmDrawList* dl) {
    if (!fonts || !textures || !dl)
        return;
    for (size_t i = 0u; i < dl->count; ++i) {
        const KmDrawCmd* cmd = &dl->cmds[i];
        if (cmd->kind == KM_CMD_TEXT && cmd->as.text.font != 0u && cmd->as.text.len > 0u) {
            const char* s = km_draw_cmd_text_ptr(dl, cmd);
            km_font_ensure_text(fonts, textures, cmd->as.text.font, s, cmd->as.text.len);
        }
    }
}

bool km_font_layout_glyph_quad(
    const KmFont* f, const KmGlyph* g, float pen_x, float baseline_y, float max_w, KmRect* out_src, KmRect* out_dst) {
    if (!f || !g || !out_src || !out_dst)
        return false;
    float gw = g->x1 - g->x0;
    float gh = g->y1 - g->y0;
    if (gw <= 0.0f || gh <= 0.0f)
        return false;
    float inv = (f->raster_scale > 0.0f) ? (1.0f / f->raster_scale) : 1.0f;
    float dw  = gw * inv;
    float dh  = gh * inv;
    float dx  = pen_x + g->xoff;
    float dy  = baseline_y + g->yoff;
    if (max_w > 0.0f && (dw > max_w + 0.25f || g->xoff + dw > max_w + 0.25f || g->xoff < -0.25f)) {
        float cy = dy + dh * 0.5f;
        if (dw > max_w) {
            float s = max_w / dw;
            dw *= s;
            dh *= s;
            dy = cy - dh * 0.5f;
        }
        dx = pen_x + (max_w - dw) * 0.5f;
    }
    *out_src = (KmRect){g->x0, g->y0, gw, gh};
    *out_dst = (KmRect){dx, dy, dw, dh};
    return true;
}

/* ── Font Discovery ──────────────────────────────────────────────────────── */

static void km_str_lower_copy(char* dst, size_t dst_cap, const char* src) {
    size_t i = 0u;
    while (src && src[i] && i + 1u < dst_cap) {
        dst[i] = (char)tolower((unsigned char)src[i]);
        i++;
    }
    dst[i] = '\0';
}

static bool km_font_has_ext(const char* lower_name) {
    size_t n = strlen(lower_name);
    if (n < 5u)
        return false;
    const char* ext = lower_name + n - 4u;
    return strcmp(ext, ".ttf") == 0 || strcmp(ext, ".otf") == 0 || strcmp(ext, ".ttc") == 0;
}

static int km_font_score_filename(const char* name, bool for_fallback) {
    char low[256];
    km_str_lower_copy(low, sizeof(low), name);
    if (!km_font_has_ext(low))
        return -10000;

    bool is_symbols = (strstr(low, "symbolsnerdfont") != nullptr) || (strstr(low, "symbols nerd") != nullptr);
    bool is_nfm     = (strstr(low, "nerdfontmono") != nullptr) || (strstr(low, "nerd font mono") != nullptr) ||
                      (strstr(low, "nfm-") != nullptr) || (strstr(low, "nfm.") != nullptr);
    bool is_nf      = is_nfm || (strstr(low, "nerdfont") != nullptr) || (strstr(low, "nerd font") != nullptr) ||
                      (strstr(low, " nf ") != nullptr) || (strstr(low, "nf-") != nullptr) ||
                      (strstr(low, "nf.") != nullptr);

    if (!is_nf && !is_symbols)
        return -10000;

    int score = 0;
    if (for_fallback) {
        if (is_symbols && (strstr(low, "mono") != nullptr))
            score += 1500;
        else if (is_symbols)
            score += 1400;
        else if (is_nfm)
            score += 1000;
        else
            score += 800;
    } else {
        if (is_symbols)
            return -10000;
        if (is_nfm)
            score += 1000;
        else
            score += 800;
    }

    if (strstr(low, "regular") != nullptr)
        score += 200;
    else if (strstr(low, "book") != nullptr || strstr(low, "normal") != nullptr)
        score += 150;
    if (strstr(low, "propo") != nullptr)
        score -= 250;
    if (strstr(low, "bold") != nullptr || strstr(low, "italic") != nullptr || strstr(low, "oblique") != nullptr ||
        strstr(low, "light") != nullptr || strstr(low, "thin") != nullptr || strstr(low, "medium") != nullptr ||
        strstr(low, "semibold") != nullptr || strstr(low, "black") != nullptr || strstr(low, "heavy") != nullptr) {
        score -= 400;
    }
    return score;
}

typedef struct {
    char        best_path[KM_FONT_PATH_CAP];
    char        best_name[256];
    int         best_score;
    bool        for_fallback;
    const char* exclude_path;
} KmFontScanCtx;

static void km_font_scan_dir(const char* dir_path, int depth, KmFontScanCtx* ctx) {
    if (!dir_path || !dir_path[0] || depth > KM_FONT_SCAN_MAX_DEPTH)
        return;
    DIR* d = opendir(dir_path);
    if (!d)
        return;
    struct dirent* ent = nullptr;
    while ((ent = readdir(d)) != nullptr) {
        if (ent->d_name[0] == '.')
            continue;
        char child[KM_FONT_PATH_CAP];
        int  n = snprintf(child, sizeof(child), "%.760s/%.255s", dir_path, ent->d_name);
        if (n <= 0 || (size_t)n >= sizeof(child))
            continue;
        struct stat st;
        if (stat(child, &st) != 0)
            continue;
        if (S_ISDIR(st.st_mode)) {
            km_font_scan_dir(child, depth + 1, ctx);
            continue;
        }
        if (!S_ISREG(st.st_mode))
            continue;
        if (ctx->exclude_path && strcmp(child, ctx->exclude_path) == 0)
            continue;
        int score = km_font_score_filename(ent->d_name, ctx->for_fallback);
        if (score <= -10000)
            continue;
        if (!ctx->best_path[0] || score > ctx->best_score ||
            (score == ctx->best_score && strcmp(ent->d_name, ctx->best_name) < 0)) {
            ctx->best_score = score;
            snprintf(ctx->best_path, sizeof(ctx->best_path), "%.1023s", child);
            snprintf(ctx->best_name, sizeof(ctx->best_name), "%.255s", ent->d_name);
        }
    }
    closedir(d);
}

static bool km_font_scan_system_dirs(bool for_fallback, const char* exclude_path, char* out_path, size_t out_cap) {
    if (!out_path || out_cap == 0u)
        return false;
    out_path[0]       = '\0';
    KmFontScanCtx ctx = {
        .best_score   = -10001,
        .for_fallback = for_fallback,
        .exclude_path = exclude_path,
    };

    const char* home = getenv("HOME");
    if (home && home[0]) {
        char hdir[KM_FONT_PATH_CAP];
        snprintf(hdir, sizeof(hdir), "%.960s/Library/Fonts", home);
        km_font_scan_dir(hdir, 0, &ctx);
        snprintf(hdir, sizeof(hdir), "%.960s/.local/share/fonts", home);
        km_font_scan_dir(hdir, 0, &ctx);
        snprintf(hdir, sizeof(hdir), "%.960s/.fonts", home);
        km_font_scan_dir(hdir, 0, &ctx);
    }
    km_font_scan_dir("/Library/Fonts", 0, &ctx);
    km_font_scan_dir("/usr/local/share/fonts", 0, &ctx);
    km_font_scan_dir("/usr/share/fonts", 0, &ctx);

    if (!ctx.best_path[0])
        return false;
    snprintf(out_path, out_cap, "%.*s", (int)(out_cap - 1u), ctx.best_path);
    return true;
}

static bool km_font_file_exists(const char* path) {
    if (!path || !path[0])
        return false;
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

bool km_font_find_default_mono_path(char* out_path, size_t out_cap) {
    if (!out_path || out_cap == 0u)
        return false;
    out_path[0]     = '\0';
    const char* env = getenv("SUMMA_FONT");
    if (env && env[0] && km_font_file_exists(env)) {
        snprintf(out_path, out_cap, "%.*s", (int)(out_cap - 1u), env);
        return true;
    }
    if (km_font_scan_system_dirs(false, nullptr, out_path, out_cap))
        return true;
    for (size_t i = 0u; i < sizeof(KM_CURATED_MONO_PATHS) / sizeof(KM_CURATED_MONO_PATHS[0]); ++i) {
        if (km_font_file_exists(KM_CURATED_MONO_PATHS[i])) {
            snprintf(out_path, out_cap, "%.*s", (int)(out_cap - 1u), KM_CURATED_MONO_PATHS[i]);
            return true;
        }
    }
    return false;
}

bool km_font_find_nerd_fallback_path(char* out_path, size_t out_cap, const char* exclude_path) {
    if (!out_path || out_cap == 0u)
        return false;
    out_path[0]     = '\0';
    const char* env = getenv("SUMMA_NERD_FONT");
    if (env && env[0] && km_font_file_exists(env) && (!exclude_path || strcmp(env, exclude_path) != 0)) {
        snprintf(out_path, out_cap, "%.*s", (int)(out_cap - 1u), env);
        return true;
    }
    return km_font_scan_system_dirs(true, exclude_path, out_path, out_cap);
}

void km_font_attach_default_fallbacks(KmFontStore* fonts, KmFontId id, const char* primary_path_or_null) {
    const KmFont* f = km_font_get(fonts, id);
    if (!f)
        return;
    char nerd_path[KM_FONT_PATH_CAP] = {0};
    if (!km_font_has_glyph(f, 0xE0B0u) || !km_font_has_glyph(f, 0xF07Bu)) {
        if (km_font_find_nerd_fallback_path(nerd_path, sizeof(nerd_path), primary_path_or_null)) {
            km_font_add_fallback_file(fonts, id, nerd_path);
        }
    }
    for (size_t i = 0u; i < sizeof(KM_CURATED_SYMBOL_FALLBACK_PATHS) / sizeof(KM_CURATED_SYMBOL_FALLBACK_PATHS[0]);
         ++i) {
        f = km_font_get(fonts, id);
        if (!f || f->fallback_count >= KM_FONT_MAX_FALLBACKS)
            break;
        const char* p = KM_CURATED_SYMBOL_FALLBACK_PATHS[i];
        if (primary_path_or_null && strcmp(p, primary_path_or_null) == 0)
            continue;
        if (nerd_path[0] && strcmp(p, nerd_path) == 0)
            continue;
        if (km_font_file_exists(p)) {
            if (km_font_add_fallback_file(fonts, id, p))
                break;
        }
    }
}

KmFontId km_font_load_default_mono(
    KmFontStore* fonts, KmTextureStore* textures, float pixel_height, char* out_path_or_null, size_t out_cap) {
    if (!fonts || !textures)
        return 0u;
    char     best_path[KM_FONT_PATH_CAP] = {0};
    KmFontId id                          = 0u;
    if (km_font_find_default_mono_path(best_path, sizeof(best_path))) {
        id = km_font_load_ttf_file(fonts, textures, best_path, pixel_height);
    }
    if (id == 0u) {
        for (size_t i = 0u; i < sizeof(KM_CURATED_MONO_PATHS) / sizeof(KM_CURATED_MONO_PATHS[0]); ++i) {
            id = km_font_load_ttf_file(fonts, textures, KM_CURATED_MONO_PATHS[i], pixel_height);
            if (id != 0u) {
                snprintf(best_path, sizeof(best_path), "%.1023s", KM_CURATED_MONO_PATHS[i]);
                break;
            }
        }
    }
    if (id != 0u) {
        km_font_attach_default_fallbacks(fonts, id, best_path);
        if (out_path_or_null && out_cap > 0u)
            snprintf(out_path_or_null, out_cap, "%.*s", (int)(out_cap - 1u), best_path);
    }
    return id;
}

/* ── UTF-8 Decoding & Measurement ────────────────────────────────────────── */

uint32_t km_utf8_next_codepoint(const char* s, size_t len, size_t* io_idx) {
    if (!s || !io_idx || *io_idx >= len)
        return 0u;
    size_t  i  = *io_idx;
    uint8_t b0 = (uint8_t)s[i];
    if (b0 < 0x80u) {
        *io_idx = i + 1u;
        return (uint32_t)b0;
    }
    if ((b0 & 0xE0u) == 0xC0u && i + 1u < len) {
        uint8_t b1 = (uint8_t)s[i + 1u];
        if ((b1 & 0xC0u) == 0x80u) {
            uint32_t cp = ((uint32_t)(b0 & 0x1Fu) << 6u) | (uint32_t)(b1 & 0x3Fu);
            if (cp >= 0x80u) {
                *io_idx = i + 2u;
                return cp;
            }
        }
    } else if ((b0 & 0xF0u) == 0xE0u && i + 2u < len) {
        uint8_t b1 = (uint8_t)s[i + 1u];
        uint8_t b2 = (uint8_t)s[i + 2u];
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u) {
            uint32_t cp = ((uint32_t)(b0 & 0x0Fu) << 12u) | ((uint32_t)(b1 & 0x3Fu) << 6u) | (uint32_t)(b2 & 0x3Fu);
            if (cp >= 0x800u && !(cp >= 0xD800u && cp <= 0xDFFFu)) {
                *io_idx = i + 3u;
                return cp;
            }
        }
    } else if ((b0 & 0xF8u) == 0xF0u && i + 3u < len) {
        uint8_t b1 = (uint8_t)s[i + 1u];
        uint8_t b2 = (uint8_t)s[i + 2u];
        uint8_t b3 = (uint8_t)s[i + 3u];
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u && (b3 & 0xC0u) == 0x80u) {
            uint32_t cp = ((uint32_t)(b0 & 0x07u) << 18u) | ((uint32_t)(b1 & 0x3Fu) << 12u) |
                          ((uint32_t)(b2 & 0x3Fu) << 6u) | (uint32_t)(b3 & 0x3Fu);
            if (cp >= 0x10000u && cp <= 0x10FFFFu) {
                *io_idx = i + 4u;
                return cp;
            }
        }
    }
    *io_idx = i + 1u;
    return 0xFFFDu;
}

char km_utf8_fallback_ascii(uint32_t cp) {
    if (cp == '\t')
        return ' ';
    if (cp < 0x80u)
        return (char)cp;
    switch (cp) {
    case 0x00A0u:
        return ' ';
    case 0x00B7u:
    case 0x2022u:
        return '*';
    case 0x00D7u:
        return 'x';
    case 0x2013u:
    case 0x2014u:
    case 0x2212u:
    case 0x2500u:
    case 0x2501u:
        return '-';
    case 0x2018u:
    case 0x2019u:
        return '\'';
    case 0x201Cu:
    case 0x201Du:
        return '"';
    case 0x2026u:
        return '.';
    case 0x2190u:
    case 0x25C0u:
    case 0x25C2u:
        return '<';
    case 0x2191u:
    case 0x25B2u:
        return '^';
    case 0x2192u:
    case 0x25B6u:
    case 0x25B8u:
    case 0x276Fu:
    case 0x279Cu:
        return '>';
    case 0x2193u:
    case 0x25BCu:
        return 'v';
    case 0x2502u:
    case 0x2503u:
        return '|';
    case 0x250Cu:
    case 0x2510u:
    case 0x2514u:
    case 0x2518u:
    case 0x251Cu:
    case 0x2524u:
    case 0x252Cu:
    case 0x2534u:
    case 0x253Cu:
    case 0x256Du:
    case 0x256Eu:
    case 0x256Fu:
    case 0x2570u:
        return '+';
    default:
        return '?';
    }
}

char km_utf8_next_ascii(const char* s, size_t len, size_t* io_idx) {
    uint32_t cp = km_utf8_next_codepoint(s, len, io_idx);
    if (cp == 0u)
        return '\0';
    return km_utf8_fallback_ascii(cp);
}

int km_utf8_next_glyph_index(const char* s, size_t len, size_t* io_idx) {
    char c = km_utf8_next_ascii(s, len, io_idx);
    if (c == '\0')
        return -1;
    if (c == '\n')
        return -2;
    unsigned char uc = (unsigned char)c;
    return (uc >= 32u && uc <= 126u) ? (int)(uc - 32u) : 95;
}

KmVec2 km_font_measure_text(const KmFontStore* fonts, KmFontId font_id, const char* text) {
    if (!text || !*text)
        return (KmVec2){0.0f, 0.0f};
    if (font_id == 0u)
        return km_measure_text(text, 1.0f);
    const KmFont* f = km_font_get(fonts, font_id);
    if (!f)
        return km_measure_text(text, 1.0f);

    float  max_w = 0.0f;
    float  cur_w = 0.0f;
    int    lines = 1;
    size_t len   = strlen(text);
    size_t i     = 0u;
    while (i < len) {
        uint32_t cp = km_utf8_next_codepoint(text, len, &i);
        if (cp == '\n') {
            if (cur_w > max_w)
                max_w = cur_w;
            cur_w = 0.0f;
            lines++;
            continue;
        }
        if (cp == 0u)
            continue;
        cur_w += km_font_codepoint_advance(f, cp);
    }
    if (cur_w > max_w)
        max_w = cur_w;
    return (KmVec2){max_w, (float)lines * f->line_height};
}
