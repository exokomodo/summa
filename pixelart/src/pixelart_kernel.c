#define SUMMA_PIXELART_IMPLEMENTATION
#include <komodo/km_raster.h>
#include <math.h>
#include <pixelart/pixelart_kernel.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    PA_TOOL_BRUSH      = 0,
    PA_TOOL_ERASER     = 1,
    PA_TOOL_LINE       = 2,
    PA_TOOL_RECT       = 3,
    PA_TOOL_BUCKET     = 4,
    PA_TOOL_SPRAY      = 5,
    PA_TOOL_SHADE      = 6,
    PA_TOOL_DITHER     = 7,
    PA_TOOL_WAND       = 8,
    PA_TOOL_EYEDROPPER = 9,
} PaToolKind;

struct PixelartKernelState {
    SummaPixelSprite sprite;
    PaToolKind       tool;
    int              brush_radius;
    bool             pixel_perfect;
    bool             onion_skin;
    bool             tile_preview;
    bool             show_grid;
    bool             shade_darken;
    bool             playing;
    float            zoom;
    float            anim_timer_ms;
    uint32_t         preview_frame;
    int32_t          preview_dir;
    bool             was_drawing;
    int              last_px;
    int              last_py;
    int              drag_start_px;
    int              drag_start_py;
    uint32_t         spray_tick;
    float            left_scroll_y;

