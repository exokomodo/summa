#ifndef KOMODO_KM_DRAW_H
#define KOMODO_KM_DRAW_H

/*
 * komodo/km_draw.h — Love2D / Raylib-inspired immediate 2D draw command list.
 */

#include <komodo/km_mesh.h>
#include <komodo/km_texture.h>
#include <komodo/km_ttf.h>
#include <komodo/km_types.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    KM_CMD_CLEAR = 0,
    KM_CMD_RECT,
    KM_CMD_LINE,
    KM_CMD_CIRCLE,
    KM_CMD_TRIANGLE,
    KM_CMD_TEXT,
    KM_CMD_SPRITE,
    KM_CMD_CLIP,
    KM_CMD_INSTANCES,
} KmDrawCmdKind;

enum {
    KM_INSTANCE_FLIP_X = 1u << 0,
    KM_INSTANCE_FLIP_Y = 1u << 1,
};

typedef struct {
    KmRect   dst;
    KmRect   src;
    KmColor  color;
    float    rotation;
    uint32_t flags;
} KmDrawInstance;

typedef struct {
    KmDrawCmdKind kind;
    KmColor       color;
    union {
        struct {
            KmRect rect;
            bool   filled;
            float  thickness;
        } rect;
        struct {
            float x0;
            float y0;
            float x1;
            float y1;
            float thickness;
        } line;
        struct {
            float cx;
            float cy;
            float radius;
            bool  filled;
            float thickness;
        } circle;
        struct {
            float x0;
            float y0;
            float x1;
            float y1;
            float x2;
            float y2;
        } triangle;
        struct {
            KmFontId font;
            float    x;
            float    y;
            float    scale;
            float    max_w;
            size_t   offset;
            size_t   len;
        } text;
        struct {
            KmTextureId texture;
            KmRect      src;
            KmRect      dst;
            float       rotation;
            bool        flip_x;
            bool        flip_y;
        } sprite;
        struct {
            KmRect rect;
            bool   enabled;
        } clip;
        struct {
            KmTextureId texture;
            size_t      offset;
            size_t      count;
            bool        use_src_uv;
        } instances;
    } as;
} KmDrawCmd;

enum {
    KM_DRAW_CLIP_STACK_CAP = 32
};

typedef struct KmDrawList {
    KmDrawCmd*      cmds;
    size_t          count;
    size_t          capacity;
    char*           str_buf;
    size_t          str_len;
    size_t          str_cap;
    KmDrawInstance* instances;
    size_t          instance_count;
    size_t          instance_cap;
    size_t          active_instance_cmd;
    KmRect          clip_stack[KM_DRAW_CLIP_STACK_CAP];
    size_t          clip_depth;
    KmScene         scene; /* drawn after the clear and under every 2D command; clips do not apply to it */
} KmDrawList;

void km_draw_init(KmDrawList* dl);
void km_draw_free(KmDrawList* dl);
void km_draw_reset(KmDrawList* dl);

void km_clear(KmDrawList* dl, KmColor color);
void km_draw_rect(KmDrawList* dl, KmRect rect, KmColor color);
void km_draw_rect_lines(KmDrawList* dl, KmRect rect, float thickness, KmColor color);
void km_draw_line(KmDrawList* dl, float x0, float y0, float x1, float y1, float thickness, KmColor color);
void km_draw_circle(KmDrawList* dl, float cx, float cy, float radius, KmColor color);
void km_draw_circle_lines(KmDrawList* dl, float cx, float cy, float radius, float thickness, KmColor color);
void km_draw_triangle(KmDrawList* dl, float x0, float y0, float x1, float y1, float x2, float y2, KmColor color);
void km_draw_text(KmDrawList* dl, const char* text, float x, float y, float scale, KmColor color);
void km_draw_text_n(KmDrawList* dl, const char* text, size_t len, float x, float y, float scale, KmColor color);
void km_draw_text_font(KmDrawList* dl, KmFontId font, const char* text, float x, float y, KmColor color);
void km_draw_text_font_n(KmDrawList* dl, KmFontId font, const char* text, size_t len, float x, float y, KmColor color);
void km_draw_text_font_fit_n(
    KmDrawList* dl, KmFontId font, const char* text, size_t len, float x, float y, float max_w, KmColor color);
void km_draw_texture_rect(KmDrawList* dl, KmTextureId tex, KmRect dst, KmColor tint);
void km_draw_sprite(
    KmDrawList* dl, KmTextureId tex, KmRect src, KmRect dst, float rotation, bool flip_x, bool flip_y, KmColor tint);

void km_draw_rects_instanced(KmDrawList* dl, const KmRect* rects, const KmColor* colors, size_t count);
void km_draw_sprites_instanced(KmDrawList* dl, KmTextureId tex, const KmDrawInstance* instances, size_t count);
void km_draw_instances_begin(KmDrawList* dl, KmTextureId tex, bool use_src_uv);
void km_draw_instances_push(KmDrawList* dl, KmDrawInstance inst);
void km_draw_instances_end(KmDrawList* dl);

void km_draw_push_clip(KmDrawList* dl, KmRect rect);
void km_draw_pop_clip(KmDrawList* dl);
/* Appends the 2D commands only: a frame has one 3D scene, the one in `dst`. */
bool        km_draw_list_append(KmDrawList* dst, const KmDrawList* src);
const char* km_draw_instanced_vert_shader_scm(void);

bool km_scale_scissor_rect(
    KmRect logical_clip, float scale_x, float scale_y, uint32_t swap_w, uint32_t swap_h, KmIntRect* out_scissor);

KmVec2 km_measure_text(const char* text, float scale);

inline static const char* km_draw_cmd_text_ptr(const KmDrawList* dl, const KmDrawCmd* cmd) {
    if (!dl || !cmd || cmd->kind != KM_CMD_TEXT || cmd->as.text.offset > dl->str_len)
        return "";
    return dl->str_buf + cmd->as.text.offset;
}

#endif /* KOMODO_KM_DRAW_H */
