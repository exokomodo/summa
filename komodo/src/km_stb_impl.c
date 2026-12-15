#include "km_stb_bridge.h"

#ifndef STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#endif
#include <stb_image.h>

#ifndef STB_TRUETYPE_IMPLEMENTATION
#define STB_TRUETYPE_IMPLEMENTATION
#endif
#include <stb_truetype.h>

#include <stdlib.h>
#include <string.h>

uint8_t* km_stbi_load_file_rgba(const char* path, int* out_w, int* out_h) {
    if (!path || !out_w || !out_h)
        return nullptr;
    int ch = 0;
    return stbi_load(path, out_w, out_h, &ch, 4);
}

uint8_t* km_stbi_load_mem_rgba(const uint8_t* bytes, size_t len, int* out_w, int* out_h) {
    if (!bytes || len == 0 || !out_w || !out_h)
        return nullptr;
    int ch = 0;
    return stbi_load_from_memory(bytes, (int)len, out_w, out_h, &ch, 4);
}

void km_stbi_free_pixels(uint8_t* pixels) {
    if (pixels)
        stbi_image_free(pixels);
}

bool km_stb_bake_ttf_ascii(const uint8_t*   ttf_bytes,
                           size_t           ttf_len,
                           float            pixel_height,
                           uint8_t**        out_rgba,
                           uint32_t*        out_w,
                           uint32_t*        out_h,
                           float*           out_ascent,
                           float*           out_descent,
                           float*           out_line_gap,
                           KmBakedGlyphInfo out_glyphs[96]) {
    if (!ttf_bytes || ttf_len < 12u || !out_rgba || !out_w || !out_h || !out_glyphs)
        return false;
    if (pixel_height <= 1.0f)
        pixel_height = 16.0f;

    stbtt_fontinfo info;
    int            offset = stbtt_GetFontOffsetForIndex(ttf_bytes, 0);
    if (offset < 0 || !stbtt_InitFont(&info, ttf_bytes, offset))
        return false;

    float scale   = stbtt_ScaleForPixelHeight(&info, pixel_height);
    int   ascent  = 0;
    int   descent = 0;
    int   gap     = 0;
    stbtt_GetFontVMetrics(&info, &ascent, &descent, &gap);
    if (out_ascent)
        *out_ascent = (float)ascent * scale;
    if (out_descent)
        *out_descent = (float)descent * scale;
    if (out_line_gap)
        *out_line_gap = (float)gap * scale;

    uint32_t dim = pixel_height <= 22.0f ? 256u : (pixel_height <= 48.0f ? 512u : 1024u);
    while (dim <= 4096u) {
        uint8_t* alpha = calloc((size_t)dim * (size_t)dim, 1u);
        if (!alpha)
            return false;

        uint32_t pen_x = 1u;
        uint32_t pen_y = 1u;
        uint32_t row_h = 0u;
        bool     fit   = true;

        for (int i = 0; i < 95; ++i) {
            int cp      = 32 + i;
            int advance = 0;
            int lsb     = 0;
            stbtt_GetCodepointHMetrics(&info, cp, &advance, &lsb);

            int ix0 = 0, iy0 = 0, ix1 = 0, iy1 = 0;
            stbtt_GetCodepointBitmapBox(&info, cp, scale, scale, &ix0, &iy0, &ix1, &iy1);
            int gw = ix1 - ix0;
            int gh = iy1 - iy0;
            if (gw < 0)
                gw = 0;
            if (gh < 0)
                gh = 0;

            if (gw > 0 && gh > 0) {
                if (pen_x + (uint32_t)gw + 1u > dim) {
                    pen_x = 1u;
                    pen_y += row_h + 1u;
                    row_h = 0u;
                }
                if (pen_y + (uint32_t)gh + 1u > dim || pen_x + (uint32_t)gw + 1u > dim) {
                    fit = false;
                    break;
                }
                stbtt_MakeCodepointBitmap(
                    &info, alpha + (size_t)pen_y * dim + pen_x, gw, gh, (int)dim, scale, scale, cp);
                out_glyphs[i] = (KmBakedGlyphInfo){
                    .x0       = (float)pen_x,
                    .y0       = (float)pen_y,
                    .x1       = (float)(pen_x + (uint32_t)gw),
                    .y1       = (float)(pen_y + (uint32_t)gh),
                    .xoff     = (float)ix0,
                    .yoff     = (float)iy0,
                    .xadvance = (float)advance * scale,
                };
                pen_x += (uint32_t)gw + 1u;
                if ((uint32_t)gh > row_h)
                    row_h = (uint32_t)gh;
            } else {
                out_glyphs[i] = (KmBakedGlyphInfo){
                    .x0       = 0.0f,
                    .y0       = 0.0f,
                    .x1       = 0.0f,
                    .y1       = 0.0f,
                    .xoff     = 0.0f,
                    .yoff     = 0.0f,
                    .xadvance = (float)advance * scale,
                };
            }
        }

        if (!fit) {
            free(alpha);
            dim *= 2u;
            continue;
        }

        /* Slot 95 serves as fallback ('?') */
        out_glyphs[95] = out_glyphs['?' - 32];

        size_t   npx  = (size_t)dim * (size_t)dim;
        uint8_t* rgba = malloc(npx * 4u);
        if (!rgba) {
            free(alpha);
            return false;
        }
        for (size_t p = 0; p < npx; ++p) {
            rgba[p * 4u + 0u] = 255u;
            rgba[p * 4u + 1u] = 255u;
            rgba[p * 4u + 2u] = 255u;
            rgba[p * 4u + 3u] = alpha[p];
        }
        free(alpha);
        *out_rgba = rgba;
        *out_w    = dim;
        *out_h    = dim;
        return true;
    }
    return false;
}
