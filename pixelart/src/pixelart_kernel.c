#define SUMMA_PIXELART_IMPLEMENTATION
#include <komodo/km_raster.h>
#include <math.h>
#include <pixelart/pixelart_kernel.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    PA_TOOL_BRUSH  = 0,
    PA_TOOL_ERASER = 1,
    PA_TOOL_LINE   = 2,
    PA_TOOL_RECT   = 3,
    PA_TOOL_BUCKET = 4,
    PA_TOOL_SPRAY  = 5,
    PA_TOOL_SHADE  = 6,
    PA_TOOL_DITHER = 7,
    PA_TOOL_WAND   = 8,
} PaToolKind;

struct PixelartKernelState {
    SummaPixelSprite sprite;
    PaToolKind       tool;
    int              brush_radius;
    bool             pixel_perfect;
    bool             onion_skin;
    bool             tile_preview;
    bool             playing;
    float            anim_timer_ms;
    uint32_t         preview_frame;
    int32_t          preview_dir;
    bool             was_drawing;
    int              last_px;
    int              last_py;
    int              drag_start_px;
    int              drag_start_py;

    KmTextureId canvas_tex;
    KmTextureId preview_tex;
    KmTextureId tile_tex;
    uint32_t    staged_w;
    uint32_t    staged_h;

    uint8_t* scratch_rgba;
    size_t   scratch_cap;
    uint8_t* tile_rgba;
    size_t   tile_cap;

    bool     dirty_publish;
    uint64_t asset_version;
    char     file_path[512];
};

static bool pa_ensure_scratch(PixelartKernelState* st) {
    size_t need = (size_t)st->sprite.width * (size_t)st->sprite.height * 4u;
    if (need > st->scratch_cap) {
        uint8_t* p = realloc(st->scratch_rgba, need);
        if (!p)
            return false;
        st->scratch_rgba = p;
        st->scratch_cap  = need;
    }
    size_t tneed = need * 9u;
    if (tneed > st->tile_cap) {
        uint8_t* p = realloc(st->tile_rgba, tneed);
        if (!p)
            return false;
        st->tile_rgba = p;
        st->tile_cap  = tneed;
    }
    return true;
}

static void pa_seed_demo_sprite(SummaPixelSprite* sp) {
    /* Paint a crisp gem/slime starter icon so first launch looks expressive */
    summa_pixelart_draw_ellipse(sp, 16, 17, 9, 8, true, sp->palette[12], 12u);
    summa_pixelart_draw_ellipse(sp, 16, 17, 9, 8, false, sp->palette[2], 2u);
    summa_pixelart_put_pixel(sp, 13, 15, sp->palette[1], 1u, false);
    summa_pixelart_put_pixel(sp, 19, 15, sp->palette[1], 1u, false);
    summa_pixelart_put_pixel(sp, 12, 13, sp->palette[8], 8u, false);
    summa_pixelart_add_frame(sp, 160u, 0);
    sp->active_frame = 1u;
    summa_pixelart_draw_ellipse(sp, 16, 18, 10, 7, true, sp->palette[12], 12u);
    summa_pixelart_draw_ellipse(sp, 16, 18, 10, 7, false, sp->palette[2], 2u);
    summa_pixelart_put_pixel(sp, 13, 16, sp->palette[1], 1u, false);
    summa_pixelart_put_pixel(sp, 19, 16, sp->palette[1], 1u, false);
    sp->active_frame = 0u;
    summa_pixelart_add_tag(sp, "idle", 0u, 1u, SUMMA_PIXEL_CLIP_PINGPONG);
}

static void* pa_create(KmEngine* host, KmJobSystem* jobs) {
    (void)host;
    (void)jobs;
    PixelartKernelState* st = calloc(1u, sizeof(*st));
    if (!st)
        return nullptr;
    if (!summa_pixelart_init(&st->sprite, 32u, 32u, false)) {
        free(st);
        return nullptr;
    }
    st->tool                    = PA_TOOL_BRUSH;
    st->brush_radius            = 1;
    st->pixel_perfect           = true;
    st->playing                 = true;
    st->preview_dir             = 1;
    st->sprite.active_color_idx = 11u;
    st->sprite.active_color     = st->sprite.palette[11];
    snprintf(st->file_path, sizeof(st->file_path), "untitled.sprite.dron");
    pa_seed_demo_sprite(&st->sprite);
    pa_ensure_scratch(st);
    st->dirty_publish = true;
    return st;
}

static void pa_destroy(void* ptr) {
    PixelartKernelState* st = ptr;
    if (!st)
        return;
    summa_pixelart_free(&st->sprite);
    free(st->scratch_rgba);
    free(st->tile_rgba);
    free(st);
}

SummaPixelSprite* pixelart_kernel_sprite(PixelartKernelState* st) {
    return st ? &st->sprite : nullptr;
}

