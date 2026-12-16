#define SUMMA_TEXTURE_IMPLEMENTATION
#include <komodo/km_raster.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <texture/texture_kernel.h>

typedef struct {
    TextureKernelState* st;
    uint32_t            res;
    uint64_t            gen;
} TexAsyncBakeJob;

struct TextureKernelState {
    KmJobSystem*             jobs;
    SummaTexGraph            graph;
    SummaTexBakeResult       preview_bake;
    int32_t                  selected_node;
    SummaTexChannel          active_channel;
    SummaTexPreviewPrimitive preview_prim;
    bool                     show_3x3;
    float                    yaw;
    float                    pitch;
    float                    scroll_y;
    float                    graph_pan_x;
    float                    graph_pan_y;
    float                    graph_zoom;
    float                    graph_zoom_y;
    float                    last_graph_w;
    bool                     graph_fitted;
    int32_t                  drag_node;
    bool                     panning_graph;
    bool                     dragging_3d;
    float                    drag_mx;
    float                    drag_my;
    bool                     painting_2d;
    float                    last_paint_u;
    float                    last_paint_v;
    int                      paint_color_idx;
    float                    paint_radius;
    bool                     auto_spin_3d;
    bool                     lit_dirty;

    KmTextureId ch_tex;
    KmTextureId t3x3_tex;
    KmTextureId lit_tex;
    uint8_t*    t3x3_rgba;
    uint8_t*    lit_rgba;
    uint32_t    lit_w;
    uint32_t    lit_h;

    bool     dirty_bake;
    bool     dirty_publish;
    uint64_t asset_version;
    char     file_path[512];

    /* Async high-res bake support */
    pthread_mutex_t    async_mu;
    KmCancelToken      async_cancel;
    KmJobFence         async_fence;
    bool               async_active;
    SummaTexBakeResult async_bake;
    uint64_t           async_completed_ver;
};

static bool tex_cancel_check(void* ud) {
    const KmCancelToken* tok = ud;
    return tok && km_cancel_token_is_cancelled(tok, 0u);
}

static void tex_fit_graph(TextureKernelState* st, KmRect graph_r) {
    if (!st || graph_r.w < 40.0f || graph_r.h < 40.0f)
        return;
    float min_x = 1e6f, min_y = 1e6f, max_x = -1e6f, max_y = -1e6f;
    bool  any = false;
    for (size_t i = 0; i < st->graph.node_count; ++i) {
        const SummaTexNode* nd = &st->graph.nodes[i];
        if (!nd->active)
            continue;
        any = true;
        if (nd->pos_x < min_x)
            min_x = nd->pos_x;
        if (nd->pos_y < min_y)
            min_y = nd->pos_y;
        if (nd->pos_x > max_x)
            max_x = nd->pos_x;
        if (nd->pos_y > max_y)
            max_y = nd->pos_y;
    }
    if (!any) {
        st->graph_zoom   = 0.8f;
        st->graph_zoom_y = 0.9f;
        st->graph_pan_x  = 20.0f;
        st->graph_pan_y  = 20.0f;
        st->graph_fitted = true;
        return;
    }
    float nw_est = 70.0f;
    float span_x = (max_x - min_x);
    float zx     = span_x > 10.0f ? (graph_r.w - 28.0f - nw_est) / span_x : 0.8f;
    if (zx < 0.18f)
        zx = 0.18f;
    if (zx > 1.05f)
        zx = 1.05f;
    float nw = 88.0f * (zx < 0.72f ? 0.72f : zx);
    if (span_x > 10.0f && span_x * zx + nw > graph_r.w - 26.0f) {
        zx = (graph_r.w - 26.0f - nw) / span_x;
        if (zx < 0.18f)
            zx = 0.18f;
    }
    float span_y = (max_y - min_y) + 52.0f;
    float zy     = span_y > 10.0f ? (graph_r.h - 24.0f) / span_y : 0.9f;
    if (zy < 0.65f)
        zy = 0.65f;
    if (zy > 1.05f)
        zy = 1.05f;
    st->graph_zoom   = zx;
    st->graph_zoom_y = zy;
    st->graph_pan_x  = -min_x + 10.0f / zx;
    st->graph_pan_y  = -min_y + 14.0f / zy;
    st->last_graph_w = graph_r.w;
    st->graph_fitted = true;
}

static bool tex_node_is_output(const SummaTexGraph* g, int32_t nid) {
    if (!g || nid < 0)
        return false;
    for (int c = 0; c < SUMMA_TEX_CH_COUNT; ++c) {
        if (g->outputs[c] == nid)
            return true;
    }
    return false;
}

static void tex_add_and_connect_node(TextureKernelState* st, SummaTexNodeKind kind, const char* name) {
    if (!st)
        return;
    float   x   = 40.0f + (float)(st->graph.node_count % 4u) * 140.0f;
    float   y   = 40.0f + (float)(st->graph.node_count / 4u) * 76.0f;
    int32_t nid = summa_texture_add_node(&st->graph, kind, name, x, y);
    if (nid < 0)
        return;
    if (st->selected_node >= 0 && (size_t)st->selected_node < st->graph.node_count &&
        st->graph.nodes[st->selected_node].active) {
        summa_texture_connect(&st->graph, st->selected_node, nid, 0u);
    }
    st->selected_node = nid;
    st->dirty_bake    = true;
    st->dirty_publish = true;
    st->lit_dirty     = true;
    st->graph_fitted  = false;
}

typedef struct {
    const KmCancelToken* tok;
    uint64_t             gen;
} TexCancelCtx;

static bool tex_cancel_ctx_check(void* ud) {
    const TexCancelCtx* ctx = ud;
    return ctx && ctx->tok && km_cancel_token_is_cancelled(ctx->tok, ctx->gen);
}

static void tex_rebuild_preview_bake(TextureKernelState* st) {
    summa_texture_bake_free(&st->preview_bake);
    if (!summa_texture_bake(&st->graph, 96u, 96u, &st->preview_bake, nullptr, nullptr))
        return;
    if (!st->t3x3_rgba)
        st->t3x3_rgba = malloc(96u * 3u * 96u * 3u * 4u);
    if (st->t3x3_rgba && st->preview_bake.channels[st->active_channel])
        summa_texture_render_3x3(&st->preview_bake, st->active_channel, st->t3x3_rgba);
    if (!st->lit_rgba) {
        st->lit_w    = 128u;
        st->lit_h    = 128u;
        st->lit_rgba = malloc((size_t)st->lit_w * st->lit_h * 4u);
    }
    if (st->lit_rgba) {
        summa_texture_render_lit_preview(
            &st->preview_bake, st->preview_prim, st->yaw, st->pitch, st->lit_w, st->lit_h, st->lit_rgba);
    }
}

