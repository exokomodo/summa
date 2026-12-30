#include <komodo/km_font.h>
#include <komodo/km_raster.h>
#include <komodo/km_ttf.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/png/png.h>

typedef struct {
    int x0;
    int y0;
    int x1;
    int y1;
} KmClipBox;

static int km_clamp_int(int v, int lo, int hi) {
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

static KmClipBox km_make_clip_box(uint32_t w, uint32_t h, bool has_clip, KmRect r) {
    int iw = (int)w;
    int ih = (int)h;
    if (!has_clip)
        return (KmClipBox){0, 0, iw, ih};
    int x0 = (int)floorf(r.x);
    int y0 = (int)floorf(r.y);
    int x1 = (int)ceilf(r.x + r.w);
    int y1 = (int)ceilf(r.y + r.h);
    return (KmClipBox){
        km_clamp_int(x0, 0, iw),
        km_clamp_int(y0, 0, ih),
        km_clamp_int(x1, 0, iw),
        km_clamp_int(y1, 0, ih),
    };
}

inline static void km_blend_pixel(KmFramebuffer* fb, int x, int y, KmColor c) {
    if (c.a == 0)
        return;
    size_t idx = ((size_t)y * (size_t)fb->width + (size_t)x) * 4u;
    if (c.a == 255) {
        fb->pixels[idx + 0] = c.r;
        fb->pixels[idx + 1] = c.g;
        fb->pixels[idx + 2] = c.b;
        fb->pixels[idx + 3] = 255;
        return;
    }
    uint32_t a          = c.a;
    uint32_t inv        = 255u - a;
    fb->pixels[idx + 0] = (uint8_t)((c.r * a + fb->pixels[idx + 0] * inv + 127u) / 255u);
    fb->pixels[idx + 1] = (uint8_t)((c.g * a + fb->pixels[idx + 1] * inv + 127u) / 255u);
    fb->pixels[idx + 2] = (uint8_t)((c.b * a + fb->pixels[idx + 2] * inv + 127u) / 255u);
    uint32_t out_a      = a + (fb->pixels[idx + 3] * inv + 127u) / 255u;
    fb->pixels[idx + 3] = out_a > 255u ? 255u : (uint8_t)out_a;
}

static void km_raster_fill_rect(KmFramebuffer* fb, KmClipBox clip, KmRect rect, KmColor color) {
    int x0 = km_clamp_int((int)floorf(rect.x), clip.x0, clip.x1);
    int y0 = km_clamp_int((int)floorf(rect.y), clip.y0, clip.y1);
    int x1 = km_clamp_int((int)ceilf(rect.x + rect.w), clip.x0, clip.x1);
    int y1 = km_clamp_int((int)ceilf(rect.y + rect.h), clip.y0, clip.y1);
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            km_blend_pixel(fb, x, y, color);
        }
    }
}

static void km_raster_stroke_rect(KmFramebuffer* fb, KmClipBox clip, KmRect r, float t, KmColor color) {
    if (t * 2.0f >= r.w || t * 2.0f >= r.h) {
        km_raster_fill_rect(fb, clip, r, color);
        return;
    }
    km_raster_fill_rect(fb, clip, (KmRect){r.x, r.y, r.w, t}, color);
    km_raster_fill_rect(fb, clip, (KmRect){r.x, r.y + r.h - t, r.w, t}, color);
    km_raster_fill_rect(fb, clip, (KmRect){r.x, r.y + t, t, r.h - 2.0f * t}, color);
    km_raster_fill_rect(fb, clip, (KmRect){r.x + r.w - t, r.y + t, t, r.h - 2.0f * t}, color);
}

static void km_raster_circle(
    KmFramebuffer* fb, KmClipBox clip, float cx, float cy, float radius, bool filled, float thickness, KmColor color) {
    float half_t   = filled ? 0.0f : thickness * 0.5f;
    float outer_r  = radius + half_t;
    float inner_r  = filled ? 0.0f : (radius - half_t > 0.0f ? radius - half_t : 0.0f);
    int   x0       = km_clamp_int((int)floorf(cx - outer_r - 1.0f), clip.x0, clip.x1);
    int   y0       = km_clamp_int((int)floorf(cy - outer_r - 1.0f), clip.y0, clip.y1);
    int   x1       = km_clamp_int((int)ceilf(cx + outer_r + 1.0f), clip.x0, clip.x1);
    int   y1       = km_clamp_int((int)ceilf(cy + outer_r + 1.0f), clip.y0, clip.y1);
    float outer_sq = outer_r * outer_r;
    float inner_sq = inner_r * inner_r;
    for (int y = y0; y < y1; ++y) {
        float dy = ((float)y + 0.5f) - cy;
        for (int x = x0; x < x1; ++x) {
            float dx = ((float)x + 0.5f) - cx;
            float d2 = dx * dx + dy * dy;
            if (d2 <= outer_sq && (filled || d2 >= inner_sq)) {
                km_blend_pixel(fb, x, y, color);
            }
        }
    }
}

