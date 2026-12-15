#include <komodo/km_draw.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static bool km_draw_push_cmd(KmDrawList* dl, KmDrawCmd cmd) {
    if (!dl)
        return false;
    if (dl->count == dl->capacity) {
        size_t     next  = dl->capacity ? dl->capacity * 2 : 64;
        KmDrawCmd* grown = realloc(dl->cmds, next * sizeof(KmDrawCmd));
        if (!grown)
            return false;
        dl->cmds     = grown;
        dl->capacity = next;
    }
    dl->cmds[dl->count++] = cmd;
    return true;
}

static size_t km_draw_intern_text(KmDrawList* dl, const char* text, size_t len, size_t* out_len) {
    if (!dl || !text || len == 0) {
        *out_len = 0;
        return dl ? dl->str_len : 0;
    }
    size_t need = dl->str_len + len + 1;
    if (need > dl->str_cap) {
        size_t next = dl->str_cap ? dl->str_cap * 2 : 256;
        while (next < need)
            next *= 2;
        char* grown = realloc(dl->str_buf, next);
        if (!grown) {
            *out_len = 0;
            return dl->str_len;
        }
        dl->str_buf = grown;
        dl->str_cap = next;
    }
    size_t off = dl->str_len;
    memcpy(dl->str_buf + off, text, len);
    dl->str_buf[off + len] = '\0';
    dl->str_len += len + 1;
    *out_len = len;
    return off;
}

void km_draw_init(KmDrawList* dl) {
    if (!dl)
        return;
    memset(dl, 0, sizeof(*dl));
}

void km_draw_free(KmDrawList* dl) {
    if (!dl)
        return;
    free(dl->cmds);
    free(dl->str_buf);
    memset(dl, 0, sizeof(*dl));
}

void km_draw_reset(KmDrawList* dl) {
    if (!dl)
        return;
    dl->count      = 0;
    dl->str_len    = 0;
    dl->clip_depth = 0;
}

void km_clear(KmDrawList* dl, KmColor color) {
    KmDrawCmd cmd = {.kind = KM_CMD_CLEAR, .color = color};
    km_draw_push_cmd(dl, cmd);
}

void km_draw_rect(KmDrawList* dl, KmRect rect, KmColor color) {
    if (rect.w <= 0.0f || rect.h <= 0.0f)
        return;
    KmDrawCmd cmd = {
        .kind    = KM_CMD_RECT,
        .color   = color,
        .as.rect = {.rect = rect, .filled = true, .thickness = 0.0f},
    };
    km_draw_push_cmd(dl, cmd);
}

void km_draw_rect_lines(KmDrawList* dl, KmRect rect, float thickness, KmColor color) {
    if (rect.w <= 0.0f || rect.h <= 0.0f || thickness <= 0.0f)
        return;
    KmDrawCmd cmd = {
        .kind    = KM_CMD_RECT,
        .color   = color,
        .as.rect = {.rect = rect, .filled = false, .thickness = thickness},
    };
    km_draw_push_cmd(dl, cmd);
}

void km_draw_line(KmDrawList* dl, float x0, float y0, float x1, float y1, float thickness, KmColor color) {
    if (thickness <= 0.0f)
        return;
    KmDrawCmd cmd = {
        .kind    = KM_CMD_LINE,
        .color   = color,
        .as.line = {.x0 = x0, .y0 = y0, .x1 = x1, .y1 = y1, .thickness = thickness},
    };
    km_draw_push_cmd(dl, cmd);
}

void km_draw_circle(KmDrawList* dl, float cx, float cy, float radius, KmColor color) {
    if (radius <= 0.0f)
        return;
    KmDrawCmd cmd = {
        .kind      = KM_CMD_CIRCLE,
        .color     = color,
        .as.circle = {.cx = cx, .cy = cy, .radius = radius, .filled = true, .thickness = 0.0f},
    };
    km_draw_push_cmd(dl, cmd);
}

