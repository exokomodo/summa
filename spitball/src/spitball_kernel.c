#include <math.h>
#include <spitball/spitball_kernel.h>
#include <spitball/spitball_scheme.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/dron/dron.h>

enum {
    SPIT_MAX_VIS_BODIES = 128,
};

typedef enum {
    SPIT_VIS_SPHERE = 0,
    SPIT_VIS_BOX    = 1,
    SPIT_VIS_HULL   = 2,
} SpitVisKind;

typedef struct {
    bool                active;
    SpitVisKind         kind;
    SummaSpitballBodyId id;
    float               radius;
    SummaSpitballVec3   extents;
    uint8_t             r, g, b;
} SpitVisBody;

struct SpitballKernelState {
    SummaSpitballWorld*    world;
    SpitVisBody            bodies[SPIT_MAX_VIS_BODIES];
    size_t                 body_count;
    bool                   playing;
    float                  yaw;
    float                  gravity_y;
    uint64_t               step_count;
    char                   file_path[512];
    SpitballSchemeContext* scheme_ctx;
};

static void spit_seed_demo_scene(SpitballKernelState* st) {
    if (st->world)
        summa_spitball_world_destroy(st->world);
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    cfg.gravity                  = (SummaSpitballVec3){0.0f, st->gravity_y, 0.0f};
    st->world                    = summa_spitball_world_create(&cfg);
    st->body_count               = 0u;
    memset(st->bodies, 0, sizeof(st->bodies));
    if (!st->world)
        return;

    /* Ground floor box */
    SummaSpitballBodyDesc ground = summa_spitball_body_desc_default();
    ground.type                  = SUMMA_SPITBALL_BODY_STATIC;
    ground.shape                 = summa_spitball_shape_box((SummaSpitballVec3){6.0f, 0.3f, 6.0f});
    ground.position              = (SummaSpitballVec3){0.0f, -1.6f, 0.0f};
    ground.restitution           = 0.5f;
    summa_spitball_world_create_body(st->world, &ground);

    spitball_kernel_spawn_box(st, -0.7f, 0.4f, 0.0f, 0.4f, 0.4f, 0.4f);
    spitball_kernel_spawn_box(st, 0.6f, 1.2f, 0.2f, 0.35f, 0.35f, 0.35f);
    spitball_kernel_spawn_sphere(st, 0.0f, 2.2f, 0.0f, 0.42f);
}

static void* spit_create(KmEngine* host, KmJobSystem* jobs) {
    (void)host;
    (void)jobs;
    SpitballKernelState* st = calloc(1u, sizeof(*st));
    if (!st)
        return nullptr;
    st->playing   = true;
    st->gravity_y = -9.81f;
    st->yaw       = 0.4f;
    snprintf(st->file_path, sizeof(st->file_path), "sandbox.physics.dron");
    spit_seed_demo_scene(st);
    return st;
}

static void spit_destroy(void* ptr) {
    SpitballKernelState* st = ptr;
    if (!st)
        return;
    if (st->scheme_ctx)
        spitball_scheme_context_destroy(st->scheme_ctx);
    if (st->world)
        summa_spitball_world_destroy(st->world);
    free(st);
}

SummaSpitballWorld* spitball_kernel_world(SpitballKernelState* st) {
    return st ? st->world : nullptr;
}

int32_t spitball_kernel_spawn_sphere(SpitballKernelState* st, float x, float y, float z, float r) {
    if (!st || !st->world || st->body_count >= SPIT_MAX_VIS_BODIES)
        return -1;
    SummaSpitballBodyDesc d = summa_spitball_body_desc_default();
    d.type                  = SUMMA_SPITBALL_BODY_DYNAMIC;
    d.shape                 = summa_spitball_shape_sphere(r > 0.05f ? r : 0.35f);
    d.position              = (SummaSpitballVec3){x, y, z};
    d.density               = 1.0f;
    d.restitution           = 0.65f;
    SummaSpitballBodyId id  = summa_spitball_world_create_body(st->world, &d);
    if (!summa_spitball_body_is_valid(st->world, id))
        return -1;
    int32_t idx     = (int32_t)st->body_count++;
    st->bodies[idx] = (SpitVisBody){.active = true,
                                    .kind   = SPIT_VIS_SPHERE,
                                    .id     = id,
                                    .radius = d.shape.as.sphere.radius,
                                    .r      = 110u,
                                    .g      = 210u,
                                    .b      = 250u};
    return idx;
}