static void km_raster_triangle(
    KmFramebuffer* fb, KmClipBox clip, float x0, float y0, float x1, float y1, float x2, float y2, KmColor color) {
    if (color.a == 0 || clip.x0 >= clip.x1 || clip.y0 >= clip.y1)
        return;
    float area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
    if (!(area <= -1e-6f || area >= 1e-6f))
        return;
    if (area < 0.0f) {
        float tx = x1;
        float ty = y1;
        x1       = x2;
        y1       = y2;
        x2       = tx;
        y2       = ty;
    }

    float min_x = x0 < x1 ? (x0 < x2 ? x0 : x2) : (x1 < x2 ? x1 : x2);
    float max_x = x0 > x1 ? (x0 > x2 ? x0 : x2) : (x1 > x2 ? x1 : x2);
    float min_y = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
    float max_y = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);

    float fclip_x0 = (float)clip.x0;
    float fclip_y0 = (float)clip.y0;
    float fclip_x1 = (float)clip.x1;
    float fclip_y1 = (float)clip.y1;
    if (!(max_x > fclip_x0 && min_x < fclip_x1 && max_y > fclip_y0 && min_y < fclip_y1))
        return;
    if (min_x < fclip_x0)
        min_x = fclip_x0;
    if (min_y < fclip_y0)
        min_y = fclip_y0;
    if (max_x > fclip_x1)
        max_x = fclip_x1;
    if (max_y > fclip_y1)
        max_y = fclip_y1;

    int ix0 = km_clamp_int((int)floorf(min_x), clip.x0, clip.x1);
    int iy0 = km_clamp_int((int)floorf(min_y), clip.y0, clip.y1);
    int ix1 = km_clamp_int((int)ceilf(max_x), clip.x0, clip.x1);
    int iy1 = km_clamp_int((int)ceilf(max_y), clip.y0, clip.y1);
    if (ix0 >= ix1 || iy0 >= iy1)
        return;

    bool  tl0  = (y2 < y1) || (y2 == y1 && x2 > x1);
    bool  tl1  = (y0 < y2) || (y0 == y2 && x0 > x2);
    bool  tl2  = (y1 < y0) || (y1 == y0 && x1 > x0);
    float dx12 = y1 - y2;
    float dx20 = y2 - y0;
    float dx01 = y0 - y1;
    float px0  = (float)ix0 + 0.5f;

    for (int y = iy0; y < iy1; ++y) {
        float py      = (float)y + 0.5f;
        float w0      = (x2 - x1) * (py - y1) - (y2 - y1) * (px0 - x1);
        float w1      = (x0 - x2) * (py - y2) - (y0 - y2) * (px0 - x2);
        float w2      = (x1 - x0) * (py - y0) - (y1 - y0) * (px0 - x0);
        bool  entered = false;
        for (int x = ix0; x < ix1; ++x) {
            bool inside =
                (tl0 ? w0 >= 0.0f : w0 > 0.0f) && (tl1 ? w1 >= 0.0f : w1 > 0.0f) && (tl2 ? w2 >= 0.0f : w2 > 0.0f);
            if (inside) {
                km_blend_pixel(fb, x, y, color);
                entered = true;
            } else if (entered) {
                break;
            }
            w0 += dx12;
            w1 += dx20;
            w2 += dx01;
        }
    }
}

static void km_raster_line(
    KmFramebuffer* fb, KmClipBox clip, float x0f, float y0f, float x1f, float y1f, float thickness, KmColor color) {
    float r = thickness * 0.5f;
    if (r < 0.5f)
        r = 0.5f;
    float min_x = (x0f < x1f ? x0f : x1f) - r - 1.0f;
    float min_y = (y0f < y1f ? y0f : y1f) - r - 1.0f;
    float max_x = (x0f > x1f ? x0f : x1f) + r + 1.0f;
    float max_y = (y0f > y1f ? y0f : y1f) + r + 1.0f;
    int   ix0   = km_clamp_int((int)floorf(min_x), clip.x0, clip.x1);
    int   iy0   = km_clamp_int((int)floorf(min_y), clip.y0, clip.y1);
    int   ix1   = km_clamp_int((int)ceilf(max_x), clip.x0, clip.x1);
    int   iy1   = km_clamp_int((int)ceilf(max_y), clip.y0, clip.y1);
    float vx    = x1f - x0f;
    float vy    = y1f - y0f;
    float vlen2 = vx * vx + vy * vy;
    float r2    = r * r;
    for (int y = iy0; y < iy1; ++y) {
        float py = (float)y + 0.5f;
        for (int x = ix0; x < ix1; ++x) {
            float px = (float)x + 0.5f;
            float t  = vlen2 > 1e-6f ? ((px - x0f) * vx + (py - y0f) * vy) / vlen2 : 0.0f;
            if (t < 0.0f)
                t = 0.0f;
            if (t > 1.0f)
                t = 1.0f;
            float dx = px - (x0f + t * vx);
            float dy = py - (y0f + t * vy);
            if (dx * dx + dy * dy <= r2) {
                km_blend_pixel(fb, x, y, color);
            }
        }
    }
}

static KmColor km_sample_tex_nearest(const KmTexture* tex, int x, int y) {
    int    cx  = km_clamp_int(x, 0, (int)tex->width - 1);
    int    cy  = km_clamp_int(y, 0, (int)tex->height - 1);
    size_t idx = ((size_t)cy * (size_t)tex->width + (size_t)cx) * 4u;
    return (KmColor){tex->pixels[idx + 0], tex->pixels[idx + 1], tex->pixels[idx + 2], tex->pixels[idx + 3]};
}