void km_draw_circle_lines(KmDrawList* dl, float cx, float cy, float radius, float thickness, KmColor color) {
    if (radius <= 0.0f || thickness <= 0.0f)
        return;
    KmDrawCmd cmd = {
        .kind      = KM_CMD_CIRCLE,
        .color     = color,
        .as.circle = {.cx = cx, .cy = cy, .radius = radius, .filled = false, .thickness = thickness},
    };
    km_draw_push_cmd(dl, cmd);
}

void km_draw_triangle(KmDrawList* dl, float x0, float y0, float x1, float y1, float x2, float y2, KmColor color) {
    float area2 = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
    if (!(area2 <= -1e-6f || area2 >= 1e-6f))
        return;
    KmDrawCmd cmd = {
        .kind        = KM_CMD_TRIANGLE,
        .color       = color,
        .as.triangle = {.x0 = x0, .y0 = y0, .x1 = x1, .y1 = y1, .x2 = x2, .y2 = y2},
    };
    km_draw_push_cmd(dl, cmd);
}

void km_draw_text_n(KmDrawList* dl, const char* text, size_t len, float x, float y, float scale, KmColor color) {
    if (!dl || !text || len == 0 || scale <= 0.0f)
        return;
    size_t stored_len = 0;
    size_t off        = km_draw_intern_text(dl, text, len, &stored_len);
    if (stored_len == 0)
        return;
    KmDrawCmd cmd = {
        .kind    = KM_CMD_TEXT,
        .color   = color,
        .as.text = {.font = 0u, .x = x, .y = y, .scale = scale, .offset = off, .len = stored_len},
    };
    km_draw_push_cmd(dl, cmd);
}

void km_draw_text(KmDrawList* dl, const char* text, float x, float y, float scale, KmColor color) {
    if (!text)
        return;
    km_draw_text_n(dl, text, strlen(text), x, y, scale, color);
}

void km_draw_text_font_n(
    KmDrawList* dl, KmFontId font, const char* text, size_t len, float x, float y, KmColor color) {
    if (!dl || !text || len == 0)
        return;
    size_t stored_len = 0;
    size_t off        = km_draw_intern_text(dl, text, len, &stored_len);
    if (stored_len == 0)
        return;
    KmDrawCmd cmd = {
        .kind    = KM_CMD_TEXT,
        .color   = color,
        .as.text = {.font = font, .x = x, .y = y, .scale = 1.0f, .offset = off, .len = stored_len},
    };
    km_draw_push_cmd(dl, cmd);
}

void km_draw_text_font(KmDrawList* dl, KmFontId font, const char* text, float x, float y, KmColor color) {
    if (!text)
        return;
    km_draw_text_font_n(dl, font, text, strlen(text), x, y, color);
}

void km_draw_texture_rect(KmDrawList* dl, KmTextureId tex, KmRect dst, KmColor tint) {
    km_draw_sprite(dl, tex, (KmRect){0.0f, 0.0f, 0.0f, 0.0f}, dst, 0.0f, false, false, tint);
}

void km_draw_sprite(
    KmDrawList* dl, KmTextureId tex, KmRect src, KmRect dst, float rotation, bool flip_x, bool flip_y, KmColor tint) {
    if (!dl || tex == 0u || dst.w <= 0.0f || dst.h <= 0.0f)
        return;
    KmDrawCmd cmd = {
        .kind  = KM_CMD_SPRITE,
        .color = tint,
        .as.sprite =
            {
                .texture  = tex,
                .src      = src,
                .dst      = dst,
                .rotation = rotation,
                .flip_x   = flip_x,
                .flip_y   = flip_y,
            },
    };
    km_draw_push_cmd(dl, cmd);
}