int32_t spitball_kernel_spawn_box(SpitballKernelState* st, float x, float y, float z, float hx, float hy, float hz) {
    if (!st || !st->world || st->body_count >= SPIT_MAX_VIS_BODIES)
        return -1;
    SummaSpitballBodyDesc d = summa_spitball_body_desc_default();
    d.type                  = SUMMA_SPITBALL_BODY_DYNAMIC;
    d.shape                 = summa_spitball_shape_box((SummaSpitballVec3){hx, hy, hz});
    d.position              = (SummaSpitballVec3){x, y, z};
    d.density               = 1.0f;
    d.restitution           = 0.45f;
    SummaSpitballBodyId id  = summa_spitball_world_create_body(st->world, &d);
    if (!summa_spitball_body_is_valid(st->world, id))
        return -1;
    int32_t idx     = (int32_t)st->body_count++;
    st->bodies[idx] = (SpitVisBody){
        .active  = true,
        .kind    = SPIT_VIS_BOX,
        .id      = id,
        .extents = d.shape.as.box.half_extents,
        .r       = 245u,
        .g       = 175u,
        .b       = 92u,
    };
    return idx;
}

void spitball_kernel_step(SpitballKernelState* st, float dt) {
    if (!st || !st->world)
        return;
    summa_spitball_world_step(st->world, dt > 0.0f ? dt : (1.0f / 60.0f));
    st->step_count++;
}

void spitball_kernel_reset(SpitballKernelState* st) {
    if (!st)
        return;
    spit_seed_demo_scene(st);
    st->step_count = 0u;
}

static bool spit_serialize(const void* ptr, char** out_text, size_t* out_len) {
    const SpitballKernelState* st = ptr;
    if (!st || !out_text)
        return false;
    SummaDron root = summa_dron_make_map();
    summa_dron_map_set(&root, summa_dron_make_keyword("version"), summa_dron_make_int(1));
    summa_dron_map_set(&root, summa_dron_make_keyword("gravity-y"), summa_dron_make_float(st->gravity_y));
    summa_dron_map_set(&root, summa_dron_make_keyword("playing"), summa_dron_make_bool(st->playing));

    SummaDron bl = summa_dron_make_list();
    for (size_t i = 0; i < st->body_count; ++i) {
        const SpitVisBody* b  = &st->bodies[i];
        SummaSpitballVec3  p  = summa_spitball_body_get_position(st->world, b->id);
        SummaDron          bm = summa_dron_make_map();
        summa_dron_map_set(&bm, summa_dron_make_keyword("kind"), summa_dron_make_int((int64_t)b->kind));
        summa_dron_map_set(&bm, summa_dron_make_keyword("x"), summa_dron_make_float(p.x));
        summa_dron_map_set(&bm, summa_dron_make_keyword("y"), summa_dron_make_float(p.y));
        summa_dron_map_set(&bm, summa_dron_make_keyword("z"), summa_dron_make_float(p.z));
        summa_dron_map_set(&bm, summa_dron_make_keyword("r"), summa_dron_make_float(b->radius));
        summa_dron_map_set(&bm, summa_dron_make_keyword("hx"), summa_dron_make_float(b->extents.x));
        summa_dron_map_set(&bm, summa_dron_make_keyword("hy"), summa_dron_make_float(b->extents.y));
        summa_dron_map_set(&bm, summa_dron_make_keyword("hz"), summa_dron_make_float(b->extents.z));
        summa_dron_list_push(&bl, bm);
    }
    summa_dron_map_set(&root, summa_dron_make_keyword("bodies"), bl);

    SummaDron            t   = summa_dron_make_tagged("PhysicsScene", root);
    SummaDronBytesResult res = summa_dron_format_text(&t, true);
    summa_dron_free(&t);
    if (!res.ok)
        return false;
    *out_text = malloc(res.buffer.len + 1u);
    if (!*out_text) {
        summa_dron_buffer_free(&res.buffer);
        return false;
    }
    memcpy(*out_text, res.buffer.data, res.buffer.len);
    (*out_text)[res.buffer.len] = '\0';
    if (out_len)
        *out_len = res.buffer.len;
    summa_dron_buffer_free(&res.buffer);
    return true;
}