static KmColor km_sample_tex(const KmTexture* tex, float tx, float ty) {
    if (tex->filter == KM_FILTER_NEAREST) {
        return km_sample_tex_nearest(tex, (int)floorf(tx), (int)floorf(ty));
    }
    float   fx  = tx - 0.5f;
    float   fy  = ty - 0.5f;
    int     x0  = (int)floorf(fx);
    int     y0  = (int)floorf(fy);
    float   wx  = fx - (float)x0;
    float   wy  = fy - (float)y0;
    KmColor c00 = km_sample_tex_nearest(tex, x0, y0);
    KmColor c10 = km_sample_tex_nearest(tex, x0 + 1, y0);
    KmColor c01 = km_sample_tex_nearest(tex, x0, y0 + 1);
    KmColor c11 = km_sample_tex_nearest(tex, x0 + 1, y0 + 1);
    float   w00 = (1.0f - wx) * (1.0f - wy);
    float   w10 = wx * (1.0f - wy);
    float   w01 = (1.0f - wx) * wy;
    float   w11 = wx * wy;
    return (KmColor){
        km_clamp_u8_float((float)c00.r * w00 + (float)c10.r * w10 + (float)c01.r * w01 + (float)c11.r * w11),
        km_clamp_u8_float((float)c00.g * w00 + (float)c10.g * w10 + (float)c01.g * w01 + (float)c11.g * w11),
        km_clamp_u8_float((float)c00.b * w00 + (float)c10.b * w10 + (float)c01.b * w01 + (float)c11.b * w11),
        km_clamp_u8_float((float)c00.a * w00 + (float)c10.a * w10 + (float)c01.a * w01 + (float)c11.a * w11),
    };
}

static KmColor km_modulate_color(KmColor a, KmColor b) {
    return (KmColor){
        (uint8_t)(((uint32_t)a.r * (uint32_t)b.r + 127u) / 255u),
        (uint8_t)(((uint32_t)a.g * (uint32_t)b.g + 127u) / 255u),
        (uint8_t)(((uint32_t)a.b * (uint32_t)b.b + 127u) / 255u),
        (uint8_t)(((uint32_t)a.a * (uint32_t)b.a + 127u) / 255u),
    };
}

static void km_raster_sprite(KmFramebuffer*   fb,
                             KmClipBox        clip,
                             const KmTexture* tex,
                             KmRect           src,
                             KmRect           dst,
                             float            rotation,
                             bool             flip_x,
                             bool             flip_y,
                             KmColor          tint) {
    if (!tex || !tex->pixels || tex->width == 0u || tex->height == 0u || dst.w <= 0.0f || dst.h <= 0.0f)
        return;
    if (src.w <= 0.0f || src.h <= 0.0f) {
        src = (KmRect){0.0f, 0.0f, (float)tex->width, (float)tex->height};
    }

    float cx    = dst.x + dst.w * 0.5f;
    float cy    = dst.y + dst.h * 0.5f;
    float cos_r = cosf(rotation);
    float sin_r = sinf(rotation);
    float hw    = dst.w * 0.5f;
    float hh    = dst.h * 0.5f;
    float r_ext = fabsf(hw * cos_r) + fabsf(hh * sin_r);
    float b_ext = fabsf(hw * sin_r) + fabsf(hh * cos_r);

    int x0 = km_clamp_int((int)floorf(cx - r_ext - 1.0f), clip.x0, clip.x1);
    int y0 = km_clamp_int((int)floorf(cy - b_ext - 1.0f), clip.y0, clip.y1);
    int x1 = km_clamp_int((int)ceilf(cx + r_ext + 1.0f), clip.x0, clip.x1);
    int y1 = km_clamp_int((int)ceilf(cy + b_ext + 1.0f), clip.y0, clip.y1);

    for (int y = y0; y < y1; ++y) {
        float dy = ((float)y + 0.5f) - cy;
        for (int x = x0; x < x1; ++x) {
            float dx = ((float)x + 0.5f) - cx;
            float lx = dx * cos_r + dy * sin_r;
            float ly = -dx * sin_r + dy * cos_r;
            float u  = (lx + hw) / dst.w;
            float v  = (ly + hh) / dst.h;
            if (u < 0.0f || u >= 1.0f || v < 0.0f || v >= 1.0f)
                continue;
            if (flip_x)
                u = 1.0f - u;
            if (flip_y)
                v = 1.0f - v;
            float   tx  = src.x + u * src.w;
            float   ty  = src.y + v * src.h;
            KmColor smp = km_sample_tex(tex, tx, ty);
            km_blend_pixel(fb, x, y, km_modulate_color(smp, tint));
        }
    }
}

static void km_raster_text(KmFramebuffer* fb,
                           KmClipBox      clip,
                           const char*    text,
                           size_t         len,
                           float          start_x,
                           float          start_y,
                           float          scale,
                           KmColor        color) {
    float  cx = start_x;
    float  cy = start_y;
    size_t i  = 0u;
    while (i < len) {
        char ch = km_utf8_next_ascii(text, len, &i);
        if (ch == '\n') {
            cx = start_x;
            cy += 9.0f * scale;
            continue;
        }
        for (int row = 0; row < 7; ++row) {
            for (int col = 0; col < 5; ++col) {
                if (km_font_pixel(ch, col, row)) {
                    KmRect px_rect = {
                        cx + (float)col * scale,
                        cy + (float)row * scale,
                        scale,
                        scale,
                    };
                    km_raster_fill_rect(fb, clip, px_rect, color);
                }
            }
        }
        cx += 6.0f * scale;
    }
}

