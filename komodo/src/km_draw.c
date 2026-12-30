#include <komodo/km_draw.h>
#include <komodo/km_ttf.h>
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
    dl->active_instance_cmd = SIZE_MAX;
    km_scene_reset(&dl->scene);
}

void km_draw_free(KmDrawList* dl) {
    if (!dl)
        return;
    free(dl->cmds);
    free(dl->str_buf);
    free(dl->instances);
    km_scene_free(&dl->scene);
    memset(dl, 0, sizeof(*dl));
    dl->active_instance_cmd = SIZE_MAX;
}

void km_draw_reset(KmDrawList* dl) {
    if (!dl)
        return;
    dl->count               = 0;
    dl->str_len             = 0;
    dl->instance_count      = 0;
    dl->clip_depth          = 0;
    dl->active_instance_cmd = SIZE_MAX;
    km_scene_reset(&dl->scene);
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

void km_draw_text_font_fit_n(
    KmDrawList* dl, KmFontId font, const char* text, size_t len, float x, float y, float max_w, KmColor color) {
    if (!dl || !text || len == 0)
        return;
    size_t stored_len = 0;
    size_t off        = km_draw_intern_text(dl, text, len, &stored_len);
    if (stored_len == 0)
        return;
    KmDrawCmd cmd = {
        .kind    = KM_CMD_TEXT,
        .color   = color,
        .as.text = {.font = font, .x = x, .y = y, .scale = 1.0f, .max_w = max_w, .offset = off, .len = stored_len},
    };
    km_draw_push_cmd(dl, cmd);
}

void km_draw_text_font_n(
    KmDrawList* dl, KmFontId font, const char* text, size_t len, float x, float y, KmColor color) {
    km_draw_text_font_fit_n(dl, font, text, len, x, y, 0.0f, color);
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

static bool km_draw_ensure_instances(KmDrawList* dl, size_t extra) {
    if (!dl)
        return false;
    size_t need = dl->instance_count + extra;
    if (need <= dl->instance_cap)
        return true;
    size_t next = dl->instance_cap ? dl->instance_cap * 2u : 64u;
    while (next < need)
        next *= 2u;
    KmDrawInstance* grown = realloc(dl->instances, next * sizeof(KmDrawInstance));
    if (!grown)
        return false;
    dl->instances    = grown;
    dl->instance_cap = next;
    return true;
}

void km_draw_instances_begin(KmDrawList* dl, KmTextureId tex, bool use_src_uv) {
    if (!dl)
        return;
    if (dl->active_instance_cmd != SIZE_MAX) {
        km_draw_instances_end(dl);
    }
    KmDrawCmd cmd = {
        .kind  = KM_CMD_INSTANCES,
        .color = {255, 255, 255, 255},
        .as.instances =
            {
                .texture    = tex,
                .offset     = dl->instance_count,
                .count      = 0u,
                .use_src_uv = use_src_uv,
            },
    };
    if (km_draw_push_cmd(dl, cmd)) {
        dl->active_instance_cmd = dl->count - 1u;
    }
}

void km_draw_instances_push(KmDrawList* dl, KmDrawInstance inst) {
    if (!dl || dl->active_instance_cmd >= dl->count)
        return;
    if (inst.dst.w <= 0.0f || inst.dst.h <= 0.0f)
        return;
    if (!km_draw_ensure_instances(dl, 1u))
        return;
    dl->instances[dl->instance_count++] = inst;
    dl->cmds[dl->active_instance_cmd].as.instances.count++;
}

void km_draw_instances_end(KmDrawList* dl) {
    if (!dl || dl->active_instance_cmd == SIZE_MAX)
        return;
    if (dl->active_instance_cmd < dl->count && dl->cmds[dl->active_instance_cmd].kind == KM_CMD_INSTANCES &&
        dl->cmds[dl->active_instance_cmd].as.instances.count == 0u && dl->active_instance_cmd + 1u == dl->count) {
        dl->count--;
    }
    dl->active_instance_cmd = SIZE_MAX;
}

void km_draw_rects_instanced(KmDrawList* dl, const KmRect* rects, const KmColor* colors, size_t count) {
    if (!dl || !rects || count == 0u)
        return;
    km_draw_instances_begin(dl, 0u, false);
    for (size_t i = 0u; i < count; ++i) {
        KmColor col = colors ? colors[i] : (KmColor){255, 255, 255, 255};
        km_draw_instances_push(dl,
                               (KmDrawInstance){
                                   .dst      = rects[i],
                                   .src      = {0.0f, 0.0f, 0.0f, 0.0f},
                                   .color    = col,
                                   .rotation = 0.0f,
                                   .flags    = 0u,
                               });
    }
    km_draw_instances_end(dl);
}

void km_draw_sprites_instanced(KmDrawList* dl, KmTextureId tex, const KmDrawInstance* instances, size_t count) {
    if (!dl || tex == 0u || !instances || count == 0u)
        return;
    km_draw_instances_begin(dl, tex, true);
    for (size_t i = 0u; i < count; ++i) {
        km_draw_instances_push(dl, instances[i]);
    }
    km_draw_instances_end(dl);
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

bool km_draw_list_append(KmDrawList* dst, const KmDrawList* src) {
    if (!dst || !src)
        return false;
    if (src->count == 0u)
        return true;

    bool   has_base_clip = (dst->clip_depth > 0u);
    KmRect base_clip     = has_base_clip ? dst->clip_stack[dst->clip_depth - 1u] : (KmRect){0.0f, 0.0f, 0.0f, 0.0f};

    size_t base_str_off = dst->str_len;
    if (src->str_len > 0u && src->str_buf) {
        size_t need = dst->str_len + src->str_len;
        if (need > dst->str_cap) {
            size_t next = dst->str_cap ? dst->str_cap * 2u : 256u;
            while (next < need)
                next *= 2u;
            char* grown = realloc(dst->str_buf, next);
            if (!grown)
                return false;
            dst->str_buf = grown;
            dst->str_cap = next;
        }
        memcpy(dst->str_buf + base_str_off, src->str_buf, src->str_len);
        dst->str_len += src->str_len;
    }

    size_t base_inst_off = dst->instance_count;
    if (src->instance_count > 0u && src->instances) {
        if (!km_draw_ensure_instances(dst, src->instance_count))
            return false;
        memcpy(dst->instances + base_inst_off, src->instances, src->instance_count * sizeof(KmDrawInstance));
        dst->instance_count += src->instance_count;
    }

    for (size_t i = 0u; i < src->count; ++i) {
        KmDrawCmd cmd = src->cmds[i];
        if (cmd.kind == KM_CMD_CLEAR) {
            if (has_base_clip) {
                if (base_clip.w > 0.0f && base_clip.h > 0.0f) {
                    KmDrawCmd rect_cmd = {
                        .kind    = KM_CMD_RECT,
                        .color   = cmd.color,
                        .as.rect = {.rect = base_clip, .filled = true, .thickness = 0.0f},
                    };
                    if (!km_draw_push_cmd(dst, rect_cmd))
                        return false;
                }
                continue;
            }
        } else if (cmd.kind == KM_CMD_CLIP) {
            if (has_base_clip) {
                if (cmd.as.clip.enabled) {
                    cmd.as.clip.rect = km_rect_intersect(base_clip, cmd.as.clip.rect);
                } else {
                    cmd.as.clip.enabled = true;
                    cmd.as.clip.rect    = base_clip;
                }
            }
        } else if (cmd.kind == KM_CMD_TEXT) {
            cmd.as.text.offset += base_str_off;
        } else if (cmd.kind == KM_CMD_INSTANCES) {
            cmd.as.instances.offset += base_inst_off;
        }
        if (!km_draw_push_cmd(dst, cmd))
            return false;
    }

    if (has_base_clip) {
        KmDrawCmd restore = {.kind = KM_CMD_CLIP, .as.clip = {.rect = base_clip, .enabled = true}};
        if (!km_draw_push_cmd(dst, restore))
            return false;
    }
    return true;
}

const char* km_draw_instanced_vert_shader_scm(void) {
    return "(shader :vertex\n"
           "  (uniforms (0 :mat4 mvp))\n"
           "  (inputs (0 :vec2 unit-pos) (1 :vec4 inst-rect) (2 :vec4 inst-uv) (3 :vec4 inst-color) "
           "(4 :vec4 inst-xform))\n"
           "  (outputs (0 :vec2 v-uv) (1 :vec4 v-color))\n"
           "  (body\n"
           "    (let ((cx (+ (.x inst-rect) (* 0.5 (.z inst-rect))))\n"
           "          (cy (+ (.y inst-rect) (* 0.5 (.w inst-rect))))\n"
           "          (lx (* (- (.x unit-pos) 0.5) (.z inst-rect)))\n"
           "          (ly (* (- (.y unit-pos) 0.5) (.w inst-rect)))\n"
           "          (px (+ cx (- (* lx (.x inst-xform)) (* ly (.y inst-xform)))))\n"
           "          (py (+ cy (+ (* lx (.y inst-xform)) (* ly (.x inst-xform))))))\n"
           "      (set! gl-position (* mvp (vec4 px py 0.0 1.0)))\n"
           "      (set! v-uv (vec2 (mix (.x inst-uv) (.z inst-uv) (.x unit-pos))\n"
           "                       (mix (.y inst-uv) (.w inst-uv) (.y unit-pos))))\n"
           "      (set! v-color inst-color))))";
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
    float  max_cols = 0.0f;
    float  cur_cols = 0.0f;
    int    lines    = 1;
    size_t len      = strlen(text);
    size_t i        = 0u;
    while (i < len) {
        char c = km_utf8_next_ascii(text, len, &i);
        if (c == '\n') {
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