static void* tex_create(KmEngine* host, KmJobSystem* jobs) {
    (void)host;
    TextureKernelState* st = calloc(1u, sizeof(*st));
    if (!st)
        return nullptr;
    st->jobs = jobs;
    pthread_mutex_init(&st->async_mu, nullptr);
    km_cancel_token_init(&st->async_cancel);
    summa_texture_graph_init(&st->graph);
    summa_texture_load_preset_stone(&st->graph);
    st->selected_node   = 2;
    st->active_channel  = SUMMA_TEX_CH_ALBEDO;
    st->preview_prim    = SUMMA_TEX_PRIM_SPHERE;
    st->yaw             = 0.35f;
    st->pitch           = 0.25f;
    st->graph_zoom      = 0.8f;
    st->graph_zoom_y    = 0.9f;
    st->drag_node       = -1;
    st->paint_radius    = 0.05f;
    st->paint_color_idx = 0;
    st->lit_dirty       = true;
    snprintf(st->file_path, sizeof(st->file_path), "untitled.tex.dron");
    tex_rebuild_preview_bake(st);
    st->dirty_publish = true;
    return st;
}

static void tex_destroy(void* ptr) {
    TextureKernelState* st = ptr;
    if (!st)
        return;
    km_cancel_token_bump(&st->async_cancel);
    if (st->jobs && st->async_active)
        km_job_fence_wait(&st->async_fence);
    pthread_mutex_destroy(&st->async_mu);
    summa_texture_bake_free(&st->preview_bake);
    summa_texture_bake_free(&st->async_bake);
    summa_texture_graph_free(&st->graph);
    free(st->t3x3_rgba);
    free(st->lit_rgba);
    free(st);
}

SummaTexGraph* texture_kernel_graph(TextureKernelState* st) {
    return st ? &st->graph : nullptr;
}

static void tex_async_job_fn(void* ud, int worker_id) {
    (void)worker_id;
    TexAsyncBakeJob* job = ud;
    if (!job || !job->st) {
        free(job);
        return;
    }
    TextureKernelState* st = job->st;
    SummaTexGraph       copy_g;
    pthread_mutex_lock(&st->async_mu);
    char*  dron = nullptr;
    size_t dlen = 0u;
    bool   ok   = summa_texture_to_dron_text(&st->graph, false, &dron, &dlen);
    pthread_mutex_unlock(&st->async_mu);
    if (ok && dron) {
        char err[64];
        if (summa_texture_from_dron_text(dron, &copy_g, err, sizeof(err))) {
            SummaTexBakeResult res = {0};
            TexCancelCtx       ctx = {&st->async_cancel, job->gen};
            if (summa_texture_bake(&copy_g, job->res, job->res, &res, tex_cancel_ctx_check, &ctx)) {
                pthread_mutex_lock(&st->async_mu);
                summa_texture_bake_free(&st->async_bake);
                st->async_bake = res;
                st->async_completed_ver++;
                pthread_mutex_unlock(&st->async_mu);
            } else {
                summa_texture_bake_free(&res);
            }
            summa_texture_graph_free(&copy_g);
        }
        summa_texture_free_ptr(dron);
    }
    free(job);
}

bool texture_kernel_bake_async(TextureKernelState* st, uint32_t res, KmJobFence* out_fence_or_null) {
    if (!st || res < 32u || res > 2048u)
        return false;
    uint64_t gen = km_cancel_token_bump(&st->async_cancel);
    if (!st->jobs) {
        SummaTexBakeResult baked = {0};
        if (!summa_texture_bake(&st->graph, res, res, &baked, nullptr, nullptr))
            return false;
        summa_texture_bake_free(&st->async_bake);
        st->async_bake = baked;
        st->async_completed_ver++;
        return true;
    }
    if (st->async_active)
        km_job_fence_wait(&st->async_fence);
    TexAsyncBakeJob* job = calloc(1u, sizeof(*job));
    if (!job)
        return false;
    job->st  = st;
    job->res = res;
    job->gen = gen;
    km_job_fence_init(&st->async_fence, st->jobs);
    st->async_active = true;
    km_job_submit(st->jobs, KM_JOB_PRIO_ASYNC, tex_async_job_fn, job, &st->async_fence);
    if (out_fence_or_null) {
        km_job_fence_wait(&st->async_fence);
        st->async_active = false;
    }
    return true;
}

bool texture_kernel_export_png(TextureKernelState* st, SummaTexChannel ch, uint32_t res, const char* path) {
    if (!st || !path || !*path || ch < 0 || ch >= SUMMA_TEX_CH_COUNT)
        return false;
    SummaTexBakeResult bake = {0};
    if (!summa_texture_bake(&st->graph, res, res, &bake, tex_cancel_check, nullptr))
        return false;
    bool ok = false;
    if (bake.channels[ch]) {
        uint8_t* png = nullptr;
        size_t   len = 0u;
        if (km_png_encode(bake.width, bake.height, bake.channels[ch], &png, &len)) {
            FILE* f = fopen(path, "wb");
            if (f) {
                ok = fwrite(png, 1u, len, f) == len;
                fclose(f);
            }
            free(png);
        }
    }
    summa_texture_bake_free(&bake);
    return ok;
}

static bool tex_serialize(const void* ptr, char** out_text, size_t* out_len) {
    const TextureKernelState* st = ptr;
    return st && summa_texture_to_dron_text(&st->graph, true, out_text, out_len);
}

static bool tex_deserialize(void* ptr, const char* text, char* err_buf, size_t err_cap) {
    TextureKernelState* st = ptr;
    SummaTexGraph       ng = {0};
    if (!st || !summa_texture_from_dron_text(text, &ng, err_buf, err_cap))
        return false;
    summa_texture_graph_free(&st->graph);
    st->graph         = ng;
    st->dirty_bake    = true;
    st->dirty_publish = true;
    st->lit_dirty     = true;
    st->graph_fitted  = false;
    return true;
}

