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
    float                  pitch;
    float                  cam_dist;
    int                    preset_idx;
    bool                   dragging_orbit;
    float                  last_mx;
    float                  last_my;
    float                  gravity_y;
    uint64_t               step_count;
    char                   file_path[512];
    SpitballSchemeContext* scheme_ctx;
};

static void spit_init_empty_world(SpitballKernelState* st) {
    if (st->world)
        summa_spitball_world_destroy(st->world);
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    cfg.gravity                  = (SummaSpitballVec3){0.0f, st->gravity_y, 0.0f};
    st->world                    = summa_spitball_world_create(&cfg);
    st->body_count               = 0u;
    memset(st->bodies, 0, sizeof(st->bodies));
    if (!st->world)
        return;

    /* Ground floor box (top at y = -1.3) */
    SummaSpitballBodyDesc ground = summa_spitball_body_desc_default();
    ground.type                  = SUMMA_SPITBALL_BODY_STATIC;
    ground.shape                 = summa_spitball_shape_box((SummaSpitballVec3){6.0f, 0.3f, 6.0f});
    ground.position              = (SummaSpitballVec3){0.0f, -1.6f, 0.0f};
    ground.restitution           = 0.5f;
    summa_spitball_world_create_body(st->world, &ground);
}

static void spit_wake_all(SpitballKernelState* st, bool gentle_lift) {
    if (!st || !st->world)
        return;
    for (size_t i = 0; i < st->body_count; ++i) {
        const SpitVisBody* b = &st->bodies[i];
        if (!b->active || !summa_spitball_body_is_valid(st->world, b->id))
            continue;
        summa_spitball_body_wake(st->world, b->id);
        if (gentle_lift) {
            SummaSpitballVec3 v = summa_spitball_body_get_linear_velocity(st->world, b->id);
            v.y += 0.45f;
            summa_spitball_body_set_linear_velocity(st->world, b->id, v);
        }
    }
}

static void spit_load_preset(SpitballKernelState* st, int preset) {
    if (!st)
        return;
    st->preset_idx = ((preset % 4) + 4) % 4;
    st->gravity_y  = (st->preset_idx == 3) ? 0.0f : -9.81f;
    spit_init_empty_world(st);
    st->step_count = 0u;
    if (!st->world)
        return;

    if (st->preset_idx == 0) {
        /* Preset 0: Stack */
        spitball_kernel_spawn_box(st, 0.0f, -0.9f, 0.0f, 0.55f, 0.35f, 0.55f);
        spitball_kernel_spawn_box(st, 0.05f, -0.15f, 0.02f, 0.45f, 0.35f, 0.45f);
        spitball_kernel_spawn_box(st, -0.04f, 0.6f, -0.02f, 0.38f, 0.32f, 0.38f);
        spitball_kernel_spawn_sphere(st, 0.12f, 2.0f, 0.05f, 0.38f);
    } else if (st->preset_idx == 1) {
        /* Preset 1: Pyramid + striker */
        spitball_kernel_spawn_box(st, -0.95f, -0.9f, 0.0f, 0.38f, 0.38f, 0.38f);
        spitball_kernel_spawn_box(st, 0.0f, -0.9f, 0.0f, 0.38f, 0.38f, 0.38f);
        spitball_kernel_spawn_box(st, 0.95f, -0.9f, 0.0f, 0.38f, 0.38f, 0.38f);
        spitball_kernel_spawn_box(st, -0.48f, -0.1f, 0.0f, 0.36f, 0.36f, 0.36f);
        spitball_kernel_spawn_box(st, 0.48f, -0.1f, 0.0f, 0.36f, 0.36f, 0.36f);
        spitball_kernel_spawn_box(st, 0.0f, 0.68f, 0.0f, 0.34f, 0.34f, 0.34f);
        int32_t s = spitball_kernel_spawn_sphere(st, -3.2f, -0.2f, 0.0f, 0.45f);
        if (s >= 0) {
            summa_spitball_body_set_linear_velocity(
                st->world, st->bodies[s].id, (SummaSpitballVec3){6.8f, 0.8f, 0.0f});
        }
    } else if (st->preset_idx == 2) {
        /* Preset 2: Dominoes */
        for (int i = 0; i < 6; ++i) {
            float   x = -2.2f + (float)i * 0.82f;
            int32_t b = spitball_kernel_spawn_box(st, x, -0.68f, 0.0f, 0.11f, 0.60f, 0.34f);
            if (i == 0 && b >= 0) {
                summa_spitball_body_set_linear_velocity(
                    st->world, st->bodies[b].id, (SummaSpitballVec3){2.6f, 0.0f, 0.0f});
            }
        }
    } else {
        /* Preset 3: Zero-G */
        int32_t ids[5];
        ids[0]                     = spitball_kernel_spawn_sphere(st, -1.2f, 0.2f, 0.3f, 0.42f);
        ids[1]                     = spitball_kernel_spawn_box(st, 0.2f, 0.8f, -0.2f, 0.38f, 0.38f, 0.38f);
        ids[2]                     = spitball_kernel_spawn_sphere(st, 1.3f, -0.3f, 0.1f, 0.35f);
        ids[3]                     = spitball_kernel_spawn_box(st, -0.3f, -0.5f, 0.6f, 0.32f, 0.46f, 0.26f);
        ids[4]                     = spitball_kernel_spawn_sphere(st, 0.5f, 0.1f, -0.8f, 0.30f);
        static const float V[5][3] = {
            {0.6f, 0.25f, -0.1f},
            {-0.3f, -0.35f, 0.2f},
            {-0.55f, 0.4f, 0.15f},
            {0.25f, 0.45f, -0.3f},
            {-0.2f, 0.15f, 0.5f},
        };
        for (int i = 0; i < 5; ++i) {
            if (ids[i] >= 0) {
                summa_spitball_body_set_linear_velocity(
                    st->world, st->bodies[ids[i]].id, (SummaSpitballVec3){V[i][0], V[i][1], V[i][2]});
                summa_spitball_body_set_angular_velocity(
                    st->world, st->bodies[ids[i]].id, (SummaSpitballVec3){0.4f, 0.7f, -0.3f});
            }
        }
    }
}

