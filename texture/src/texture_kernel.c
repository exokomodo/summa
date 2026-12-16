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
    return tok && km_cancel_token_is_cancelled(tok, 0u) ? false : false;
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
    st->selected_node  = 2;
    st->active_channel = SUMMA_TEX_CH_ALBEDO;
    st->preview_prim   = SUMMA_TEX_PRIM_SPHERE;
    st->yaw            = 0.35f;
    st->pitch          = 0.25f;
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

    st->yaw += dt * 0.25f;

    KmRect vp = surf->viewport;
    km_draw_rect(&surf->dl, vp, km_color_rgb(17, 20, 26));
    float left_w = vp.w * 0.34f;
    if (left_w < 210.0f)
        left_w = vp.w * 0.4f;
    float  mid_w   = (vp.w - left_w) * 0.55f;
    KmRect ctrl_r  = {vp.x + 6.0f, vp.y + 6.0f, left_w - 8.0f, vp.h - 12.0f};
    KmRect graph_r = {vp.x + left_w + 2.0f, vp.y + 6.0f, mid_w - 6.0f, vp.h - 12.0f};
    KmRect prev_r  = {vp.x + left_w + mid_w, vp.y + 6.0f, vp.w - left_w - mid_w - 6.0f, vp.h - 12.0f};

    km_ui_begin_panel(&surf->ui, "PBR Material Graph", ctrl_r);
    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "pre_stone", "Stone Cobble")) {
        summa_texture_load_preset_stone(&st->graph);
        st->selected_node = 2;
        st->dirty_bake    = true;
        st->dirty_publish = true;
    }
    if (km_ui_button(&surf->ui, "pre_metal", "Metal Plates")) {
        summa_texture_load_preset_metal_plates(&st->graph);
        st->selected_node = 2;
        st->dirty_bake    = true;
        st->dirty_publish = true;
    }

    km_ui_row(&surf->ui, 22.0f, 4);
    static const char* const CH_SHORT[SUMMA_TEX_CH_COUNT] = {"Alb", "Hgt", "Nrm", "Rgh", "Met", "AO", "Emi"};
    for (int c = 0; c < SUMMA_TEX_CH_COUNT; ++c) {
        char lbl[16];
        snprintf(lbl, sizeof(lbl), "%s%s", (int)st->active_channel == c ? "*" : "", CH_SHORT[c]);
        if (km_ui_button(&surf->ui, CH_SHORT[c], lbl)) {
            st->active_channel = (SummaTexChannel)c;
            st->dirty_bake     = true;
        }
    }

    km_ui_row(&surf->ui, 22.0f, 2);
    if (km_ui_button(&surf->ui, "view_3x3", st->show_3x3 ? "View: 3x3" : "View: 1x1"))
        st->show_3x3 = !st->show_3x3;
    if (km_ui_button(&surf->ui, "prim_next", "Cycle 3D"))
        st->preview_prim = (SummaTexPreviewPrimitive)(((int)st->preview_prim + 1) % 4);

    if (st->selected_node >= 0 && (size_t)st->selected_node < st->graph.node_count) {
        SummaTexNode* nd = &st->graph.nodes[st->selected_node];
        bool          ch = false;
        km_ui_row(&surf->ui, 22.0f, 1);
        km_ui_begin_scroll(
            &surf->ui, "tex_nd_params", ctrl_r.h - 160.0f > 80.0f ? ctrl_r.h - 160.0f : 80.0f, &st->scroll_y);
        km_ui_row(&surf->ui, 22.0f, 1);
        ch |= km_ui_slider(&surf->ui, "nd_scale", "Scale", &nd->scale, 1.0f, 16.0f);
        ch |= km_ui_slider(&surf->ui, "nd_detail", "Detail", &nd->detail, 1.0f, 6.0f);
        ch |= km_ui_slider(&surf->ui, "nd_pa", "Param A", &nd->param_a, 0.0f, 6.0f);
        ch |= km_ui_slider(&surf->ui, "nd_pb", "Param B", &nd->param_b, 0.0f, 2.0f);
        ch |= km_ui_slider(&surf->ui, "nd_paint_op", "Paint Opacity", &st->graph.paint_opacity, 0.0f, 1.0f);
        km_ui_end_scroll(&surf->ui);
        if (ch) {
            summa_texture_mark_dirty(&st->graph, st->selected_node);
            st->dirty_bake    = true;
            st->dirty_publish = true;
        }
    }
    km_ui_end_panel(&surf->ui);

    /* Node Graph view */
    km_draw_rect(&surf->dl, graph_r, km_color_rgb(13, 15, 20));
    km_draw_rect_lines(&surf->dl, graph_r, 1.0f, km_color_rgb(56, 66, 86));
    for (size_t i = 0; i < st->graph.node_count; ++i) {
        const SummaTexNode* nd = &st->graph.nodes[i];
        if (!nd->active)
            continue;
        float bx = graph_r.x + 14.0f + nd->pos_x * 0.45f;
        float by = graph_r.y + 18.0f + nd->pos_y * 0.72f;
        for (int s = 0; s < 2; ++s) {
            int32_t in_id = nd->inputs[s];
            if (in_id >= 0 && (size_t)in_id < st->graph.node_count) {
                const SummaTexNode* src = &st->graph.nodes[in_id];
                float               sx  = graph_r.x + 14.0f + src->pos_x * 0.45f + 84.0f;
                float               sy  = graph_r.y + 18.0f + src->pos_y * 0.72f + 18.0f;
                km_draw_line(&surf->dl, sx, sy, bx, by + 18.0f, 1.5f, km_color_rgb(120, 175, 240));
            }
        }
        KmRect nr  = {bx, by, 84.0f, 36.0f};
        bool   sel = (int32_t)i == st->selected_node;
        km_draw_rect(&surf->dl, nr, sel ? km_color_rgb(48, 78, 122) : km_color_rgb(28, 33, 44));
        km_draw_rect_lines(&surf->dl, nr, 1.0f, sel ? km_color_rgb(120, 210, 255) : km_color_rgb(76, 86, 108));
        km_draw_text(&surf->dl, nd->name, nr.x + 4.0f, nr.y + 10.0f, 1.0f, km_color_rgb(230, 236, 244));
        if (surf->input.mouse_pressed[0] && surf->input.mouse_x >= nr.x && surf->input.mouse_x < nr.x + nr.w &&
            surf->input.mouse_y >= nr.y && surf->input.mouse_y < nr.y + nr.h) {
            st->selected_node = (int32_t)i;
        }
    }

    if (st->dirty_bake) {
        tex_rebuild_preview_bake(st);
        st->dirty_bake = false;
    }

    /* Right panel: 2D channel / 3x3 seamless check + Lit 3D PBR preview */
    km_draw_rect(&surf->dl, prev_r, km_color_rgb(14, 17, 23));
    km_draw_rect_lines(&surf->dl, prev_r, 1.0f, km_color_rgb(56, 66, 86));
    float side = prev_r.w - 16.0f;
    if (side > (prev_r.h - 24.0f) * 0.48f)
        side = (prev_r.h - 24.0f) * 0.48f;
    if (side < 32.0f)
        side = 32.0f;
    KmRect r2d = {prev_r.x + (prev_r.w - side) * 0.5f, prev_r.y + 10.0f, side, side};
    KmRect r3d = {prev_r.x + (prev_r.w - side) * 0.5f, prev_r.y + 20.0f + side, side, side};

    /* Seamless wrap paint dab when dragging inside 2D view */
    float mx = (float)surf->input.mouse_x, my = (float)surf->input.mouse_y;
    if (surf->input.mouse_down[0] && mx >= r2d.x && mx < r2d.x + r2d.w && my >= r2d.y && my < r2d.y + r2d.h) {
        float u = (mx - r2d.x) / r2d.w;
        float v = (my - r2d.y) / r2d.h;
        if (st->show_3x3) {
            u *= 3.0f;
            v *= 3.0f;
        }
        summa_texture_paint_dab(&st->graph, u, v, 0.05f, 220u, 150u, 60u, 220u, false);
        st->dirty_bake    = true;
        st->dirty_publish = true;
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

    if (st->lit_rgba) {
        summa_texture_render_lit_preview(
            &st->preview_bake, st->preview_prim, st->yaw, st->pitch, st->lit_w, st->lit_h, st->lit_rgba);
        KmTextureId lt = km_pane_surface_stage_texture_rgba8(
            surf, &st->lit_tex, st->lit_w, st->lit_h, KM_FILTER_LINEAR, st->lit_rgba);
        km_draw_texture_rect(&surf->dl, lt, r3d, km_color_rgb(255, 255, 255));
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