static void km_raster_text_ttf(KmFramebuffer*        fb,
                               KmClipBox             clip,
                               const KmFontStore*    fonts,
                               const KmTextureStore* textures,
                               KmFontId              font_id,
                               const char*           text,
                               size_t                len,
                               float                 start_x,
                               float                 start_y,
                               float                 max_w,
                               KmColor               color) {
    const KmFont*    f     = km_font_get(fonts, font_id);
    const KmTexture* atlas = f ? km_texture_get(textures, f->atlas_tex) : nullptr;
    if (!f || !atlas)
        return;
    float  pen_x      = start_x;
    float  baseline_y = start_y + f->ascent;
    size_t i          = 0u;
    while (i < len) {
        uint32_t cp = km_utf8_next_codepoint(text, len, &i);
        if (cp == '\n') {
            pen_x = start_x;
            baseline_y += f->line_height;
            continue;
        }
        if (cp == 0u)
            continue;
        if (cp == '\t')
            cp = ' ';
        bool           found = false;
        const KmGlyph* g     = km_font_lookup_glyph(f, cp, &found);
        if (!found) {
            char          fb_ch = km_utf8_fallback_ascii(cp);
            unsigned char uc    = (unsigned char)fb_ch;
            g                   = (uc >= 32u && uc <= 126u) ? &f->glyphs[uc - 32u] : &f->glyphs[95];
        }
        KmRect src = {0};
        KmRect dst = {0};
        if (km_font_layout_glyph_quad(f, g, pen_x, baseline_y, max_w, &src, &dst)) {
            km_raster_sprite(fb, clip, atlas, src, dst, 0.0f, false, false, color);
        }
        pen_x += g->xadvance;
    }
}

bool km_fb_init(KmFramebuffer* fb, uint32_t width, uint32_t height) {
    if (!fb || width == 0 || height == 0)
        return false;
    size_t   total = (size_t)width * (size_t)height * 4u;
    uint8_t* px    = calloc(1, total);
    if (!px)
        return false;
    fb->width  = width;
    fb->height = height;
    fb->pixels = px;
    return true;
}

void km_fb_free(KmFramebuffer* fb) {
    if (!fb)
        return;
    free(fb->pixels);
    fb->pixels = nullptr;
    fb->width  = 0;
    fb->height = 0;
}

bool km_fb_resize(KmFramebuffer* fb, uint32_t width, uint32_t height) {
    if (!fb || width == 0 || height == 0)
        return false;
    if (fb->width == width && fb->height == height && fb->pixels)
        return true;
    size_t   total = (size_t)width * (size_t)height * 4u;
    uint8_t* px    = calloc(1, total);
    if (!px)
        return false;
    free(fb->pixels);
    fb->width  = width;
    fb->height = height;
    fb->pixels = px;
    return true;
}

KmColor km_fb_get_pixel(const KmFramebuffer* fb, uint32_t x, uint32_t y) {
    if (!fb || !fb->pixels || x >= fb->width || y >= fb->height)
        return (KmColor){0, 0, 0, 0};
    size_t idx = ((size_t)y * (size_t)fb->width + (size_t)x) * 4u;
    return (KmColor){fb->pixels[idx], fb->pixels[idx + 1], fb->pixels[idx + 2], fb->pixels[idx + 3]};
}

uint64_t km_fb_checksum(const KmFramebuffer* fb) {
    if (!fb || !fb->pixels)
        return 0;
    uint64_t h     = 14695981039346656037ULL;
    size_t   total = (size_t)fb->width * (size_t)fb->height * 4u;
    for (size_t i = 0; i < total; ++i) {
        h ^= (uint64_t)fb->pixels[i];
        h *= 1099511628211ULL;
    }
    return h;
}

/* ── 3D scene ── the software twin of the shaders in km_mesh.c. */

enum {
    KM_ATTR_COLOR = 0, /* r g b a, 0..1, lit */
    KM_ATTR_UV    = 4,
    KM_ATTR_REL   = 6, /* position relative to the camera */
    KM_ATTR_COUNT = 9,
};

typedef struct {
    double x; /* clip space; the clip w is the distance along the view */
    double y;
    double w;
    double attr[KM_ATTR_COUNT];
} KmClipVertex;

typedef struct {
    KmFramebuffer*   fb;
    float*           depth; /* KM_CAMERA_NEAR / view distance; 0 is infinitely far */
    const KmScene*   scene;
    const KmTexture* tex;
    bool             see_through;
} KmMeshRaster;

static KmClipVertex km_shade_vertex(const KmScene*        scene,
                                    const float           clip_from_rel[16],
                                    const KmMeshInstance* inst,
                                    const double          cofactor[3][3],
                                    const KmMeshVertex*   v) {
    const double p[3] = {v->position.x, v->position.y, v->position.z};
    const double n[3] = {v->normal.x, v->normal.y, v->normal.z};
    double       rel[3];
    double       world_n[3];
    for (int r = 0; r < 3; ++r) {
        rel[r] =
            inst->rows[r][0] * p[0] + inst->rows[r][1] * p[1] + inst->rows[r][2] * p[2] + (double)inst->rows[r][3];
        world_n[r] = cofactor[r][0] * n[0] + cofactor[r][1] * n[1] + cofactor[r][2] * n[2];
    }
    const double len = sqrt(world_n[0] * world_n[0] + world_n[1] * world_n[1] + world_n[2] * world_n[2]);
    const double facing =
        world_n[0] * scene->sun_dir.x + world_n[1] * scene->sun_dir.y + world_n[2] * scene->sun_dir.z;
    const double lambert = facing > 0.0 ? facing / fmax(len, 1e-20) : 0.0;

    const float* m = clip_from_rel;
    return (KmClipVertex){
        .x = m[0] * rel[0] + m[4] * rel[1] + m[8] * rel[2],
        .y = m[1] * rel[0] + m[5] * rel[1] + m[9] * rel[2],
        .w = m[3] * rel[0] + m[7] * rel[1] + m[11] * rel[2],
        .attr =
            {
                (v->color.r * inst->tint.r) / 65025.0 * (scene->ambient.x + scene->sun_color.x * lambert),
                (v->color.g * inst->tint.g) / 65025.0 * (scene->ambient.y + scene->sun_color.y * lambert),
                (v->color.b * inst->tint.b) / 65025.0 * (scene->ambient.z + scene->sun_color.z * lambert),
                (v->color.a * inst->tint.a) / 65025.0,
                v->uv.x,
                v->uv.y,
                rel[0],
                rel[1],
                rel[2],
            },
    };
}

