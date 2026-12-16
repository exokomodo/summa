#include <komodo/km_font.h>
#include <komodo/km_raster.h>
#include <komodo/km_ttf.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
                               KmColor               color) {
    const KmFont*    f     = km_font_get(fonts, font_id);
    const KmTexture* atlas = f ? km_texture_get(textures, f->atlas_tex) : nullptr;
    if (!f || !atlas)
        return;
    float  pen_x      = start_x;
    float  baseline_y = start_y + f->ascent;
    size_t i          = 0u;
    while (i < len) {
        int gi = km_utf8_next_glyph_index(text, len, &i);
        if (gi == -2) {
            pen_x = start_x;
            baseline_y += f->line_height;
            continue;
        }
        if (gi < 0)
            continue;
        const KmGlyph* g  = &f->glyphs[gi];
        float          gw = g->x1 - g->x0;
        float          gh = g->y1 - g->y0;
        if (gw > 0.0f && gh > 0.0f) {
            float  inv = (f->raster_scale > 0.0f && f->raster_scale != 1.0f) ? (1.0f / f->raster_scale) : 1.0f;
            KmRect src = {g->x0, g->y0, gw, gh};
            KmRect dst = {pen_x + g->xoff, baseline_y + g->yoff, gw * inv, gh * inv};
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

void km_raster_draw_list_ex(KmFramebuffer*        fb,
                            const KmDrawList*     dl,
                            const KmTextureStore* textures,
                            const KmFontStore*    fonts) {
    if (!fb || !fb->pixels || !dl)
        return;
    bool      has_clip  = false;
    KmRect    clip_rect = {0, 0, (float)fb->width, (float)fb->height};
    KmClipBox clip      = km_make_clip_box(fb->width, fb->height, false, clip_rect);

    for (size_t i = 0; i < dl->count; ++i) {
        const KmDrawCmd* cmd = &dl->cmds[i];
        switch (cmd->kind) {
        case KM_CMD_CLEAR: {
            size_t npx = (size_t)fb->width * (size_t)fb->height;
            for (size_t p = 0; p < npx; ++p) {
                fb->pixels[p * 4u + 0] = cmd->color.r;
                fb->pixels[p * 4u + 1] = cmd->color.g;
                fb->pixels[p * 4u + 2] = cmd->color.b;
                fb->pixels[p * 4u + 3] = cmd->color.a;
            }
            break;
        }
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

void km_raster_draw_list(KmFramebuffer* fb, const KmDrawList* dl) {
    km_raster_draw_list_ex(fb, dl, nullptr, nullptr);
}

static void km_write_be32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xffu);
    p[1] = (uint8_t)((v >> 16) & 0xffu);
    p[2] = (uint8_t)((v >> 8) & 0xffu);
    p[3] = (uint8_t)(v & 0xffu);
}

static uint32_t km_crc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xffffffffu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint32_t)data[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = -(crc & 1u);
            crc           = (crc >> 1) ^ (0xedb88320u & mask);
        }
    }
    return ~crc;
}

static uint32_t km_adler32(const uint8_t* data, size_t len) {
    uint32_t s1 = 1u;
    uint32_t s2 = 0u;
    for (size_t i = 0; i < len; ++i) {
        s1 = (s1 + data[i]) % 65521u;
        s2 = (s2 + s1) % 65521u;
    }
    return (s2 << 16) | s1;
}

static bool km_append_png_chunk(uint8_t* buf, size_t* pos, const char tag[4], const uint8_t* payload, uint32_t len) {
    km_write_be32(buf + *pos, len);
    *pos += 4;
    size_t crc_start = *pos;
    memcpy(buf + *pos, tag, 4);
    *pos += 4;
    if (len > 0 && payload) {
        memcpy(buf + *pos, payload, len);
        *pos += len;
    }
    uint32_t crc = km_crc32(buf + crc_start, 4u + (size_t)len);
    km_write_be32(buf + *pos, crc);
    *pos += 4;
    return true;
}

bool km_png_encode(uint32_t width, uint32_t height, const uint8_t* rgba, uint8_t** out_bytes, size_t* out_len) {
    if (!rgba || !out_bytes || !out_len || width == 0 || height == 0)
        return false;
    *out_bytes = nullptr;
    *out_len   = 0;

    size_t   stride  = (size_t)width * 4u;
    size_t   raw_len = ((size_t)height) * (1u + stride);
    uint8_t* raw     = malloc(raw_len);
    if (!raw)
        return false;
    for (uint32_t y = 0; y < height; ++y) {
        size_t row_off = (size_t)y * (1u + stride);
        raw[row_off]   = 0; /* filter type None */
        memcpy(raw + row_off + 1u, rgba + (size_t)y * stride, stride);
    }

    size_t block_count = (raw_len + 65534u) / 65535u;
    if (block_count == 0)
        block_count = 1;
    size_t   zlib_len = 2u + block_count * 5u + raw_len + 4u;
    uint8_t* zlib_buf = malloc(zlib_len);
    if (!zlib_buf) {
        free(raw);
        return false;
    }

    size_t zp      = 0;
    zlib_buf[zp++] = 0x78u; /* CMF: Deflate, 32K window */
    zlib_buf[zp++] = 0x01u; /* FLG: FCHECK makes 0x7801 % 31 == 0 */
    size_t rem     = raw_len;
    size_t rp      = 0;
    while (rem > 0) {
        uint16_t chunk  = (rem > 65535u) ? 65535u : (uint16_t)rem;
        bool     last   = (rem == (size_t)chunk);
        zlib_buf[zp++]  = last ? 0x01u : 0x00u;
        zlib_buf[zp++]  = (uint8_t)(chunk & 0xffu);
        zlib_buf[zp++]  = (uint8_t)((chunk >> 8) & 0xffu);
        uint16_t nchunk = (uint16_t)(~chunk);
        zlib_buf[zp++]  = (uint8_t)(nchunk & 0xffu);
        zlib_buf[zp++]  = (uint8_t)((nchunk >> 8) & 0xffu);
        memcpy(zlib_buf + zp, raw + rp, chunk);
        zp += chunk;
        rp += chunk;
        rem -= chunk;
    }
    km_write_be32(zlib_buf + zp, km_adler32(raw, raw_len));
    zp += 4;
    free(raw);

    size_t   total_png = 8u + (12u + 13u) + (12u + zp) + 12u;
    uint8_t* png       = malloc(total_png);
    if (!png) {
        free(zlib_buf);
        return false;
    }

    static const uint8_t PNG_SIG[8] = {137u, 80u, 78u, 71u, 13u, 10u, 26u, 10u};
    memcpy(png, PNG_SIG, 8);
    size_t pos = 8;

    uint8_t ihdr[13];
    km_write_be32(ihdr + 0, width);
    km_write_be32(ihdr + 4, height);
    ihdr[8]  = 8u; /* bit depth */
    ihdr[9]  = 6u; /* RGBA */
    ihdr[10] = 0u;
    ihdr[11] = 0u;
    ihdr[12] = 0u;
    km_append_png_chunk(png, &pos, "IHDR", ihdr, 13u);
    km_append_png_chunk(png, &pos, "IDAT", zlib_buf, (uint32_t)zp);
    km_append_png_chunk(png, &pos, "IEND", nullptr, 0u);

    free(zlib_buf);
    *out_bytes = png;
    *out_len   = pos;
    return true;
}

bool km_png_write_file(const KmFramebuffer* fb, const char* path) {
    if (!fb || !fb->pixels || !path)
        return false;
    uint8_t* png     = nullptr;
    size_t   png_len = 0;
    if (!km_png_encode(fb->width, fb->height, fb->pixels, &png, &png_len))
        return false;
    FILE* f = fopen(path, "wb");
    if (!f) {
        free(png);
        return false;
    }
    size_t written = fwrite(png, 1, png_len, f);
    int    rc      = fclose(f);
    free(png);
    return written == png_len && rc == 0;
}