bool pixelart_kernel_export_atlas_files(const PixelartKernelState* st,
                                        const char*                png_path,
                                        const char*                meta_path,
                                        bool                       json_meta) {
    if (!st)
        return false;
    SummaPixelAtlas atlas = {0};
    if (!summa_pixelart_build_atlas(&st->sprite, true, 1u, &atlas))
        return false;
    bool ok = true;
    if (png_path && *png_path) {
        uint8_t* png_bytes = nullptr;
        size_t   png_len   = 0u;
        if (!km_png_encode(atlas.width, atlas.height, atlas.rgba, &png_bytes, &png_len)) {
            ok = false;
        } else {
            FILE* f = fopen(png_path, "wb");
            if (!f)
                ok = false;
            else {
                ok = fwrite(png_bytes, 1u, png_len, f) == png_len;
                fclose(f);
            }
            free(png_bytes);
        }
    }
    if (ok && meta_path && *meta_path) {
        char*  mtxt = nullptr;
        size_t mlen = 0u;
        bool   mok  = json_meta ? summa_pixelart_atlas_to_json_text(&atlas, &st->sprite, true, &mtxt, &mlen)
                                : summa_pixelart_atlas_to_dron_text(&atlas, &st->sprite, true, &mtxt, &mlen);
        if (!mok) {
            ok = false;
        } else {
            FILE* f = fopen(meta_path, "wb");
            if (!f)
                ok = false;
            else {
                ok = fwrite(mtxt, 1u, mlen, f) == mlen;
                fclose(f);
            }
            summa_pixelart_free_ptr(mtxt);
        }
    }
    summa_pixelart_atlas_free(&atlas);
    return ok;
}

static bool pa_serialize(const void* ptr, char** out_text, size_t* out_len) {
    const PixelartKernelState* st = ptr;
    return st && summa_pixelart_to_dron_text(&st->sprite, true, out_text, out_len);
}

static bool pa_deserialize(void* ptr, const char* text, char* err_buf, size_t err_cap) {
    PixelartKernelState* st  = ptr;
    SummaPixelSprite     tmp = {0};
    if (!st || !summa_pixelart_from_dron_text(text, &tmp, err_buf, err_cap))
        return false;
    summa_pixelart_free(&st->sprite);
    st->sprite        = tmp;
    st->preview_frame = 0u;
    st->dirty_publish = true;
    return true;
}

static bool pa_open_file(void* ptr, const char* path, char* err_buf, size_t err_cap) {
    PixelartKernelState* st = ptr;
    if (!st || !path)
        return false;
    FILE* f = fopen(path, "rb");
    if (!f) {
        snprintf(err_buf, err_cap, "cannot open %.200s", path);
        return false;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 32L * 1024L * 1024L) {
        fclose(f);
        snprintf(err_buf, err_cap, "invalid file size");
        return false;
    }
    char* buf = malloc((size_t)sz + 1u);
    if (!buf) {
        fclose(f);
        return false;
    }
    size_t n = fread(buf, 1u, (size_t)sz, f);
    fclose(f);
    buf[n]  = '\0';
    bool ok = pa_deserialize(st, buf, err_buf, err_cap);
    free(buf);
    if (ok)
        snprintf(st->file_path, sizeof(st->file_path), "%.511s", path);
    return ok;
}

static bool pa_save_file(void* ptr, const char* path, char* err_buf, size_t err_cap) {
    PixelartKernelState* st     = ptr;
    const char*          target = (path && *path) ? path : st->file_path;
    char*                txt    = nullptr;
    size_t               len    = 0u;
    if (!pa_serialize(st, &txt, &len)) {
        snprintf(err_buf, err_cap, "serialize failed");
        return false;
    }
    FILE* f = fopen(target, "wb");
    if (!f) {
        summa_pixelart_free_ptr(txt);
        snprintf(err_buf, err_cap, "cannot write %.200s", target);
        return false;
    }
    fwrite(txt, 1u, len, f);
    fclose(f);
    summa_pixelart_free_ptr(txt);
    snprintf(st->file_path, sizeof(st->file_path), "%.511s", target);
    return true;
}

