#ifndef KOMODO_KM_TTF_H
#define KOMODO_KM_TTF_H

/*
 * komodo/km_ttf.h — TrueType/OpenType CFF font atlas loader, dynamic Unicode cache,
 * fallback chain, Nerd Font discovery, and text metric helpers.
 */

#include <komodo/km_texture.h>
#include <komodo/km_types.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/ttf/ttf.h>

typedef uint32_t KmFontId; /* 0 = built-in 5x7 bitmap font */

struct KmDrawList;

typedef struct {
    float x0;
    float y0;
    float x1;
    float y1;
    float xoff;
    float yoff;
    float xadvance;
} KmGlyph;

typedef struct {
    uint32_t cp;
    KmGlyph  glyph;
    uint8_t  state; /* 0 = empty, 1 = present, 2 = missing */
    uint8_t  face_idx;
} KmUnicodeGlyphEntry;

enum {
    KM_FONT_MAX_FALLBACKS = 4,
};

typedef struct {
    uint8_t*     ttf_bytes;
    size_t       ttf_len;
    SummaTtfFont ttf;
} KmFontFallback;

typedef struct {
    KmTextureId          atlas_tex;
    float                pixel_height;
    float                raster_scale;
    float                ascent;
    float                descent;
    float                line_gap;
    float                line_height;
    KmGlyph              glyphs[96]; /* ASCII 32..126 + fallback */
    uint8_t*             ttf_bytes;
    size_t               ttf_len;
    SummaTtfFont         ttf;
    bool                 ttf_ready;
    uint32_t             atlas_w;
    uint32_t             atlas_h;
    uint32_t             shelf_x;
    uint32_t             shelf_y;
    uint32_t             shelf_h;
    KmUnicodeGlyphEntry* unicode_glyphs;
    size_t               unicode_cap;
    size_t               unicode_count;
    KmFontFallback       fallbacks[KM_FONT_MAX_FALLBACKS];
    uint32_t             fallback_count;
    bool                 in_use;
} KmFont;

enum {
    KM_MAX_FONTS = 32,
};

typedef struct {
    KmFont slots[KM_MAX_FONTS];
    float  pixel_scale;
} KmFontStore;

void km_font_store_init(KmFontStore* fonts);
void km_font_store_free(KmFontStore* fonts);

KmFontId km_font_load_ttf_memory(
    KmFontStore* fonts, KmTextureStore* textures, const uint8_t* ttf_bytes, size_t ttf_len, float pixel_height);
KmFontId km_font_load_ttf_file(KmFontStore* fonts, KmTextureStore* textures, const char* path, float pixel_height);
void     km_font_destroy(KmFontStore* fonts, KmTextureStore* textures, KmFontId id);
const KmFont* km_font_get(const KmFontStore* fonts, KmFontId id);

bool km_font_add_fallback_memory(KmFontStore* fonts, KmFontId id, const uint8_t* bytes, size_t len);
bool km_font_add_fallback_file(KmFontStore* fonts, KmFontId id, const char* path);
bool km_font_copy_fallbacks(KmFontStore* fonts, KmFontId dst_id, KmFontId src_id);

bool           km_font_has_glyph(const KmFont* f, uint32_t cp);
const KmGlyph* km_font_lookup_glyph(const KmFont* f, uint32_t cp, bool* out_found);
float          km_font_codepoint_advance(const KmFont* f, uint32_t cp);
bool           km_font_ensure_codepoint(KmFontStore* fonts, KmTextureStore* textures, KmFontId font_id, uint32_t cp);
void km_font_ensure_text(KmFontStore* fonts, KmTextureStore* textures, KmFontId font_id, const char* utf8, size_t len);
void km_font_prepare_draw_list(KmFontStore* fonts, KmTextureStore* textures, const struct KmDrawList* dl);
bool km_font_layout_glyph_quad(
    const KmFont* f, const KmGlyph* g, float pen_x, float baseline_y, float max_w, KmRect* out_src, KmRect* out_dst);

bool     km_font_find_default_mono_path(char* out_path, size_t out_cap);
bool     km_font_find_nerd_fallback_path(char* out_path, size_t out_cap, const char* exclude_path);
void     km_font_attach_default_fallbacks(KmFontStore* fonts, KmFontId id, const char* primary_path_or_null);
KmFontId km_font_load_default_mono(
    KmFontStore* fonts, KmTextureStore* textures, float pixel_height, char* out_path_or_null, size_t out_cap);

KmVec2   km_font_measure_text(const KmFontStore* fonts, KmFontId font_id, const char* text);
uint32_t km_utf8_next_codepoint(const char* s, size_t len, size_t* io_idx);
char     km_utf8_fallback_ascii(uint32_t cp);
char     km_utf8_next_ascii(const char* s, size_t len, size_t* io_idx);
int      km_utf8_next_glyph_index(const char* s, size_t len, size_t* io_idx);
bool     km_font_store_set_pixel_scale(KmFontStore* fonts, KmTextureStore* textures, float pixel_scale);
bool     km_ttf_bake_ascii_rgba(const uint8_t* ttf_bytes,
                                size_t         ttf_len,
                                float          pixel_height,
                                uint8_t**      out_rgba,
                                uint32_t*      out_w,
                                uint32_t*      out_h,
                                float*         out_ascent,
                                float*         out_descent,
                                float*         out_line_gap,
                                KmGlyph        out_glyphs[96]);

#endif /* KOMODO_KM_TTF_H */