static bool spit_deserialize(void* ptr, const char* text, char* err_buf, size_t err_cap) {
    SpitballKernelState* st = ptr;
    if (!st || !text)
        return false;
    SummaDronResult parsed = summa_dron_parse_text(text, strlen(text));
    if (!parsed.ok) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "physics parse: %.150s", parsed.error.message);
        summa_dron_free(&parsed.value);
        return false;
    }
    const SummaDron* m = &parsed.value;
    if (m->type == SummaDronTagged && m->as.tagged.inner)
        m = m->as.tagged.inner;
    if (m->type != SummaDronMap) {
        summa_dron_free(&parsed.value);
        return false;
    }
    const SummaDron* gv = summa_dron_map_get_keyword(m, "gravity-y");
    if (gv && (gv->type == SummaDronFloat || gv->type == SummaDronInt))
        st->gravity_y = gv->type == SummaDronFloat ? (float)gv->as.floating : (float)gv->as.integer;
    spit_seed_demo_scene(st);
    const SummaDron* bl = summa_dron_map_get_keyword(m, "bodies");
    if (bl && bl->type == SummaDronList) {
        st->body_count = 0u;
        for (size_t i = 0; i < bl->as.list.len && i < SPIT_MAX_VIS_BODIES; ++i) {
            const SummaDron* bm = &bl->as.list.items[i];
            if (bm->type != SummaDronMap)
                continue;
            const SummaDron* kd = summa_dron_map_get_keyword(bm, "kind");
            const SummaDron* x  = summa_dron_map_get_keyword(bm, "x");
            const SummaDron* y  = summa_dron_map_get_keyword(bm, "y");
            const SummaDron* z  = summa_dron_map_get_keyword(bm, "z");
            float            fx = (x && x->type == SummaDronFloat) ? (float)x->as.floating : 0.0f;
            float            fy = (y && y->type == SummaDronFloat) ? (float)y->as.floating : 1.0f;
            float            fz = (z && z->type == SummaDronFloat) ? (float)z->as.floating : 0.0f;
            if (kd && kd->type == SummaDronInt && kd->as.integer == SPIT_VIS_SPHERE)
                spitball_kernel_spawn_sphere(st, fx, fy, fz, 0.4f);
            else
                spitball_kernel_spawn_box(st, fx, fy, fz, 0.35f, 0.35f, 0.35f);
        }
    }
    summa_dron_free(&parsed.value);
    return true;
}