static void pa_tick_and_draw(void* ptr, KmPaneSurface* surf, float dt, const KmCancelToken* cancel) {
    (void)cancel;
    PixelartKernelState* st = ptr;
    if (!st || !surf)
        return;

    if (st->playing && st->sprite.frame_count > 1u) {
        st->anim_timer_ms += dt * 1000.0f;
        uint32_t dur = st->sprite.frames[st->preview_frame % st->sprite.frame_count].duration_ms;
        if (dur < 20u)
            dur = 100u;
        if (st->anim_timer_ms >= (float)dur) {
            st->anim_timer_ms = 0.0f;
            int32_t tag_i     = st->sprite.tag_count > 0u ? 0 : -1;
            st->preview_frame = summa_pixelart_step_frame(&st->sprite, tag_i, st->preview_frame, &st->preview_dir);
        }
    } else if (st->preview_frame >= st->sprite.frame_count) {
        st->preview_frame = st->sprite.active_frame;
    }

    KmRect vp = surf->viewport;
    km_draw_rect(&surf->dl, vp, km_color_rgb(20, 22, 28));

    float left_w  = 210.0f;
    float right_w = 210.0f;
    if (vp.w < 700.0f) {
        left_w  = vp.w * 0.28f;
        right_w = vp.w * 0.28f;
    }
    float  timeline_h = 96.0f;
    KmRect left_r     = {vp.x + 6.0f, vp.y + 6.0f, left_w - 8.0f, vp.h - timeline_h - 14.0f};
    KmRect mid_r      = {vp.x + left_w + 2.0f, vp.y + 6.0f, vp.w - left_w - right_w - 4.0f, vp.h - timeline_h - 14.0f};
    KmRect right_r    = {vp.x + vp.w - right_w + 2.0f, vp.y + 6.0f, right_w - 8.0f, vp.h - timeline_h - 14.0f};
    KmRect time_r     = {vp.x + 6.0f, vp.y + vp.h - timeline_h - 4.0f, vp.w - 12.0f, timeline_h};

    /* Left dock: Tools + Palette swatches */
    km_ui_begin_panel(&surf->ui, "Tools & Palette", left_r);
    static const char* const TOOL_NAMES[9] = {
        "Brush", "Erase", "Line", "Rect", "Fill", "Spray", "Shade", "Dith", "Wand"};
    km_ui_row(&surf->ui, 22.0f, 3);
    for (int i = 0; i < 9; ++i) {
        char lbl[24];
        snprintf(lbl, sizeof(lbl), "%s%s", (int)st->tool == i ? "*" : "", TOOL_NAMES[i]);
        if (km_ui_button(&surf->ui, TOOL_NAMES[i], lbl))
            st->tool = (PaToolKind)i;
    }
    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "sym_tog", "Sym H/V"))
        st->sprite.symmetry = (SummaPixelSymmetry)(((int)st->sprite.symmetry + 1) % 4);
    if (km_ui_button(&surf->ui, "tile_tog", st->tile_preview ? "Tile: ON" : "Tile: OFF")) {
        st->tile_preview     = !st->tile_preview;
        st->sprite.tile_mode = st->tile_preview ? SUMMA_PIXEL_TILE_XY : SUMMA_PIXEL_TILE_NONE;
    }
    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "onion_tog", st->onion_skin ? "Onion:ON" : "Onion:OFF"))
        st->onion_skin = !st->onion_skin;
    if (km_ui_button(&surf->ui, "undo_btn", "Undo"))
        summa_pixelart_undo(&st->sprite);
    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "pal_pico", "PICO-8"))
        summa_pixelart_palette_load_preset(&st->sprite, "pico8");
    if (km_ui_button(&surf->ui, "pal_sw16", "Sweet16"))
        summa_pixelart_palette_load_preset(&st->sprite, "sweetie16");
    km_ui_row(&surf->ui, 22.0f, 4);
    uint32_t sw_cnt = st->sprite.palette_count > 16u ? 16u : st->sprite.palette_count;
    for (uint32_t i = 0; i < sw_cnt; ++i) {
        char id[16], tx[8];
        snprintf(id, sizeof(id), "sw%u", i);
        snprintf(tx, sizeof(tx), "%s%u", st->sprite.active_color_idx == i ? ">" : "", i);
        if (km_ui_button(&surf->ui, id, tx)) {
            st->sprite.active_color_idx = (uint8_t)i;
            st->sprite.active_color     = st->sprite.palette[i];
        }
    }
    km_ui_end_panel(&surf->ui);

    /* Center canvas + mouse interaction */
    km_draw_rect(&surf->dl, mid_r, km_color_rgb(28, 31, 40));
    km_draw_rect_lines(&surf->dl, mid_r, 1.0f, km_color_rgb(64, 72, 92));
    float side = mid_r.w < mid_r.h ? mid_r.w : mid_r.h;
    side       = side - 24.0f;
    if (side < 32.0f)
        side = 32.0f;
    float cw = side;
    float ch = side * ((float)st->sprite.height / (float)(st->sprite.width ? st->sprite.width : 1u));
    if (ch > mid_r.h - 20.0f && ch > 0.0f) {
        float sc = (mid_r.h - 20.0f) / ch;
        cw *= sc;
        ch *= sc;
    }
    KmRect canvas_r = {mid_r.x + (mid_r.w - cw) * 0.5f, mid_r.y + (mid_r.h - ch) * 0.5f, cw, ch};
    /* Subtle checkerboard behind canvas */
    for (int gy = 0; gy < 8; ++gy) {
        for (int gx = 0; gx < 8; ++gx) {
            KmColor chk = ((gx + gy) & 1) ? km_color_rgb(42, 46, 56) : km_color_rgb(54, 58, 70);
            km_draw_rect(&surf->dl,
                         (KmRect){canvas_r.x + (gx * canvas_r.w) / 8.0f,
                                  canvas_r.y + (gy * canvas_r.h) / 8.0f,
                                  canvas_r.w / 8.0f + 0.5f,
                                  canvas_r.h / 8.0f + 0.5f},
                         chk);
        }
    }

    if (st->staged_w != st->sprite.width || st->staged_h != st->sprite.height) {
        if (st->canvas_tex != 0u)
            km_pane_surface_stage_texture_destroy(surf, st->canvas_tex);
        if (st->preview_tex != 0u)
            km_pane_surface_stage_texture_destroy(surf, st->preview_tex);
        if (st->tile_tex != 0u)
            km_pane_surface_stage_texture_destroy(surf, st->tile_tex);
        st->canvas_tex = st->preview_tex = st->tile_tex = 0u;
        st->staged_w                                    = st->sprite.width;
        st->staged_h                                    = st->sprite.height;
    }

    /* Interactive drawing on canvas */
    float mx    = (float)surf->input.mouse_x;
    float my    = (float)surf->input.mouse_y;
    bool inside = mx >= canvas_r.x && mx < canvas_r.x + canvas_r.w && my >= canvas_r.y && my < canvas_r.y + canvas_r.h;
    if (inside && surf->input.mouse_down[0]) {
        int px = (int)(((mx - canvas_r.x) / canvas_r.w) * (float)st->sprite.width);
        int py = (int)(((my - canvas_r.y) / canvas_r.h) * (float)st->sprite.height);
        if (!st->was_drawing) {
            st->drag_start_px = px;
            st->drag_start_py = py;
            if (st->tool == PA_TOOL_BUCKET) {
                summa_pixelart_flood_fill(
                    &st->sprite, px, py, st->sprite.active_color, st->sprite.active_color_idx, true);
                st->dirty_publish = true;
            } else if (st->tool == PA_TOOL_WAND) {
                summa_pixelart_select_magic_wand(&st->sprite, px, py, 10);
            }
        }
        if (st->tool == PA_TOOL_BRUSH || st->tool == PA_TOOL_ERASER) {
            int xs[2] = {st->was_drawing ? st->last_px : px, px};
            int ys[2] = {st->was_drawing ? st->last_py : py, py};
            summa_pixelart_draw_brush_stroke(
                &st->sprite, xs, ys, 2u, st->brush_radius, st->pixel_perfect, st->tool == PA_TOOL_ERASER);
            st->dirty_publish = true;
        } else if (st->tool == PA_TOOL_SPRAY) {
            summa_pixelart_spray(&st->sprite,
                                 px,
                                 py,
                                 3,
                                 6u,
                                 (uint64_t)(px * 31 + py + 7),
                                 st->sprite.active_color,
                                 st->sprite.active_color_idx);
            st->dirty_publish = true;
        } else if (st->tool == PA_TOOL_SHADE) {
            summa_pixelart_shade_pixel(&st->sprite, px, py, 18);
            st->dirty_publish = true;
        }
        st->last_px     = px;
        st->last_py     = py;
        st->was_drawing = true;
    } else {
        if (st->was_drawing) {
            if (st->tool == PA_TOOL_LINE) {
                summa_pixelart_draw_line(&st->sprite,
                                         st->drag_start_px,
                                         st->drag_start_py,
                                         st->last_px,
                                         st->last_py,
                                         st->sprite.active_color,
                                         st->sprite.active_color_idx);
                st->dirty_publish = true;
            } else if (st->tool == PA_TOOL_RECT) {
                int x0 = st->drag_start_px < st->last_px ? st->drag_start_px : st->last_px;
                int y0 = st->drag_start_py < st->last_py ? st->drag_start_py : st->last_py;
                int rw = abs(st->last_px - st->drag_start_px) + 1;
                int rh = abs(st->last_py - st->drag_start_py) + 1;
                summa_pixelart_draw_rect(
                    &st->sprite, x0, y0, rw, rh, false, st->sprite.active_color, st->sprite.active_color_idx);
                st->dirty_publish = true;
            }
        }
        st->was_drawing = false;
    }

    if (pa_ensure_scratch(st)) {
        if (st->onion_skin)
            summa_pixelart_composite_with_onion(&st->sprite, st->sprite.active_frame, 1u, 1u, st->scratch_rgba);
        else
            summa_pixelart_composite_frame(&st->sprite, st->sprite.active_frame, st->scratch_rgba);
        KmTextureId ctex = km_pane_surface_stage_texture_rgba8(
            surf, &st->canvas_tex, st->sprite.width, st->sprite.height, KM_FILTER_NEAREST, st->scratch_rgba);
        km_draw_texture_rect(&surf->dl, ctex, canvas_r, km_color_rgb(255, 255, 255));

        summa_pixelart_composite_frame(&st->sprite, st->preview_frame % st->sprite.frame_count, st->scratch_rgba);
        KmTextureId ptex = km_pane_surface_stage_texture_rgba8(
            surf, &st->preview_tex, st->sprite.width, st->sprite.height, KM_FILTER_NEAREST, st->scratch_rgba);

        /* Right dock: Live Animated Preview + Layers */
        km_ui_begin_panel(&surf->ui, "Preview & Layers", right_r);
        km_ui_row(&surf->ui, 22.0f, 2);
        if (km_ui_button(&surf->ui, "anim_play", st->playing ? "Pause" : "Play"))
            st->playing = !st->playing;
        if (km_ui_button(&surf->ui, "add_lay", "+Layer")) {
            summa_pixelart_add_layer(&st->sprite, nullptr, SUMMA_PIXEL_BLEND_NORMAL, 1.0f);
            st->dirty_publish = true;
        }
        km_ui_row(&surf->ui, 22.0f, 2);
        if (km_ui_button(&surf->ui, "add_frm", "+Frame")) {
            summa_pixelart_add_frame(&st->sprite, 120u, (int32_t)st->sprite.active_frame);
            st->dirty_publish = true;
        }
        if (km_ui_button(&surf->ui, "rot_90", "Rot90")) {
            summa_pixelart_transform(&st->sprite, 0, 0, 1, false, false);
            st->dirty_publish = true;
        }
        km_ui_end_panel(&surf->ui);

        float pv_size = right_r.w - 32.0f;
        if (pv_size > 110.0f)
            pv_size = 110.0f;
        if (pv_size > 24.0f) {
            KmRect pv_r = {right_r.x + (right_r.w - pv_size) * 0.5f, right_r.y + 92.0f, pv_size, pv_size};
            km_draw_rect(&surf->dl, pv_r, km_color_rgb(18, 20, 26));
            km_draw_texture_rect(&surf->dl, ptex, pv_r, km_color_rgb(255, 255, 255));
            km_draw_rect_lines(&surf->dl, pv_r, 1.0f, km_color_rgb(90, 200, 140));
            if (st->tile_preview &&
                summa_pixelart_composite_3x3(&st->sprite, st->sprite.active_frame, st->tile_rgba)) {
                KmTextureId ttex = km_pane_surface_stage_texture_rgba8(surf,
                                                                       &st->tile_tex,
                                                                       st->sprite.width * 3u,
                                                                       st->sprite.height * 3u,
                                                                       KM_FILTER_NEAREST,
                                                                       st->tile_rgba);
                KmRect      tr   = {pv_r.x, pv_r.y + pv_size + 8.0f, pv_size, pv_size};
                km_draw_texture_rect(&surf->dl, ttex, tr, km_color_rgb(255, 255, 255));
            }
        }
    }

    /* Timeline strip */
    km_draw_rect(&surf->dl, time_r, km_color_rgb(16, 18, 24));
    km_draw_rect_lines(&surf->dl, time_r, 1.0f, km_color_rgb(56, 66, 86));
    uint32_t max_show = st->sprite.frame_count > 12u ? 12u : (uint32_t)st->sprite.frame_count;
    float    fw       = 44.0f;
    for (uint32_t f = 0; f < max_show; ++f) {
        KmRect cell = {time_r.x + 8.0f + (float)f * (fw + 6.0f), time_r.y + 12.0f, fw, time_r.h - 24.0f};
        bool   act  = f == st->sprite.active_frame;
        km_draw_rect(&surf->dl, cell, act ? km_color_rgb(64, 108, 170) : km_color_rgb(32, 36, 46));
        km_draw_rect_lines(&surf->dl, cell, 1.0f, act ? km_color_rgb(130, 210, 255) : km_color_rgb(68, 76, 94));
        if (surf->input.mouse_pressed[0] && surf->input.mouse_x >= cell.x && surf->input.mouse_x < cell.x + cell.w &&
            surf->input.mouse_y >= cell.y && surf->input.mouse_y < cell.y + cell.h) {
            st->sprite.active_frame = f;
        }
    }

    if (st->dirty_publish) {
        st->dirty_publish = false;
        st->asset_version++;
        char*  dron = nullptr;
        size_t dlen = 0u;
        if (summa_pixelart_to_dron_text(&st->sprite, false, &dron, &dlen)) {
            km_pane_surface_stage_asset_publish(
                surf, "sprite", st->file_path, st->asset_version, dron, dlen + 1u, summa_pixelart_free_ptr);
        }
    }

    snprintf(surf->status_line,
             sizeof(surf->status_line),
             "pixelart %ux%u | L%u F%u/%zu | %.120s",
             st->sprite.width,
             st->sprite.height,
             st->sprite.active_layer + 1u,
             st->sprite.active_frame + 1u,
             st->sprite.frame_count,
             st->file_path);
}