static bool tex_open_file(void* ptr, const char* path, char* err_buf, size_t err_cap) {
    TextureKernelState* st = ptr;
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
    if (sz <= 0 || sz > 16L * 1024L * 1024L) {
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
    bool ok = tex_deserialize(st, buf, err_buf, err_cap);
    free(buf);
    if (ok)
        snprintf(st->file_path, sizeof(st->file_path), "%.511s", path);
    return ok;
}

static bool tex_save_file(void* ptr, const char* path, char* err_buf, size_t err_cap) {
    TextureKernelState* st     = ptr;
    const char*         target = (path && *path) ? path : st->file_path;
    char*               txt    = nullptr;
    size_t              len    = 0u;
    if (!tex_serialize(st, &txt, &len)) {
        snprintf(err_buf, err_cap, "serialize failed");
        return false;
    }
    FILE* f = fopen(target, "wb");
    if (!f) {
        summa_texture_free_ptr(txt);
        snprintf(err_buf, err_cap, "cannot write %.200s", target);
        return false;
    }
    fwrite(txt, 1u, len, f);
    fclose(f);
    summa_texture_free_ptr(txt);
    snprintf(st->file_path, sizeof(st->file_path), "%.511s", target);
    return true;
}

static void tex_tick_and_draw(void* ptr, KmPaneSurface* surf, float dt, const KmCancelToken* cancel) {
    (void)cancel;
    TextureKernelState* st = ptr;
    if (!st || !surf)
        return;

    if (st->auto_spin_3d) {
        st->yaw += dt * 0.35f;
        st->lit_dirty = true;
    }

    KmRect vp = surf->viewport;
    if (vp.w < 20.0f || vp.h < 20.0f)
        return;
    km_draw_rect(&surf->dl, vp, km_color_rgb(17, 20, 26));
    float left_w = vp.w * 0.34f;
    if (left_w < 192.0f)
        left_w = vp.w * 0.39f;
    if (left_w > 240.0f)
        left_w = 240.0f;
    float  mid_w   = (vp.w - left_w) * 0.54f;
    KmRect ctrl_r  = {vp.x + 6.0f, vp.y + 6.0f, left_w - 8.0f, vp.h - 12.0f};
    KmRect graph_r = {vp.x + left_w + 2.0f, vp.y + 6.0f, mid_w - 6.0f, vp.h - 12.0f};
    KmRect prev_r  = {vp.x + left_w + mid_w, vp.y + 6.0f, vp.w - left_w - mid_w - 6.0f, vp.h - 12.0f};
    if (ctrl_r.w < 40.0f || graph_r.w < 40.0f || prev_r.w < 40.0f)
        return;

    if (!st->graph_fitted || fabsf(graph_r.w - st->last_graph_w) > 16.0f)
        tex_fit_graph(st, graph_r);

    static const char* const CH_SHORT[SUMMA_TEX_CH_COUNT] = {"Alb", "Hgt", "Nrm", "Rgh", "Met", "AO", "Emi"};
    static const char* const PRIM_NAMES[4]                = {"Sph", "Cub", "Cyl", "Pln"};
    static const char* const PAINT_NAMES[5]               = {"Amb", "Wht", "Rst", "Mos", "Ers"};
    static const uint8_t PAINT_RGB[5][3] = {{220, 150, 60}, {235, 238, 245}, {175, 78, 52}, {74, 152, 86}, {0, 0, 0}};
    static const char* const BLEND_NAMES[5] = {"Mix", "Add", "Mul", "Scr", "Ovl"};

    km_ui_begin_panel(&surf->ui, "PBR Material Graph", ctrl_r);
    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "pre_stone", "Cobble")) {
        summa_texture_paint_clear(&st->graph);
        summa_texture_load_preset_stone(&st->graph);
        st->selected_node = 2;
        st->dirty_bake    = true;
        st->dirty_publish = true;
        st->lit_dirty     = true;
        tex_fit_graph(st, graph_r);
    }
    if (km_ui_button(&surf->ui, "pre_metal", "Metal")) {
        summa_texture_paint_clear(&st->graph);
        summa_texture_load_preset_metal_plates(&st->graph);
        st->selected_node = 2;
        st->dirty_bake    = true;
        st->dirty_publish = true;
        st->lit_dirty     = true;
        tex_fit_graph(st, graph_r);
    }

    float scr_h = ctrl_r.h - 68.0f;
    if (scr_h < 60.0f)
        scr_h = 60.0f;
    km_ui_row(&surf->ui, 22.0f, 1);
    km_ui_begin_scroll(&surf->ui, "tex_nd_params", scr_h, &st->scroll_y);

    /* Channels (3-col when wide, 2-col when narrow so zero ellipsis!) */
    int ch_cols = (ctrl_r.w >= 218.0f) ? 3 : 2;
    for (int c = 0; c < SUMMA_TEX_CH_COUNT; ++c) {
        if ((c % ch_cols) == 0)
            km_ui_row(&surf->ui, 22.0f, (size_t)ch_cols);
        char lbl[16];
        snprintf(lbl, sizeof(lbl), "%s%s", (int)st->active_channel == c ? "*" : "", CH_SHORT[c]);
        if (km_ui_button(&surf->ui, CH_SHORT[c], lbl)) {
            st->active_channel = (SummaTexChannel)c;
            st->dirty_bake     = true;
        }
    }
    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "view_3x3", st->show_3x3 ? "Map:3x3" : "Map:1x1"))
        st->show_3x3 = !st->show_3x3;
    char prim_lbl[20];
    snprintf(prim_lbl, sizeof(prim_lbl), "3D:%s", PRIM_NAMES[(int)st->preview_prim % 4]);
    if (km_ui_button(&surf->ui, "prim_next", prim_lbl)) {
        st->preview_prim = (SummaTexPreviewPrimitive)(((int)st->preview_prim + 1) % 4);
        st->lit_dirty    = true;
    }

    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "nd_fit", "Fit"))
        tex_fit_graph(st, graph_r);
    if (km_ui_button(&surf->ui, "nd_spin", st->auto_spin_3d ? "Spin:ON" : "Spin:OF"))
        st->auto_spin_3d = !st->auto_spin_3d;

    /* Node Graph Creation & Deletion */
    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "add_noise", "+Noise"))
        tex_add_and_connect_node(st, SUMMA_TEX_NODE_PERLIN_NOISE, "Noise");
    if (km_ui_button(&surf->ui, "add_voro", "+Cell"))
        tex_add_and_connect_node(st, SUMMA_TEX_NODE_WORLEY, "Voronoi");
    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "add_blend", "+Blend"))
        tex_add_and_connect_node(st, SUMMA_TEX_NODE_BLEND, "Blend");
    if (km_ui_button(&surf->ui, "add_ramp", "+Ramp"))
        tex_add_and_connect_node(st, SUMMA_TEX_NODE_COLOR_RAMP, "Ramp");
    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "add_lvls", "+Levels"))
        tex_add_and_connect_node(st, SUMMA_TEX_NODE_LEVELS, "Levels");
    bool can_del = st->selected_node >= 0 && (size_t)st->selected_node < st->graph.node_count &&
                   st->graph.nodes[st->selected_node].active && !tex_node_is_output(&st->graph, st->selected_node);
    if (km_ui_button_disabled(&surf->ui, "del_nd", "-Node", !can_del) && can_del) {
        int32_t dead                 = st->selected_node;
        st->graph.nodes[dead].active = false;
        for (size_t k = 0; k < st->graph.node_count; ++k) {
            if (st->graph.nodes[k].inputs[0] == dead)
                st->graph.nodes[k].inputs[0] = -1;
            if (st->graph.nodes[k].inputs[1] == dead)
                st->graph.nodes[k].inputs[1] = -1;
        }
        st->selected_node = st->graph.outputs[SUMMA_TEX_CH_ALBEDO];
        st->dirty_bake    = true;
        st->dirty_publish = true;
        st->lit_dirty     = true;
    }

    /* Paint Layer controls */
    km_ui_row(&surf->ui, 22.0f, 2);
    char pcol_lbl[24];
    snprintf(pcol_lbl, sizeof(pcol_lbl), "Ink:%s", PAINT_NAMES[st->paint_color_idx % 5]);
    if (km_ui_button(&surf->ui, "paint_col", pcol_lbl))
        st->paint_color_idx = (st->paint_color_idx + 1) % 5;
    if (km_ui_button(&surf->ui, "paint_clr", "Clr Ink")) {
        summa_texture_paint_clear(&st->graph);
        st->dirty_bake    = true;
        st->dirty_publish = true;
        st->lit_dirty     = true;
    }
    km_ui_row(&surf->ui, 22.0f, 1);
    km_ui_slider(&surf->ui, "paint_sz", "Brush Sz", &st->paint_radius, 0.01f, 0.16f);
    bool pch = km_ui_slider(&surf->ui, "nd_paint_op", "Paint Op", &st->graph.paint_opacity, 0.0f, 1.0f);

    /* Context-aware selected node inspector */
    if (st->selected_node >= 0 && (size_t)st->selected_node < st->graph.node_count &&
        st->graph.nodes[st->selected_node].active) {
        SummaTexNode* nd = &st->graph.nodes[st->selected_node];
        bool          ch = false;
        km_ui_row(&surf->ui, 20.0f, 1);
        char nlbl[48];
        snprintf(nlbl, sizeof(nlbl), "%.10s:%.6s", nd->name, summa_texture_node_kind_name(nd->kind));
        km_ui_label(&surf->ui, nlbl);

        if (nd->kind == SUMMA_TEX_NODE_UNIFORM) {
            km_ui_row(&surf->ui, 22.0f, 1);
            ch |= km_ui_slider(&surf->ui, "nd_cr", "Red", &nd->color[0], 0.0f, 1.0f);
            ch |= km_ui_slider(&surf->ui, "nd_cg", "Green", &nd->color[1], 0.0f, 1.0f);
            ch |= km_ui_slider(&surf->ui, "nd_cb", "Blue", &nd->color[2], 0.0f, 1.0f);
        } else if (nd->kind == SUMMA_TEX_NODE_HEIGHT_TO_NORMAL) {
            km_ui_row(&surf->ui, 22.0f, 1);
            ch |= km_ui_slider(&surf->ui, "nd_str", "Strength", &nd->param_a, 0.2f, 10.0f);
            if (km_ui_button(&surf->ui, "nd_scharr", nd->use_scharr ? "Filter: Scharr" : "Filter: Sobel")) {
                nd->use_scharr = !nd->use_scharr;
                ch             = true;
            }
        } else if (nd->kind == SUMMA_TEX_NODE_BLEND) {
            km_ui_row(&surf->ui, 22.0f, 1);
            ch |= km_ui_slider(&surf->ui, "nd_mix", "Mix Amt", &nd->param_a, 0.0f, 1.0f);
            char blbl[24];
            snprintf(blbl, sizeof(blbl), "Op: %s", BLEND_NAMES[(int)nd->blend_op % 5]);
            if (km_ui_button(&surf->ui, "nd_bop", blbl)) {
                nd->blend_op = (SummaTexBlendOp)(((int)nd->blend_op + 1) % 5);
                ch           = true;
            }
        } else if (nd->kind == SUMMA_TEX_NODE_LEVELS) {
            km_ui_row(&surf->ui, 22.0f, 1);
            ch |= km_ui_slider(&surf->ui, "nd_lo", "In Low", &nd->param_a, 0.0f, 0.9f);
            ch |= km_ui_slider(&surf->ui, "nd_hi", "In High", &nd->param_b, 0.1f, 1.0f);
            ch |= km_ui_slider(&surf->ui, "nd_gam", "Gamma", &nd->param_c, 0.2f, 3.0f);
        } else if (nd->kind == SUMMA_TEX_NODE_COLOR_RAMP && nd->stop_count > 0u) {
            uint32_t last = nd->stop_count - 1u;
            km_ui_row(&surf->ui, 22.0f, 1);
            ch |= km_ui_slider(&surf->ui, "nd_s0r", "Lo Tint R", &nd->stops[0].r, 0.0f, 1.0f);
            ch |= km_ui_slider(&surf->ui, "nd_s1r", "Hi Tint R", &nd->stops[last].r, 0.0f, 1.0f);
            ch |= km_ui_slider(&surf->ui, "nd_s1g", "Hi Tint G", &nd->stops[last].g, 0.0f, 1.0f);
            ch |= km_ui_slider(&surf->ui, "nd_s1b", "Hi Tint B", &nd->stops[last].b, 0.0f, 1.0f);
        } else {
            km_ui_row(&surf->ui, 22.0f, 1);
            ch |= km_ui_slider(&surf->ui, "nd_scale", "Scale", &nd->scale, 1.0f, 16.0f);
            ch |= km_ui_slider(&surf->ui, "nd_detail", "Detail", &nd->detail, 1.0f, 6.0f);
            ch |= km_ui_slider(&surf->ui, "nd_pa", "Param A", &nd->param_a, 0.0f, 6.0f);
            ch |= km_ui_slider(&surf->ui, "nd_pb", "Param B", &nd->param_b, 0.0f, 2.0f);
        }

        if (ch || pch) {
            summa_texture_mark_dirty(&st->graph, st->selected_node);
            st->dirty_bake    = true;
            st->dirty_publish = true;
            st->lit_dirty     = true;
        }
    } else if (pch) {
        st->dirty_bake    = true;
        st->dirty_publish = true;
        st->lit_dirty     = true;
    }

    km_ui_end_scroll(&surf->ui);
    km_ui_end_panel(&surf->ui);

    /* Center Node Graph view (clipped + pan/zoom/node-drag) */
    float mx       = (float)surf->input.mouse_x;
    float my       = (float)surf->input.mouse_y;
    bool  in_graph = mx >= graph_r.x && mx < graph_r.x + graph_r.w && my >= graph_r.y && my < graph_r.y + graph_r.h;
    float gz       = st->graph_zoom > 0.15f ? st->graph_zoom : 0.8f;
    float gzy      = st->graph_zoom_y > 0.2f ? st->graph_zoom_y : 0.9f;
    float nw       = 88.0f * (gz < 0.72f ? 0.72f : gz);
    float nh       = 34.0f * (gzy < 0.78f ? 0.78f : gzy);

    if (in_graph && surf->input.scroll_y != 0.0f) {
        st->graph_zoom += surf->input.scroll_y * 0.08f;
        st->graph_zoom_y += surf->input.scroll_y * 0.08f;
        if (st->graph_zoom < 0.20f)
            st->graph_zoom = 0.20f;
        if (st->graph_zoom > 1.6f)
            st->graph_zoom = 1.6f;
        if (st->graph_zoom_y < 0.45f)
            st->graph_zoom_y = 0.45f;
        if (st->graph_zoom_y > 1.6f)
            st->graph_zoom_y = 1.6f;
        gz  = st->graph_zoom;
        gzy = st->graph_zoom_y;
    }

    if (in_graph && (surf->input.mouse_pressed[1] || surf->input.mouse_pressed[2])) {
        st->panning_graph = true;
        st->drag_mx       = mx;
        st->drag_my       = my;
    }
    if (st->panning_graph) {
        if (surf->input.mouse_down[1] || surf->input.mouse_down[2]) {
            st->graph_pan_x += (mx - st->drag_mx) / gz;
            st->graph_pan_y += (my - st->drag_my) / gzy;
            st->drag_mx = mx;
            st->drag_my = my;
        } else {
            st->panning_graph = false;
        }
    }

    km_draw_rect(&surf->dl, graph_r, km_color_rgb(13, 15, 20));
    km_draw_rect_lines(&surf->dl, graph_r, 1.0f, km_color_rgb(56, 66, 86));
    km_draw_push_clip(&surf->dl, graph_r);

    for (size_t i = 0; i < st->graph.node_count; ++i) {
        const SummaTexNode* nd = &st->graph.nodes[i];
        if (!nd->active)
            continue;
        float bx = graph_r.x + (nd->pos_x + st->graph_pan_x) * gz;
        float by = graph_r.y + (nd->pos_y + st->graph_pan_y) * gzy;
        for (int s = 0; s < 2; ++s) {
            int32_t in_id = nd->inputs[s];
            if (in_id >= 0 && (size_t)in_id < st->graph.node_count && st->graph.nodes[in_id].active) {
                const SummaTexNode* src = &st->graph.nodes[in_id];
                float               sx  = graph_r.x + (src->pos_x + st->graph_pan_x) * gz + nw;
                float               sy  = graph_r.y + (src->pos_y + st->graph_pan_y) * gzy + nh * 0.5f;
                km_draw_line(&surf->dl, sx, sy, bx, by + nh * 0.5f, 1.5f, km_color_rgb(120, 175, 240));
            }
        }
    }
    for (size_t i = 0; i < st->graph.node_count; ++i) {
        SummaTexNode* nd = &st->graph.nodes[i];
        if (!nd->active)
            continue;
        float  bx  = graph_r.x + (nd->pos_x + st->graph_pan_x) * gz;
        float  by  = graph_r.y + (nd->pos_y + st->graph_pan_y) * gzy;
        KmRect nr  = {bx, by, nw, nh};
        bool   sel = (int32_t)i == st->selected_node;
        km_draw_rect(&surf->dl, nr, sel ? km_color_rgb(48, 78, 122) : km_color_rgb(28, 33, 44));
        km_draw_rect_lines(&surf->dl, nr, 1.0f, sel ? km_color_rgb(120, 210, 255) : km_color_rgb(76, 86, 108));
        km_draw_push_clip(&surf->dl, (KmRect){nr.x + 2.0f, nr.y + 2.0f, nr.w - 4.0f, nr.h - 4.0f});
        km_draw_text(&surf->dl, nd->name, nr.x + 4.0f, nr.y + (nh - 14.0f) * 0.5f, 1.0f, km_color_rgb(230, 236, 244));
        km_draw_pop_clip(&surf->dl);
        if (in_graph && surf->input.mouse_pressed[0] && mx >= nr.x && mx < nr.x + nr.w && my >= nr.y &&
            my < nr.y + nr.h) {
            st->selected_node = (int32_t)i;
            st->drag_node     = (int32_t)i;
            st->drag_mx       = mx;
            st->drag_my       = my;
        }
    }
    if (st->drag_node >= 0 && (size_t)st->drag_node < st->graph.node_count) {
        if (surf->input.mouse_down[0]) {
            st->graph.nodes[st->drag_node].pos_x += (mx - st->drag_mx) / gz;
            st->graph.nodes[st->drag_node].pos_y += (my - st->drag_my) / gzy;
            st->drag_mx = mx;
            st->drag_my = my;
        } else {
            st->drag_node = -1;
        }
    }
    km_draw_pop_clip(&surf->dl);

    if (st->dirty_bake) {
        tex_rebuild_preview_bake(st);
        st->dirty_bake = false;
        st->lit_dirty  = false;
    }

    /* Right panel: 2D channel / 3x3 seamless check + Interactive Lit 3D PBR preview */
    km_draw_rect(&surf->dl, prev_r, km_color_rgb(14, 17, 23));
    km_draw_rect_lines(&surf->dl, prev_r, 1.0f, km_color_rgb(56, 66, 86));
    float side  = prev_r.w - 16.0f;
    float cap_h = 18.0f;
    if (side > (prev_r.h - 24.0f - cap_h * 2.0f) * 0.48f)
        side = (prev_r.h - 24.0f - cap_h * 2.0f) * 0.48f;
    if (side < 32.0f)
        side = 32.0f;
    KmRect r2d = {prev_r.x + (prev_r.w - side) * 0.5f, prev_r.y + cap_h + 6.0f, side, side};
    KmRect r3d = {prev_r.x + (prev_r.w - side) * 0.5f, r2d.y + side + cap_h + 10.0f, side, side};

    char c2d[32], c3d[32];
    snprintf(c2d, sizeof(c2d), "2D Map: %s", CH_SHORT[(int)st->active_channel % SUMMA_TEX_CH_COUNT]);
    snprintf(c3d, sizeof(c3d), "3D Lit: %s", PRIM_NAMES[(int)st->preview_prim % 4]);
    km_draw_text(&surf->dl, c2d, r2d.x, prev_r.y + 4.0f, 1.0f, km_color_rgb(176, 194, 224));
    km_draw_text(&surf->dl, c3d, r3d.x, r2d.y + side + 10.0f, 1.0f, km_color_rgb(176, 194, 224));

    /* Seamless wrap paint stroke with interpolation when dragging inside 2D view */
    bool in_2d = mx >= r2d.x && mx < r2d.x + r2d.w && my >= r2d.y && my < r2d.y + r2d.h;
    if (surf->input.mouse_down[0] && (in_2d || st->painting_2d)) {
        float u = (mx - r2d.x) / r2d.w;
        float v = (my - r2d.y) / r2d.h;
        if (u < 0.0f)
            u = 0.0f;
        if (u > 1.0f)
            u = 1.0f;
        if (v < 0.0f)
            v = 0.0f;
        if (v > 1.0f)
            v = 1.0f;
        if (st->show_3x3) {
            u *= 3.0f;
            v *= 3.0f;
        }
        int     ci    = st->paint_color_idx % 5;
        bool    erase = (ci == 4);
        uint8_t pr    = PAINT_RGB[ci][0];
        uint8_t pg    = PAINT_RGB[ci][1];
        uint8_t pb    = PAINT_RGB[ci][2];
        if (!st->painting_2d) {
            st->last_paint_u = u;
            st->last_paint_v = v;
        }
        float du    = u - st->last_paint_u;
        float dv    = v - st->last_paint_v;
        int   steps = (int)(sqrtf(du * du + dv * dv) / (st->paint_radius * 0.35f)) + 1;
        if (steps > 24)
            steps = 24;
        for (int s = 1; s <= steps; ++s) {
            float t = (float)s / (float)steps;
            summa_texture_paint_dab(&st->graph,
                                    st->last_paint_u + du * t,
                                    st->last_paint_v + dv * t,
                                    st->paint_radius,
                                    pr,
                                    pg,
                                    pb,
                                    220u,
                                    erase);
        }
        st->last_paint_u  = u;
        st->last_paint_v  = v;
        st->painting_2d   = true;
        st->dirty_bake    = true;
        st->dirty_publish = true;
    } else {
        st->painting_2d = false;
    }

    /* Interactive drag-orbit on 3D Lit preview */
    bool in_3d = mx >= r3d.x && mx < r3d.x + r3d.w && my >= r3d.y && my < r3d.y + r3d.h;
    if (in_3d && surf->input.mouse_pressed[0]) {
        st->dragging_3d = true;
        st->drag_mx     = mx;
        st->drag_my     = my;
    }
    if (st->dragging_3d) {
        if (surf->input.mouse_down[0]) {
            if (mx != st->drag_mx || my != st->drag_my) {
                st->yaw += (mx - st->drag_mx) * 0.02f;
                st->pitch += (my - st->drag_my) * 0.02f;
                if (st->pitch > 1.2f)
                    st->pitch = 1.2f;
                if (st->pitch < -1.2f)
                    st->pitch = -1.2f;
                st->drag_mx   = mx;
                st->drag_my   = my;
                st->lit_dirty = true;
            }
        } else {
            st->dragging_3d = false;
        }
    }

    if (st->show_3x3 && st->t3x3_rgba) {
        KmTextureId t = km_pane_surface_stage_texture_rgba8(
            surf, &st->t3x3_tex, 96u * 3u, 96u * 3u, KM_FILTER_LINEAR, st->t3x3_rgba);
        km_draw_texture_rect(&surf->dl, t, r2d, km_color_rgb(255, 255, 255));
    } else if (st->preview_bake.channels[st->active_channel]) {
        KmTextureId t = km_pane_surface_stage_texture_rgba8(surf,
                                                            &st->ch_tex,
                                                            st->preview_bake.width,
                                                            st->preview_bake.height,
                                                            KM_FILTER_LINEAR,
                                                            st->preview_bake.channels[st->active_channel]);
        km_draw_texture_rect(&surf->dl, t, r2d, km_color_rgb(255, 255, 255));
    }
    km_draw_rect_lines(&surf->dl, r2d, 1.0f, km_color_rgb(68, 80, 104));

    if (st->lit_rgba && (st->lit_dirty || st->lit_tex == 0u)) {
        summa_texture_render_lit_preview(
            &st->preview_bake, st->preview_prim, st->yaw, st->pitch, st->lit_w, st->lit_h, st->lit_rgba);
        km_pane_surface_stage_texture_rgba8(surf, &st->lit_tex, st->lit_w, st->lit_h, KM_FILTER_LINEAR, st->lit_rgba);
        st->lit_dirty = false;
    }
    if (st->lit_tex != 0u) {
        km_draw_texture_rect(&surf->dl, st->lit_tex, r3d, km_color_rgb(255, 255, 255));
        km_draw_rect_lines(&surf->dl, r3d, 1.0f, km_color_rgb(68, 80, 104));
    }

    if (st->dirty_publish && st->preview_bake.channels[SUMMA_TEX_CH_ALBEDO]) {
        st->dirty_publish = false;
        st->asset_version++;
        /* Publish raw [u32 magic=0x54585042, u32 w, u32 h, albedo RGBA8] for Modeler/Scene hot-reload */
        uint32_t w   = st->preview_bake.width;
        uint32_t h   = st->preview_bake.height;
        size_t   psz = 12u + (size_t)w * h * 4u;
        uint8_t* pkg = malloc(psz);
        if (pkg) {
            uint32_t hdr[3] = {0x54585042u, w, h};
            memcpy(pkg, hdr, 12u);
            memcpy(pkg + 12u, st->preview_bake.channels[SUMMA_TEX_CH_ALBEDO], (size_t)w * h * 4u);
            km_pane_surface_stage_asset_publish(
                surf, "texture", st->file_path, st->asset_version, pkg, psz, summa_texture_free_ptr);
        }
    }

    snprintf(surf->status_line,
             sizeof(surf->status_line),
             "texture %zu nodes | ch=%.20s | %.160s",
             st->graph.node_count,
             summa_texture_channel_name(st->active_channel),
             st->file_path);
}