static bool spit_open_file(void* ptr, const char* path, char* err_buf, size_t err_cap) {
    SpitballKernelState* st = ptr;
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
    if (sz <= 0 || sz > 8L * 1024L * 1024L) {
        fclose(f);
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
    bool ok = spit_deserialize(st, buf, err_buf, err_cap);
    free(buf);
    if (ok)
        snprintf(st->file_path, sizeof(st->file_path), "%.511s", path);
    return ok;
}

static bool spit_save_file(void* ptr, const char* path, char* err_buf, size_t err_cap) {
    SpitballKernelState* st     = ptr;
    const char*          target = (path && *path) ? path : st->file_path;
    char*                txt    = nullptr;
    size_t               len    = 0u;
    if (!spit_serialize(st, &txt, &len)) {
        snprintf(err_buf, err_cap, "serialize failed");
        return false;
    }
    FILE* f = fopen(target, "wb");
    if (!f) {
        free(txt);
        snprintf(err_buf, err_cap, "cannot write %.200s", target);
        return false;
    }
    fwrite(txt, 1u, len, f);
    fclose(f);
    free(txt);
    snprintf(st->file_path, sizeof(st->file_path), "%.511s", target);
    return true;
}

static void spit_on_asset_event(
    void* ptr, const char* kind, const char* name, uint64_t version, const void* payload, size_t payload_size) {
    (void)name;
    (void)version;
    (void)payload_size;
    SpitballKernelState* st = ptr;
    if (!st || !st->world || !kind || strcmp(kind, "mesh") != 0 || !payload || st->body_count >= SPIT_MAX_VIS_BODIES)
        return;
    const char*     dron   = payload;
    SummaDronResult parsed = summa_dron_parse_text(dron, strlen(dron));
    if (!parsed.ok) {
        summa_dron_free(&parsed.value);
        return;
    }
    const SummaDron* m = &parsed.value;
    if (m->type == SummaDronTagged && m->as.tagged.inner)
        m = m->as.tagged.inner;
    const SummaDron* vl = m->type == SummaDronMap ? summa_dron_map_get_keyword(m, "verts") : nullptr;
    if (vl && vl->type == SummaDronList && vl->as.list.len >= 4u) {
        SummaSpitballVec3 pts[SUMMA_SPITBALL_MAX_HULL_VERTICES];
        uint32_t n = (uint32_t)(vl->as.list.len > SUMMA_SPITBALL_MAX_HULL_VERTICES ? SUMMA_SPITBALL_MAX_HULL_VERTICES
                                                                                   : vl->as.list.len);
        for (uint32_t i = 0; i < n; ++i) {
            const SummaDron* row = &vl->as.list.items[i];
            if (row->type == SummaDronList && row->as.list.len >= 3u) {
                pts[i] = (SummaSpitballVec3){
                    (float)row->as.list.items[0].as.floating,
                    (float)row->as.list.items[1].as.floating,
                    (float)row->as.list.items[2].as.floating,
                };
            }
        }
        SummaSpitballBodyDesc d = summa_spitball_body_desc_default();
        d.type                  = SUMMA_SPITBALL_BODY_DYNAMIC;
        d.shape                 = summa_spitball_shape_convex_hull(pts, n);
        d.position              = (SummaSpitballVec3){0.0f, 2.8f, 0.0f};
        SummaSpitballBodyId id  = summa_spitball_world_create_body(st->world, &d);
        if (summa_spitball_body_is_valid(st->world, id)) {
            st->bodies[st->body_count++] = (SpitVisBody){
                .active = true, .kind = SPIT_VIS_HULL, .id = id, .radius = 0.6f, .r = 140u, .g = 240u, .b = 180u};
        }
    }
    summa_dron_free(&parsed.value);
}

static void spit_tick_and_draw(void* ptr, KmPaneSurface* surf, float dt, const KmCancelToken* cancel) {
    (void)cancel;
    SpitballKernelState* st = ptr;
    if (!st || !surf)
        return;
    if (st->playing)
        spitball_kernel_step(st, dt > 0.0f ? (dt < 0.033f ? dt : 0.033f) : 1.0f / 60.0f);

    KmRect vp = surf->viewport;
    km_draw_rect(&surf->dl, vp, km_color_rgb(16, 19, 25));
    float  bar_h  = 44.0f;
    KmRect tool_r = {vp.x + 6.0f, vp.y + 6.0f, vp.w - 12.0f, bar_h};
    KmRect view_r = {vp.x + 6.0f, vp.y + bar_h + 10.0f, vp.w - 12.0f, vp.h - bar_h - 16.0f};

    km_ui_begin_panel(&surf->ui, "Spitball Physics", tool_r);
    km_ui_row(&surf->ui, 22.0f, 6);
    if (km_ui_button(&surf->ui, "sp_play", st->playing ? "Pause" : "Play"))
        st->playing = !st->playing;
    if (km_ui_button(&surf->ui, "sp_step", "Step"))
        spitball_kernel_step(st, 1.0f / 60.0f);
    if (km_ui_button(&surf->ui, "sp_sph", "+Sphere"))
        spitball_kernel_spawn_sphere(st, 0.2f * (float)(st->body_count % 5u) - 0.4f, 2.8f, 0.0f, 0.35f);
    if (km_ui_button(&surf->ui, "sp_box", "+Box"))
        spitball_kernel_spawn_box(st, -0.2f * (float)(st->body_count % 5u), 2.5f, 0.0f, 0.35f, 0.35f, 0.35f);
    if (km_ui_button(&surf->ui, "sp_grav", st->gravity_y < -1.0f ? "Zero-G" : "Earth-G")) {
        st->gravity_y = st->gravity_y < -1.0f ? 0.0f : -9.81f;
        summa_spitball_world_set_gravity(st->world, (SummaSpitballVec3){0.0f, st->gravity_y, 0.0f});
    }
    if (km_ui_button(&surf->ui, "sp_rst", "Reset"))
        spitball_kernel_reset(st);
    km_ui_end_panel(&surf->ui);

    km_draw_rect(&surf->dl, view_r, km_color_rgb(13, 16, 22));
    km_draw_rect_lines(&surf->dl, view_r, 1.0f, km_color_rgb(56, 68, 88));
    km_draw_push_clip(&surf->dl, view_r);

    st->yaw += dt * 0.25f;
    float cy = cosf(st->yaw), sy = sinf(st->yaw);
    float cx  = view_r.x + view_r.w * 0.5f;
    float cz  = view_r.y + view_r.h * 0.55f;
    float scl = view_r.h * 0.13f;
    float fy  = cz - (-1.3f) * scl;
    km_draw_line(&surf->dl, view_r.x + 20.0f, fy, view_r.x + view_r.w - 20.0f, fy, 2.0f, km_color_rgb(76, 92, 118));

    for (size_t i = 0; i < st->body_count; ++i) {
        const SpitVisBody* b = &st->bodies[i];
        if (!b->active || !summa_spitball_body_is_valid(st->world, b->id))
            continue;
        SummaSpitballVec3 p    = summa_spitball_body_get_position(st->world, b->id);
        float             rx   = p.x * cy - p.z * sy;
        float             sx   = cx + rx * scl;
        float             sy_p = cz - p.y * scl;
        KmColor           col  = km_color_rgb(b->r, b->g, b->b);
        if (b->kind == SPIT_VIS_SPHERE) {
            float rad = b->radius * scl;
            if (rad < 4.0f)
                rad = 4.0f;
            km_draw_circle(&surf->dl, sx, sy_p, rad, col);
            km_draw_circle_lines(&surf->dl, sx, sy_p, rad, 1.5f, km_color_rgb(240, 248, 255));
        } else {
            float  hw = (b->extents.x > 0.1f ? b->extents.x : 0.4f) * scl;
            float  hh = (b->extents.y > 0.1f ? b->extents.y : 0.4f) * scl;
            KmRect r  = {sx - hw, sy_p - hh, hw * 2.0f, hh * 2.0f};
            km_draw_rect(&surf->dl, r, col);
            km_draw_rect_lines(&surf->dl, r, 1.5f, km_color_rgb(240, 248, 255));
        }
    }
    km_draw_pop_clip(&surf->dl);

    snprintf(surf->status_line,
             sizeof(surf->status_line),
             "spitball %zu bodies | steps=%llu | g=%.1f",
             st->body_count,
             (unsigned long long)st->step_count,
             st->gravity_y);
}

static bool spit_register_scheme(KmCartridge* cart, void* state_or_null, char* err_buf, size_t err_cap) {
    (void)err_buf;
    (void)err_cap;
    SpitballKernelState* st = state_or_null;
    if (!cart || !st)
        return false;
    if (!st->scheme_ctx)
        st->scheme_ctx = spitball_scheme_context_create();
    return st->scheme_ctx && spitball_scheme_register(cart, st->scheme_ctx);
}

/* ── MCP Tools: spitball namespace ────────────────────────────────────────── */

static bool spit_mcp_info(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    SpitballKernelState* st = ud;
    *is_err                 = false;
    snprintf(out,
             cap,
             "bodies=%zu world_bodies=%zu steps=%llu playing=%s gravity=%.2f",
             st->body_count,
             summa_spitball_world_body_count(st->world),
             (unsigned long long)st->step_count,
             st->playing ? "true" : "false",
             st->gravity_y);
    return true;
}

static bool spit_mcp_add_body(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    SpitballKernelState* st   = ud;
    const char*          kind = km_mcp_arg_str(args, "kind");
    double               x = 0.0, y = 2.5, z = 0.0, r = 0.4;
    km_mcp_arg_f64(args, "x", &x);
    km_mcp_arg_f64(args, "y", &y);
    km_mcp_arg_f64(args, "z", &z);
    km_mcp_arg_f64(args, "radius", &r);
    int32_t id = (kind && strcmp(kind, "sphere") == 0)
                     ? spitball_kernel_spawn_sphere(st, (float)x, (float)y, (float)z, (float)r)
                     : spitball_kernel_spawn_box(st, (float)x, (float)y, (float)z, (float)r, (float)r, (float)r);
    *is_err    = id < 0;
    snprintf(out, cap, id >= 0 ? "spawned body=%d" : "spawn failed", id);
    return true;
}

static bool spit_mcp_set_gravity(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    SpitballKernelState* st = ud;
    double               gy = -9.81;
    km_mcp_arg_f64(args, "y", &gy);
    st->gravity_y = (float)gy;
    summa_spitball_world_set_gravity(st->world, (SummaSpitballVec3){0.0f, st->gravity_y, 0.0f});
    *is_err = false;
    snprintf(out, cap, "gravity_y=%.2f", st->gravity_y);
    return true;
}

static bool spit_mcp_step(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    SpitballKernelState* st    = ud;
    int64_t              steps = 1;
    km_mcp_arg_i64(args, "steps", &steps);
    if (steps < 1)
        steps = 1;
    if (steps > 600)
        steps = 600;
    for (int64_t i = 0; i < steps; ++i)
        spitball_kernel_step(st, 1.0f / 60.0f);
    *is_err = false;
    snprintf(out, cap, "stepped=%lld total=%llu", (long long)steps, (unsigned long long)st->step_count);
    return true;
}

static bool spit_mcp_reset(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    (void)args;
    SpitballKernelState* st = ud;
    spitball_kernel_reset(st);
    *is_err = false;
    snprintf(out, cap, "reset bodies=%zu", st->body_count);
    return true;
}

static bool spit_mcp_save_dron(const SummaJsonValue* args, char* out, size_t cap, bool* is_err, void* ud) {
    SpitballKernelState* st       = ud;
    const char*          path     = km_mcp_arg_str(args, "path");
    char                 err[128] = {0};
    bool                 ok       = spit_save_file(st, path, err, sizeof(err));
    *is_err                       = !ok;
    snprintf(out, cap, ok ? "saved %.255s" : "%s", ok ? st->file_path : err);
    return true;
}

void spitball_kernel_register_mcp(KmMcpServer* srv, void* state, const char* prefix) {
    if (!srv || !state)
        return;
    const char* pfx = (prefix && *prefix) ? prefix : "spitball";
    struct {
        const char* sub;
        const char* desc;
        const char* schema;
        KmMcpToolFn fn;
    } const TOOLS[] = {
        {"info", "Inspect physics world bodies and gravity.", "{\"type\":\"object\"}", spit_mcp_info},
        {"add_body",
         "Spawn rigid sphere or box body.",
         "{\"type\":\"object\",\"properties\":{\"kind\":{\"type\":\"string\"},\"x\":{\"type\":\"number\"},\"y\":{"
         "\"type\":\"number\"},\"z\":{\"type\":\"number\"},\"radius\":{\"type\":\"number\"}}}",
         spit_mcp_add_body},
        {"set_gravity",
         "Set world Y gravity.",
         "{\"type\":\"object\",\"properties\":{\"y\":{\"type\":\"number\"}}}",
         spit_mcp_set_gravity},
        {"step",
         "Step physics world N frames.",
         "{\"type\":\"object\",\"properties\":{\"steps\":{\"type\":\"integer\"}}}",
         spit_mcp_step},
        {"reset", "Reset sandbox scene.", "{\"type\":\"object\"}", spit_mcp_reset},
        {"save_dron",
         "Save physics scene as .physics.dron.",
         "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}",
         spit_mcp_save_dron},
    };
    for (size_t i = 0; i < sizeof(TOOLS) / sizeof(TOOLS[0]); ++i) {
        char name[64];
        snprintf(name, sizeof(name), "%.20s/%.40s", pfx, TOOLS[i].sub);
        km_mcp_register_tool(srv, name, TOOLS[i].desc, TOOLS[i].schema, TOOLS[i].fn, state);
    }
}

static const KmAppKernelVTable SPITBALL_VTABLE = {
    .name             = "spitball",
    .display_name     = "Spitball Physics",
    .extension        = ".physics.dron",
    .thread_policy    = KM_KERNEL_THREAD_PARALLEL,
    .create           = spit_create,
    .destroy          = spit_destroy,
    .open_file        = spit_open_file,
    .save_file        = spit_save_file,
    .serialize_dron   = spit_serialize,
    .deserialize_dron = spit_deserialize,
    .tick_and_draw    = spit_tick_and_draw,
    .on_asset_event   = spit_on_asset_event,
    .register_mcp     = spitball_kernel_register_mcp,
    .register_scheme  = spit_register_scheme,
};

const KmAppKernelVTable* spitball_kernel_vtable(void) {
    return &SPITBALL_VTABLE;
}