/* ── Scheme Library: (summa pixelart kernel) ─────────────────────────────── */

static bool pa_scm_set_pixel(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    PixelartKernelState* st = ud;
    if (!st || argc < 3u || argv[0].kind != KM_HOST_INT || argv[1].kind != KM_HOST_INT ||
        argv[2].kind != KM_HOST_INT) {
        snprintf(err, cap, "pixelart-set-pixel! expects (x y color-idx)");
        return false;
    }
    uint8_t         idx = (uint8_t)(argv[2].as.integer & 0xFF);
    SummaPixelColor c   = idx < st->sprite.palette_count ? st->sprite.palette[idx] : st->sprite.active_color;
    bool ok = summa_pixelart_put_pixel(&st->sprite, (int)argv[0].as.integer, (int)argv[1].as.integer, c, idx, true);
    if (ok)
        st->dirty_publish = true;
    *out = km_host_bool(ok);
    return true;
}

static bool pa_scm_add_frame(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)err;
    (void)cap;
    PixelartKernelState* st = ud;
    if (!st) {
        *out = km_host_int(-1);
        return true;
    }
    uint32_t dur =
        (argc > 0u && argv[0].kind == KM_HOST_INT && argv[0].as.integer > 0) ? (uint32_t)argv[0].as.integer : 120u;
    int32_t r = summa_pixelart_add_frame(&st->sprite, dur, (int32_t)st->sprite.active_frame);
    if (r >= 0)
        st->dirty_publish = true;
    *out = km_host_int(r);
    return true;
}