static int km_wrap_int(int v, int n) {
    const int r = v % n;
    return r < 0 ? r + n : r;
}

/* Repeats the texture outside 0..1, unlike km_sample_tex. */
static void km_sample_tex_repeat(const KmTexture* tex, double u, double v, double out[4]) {
    const double tx     = (u - floor(u)) * tex->width;
    const double ty     = (v - floor(v)) * tex->height;
    const bool   linear = tex->filter != KM_FILTER_NEAREST;
    const double fx     = linear ? tx - 0.5 : tx;
    const double fy     = linear ? ty - 0.5 : ty;
    const int    x0     = (int)floor(fx);
    const int    y0     = (int)floor(fy);
    const double wx     = linear ? fx - x0 : 0.0;
    const double wy     = linear ? fy - y0 : 0.0;
    const double w[4]   = {(1.0 - wx) * (1.0 - wy), wx * (1.0 - wy), (1.0 - wx) * wy, wx * wy};
    for (int c = 0; c < 4; ++c)
        out[c] = 0.0;
    for (int i = 0; i < 4; ++i) {
        if (w[i] == 0.0)
            continue;
        const size_t   x  = (size_t)km_wrap_int(x0 + (i & 1), (int)tex->width);
        const size_t   y  = (size_t)km_wrap_int(y0 + (i >> 1), (int)tex->height);
        const uint8_t* px = &tex->pixels[(y * tex->width + x) * 4u];
        for (int c = 0; c < 4; ++c)
            out[c] += w[i] * px[c] / 255.0;
    }
}

static void km_shade_pixel(const KmMeshRaster* r, int x, int y, const double attr[KM_ATTR_COUNT]) {
    double texel[4] = {1.0, 1.0, 1.0, 1.0};
    if (r->tex)
        km_sample_tex_repeat(r->tex, attr[KM_ATTR_UV], attr[KM_ATTR_UV + 1], texel);
    const KmScene* s    = r->scene;
    double         haze = 0.0;
    if (s->has_haze) {
        const double* rel  = &attr[KM_ATTR_REL];
        const double  dist = sqrt(rel[0] * rel[0] + rel[1] * rel[1] + rel[2] * rel[2]);
        haze = fmin(fmax((dist - (double)s->haze_start) / ((double)s->haze_end - (double)s->haze_start), 0.0), 1.0);
    }
    const double haze_rgb[3] = {s->haze_color.x, s->haze_color.y, s->haze_color.z};
    uint8_t      rgb[3];
    for (int c = 0; c < 3; ++c) {
        const double lit = fmin(texel[c] * attr[KM_ATTR_COLOR + c], 1.0);
        rgb[c]           = km_clamp_u8_float((float)((lit + (haze_rgb[c] - lit) * haze) * 255.0));
    }
    const uint8_t a = r->see_through ? km_clamp_u8_float((float)(texel[3] * attr[KM_ATTR_COLOR + 3] * 255.0)) : 255u;
    km_blend_pixel(r->fb, x, y, (KmColor){rgb[0], rgb[1], rgb[2], a});
}

/* Twice the signed area of a, b, p. Exactly negated when a and b swap, so triangles sharing an edge never both cover
 * nor both miss a pixel. */
static double km_edge(const double a[2], const double b[2], double px, double py) {
    if (a[0] > b[0] || (a[0] == b[0] && a[1] > b[1]))
        return -((a[0] - b[0]) * (py - b[1]) - (a[1] - b[1]) * (px - b[0]));
    return (b[0] - a[0]) * (py - a[1]) - (b[1] - a[1]) * (px - a[0]);
}