    size_t    stroke_undo_start;
    uint32_t* stroke_before_rgba;
    uint8_t*  stroke_before_idx;
    size_t    stroke_snap_cap;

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

static void pa_capture_cel_snapshot(PixelartKernelState* st) {
    if (!st || st->sprite.width == 0u || st->sprite.height == 0u)
        return;
    size_t n = (size_t)st->sprite.width * (size_t)st->sprite.height;
    if (n > st->stroke_snap_cap) {
        uint32_t* nr = realloc(st->stroke_before_rgba, n * sizeof(uint32_t));
        uint8_t*  ni = realloc(st->stroke_before_idx, n);
        if (!nr || !ni) {
            if (nr)
                st->stroke_before_rgba = nr;
            if (ni)
                st->stroke_before_idx = ni;
            return;
        }
        st->stroke_before_rgba = nr;
        st->stroke_before_idx  = ni;
        st->stroke_snap_cap    = n;
    }
    for (uint32_t y = 0u; y < st->sprite.height; ++y) {
        for (uint32_t x = 0u; x < st->sprite.width; ++x) {
            SummaPixelColor c = summa_pixelart_get_pixel(
                &st->sprite, st->sprite.active_layer, st->sprite.active_frame, (int)x, (int)y);
            size_t off                  = (size_t)y * st->sprite.width + (size_t)x;
            st->stroke_before_rgba[off] = summa_pixel_pack(c);
            st->stroke_before_idx[off]  = st->sprite.active_color_idx;
        }
    }
}

static void pa_pick_color_at(PixelartKernelState* st, int px, int py) {
    if (!st || px < 0 || py < 0 || (uint32_t)px >= st->sprite.width || (uint32_t)py >= st->sprite.height)
        return;
    SummaPixelColor c =
        summa_pixelart_get_pixel(&st->sprite, st->sprite.active_layer, st->sprite.active_frame, px, py);
    if (c.a == 0u && st->scratch_rgba) {
        size_t off = ((size_t)py * st->sprite.width + (size_t)px) * 4u;
        c          = (SummaPixelColor){
            st->scratch_rgba[off + 0u],
            st->scratch_rgba[off + 1u],
            st->scratch_rgba[off + 2u],
            st->scratch_rgba[off + 3u],
        };
    }
    if (c.a == 0u)
        return;
    st->sprite.active_color = c;
    uint8_t  best_idx       = st->sprite.active_color_idx;
    uint32_t best_d2        = UINT32_MAX;
    for (uint32_t i = 0u; i < st->sprite.palette_count; ++i) {
        int32_t  dr = (int32_t)c.r - (int32_t)st->sprite.palette[i].r;
        int32_t  dg = (int32_t)c.g - (int32_t)st->sprite.palette[i].g;
        int32_t  db = (int32_t)c.b - (int32_t)st->sprite.palette[i].b;
        uint32_t d2 = (uint32_t)(dr * dr + dg * dg + db * db);
        if (d2 < best_d2) {
            best_d2  = d2;
            best_idx = (uint8_t)i;
        }
    }
    st->sprite.active_color_idx = best_idx;
}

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
    st->show_grid               = true;
    st->playing                 = true;
    st->zoom                    = 1.0f;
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
    free(st->stroke_before_rgba);
    free(st->stroke_before_idx);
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
            st->preview_frame = summa_pixelart_step_frame(&st->sprite, -1, st->preview_frame, &st->preview_dir);
        }
    } else if (st->preview_frame >= st->sprite.frame_count) {
        st->preview_frame = st->sprite.active_frame;
    }

    KmRect vp = surf->viewport;
    if (vp.w < 20.0f || vp.h < 20.0f)
        return;
    km_draw_rect(&surf->dl, vp, km_color_rgb(20, 22, 28));

    float left_w  = 212.0f;
    float right_w = 200.0f;
    if (vp.w < 720.0f) {
        left_w  = vp.w * 0.35f;
        right_w = vp.w * 0.31f;
        if (left_w < 178.0f)
            left_w = 178.0f;
        if (right_w < 160.0f)
            right_w = 160.0f;
    }
    float  timeline_h = 84.0f;
    KmRect left_r     = {vp.x + 6.0f, vp.y + 6.0f, left_w - 8.0f, vp.h - timeline_h - 14.0f};
    KmRect mid_r      = {vp.x + left_w + 2.0f, vp.y + 6.0f, vp.w - left_w - right_w - 4.0f, vp.h - timeline_h - 14.0f};
    KmRect right_r    = {vp.x + vp.w - right_w + 2.0f, vp.y + 6.0f, right_w - 8.0f, vp.h - timeline_h - 14.0f};
    KmRect time_r     = {vp.x + 6.0f, vp.y + vp.h - timeline_h - 4.0f, vp.w - 12.0f, timeline_h};
    if (mid_r.w < 40.0f || left_r.h < 40.0f)
        return;

    /* Left dock: Scrollable Tools & Colored Palette Swatches */
    static const char* const TOOL_NAMES[10] = {
        "Brush", "Erase", "Line", "Rect", "Fill", "Spray", "Shade", "Dith", "Wand", "Pick"};
    static const char* const SYM_NAMES[5] = {"Sym:Off", "Sym:H", "Sym:V", "Sym:Q", "Sym:R4"};

    km_ui_begin_panel(&surf->ui, "Tools & Palette", left_r);
    float l_scr_h = left_r.h - 38.0f;
    if (l_scr_h < 60.0f)
        l_scr_h = 60.0f;
    km_ui_row(&surf->ui, 22.0f, 1);
    km_ui_begin_scroll(&surf->ui, "pa_left", l_scr_h, &st->left_scroll_y);

    km_ui_row(&surf->ui, 22.0f, 2);
    for (int i = 0; i < 10; ++i) {
        char lbl[24];
        snprintf(lbl, sizeof(lbl), "%s%s", (int)st->tool == i ? "*" : "", TOOL_NAMES[i]);
        if (km_ui_button(&surf->ui, TOOL_NAMES[i], lbl))
            st->tool = (PaToolKind)i;
    }

    km_ui_row(&surf->ui, 22.0f, 2);
    int         sym_i   = (int)st->sprite.symmetry;
    const char* sym_lbl = (sym_i >= 0 && sym_i < 5) ? SYM_NAMES[sym_i] : "Sym:Off";
    if (km_ui_button(&surf->ui, "sym_tog", sym_lbl))
        st->sprite.symmetry = (SummaPixelSymmetry)((sym_i + 1) % 4);
    if (km_ui_button(&surf->ui, "tile_tog", st->tile_preview ? "Tile:ON" : "Tile:OF")) {
        st->tile_preview     = !st->tile_preview;
        st->sprite.tile_mode = st->tile_preview ? SUMMA_PIXEL_TILE_XY : SUMMA_PIXEL_TILE_NONE;
    }

    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "onion_tog", st->onion_skin ? "Oni:ON" : "Oni:OF"))
        st->onion_skin = !st->onion_skin;
    if (km_ui_button(&surf->ui, "grid_tog", st->show_grid ? "Grid:ON" : "Grid:OF"))
        st->show_grid = !st->show_grid;

    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "undo_btn", "Undo")) {
        if (summa_pixelart_undo(&st->sprite))
            st->dirty_publish = true;
    }
    if (km_ui_button(&surf->ui, "redo_btn", "Redo")) {
        if (summa_pixelart_redo(&st->sprite))
            st->dirty_publish = true;
    }

    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "clr_sel", "Clear"))
        summa_pixelart_clear_selection(&st->sprite);
    if (km_ui_button(&surf->ui, "shd_dir", st->shade_darken ? "Shd:Drk" : "Shd:Lgt"))
        st->shade_darken = !st->shade_darken;

    km_ui_row(&surf->ui, 22.0f, 1);
    float bsz = (float)st->brush_radius;
    km_ui_slider(&surf->ui, "pa_bsz", "Brush", &bsz, 1.0f, 4.0f);
    st->brush_radius = (int)(bsz + 0.5f);
    if (st->brush_radius < 1)
        st->brush_radius = 1;

    km_ui_row(&surf->ui, 22.0f, 1);
    km_ui_slider(&surf->ui, "pa_zoom", "Zoom", &st->zoom, 0.5f, 4.0f);

    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "pal_pico", "PICO8")) {
        summa_pixelart_palette_load_preset(&st->sprite, "pico8");
        if (st->sprite.palette_count > 0u) {
            uint32_t ci                 = st->sprite.active_color_idx % st->sprite.palette_count;
            st->sprite.active_color_idx = (uint8_t)ci;
            st->sprite.active_color     = st->sprite.palette[ci];
        }
    }
    if (km_ui_button(&surf->ui, "pal_sw16", "Sweet16")) {
        summa_pixelart_palette_load_preset(&st->sprite, "sweetie16");
        if (st->sprite.palette_count > 0u) {
            uint32_t ci                 = st->sprite.active_color_idx % st->sprite.palette_count;
            st->sprite.active_color_idx = (uint8_t)ci;
            st->sprite.active_color     = st->sprite.palette[ci];
        }
    }

    km_ui_row(&surf->ui, 22.0f, 1);
    char act_lbl[24];
    snprintf(act_lbl,
             sizeof(act_lbl),
             "#%02X%02X%02X",
             st->sprite.active_color.r,
             st->sprite.active_color.g,
             st->sprite.active_color.b);
    km_ui_swatch(&surf->ui,
                 "act_col",
                 act_lbl,
                 km_color_rgba(st->sprite.active_color.r, st->sprite.active_color.g, st->sprite.active_color.b, 255u),
                 true);

    km_ui_row(&surf->ui, 22.0f, 4);
    uint32_t sw_cnt = st->sprite.palette_count > 16u ? 16u : st->sprite.palette_count;
    for (uint32_t i = 0; i < sw_cnt; ++i) {
        char id[16];
        snprintf(id, sizeof(id), "sw%u", i);
        SummaPixelColor pc = st->sprite.palette[i];
        if (km_ui_swatch(&surf->ui, id, "", km_color_rgba(pc.r, pc.g, pc.b, 255u), st->sprite.active_color_idx == i)) {
            st->sprite.active_color_idx = (uint8_t)i;
            st->sprite.active_color     = pc;
        }
    }
    km_ui_end_scroll(&surf->ui);
    km_ui_end_panel(&surf->ui);

    /* Center canvas + zoom + mouse interaction */
    km_draw_rect(&surf->dl, mid_r, km_color_rgb(28, 31, 40));
    km_draw_rect_lines(&surf->dl, mid_r, 1.0f, km_color_rgb(64, 72, 92));

    float mx     = (float)surf->input.mouse_x;
    float my     = (float)surf->input.mouse_y;
    bool  in_mid = mx >= mid_r.x && mx < mid_r.x + mid_r.w && my >= mid_r.y && my < mid_r.y + mid_r.h;
    if (in_mid && surf->input.scroll_y != 0.0f) {
        st->zoom += surf->input.scroll_y * 0.15f;
        if (st->zoom < 0.5f)
            st->zoom = 0.5f;
        if (st->zoom > 4.0f)
            st->zoom = 4.0f;
    }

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
    cw *= st->zoom;
    ch *= st->zoom;
    KmRect canvas_r = {mid_r.x + (mid_r.w - cw) * 0.5f, mid_r.y + (mid_r.h - ch) * 0.5f, cw, ch};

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

    bool in_canvas =
        in_mid && mx >= canvas_r.x && mx < canvas_r.x + canvas_r.w && my >= canvas_r.y && my < canvas_r.y + canvas_r.h;
    int hover_px = -1, hover_py = -1;
    if (in_canvas && st->sprite.width > 0u && st->sprite.height > 0u) {
        hover_px = (int)(((mx - canvas_r.x) / canvas_r.w) * (float)st->sprite.width);
        hover_py = (int)(((my - canvas_r.y) / canvas_r.h) * (float)st->sprite.height);
        if (hover_px >= (int)st->sprite.width)
            hover_px = (int)st->sprite.width - 1;
        if (hover_py >= (int)st->sprite.height)
            hover_py = (int)st->sprite.height - 1;
    }

    if (in_canvas && surf->input.mouse_pressed[2] && hover_px >= 0) {
        pa_pick_color_at(st, hover_px, hover_py);
    }

    bool continuous_drag = (st->tool == PA_TOOL_BRUSH || st->tool == PA_TOOL_ERASER || st->tool == PA_TOOL_SPRAY ||
                            st->tool == PA_TOOL_SHADE || st->tool == PA_TOOL_DITHER);
    if (in_canvas && surf->input.mouse_down[0] && hover_px >= 0) {
        int px = hover_px;
        int py = hover_py;
        if (!st->was_drawing) {
            st->drag_start_px = px;
            st->drag_start_py = py;
            if (continuous_drag) {
                st->stroke_undo_start = st->sprite.undo_cursor;
                pa_capture_cel_snapshot(st);
            }
            if (st->tool == PA_TOOL_BUCKET) {
                summa_pixelart_flood_fill(
                    &st->sprite, px, py, st->sprite.active_color, st->sprite.active_color_idx, true);
                st->dirty_publish = true;
            } else if (st->tool == PA_TOOL_WAND) {
                summa_pixelart_select_magic_wand(&st->sprite, px, py, 10);
            } else if (st->tool == PA_TOOL_EYEDROPPER) {
                pa_pick_color_at(st, px, py);
            }
        }
        if (st->tool == PA_TOOL_BRUSH || st->tool == PA_TOOL_ERASER) {
            int xs[2] = {st->was_drawing ? st->last_px : px, px};
            int ys[2] = {st->was_drawing ? st->last_py : py, py};
            summa_pixelart_draw_brush_stroke(
                &st->sprite, xs, ys, 2u, st->brush_radius, st->pixel_perfect, st->tool == PA_TOOL_ERASER);
            st->dirty_publish = true;
        } else if (st->tool == PA_TOOL_SPRAY) {
            uint64_t seed = ((uint64_t)(++st->spray_tick) * 2654435761ULL) ^ (uint64_t)(px * 97 + py * 31 + 11);
            summa_pixelart_spray(&st->sprite,
                                 px,
                                 py,
                                 st->brush_radius + 2,
                                 6u,
                                 seed,
                                 st->sprite.active_color,
                                 st->sprite.active_color_idx);
            st->dirty_publish = true;
        } else if (st->tool == PA_TOOL_SHADE) {
            summa_pixelart_shade_pixel(&st->sprite, px, py, st->shade_darken ? -18 : 18);
            st->dirty_publish = true;
        } else if (st->tool == PA_TOOL_DITHER) {
            int      rad = st->brush_radius;
            uint32_t si =
                st->sprite.palette_count > 1u ? ((st->sprite.active_color_idx + 1u) % st->sprite.palette_count) : 0u;
            SummaPixelColor c1 = st->sprite.palette[si];
            summa_pixelart_bayer_dither_rect(
                &st->sprite, px - rad + 1, py - rad + 1, rad * 2 - 1, rad * 2 - 1, st->sprite.active_color, c1, 0.5f);
            st->dirty_publish = true;
        } else if (st->tool == PA_TOOL_EYEDROPPER) {
            pa_pick_color_at(st, px, py);
        }
        st->last_px     = px;
        st->last_py     = py;
        st->was_drawing = true;
    } else {
        if (st->was_drawing) {
            if (continuous_drag && st->stroke_before_rgba) {
                summa_pixelart_commit_undo_snapshot(
                    &st->sprite, st->stroke_undo_start, st->stroke_before_rgba, st->stroke_before_idx);
            } else if (st->tool == PA_TOOL_LINE) {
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
        km_draw_push_clip(&surf->dl, mid_r);
        /* Checkerboard behind canvas */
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

        if (st->onion_skin)
            summa_pixelart_composite_with_onion(&st->sprite, st->sprite.active_frame, 1u, 1u, st->scratch_rgba);
        else
            summa_pixelart_composite_frame(&st->sprite, st->sprite.active_frame, st->scratch_rgba);
        KmTextureId ctex = km_pane_surface_stage_texture_rgba8(
            surf, &st->canvas_tex, st->sprite.width, st->sprite.height, KM_FILTER_NEAREST, st->scratch_rgba);
        km_draw_texture_rect(&surf->dl, ctex, canvas_r, km_color_rgb(255, 255, 255));
        km_draw_rect_lines(&surf->dl, canvas_r, 1.0f, km_color_rgb(88, 102, 130));

        float cell_w = canvas_r.w / (float)(st->sprite.width ? st->sprite.width : 1u);
        float cell_h = canvas_r.h / (float)(st->sprite.height ? st->sprite.height : 1u);
        if (st->show_grid && cell_w >= 5.0f && cell_h >= 5.0f) {
            KmColor gcol = km_color_rgba(255u, 255u, 255u, 26u);
            for (uint32_t gx = 1u; gx < st->sprite.width; ++gx) {
                float lx = canvas_r.x + (float)gx * cell_w;
                km_draw_line(&surf->dl, lx, canvas_r.y, lx, canvas_r.y + canvas_r.h, 1.0f, gcol);
            }
            for (uint32_t gy = 1u; gy < st->sprite.height; ++gy) {
                float ly = canvas_r.y + (float)gy * cell_h;
                km_draw_line(&surf->dl, canvas_r.x, ly, canvas_r.x + canvas_r.w, ly, 1.0f, gcol);
            }
        }

        /* Active wand selection mask overlay */
        if (st->sprite.selection.active && st->sprite.selection.mask &&
            st->sprite.selection.width == st->sprite.width && st->sprite.selection.height == st->sprite.height) {
            for (uint32_t sy = 0u; sy < st->sprite.height; ++sy) {
                for (uint32_t sx = 0u; sx < st->sprite.width; ++sx) {
                    if (st->sprite.selection.mask[(size_t)sy * st->sprite.width + sx] == 0u)
                        continue;
                    KmRect pr = {canvas_r.x + (float)sx * cell_w, canvas_r.y + (float)sy * cell_h, cell_w, cell_h};
                    km_draw_rect(&surf->dl, pr, km_color_rgba(90u, 210u, 255u, 64u));
                }
            }
        }

        /* Live Line/Rect rubber-band preview */
        if (st->was_drawing && (st->tool == PA_TOOL_LINE || st->tool == PA_TOOL_RECT)) {
            KmColor pcol =
                km_color_rgba(st->sprite.active_color.r, st->sprite.active_color.g, st->sprite.active_color.b, 200u);
            if (st->tool == PA_TOOL_LINE) {
                float x0 = canvas_r.x + ((float)st->drag_start_px + 0.5f) * cell_w;
                float y0 = canvas_r.y + ((float)st->drag_start_py + 0.5f) * cell_h;
                float x1 = canvas_r.x + ((float)st->last_px + 0.5f) * cell_w;
                float y1 = canvas_r.y + ((float)st->last_py + 0.5f) * cell_h;
                km_draw_line(&surf->dl, x0, y0, x1, y1, cell_w > 2.0f ? cell_w * 0.7f : 2.0f, pcol);
            } else {
                int    x0 = st->drag_start_px < st->last_px ? st->drag_start_px : st->last_px;
                int    y0 = st->drag_start_py < st->last_py ? st->drag_start_py : st->last_py;
                int    rw = abs(st->last_px - st->drag_start_px) + 1;
                int    rh = abs(st->last_py - st->drag_start_py) + 1;
                KmRect pr = {canvas_r.x + (float)x0 * cell_w,
                             canvas_r.y + (float)y0 * cell_h,
                             (float)rw * cell_w,
                             (float)rh * cell_h};
                km_draw_rect_lines(&surf->dl, pr, 1.5f, pcol);
            }
        }

        /* Hover pixel outline */
        if (hover_px >= 0 && hover_py >= 0) {
            KmRect hr = {canvas_r.x + (float)hover_px * cell_w, canvas_r.y + (float)hover_py * cell_h, cell_w, cell_h};
            km_draw_rect_lines(&surf->dl, hr, 1.0f, km_color_rgba(255u, 255u, 255u, 200u));
        }
        km_draw_pop_clip(&surf->dl);

        summa_pixelart_composite_frame(&st->sprite, st->preview_frame % st->sprite.frame_count, st->scratch_rgba);
        KmTextureId ptex = km_pane_surface_stage_texture_rgba8(
            surf, &st->preview_tex, st->sprite.width, st->sprite.height, KM_FILTER_NEAREST, st->scratch_rgba);

        /* Right dock: Live Animated Preview + Tile + Layer List */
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
            int32_t nf = summa_pixelart_add_frame(&st->sprite, 120u, (int32_t)st->sprite.active_frame);
            if (nf >= 0)
                st->sprite.active_frame = (uint32_t)nf;
            st->dirty_publish = true;
        }
        if (km_ui_button(&surf->ui, "rot_90", "Rot90")) {
            summa_pixelart_transform(&st->sprite, 0, 0, 1, false, false);
            st->dirty_publish = true;
        }
        km_ui_end_panel(&surf->ui);

        km_draw_push_clip(&surf->dl, right_r);
        float pv_size = right_r.w - 36.0f;
        if (pv_size > (right_r.h - 140.0f) * 0.55f)
            pv_size = (right_r.h - 140.0f) * 0.55f;
        if (pv_size > 104.0f)
            pv_size = 104.0f;
        if (pv_size < 36.0f)
            pv_size = 36.0f;
        float  cur_y = right_r.y + 88.0f;
        KmRect pv_r  = {right_r.x + (right_r.w - pv_size) * 0.5f, cur_y, pv_size, pv_size};
        km_draw_rect(&surf->dl, pv_r, km_color_rgb(18, 20, 26));
        km_draw_texture_rect(&surf->dl, ptex, pv_r, km_color_rgb(255, 255, 255));
        km_draw_rect_lines(&surf->dl, pv_r, 1.0f, km_color_rgb(90, 200, 140));
        cur_y += pv_size + 6.0f;

        if (st->tile_preview && summa_pixelart_composite_3x3(&st->sprite, st->sprite.active_frame, st->tile_rgba) &&
            cur_y + 40.0f < right_r.y + right_r.h) {
            float ts = pv_size;
            if (cur_y + ts > right_r.y + right_r.h - 46.0f)
                ts = (right_r.y + right_r.h - 46.0f) - cur_y;
            if (ts >= 36.0f) {
                KmTextureId ttex = km_pane_surface_stage_texture_rgba8(surf,
                                                                       &st->tile_tex,
                                                                       st->sprite.width * 3u,
                                                                       st->sprite.height * 3u,
                                                                       KM_FILTER_NEAREST,
                                                                       st->tile_rgba);
                KmRect      tr   = {right_r.x + (right_r.w - ts) * 0.5f, cur_y, ts, ts};
                km_draw_texture_rect(&surf->dl, ttex, tr, km_color_rgb(255, 255, 255));
                km_draw_rect_lines(&surf->dl, tr, 1.0f, km_color_rgb(96, 150, 220));
                cur_y += ts + 6.0f;
            }
        }

        /* Layer selector stack below preview */
        for (uint32_t li = 0u; li < st->sprite.layer_count && cur_y + 20.0f <= right_r.y + right_r.h - 4.0f; ++li) {
            bool   act  = (li == st->sprite.active_layer);
            KmRect lr   = {right_r.x + 8.0f, cur_y, right_r.w - 42.0f, 18.0f};
            KmRect visr = {right_r.x + right_r.w - 30.0f, cur_y, 22.0f, 18.0f};
            km_draw_rect(&surf->dl, lr, act ? km_color_rgb(48, 78, 122) : km_color_rgb(28, 33, 44));
            km_draw_rect_lines(&surf->dl, lr, 1.0f, act ? km_color_rgb(120, 200, 255) : km_color_rgb(64, 72, 92));
            char llbl[40];
            snprintf(llbl,
                     sizeof(llbl),
                     "%s L%u %.14s",
                     act ? ">" : " ",
                     li + 1u,
                     st->sprite.layers[li].name[0] ? st->sprite.layers[li].name : "Layer");
            km_draw_text(&surf->dl, llbl, lr.x + 4.0f, lr.y + 2.0f, 1.0f, km_color_rgb(225, 232, 244));
            km_draw_rect(
                &surf->dl, visr, st->sprite.layers[li].visible ? km_color_rgb(42, 86, 68) : km_color_rgb(46, 36, 40));
            km_draw_text(&surf->dl,
                         st->sprite.layers[li].visible ? "V" : "-",
                         visr.x + 7.0f,
                         visr.y + 2.0f,
                         1.0f,
                         km_color_rgb(230, 238, 248));
            if (surf->input.mouse_pressed[0]) {
                if (mx >= lr.x && mx < lr.x + lr.w && my >= lr.y && my < lr.y + lr.h) {
                    st->sprite.active_layer = li;
                } else if (mx >= visr.x && mx < visr.x + visr.w && my >= visr.y && my < visr.y + visr.h) {
                    st->sprite.layers[li].visible = !st->sprite.layers[li].visible;
                    st->dirty_publish             = true;
                }
            }
            cur_y += 22.0f;
        }
        km_draw_pop_clip(&surf->dl);
    }

    /* Timeline strip with frame numbers + playhead marker */
    km_draw_rect(&surf->dl, time_r, km_color_rgb(16, 18, 24));
    km_draw_rect_lines(&surf->dl, time_r, 1.0f, km_color_rgb(56, 66, 86));
    km_draw_push_clip(&surf->dl, time_r);
    uint32_t max_show = st->sprite.frame_count > 16u ? 16u : (uint32_t)st->sprite.frame_count;
    float    fw       = 42.0f;
    for (uint32_t f = 0; f < max_show; ++f) {
        KmRect cell = {time_r.x + 8.0f + (float)f * (fw + 6.0f), time_r.y + 12.0f, fw, time_r.h - 24.0f};
        bool   act  = f == st->sprite.active_frame;
        bool   play = st->playing && (f == (st->preview_frame % st->sprite.frame_count));
        km_draw_rect(&surf->dl, cell, act ? km_color_rgb(64, 108, 170) : km_color_rgb(32, 36, 46));
        km_draw_rect_lines(&surf->dl, cell, 1.0f, act ? km_color_rgb(130, 210, 255) : km_color_rgb(68, 76, 94));
        char flbl[12];
        snprintf(flbl, sizeof(flbl), "F%u", f + 1u);
        km_draw_text(&surf->dl,
                     flbl,
                     cell.x + 11.0f,
                     cell.y + (cell.h - 14.0f) * 0.5f,
                     1.0f,
                     act ? km_color_rgb(245, 250, 255) : km_color_rgb(190, 200, 218));
        if (play) {
            KmRect dot = {cell.x + 4.0f, cell.y + cell.h - 5.0f, cell.w - 8.0f, 3.0f};
            km_draw_rect(&surf->dl, dot, km_color_rgb(96, 224, 152));
        }
        if (surf->input.mouse_pressed[0] && mx >= cell.x && mx < cell.x + cell.w && my >= cell.y &&
            my < cell.y + cell.h) {
            st->sprite.active_frame = f;
        }
    }
    km_draw_pop_clip(&surf->dl);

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