static bool
pa_scm_export_atlas(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    PixelartKernelState* st = ud;
    if (!st || argc < 2u || argv[0].kind != KM_HOST_STRING || argv[1].kind != KM_HOST_STRING) {
        snprintf(err, cap, "pixelart-export-atlas! expects (png-path json-path)");
        return false;
    }
    *out = km_host_bool(pixelart_kernel_export_atlas_files(st, argv[0].as.string, argv[1].as.string, true));
    return true;
}

bool pixelart_kernel_register_scheme(KmCartridge* cart, void* state_or_null, char* err_buf, size_t err_cap) {
    (void)err_buf;
    (void)err_cap;
    static const char* const LIB[3]    = {"summa", "pixelart", "kernel"};
    const KmHostNativeEntry  entries[] = {
        {"pixelart-set-pixel!", pa_scm_set_pixel, state_or_null},
        {"pixelart-add-frame!", pa_scm_add_frame, state_or_null},
        {"pixelart-export-atlas!", pa_scm_export_atlas, state_or_null},
    };
    return km_cartridge_register_library(cart, LIB, 3u, entries, sizeof(entries) / sizeof(entries[0]));
}

/* ── MCP Tools: pixelart namespace ───────────────────────────────────────── */

static bool pa_mcp_info(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    PixelartKernelState* st = ud;
    *is_err                 = false;
    snprintf(out,
             cap,
             "width=%u height=%u layers=%zu frames=%zu tags=%zu palette=%u path=%s",
             st->sprite.width,
             st->sprite.height,
             st->sprite.layer_count,
             st->sprite.frame_count,
             st->sprite.tag_count,
             st->sprite.palette_count,
             st->file_path);
    return true;
}