/* All three corners are in front of the near plane. */
static void km_raster_clip_triangle(const KmMeshRaster* r,
                                    const KmClipVertex* v0,
                                    const KmClipVertex* v1,
                                    const KmClipVertex* v2) {
    const KmClipVertex* v[3] = {v0, v1, v2};
    const double        fw   = r->fb->width;
    const double        fh   = r->fb->height;
    double              s[3][2];
    for (int i = 0; i < 3; ++i) {
        s[i][0] = (v[i]->x / v[i]->w * 0.5 + 0.5) * fw;
        s[i][1] = (0.5 - v[i]->y / v[i]->w * 0.5) * fh;
        if (!isfinite(s[i][0]) || !isfinite(s[i][1]))
            return;
    }
    double area = km_edge(s[0], s[1], s[2][0], s[2][1]);
    if (area == 0.0 || !isfinite(area))
        return;
    int order[3] = {0, 1, 2};
    if (area < 0.0) {
        order[1] = 2;
        order[2] = 1;
        area     = -area;
    }
    const double* p[3] = {s[order[0]], s[order[1]], s[order[2]]};
    const int     x0   = (int)fmin(fmax(floor(fmin(p[0][0], fmin(p[1][0], p[2][0]))), 0.0), fw);
    const int     y0   = (int)fmin(fmax(floor(fmin(p[0][1], fmin(p[1][1], p[2][1]))), 0.0), fh);
    const int     x1   = (int)fmin(fmax(ceil(fmax(p[0][0], fmax(p[1][0], p[2][0]))), 0.0), fw);
    const int     y1   = (int)fmin(fmax(ceil(fmax(p[0][1], fmax(p[1][1], p[2][1]))), 0.0), fh);

    /* Edge i is opposite corner i. A pixel exactly on an edge belongs to the triangle whose top or left edge it is. */
    double iw[3];
    bool   owns_edge[3];
    for (int i = 0; i < 3; ++i) {
        const double* a = p[(i + 1) % 3];
        const double* b = p[(i + 2) % 3];
        owns_edge[i]    = b[1] < a[1] || (b[1] == a[1] && b[0] > a[0]);
        iw[i]           = 1.0 / v[order[i]]->w;
    }
    for (int y = y0; y < y1; ++y) {
        const double py      = y + 0.5;
        bool         entered = false;
        for (int x = x0; x < x1; ++x) {
            const double px   = x + 0.5;
            const double e[3] = {
                km_edge(p[1], p[2], px, py), km_edge(p[2], p[0], px, py), km_edge(p[0], p[1], px, py)};
            bool inside = true;
            for (int i = 0; i < 3; ++i)
                inside = inside && (e[i] > 0.0 || (e[i] == 0.0 && owns_edge[i]));
            if (!inside) {
                if (entered)
                    break;
                continue;
            }
            entered              = true;
            const double w0      = e[0] / area * iw[0];
            const double w1      = e[1] / area * iw[1];
            const double w2      = e[2] / area * iw[2];
            const double inv_w   = w0 + w1 + w2;
            const float  depth   = (float)(KM_CAMERA_NEAR * inv_w);
            float*       nearest = &r->depth[(size_t)y * r->fb->width + (size_t)x];
            if (!(depth > *nearest))
                continue;
            if (!r->see_through)
                *nearest = depth;
            double attr[KM_ATTR_COUNT];
            for (int k = 0; k < KM_ATTR_COUNT; ++k)
                attr[k] = (w0 * v[order[0]]->attr[k] + w1 * v[order[1]]->attr[k] + w2 * v[order[2]]->attr[k]) / inv_w;
            km_shade_pixel(r, x, y, attr);
        }
    }
}

/* Where the edge from `in` to `out`, which is behind the near plane, crosses it. */
static KmClipVertex km_clip_near(const KmClipVertex* in, const KmClipVertex* out) {
    const double t   = (in->w - (double)KM_CAMERA_NEAR) / (in->w - out->w);
    KmClipVertex mid = {
        .x = in->x + (out->x - in->x) * t,
        .y = in->y + (out->y - in->y) * t,
        .w = KM_CAMERA_NEAR,
    };
    for (int k = 0; k < KM_ATTR_COUNT; ++k)
        mid.attr[k] = in->attr[k] + (out->attr[k] - in->attr[k]) * t;
    return mid;
}

static void km_raster_mesh_triangle(const KmMeshRaster* r, const KmClipVertex* const tri[3]) {
    KmClipVertex poly[4];
    int          n = 0;
    for (int i = 0; i < 3; ++i) {
        const KmClipVertex* a    = tri[i];
        const KmClipVertex* b    = tri[(i + 1) % 3];
        const bool          a_in = a->w >= (double)KM_CAMERA_NEAR;
        const bool          b_in = b->w >= (double)KM_CAMERA_NEAR;
        if (a_in)
            poly[n++] = *a;
        if (a_in != b_in)
            poly[n++] = a_in ? km_clip_near(a, b) : km_clip_near(b, a);
    }
    for (int i = 2; i < n; ++i)
        km_raster_clip_triangle(r, &poly[0], &poly[i - 1], &poly[i]);
}

