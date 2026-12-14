#ifndef KOMODO_KM_TTF_H
#define KOMODO_KM_TTF_H

/*
 * komodo/km_ttf.h — TrueType font atlas loader and text metric helpers.
 */

#include <komodo/km_texture.h>
#include <komodo/km_types.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint32_t KmFontId; /* 0 = built-in 5x7 bitmap font */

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
    KmTextureId atlas_tex;
    float       pixel_height;
    float       ascent;
    float       descent;
    float       line_gap;
    float       line_height;
    KmGlyph     glyphs[96]; /* ASCII 32..126 + fallback */
    bool        in_use;
} KmFont;

enum {
    KM_MAX_FONTS = 32,
};

typedef struct {
    KmFont slots[KM_MAX_FONTS];
} KmFontStore;

void km_font_store_init(KmFontStore* fonts);
void km_font_store_free(KmFontStore* fonts);

KmFontId km_font_load_ttf_memory(
    KmFontStore* fonts, KmTextureStore* textures, const uint8_t* ttf_bytes, size_t ttf_len, float pixel_height);
KmFontId km_font_load_ttf_file(KmFontStore* fonts, KmTextureStore* textures, const char* path, float pixel_height);
void     km_font_destroy(KmFontStore* fonts, KmTextureStore* textures, KmFontId id);
const KmFont* km_font_get(const KmFontStore* fonts, KmFontId id);
KmVec2        km_font_measure_text(const KmFontStore* fonts, KmFontId font_id, const char* text);

#endif /* KOMODO_KM_TTF_H */