/* ── Scheme Library: (summa texture kernel) ──────────────────────────────── */

static bool
tex_scm_set_preset(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    (void)err;
    (void)cap;
    TextureKernelState* st = ud;
    if (!st) {
        *out = km_host_bool(false);
        return true;
    }
    const char* name = (argc > 0u && argv[0].kind == KM_HOST_STRING) ? argv[0].as.string : "stone";
    if (strcmp(name, "metal") == 0)
        summa_texture_load_preset_metal_plates(&st->graph);
    else
        summa_texture_load_preset_stone(&st->graph);
    st->dirty_bake    = true;
    st->dirty_publish = true;
    st->lit_dirty     = true;
    st->graph_fitted  = false;
    *out              = km_host_bool(true);
    return true;
}

static bool
tex_scm_set_param(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    TextureKernelState* st = ud;
    if (!st || argc < 3u || argv[0].kind != KM_HOST_INT || argv[1].kind != KM_HOST_STRING) {
        snprintf(err, cap, "texture-set-param! expects (node-idx param val)");
        return false;
    }
    int64_t nid = argv[0].as.integer;
    if (nid < 0 || (size_t)nid >= st->graph.node_count) {
        *out = km_host_bool(false);
        return true;
    }
    double        v = argv[2].kind == KM_HOST_FLOAT ? argv[2].as.floating
                                                    : (argv[2].kind == KM_HOST_INT ? (double)argv[2].as.integer : 0.0);
    SummaTexNode* nd = &st->graph.nodes[nid];
    if (strcmp(argv[1].as.string, "scale") == 0)
        nd->scale = (float)v;
    else if (strcmp(argv[1].as.string, "detail") == 0)
        nd->detail = (float)v;
    else if (strcmp(argv[1].as.string, "param_a") == 0)
        nd->param_a = (float)v;
    summa_texture_mark_dirty(&st->graph, (int32_t)nid);
    st->dirty_bake    = true;
    st->dirty_publish = true;
    *out              = km_host_bool(true);
    return true;
}