void km_draw_push_clip(KmDrawList* dl, KmRect rect) {
    if (!dl)
        return;
    KmRect next = rect;
    if (dl->clip_depth > 0) {
        next = km_rect_intersect(dl->clip_stack[dl->clip_depth - 1], rect);
    }
    if (dl->clip_depth < KM_DRAW_CLIP_STACK_CAP) {
        dl->clip_stack[dl->clip_depth++] = next;
    }
    KmDrawCmd cmd = {.kind = KM_CMD_CLIP, .as.clip = {.rect = next, .enabled = true}};
    km_draw_push_cmd(dl, cmd);
}

void km_draw_pop_clip(KmDrawList* dl) {
    if (!dl || dl->clip_depth == 0)
        return;
    dl->clip_depth--;
    KmDrawCmd cmd = {
        .kind = KM_CMD_CLIP,
        .as.clip =
            {
                .rect    = dl->clip_depth > 0 ? dl->clip_stack[dl->clip_depth - 1] : (KmRect){0, 0, 0, 0},
                .enabled = dl->clip_depth > 0,
            },
    };
    km_draw_push_cmd(dl, cmd);
}

bool km_scale_scissor_rect(
    KmRect logical_clip, float scale_x, float scale_y, uint32_t swap_w, uint32_t swap_h, KmIntRect* out_scissor) {
    if (!out_scissor)
        return false;
    *out_scissor = (KmIntRect){0, 0, 0, 0};
    if (swap_w == 0u || swap_h == 0u || !(scale_x > 0.0f) || !(scale_y > 0.0f) || !isfinite(scale_x) ||
        !isfinite(scale_y) || !(logical_clip.w > 0.0f) || !(logical_clip.h > 0.0f) || !isfinite(logical_clip.x) ||
        !isfinite(logical_clip.y) || !isfinite(logical_clip.w) || !isfinite(logical_clip.h)) {
        return false;
    }

    int   max_w = swap_w > (uint32_t)INT_MAX ? INT_MAX : (int)swap_w;
    int   max_h = swap_h > (uint32_t)INT_MAX ? INT_MAX : (int)swap_h;
    float fx0   = floorf(logical_clip.x * scale_x);
    float fy0   = floorf(logical_clip.y * scale_y);
    float fx1   = ceilf((logical_clip.x + logical_clip.w) * scale_x);
    float fy1   = ceilf((logical_clip.y + logical_clip.h) * scale_y);

    if (fx0 < 0.0f)
        fx0 = 0.0f;
    if (fy0 < 0.0f)
        fy0 = 0.0f;
    if (fx1 > (float)max_w)
        fx1 = (float)max_w;
    if (fy1 > (float)max_h)
        fy1 = (float)max_h;
    if (!(fx1 > fx0 && fy1 > fy0))
        return false;

    int x0 = (int)fx0;
    int y0 = (int)fy0;
    int x1 = (int)fx1;
    int y1 = (int)fy1;
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    if (x1 > max_w)
        x1 = max_w;
    if (y1 > max_h)
        y1 = max_h;
    if (x1 <= x0 || y1 <= y0)
        return false;

    *out_scissor = (KmIntRect){x0, y0, x1 - x0, y1 - y0};
    return true;
}

KmVec2 km_measure_text(const char* text, float scale) {
    if (!text || !*text || scale <= 0.0f)
        return (KmVec2){0.0f, 0.0f};
    float max_cols = 0.0f;
    float cur_cols = 0.0f;
    int   lines    = 1;
    for (const char* p = text; *p; ++p) {
        if (*p == '\n') {
            if (cur_cols > max_cols)
                max_cols = cur_cols;
            cur_cols = 0.0f;
            lines++;
        } else {
            cur_cols += 6.0f;
        }
    }
    if (cur_cols > max_cols)
        max_cols = cur_cols;
    float w = max_cols > 0.0f ? (max_cols - 1.0f) * scale : 0.0f;
    float h = (lines == 1) ? 7.0f * scale : ((float)(lines - 1) * 9.0f + 7.0f) * scale;
    return (KmVec2){w, h};
}