static void spit_seed_demo_scene(SpitballKernelState* st) {
    spit_load_preset(st, st->preset_idx);
}

static void* spit_create(KmEngine* host, KmJobSystem* jobs) {
    (void)host;
    (void)jobs;
    SpitballKernelState* st = calloc(1u, sizeof(*st));
    if (!st)
        return nullptr;
    st->playing    = true;
    st->gravity_y  = -9.81f;
    st->yaw        = 0.45f;
    st->pitch      = 0.38f;
    st->cam_dist   = 8.4f;
    st->preset_idx = 0;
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
    const SummaDron* pl = summa_dron_map_get_keyword(m, "playing");
    if (pl && pl->type == SummaDronBool)
        st->playing = pl->as.boolean;
    const SummaDron* bl = summa_dron_map_get_keyword(m, "bodies");
    if (bl && bl->type == SummaDronList) {
        spit_init_empty_world(st);
        for (size_t i = 0; i < bl->as.list.len && i < SPIT_MAX_VIS_BODIES; ++i) {
            const SummaDron* bm = &bl->as.list.items[i];
            if (bm->type != SummaDronMap)
                continue;
            const SummaDron* kd = summa_dron_map_get_keyword(bm, "kind");
            const SummaDron* x  = summa_dron_map_get_keyword(bm, "x");
            const SummaDron* y  = summa_dron_map_get_keyword(bm, "y");
            const SummaDron* z  = summa_dron_map_get_keyword(bm, "z");
            const SummaDron* rr = summa_dron_map_get_keyword(bm, "r");
            const SummaDron* hx = summa_dron_map_get_keyword(bm, "hx");
            const SummaDron* hy = summa_dron_map_get_keyword(bm, "hy");
            const SummaDron* hz = summa_dron_map_get_keyword(bm, "hz");
            float            fx = (x && x->type == SummaDronFloat) ? (float)x->as.floating : 0.0f;
            float            fy = (y && y->type == SummaDronFloat) ? (float)y->as.floating : 1.0f;
            float            fz = (z && z->type == SummaDronFloat) ? (float)z->as.floating : 0.0f;
            float fr  = (rr && rr->type == SummaDronFloat && rr->as.floating > 0.05) ? (float)rr->as.floating : 0.4f;
            float fhx = (hx && hx->type == SummaDronFloat && hx->as.floating > 0.05) ? (float)hx->as.floating : 0.35f;
            float fhy = (hy && hy->type == SummaDronFloat && hy->as.floating > 0.05) ? (float)hy->as.floating : 0.35f;
            float fhz = (hz && hz->type == SummaDronFloat && hz->as.floating > 0.05) ? (float)hz->as.floating : 0.35f;
            if (kd && kd->type == SummaDronInt && kd->as.integer == SPIT_VIS_SPHERE)
                spitball_kernel_spawn_sphere(st, fx, fy, fz, fr);
            else
                spitball_kernel_spawn_box(st, fx, fy, fz, fhx, fhy, fhz);
        }
    } else {
        spit_seed_demo_scene(st);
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

static float spit_dron_num(const SummaDron* v) {
    if (!v)
        return 0.0f;
    if (v->type == SummaDronFloat)
        return (float)v->as.floating;
    if (v->type == SummaDronInt)
        return (float)v->as.integer;
    return 0.0f;
}

static void spit_on_asset_event(
    void* ptr, const char* kind, const char* name, uint64_t version, const void* payload, size_t payload_size) {
    (void)name;
    (void)version;
    SpitballKernelState* st = ptr;
    if (!st || !st->world || !kind || strcmp(kind, "mesh") != 0 || !payload || payload_size == 0u ||
        st->body_count >= SPIT_MAX_VIS_BODIES)
        return;
    const char*     dron   = payload;
    const char*     nul    = memchr(dron, '\0', payload_size);
    size_t          dlen   = nul ? (size_t)(nul - dron) : payload_size;
    SummaDronResult parsed = summa_dron_parse_text(dron, dlen);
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
        uint32_t valid_pts     = 0u;
        SummaSpitballVec3 bmin = {1e6f, 1e6f, 1e6f}, bmax = {-1e6f, -1e6f, -1e6f};
        for (uint32_t i = 0; i < n; ++i) {
            const SummaDron* row = &vl->as.list.items[i];
            if (row->type == SummaDronList && row->as.list.len >= 3u) {
                SummaSpitballVec3 pt = {
                    spit_dron_num(&row->as.list.items[0]),
                    spit_dron_num(&row->as.list.items[1]),
                    spit_dron_num(&row->as.list.items[2]),
                };
                pts[valid_pts++] = pt;
                if (pt.x < bmin.x)
                    bmin.x = pt.x;
                if (pt.y < bmin.y)
                    bmin.y = pt.y;
                if (pt.z < bmin.z)
                    bmin.z = pt.z;
                if (pt.x > bmax.x)
                    bmax.x = pt.x;
                if (pt.y > bmax.y)
                    bmax.y = pt.y;
                if (pt.z > bmax.z)
                    bmax.z = pt.z;
            }
        }
        if (valid_pts >= 4u) {
            SummaSpitballBodyDesc d = summa_spitball_body_desc_default();
            d.type                  = SUMMA_SPITBALL_BODY_DYNAMIC;
            d.shape                 = summa_spitball_shape_convex_hull(pts, valid_pts);
            d.position              = (SummaSpitballVec3){0.0f, 2.4f, 0.0f};
            SummaSpitballBodyId id  = summa_spitball_world_create_body(st->world, &d);
            if (summa_spitball_body_is_valid(st->world, id)) {
                SummaSpitballVec3 ext = {
                    (bmax.x - bmin.x) * 0.5f > 0.15f ? (bmax.x - bmin.x) * 0.5f : 0.45f,
                    (bmax.y - bmin.y) * 0.5f > 0.15f ? (bmax.y - bmin.y) * 0.5f : 0.45f,
                    (bmax.z - bmin.z) * 0.5f > 0.15f ? (bmax.z - bmin.z) * 0.5f : 0.45f,
                };
                st->bodies[st->body_count++] = (SpitVisBody){.active  = true,
                                                             .kind    = SPIT_VIS_HULL,
                                                             .id      = id,
                                                             .radius  = 0.55f,
                                                             .extents = ext,
                                                             .r       = 140u,
                                                             .g       = 240u,
                                                             .b       = 180u};
            }
        }
    }
    summa_dron_free(&parsed.value);
}

typedef struct {
    float sx, sy, vx, vy, vz;
} SpitProjPt;

static SpitProjPt
spit_project_pt(SummaSpitballVec3 p, float cy, float sy, float cp, float sp, float cam_dist, KmRect view_r, float f) {
    float wx = p.x;
    float wy = p.y + 0.1f;
    float wz = p.z;
    float rx = wx * cy - wz * sy;
    float rz = wx * sy + wz * cy;
    float ry = wy * cp + rz * sp;
    float zc = -wy * sp + rz * cp + cam_dist;
    if (zc < 0.35f)
        zc = 0.35f;
    float sx  = view_r.x + view_r.w * 0.5f + (rx / zc) * f;
    float sy2 = view_r.y + view_r.h * 0.5f - (ry / zc) * f;
    return (SpitProjPt){sx, sy2, rx, ry, zc};
}

static SummaSpitballVec3 spit_rot_view(SummaSpitballVec3 v, float cy, float sy, float cp, float sp) {
    float rx = v.x * cy - v.z * sy;
    float rz = v.x * sy + v.z * cy;
    float ry = v.y * cp + rz * sp;
    float cz = -v.y * sp + rz * cp;
    return (SummaSpitballVec3){rx, ry, cz};
}

static KmColor spit_shade_color(uint8_t r, uint8_t g, uint8_t b, float shade) {
    if (shade < 0.25f)
        shade = 0.25f;
    if (shade > 1.2f)
        shade = 1.2f;
    int rr = (int)((float)r * shade);
    int gg = (int)((float)g * shade);
    int bb = (int)((float)b * shade);
    if (rr > 255)
        rr = 255;
    if (gg > 255)
        gg = 255;
    if (bb > 255)
        bb = 255;
    return km_color_rgb((uint8_t)rr, (uint8_t)gg, (uint8_t)bb);
}

static void spit_tick_and_draw(void* ptr, KmPaneSurface* surf, float dt, const KmCancelToken* cancel) {
    (void)cancel;
    SpitballKernelState* st = ptr;
    if (!st || !surf)
        return;

    static const char* const PRESET_NAMES[4] = {"Stack", "Pyramid", "Dominoes", "Zero-G"};

    if (surf->pane_focused && surf->ui.focus_id == 0u) {
        if (surf->input.keys_pressed[' '])
            st->playing = !st->playing;
        if (surf->input.keys_pressed['r'])
            spitball_kernel_reset(st);
        if (surf->input.keys_pressed['s']) {
            st->playing = false;
            spitball_kernel_step(st, 1.0f / 60.0f);
        }
    }

    if (st->playing)
        spitball_kernel_step(st, dt > 0.0f ? (dt < 0.033f ? dt : 0.033f) : 1.0f / 60.0f);

    KmRect vp = surf->viewport;
    if (vp.w < 20.0f || vp.h < 20.0f)
        return;
    km_draw_rect(&surf->dl, vp, km_color_rgb(16, 19, 25));

    bool   compact = (vp.w < 600.0f);
    float  bar_h   = compact ? 92.0f : 66.0f;
    KmRect tool_r  = {vp.x + 6.0f, vp.y + 6.0f, vp.w - 12.0f, bar_h};
    KmRect view_r  = {vp.x + 6.0f, vp.y + bar_h + 10.0f, vp.w - 12.0f, vp.h - bar_h - 16.0f};
    if (view_r.h < 24.0f)
        return;

    km_ui_begin_panel(&surf->ui, "Spitball Physics", tool_r);
    char pre_lbl[32];
    snprintf(pre_lbl, sizeof(pre_lbl), "Preset:%s", PRESET_NAMES[st->preset_idx % 4]);
    km_ui_row(&surf->ui, 22.0f, compact ? 4 : 7);
    if (km_ui_button(&surf->ui, "sp_play", st->playing ? "Pause" : "Play"))
        st->playing = !st->playing;
    if (km_ui_button(&surf->ui, "sp_step", "Step")) {
        st->playing = false;
        spitball_kernel_step(st, 1.0f / 60.0f);
    }
    if (km_ui_button(&surf->ui, "sp_sph", "+Sphere"))
        spitball_kernel_spawn_sphere(st, 0.25f * (float)(st->body_count % 5u) - 0.5f, 2.6f, 0.0f, 0.36f);
    if (km_ui_button(&surf->ui, "sp_box", "+Box"))
        spitball_kernel_spawn_box(st, -0.25f * (float)(st->body_count % 5u) + 0.3f, 2.4f, 0.0f, 0.36f, 0.36f, 0.36f);
    if (km_ui_button(&surf->ui, "sp_grav", st->gravity_y < -1.0f ? "Zero-G" : "Earth-G")) {
        bool make_zero = (st->gravity_y < -1.0f);
        st->gravity_y  = make_zero ? 0.0f : -9.81f;
        summa_spitball_world_set_gravity(st->world, (SummaSpitballVec3){0.0f, st->gravity_y, 0.0f});
        spit_wake_all(st, make_zero);
    }
    if (km_ui_button(&surf->ui, "sp_pre", pre_lbl))
        spit_load_preset(st, (st->preset_idx + 1) % 4);
    if (km_ui_button(&surf->ui, "sp_rst", "Reset"))
        spitball_kernel_reset(st);
    km_ui_end_panel(&surf->ui);

    km_draw_rect(&surf->dl, view_r, km_color_rgb(13, 16, 22));
    km_draw_rect_lines(&surf->dl, view_r, 1.0f, km_color_rgb(56, 68, 88));

    /* Interactive orbit, wheel zoom, and right/shift-click spawn */
    float mx     = (float)surf->input.mouse_x;
    float my     = (float)surf->input.mouse_y;
    bool  inside = mx >= view_r.x && mx < view_r.x + view_r.w && my >= view_r.y && my < view_r.y + view_r.h;
    float cy = cosf(st->yaw), sy = sinf(st->yaw), cp = cosf(st->pitch), sp = sinf(st->pitch);
    float f = (view_r.w < view_r.h ? view_r.w : view_r.h) * 1.15f;

    if (inside &&
        (surf->input.mouse_pressed[2] || (surf->input.mouse_pressed[0] && (surf->input.mods & KM_MOD_SHIFT)))) {
        float vx = ((mx - (view_r.x + view_r.w * 0.5f)) / f) * st->cam_dist;
        float ry = -((my - (view_r.y + view_r.h * 0.5f)) / f) * st->cam_dist;
        float wx = vx * cy;
        float wz = -vx * sy;
        float wy = ry + 1.0f;
        if (wy < 0.2f)
            wy = 0.2f;
        if (wy > 3.8f)
            wy = 3.8f;
        if (surf->input.mouse_pressed[2] && !(surf->input.mods & KM_MOD_SHIFT))
            spitball_kernel_spawn_sphere(st, wx, wy, wz, 0.36f);
        else
            spitball_kernel_spawn_box(st, wx, wy, wz, 0.36f, 0.36f, 0.36f);
    } else if (inside && surf->input.mouse_pressed[0]) {
        st->dragging_orbit = true;
        st->last_mx        = mx;
        st->last_my        = my;
    }
    if (st->dragging_orbit) {
        if (surf->input.mouse_down[0]) {
            st->yaw += (mx - st->last_mx) * 0.011f;
            st->pitch += (my - st->last_my) * 0.011f;
            if (st->pitch < -0.15f)
                st->pitch = -0.15f;
            if (st->pitch > 1.35f)
                st->pitch = 1.35f;
            st->last_mx = mx;
            st->last_my = my;
            cy          = cosf(st->yaw);
            sy          = sinf(st->yaw);
            cp          = cosf(st->pitch);
            sp          = sinf(st->pitch);
        } else {
            st->dragging_orbit = false;
        }
    }
    if (inside && surf->input.scroll_y != 0.0f) {
        st->cam_dist -= surf->input.scroll_y * 0.45f;
        if (st->cam_dist < 3.5f)
            st->cam_dist = 3.5f;
        if (st->cam_dist > 18.0f)
            st->cam_dist = 18.0f;
    }

    km_draw_push_clip(&surf->dl, view_r);

    /* Perspective 3D floor grid at y = -1.3 */
    for (int g = -4; g <= 4; ++g) {
        KmColor    gcol = (g == 0) ? km_color_rgb(86, 108, 142) : km_color_rgb(42, 50, 66);
        float      th   = (g == 0) ? 1.5f : 1.0f;
        SpitProjPt a =
            spit_project_pt((SummaSpitballVec3){(float)g, -1.3f, -4.0f}, cy, sy, cp, sp, st->cam_dist, view_r, f);
        SpitProjPt b =
            spit_project_pt((SummaSpitballVec3){(float)g, -1.3f, 4.0f}, cy, sy, cp, sp, st->cam_dist, view_r, f);
        km_draw_line(&surf->dl, a.sx, a.sy, b.sx, b.sy, th, gcol);

        SpitProjPt c =
            spit_project_pt((SummaSpitballVec3){-4.0f, -1.3f, (float)g}, cy, sy, cp, sp, st->cam_dist, view_r, f);
        SpitProjPt d =
            spit_project_pt((SummaSpitballVec3){4.0f, -1.3f, (float)g}, cy, sy, cp, sp, st->cam_dist, view_r, f);
        km_draw_line(&surf->dl, c.sx, c.sy, d.sx, d.sy, th, gcol);
    }

    /* Depth-sort active bodies back-to-front */
    struct {
        size_t idx;
        float  z;
    } order[SPIT_MAX_VIS_BODIES];
    size_t n_vis = 0u;
    for (size_t i = 0; i < st->body_count; ++i) {
        const SpitVisBody* b = &st->bodies[i];
        if (!b->active || !summa_spitball_body_is_valid(st->world, b->id))
            continue;
        SummaSpitballVec3 p   = summa_spitball_body_get_position(st->world, b->id);
        SpitProjPt        cp0 = spit_project_pt(p, cy, sy, cp, sp, st->cam_dist, view_r, f);
        order[n_vis].idx      = i;
        order[n_vis].z        = cp0.vz;
        n_vis++;
    }
    for (size_t i = 1u; i < n_vis; ++i) {
        auto   key = order[i];
        size_t j   = i;
        while (j > 0u && order[j - 1u].z < key.z) {
            order[j] = order[j - 1u];
            j--;
        }
        order[j] = key;
    }

    static const float CORNERS[8][3] = {
        {-1, -1, -1},
        {1, -1, -1},
        {1, 1, -1},
        {-1, 1, -1},
        {-1, -1, 1},
        {1, -1, 1},
        {1, 1, 1},
        {-1, 1, 1},
    };
    static const uint8_t FACES[6][4] = {
        {0, 3, 2, 1}, /* -Z */
        {4, 5, 6, 7}, /* +Z */
        {0, 4, 7, 3}, /* -X */
        {1, 2, 6, 5}, /* +X */
        {0, 1, 5, 4}, /* -Y */
        {3, 7, 6, 2}, /* +Y */
    };
    static const float FNORM[6][3] = {
        {0, 0, -1},
        {0, 0, 1},
        {-1, 0, 0},
        {1, 0, 0},
        {0, -1, 0},
        {0, 1, 0},
    };

    for (size_t k = 0; k < n_vis; ++k) {
        const SpitVisBody*     b   = &st->bodies[order[k].idx];
        SummaSpitballTransform xf  = summa_spitball_body_get_transform(st->world, b->id);
        bool                   slp = summa_spitball_body_is_sleeping(st->world, b->id);
        uint8_t                br  = slp ? (uint8_t)(b->r * 0.78f) : b->r;
        uint8_t                bg  = slp ? (uint8_t)(b->g * 0.78f) : b->g;
        uint8_t                bb  = slp ? (uint8_t)(b->b * 0.85f) : b->b;

        if (b->kind == SPIT_VIS_SPHERE) {
            SpitProjPt sc  = spit_project_pt(xf.position, cy, sy, cp, sp, st->cam_dist, view_r, f);
            float      rad = (b->radius / sc.vz) * f;
            if (rad < 4.0f)
                rad = 4.0f;
            km_draw_circle(&surf->dl, sc.sx, sc.sy, rad, spit_shade_color(br, bg, bb, 0.72f));
            km_draw_circle(
                &surf->dl, sc.sx - rad * 0.14f, sc.sy - rad * 0.16f, rad * 0.74f, spit_shade_color(br, bg, bb, 0.96f));
            km_draw_circle(
                &surf->dl, sc.sx - rad * 0.28f, sc.sy - rad * 0.30f, rad * 0.30f, spit_shade_color(br, bg, bb, 1.18f));
            km_draw_circle_lines(&surf->dl, sc.sx, sc.sy, rad, 1.2f, km_color_rgb(235, 245, 255));
        } else {
            SummaSpitballVec3 ext = {
                b->extents.x > 0.05f ? b->extents.x : 0.38f,
                b->extents.y > 0.05f ? b->extents.y : 0.38f,
                b->extents.z > 0.05f ? b->extents.z : 0.38f,
            };
            SpitProjPt ppts[8];
            for (int c = 0; c < 8; ++c) {
                SummaSpitballVec3 loc = {CORNERS[c][0] * ext.x, CORNERS[c][1] * ext.y, CORNERS[c][2] * ext.z};
                SummaSpitballVec3 wp =
                    summa_spitball_vec3_add(xf.position, summa_spitball_quat_rotate_vec3(xf.rotation, loc));
                ppts[c] = spit_project_pt(wp, cy, sy, cp, sp, st->cam_dist, view_r, f);
            }
            for (int fi = 0; fi < 6; ++fi) {
                SummaSpitballVec3 ln = {FNORM[fi][0], FNORM[fi][1], FNORM[fi][2]};
                SummaSpitballVec3 wn = summa_spitball_quat_rotate_vec3(xf.rotation, ln);
                SummaSpitballVec3 vn = spit_rot_view(wn, cy, sy, cp, sp);
                uint8_t           i0 = FACES[fi][0], i1 = FACES[fi][1], i2 = FACES[fi][2], i3 = FACES[fi][3];
                float             fcx = (ppts[i0].vx + ppts[i2].vx) * 0.5f;
                float             fcy = (ppts[i0].vy + ppts[i2].vy) * 0.5f;
                float             fcz = (ppts[i0].vz + ppts[i2].vz) * 0.5f;
                if (vn.x * (-fcx) + vn.y * (-fcy) + vn.z * (-fcz) <= 0.0f)
                    continue;
                float ndl = vn.x * 0.35f + vn.y * 0.72f - vn.z * 0.60f;
                if (ndl < 0.0f)
                    ndl = 0.0f;
                KmColor fcol = spit_shade_color(br, bg, bb, 0.42f + 0.65f * ndl);
                km_draw_triangle(
                    &surf->dl, ppts[i0].sx, ppts[i0].sy, ppts[i1].sx, ppts[i1].sy, ppts[i2].sx, ppts[i2].sy, fcol);
                km_draw_triangle(
                    &surf->dl, ppts[i0].sx, ppts[i0].sy, ppts[i2].sx, ppts[i2].sy, ppts[i3].sx, ppts[i3].sy, fcol);
                KmColor ecol = km_color_rgb(232, 240, 252);
                km_draw_line(&surf->dl, ppts[i0].sx, ppts[i0].sy, ppts[i1].sx, ppts[i1].sy, 1.0f, ecol);
                km_draw_line(&surf->dl, ppts[i1].sx, ppts[i1].sy, ppts[i2].sx, ppts[i2].sy, 1.0f, ecol);
                km_draw_line(&surf->dl, ppts[i2].sx, ppts[i2].sy, ppts[i3].sx, ppts[i3].sy, 1.0f, ecol);
                km_draw_line(&surf->dl, ppts[i3].sx, ppts[i3].sy, ppts[i0].sx, ppts[i0].sy, 1.0f, ecol);
            }
        }
    }

    const char* hint =
        view_r.w >= 340.0f ? "Drag:Orbit  Wheel:Zoom  R-Click:Spawn  Spc/S/R" : "Drag:Orbit R-Clk:Spawn";
    float hw = km_measure_text(hint, 1.0f).x + 12.0f;
    if (hw < view_r.w - 8.0f) {
        KmRect hr = {view_r.x + 6.0f, view_r.y + view_r.h - 22.0f, hw, 18.0f};
        km_draw_rect(&surf->dl, hr, km_color_rgba(14, 17, 24, 190));
        km_draw_text(&surf->dl, hint, hr.x + 6.0f, hr.y + 3.0f, 1.0f, km_color_rgb(172, 184, 210));
    }
    km_draw_pop_clip(&surf->dl);

    snprintf(surf->status_line,
             sizeof(surf->status_line),
             "spitball [%s] %zu bodies | %s | steps=%llu | g=%.1f",
             PRESET_NAMES[st->preset_idx % 4],
             st->body_count,
             st->playing ? "PLAY" : "PAUSE",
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