static bool tex_scm_bake_png(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    TextureKernelState* st = ud;
    if (!st || argc < 3u || argv[0].kind != KM_HOST_INT || argv[1].kind != KM_HOST_INT ||
        argv[2].kind != KM_HOST_STRING) {
        snprintf(err, cap, "texture-bake-png! expects (channel-idx res path)");
        return false;
    }
    *out = km_host_bool(texture_kernel_export_png(
        st, (SummaTexChannel)argv[0].as.integer, (uint32_t)argv[1].as.integer, argv[2].as.string));
    return true;
}

bool texture_kernel_register_scheme(KmCartridge* cart, void* state_or_null, char* err_buf, size_t err_cap) {
    (void)err_buf;
    (void)err_cap;
    static const char* const LIB[3]    = {"summa", "texture", "kernel"};
    const KmHostNativeEntry  entries[] = {
        {"texture-set-preset!", tex_scm_set_preset, state_or_null},
        {"texture-set-param!", tex_scm_set_param, state_or_null},
        {"texture-bake-png!", tex_scm_bake_png, state_or_null},
    };
    return km_cartridge_register_library(cart, LIB, 3u, entries, sizeof(entries) / sizeof(entries[0]));
}

/* ── MCP Tools: texture namespace ────────────────────────────────────────── */

