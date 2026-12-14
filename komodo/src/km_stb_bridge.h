#ifndef KOMODO_KM_STB_BRIDGE_H
#define KOMODO_KM_STB_BRIDGE_H

/*
 * komodo/src/km_stb_bridge.h — internal isolation boundary for @stb headers.
 * No header under komodo/include/ or include/summa/ ever includes stb_*.h.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    float x0;
    float y0;
    float x1;
    float y1;
    float xoff;
    float yoff;
    float xadvance;
} KmBakedGlyphInfo;

uint8_t* km_stbi_load_file_rgba(const char* path, int* out_w, int* out_h);
uint8_t* km_stbi_load_mem_rgba(const uint8_t* bytes, size_t len, int* out_w, int* out_h);
void     km_stbi_free_pixels(uint8_t* pixels);

bool km_stb_bake_ttf_ascii(const uint8_t*   ttf_bytes,
                           size_t           ttf_len,
                           float            pixel_height,
                           uint8_t**        out_rgba,
                           uint32_t*        out_w,
                           uint32_t*        out_h,
                           float*           out_ascent,
                           float*           out_descent,
                           float*           out_line_gap,
                           KmBakedGlyphInfo out_glyphs[96]);

#endif /* KOMODO_KM_STB_BRIDGE_H */