static bool pa_mcp_draw_pixel(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    PixelartKernelState* st = ud;
    int64_t              x = 0, y = 0, idx = st->sprite.active_color_idx;
    if (!km_mcp_arg_i64(args, "x", &x) || !km_mcp_arg_i64(args, "y", &y)) {
        *is_err = true;
        snprintf(out, cap, "requires integer x and y");
        return true;
    }
    km_mcp_arg_i64(args, "color_idx", &idx);
    uint8_t         ci = (uint8_t)(idx & 0xFF);
    SummaPixelColor c  = ci < st->sprite.palette_count ? st->sprite.palette[ci] : st->sprite.active_color;
    summa_pixelart_put_pixel(&st->sprite, (int)x, (int)y, c, ci, true);
    st->dirty_publish = true;
    *is_err           = false;
    snprintf(out, cap, "pixel(%lld,%lld)=idx(%u)", (long long)x, (long long)y, ci);
    return true;
}

static bool pa_mcp_draw_line(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    PixelartKernelState* st = ud;
    int64_t              x0 = 0, y0 = 0, x1 = 0, y1 = 0, idx = st->sprite.active_color_idx;
    if (!km_mcp_arg_i64(args, "x0", &x0) || !km_mcp_arg_i64(args, "y0", &y0) || !km_mcp_arg_i64(args, "x1", &x1) ||
        !km_mcp_arg_i64(args, "y1", &y1)) {
        *is_err = true;
        snprintf(out, cap, "requires x0,y0,x1,y1");
        return true;
    }
    km_mcp_arg_i64(args, "color_idx", &idx);
    uint8_t         ci = (uint8_t)(idx & 0xFF);
    SummaPixelColor c  = ci < st->sprite.palette_count ? st->sprite.palette[ci] : st->sprite.active_color;
    summa_pixelart_draw_line(&st->sprite, (int)x0, (int)y0, (int)x1, (int)y1, c, ci);
    st->dirty_publish = true;
    *is_err           = false;
    snprintf(out, cap, "line(%lld,%lld->%lld,%lld)", (long long)x0, (long long)y0, (long long)x1, (long long)y1);
    return true;
}