static bool tex_mcp_info(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    TextureKernelState* st = ud;
    *is_err                = false;
    snprintf(out,
             cap,
             "nodes=%zu albedo_node=%d normal_node=%d rough_node=%d path=%s",
             st->graph.node_count,
             st->graph.outputs[SUMMA_TEX_CH_ALBEDO],
             st->graph.outputs[SUMMA_TEX_CH_NORMAL],
             st->graph.outputs[SUMMA_TEX_CH_ROUGHNESS],
             st->file_path);
    return true;
}

static bool tex_mcp_set_preset(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    TextureKernelState* st   = ud;
    const char*         name = km_mcp_arg_str(args, "preset");
    if (name && strcmp(name, "metal") == 0)
        summa_texture_load_preset_metal_plates(&st->graph);
    else
        summa_texture_load_preset_stone(&st->graph);
    st->dirty_bake    = true;
    st->dirty_publish = true;
    st->lit_dirty     = true;
    st->graph_fitted  = false;
    *is_err           = false;
    snprintf(out, cap, "loaded preset %s nodes=%zu", name ? name : "stone", st->graph.node_count);
    return true;
}

static bool tex_mcp_set_param(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    TextureKernelState* st  = ud;
    int64_t             nid = 0;
    double              val = 1.0;
    const char*         key = km_mcp_arg_str(args, "param");
    if (!key || !km_mcp_arg_i64(args, "node", &nid) || !km_mcp_arg_f64(args, "value", &val) || nid < 0 ||
        (size_t)nid >= st->graph.node_count) {
        *is_err = true;
        snprintf(out, cap, "requires valid node, param, value");
        return true;
    }
    SummaTexNode* nd = &st->graph.nodes[nid];
    if (strcmp(key, "scale") == 0)
        nd->scale = (float)val;
    else if (strcmp(key, "detail") == 0)
        nd->detail = (float)val;
    else if (strcmp(key, "param_a") == 0)
        nd->param_a = (float)val;
    else if (strcmp(key, "param_b") == 0)
        nd->param_b = (float)val;
    summa_texture_mark_dirty(&st->graph, (int32_t)nid);
    st->dirty_bake    = true;
    st->dirty_publish = true;
    *is_err           = false;
    snprintf(out, cap, "node %lld %s=%.3f", (long long)nid, key, val);
    return true;
}