static void
km_raster_scene(KmFramebuffer* fb, const KmScene* scene, const KmMeshStore* meshes, const KmTextureStore* textures) {
    KmSceneFrame frame = {0};
    if (!km_scene_build_frame(scene, meshes, &frame) || frame.instance_count == 0u) {
        km_scene_frame_free(&frame);
        return;
    }
    size_t max_vertices = 0u;
    for (size_t b = 0u; b < frame.batch_count; ++b) {
        const KmMesh* mesh = km_mesh_get(meshes, frame.batches[b].mesh);
        if (mesh->vertex_count > max_vertices)
            max_vertices = mesh->vertex_count;
    }
    float*        depth    = calloc((size_t)fb->width * (size_t)fb->height, sizeof(float));
    KmClipVertex* vertices = malloc(max_vertices * sizeof(KmClipVertex));
    if (depth && vertices) {
        float clip_from_rel[16];
        km_camera_matrix(&scene->camera, (float)fb->width / (float)fb->height, clip_from_rel);
        for (size_t b = 0u; b < frame.batch_count; ++b) {
            const KmMeshBatch* batch = &frame.batches[b];
            const KmMesh*      mesh  = km_mesh_get(meshes, batch->mesh);
            const KmTexture*   tex   = km_texture_get(textures, mesh->texture);
            const KmMeshRaster r     = {
                .fb          = fb,
                .depth       = depth,
                .scene       = scene,
                .tex         = tex && tex->pixels ? tex : nullptr,
                .see_through = batch->see_through,
            };
            for (size_t i = 0u; i < batch->count; ++i) {
                const KmMeshInstance* inst = &frame.instances[batch->first + i];
                double                cofactor[3][3];
                for (int row = 0; row < 3; ++row) {
                    const float* a = inst->rows[(row + 1) % 3];
                    const float* c = inst->rows[(row + 2) % 3];
                    for (int col = 0; col < 3; ++col) {
                        const int j        = (col + 1) % 3;
                        const int k        = (col + 2) % 3;
                        cofactor[row][col] = (double)a[j] * c[k] - (double)a[k] * c[j];
                    }
                }
                const double det = inst->rows[0][0] * cofactor[0][0] + inst->rows[0][1] * cofactor[0][1] +
                                   inst->rows[0][2] * cofactor[0][2];
                if (det < 0.0) {
                    /* Mirrored: the cofactor matrix would turn normals inside out. */
                    for (int k = 0; k < 9; ++k)
                        cofactor[k / 3][k % 3] = -cofactor[k / 3][k % 3];
                }
                for (uint32_t k = 0u; k < mesh->vertex_count; ++k)
                    vertices[k] = km_shade_vertex(scene, clip_from_rel, inst, cofactor, &mesh->vertices[k]);
                for (uint32_t k = 0u; k < mesh->index_count; k += 3u) {
                    const KmClipVertex* const tri[3] = {&vertices[mesh->indices[k]],
                                                        &vertices[mesh->indices[k + 1u]],
                                                        &vertices[mesh->indices[k + 2u]]};
                    km_raster_mesh_triangle(&r, tri);
                }
            }
        }
    }
    free(depth);
    free(vertices);
    km_scene_frame_free(&frame);
}

static void km_fb_fill(KmFramebuffer* fb, KmColor color) {
    size_t npx = (size_t)fb->width * (size_t)fb->height;
    for (size_t p = 0; p < npx; ++p) {
        fb->pixels[p * 4u + 0] = color.r;
        fb->pixels[p * 4u + 1] = color.g;
        fb->pixels[p * 4u + 2] = color.b;
        fb->pixels[p * 4u + 3] = color.a;
    }
}

void km_raster_frame(KmFramebuffer*        fb,
                     const KmDrawList*     dl,
                     const KmTextureStore* textures,
                     const KmFontStore*    fonts,
                     const KmMeshStore*    meshes) {
    if (!fb || !fb->pixels || !dl)
        return;
    const bool has_scene = meshes && dl->scene.has_camera;
    if (has_scene) {
        KmColor clear = KM_DEFAULT_CLEAR_COLOR;
        for (size_t i = 0; i < dl->count; ++i) {
            if (dl->cmds[i].kind == KM_CMD_CLEAR)
                clear = dl->cmds[i].color;
        }
        km_fb_fill(fb, clear);
        km_raster_scene(fb, &dl->scene, meshes, textures);
    }
    bool      has_clip  = false;
    KmRect    clip_rect = {0, 0, (float)fb->width, (float)fb->height};
    KmClipBox clip      = km_make_clip_box(fb->width, fb->height, false, clip_rect);

    for (size_t i = 0; i < dl->count; ++i) {
        const KmDrawCmd* cmd = &dl->cmds[i];
        switch (cmd->kind) {
        case KM_CMD_CLEAR:
            if (!has_scene)
                km_fb_fill(fb, cmd->color);
            break;
        case KM_CMD_CLIP:
            has_clip  = cmd->as.clip.enabled;
            clip_rect = cmd->as.clip.rect;
            clip      = km_make_clip_box(fb->width, fb->height, has_clip, clip_rect);
            break;
        case KM_CMD_RECT:
            if (cmd->as.rect.filled) {
                km_raster_fill_rect(fb, clip, cmd->as.rect.rect, cmd->color);
            } else {
                km_raster_stroke_rect(fb, clip, cmd->as.rect.rect, cmd->as.rect.thickness, cmd->color);
            }
            break;
        case KM_CMD_LINE:
            km_raster_line(fb,
                           clip,
                           cmd->as.line.x0,
                           cmd->as.line.y0,
                           cmd->as.line.x1,
                           cmd->as.line.y1,
                           cmd->as.line.thickness,
                           cmd->color);
            break;
        case KM_CMD_CIRCLE:
            km_raster_circle(fb,
                             clip,
                             cmd->as.circle.cx,
                             cmd->as.circle.cy,
                             cmd->as.circle.radius,
                             cmd->as.circle.filled,
                             cmd->as.circle.thickness,
                             cmd->color);
            break;
        case KM_CMD_TRIANGLE:
            km_raster_triangle(fb,
                               clip,
                               cmd->as.triangle.x0,
                               cmd->as.triangle.y0,
                               cmd->as.triangle.x1,
                               cmd->as.triangle.y1,
                               cmd->as.triangle.x2,
                               cmd->as.triangle.y2,
                               cmd->color);
            break;
        case KM_CMD_SPRITE: {
            const KmTexture* tex = km_texture_get(textures, cmd->as.sprite.texture);
            km_raster_sprite(fb,
                             clip,
                             tex,
                             cmd->as.sprite.src,
                             cmd->as.sprite.dst,
                             cmd->as.sprite.rotation,
                             cmd->as.sprite.flip_x,
                             cmd->as.sprite.flip_y,
                             cmd->color);
            break;
        }
        case KM_CMD_TEXT: {
            const char* s = km_draw_cmd_text_ptr(dl, cmd);
            if (cmd->as.text.font != 0u) {
                km_raster_text_ttf(fb,
                                   clip,
                                   fonts,
                                   textures,
                                   cmd->as.text.font,
                                   s,
                                   cmd->as.text.len,
                                   cmd->as.text.x,
                                   cmd->as.text.y,
                                   cmd->as.text.max_w,
                                   cmd->color);
            } else {
                km_raster_text(
                    fb, clip, s, cmd->as.text.len, cmd->as.text.x, cmd->as.text.y, cmd->as.text.scale, cmd->color);
            }
            break;
        }
        case KM_CMD_INSTANCES: {
            size_t off   = cmd->as.instances.offset;
            size_t count = cmd->as.instances.count;
            if (off > dl->instance_count || count > dl->instance_count - off)
                break;
            const KmTexture* tex =
                cmd->as.instances.texture != 0u ? km_texture_get(textures, cmd->as.instances.texture) : nullptr;
            for (size_t j = 0u; j < count; ++j) {
                const KmDrawInstance* inst = &dl->instances[off + j];
                if (tex == nullptr) {
                    if (inst->rotation == 0.0f) {
                        km_raster_fill_rect(fb, clip, inst->dst, inst->color);
                    } else {
                        float cx = inst->dst.x + inst->dst.w * 0.5f;
                        float cy = inst->dst.y + inst->dst.h * 0.5f;
                        float hw = inst->dst.w * 0.5f;
                        float hh = inst->dst.h * 0.5f;
                        float c  = cosf(inst->rotation);
                        float s  = sinf(inst->rotation);
                        float x0 = cx - hw * c + hh * s;
                        float y0 = cy - hw * s - hh * c;
                        float x1 = cx + hw * c + hh * s;
                        float y1 = cy + hw * s - hh * c;
                        float x2 = cx + hw * c - hh * s;
                        float y2 = cy + hw * s + hh * c;
                        float x3 = cx - hw * c - hh * s;
                        float y3 = cy - hw * s + hh * c;
                        km_raster_triangle(fb, clip, x0, y0, x1, y1, x2, y2, inst->color);
                        km_raster_triangle(fb, clip, x0, y0, x2, y2, x3, y3, inst->color);
                    }
                } else {
                    KmRect src_rc = cmd->as.instances.use_src_uv ? inst->src : (KmRect){0.0f, 0.0f, 0.0f, 0.0f};
                    bool   fx     = (inst->flags & KM_INSTANCE_FLIP_X) != 0u;
                    bool   fy     = (inst->flags & KM_INSTANCE_FLIP_Y) != 0u;
                    km_raster_sprite(fb, clip, tex, src_rc, inst->dst, inst->rotation, fx, fy, inst->color);
                }
            }
            break;
        }
        }
    }
}