static bool pa_mcp_draw_rect(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    PixelartKernelState* st = ud;
    int64_t              x = 0, y = 0, w = 1, h = 1, idx = st->sprite.active_color_idx;
    bool                 filled = true;
    if (!km_mcp_arg_i64(args, "x", &x) || !km_mcp_arg_i64(args, "y", &y) || !km_mcp_arg_i64(args, "w", &w) ||
        !km_mcp_arg_i64(args, "h", &h)) {
        *is_err = true;
        snprintf(out, cap, "requires x,y,w,h");
        return true;
    }
    km_mcp_arg_i64(args, "color_idx", &idx);
    km_mcp_arg_bool(args, "filled", &filled);
    uint8_t         ci = (uint8_t)(idx & 0xFF);
    SummaPixelColor c  = ci < st->sprite.palette_count ? st->sprite.palette[ci] : st->sprite.active_color;
    summa_pixelart_draw_rect(&st->sprite, (int)x, (int)y, (int)w, (int)h, filled, c, ci);
    st->dirty_publish = true;
    *is_err           = false;
    snprintf(out, cap, "rect(%lld,%lld,%lldx%lld)", (long long)x, (long long)y, (long long)w, (long long)h);
    return true;
}

static bool pa_mcp_flood_fill(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    PixelartKernelState* st = ud;
    int64_t              x = 0, y = 0, idx = st->sprite.active_color_idx;
    bool                 contig = true;
    if (!km_mcp_arg_i64(args, "x", &x) || !km_mcp_arg_i64(args, "y", &y)) {
        *is_err = true;
        snprintf(out, cap, "requires x,y");
        return true;
    }
    km_mcp_arg_i64(args, "color_idx", &idx);
    km_mcp_arg_bool(args, "contiguous", &contig);
    uint8_t         ci = (uint8_t)(idx & 0xFF);
    SummaPixelColor c  = ci < st->sprite.palette_count ? st->sprite.palette[ci] : st->sprite.active_color;
    bool            ok = summa_pixelart_flood_fill(&st->sprite, (int)x, (int)y, c, ci, contig);
    if (ok)
        st->dirty_publish = true;
    *is_err = !ok;
    snprintf(out, cap, ok ? "filled at (%lld,%lld)" : "fill out of bounds", (long long)x, (long long)y);
    return true;
}

static bool pa_mcp_set_palette(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    PixelartKernelState* st     = ud;
    const char*          preset = km_mcp_arg_str(args, "preset");
    if (preset && *preset) {
        summa_pixelart_palette_load_preset(&st->sprite, preset);
        *is_err = false;
        snprintf(out, cap, "loaded preset %.64s count=%u", preset, st->sprite.palette_count);
        return true;
    }
    int64_t idx = 0, r = 255, g = 255, b = 255, a = 255;
    km_mcp_arg_i64(args, "index", &idx);
    km_mcp_arg_i64(args, "r", &r);
    km_mcp_arg_i64(args, "g", &g);
    km_mcp_arg_i64(args, "b", &b);
    km_mcp_arg_i64(args, "a", &a);
    if (idx < 0 || idx >= 256) {
        *is_err = true;
        snprintf(out, cap, "index out of range");
        return true;
    }
    st->sprite.palette[idx] = (SummaPixelColor){(uint8_t)r, (uint8_t)g, (uint8_t)b, (uint8_t)a};
    if ((uint32_t)idx >= st->sprite.palette_count)
        st->sprite.palette_count = (uint32_t)idx + 1u;
    *is_err = false;
    snprintf(out,
             cap,
             "palette[%lld]=(%lld,%lld,%lld,%lld)",
             (long long)idx,
             (long long)r,
             (long long)g,
             (long long)b,
             (long long)a);
    return true;
}

static bool pa_mcp_add_frame(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    PixelartKernelState* st  = ud;
    int64_t              dur = 120, clone = (int64_t)st->sprite.active_frame;
    km_mcp_arg_i64(args, "duration_ms", &dur);
    km_mcp_arg_i64(args, "clone_from", &clone);
    int32_t f         = summa_pixelart_add_frame(&st->sprite, (uint32_t)(dur > 0 ? dur : 120), (int32_t)clone);
    st->dirty_publish = true;
    *is_err           = f < 0;
    snprintf(out, cap, "frame=%d total=%zu", f, st->sprite.frame_count);
    return true;
}

static bool pa_mcp_export_atlas(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    PixelartKernelState* st   = ud;
    const char*          png  = km_mcp_arg_str(args, "png_path");
    const char*          meta = km_mcp_arg_str(args, "meta_path");
    bool                 json = true;
    km_mcp_arg_bool(args, "json", &json);
    if (!png && !meta) {
        *is_err = true;
        snprintf(out, cap, "requires png_path or meta_path");
        return true;
    }
    bool ok = pixelart_kernel_export_atlas_files(st, png, meta, json);
    *is_err = !ok;
    snprintf(out, cap, ok ? "exported atlas frames=%zu" : "export failed", st->sprite.frame_count);
    return true;
}

static bool pa_mcp_save_dron(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    PixelartKernelState* st       = ud;
    const char*          path     = km_mcp_arg_str(args, "path");
    char                 err[128] = {0};
    bool                 ok       = pa_save_file(st, path, err, sizeof(err));
    *is_err                       = !ok;
    snprintf(out, cap, ok ? "saved %.255s" : "%s", ok ? st->file_path : err);
    return true;
}