static bool tex_mcp_paint_dab(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    TextureKernelState* st = ud;
    double              u = 0.5, v = 0.5, rad = 0.08;
    int64_t             r = 255, g = 200, b = 120, a = 255;
    km_mcp_arg_f64(args, "u", &u);
    km_mcp_arg_f64(args, "v", &v);
    km_mcp_arg_f64(args, "radius", &rad);
    km_mcp_arg_i64(args, "r", &r);
    km_mcp_arg_i64(args, "g", &g);
    km_mcp_arg_i64(args, "b", &b);
    km_mcp_arg_i64(args, "a", &a);
    summa_texture_paint_dab(
        &st->graph, (float)u, (float)v, (float)rad, (uint8_t)r, (uint8_t)g, (uint8_t)b, (uint8_t)a, false);
    st->dirty_bake    = true;
    st->dirty_publish = true;
    *is_err           = false;
    snprintf(out, cap, "painted dab at (%.2f,%.2f)", u, v);
    return true;
}

static bool tex_mcp_bake_png(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    TextureKernelState* st   = ud;
    const char*         path = km_mcp_arg_str(args, "path");
    int64_t             ch = 0, res = 256;
    km_mcp_arg_i64(args, "channel", &ch);
    km_mcp_arg_i64(args, "resolution", &res);
    if (!path || !texture_kernel_export_png(st, (SummaTexChannel)ch, (uint32_t)res, path)) {
        *is_err = true;
        snprintf(out, cap, "bake png failed");
        return true;
    }
    *is_err = false;
    snprintf(out, cap, "baked %lldx%lld channel=%lld -> %.255s", (long long)res, (long long)res, (long long)ch, path);
    return true;
}