void km_raster_draw_list_ex(KmFramebuffer*        fb,
                            const KmDrawList*     dl,
                            const KmTextureStore* textures,
                            const KmFontStore*    fonts) {
    km_raster_frame(fb, dl, textures, fonts, nullptr);
}

void km_raster_draw_list(KmFramebuffer* fb, const KmDrawList* dl) {
    km_raster_draw_list_ex(fb, dl, nullptr, nullptr);
}

bool km_png_encode(uint32_t width, uint32_t height, const uint8_t* rgba, uint8_t** out_bytes, size_t* out_len) {
    if (!rgba || !out_bytes || !out_len || width == 0 || height == 0)
        return false;
    *out_bytes = nullptr;
    *out_len   = 0;

    SummaPngEncodeResult res = summa_png_encode(rgba, width, height, 4u, nullptr);
    if (res.error != SUMMA_PNG_OK || !res.data) {
        summa_png_encode_result_free(&res);
        return false;
    }

    *out_bytes = res.data;
    *out_len   = res.len;
    return true;
}

bool km_png_decode(const uint8_t* png_bytes, size_t png_len, KmFramebuffer* out_fb) {
    if (!png_bytes || png_len == 0u || !out_fb)
        return false;
    *out_fb = (KmFramebuffer){0};

    SummaPngDecodeOptions opts = summa_png_decode_options_default();
    opts.desired_channels      = 4u;
    SummaPngImage img          = summa_png_decode(png_bytes, png_len, &opts);
    if (img.error != SUMMA_PNG_OK || !img.pixels || img.width == 0u || img.height == 0u) {
        summa_png_image_free(&img);
        return false;
    }

    out_fb->width  = img.width;
    out_fb->height = img.height;
    out_fb->pixels = img.pixels;
    return true;
}

bool km_png_write_file(const KmFramebuffer* fb, const char* path) {
    if (!fb || !fb->pixels || !path)
        return false;
    return summa_png_write_file(path, fb->pixels, fb->width, fb->height, 4u, nullptr) == SUMMA_PNG_OK;
}

bool km_png_read_file(const char* path, KmFramebuffer* out_fb) {
    if (!path || !out_fb)
        return false;
    *out_fb = (KmFramebuffer){0};

    SummaPngDecodeOptions opts = summa_png_decode_options_default();
    opts.desired_channels      = 4u;
    SummaPngImage img          = summa_png_read_file(path, &opts);
    if (img.error != SUMMA_PNG_OK || !img.pixels || img.width == 0u || img.height == 0u) {
        summa_png_image_free(&img);
        return false;
    }

    out_fb->width  = img.width;
    out_fb->height = img.height;
    out_fb->pixels = img.pixels;
    return true;
}