static bool pa_mcp_load_dron(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    PixelartKernelState* st       = ud;
    const char*          path     = km_mcp_arg_str(args, "path");
    char                 err[128] = {0};
    bool                 ok       = pa_open_file(st, path, err, sizeof(err));
    *is_err                       = !ok;
    snprintf(out, cap, ok ? "loaded %.255s" : "%s", ok ? st->file_path : err);
    return true;
}

void pixelart_kernel_register_mcp(KmMcpServer* srv, void* state, const char* prefix) {
    if (!srv || !state)
        return;
    const char* pfx = (prefix && *prefix) ? prefix : "pixelart";
    struct {
        const char* sub;
        const char* desc;
        const char* schema;
        KmMcpToolFn fn;
    } const TOOLS[] = {
        {"info", "Get sprite canvas dimensions, layers, frames, and tags.", "{\"type\":\"object\"}", pa_mcp_info},
        {"draw_pixel",
         "Set a pixel on the active cel.",
         "{\"type\":\"object\",\"properties\":{\"x\":{\"type\":\"integer\"},\"y\":{\"type\":\"integer\"},\"color_"
         "idx\":{\"type\":\"integer\"}}}",
         pa_mcp_draw_pixel},
        {"draw_line",
         "Draw a Bresenham line.",
         "{\"type\":\"object\",\"properties\":{\"x0\":{\"type\":\"integer\"},\"y0\":{\"type\":\"integer\"},\"x1\":{"
         "\"type\":\"integer\"},\"y1\":{\"type\":\"integer\"},\"color_idx\":{\"type\":\"integer\"}}}",
         pa_mcp_draw_line},
        {"draw_rect",
         "Draw a rectangle.",
         "{\"type\":\"object\",\"properties\":{\"x\":{\"type\":\"integer\"},\"y\":{\"type\":\"integer\"},\"w\":{"
         "\"type\":\"integer\"},\"h\":{\"type\":\"integer\"},\"filled\":{\"type\":\"boolean\"},\"color_idx\":{"
         "\"type\":\"integer\"}}}",
         pa_mcp_draw_rect},
        {"flood_fill",
         "Flood fill from (x, y).",
         "{\"type\":\"object\",\"properties\":{\"x\":{\"type\":\"integer\"},\"y\":{\"type\":\"integer\"},\"color_"
         "idx\":{\"type\":\"integer\"}}}",
         pa_mcp_flood_fill},
        {"set_palette",
         "Load a palette preset or set an RGBA swatch entry.",
         "{\"type\":\"object\",\"properties\":{\"preset\":{\"type\":\"string\"},\"index\":{\"type\":\"integer\"},"
         "\"r\":{\"type\":\"integer\"},\"g\":{\"type\":\"integer\"},\"b\":{\"type\":\"integer\"},\"a\":{\"type\":"
         "\"integer\"}}}",
         pa_mcp_set_palette},
        {"add_frame",
         "Append an animation frame.",
         "{\"type\":\"object\",\"properties\":{\"duration_ms\":{\"type\":\"integer\"},\"clone_from\":{\"type\":"
         "\"integer\"}}}",
         pa_mcp_add_frame},
        {"export_atlas",
         "Export sprite sheet .png and .json/.dron metadata.",
         "{\"type\":\"object\",\"properties\":{\"png_path\":{\"type\":\"string\"},\"meta_path\":{\"type\":\"string\"},"
         "\"json\":{\"type\":\"boolean\"}}}",
         pa_mcp_export_atlas},
        {"save_dron",
         "Save sprite as .sprite.dron.",
         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}",
         pa_mcp_save_dron},
        {"load_dron",
         "Load sprite from .sprite.dron.",
         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}",
         pa_mcp_load_dron},
    };
    for (size_t i = 0; i < sizeof(TOOLS) / sizeof(TOOLS[0]); ++i) {
        char name[64];
        snprintf(name, sizeof(name), "%.20s/%.40s", pfx, TOOLS[i].sub);
        km_mcp_register_tool(srv, name, TOOLS[i].desc, TOOLS[i].schema, TOOLS[i].fn, state);
    }
}

static const KmAppKernelVTable PIXELART_VTABLE = {
    .name             = "pixelart",
    .display_name     = "PixelArt Studio",
    .extension        = ".sprite.dron",
    .thread_policy    = KM_KERNEL_THREAD_PARALLEL,
    .create           = pa_create,
    .destroy          = pa_destroy,
    .open_file        = pa_open_file,
    .save_file        = pa_save_file,
    .serialize_dron   = pa_serialize,
    .deserialize_dron = pa_deserialize,
    .tick_and_draw    = pa_tick_and_draw,
    .on_asset_event   = nullptr,
    .register_mcp     = pixelart_kernel_register_mcp,
    .register_scheme  = pixelart_kernel_register_scheme,
};

const KmAppKernelVTable* pixelart_kernel_vtable(void) {
    return &PIXELART_VTABLE;
}