static bool tex_mcp_save_dron(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    TextureKernelState* st       = ud;
    const char*         path     = km_mcp_arg_str(args, "path");
    char                err[128] = {0};
    bool                ok       = tex_save_file(st, path, err, sizeof(err));
    *is_err                      = !ok;
    snprintf(out, cap, ok ? "saved %.255s" : "%s", ok ? st->file_path : err);
    return true;
}

static bool tex_mcp_add_node(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    TextureKernelState* st   = ud;
    int64_t             kind = 0;
    km_mcp_arg_i64(args, "kind", &kind);
    const char* name = km_mcp_arg_str(args, "name");
    double      x = 80.0, y = 80.0;
    km_mcp_arg_f64(args, "x", &x);
    km_mcp_arg_f64(args, "y", &y);
    int32_t nid = summa_texture_add_node(&st->graph, (SummaTexNodeKind)kind, name, (float)x, (float)y);
    *is_err     = nid < 0;
    snprintf(out, cap, nid >= 0 ? "added node=%d" : "max nodes reached", nid);
    return true;
}

static bool tex_mcp_connect(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    TextureKernelState* st   = ud;
    int64_t             from = -1, to = -1, slot = 0;
    if (!km_mcp_arg_i64(args, "from", &from) || !km_mcp_arg_i64(args, "to", &to)) {
        *is_err = true;
        snprintf(out, cap, "requires integer 'from' and 'to'");
        return true;
    }
    km_mcp_arg_i64(args, "slot", &slot);
    bool ok           = summa_texture_connect(&st->graph, (int32_t)from, (int32_t)to, (uint32_t)(slot ? 1u : 0u));
    st->dirty_bake    = true;
    st->dirty_publish = true;
    *is_err           = !ok;
    snprintf(out,
             cap,
             ok ? "connected %lld -> %lld[%lld]" : "connect failed",
             (long long)from,
             (long long)to,
             (long long)slot);
    return true;
}

static bool tex_mcp_load_dron(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    TextureKernelState* st       = ud;
    const char*         path     = km_mcp_arg_str(args, "path");
    char                err[128] = {0};
    bool                ok       = tex_open_file(st, path, err, sizeof(err));
    *is_err                      = !ok;
    snprintf(out, cap, ok ? "loaded %.255s" : "%s", ok ? st->file_path : err);
    return true;
}

void texture_kernel_register_mcp(KmMcpServer* srv, void* state, const char* prefix) {
    if (!srv || !state)
        return;
    const char* pfx = (prefix && *prefix) ? prefix : "texture";
    struct {
        const char* sub;
        const char* desc;
        const char* schema;
        KmMcpToolFn fn;
    } const TOOLS[] = {
        {"info", "Inspect procedural texture graph channels and nodes.", "{\"type\":\"object\"}", tex_mcp_info},
        {"set_preset",
         "Load a PBR preset ('stone' or 'metal').",
         "{\"type\":\"object\",\"properties\":{\"preset\":{\"type\":\"string\"}}}",
         tex_mcp_set_preset},
        {"add_node",
         "Add a procedural generator/filter node.",
         "{\"type\":\"object\",\"properties\":{\"kind\":{\"type\":\"integer\"},\"name\":{\"type\":\"string\"}}}",
         tex_mcp_add_node},
        {"connect",
         "Connect output of 'from' node into 'to' input slot (0 or 1).",
         "{\"type\":\"object\",\"properties\":{\"from\":{\"type\":\"integer\"},\"to\":{\"type\":\"integer\"},\"slot\":"
         "{\"type\":\"integer\"}}}",
         tex_mcp_connect},
        {"set_param",
         "Update scale/detail/param_a/param_b on a node and mark dependents dirty.",
         "{\"type\":\"object\",\"properties\":{\"node\":{\"type\":\"integer\"},\"param\":{\"type\":\"string\"},"
         "\"value\":{\"type\":\"number\"}}}",
         tex_mcp_set_param},
        {"paint_dab",
         "Paint a seamless wrap-around dab onto the texture paint layer.",
         "{\"type\":\"object\",\"properties\":{\"u\":{\"type\":\"number\"},\"v\":{\"type\":\"number\"},\"radius\":{"
         "\"type\":\"number\"},\"r\":{\"type\":\"integer\"},\"g\":{\"type\":\"integer\"},\"b\":{\"type\":\"integer\"}}"
         "}",
         tex_mcp_paint_dab},
        {"bake_png",
         "Bake a PBR channel (256..2048) to PNG.",
         "{\"type\":\"object\",\"properties\":{\"channel\":{\"type\":\"integer\"},\"resolution\":{\"type\":"
         "\"integer\"},\"path\":{\"type\":\"string\"}}}",
         tex_mcp_bake_png},
        {"save_dron",
         "Save graph + paint layer to .tex.dron.",
         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}",
         tex_mcp_save_dron},
        {"load_dron",
         "Load graph + paint layer from .tex.dron.",
         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}",
         tex_mcp_load_dron},
    };
    for (size_t i = 0; i < sizeof(TOOLS) / sizeof(TOOLS[0]); ++i) {
        char name[64];
        snprintf(name, sizeof(name), "%.20s/%.40s", pfx, TOOLS[i].sub);
        km_mcp_register_tool(srv, name, TOOLS[i].desc, TOOLS[i].schema, TOOLS[i].fn, state);
    }
}

static const KmAppKernelVTable TEXTURE_VTABLE = {
    .name             = "texture",
    .display_name     = "PBR Texture Lab",
    .extension        = ".tex.dron",
    .thread_policy    = KM_KERNEL_THREAD_PARALLEL,
    .create           = tex_create,
    .destroy          = tex_destroy,
    .open_file        = tex_open_file,
    .save_file        = tex_save_file,
    .serialize_dron   = tex_serialize,
    .deserialize_dron = tex_deserialize,
    .tick_and_draw    = tex_tick_and_draw,
    .on_asset_event   = nullptr,
    .register_mcp     = texture_kernel_register_mcp,
    .register_scheme  = texture_kernel_register_scheme,
};

const KmAppKernelVTable* texture_kernel_vtable(void) {
    return &TEXTURE_VTABLE;
}
