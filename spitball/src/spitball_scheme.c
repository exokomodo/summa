#include <spitball/spitball_scheme.h>

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUMMA_SPITBALL_IMPLEMENTATION
#include <summa/spitball/spitball.h>
#define SUMMA_SPITFLAT_IMPLEMENTATION
#include <summa/spitflat/spitflat.h>

/* ── Handle Tables & Context Lifecycle ───────────────────────────────────── */

typedef struct {
    SummaSpitballWorld* world;
    uint32_t            generation;
} SpitballWorldSlot;

typedef struct {
    SummaSpitflatWorld* world;
    uint32_t            generation;
} SpitflatWorldSlot;

struct SpitballSchemeContext {
    SpitballWorldSlot* worlds_3d;
    size_t             cap_3d;
    SpitflatWorldSlot* worlds_2d;
    size_t             cap_2d;
};

static void* sb_checked_calloc(size_t count, size_t elem_size) {
    if (count == 0u || elem_size == 0u || count > ((size_t)PTRDIFF_MAX) / elem_size) {
        return nullptr;
    }
    return calloc(count, elem_size);
}

static void* sb_checked_realloc(void* ptr, size_t count, size_t elem_size) {
    if (elem_size == 0u || count > ((size_t)PTRDIFF_MAX) / elem_size) {
        return nullptr;
    }
    if (count == 0u) {
        free(ptr);
        return nullptr;
    }
    return realloc(ptr, count * elem_size);
}

static uint32_t sb_next_gen(uint32_t gen) {
    uint32_t next = gen + 1u;
    if (next == 0u || next >= 0x7FFFFFFFu) {
        next = 1u;
    }
    return next;
}

static int64_t sb_pack_handle(uint32_t index, uint32_t generation) {
    if (generation == 0u) {
        return 0;
    }
    uint64_t packed = (((uint64_t)(generation & 0x7FFFFFFFu)) << 32u) | (uint64_t)index;
    return (int64_t)packed;
}

static bool sb_unpack_handle(int64_t raw, uint32_t* out_index, uint32_t* out_generation) {
    if (raw <= 0) {
        return false;
    }
    uint64_t packed = (uint64_t)raw;
    uint32_t idx    = (uint32_t)(packed & 0xFFFFFFFFu);
    uint32_t gen    = (uint32_t)((packed >> 32u) & 0x7FFFFFFFu);
    if (gen == 0u) {
        return false;
    }
    *out_index      = idx;
    *out_generation = gen;
    return true;
}

SpitballSchemeContext* spitball_scheme_context_create(void) {
    return calloc(1u, sizeof(SpitballSchemeContext));
}

void spitball_scheme_context_destroy(SpitballSchemeContext* ctx) {
    if (!ctx) {
        return;
    }
    for (size_t i = 0u; i < ctx->cap_3d; ++i) {
        if (ctx->worlds_3d[i].world) {
            summa_spitball_world_destroy(ctx->worlds_3d[i].world);
            ctx->worlds_3d[i].world = nullptr;
        }
    }
    free(ctx->worlds_3d);
    for (size_t i = 0u; i < ctx->cap_2d; ++i) {
        if (ctx->worlds_2d[i].world) {
            summa_spitflat_world_destroy(ctx->worlds_2d[i].world);
            ctx->worlds_2d[i].world = nullptr;
        }
    }
    free(ctx->worlds_2d);
    free(ctx);
}

size_t spitball_scheme_active_3d_worlds(const SpitballSchemeContext* ctx) {
    if (!ctx) {
        return 0u;
    }
    size_t count = 0u;
    for (size_t i = 0u; i < ctx->cap_3d; ++i) {
        if (ctx->worlds_3d[i].world) {
            count++;
        }
    }
    return count;
}

size_t spitball_scheme_active_2d_worlds(const SpitballSchemeContext* ctx) {
    if (!ctx) {
        return 0u;
    }
    size_t count = 0u;
    for (size_t i = 0u; i < ctx->cap_2d; ++i) {
        if (ctx->worlds_2d[i].world) {
            count++;
        }
    }
    return count;
}

static int64_t sb_alloc_3d_world(SpitballSchemeContext* ctx, SummaSpitballWorld* w) {
    if (!ctx || !w) {
        return 0;
    }
    for (size_t i = 0u; i < ctx->cap_3d; ++i) {
        if (!ctx->worlds_3d[i].world) {
            uint32_t gen                 = ctx->worlds_3d[i].generation ? ctx->worlds_3d[i].generation : 1u;
            ctx->worlds_3d[i].world      = w;
            ctx->worlds_3d[i].generation = gen;
            return sb_pack_handle((uint32_t)i, gen);
        }
    }
    size_t             new_cap = ctx->cap_3d > 0u ? ctx->cap_3d * 2u : 8u;
    SpitballWorldSlot* next    = sb_checked_realloc(ctx->worlds_3d, new_cap, sizeof(*next));
    if (!next) {
        return 0;
    }
    ctx->worlds_3d = next;
    for (size_t i = ctx->cap_3d; i < new_cap; ++i) {
        ctx->worlds_3d[i] = (SpitballWorldSlot){.world = nullptr, .generation = 1u};
    }
    size_t idx                     = ctx->cap_3d;
    ctx->cap_3d                    = new_cap;
    ctx->worlds_3d[idx].world      = w;
    ctx->worlds_3d[idx].generation = 1u;
    return sb_pack_handle((uint32_t)idx, 1u);
}

static SummaSpitballWorld* sb_lookup_3d_world(const SpitballSchemeContext* ctx, int64_t handle) {
    uint32_t idx = 0u;
    uint32_t gen = 0u;
    if (!ctx || !sb_unpack_handle(handle, &idx, &gen) || idx >= ctx->cap_3d) {
        return nullptr;
    }
    const SpitballWorldSlot* slot = &ctx->worlds_3d[idx];
    if (!slot->world || slot->generation != gen) {
        return nullptr;
    }
    return slot->world;
}

static bool sb_free_3d_world(SpitballSchemeContext* ctx, int64_t handle) {
    uint32_t idx = 0u;
    uint32_t gen = 0u;
    if (!ctx || !sb_unpack_handle(handle, &idx, &gen) || idx >= ctx->cap_3d) {
        return false;
    }
    SpitballWorldSlot* slot = &ctx->worlds_3d[idx];
    if (!slot->world || slot->generation != gen) {
        return false;
    }
    summa_spitball_world_destroy(slot->world);
    slot->world      = nullptr;
    slot->generation = sb_next_gen(slot->generation);
    return true;
}

static int64_t sb_alloc_2d_world(SpitballSchemeContext* ctx, SummaSpitflatWorld* w) {
    if (!ctx || !w) {
        return 0;
    }
    for (size_t i = 0u; i < ctx->cap_2d; ++i) {
        if (!ctx->worlds_2d[i].world) {
            uint32_t gen                 = ctx->worlds_2d[i].generation ? ctx->worlds_2d[i].generation : 1u;
            ctx->worlds_2d[i].world      = w;
            ctx->worlds_2d[i].generation = gen;
            return sb_pack_handle((uint32_t)i, gen);
        }
    }
    size_t             new_cap = ctx->cap_2d > 0u ? ctx->cap_2d * 2u : 8u;
    SpitflatWorldSlot* next    = sb_checked_realloc(ctx->worlds_2d, new_cap, sizeof(*next));
    if (!next) {
        return 0;
    }
    ctx->worlds_2d = next;
    for (size_t i = ctx->cap_2d; i < new_cap; ++i) {
        ctx->worlds_2d[i] = (SpitflatWorldSlot){.world = nullptr, .generation = 1u};
    }
    size_t idx                     = ctx->cap_2d;
    ctx->cap_2d                    = new_cap;
    ctx->worlds_2d[idx].world      = w;
    ctx->worlds_2d[idx].generation = 1u;
    return sb_pack_handle((uint32_t)idx, 1u);
}

static SummaSpitflatWorld* sb_lookup_2d_world(const SpitballSchemeContext* ctx, int64_t handle) {
    uint32_t idx = 0u;
    uint32_t gen = 0u;
    if (!ctx || !sb_unpack_handle(handle, &idx, &gen) || idx >= ctx->cap_2d) {
        return nullptr;
    }
    const SpitflatWorldSlot* slot = &ctx->worlds_2d[idx];
    if (!slot->world || slot->generation != gen) {
        return nullptr;
    }
    return slot->world;
}

static bool sb_free_2d_world(SpitballSchemeContext* ctx, int64_t handle) {
    uint32_t idx = 0u;
    uint32_t gen = 0u;
    if (!ctx || !sb_unpack_handle(handle, &idx, &gen) || idx >= ctx->cap_2d) {
        return false;
    }
    SpitflatWorldSlot* slot = &ctx->worlds_2d[idx];
    if (!slot->world || slot->generation != gen) {
        return false;
    }
    summa_spitflat_world_destroy(slot->world);
    slot->world      = nullptr;
    slot->generation = sb_next_gen(slot->generation);
    return true;
}

/* ── Host Value Marshalling Helpers ──────────────────────────────────────── */

static bool hv_as_double(const KmHostValue* v, double* out) {
    if (!v) {
        return false;
    }
    if (v->kind == KM_HOST_FLOAT) {
        *out = v->as.floating;
        return true;
    }
    if (v->kind == KM_HOST_INT) {
        *out = (double)v->as.integer;
        return true;
    }
    return false;
}

static bool hv_as_float(const KmHostValue* v, float* out) {
    double d = 0.0;
    if (!hv_as_double(v, &d)) {
        return false;
    }
    *out = (float)d;
    return true;
}

static bool hv_as_i64(const KmHostValue* v, int64_t* out) {
    if (!v) {
        return false;
    }
    if (v->kind == KM_HOST_INT) {
        *out = v->as.integer;
        return true;
    }
    if (v->kind == KM_HOST_FLOAT) {
        *out = (int64_t)v->as.floating;
        return true;
    }
    return false;
}

static bool hv_as_u32(const KmHostValue* v, uint32_t* out) {
    int64_t i = 0;
    if (!hv_as_i64(v, &i)) {
        return false;
    }
    *out = (uint32_t)(uint64_t)i;
    return true;
}

static bool hv_as_bool(const KmHostValue* v) {
    if (!v) {
        return false;
    }
    if (v->kind == KM_HOST_BOOL) {
        return v->as.boolean;
    }
    return true;
}

static bool hv_as_vec3(const KmHostValue* v, SummaSpitballVec3* out) {
    if (!v || v->kind != KM_HOST_LIST || v->as.list.count != 3u) {
        return false;
    }
    float x = 0.0f, y = 0.0f, z = 0.0f;
    if (!hv_as_float(&v->as.list.items[0], &x) || !hv_as_float(&v->as.list.items[1], &y) ||
        !hv_as_float(&v->as.list.items[2], &z)) {
        return false;
    }
    *out = summa_spitball_vec3(x, y, z);
    return true;
}

static bool hv_as_quat(const KmHostValue* v, SummaSpitballQuat* out) {
    if (!v || v->kind != KM_HOST_LIST || v->as.list.count != 4u) {
        return false;
    }
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
    if (!hv_as_float(&v->as.list.items[0], &x) || !hv_as_float(&v->as.list.items[1], &y) ||
        !hv_as_float(&v->as.list.items[2], &z) || !hv_as_float(&v->as.list.items[3], &w)) {
        return false;
    }
    *out = summa_spitball_quat(x, y, z, w);
    return true;
}

static bool hv_as_vec2(const KmHostValue* v, SummaSpitflatVec2* out) {
    if (!v || v->kind != KM_HOST_LIST || v->as.list.count != 2u) {
        return false;
    }
    double x = 0.0, y = 0.0;
    if (!hv_as_double(&v->as.list.items[0], &x) || !hv_as_double(&v->as.list.items[1], &y)) {
        return false;
    }
    *out = summa_spitflat_vec2(x, y);
    return true;
}

static KmHostValue hv_from_vec3(SummaSpitballVec3 v) {
    KmHostValue list = km_host_list_new(3u);
    km_host_list_push(&list, km_host_float((double)v.x));
    km_host_list_push(&list, km_host_float((double)v.y));
    km_host_list_push(&list, km_host_float((double)v.z));
    return list;
}

static KmHostValue hv_from_quat(SummaSpitballQuat q) {
    KmHostValue list = km_host_list_new(4u);
    km_host_list_push(&list, km_host_float((double)q.x));
    km_host_list_push(&list, km_host_float((double)q.y));
    km_host_list_push(&list, km_host_float((double)q.z));
    km_host_list_push(&list, km_host_float((double)q.w));
    return list;
}

static KmHostValue hv_from_vec2(SummaSpitflatVec2 v) {
    KmHostValue list = km_host_list_new(2u);
    km_host_list_push(&list, km_host_float(v.x));
    km_host_list_push(&list, km_host_float(v.y));
    return list;
}

static bool hv_set_err(char* err_buf, size_t err_cap, const char* msg) {
    if (err_buf && err_cap > 0u) {
        snprintf(err_buf, err_cap, "%s", msg ? msg : "invalid argument");
    }
    return false;
}

static bool hv_parse_body_type_3d(const KmHostValue* v, SummaSpitballBodyType* out) {
    if (!v) {
        return false;
    }
    if (v->kind == KM_HOST_STRING && v->as.string) {
        if (strcmp(v->as.string, "static") == 0) {
            *out = SUMMA_SPITBALL_BODY_STATIC;
            return true;
        }
        if (strcmp(v->as.string, "kinematic") == 0) {
            *out = SUMMA_SPITBALL_BODY_KINEMATIC;
            return true;
        }
        if (strcmp(v->as.string, "dynamic") == 0) {
            *out = SUMMA_SPITBALL_BODY_DYNAMIC;
            return true;
        }
    } else if (v->kind == KM_HOST_INT) {
        if (v->as.integer == 0) {
            *out = SUMMA_SPITBALL_BODY_STATIC;
            return true;
        }
        if (v->as.integer == 1) {
            *out = SUMMA_SPITBALL_BODY_KINEMATIC;
            return true;
        }
        if (v->as.integer == 2) {
            *out = SUMMA_SPITBALL_BODY_DYNAMIC;
            return true;
        }
    }
    return false;
}

static bool hv_parse_body_type_2d(const KmHostValue* v, SummaSpitflatBodyType* out) {
    if (!v) {
        return false;
    }
    if (v->kind == KM_HOST_STRING && v->as.string) {
        if (strcmp(v->as.string, "static") == 0) {
            *out = SUMMA_SPITFLAT_BODY_STATIC;
            return true;
        }
        if (strcmp(v->as.string, "kinematic") == 0) {
            *out = SUMMA_SPITFLAT_BODY_KINEMATIC;
            return true;
        }
        if (strcmp(v->as.string, "dynamic") == 0) {
            *out = SUMMA_SPITFLAT_BODY_DYNAMIC;
            return true;
        }
    } else if (v->kind == KM_HOST_INT) {
        if (v->as.integer == 0) {
            *out = SUMMA_SPITFLAT_BODY_STATIC;
            return true;
        }
        if (v->as.integer == 1) {
            *out = SUMMA_SPITFLAT_BODY_KINEMATIC;
            return true;
        }
        if (v->as.integer == 2) {
            *out = SUMMA_SPITFLAT_BODY_DYNAMIC;
            return true;
        }
    }
    return false;
}

static int64_t sb3_pack_body(SummaSpitballBodyId id) {
    return sb_pack_handle(id.index, id.generation);
}

static SummaSpitballBodyId sb3_unpack_body(int64_t raw) {
    uint32_t idx = 0u, gen = 0u;
    if (!sb_unpack_handle(raw, &idx, &gen)) {
        return SUMMA_SPITBALL_INVALID_BODY_ID;
    }
    return (SummaSpitballBodyId){.index = idx, .generation = gen};
}

static int64_t sb3_pack_joint(SummaSpitballJointId id) {
    return sb_pack_handle(id.index, id.generation);
}

static SummaSpitballJointId sb3_unpack_joint(int64_t raw) {
    uint32_t idx = 0u, gen = 0u;
    if (!sb_unpack_handle(raw, &idx, &gen)) {
        return SUMMA_SPITBALL_INVALID_JOINT_ID;
    }
    return (SummaSpitballJointId){.index = idx, .generation = gen};
}

static int64_t sb2_pack_body(SummaSpitflatBodyId id) {
    return sb_pack_handle(id.index, id.generation);
}

static SummaSpitflatBodyId sb2_unpack_body(int64_t raw) {
    uint32_t idx = 0u, gen = 0u;
    if (!sb_unpack_handle(raw, &idx, &gen)) {
        return summa_spitflat_body_id_null();
    }
    return (SummaSpitflatBodyId){.index = idx, .generation = gen};
}

static int64_t sb2_pack_joint(SummaSpitflatJointId id) {
    return sb_pack_handle(id.index, id.generation);
}

static SummaSpitflatJointId sb2_unpack_joint(int64_t raw) {
    uint32_t idx = 0u, gen = 0u;
    if (!sb_unpack_handle(raw, &idx, &gen)) {
        return summa_spitflat_joint_id_null();
    }
    return (SummaSpitflatJointId){.index = idx, .generation = gen};
}

/* ── 3D Spitball Raw Natives ─────────────────────────────────────────────── */

static bool
sb3_raw_world_create(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext*   ctx = ud;
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    if (argc >= 1u) {
        if (!hv_as_vec3(&argv[0], &cfg.gravity)) {
            return hv_set_err(err, cap, "spitball-world-create: gravity must be (x y z)");
        }
    }
    if (argc >= 2u) {
        uint32_t substeps = cfg.substeps;
        if (!hv_as_u32(&argv[1], &substeps) || substeps == 0u) {
            return hv_set_err(err, cap, "spitball-world-create: substeps must be >= 1");
        }
        cfg.substeps = substeps;
    }
    if (argc >= 3u) {
        uint32_t iters = cfg.solver_iterations;
        if (!hv_as_u32(&argv[2], &iters) || iters == 0u) {
            return hv_set_err(err, cap, "spitball-world-create: solver-iterations must be >= 1");
        }
        cfg.solver_iterations = iters;
    }
    if (argc >= 4u) {
        cfg.allow_sleeping = hv_as_bool(&argv[3]);
    }
    SummaSpitballWorld* w = summa_spitball_world_create(&cfg);
    if (!w) {
        return hv_set_err(err, cap, "spitball-world-create: allocation failed");
    }
    int64_t h = sb_alloc_3d_world(ctx, w);
    if (h == 0) {
        summa_spitball_world_destroy(w);
        return hv_set_err(err, cap, "spitball-world-create: handle table exhausted");
    }
    *out = km_host_int(h);
    return true;
}

static bool
sb3_raw_world_destroy(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    if (argc != 1u || !hv_as_i64(&argv[0], &wh)) {
        return hv_set_err(err, cap, "spitball-world-destroy expects (world)");
    }
    *out = km_host_bool(sb_free_3d_world(ctx, wh));
    return true;
}

static bool
sb3_raw_world_step(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    float                  dt  = 0.0f;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_float(&argv[1], &dt)) {
        return hv_set_err(err, cap, "spitball-world-step expects (world dt)");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (w) {
        summa_spitball_world_step(w, dt);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb3_raw_world_set_gravity(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    SummaSpitballVec3      g   = {};
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec3(&argv[1], &g)) {
        return hv_set_err(err, cap, "spitball-world-set-gravity! expects (world (gx gy gz))");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (w) {
        summa_spitball_world_set_gravity(w, g);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb3_raw_world_gravity(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    if (argc != 1u || !hv_as_i64(&argv[0], &wh)) {
        return hv_set_err(err, cap, "spitball-world-gravity expects (world)");
    }
    const SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (!w) {
        *out = km_host_bool(false);
        return true;
    }
    *out = hv_from_vec3(summa_spitball_world_get_gravity(w));
    return true;
}

static bool
sb3_raw_world_body_count(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    if (argc != 1u || !hv_as_i64(&argv[0], &wh)) {
        return hv_set_err(err, cap, "spitball-world-body-count expects (world)");
    }
    const SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    *out                        = km_host_int(w ? (int64_t)summa_spitball_world_body_count(w) : 0);
    return true;
}

static bool
sb3_raw_world_joint_count(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    if (argc != 1u || !hv_as_i64(&argv[0], &wh)) {
        return hv_set_err(err, cap, "spitball-world-joint-count expects (world)");
    }
    const SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    *out                        = km_host_int(w ? (int64_t)summa_spitball_world_joint_count(w) : 0);
    return true;
}

static bool
sb3_raw_world_bodies(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    if (argc != 1u || !hv_as_i64(&argv[0], &wh)) {
        return hv_set_err(err, cap, "spitball-world-bodies expects (world)");
    }
    const SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (!w) {
        *out = km_host_list_new(0u);
        return true;
    }
    KmHostValue list = km_host_list_new(w->body_count);
    for (size_t i = 0u; i < w->body_cap; ++i) {
        if (w->bodies[i].alive) {
            SummaSpitballBodyId id = {.index = (uint32_t)i, .generation = w->bodies[i].generation};
            km_host_list_push(&list, km_host_int(sb3_pack_body(id)));
        }
    }
    *out = list;
    return true;
}

static bool
sb3_raw_world_joints(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    if (argc != 1u || !hv_as_i64(&argv[0], &wh)) {
        return hv_set_err(err, cap, "spitball-world-joints expects (world)");
    }
    const SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (!w) {
        *out = km_host_list_new(0u);
        return true;
    }
    KmHostValue list = km_host_list_new(w->joint_count);
    for (size_t i = 0u; i < w->joint_cap; ++i) {
        if (w->joints[i].alive) {
            SummaSpitballJointId id = {.index = (uint32_t)i, .generation = w->joints[i].generation};
            km_host_list_push(&list, km_host_int(sb3_pack_joint(id)));
        }
    }
    *out = list;
    return true;
}

static bool sb3_create_body_common(SummaSpitballWorld*   w,
                                   SummaSpitballShape    shape,
                                   SummaSpitballVec3     pos,
                                   SummaSpitballBodyType type,
                                   float                 density,
                                   float                 friction,
                                   float                 restitution,
                                   KmHostValue*          out) {
    if (!w) {
        *out = km_host_int(0);
        return true;
    }
    SummaSpitballBodyDesc desc = summa_spitball_body_desc_default();
    desc.type                  = type;
    desc.shape                 = shape;
    desc.position              = pos;
    desc.density               = density;
    desc.friction              = friction;
    desc.restitution           = restitution;
    SummaSpitballBodyId id     = summa_spitball_world_create_body(w, &desc);
    *out                       = km_host_int(sb3_pack_body(id));
    return true;
}

static bool
sb3_raw_create_sphere(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx    = ud;
    int64_t                wh     = 0;
    SummaSpitballVec3      pos    = {};
    float                  radius = 0.5f, density = 1.0f, friction = 0.5f, restitution = 0.2f;
    SummaSpitballBodyType  type = SUMMA_SPITBALL_BODY_DYNAMIC;
    if (argc < 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec3(&argv[1], &pos) || !hv_as_float(&argv[2], &radius)) {
        return hv_set_err(err, cap, "spitball-create-sphere expects (world pos radius ...)");
    }
    if (argc >= 4u && !hv_parse_body_type_3d(&argv[3], &type)) {
        return hv_set_err(err, cap, "spitball-create-sphere: invalid body type");
    }
    if (argc >= 5u && !hv_as_float(&argv[4], &density)) {
        return hv_set_err(err, cap, "spitball-create-sphere: invalid density");
    }
    if (argc >= 6u && !hv_as_float(&argv[5], &friction)) {
        return hv_set_err(err, cap, "spitball-create-sphere: invalid friction");
    }
    if (argc >= 7u && !hv_as_float(&argv[6], &restitution)) {
        return hv_set_err(err, cap, "spitball-create-sphere: invalid restitution");
    }
    return sb3_create_body_common(sb_lookup_3d_world(ctx, wh),
                                  summa_spitball_shape_sphere(radius),
                                  pos,
                                  type,
                                  density,
                                  friction,
                                  restitution,
                                  out);
}

static bool
sb3_raw_create_box(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    SummaSpitballVec3      pos = {}, he = {};
    float                  density = 1.0f, friction = 0.5f, restitution = 0.2f;
    SummaSpitballBodyType  type = SUMMA_SPITBALL_BODY_DYNAMIC;
    if (argc < 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec3(&argv[1], &pos) || !hv_as_vec3(&argv[2], &he)) {
        return hv_set_err(err, cap, "spitball-create-box expects (world pos half-extents ...)");
    }
    if (argc >= 4u && !hv_parse_body_type_3d(&argv[3], &type)) {
        return hv_set_err(err, cap, "spitball-create-box: invalid body type");
    }
    if (argc >= 5u && !hv_as_float(&argv[4], &density)) {
        return hv_set_err(err, cap, "spitball-create-box: invalid density");
    }
    if (argc >= 6u && !hv_as_float(&argv[5], &friction)) {
        return hv_set_err(err, cap, "spitball-create-box: invalid friction");
    }
    if (argc >= 7u && !hv_as_float(&argv[6], &restitution)) {
        return hv_set_err(err, cap, "spitball-create-box: invalid restitution");
    }
    return sb3_create_body_common(
        sb_lookup_3d_world(ctx, wh), summa_spitball_shape_box(he), pos, type, density, friction, restitution, out);
}

static bool
sb3_raw_create_capsule(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx    = ud;
    int64_t                wh     = 0;
    SummaSpitballVec3      pos    = {};
    float                  radius = 0.35f, half_height = 0.5f;
    float                  density = 1.0f, friction = 0.5f, restitution = 0.2f;
    SummaSpitballBodyType  type = SUMMA_SPITBALL_BODY_DYNAMIC;
    if (argc < 4u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec3(&argv[1], &pos) || !hv_as_float(&argv[2], &radius) ||
        !hv_as_float(&argv[3], &half_height)) {
        return hv_set_err(err, cap, "spitball-create-capsule expects (world pos radius half-height ...)");
    }
    if (argc >= 5u && !hv_parse_body_type_3d(&argv[4], &type)) {
        return hv_set_err(err, cap, "spitball-create-capsule: invalid body type");
    }
    if (argc >= 6u && !hv_as_float(&argv[5], &density)) {
        return hv_set_err(err, cap, "spitball-create-capsule: invalid density");
    }
    if (argc >= 7u && !hv_as_float(&argv[6], &friction)) {
        return hv_set_err(err, cap, "spitball-create-capsule: invalid friction");
    }
    if (argc >= 8u && !hv_as_float(&argv[7], &restitution)) {
        return hv_set_err(err, cap, "spitball-create-capsule: invalid restitution");
    }
    return sb3_create_body_common(sb_lookup_3d_world(ctx, wh),
                                  summa_spitball_shape_capsule(radius, half_height),
                                  pos,
                                  type,
                                  density,
                                  friction,
                                  restitution,
                                  out);
}

static bool
sb3_raw_create_plane(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx  = ud;
    int64_t                wh   = 0;
    SummaSpitballVec3      nrm  = {};
    float                  dist = 0.0f, friction = 0.6f, restitution = 0.1f;
    if (argc < 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec3(&argv[1], &nrm) || !hv_as_float(&argv[2], &dist)) {
        return hv_set_err(err, cap, "spitball-create-plane expects (world normal distance [friction restitution])");
    }
    if (argc >= 4u && !hv_as_float(&argv[3], &friction)) {
        return hv_set_err(err, cap, "spitball-create-plane: invalid friction");
    }
    if (argc >= 5u && !hv_as_float(&argv[4], &restitution)) {
        return hv_set_err(err, cap, "spitball-create-plane: invalid restitution");
    }
    return sb3_create_body_common(sb_lookup_3d_world(ctx, wh),
                                  summa_spitball_shape_plane(nrm, dist),
                                  summa_spitball_vec3_zero(),
                                  SUMMA_SPITBALL_BODY_STATIC,
                                  1.0f,
                                  friction,
                                  restitution,
                                  out);
}

static bool
sb3_raw_create_convex_hull(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    SummaSpitballVec3      pos = {};
    if (argc < 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec3(&argv[1], &pos) || argv[2].kind != KM_HOST_LIST) {
        return hv_set_err(err, cap, "spitball-create-convex-hull expects (world pos ((x y z) ...) ...)");
    }
    SummaSpitballVec3 verts[SUMMA_SPITBALL_MAX_HULL_VERTICES] = {};
    size_t            n                                       = argv[2].as.list.count;
    if (n > SUMMA_SPITBALL_MAX_HULL_VERTICES) {
        n = SUMMA_SPITBALL_MAX_HULL_VERTICES;
    }
    for (size_t i = 0u; i < n; ++i) {
        if (!hv_as_vec3(&argv[2].as.list.items[i], &verts[i])) {
            return hv_set_err(err, cap, "spitball-create-convex-hull: invalid vertex");
        }
    }
    SummaSpitballBodyType type    = SUMMA_SPITBALL_BODY_DYNAMIC;
    float                 density = 1.0f, friction = 0.5f, restitution = 0.2f;
    if (argc >= 4u && !hv_parse_body_type_3d(&argv[3], &type)) {
        return hv_set_err(err, cap, "spitball-create-convex-hull: invalid body type");
    }
    if (argc >= 5u && !hv_as_float(&argv[4], &density)) {
        return hv_set_err(err, cap, "spitball-create-convex-hull: invalid density");
    }
    if (argc >= 6u && !hv_as_float(&argv[5], &friction)) {
        return hv_set_err(err, cap, "spitball-create-convex-hull: invalid friction");
    }
    if (argc >= 7u && !hv_as_float(&argv[6], &restitution)) {
        return hv_set_err(err, cap, "spitball-create-convex-hull: invalid restitution");
    }
    return sb3_create_body_common(sb_lookup_3d_world(ctx, wh),
                                  summa_spitball_shape_convex_hull(verts, (uint32_t)n),
                                  pos,
                                  type,
                                  density,
                                  friction,
                                  restitution,
                                  out);
}

static bool
sb3_raw_destroy_body(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitball-destroy-body expects (world body)");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    *out                  = km_host_bool(w ? summa_spitball_world_destroy_body(w, sb3_unpack_body(bh)) : false);
    return true;
}

static bool
sb3_raw_body_valid(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitball-body-valid? expects (world body)");
    }
    const SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    *out                        = km_host_bool(w ? summa_spitball_body_is_valid(w, sb3_unpack_body(bh)) : false);
    return true;
}

static const char* sb3_body_type_str(SummaSpitballBodyType t) {
    switch (t) {
    case SUMMA_SPITBALL_BODY_STATIC:
        return "static";
    case SUMMA_SPITBALL_BODY_KINEMATIC:
        return "kinematic";
    case SUMMA_SPITBALL_BODY_DYNAMIC:
    default:
        return "dynamic";
    }
}

static bool
sb3_raw_body_type(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitball-body-type expects (world body)");
    }
    const SummaSpitballWorld* w  = sb_lookup_3d_world(ctx, wh);
    SummaSpitballBodyId       id = sb3_unpack_body(bh);
    const SummaSpitballBody*  b  = summa_spitball__get_body(w, id);
    if (!b) {
        *out = km_host_bool(false);
        return true;
    }
    *out = km_host_string_dup(sb3_body_type_str(b->type));
    return true;
}

static bool
sb3_raw_body_shape_info(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitball-body-shape-info expects (world body)");
    }
    const SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    const SummaSpitballBody*  b = summa_spitball__get_body(w, sb3_unpack_body(bh));
    if (!b) {
        *out = km_host_bool(false);
        return true;
    }
    const SummaSpitballShape* s = &b->shape;
    switch (s->type) {
    case SUMMA_SPITBALL_SHAPE_SPHERE: {
        KmHostValue list = km_host_list_new(2u);
        km_host_list_push(&list, km_host_string_dup("sphere"));
        km_host_list_push(&list, km_host_float((double)s->as.sphere.radius));
        *out = list;
        return true;
    }
    case SUMMA_SPITBALL_SHAPE_BOX: {
        KmHostValue list = km_host_list_new(4u);
        km_host_list_push(&list, km_host_string_dup("box"));
        km_host_list_push(&list, km_host_float((double)s->as.box.half_extents.x));
        km_host_list_push(&list, km_host_float((double)s->as.box.half_extents.y));
        km_host_list_push(&list, km_host_float((double)s->as.box.half_extents.z));
        *out = list;
        return true;
    }
    case SUMMA_SPITBALL_SHAPE_CAPSULE: {
        KmHostValue list = km_host_list_new(3u);
        km_host_list_push(&list, km_host_string_dup("capsule"));
        km_host_list_push(&list, km_host_float((double)s->as.capsule.radius));
        km_host_list_push(&list, km_host_float((double)s->as.capsule.half_height));
        *out = list;
        return true;
    }
    case SUMMA_SPITBALL_SHAPE_PLANE: {
        KmHostValue list = km_host_list_new(5u);
        km_host_list_push(&list, km_host_string_dup("plane"));
        km_host_list_push(&list, km_host_float((double)s->as.plane.normal.x));
        km_host_list_push(&list, km_host_float((double)s->as.plane.normal.y));
        km_host_list_push(&list, km_host_float((double)s->as.plane.normal.z));
        km_host_list_push(&list, km_host_float((double)s->as.plane.distance));
        *out = list;
        return true;
    }
    case SUMMA_SPITBALL_SHAPE_CONVEX_HULL: {
        KmHostValue verts = km_host_list_new(s->as.hull.vertex_count);
        for (uint32_t i = 0u; i < s->as.hull.vertex_count; ++i) {
            km_host_list_push(&verts, hv_from_vec3(s->as.hull.vertices[i]));
        }
        KmHostValue faces = km_host_list_new(s->as.hull.face_count);
        for (uint32_t i = 0u; i < s->as.hull.face_count; ++i) {
            const SummaSpitballHullFace* f  = &s->as.hull.faces[i];
            KmHostValue                  fe = km_host_list_new(6u);
            km_host_list_push(&fe, km_host_int((int64_t)f->v0));
            km_host_list_push(&fe, km_host_int((int64_t)f->v1));
            km_host_list_push(&fe, km_host_int((int64_t)f->v2));
            km_host_list_push(&fe, km_host_float((double)f->normal.x));
            km_host_list_push(&fe, km_host_float((double)f->normal.y));
            km_host_list_push(&fe, km_host_float((double)f->normal.z));
            km_host_list_push(&faces, fe);
        }
        KmHostValue list = km_host_list_new(3u);
        km_host_list_push(&list, km_host_string_dup("convex-hull"));
        km_host_list_push(&list, verts);
        km_host_list_push(&list, faces);
        *out = list;
        return true;
    }
    default:
        *out = km_host_bool(false);
        return true;
    }
}

static bool
sb3_raw_body_position(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitball-body-position expects (world body)");
    }
    const SummaSpitballWorld* w  = sb_lookup_3d_world(ctx, wh);
    SummaSpitballBodyId       id = sb3_unpack_body(bh);
    if (!w || !summa_spitball_body_is_valid(w, id)) {
        *out = km_host_bool(false);
        return true;
    }
    *out = hv_from_vec3(summa_spitball_body_get_position(w, id));
    return true;
}

static bool
sb3_raw_body_set_position(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    SummaSpitballVec3      pos = {};
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_vec3(&argv[2], &pos)) {
        return hv_set_err(err, cap, "spitball-body-set-position! expects (world body (x y z))");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (w) {
        summa_spitball_body_set_position(w, sb3_unpack_body(bh), pos);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb3_raw_body_orientation(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitball-body-orientation expects (world body)");
    }
    const SummaSpitballWorld* w  = sb_lookup_3d_world(ctx, wh);
    SummaSpitballBodyId       id = sb3_unpack_body(bh);
    if (!w || !summa_spitball_body_is_valid(w, id)) {
        *out = km_host_bool(false);
        return true;
    }
    *out = hv_from_quat(summa_spitball_body_get_rotation(w, id));
    return true;
}

static bool
sb3_raw_body_set_orientation(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    SummaSpitballQuat      q = {};
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_quat(&argv[2], &q)) {
        return hv_set_err(err, cap, "spitball-body-set-orientation! expects (world body (x y z w))");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (w) {
        summa_spitball_body_set_rotation(w, sb3_unpack_body(bh), q);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb3_raw_body_transform(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitball-body-transform expects (world body)");
    }
    const SummaSpitballWorld* w  = sb_lookup_3d_world(ctx, wh);
    SummaSpitballBodyId       id = sb3_unpack_body(bh);
    if (!w || !summa_spitball_body_is_valid(w, id)) {
        *out = km_host_bool(false);
        return true;
    }
    SummaSpitballTransform xf   = summa_spitball_body_get_transform(w, id);
    KmHostValue            list = km_host_list_new(2u);
    km_host_list_push(&list, hv_from_vec3(xf.position));
    km_host_list_push(&list, hv_from_quat(xf.rotation));
    *out = list;
    return true;
}

static bool
sb3_raw_body_render_matrix(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitball-body-render-matrix expects (world body)");
    }
    const SummaSpitballWorld* w  = sb_lookup_3d_world(ctx, wh);
    SummaSpitballBodyId       id = sb3_unpack_body(bh);
    if (!w || !summa_spitball_body_is_valid(w, id)) {
        *out = km_host_bool(false);
        return true;
    }
    SummaSpitballMat4 mat  = summa_spitball_body_get_render_matrix(w, id);
    KmHostValue       list = km_host_list_new(16u);
    for (size_t i = 0u; i < 16u; ++i) {
        km_host_list_push(&list, km_host_float((double)mat.m[i]));
    }
    *out = list;
    return true;
}

static bool
sb3_raw_body_aabb(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitball-body-aabb expects (world body)");
    }
    const SummaSpitballWorld* w  = sb_lookup_3d_world(ctx, wh);
    SummaSpitballBodyId       id = sb3_unpack_body(bh);
    if (!w || !summa_spitball_body_is_valid(w, id)) {
        *out = km_host_bool(false);
        return true;
    }
    SummaSpitballAabb ab   = summa_spitball_body_get_aabb(w, id);
    KmHostValue       list = km_host_list_new(2u);
    km_host_list_push(&list, hv_from_vec3(ab.min));
    km_host_list_push(&list, hv_from_vec3(ab.max));
    *out = list;
    return true;
}

static bool
sb3_raw_body_velocity(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitball-body-velocity expects (world body)");
    }
    const SummaSpitballWorld* w  = sb_lookup_3d_world(ctx, wh);
    SummaSpitballBodyId       id = sb3_unpack_body(bh);
    if (!w || !summa_spitball_body_is_valid(w, id)) {
        *out = km_host_bool(false);
        return true;
    }
    *out = hv_from_vec3(summa_spitball_body_get_linear_velocity(w, id));
    return true;
}

static bool
sb3_raw_body_set_velocity(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    SummaSpitballVec3      v = {};
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_vec3(&argv[2], &v)) {
        return hv_set_err(err, cap, "spitball-body-set-velocity! expects (world body (vx vy vz))");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (w) {
        summa_spitball_body_set_linear_velocity(w, sb3_unpack_body(bh), v);
    }
    *out = km_host_nil();
    return true;
}

static bool sb3_raw_body_angular_velocity(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitball-body-angular-velocity expects (world body)");
    }
    const SummaSpitballWorld* w  = sb_lookup_3d_world(ctx, wh);
    SummaSpitballBodyId       id = sb3_unpack_body(bh);
    if (!w || !summa_spitball_body_is_valid(w, id)) {
        *out = km_host_bool(false);
        return true;
    }
    *out = hv_from_vec3(summa_spitball_body_get_angular_velocity(w, id));
    return true;
}

static bool sb3_raw_body_set_angular_velocity(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    SummaSpitballVec3      v = {};
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_vec3(&argv[2], &v)) {
        return hv_set_err(err, cap, "spitball-body-set-angular-velocity! expects (world body (wx wy wz))");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (w) {
        summa_spitball_body_set_angular_velocity(w, sb3_unpack_body(bh), v);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb3_raw_body_mass(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitball-body-mass expects (world body)");
    }
    const SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    *out = km_host_float(w ? (double)summa_spitball_body_get_mass(w, sb3_unpack_body(bh)) : 0.0);
    return true;
}

static bool
sb3_raw_body_set_material(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    float                  friction = 0.5f, restitution = 0.0f;
    if (argc < 4u || argc > 5u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) ||
        !hv_as_float(&argv[2], &friction) || !hv_as_float(&argv[3], &restitution)) {
        return hv_set_err(
            err, cap, "spitball-body-set-material! expects (world body friction restitution [grav-scale])");
    }
    float gscale = 1.0f;
    if (argc == 5u && !hv_as_float(&argv[4], &gscale)) {
        return hv_set_err(err, cap, "spitball-body-set-material!: invalid gravity scale");
    }
    SummaSpitballWorld* w  = sb_lookup_3d_world(ctx, wh);
    SummaSpitballBodyId id = sb3_unpack_body(bh);
    if (w) {
        summa_spitball_body_set_friction(w, id, friction);
        summa_spitball_body_set_restitution(w, id, restitution);
        if (argc == 5u) {
            summa_spitball_body_set_gravity_scale(w, id, gscale);
        }
    }
    *out = km_host_nil();
    return true;
}

static bool
sb3_raw_body_set_damping(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    float                  ld = 0.0f, ad = 0.0f;
    if (argc != 4u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_float(&argv[2], &ld) ||
        !hv_as_float(&argv[3], &ad)) {
        return hv_set_err(err, cap, "spitball-body-set-damping! expects (world body lin-damping ang-damping)");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (w) {
        summa_spitball_body_set_damping(w, sb3_unpack_body(bh), ld, ad);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb3_raw_body_set_axis_locks(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    uint32_t               lm = 0u, am = 0u;
    if (argc != 4u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_u32(&argv[2], &lm) ||
        !hv_as_u32(&argv[3], &am)) {
        return hv_set_err(err, cap, "spitball-body-set-axis-locks! expects (world body lin-mask ang-mask)");
    }
    SummaSpitballWorld* w  = sb_lookup_3d_world(ctx, wh);
    SummaSpitballBodyId id = sb3_unpack_body(bh);
    if (w) {
        summa_spitball_body_set_linear_lock_mask(w, id, (uint8_t)(lm & 0xFFu));
        summa_spitball_body_set_angular_lock_mask(w, id, (uint8_t)(am & 0xFFu));
    }
    *out = km_host_nil();
    return true;
}

static bool
sb3_raw_body_set_filter(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    uint32_t               cat = 1u, mask = 0xFFFFFFFFu;
    if (argc != 4u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_u32(&argv[2], &cat) ||
        !hv_as_u32(&argv[3], &mask)) {
        return hv_set_err(err, cap, "spitball-body-set-filter! expects (world body category mask)");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (w) {
        summa_spitball_body_set_collision_filter(w, sb3_unpack_body(bh), cat, mask);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb3_raw_body_set_sensor(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitball-body-set-sensor! expects (world body is-sensor?)");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (w) {
        summa_spitball_body_set_sensor(w, sb3_unpack_body(bh), hv_as_bool(&argv[2]));
    }
    *out = km_host_nil();
    return true;
}

static bool
sb3_raw_body_bullet(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitball-body-bullet? expects (world body)");
    }
    const SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    *out                        = km_host_bool(w ? summa_spitball_body_is_bullet(w, sb3_unpack_body(bh)) : false);
    return true;
}

static bool
sb3_raw_body_set_bullet(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitball-body-set-bullet! expects (world body is-bullet?)");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (w) {
        summa_spitball_body_set_bullet(w, sb3_unpack_body(bh), hv_as_bool(&argv[2]));
    }
    *out = km_host_nil();
    return true;
}

static bool
sb3_raw_body_sleeping(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitball-body-sleeping? expects (world body)");
    }
    const SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    *out                        = km_host_bool(w ? summa_spitball_body_is_sleeping(w, sb3_unpack_body(bh)) : false);
    return true;
}

static bool
sb3_raw_body_wake(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitball-body-wake! expects (world body)");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (w) {
        summa_spitball_body_wake(w, sb3_unpack_body(bh));
    }
    *out = km_host_nil();
    return true;
}

static bool
sb3_raw_apply_force(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    SummaSpitballVec3      f = {};
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_vec3(&argv[2], &f)) {
        return hv_set_err(err, cap, "spitball-apply-force! expects (world body (fx fy fz))");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (w) {
        summa_spitball_body_apply_force(w, sb3_unpack_body(bh), f);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb3_raw_apply_force_at_point(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    SummaSpitballVec3      f = {}, p = {};
    if (argc != 4u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_vec3(&argv[2], &f) ||
        !hv_as_vec3(&argv[3], &p)) {
        return hv_set_err(err, cap, "spitball-apply-force-at-point! expects (world body force point)");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (w) {
        summa_spitball_body_apply_force_at_point(w, sb3_unpack_body(bh), f, p);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb3_raw_apply_torque(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    SummaSpitballVec3      t = {};
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_vec3(&argv[2], &t)) {
        return hv_set_err(err, cap, "spitball-apply-torque! expects (world body (tx ty tz))");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (w) {
        summa_spitball_body_apply_torque(w, sb3_unpack_body(bh), t);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb3_raw_apply_impulse(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    SummaSpitballVec3      j = {};
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_vec3(&argv[2], &j)) {
        return hv_set_err(err, cap, "spitball-apply-impulse! expects (world body (ix iy iz))");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (w) {
        summa_spitball_body_apply_impulse(w, sb3_unpack_body(bh), j);
    }
    *out = km_host_nil();
    return true;
}

static bool sb3_raw_apply_impulse_at_point(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    SummaSpitballVec3      j = {}, p = {};
    if (argc != 4u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_vec3(&argv[2], &j) ||
        !hv_as_vec3(&argv[3], &p)) {
        return hv_set_err(err, cap, "spitball-apply-impulse-at-point! expects (world body impulse point)");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (w) {
        summa_spitball_body_apply_impulse_at_point(w, sb3_unpack_body(bh), j, p);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb3_raw_create_point_joint(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, ba = 0, bb = 0;
    SummaSpitballVec3      aa = {}, ab = {};
    if (argc < 5u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &ba) || !hv_as_i64(&argv[2], &bb) ||
        !hv_as_vec3(&argv[3], &aa) || !hv_as_vec3(&argv[4], &ab)) {
        return hv_set_err(err, cap, "spitball-create-point-joint expects (world body-a body-b anchor-a anchor-b)");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (!w) {
        *out = km_host_int(0);
        return true;
    }
    SummaSpitballJointDesc desc = summa_spitball_joint_desc_default(SUMMA_SPITBALL_JOINT_POINT);
    desc.body_a                 = sb3_unpack_body(ba);
    desc.body_b                 = sb3_unpack_body(bb);
    desc.local_anchor_a         = aa;
    desc.local_anchor_b         = ab;
    if (argc >= 6u) {
        desc.collide_connected = hv_as_bool(&argv[5]);
    }
    *out = km_host_int(sb3_pack_joint(summa_spitball_world_create_joint(w, &desc)));
    return true;
}

static bool sb3_raw_create_distance_joint(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, ba = 0, bb = 0;
    SummaSpitballVec3      aa = {}, ab = {};
    if (argc < 5u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &ba) || !hv_as_i64(&argv[2], &bb) ||
        !hv_as_vec3(&argv[3], &aa) || !hv_as_vec3(&argv[4], &ab)) {
        return hv_set_err(
            err, cap, "spitball-create-distance-joint expects (world body-a body-b anchor-a anchor-b [rest-len])");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (!w) {
        *out = km_host_int(0);
        return true;
    }
    SummaSpitballJointDesc desc = summa_spitball_joint_desc_default(SUMMA_SPITBALL_JOINT_DISTANCE);
    desc.body_a                 = sb3_unpack_body(ba);
    desc.body_b                 = sb3_unpack_body(bb);
    desc.local_anchor_a         = aa;
    desc.local_anchor_b         = ab;
    if (argc >= 6u && !hv_as_float(&argv[5], &desc.rest_length)) {
        return hv_set_err(err, cap, "spitball-create-distance-joint: invalid rest length");
    }
    if (argc >= 7u) {
        desc.collide_connected = hv_as_bool(&argv[6]);
    }
    *out = km_host_int(sb3_pack_joint(summa_spitball_world_create_joint(w, &desc)));
    return true;
}

static bool
sb3_raw_create_spring_joint(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, ba = 0, bb = 0;
    SummaSpitballVec3      aa = {}, ab = {};
    if (argc < 5u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &ba) || !hv_as_i64(&argv[2], &bb) ||
        !hv_as_vec3(&argv[3], &aa) || !hv_as_vec3(&argv[4], &ab)) {
        return hv_set_err(
            err, cap, "spitball-create-spring-joint expects (world body-a body-b anchor-a anchor-b ...)");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (!w) {
        *out = km_host_int(0);
        return true;
    }
    SummaSpitballJointDesc desc = summa_spitball_joint_desc_default(SUMMA_SPITBALL_JOINT_SPRING);
    desc.body_a                 = sb3_unpack_body(ba);
    desc.body_b                 = sb3_unpack_body(bb);
    desc.local_anchor_a         = aa;
    desc.local_anchor_b         = ab;
    if (argc >= 6u && !hv_as_float(&argv[5], &desc.rest_length)) {
        return hv_set_err(err, cap, "spitball-create-spring-joint: invalid rest length");
    }
    if (argc >= 7u && !hv_as_float(&argv[6], &desc.stiffness)) {
        return hv_set_err(err, cap, "spitball-create-spring-joint: invalid stiffness");
    }
    if (argc >= 8u && !hv_as_float(&argv[7], &desc.damping)) {
        return hv_set_err(err, cap, "spitball-create-spring-joint: invalid damping");
    }
    if (argc >= 9u) {
        desc.collide_connected = hv_as_bool(&argv[8]);
    }
    *out = km_host_int(sb3_pack_joint(summa_spitball_world_create_joint(w, &desc)));
    return true;
}

static bool sb3_create_axis_joint_common(SummaSpitballJointType type,
                                         const char*            fn_name,
                                         size_t                 argc,
                                         const KmHostValue*     argv,
                                         KmHostValue*           out,
                                         char*                  err,
                                         size_t                 cap,
                                         SpitballSchemeContext* ctx) {
    int64_t           wh = 0, ba = 0, bb = 0;
    SummaSpitballVec3 aa = {}, ab = {}, axa = {0.0f, 1.0f, 0.0f}, axb = {0.0f, 1.0f, 0.0f};
    if (argc < 5u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &ba) || !hv_as_i64(&argv[2], &bb) ||
        !hv_as_vec3(&argv[3], &aa) || !hv_as_vec3(&argv[4], &ab)) {
        snprintf(err, cap, "%s expects (world body-a body-b anchor-a anchor-b [axis-a axis-b ...])", fn_name);
        return false;
    }
    if (argc >= 6u) {
        if (!hv_as_vec3(&argv[5], &axa)) {
            snprintf(err, cap, "%s: invalid axis-a", fn_name);
            return false;
        }
        axb = axa;
    }
    if (argc >= 7u && !hv_as_vec3(&argv[6], &axb)) {
        snprintf(err, cap, "%s: invalid axis-b", fn_name);
        return false;
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (!w) {
        *out = km_host_int(0);
        return true;
    }
    SummaSpitballJointDesc desc = summa_spitball_joint_desc_default(type);
    desc.body_a                 = sb3_unpack_body(ba);
    desc.body_b                 = sb3_unpack_body(bb);
    desc.local_anchor_a         = aa;
    desc.local_anchor_b         = ab;
    desc.local_axis_a           = axa;
    desc.local_axis_b           = axb;
    if (argc >= 8u) {
        desc.enable_limits = hv_as_bool(&argv[7]);
    }
    if (argc >= 9u && !hv_as_float(&argv[8], &desc.lower_limit)) {
        snprintf(err, cap, "%s: invalid lower limit", fn_name);
        return false;
    }
    if (argc >= 10u && !hv_as_float(&argv[9], &desc.upper_limit)) {
        snprintf(err, cap, "%s: invalid upper limit", fn_name);
        return false;
    }
    if (argc >= 11u) {
        desc.enable_motor = hv_as_bool(&argv[10]);
    }
    if (argc >= 12u && !hv_as_float(&argv[11], &desc.motor_speed)) {
        snprintf(err, cap, "%s: invalid motor speed", fn_name);
        return false;
    }
    if (argc >= 13u && !hv_as_float(&argv[12], &desc.max_motor_force)) {
        snprintf(err, cap, "%s: invalid max motor force", fn_name);
        return false;
    }
    if (argc >= 14u) {
        desc.collide_connected = hv_as_bool(&argv[13]);
    }
    if (argc >= 15u && !hv_as_float(&argv[14], &desc.motor_damping)) {
        snprintf(err, cap, "%s: invalid motor damping", fn_name);
        return false;
    }
    if (argc >= 16u && !hv_as_float(&argv[15], &desc.break_impulse)) {
        snprintf(err, cap, "%s: invalid break impulse", fn_name);
        return false;
    }
    *out = km_host_int(sb3_pack_joint(summa_spitball_world_create_joint(w, &desc)));
    return true;
}

static bool
sb3_raw_create_hinge_joint(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    return sb3_create_axis_joint_common(
        SUMMA_SPITBALL_JOINT_HINGE, "spitball-create-hinge-joint", argc, argv, out, err, cap, ud);
}

static bool
sb3_raw_create_slider_joint(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    return sb3_create_axis_joint_common(
        SUMMA_SPITBALL_JOINT_SLIDER, "spitball-create-slider-joint", argc, argv, out, err, cap, ud);
}

static bool
sb3_raw_destroy_joint(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh)) {
        return hv_set_err(err, cap, "spitball-destroy-joint expects (world joint)");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    *out                  = km_host_bool(w ? summa_spitball_world_destroy_joint(w, sb3_unpack_joint(jh)) : false);
    return true;
}

static bool
sb3_raw_joint_valid(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh)) {
        return hv_set_err(err, cap, "spitball-joint-valid? expects (world joint)");
    }
    const SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    *out                        = km_host_bool(w ? summa_spitball_joint_is_valid(w, sb3_unpack_joint(jh)) : false);
    return true;
}

static bool
sb3_raw_joint_set_limits(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    float                  lo = 0.0f, hi = 0.0f;
    if (argc != 5u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh) || !hv_as_float(&argv[3], &lo) ||
        !hv_as_float(&argv[4], &hi)) {
        return hv_set_err(err, cap, "spitball-joint-set-limits! expects (world joint enable? lower upper)");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (w) {
        summa_spitball_joint_set_limits(w, sb3_unpack_joint(jh), hv_as_bool(&argv[2]), lo, hi);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb3_raw_joint_set_motor(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    float                  spd = 0.0f, max_f = 0.0f;
    if (argc != 5u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh) || !hv_as_float(&argv[3], &spd) ||
        !hv_as_float(&argv[4], &max_f)) {
        return hv_set_err(err, cap, "spitball-joint-set-motor! expects (world joint enable? speed max-force)");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (w) {
        summa_spitball_joint_set_motor(w, sb3_unpack_joint(jh), hv_as_bool(&argv[2]), spd, max_f);
    }
    *out = km_host_nil();
    return true;
}

static bool sb3_raw_joint_set_motor_damping(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    float                  damp = 0.0f;
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh) || !hv_as_float(&argv[2], &damp)) {
        return hv_set_err(err, cap, "spitball-joint-set-motor-damping! expects (world joint damping)");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (w) {
        summa_spitball_joint_set_motor_damping(w, sb3_unpack_joint(jh), damp);
    }
    *out = km_host_nil();
    return true;
}

static bool sb3_raw_joint_set_break_impulse(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    float                  bi = 0.0f;
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh) || !hv_as_float(&argv[2], &bi)) {
        return hv_set_err(err, cap, "spitball-joint-set-break-impulse! expects (world joint break-impulse)");
    }
    SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (w) {
        summa_spitball_joint_set_break_impulse(w, sb3_unpack_joint(jh), bi);
    }
    *out = km_host_nil();
    return true;
}

static bool sb3_raw_joint_reaction_impulse(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh)) {
        return hv_set_err(err, cap, "spitball-joint-reaction-impulse expects (world joint)");
    }
    const SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    *out = km_host_float(w ? (double)summa_spitball_joint_get_reaction_impulse(w, sb3_unpack_joint(jh)) : 0.0);
    return true;
}

static bool
sb3_raw_joint_hinge_angle(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh)) {
        return hv_set_err(err, cap, "spitball-joint-hinge-angle expects (world joint)");
    }
    const SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    *out = km_host_float(w ? (double)summa_spitball_joint_get_hinge_angle(w, sb3_unpack_joint(jh)) : 0.0);
    return true;
}

static bool sb3_raw_joint_slider_position(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh)) {
        return hv_set_err(err, cap, "spitball-joint-slider-position expects (world joint)");
    }
    const SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    *out = km_host_float(w ? (double)summa_spitball_joint_get_slider_position(w, sb3_unpack_joint(jh)) : 0.0);
    return true;
}

static const char* sb3_joint_type_str(SummaSpitballJointType t) {
    switch (t) {
    case SUMMA_SPITBALL_JOINT_POINT:
        return "point";
    case SUMMA_SPITBALL_JOINT_DISTANCE:
        return "distance";
    case SUMMA_SPITBALL_JOINT_SPRING:
        return "spring";
    case SUMMA_SPITBALL_JOINT_HINGE:
        return "hinge";
    case SUMMA_SPITBALL_JOINT_SLIDER:
    default:
        return "slider";
    }
}

static bool
sb3_raw_joint_anchors(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh)) {
        return hv_set_err(err, cap, "spitball-joint-anchors expects (world joint)");
    }
    const SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    const SummaSpitballJoint* j = summa_spitball__get_joint(w, sb3_unpack_joint(jh));
    if (!j) {
        *out = km_host_bool(false);
        return true;
    }
    const SummaSpitballBody* a = summa_spitball__get_body(w, j->body_a);
    const SummaSpitballBody* b = summa_spitball__get_body(w, j->body_b);
    if (!a || !b) {
        *out = km_host_bool(false);
        return true;
    }
    SummaSpitballVec3 wa   = summa_spitball_transform_point(a->transform, j->local_anchor_a);
    SummaSpitballVec3 wb   = summa_spitball_transform_point(b->transform, j->local_anchor_b);
    KmHostValue       list = km_host_list_new(5u);
    km_host_list_push(&list, km_host_string_dup(sb3_joint_type_str(j->type)));
    km_host_list_push(&list, km_host_int(sb3_pack_body(j->body_a)));
    km_host_list_push(&list, km_host_int(sb3_pack_body(j->body_b)));
    km_host_list_push(&list, hv_from_vec3(wa));
    km_host_list_push(&list, hv_from_vec3(wb));
    *out = list;
    return true;
}

static bool sb3_parse_query_filter(
    size_t argc, const KmHostValue* argv, size_t start, SummaSpitballQueryFilter* out, char* err, size_t cap) {
    *out = summa_spitball_query_filter_default();
    if (argc > start && !hv_as_u32(&argv[start], &out->category_mask)) {
        return hv_set_err(err, cap, "invalid category mask");
    }
    if (argc > start + 1u) {
        out->include_sensors = hv_as_bool(&argv[start + 1u]);
    }
    if (argc > start + 2u) {
        int64_t ig = 0;
        if (!hv_as_i64(&argv[start + 2u], &ig)) {
            return hv_set_err(err, cap, "invalid ignore body");
        }
        out->ignore_body = sb3_unpack_body(ig);
    }
    return true;
}

static KmHostValue sb3_hit_to_host(const SummaSpitballRaycastHit* h) {
    KmHostValue list = km_host_list_new(5u);
    km_host_list_push(&list, km_host_int(sb3_pack_body(h->body_id)));
    km_host_list_push(&list, km_host_float((double)h->fraction));
    km_host_list_push(&list, km_host_float((double)h->distance));
    km_host_list_push(&list, hv_from_vec3(h->point));
    km_host_list_push(&list, hv_from_vec3(h->normal));
    return list;
}

static bool
sb3_raw_raycast_closest(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext*   ctx = ud;
    int64_t                  wh  = 0;
    SummaSpitballVec3        org = {}, dir = {};
    float                    max_dist = 100.0f;
    SummaSpitballQueryFilter flt      = {};
    if (argc < 4u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec3(&argv[1], &org) || !hv_as_vec3(&argv[2], &dir) ||
        !hv_as_float(&argv[3], &max_dist)) {
        return hv_set_err(err, cap, "spitball-raycast-closest expects (world origin dir max-dist ...)");
    }
    if (!sb3_parse_query_filter(argc, argv, 4u, &flt, err, cap)) {
        return false;
    }
    const SummaSpitballWorld* w   = sb_lookup_3d_world(ctx, wh);
    SummaSpitballRaycastHit   hit = {};
    if (!w || !summa_spitball_raycast_closest(w, org, dir, max_dist, flt, &hit)) {
        *out = km_host_bool(false);
        return true;
    }
    *out = sb3_hit_to_host(&hit);
    return true;
}

static bool
sb3_raw_raycast_all(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext*   ctx = ud;
    int64_t                  wh  = 0;
    SummaSpitballVec3        org = {}, dir = {};
    float                    max_dist = 100.0f;
    SummaSpitballQueryFilter flt      = {};
    if (argc < 4u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec3(&argv[1], &org) || !hv_as_vec3(&argv[2], &dir) ||
        !hv_as_float(&argv[3], &max_dist)) {
        return hv_set_err(err, cap, "spitball-raycast-all expects (world origin dir max-dist ...)");
    }
    if (!sb3_parse_query_filter(argc, argv, 4u, &flt, err, cap)) {
        return false;
    }
    const SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (!w || w->body_count == 0u) {
        *out = km_host_list_new(0u);
        return true;
    }
    SummaSpitballRaycastHit  stack_hits[256] = {};
    SummaSpitballRaycastHit* hits            = stack_hits;
    size_t                   hit_cap         = 256u;
    if (w->body_count > 256u) {
        hits = sb_checked_calloc((size_t)w->body_count, sizeof(*hits));
        if (!hits) {
            return hv_set_err(err, cap, "spitball-raycast-all: out of memory");
        }
        hit_cap = w->body_count;
    }
    size_t      n    = summa_spitball_raycast_all(w, org, dir, max_dist, flt, hits, hit_cap);
    KmHostValue list = km_host_list_new(n);
    for (size_t i = 0u; i < n; ++i) {
        km_host_list_push(&list, sb3_hit_to_host(&hits[i]));
    }
    if (hits != stack_hits) {
        free(hits);
    }
    *out = list;
    return true;
}

static bool
sb3_raw_sphere_cast(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext*   ctx = ud;
    int64_t                  wh  = 0;
    SummaSpitballVec3        org = {}, dir = {};
    float                    radius = 0.5f, max_dist = 100.0f;
    SummaSpitballQueryFilter flt = {};
    if (argc < 5u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec3(&argv[1], &org) || !hv_as_float(&argv[2], &radius) ||
        !hv_as_vec3(&argv[3], &dir) || !hv_as_float(&argv[4], &max_dist)) {
        return hv_set_err(err, cap, "spitball-sphere-cast expects (world origin radius dir max-dist ...)");
    }
    if (!sb3_parse_query_filter(argc, argv, 5u, &flt, err, cap)) {
        return false;
    }
    const SummaSpitballWorld* w   = sb_lookup_3d_world(ctx, wh);
    SummaSpitballRaycastHit   hit = {};
    if (!w || !summa_spitball_sphere_cast(w, org, radius, dir, max_dist, flt, &hit)) {
        *out = km_host_bool(false);
        return true;
    }
    *out = sb3_hit_to_host(&hit);
    return true;
}

static bool sb3_collect_body_query(const SummaSpitballWorld* w,
                                   bool                      is_aabb,
                                   SummaSpitballAabb         ab,
                                   SummaSpitballVec3         pt,
                                   SummaSpitballQueryFilter  flt,
                                   KmHostValue*              out,
                                   char*                     err,
                                   size_t                    cap) {
    if (!w || w->body_count == 0u) {
        *out = km_host_list_new(0u);
        return true;
    }
    SummaSpitballBodyId  stack_ids[256] = {};
    SummaSpitballBodyId* ids            = stack_ids;
    size_t               id_cap         = 256u;
    if (w->body_count > 256u) {
        ids = sb_checked_calloc((size_t)w->body_count, sizeof(*ids));
        if (!ids) {
            return hv_set_err(err, cap, "query: out of memory");
        }
        id_cap = w->body_count;
    }
    size_t      n    = is_aabb ? summa_spitball_query_aabb(w, ab, flt, ids, id_cap)
                               : summa_spitball_overlap_point(w, pt, flt, ids, id_cap);
    KmHostValue list = km_host_list_new(n);
    for (size_t i = 0u; i < n; ++i) {
        km_host_list_push(&list, km_host_int(sb3_pack_body(ids[i])));
    }
    if (ids != stack_ids) {
        free(ids);
    }
    *out = list;
    return true;
}

static bool
sb3_raw_query_aabb(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext*   ctx = ud;
    int64_t                  wh  = 0;
    SummaSpitballAabb        ab  = {};
    SummaSpitballQueryFilter flt = {};
    if (argc < 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec3(&argv[1], &ab.min) || !hv_as_vec3(&argv[2], &ab.max)) {
        return hv_set_err(err, cap, "spitball-query-aabb expects (world min max ...)");
    }
    if (!sb3_parse_query_filter(argc, argv, 3u, &flt, err, cap)) {
        return false;
    }
    return sb3_collect_body_query(
        sb_lookup_3d_world(ctx, wh), true, ab, summa_spitball_vec3_zero(), flt, out, err, cap);
}

static bool
sb3_raw_overlap_point(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext*   ctx = ud;
    int64_t                  wh  = 0;
    SummaSpitballVec3        pt  = {};
    SummaSpitballQueryFilter flt = {};
    if (argc < 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec3(&argv[1], &pt)) {
        return hv_set_err(err, cap, "spitball-overlap-point expects (world point ...)");
    }
    if (!sb3_parse_query_filter(argc, argv, 2u, &flt, err, cap)) {
        return false;
    }
    return sb3_collect_body_query(sb_lookup_3d_world(ctx, wh), false, (SummaSpitballAabb){}, pt, flt, out, err, cap);
}

static const char* sb3_event_type_str(SummaSpitballContactEventType t) {
    switch (t) {
    case SUMMA_SPITBALL_EVENT_BEGIN:
        return "begin";
    case SUMMA_SPITBALL_EVENT_STAY:
        return "stay";
    case SUMMA_SPITBALL_EVENT_END:
    default:
        return "end";
    }
}

static bool
sb3_raw_contact_events(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    if (argc != 1u || !hv_as_i64(&argv[0], &wh)) {
        return hv_set_err(err, cap, "spitball-contact-events expects (world)");
    }
    const SummaSpitballWorld* w = sb_lookup_3d_world(ctx, wh);
    if (!w) {
        *out = km_host_list_new(0u);
        return true;
    }
    size_t                           cnt    = 0u;
    const SummaSpitballContactEvent* events = summa_spitball_world_get_contact_events(w, &cnt);
    KmHostValue                      list   = km_host_list_new(cnt);
    for (size_t i = 0u; i < cnt; ++i) {
        const SummaSpitballContactEvent* e    = &events[i];
        KmHostValue                      item = km_host_list_new(7u);
        km_host_list_push(&item, km_host_string_dup(sb3_event_type_str(e->type)));
        km_host_list_push(&item, km_host_int(sb3_pack_body(e->body_a)));
        km_host_list_push(&item, km_host_int(sb3_pack_body(e->body_b)));
        km_host_list_push(&item, km_host_bool(e->is_sensor));
        km_host_list_push(&item, hv_from_vec3(e->normal));
        km_host_list_push(&item, hv_from_vec3(e->point));
        km_host_list_push(&item, km_host_float((double)e->depth));
        km_host_list_push(&list, item);
    }
    *out = list;
    return true;
}

/* ── 2D Spitflat Raw Natives ─────────────────────────────────────────────── */

static bool
sb2_raw_world_create(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext*   ctx = ud;
    SummaSpitflatWorldConfig cfg = summa_spitflat_world_config_default();
    if (argc >= 1u) {
        if (!hv_as_vec2(&argv[0], &cfg.gravity)) {
            return hv_set_err(err, cap, "spitflat-world-create: gravity must be (x y)");
        }
    }
    if (argc >= 2u) {
        uint32_t substeps = cfg.substeps;
        if (!hv_as_u32(&argv[1], &substeps) || substeps == 0u) {
            return hv_set_err(err, cap, "spitflat-world-create: substeps must be >= 1");
        }
        cfg.substeps = substeps;
    }
    if (argc >= 3u) {
        uint32_t iters = cfg.solver_iterations;
        if (!hv_as_u32(&argv[2], &iters) || iters == 0u) {
            return hv_set_err(err, cap, "spitflat-world-create: solver-iterations must be >= 1");
        }
        cfg.solver_iterations = iters;
    }
    if (argc >= 4u) {
        cfg.allow_sleeping = hv_as_bool(&argv[3]);
    }
    SummaSpitflatWorld* w = summa_spitflat_world_create(&cfg);
    if (!w) {
        return hv_set_err(err, cap, "spitflat-world-create: allocation failed");
    }
    int64_t h = sb_alloc_2d_world(ctx, w);
    if (h == 0) {
        summa_spitflat_world_destroy(w);
        return hv_set_err(err, cap, "spitflat-world-create: handle table exhausted");
    }
    *out = km_host_int(h);
    return true;
}

static bool
sb2_raw_world_destroy(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    if (argc != 1u || !hv_as_i64(&argv[0], &wh)) {
        return hv_set_err(err, cap, "spitflat-world-destroy expects (world)");
    }
    *out = km_host_bool(sb_free_2d_world(ctx, wh));
    return true;
}

static bool
sb2_raw_world_step(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    double                 dt  = 0.0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_double(&argv[1], &dt)) {
        return hv_set_err(err, cap, "spitflat-world-step expects (world dt)");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (w) {
        summa_spitflat_world_step(w, dt);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb2_raw_world_set_gravity(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    SummaSpitflatVec2      g   = {};
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec2(&argv[1], &g)) {
        return hv_set_err(err, cap, "spitflat-world-set-gravity! expects (world (gx gy))");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (w) {
        summa_spitflat_world_set_gravity(w, g);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb2_raw_world_gravity(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    if (argc != 1u || !hv_as_i64(&argv[0], &wh)) {
        return hv_set_err(err, cap, "spitflat-world-gravity expects (world)");
    }
    const SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (!w) {
        *out = km_host_bool(false);
        return true;
    }
    *out = hv_from_vec2(summa_spitflat_world_get_gravity(w));
    return true;
}

static bool
sb2_raw_world_body_count(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    if (argc != 1u || !hv_as_i64(&argv[0], &wh)) {
        return hv_set_err(err, cap, "spitflat-world-body-count expects (world)");
    }
    const SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    *out                        = km_host_int(w ? (int64_t)summa_spitflat_world_get_body_count(w) : 0);
    return true;
}

static bool
sb2_raw_world_joint_count(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    if (argc != 1u || !hv_as_i64(&argv[0], &wh)) {
        return hv_set_err(err, cap, "spitflat-world-joint-count expects (world)");
    }
    const SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    *out                        = km_host_int(w ? (int64_t)summa_spitflat_world_get_joint_count(w) : 0);
    return true;
}

static bool
sb2_raw_world_bodies(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    if (argc != 1u || !hv_as_i64(&argv[0], &wh)) {
        return hv_set_err(err, cap, "spitflat-world-bodies expects (world)");
    }
    const SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (!w) {
        *out = km_host_list_new(0u);
        return true;
    }
    KmHostValue list = km_host_list_new(w->body_count);
    for (uint32_t i = 0u; i < w->body_cap; ++i) {
        if (w->bodies[i].alive) {
            SummaSpitflatBodyId id = {.index = i, .generation = w->bodies[i].generation};
            km_host_list_push(&list, km_host_int(sb2_pack_body(id)));
        }
    }
    *out = list;
    return true;
}

static bool
sb2_raw_world_joints(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    if (argc != 1u || !hv_as_i64(&argv[0], &wh)) {
        return hv_set_err(err, cap, "spitflat-world-joints expects (world)");
    }
    const SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (!w) {
        *out = km_host_list_new(0u);
        return true;
    }
    KmHostValue list = km_host_list_new(w->joint_count);
    for (uint32_t i = 0u; i < w->joint_cap; ++i) {
        if (w->joints[i].alive) {
            SummaSpitflatJointId id = {.index = i, .generation = w->joints[i].generation};
            km_host_list_push(&list, km_host_int(sb2_pack_joint(id)));
        }
    }
    *out = list;
    return true;
}

static bool sb2_create_body_common(SummaSpitflatWorld*   w,
                                   SummaSpitflatShape    shape,
                                   SummaSpitflatVec2     pos,
                                   double                angle,
                                   SummaSpitflatBodyType type,
                                   double                density,
                                   double                friction,
                                   double                restitution,
                                   KmHostValue*          out) {
    if (!w) {
        *out = km_host_int(0);
        return true;
    }
    SummaSpitflatBodyDef def = summa_spitflat_body_def_default();
    def.type                 = type;
    def.shape                = shape;
    def.position             = pos;
    def.angle                = angle;
    def.density              = density;
    def.friction             = friction;
    def.restitution          = restitution;
    SummaSpitflatBodyId id   = summa_spitflat_body_create(w, &def);
    *out                     = km_host_int(sb2_pack_body(id));
    return true;
}

static bool
sb2_raw_create_circle(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx    = ud;
    int64_t                wh     = 0;
    SummaSpitflatVec2      pos    = {};
    double                 radius = 0.5, density = 1.0, friction = 0.5, restitution = 0.2;
    SummaSpitflatBodyType  type = SUMMA_SPITFLAT_BODY_DYNAMIC;
    if (argc < 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec2(&argv[1], &pos) || !hv_as_double(&argv[2], &radius)) {
        return hv_set_err(err, cap, "spitflat-create-circle expects (world pos radius ...)");
    }
    if (argc >= 4u && !hv_parse_body_type_2d(&argv[3], &type)) {
        return hv_set_err(err, cap, "spitflat-create-circle: invalid body type");
    }
    if (argc >= 5u && !hv_as_double(&argv[4], &density)) {
        return hv_set_err(err, cap, "spitflat-create-circle: invalid density");
    }
    if (argc >= 6u && !hv_as_double(&argv[5], &friction)) {
        return hv_set_err(err, cap, "spitflat-create-circle: invalid friction");
    }
    if (argc >= 7u && !hv_as_double(&argv[6], &restitution)) {
        return hv_set_err(err, cap, "spitflat-create-circle: invalid restitution");
    }
    return sb2_create_body_common(sb_lookup_2d_world(ctx, wh),
                                  summa_spitflat_shape_circle(radius, summa_spitflat_vec2_zero()),
                                  pos,
                                  0.0,
                                  type,
                                  density,
                                  friction,
                                  restitution,
                                  out);
}

static bool
sb2_raw_create_box(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    SummaSpitflatVec2      pos = {};
    double                 hx = 0.5, hy = 0.5, angle = 0.0, density = 1.0, friction = 0.5, restitution = 0.2;
    SummaSpitflatBodyType  type = SUMMA_SPITFLAT_BODY_DYNAMIC;
    if (argc < 4u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec2(&argv[1], &pos) || !hv_as_double(&argv[2], &hx) ||
        !hv_as_double(&argv[3], &hy)) {
        return hv_set_err(err, cap, "spitflat-create-box expects (world pos hx hy ...)");
    }
    if (argc >= 5u && !hv_parse_body_type_2d(&argv[4], &type)) {
        return hv_set_err(err, cap, "spitflat-create-box: invalid body type");
    }
    if (argc >= 6u && !hv_as_double(&argv[5], &angle)) {
        return hv_set_err(err, cap, "spitflat-create-box: invalid angle");
    }
    if (argc >= 7u && !hv_as_double(&argv[6], &density)) {
        return hv_set_err(err, cap, "spitflat-create-box: invalid density");
    }
    if (argc >= 8u && !hv_as_double(&argv[7], &friction)) {
        return hv_set_err(err, cap, "spitflat-create-box: invalid friction");
    }
    if (argc >= 9u && !hv_as_double(&argv[8], &restitution)) {
        return hv_set_err(err, cap, "spitflat-create-box: invalid restitution");
    }
    return sb2_create_body_common(sb_lookup_2d_world(ctx, wh),
                                  summa_spitflat_shape_box(hx, hy),
                                  pos,
                                  angle,
                                  type,
                                  density,
                                  friction,
                                  restitution,
                                  out);
}

static bool
sb2_raw_create_capsule(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    SummaSpitflatVec2      pos = {}, p1 = {}, p2 = {};
    double                 radius = 0.3, density = 1.0, friction = 0.5, restitution = 0.2;
    SummaSpitflatBodyType  type = SUMMA_SPITFLAT_BODY_DYNAMIC;
    if (argc < 5u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec2(&argv[1], &pos) || !hv_as_vec2(&argv[2], &p1) ||
        !hv_as_vec2(&argv[3], &p2) || !hv_as_double(&argv[4], &radius)) {
        return hv_set_err(err, cap, "spitflat-create-capsule expects (world pos p1 p2 radius ...)");
    }
    if (argc >= 6u && !hv_parse_body_type_2d(&argv[5], &type)) {
        return hv_set_err(err, cap, "spitflat-create-capsule: invalid body type");
    }
    if (argc >= 7u && !hv_as_double(&argv[6], &density)) {
        return hv_set_err(err, cap, "spitflat-create-capsule: invalid density");
    }
    if (argc >= 8u && !hv_as_double(&argv[7], &friction)) {
        return hv_set_err(err, cap, "spitflat-create-capsule: invalid friction");
    }
    if (argc >= 9u && !hv_as_double(&argv[8], &restitution)) {
        return hv_set_err(err, cap, "spitflat-create-capsule: invalid restitution");
    }
    return sb2_create_body_common(sb_lookup_2d_world(ctx, wh),
                                  summa_spitflat_shape_capsule(p1, p2, radius),
                                  pos,
                                  0.0,
                                  type,
                                  density,
                                  friction,
                                  restitution,
                                  out);
}

static bool
sb2_raw_create_segment(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    SummaSpitflatVec2      p1 = {}, p2 = {};
    double                 friction = 0.6, restitution = 0.1;
    if (argc < 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec2(&argv[1], &p1) || !hv_as_vec2(&argv[2], &p2)) {
        return hv_set_err(err, cap, "spitflat-create-segment expects (world p1 p2 [friction restitution])");
    }
    if (argc >= 4u && !hv_as_double(&argv[3], &friction)) {
        return hv_set_err(err, cap, "spitflat-create-segment: invalid friction");
    }
    if (argc >= 5u && !hv_as_double(&argv[4], &restitution)) {
        return hv_set_err(err, cap, "spitflat-create-segment: invalid restitution");
    }
    return sb2_create_body_common(sb_lookup_2d_world(ctx, wh),
                                  summa_spitflat_shape_segment(p1, p2),
                                  summa_spitflat_vec2_zero(),
                                  0.0,
                                  SUMMA_SPITFLAT_BODY_STATIC,
                                  1.0,
                                  friction,
                                  restitution,
                                  out);
}

static bool
sb2_raw_create_polygon(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    SummaSpitflatVec2      pos = {};
    if (argc < 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec2(&argv[1], &pos) || argv[2].kind != KM_HOST_LIST) {
        return hv_set_err(err, cap, "spitflat-create-polygon expects (world pos ((x y) ...) ...)");
    }
    SummaSpitflatVec2 verts[SUMMA_SPITFLAT_MAX_POLYGON_VERTICES] = {};
    size_t            n                                          = argv[2].as.list.count;
    if (n > SUMMA_SPITFLAT_MAX_POLYGON_VERTICES) {
        n = SUMMA_SPITFLAT_MAX_POLYGON_VERTICES;
    }
    for (size_t i = 0u; i < n; ++i) {
        if (!hv_as_vec2(&argv[2].as.list.items[i], &verts[i])) {
            return hv_set_err(err, cap, "spitflat-create-polygon: invalid vertex");
        }
    }
    SummaSpitflatBodyType type    = SUMMA_SPITFLAT_BODY_DYNAMIC;
    double                density = 1.0, friction = 0.5, restitution = 0.2;
    if (argc >= 4u && !hv_parse_body_type_2d(&argv[3], &type)) {
        return hv_set_err(err, cap, "spitflat-create-polygon: invalid body type");
    }
    if (argc >= 5u && !hv_as_double(&argv[4], &density)) {
        return hv_set_err(err, cap, "spitflat-create-polygon: invalid density");
    }
    if (argc >= 6u && !hv_as_double(&argv[5], &friction)) {
        return hv_set_err(err, cap, "spitflat-create-polygon: invalid friction");
    }
    if (argc >= 7u && !hv_as_double(&argv[6], &restitution)) {
        return hv_set_err(err, cap, "spitflat-create-polygon: invalid restitution");
    }
    return sb2_create_body_common(sb_lookup_2d_world(ctx, wh),
                                  summa_spitflat_shape_polygon(verts, (uint32_t)n),
                                  pos,
                                  0.0,
                                  type,
                                  density,
                                  friction,
                                  restitution,
                                  out);
}

static bool
sb2_raw_destroy_body(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitflat-destroy-body expects (world body)");
    }
    SummaSpitflatWorld* w   = sb_lookup_2d_world(ctx, wh);
    SummaSpitflatBodyId id  = sb2_unpack_body(bh);
    bool                was = w ? summa_spitflat_body_is_valid(w, id) : false;
    if (was) {
        summa_spitflat_body_destroy(w, id);
    }
    *out = km_host_bool(was);
    return true;
}

static bool
sb2_raw_body_valid(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitflat-body-valid? expects (world body)");
    }
    const SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    *out                        = km_host_bool(w ? summa_spitflat_body_is_valid(w, sb2_unpack_body(bh)) : false);
    return true;
}

static const char* sb2_body_type_str(SummaSpitflatBodyType t) {
    switch (t) {
    case SUMMA_SPITFLAT_BODY_STATIC:
        return "static";
    case SUMMA_SPITFLAT_BODY_KINEMATIC:
        return "kinematic";
    case SUMMA_SPITFLAT_BODY_DYNAMIC:
    default:
        return "dynamic";
    }
}

static bool
sb2_raw_body_type(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitflat-body-type expects (world body)");
    }
    const SummaSpitflatWorld* w  = sb_lookup_2d_world(ctx, wh);
    SummaSpitflatBodyId       id = sb2_unpack_body(bh);
    if (!w || !summa_spitflat_body_is_valid(w, id)) {
        *out = km_host_bool(false);
        return true;
    }
    *out = km_host_string_dup(sb2_body_type_str(summa_spitflat_body_get_type(w, id)));
    return true;
}

static bool
sb2_raw_body_shape_info(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitflat-body-shape-info expects (world body)");
    }
    const SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    const SummaSpitflatShape* s = w ? summa_spitflat_body_get_shape(w, sb2_unpack_body(bh)) : nullptr;
    if (!s) {
        *out = km_host_bool(false);
        return true;
    }
    switch (s->type) {
    case SUMMA_SPITFLAT_SHAPE_CIRCLE: {
        KmHostValue list = km_host_list_new(4u);
        km_host_list_push(&list, km_host_string_dup("circle"));
        km_host_list_push(&list, km_host_float(s->data.circle.radius));
        km_host_list_push(&list, km_host_float(s->data.circle.center.x));
        km_host_list_push(&list, km_host_float(s->data.circle.center.y));
        *out = list;
        return true;
    }
    case SUMMA_SPITFLAT_SHAPE_BOX: {
        KmHostValue list = km_host_list_new(3u);
        km_host_list_push(&list, km_host_string_dup("box"));
        km_host_list_push(&list, km_host_float(s->data.polygon.hx));
        km_host_list_push(&list, km_host_float(s->data.polygon.hy));
        *out = list;
        return true;
    }
    case SUMMA_SPITFLAT_SHAPE_CAPSULE: {
        KmHostValue list = km_host_list_new(4u);
        km_host_list_push(&list, km_host_string_dup("capsule"));
        km_host_list_push(&list, hv_from_vec2(s->data.capsule.p1));
        km_host_list_push(&list, hv_from_vec2(s->data.capsule.p2));
        km_host_list_push(&list, km_host_float(s->data.capsule.radius));
        *out = list;
        return true;
    }
    case SUMMA_SPITFLAT_SHAPE_SEGMENT: {
        KmHostValue list = km_host_list_new(3u);
        km_host_list_push(&list, km_host_string_dup("segment"));
        km_host_list_push(&list, hv_from_vec2(s->data.segment.p1));
        km_host_list_push(&list, hv_from_vec2(s->data.segment.p2));
        *out = list;
        return true;
    }
    case SUMMA_SPITFLAT_SHAPE_POLYGON: {
        KmHostValue verts = km_host_list_new(s->data.polygon.count);
        for (uint32_t i = 0u; i < s->data.polygon.count; ++i) {
            km_host_list_push(&verts, hv_from_vec2(s->data.polygon.vertices[i]));
        }
        KmHostValue list = km_host_list_new(2u);
        km_host_list_push(&list, km_host_string_dup("polygon"));
        km_host_list_push(&list, verts);
        *out = list;
        return true;
    }
    default:
        *out = km_host_bool(false);
        return true;
    }
}

static bool
sb2_raw_body_position(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitflat-body-position expects (world body)");
    }
    const SummaSpitflatWorld* w  = sb_lookup_2d_world(ctx, wh);
    SummaSpitflatBodyId       id = sb2_unpack_body(bh);
    if (!w || !summa_spitflat_body_is_valid(w, id)) {
        *out = km_host_bool(false);
        return true;
    }
    *out = hv_from_vec2(summa_spitflat_body_get_position(w, id));
    return true;
}

static bool
sb2_raw_body_set_position(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    SummaSpitflatVec2      pos = {};
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_vec2(&argv[2], &pos)) {
        return hv_set_err(err, cap, "spitflat-body-set-position! expects (world body (x y))");
    }
    SummaSpitflatWorld* w  = sb_lookup_2d_world(ctx, wh);
    SummaSpitflatBodyId id = sb2_unpack_body(bh);
    if (w && summa_spitflat_body_is_valid(w, id)) {
        double angle = summa_spitflat_body_get_angle(w, id);
        summa_spitflat_body_set_transform(w, id, pos, angle);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb2_raw_body_angle(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitflat-body-angle expects (world body)");
    }
    const SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    *out                        = km_host_float(w ? summa_spitflat_body_get_angle(w, sb2_unpack_body(bh)) : 0.0);
    return true;
}

static bool
sb2_raw_body_set_angle(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    double                 angle = 0.0;
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_double(&argv[2], &angle)) {
        return hv_set_err(err, cap, "spitflat-body-set-angle! expects (world body angle)");
    }
    SummaSpitflatWorld* w  = sb_lookup_2d_world(ctx, wh);
    SummaSpitflatBodyId id = sb2_unpack_body(bh);
    if (w && summa_spitflat_body_is_valid(w, id)) {
        SummaSpitflatVec2 pos = summa_spitflat_body_get_position(w, id);
        summa_spitflat_body_set_transform(w, id, pos, angle);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb2_raw_body_velocity(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitflat-body-velocity expects (world body)");
    }
    const SummaSpitflatWorld* w  = sb_lookup_2d_world(ctx, wh);
    SummaSpitflatBodyId       id = sb2_unpack_body(bh);
    if (!w || !summa_spitflat_body_is_valid(w, id)) {
        *out = km_host_bool(false);
        return true;
    }
    *out = hv_from_vec2(summa_spitflat_body_get_linear_velocity(w, id));
    return true;
}

static bool
sb2_raw_body_set_velocity(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    SummaSpitflatVec2      vel = {};
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_vec2(&argv[2], &vel)) {
        return hv_set_err(err, cap, "spitflat-body-set-velocity! expects (world body (vx vy))");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (w) {
        summa_spitflat_body_set_linear_velocity(w, sb2_unpack_body(bh), vel);
    }
    *out = km_host_nil();
    return true;
}

static bool sb2_raw_body_angular_velocity(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitflat-body-angular-velocity expects (world body)");
    }
    const SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    *out = km_host_float(w ? summa_spitflat_body_get_angular_velocity(w, sb2_unpack_body(bh)) : 0.0);
    return true;
}

static bool sb2_raw_body_set_angular_velocity(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    double                 omega = 0.0;
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_double(&argv[2], &omega)) {
        return hv_set_err(err, cap, "spitflat-body-set-angular-velocity! expects (world body omega)");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (w) {
        summa_spitflat_body_set_angular_velocity(w, sb2_unpack_body(bh), omega);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb2_raw_body_world_vertices(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitflat-body-world-vertices expects (world body)");
    }
    const SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (!w) {
        *out = km_host_list_new(0u);
        return true;
    }
    SummaSpitflatVec2 verts[SUMMA_SPITFLAT_MAX_POLYGON_VERTICES] = {};
    uint32_t          n =
        summa_spitflat_body_get_world_vertices(w, sb2_unpack_body(bh), verts, SUMMA_SPITFLAT_MAX_POLYGON_VERTICES);
    KmHostValue list = km_host_list_new(n);
    for (uint32_t i = 0u; i < n; ++i) {
        km_host_list_push(&list, hv_from_vec2(verts[i]));
    }
    *out = list;
    return true;
}

static bool
sb2_raw_body_aabb(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitflat-body-aabb expects (world body)");
    }
    const SummaSpitflatWorld* w  = sb_lookup_2d_world(ctx, wh);
    SummaSpitflatBodyId       id = sb2_unpack_body(bh);
    if (!w || !summa_spitflat_body_is_valid(w, id)) {
        *out = km_host_bool(false);
        return true;
    }
    SummaSpitflatAabb ab   = summa_spitflat_body_get_aabb(w, id);
    KmHostValue       list = km_host_list_new(2u);
    km_host_list_push(&list, hv_from_vec2(ab.min));
    km_host_list_push(&list, hv_from_vec2(ab.max));
    *out = list;
    return true;
}

static bool
sb2_raw_body_set_material(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    double                 friction = 0.5, restitution = 0.0;
    if (argc < 4u || argc > 5u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) ||
        !hv_as_double(&argv[2], &friction) || !hv_as_double(&argv[3], &restitution)) {
        return hv_set_err(
            err, cap, "spitflat-body-set-material! expects (world body friction restitution [grav-scale])");
    }
    double gscale = 1.0;
    if (argc == 5u && !hv_as_double(&argv[4], &gscale)) {
        return hv_set_err(err, cap, "spitflat-body-set-material!: invalid gravity scale");
    }
    SummaSpitflatWorld* w  = sb_lookup_2d_world(ctx, wh);
    SummaSpitflatBodyId id = sb2_unpack_body(bh);
    if (w) {
        summa_spitflat_body_set_friction(w, id, friction);
        summa_spitflat_body_set_restitution(w, id, restitution);
        if (argc == 5u) {
            summa_spitflat_body_set_gravity_scale(w, id, gscale);
        }
    }
    *out = km_host_nil();
    return true;
}

static bool
sb2_raw_body_set_damping(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    double                 ld = 0.0, ad = 0.0;
    if (argc != 4u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_double(&argv[2], &ld) ||
        !hv_as_double(&argv[3], &ad)) {
        return hv_set_err(err, cap, "spitflat-body-set-damping! expects (world body lin-damping ang-damping)");
    }
    SummaSpitflatWorld*  w = sb_lookup_2d_world(ctx, wh);
    SummaSpitflat__Body* b = w ? summa_spitflat__get_body(w, sb2_unpack_body(bh), nullptr) : nullptr;
    if (b) {
        b->linear_damping  = ld > 0.0 ? ld : 0.0;
        b->angular_damping = ad > 0.0 ? ad : 0.0;
    }
    *out = km_host_nil();
    return true;
}

static bool sb2_raw_body_set_fixed_rotation(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitflat-body-set-fixed-rotation! expects (world body fixed?)");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (w) {
        summa_spitflat_body_set_fixed_rotation(w, sb2_unpack_body(bh), hv_as_bool(&argv[2]));
    }
    *out = km_host_nil();
    return true;
}

static bool
sb2_raw_body_set_filter(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    uint32_t               cat = 1u, mask = 0xFFFFFFFFu;
    if (argc != 4u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_u32(&argv[2], &cat) ||
        !hv_as_u32(&argv[3], &mask)) {
        return hv_set_err(err, cap, "spitflat-body-set-filter! expects (world body category mask)");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (w) {
        summa_spitflat_body_set_filter(w, sb2_unpack_body(bh), cat, mask);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb2_raw_body_set_sensor(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitflat-body-set-sensor! expects (world body is-sensor?)");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (w) {
        summa_spitflat_body_set_sensor(w, sb2_unpack_body(bh), hv_as_bool(&argv[2]));
    }
    *out = km_host_nil();
    return true;
}

static bool
sb2_raw_body_bullet(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitflat-body-bullet? expects (world body)");
    }
    const SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    *out                        = km_host_bool(w ? summa_spitflat_body_is_bullet(w, sb2_unpack_body(bh)) : false);
    return true;
}

static bool
sb2_raw_body_set_bullet(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitflat-body-set-bullet! expects (world body is-bullet?)");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (w) {
        summa_spitflat_body_set_bullet(w, sb2_unpack_body(bh), hv_as_bool(&argv[2]));
    }
    *out = km_host_nil();
    return true;
}

static bool
sb2_raw_body_sleeping(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitflat-body-sleeping? expects (world body)");
    }
    const SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    *out                        = km_host_bool(w ? summa_spitflat_body_is_sleeping(w, sb2_unpack_body(bh)) : false);
    return true;
}

static bool
sb2_raw_body_wake(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh)) {
        return hv_set_err(err, cap, "spitflat-body-wake! expects (world body)");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (w) {
        summa_spitflat_body_set_awake(w, sb2_unpack_body(bh), true);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb2_raw_apply_force(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    SummaSpitflatVec2      f = {};
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_vec2(&argv[2], &f)) {
        return hv_set_err(err, cap, "spitflat-apply-force! expects (world body (fx fy))");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (w) {
        summa_spitflat_body_apply_force(w, sb2_unpack_body(bh), f);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb2_raw_apply_force_at_point(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    SummaSpitflatVec2      f = {}, p = {};
    if (argc != 4u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_vec2(&argv[2], &f) ||
        !hv_as_vec2(&argv[3], &p)) {
        return hv_set_err(err, cap, "spitflat-apply-force-at-point! expects (world body force point)");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (w) {
        summa_spitflat_body_apply_force_at_point(w, sb2_unpack_body(bh), f, p);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb2_raw_apply_torque(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    double                 tq = 0.0;
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_double(&argv[2], &tq)) {
        return hv_set_err(err, cap, "spitflat-apply-torque! expects (world body torque)");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (w) {
        summa_spitflat_body_apply_torque(w, sb2_unpack_body(bh), tq);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb2_raw_apply_impulse(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    SummaSpitflatVec2      j = {};
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_vec2(&argv[2], &j)) {
        return hv_set_err(err, cap, "spitflat-apply-impulse! expects (world body (ix iy))");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (w) {
        summa_spitflat_body_apply_linear_impulse(w, sb2_unpack_body(bh), j);
    }
    *out = km_host_nil();
    return true;
}

static bool sb2_raw_apply_impulse_at_point(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    SummaSpitflatVec2      j = {}, p = {};
    if (argc != 4u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_vec2(&argv[2], &j) ||
        !hv_as_vec2(&argv[3], &p)) {
        return hv_set_err(err, cap, "spitflat-apply-impulse-at-point! expects (world body impulse point)");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (w) {
        summa_spitflat_body_apply_impulse_at_point(w, sb2_unpack_body(bh), j, p);
    }
    *out = km_host_nil();
    return true;
}

static bool sb2_raw_create_revolute_joint(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, ba = 0, bb = 0;
    SummaSpitflatVec2      anchor = {};
    if (argc < 4u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &ba) || !hv_as_i64(&argv[2], &bb) ||
        !hv_as_vec2(&argv[3], &anchor)) {
        return hv_set_err(err, cap, "spitflat-create-revolute-joint expects (world body-a body-b world-anchor ...)");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (!w) {
        *out = km_host_int(0);
        return true;
    }
    SummaSpitflatJointDef def = summa_spitflat_joint_def_revolute(sb2_unpack_body(ba), sb2_unpack_body(bb), anchor);
    if (argc >= 5u) {
        def.collide_connected = hv_as_bool(&argv[4]);
    }
    if (argc >= 6u) {
        def.as.revolute.enable_limit = hv_as_bool(&argv[5]);
    }
    if (argc >= 7u && !hv_as_double(&argv[6], &def.as.revolute.lower_angle)) {
        return hv_set_err(err, cap, "spitflat-create-revolute-joint: invalid lower angle");
    }
    if (argc >= 8u && !hv_as_double(&argv[7], &def.as.revolute.upper_angle)) {
        return hv_set_err(err, cap, "spitflat-create-revolute-joint: invalid upper angle");
    }
    if (argc >= 9u) {
        def.as.revolute.enable_motor = hv_as_bool(&argv[8]);
    }
    if (argc >= 10u && !hv_as_double(&argv[9], &def.as.revolute.motor_speed)) {
        return hv_set_err(err, cap, "spitflat-create-revolute-joint: invalid motor speed");
    }
    if (argc >= 11u && !hv_as_double(&argv[10], &def.as.revolute.max_motor_torque)) {
        return hv_set_err(err, cap, "spitflat-create-revolute-joint: invalid max motor torque");
    }
    if (argc >= 12u && !hv_as_double(&argv[11], &def.as.revolute.motor_damping)) {
        return hv_set_err(err, cap, "spitflat-create-revolute-joint: invalid motor damping");
    }
    if (argc >= 13u && !hv_as_double(&argv[12], &def.break_impulse)) {
        return hv_set_err(err, cap, "spitflat-create-revolute-joint: invalid break impulse");
    }
    *out = km_host_int(sb2_pack_joint(summa_spitflat_joint_create(w, &def)));
    return true;
}

static bool sb2_raw_create_prismatic_joint(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, ba = 0, bb = 0;
    SummaSpitflatVec2      anchor = {}, axis = {1.0, 0.0};
    if (argc < 5u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &ba) || !hv_as_i64(&argv[2], &bb) ||
        !hv_as_vec2(&argv[3], &anchor) || !hv_as_vec2(&argv[4], &axis)) {
        return hv_set_err(
            err, cap, "spitflat-create-prismatic-joint expects (world body-a body-b world-anchor world-axis ...)");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (!w) {
        *out = km_host_int(0);
        return true;
    }
    SummaSpitflatJointDef def =
        summa_spitflat_joint_def_prismatic(sb2_unpack_body(ba), sb2_unpack_body(bb), anchor, axis);
    if (argc >= 6u) {
        def.collide_connected = hv_as_bool(&argv[5]);
    }
    if (argc >= 7u) {
        def.as.prismatic.enable_limit = hv_as_bool(&argv[6]);
    }
    if (argc >= 8u && !hv_as_double(&argv[7], &def.as.prismatic.lower_translation)) {
        return hv_set_err(err, cap, "spitflat-create-prismatic-joint: invalid lower translation");
    }
    if (argc >= 9u && !hv_as_double(&argv[8], &def.as.prismatic.upper_translation)) {
        return hv_set_err(err, cap, "spitflat-create-prismatic-joint: invalid upper translation");
    }
    if (argc >= 10u) {
        def.as.prismatic.enable_motor = hv_as_bool(&argv[9]);
    }
    if (argc >= 11u && !hv_as_double(&argv[10], &def.as.prismatic.motor_speed)) {
        return hv_set_err(err, cap, "spitflat-create-prismatic-joint: invalid motor speed");
    }
    if (argc >= 12u && !hv_as_double(&argv[11], &def.as.prismatic.max_motor_force)) {
        return hv_set_err(err, cap, "spitflat-create-prismatic-joint: invalid max motor force");
    }
    if (argc >= 13u && !hv_as_double(&argv[12], &def.as.prismatic.motor_damping)) {
        return hv_set_err(err, cap, "spitflat-create-prismatic-joint: invalid motor damping");
    }
    if (argc >= 14u && !hv_as_double(&argv[13], &def.break_impulse)) {
        return hv_set_err(err, cap, "spitflat-create-prismatic-joint: invalid break impulse");
    }
    *out = km_host_int(sb2_pack_joint(summa_spitflat_joint_create(w, &def)));
    return true;
}

static bool sb2_raw_create_distance_joint(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, ba = 0, bb = 0;
    SummaSpitflatVec2      aa = {}, ab = {};
    if (argc < 5u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &ba) || !hv_as_i64(&argv[2], &bb) ||
        !hv_as_vec2(&argv[3], &aa) || !hv_as_vec2(&argv[4], &ab)) {
        return hv_set_err(
            err, cap, "spitflat-create-distance-joint expects (world body-a body-b anchor-a anchor-b [length])");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (!w) {
        *out = km_host_int(0);
        return true;
    }
    SummaSpitflatJointDef def = summa_spitflat_joint_def_distance(sb2_unpack_body(ba), sb2_unpack_body(bb), aa, ab);
    if (argc >= 6u && !hv_as_double(&argv[5], &def.as.distance.length)) {
        return hv_set_err(err, cap, "spitflat-create-distance-joint: invalid length");
    }
    if (argc >= 7u) {
        def.collide_connected = hv_as_bool(&argv[6]);
    }
    *out = km_host_int(sb2_pack_joint(summa_spitflat_joint_create(w, &def)));
    return true;
}

static bool
sb2_raw_create_spring_joint(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, ba = 0, bb = 0;
    SummaSpitflatVec2      aa = {}, ab = {};
    if (argc < 5u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &ba) || !hv_as_i64(&argv[2], &bb) ||
        !hv_as_vec2(&argv[3], &aa) || !hv_as_vec2(&argv[4], &ab)) {
        return hv_set_err(
            err, cap, "spitflat-create-spring-joint expects (world body-a body-b anchor-a anchor-b ...)");
    }
    double freq = 4.0, damp = 0.5;
    if (argc >= 6u && !hv_as_double(&argv[5], &freq)) {
        return hv_set_err(err, cap, "spitflat-create-spring-joint: invalid frequency");
    }
    if (argc >= 7u && !hv_as_double(&argv[6], &damp)) {
        return hv_set_err(err, cap, "spitflat-create-spring-joint: invalid damping ratio");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (!w) {
        *out = km_host_int(0);
        return true;
    }
    SummaSpitflatJointDef def =
        summa_spitflat_joint_def_spring(sb2_unpack_body(ba), sb2_unpack_body(bb), aa, ab, freq, damp);
    if (argc >= 8u && !hv_as_double(&argv[7], &def.as.spring.rest_length)) {
        return hv_set_err(err, cap, "spitflat-create-spring-joint: invalid rest length");
    }
    if (argc >= 9u) {
        def.collide_connected = hv_as_bool(&argv[8]);
    }
    *out = km_host_int(sb2_pack_joint(summa_spitflat_joint_create(w, &def)));
    return true;
}

static bool
sb2_raw_create_weld_joint(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, ba = 0, bb = 0;
    SummaSpitflatVec2      anchor = {};
    if (argc < 4u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &ba) || !hv_as_i64(&argv[2], &bb) ||
        !hv_as_vec2(&argv[3], &anchor)) {
        return hv_set_err(err, cap, "spitflat-create-weld-joint expects (world body-a body-b world-anchor ...)");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (!w) {
        *out = km_host_int(0);
        return true;
    }
    SummaSpitflatJointDef def = summa_spitflat_joint_def_weld(sb2_unpack_body(ba), sb2_unpack_body(bb), anchor);
    if (argc >= 5u && !hv_as_double(&argv[4], &def.as.weld.frequency_hz)) {
        return hv_set_err(err, cap, "spitflat-create-weld-joint: invalid frequency");
    }
    if (argc >= 6u && !hv_as_double(&argv[5], &def.as.weld.damping_ratio)) {
        return hv_set_err(err, cap, "spitflat-create-weld-joint: invalid damping ratio");
    }
    if (argc >= 7u) {
        def.collide_connected = hv_as_bool(&argv[6]);
    }
    *out = km_host_int(sb2_pack_joint(summa_spitflat_joint_create(w, &def)));
    return true;
}

static bool
sb2_raw_create_mouse_joint(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, bh = 0;
    SummaSpitflatVec2      target = {};
    if (argc < 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &bh) || !hv_as_vec2(&argv[2], &target)) {
        return hv_set_err(err, cap, "spitflat-create-mouse-joint expects (world body world-target ...)");
    }
    double max_force = 1000.0, freq = 5.0, damp = 0.7;
    if (argc >= 4u && !hv_as_double(&argv[3], &max_force)) {
        return hv_set_err(err, cap, "spitflat-create-mouse-joint: invalid max-force");
    }
    if (argc >= 5u && !hv_as_double(&argv[4], &freq)) {
        return hv_set_err(err, cap, "spitflat-create-mouse-joint: invalid frequency");
    }
    if (argc >= 6u && !hv_as_double(&argv[5], &damp)) {
        return hv_set_err(err, cap, "spitflat-create-mouse-joint: invalid damping ratio");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (!w) {
        *out = km_host_int(0);
        return true;
    }
    SummaSpitflatJointDef def = summa_spitflat_joint_def_mouse(sb2_unpack_body(bh), target, max_force, freq, damp);
    def.as.mouse.local_anchor = target;
    *out                      = km_host_int(sb2_pack_joint(summa_spitflat_joint_create(w, &def)));
    return true;
}

static bool
sb2_raw_joint_set_target(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    SummaSpitflatVec2      target = {};
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh) || !hv_as_vec2(&argv[2], &target)) {
        return hv_set_err(err, cap, "spitflat-joint-set-target! expects (world joint (x y))");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (w) {
        summa_spitflat_joint_set_target(w, sb2_unpack_joint(jh), target);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb2_raw_destroy_joint(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh)) {
        return hv_set_err(err, cap, "spitflat-destroy-joint expects (world joint)");
    }
    SummaSpitflatWorld*  w   = sb_lookup_2d_world(ctx, wh);
    SummaSpitflatJointId id  = sb2_unpack_joint(jh);
    bool                 was = w ? summa_spitflat_joint_is_valid(w, id) : false;
    if (was) {
        summa_spitflat_joint_destroy(w, id);
    }
    *out = km_host_bool(was);
    return true;
}

static bool
sb2_raw_joint_valid(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh)) {
        return hv_set_err(err, cap, "spitflat-joint-valid? expects (world joint)");
    }
    const SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    *out                        = km_host_bool(w ? summa_spitflat_joint_is_valid(w, sb2_unpack_joint(jh)) : false);
    return true;
}

static bool
sb2_raw_joint_set_limits(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    double                 lo = 0.0, hi = 0.0;
    if (argc != 5u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh) || !hv_as_double(&argv[3], &lo) ||
        !hv_as_double(&argv[4], &hi)) {
        return hv_set_err(err, cap, "spitflat-joint-set-limits! expects (world joint enable? lower upper)");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (w) {
        summa_spitflat_joint_set_limits(w, sb2_unpack_joint(jh), hv_as_bool(&argv[2]), lo, hi);
    }
    *out = km_host_nil();
    return true;
}

static bool
sb2_raw_joint_set_motor(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    double                 spd = 0.0, max_f = 0.0;
    if (argc != 5u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh) || !hv_as_double(&argv[3], &spd) ||
        !hv_as_double(&argv[4], &max_f)) {
        return hv_set_err(err, cap, "spitflat-joint-set-motor! expects (world joint enable? speed max-force)");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (w) {
        summa_spitflat_joint_set_motor(w, sb2_unpack_joint(jh), hv_as_bool(&argv[2]), spd, max_f);
    }
    *out = km_host_nil();
    return true;
}

static bool sb2_raw_joint_set_motor_damping(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    double                 damp = 0.0;
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh) || !hv_as_double(&argv[2], &damp)) {
        return hv_set_err(err, cap, "spitflat-joint-set-motor-damping! expects (world joint damping)");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (w) {
        summa_spitflat_joint_set_motor_damping(w, sb2_unpack_joint(jh), damp);
    }
    *out = km_host_nil();
    return true;
}

static bool sb2_raw_joint_set_break_impulse(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    double                 bi = 0.0;
    if (argc != 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh) || !hv_as_double(&argv[2], &bi)) {
        return hv_set_err(err, cap, "spitflat-joint-set-break-impulse! expects (world joint break-impulse)");
    }
    SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (w) {
        summa_spitflat_joint_set_break_impulse(w, sb2_unpack_joint(jh), bi);
    }
    *out = km_host_nil();
    return true;
}

static bool sb2_raw_joint_reaction_impulse(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh)) {
        return hv_set_err(err, cap, "spitflat-joint-reaction-impulse expects (world joint)");
    }
    const SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    *out = km_host_float(w ? summa_spitflat_joint_get_reaction_impulse(w, sb2_unpack_joint(jh)) : 0.0);
    return true;
}

static bool
sb2_raw_joint_revolute_angle(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh)) {
        return hv_set_err(err, cap, "spitflat-joint-revolute-angle expects (world joint)");
    }
    const SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    *out = km_host_float(w ? summa_spitflat_joint_get_revolute_angle(w, sb2_unpack_joint(jh)) : 0.0);
    return true;
}

static bool sb2_raw_joint_prismatic_translation(
    size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh)) {
        return hv_set_err(err, cap, "spitflat-joint-prismatic-translation expects (world joint)");
    }
    const SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    *out = km_host_float(w ? summa_spitflat_joint_get_prismatic_translation(w, sb2_unpack_joint(jh)) : 0.0);
    return true;
}

static const char* sb2_joint_type_str(SummaSpitflatJointType t) {
    switch (t) {
    case SUMMA_SPITFLAT_JOINT_REVOLUTE:
        return "revolute";
    case SUMMA_SPITFLAT_JOINT_DISTANCE:
        return "distance";
    case SUMMA_SPITFLAT_JOINT_SPRING:
        return "spring";
    case SUMMA_SPITFLAT_JOINT_WELD:
        return "weld";
    case SUMMA_SPITFLAT_JOINT_PRISMATIC:
        return "prismatic";
    case SUMMA_SPITFLAT_JOINT_MOUSE:
    default:
        return "mouse";
    }
}

static bool
sb2_raw_joint_anchors(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh = 0, jh = 0;
    if (argc != 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_i64(&argv[1], &jh)) {
        return hv_set_err(err, cap, "spitflat-joint-anchors expects (world joint)");
    }
    const SummaSpitflatWorld*   w = sb_lookup_2d_world(ctx, wh);
    const SummaSpitflat__Joint* j = w ? summa_spitflat__get_joint_const(w, sb2_unpack_joint(jh), nullptr) : nullptr;
    if (!j || j->idx_a >= w->body_cap || j->idx_b >= w->body_cap) {
        *out = km_host_bool(false);
        return true;
    }
    const SummaSpitflat__Body* ba = &w->bodies[j->idx_a];
    const SummaSpitflat__Body* bb = &w->bodies[j->idx_b];
    if (!ba->alive || !bb->alive) {
        *out = km_host_bool(false);
        return true;
    }
    SummaSpitflatVec2 wa = {}, wb = {};
    switch (j->def.type) {
    case SUMMA_SPITFLAT_JOINT_REVOLUTE:
        wa = summa_spitflat_transform_point(ba->xf, j->def.as.revolute.local_anchor_a);
        wb = summa_spitflat_transform_point(bb->xf, j->def.as.revolute.local_anchor_b);
        break;
    case SUMMA_SPITFLAT_JOINT_DISTANCE:
        wa = summa_spitflat_transform_point(ba->xf, j->def.as.distance.local_anchor_a);
        wb = summa_spitflat_transform_point(bb->xf, j->def.as.distance.local_anchor_b);
        break;
    case SUMMA_SPITFLAT_JOINT_SPRING:
        wa = summa_spitflat_transform_point(ba->xf, j->def.as.spring.local_anchor_a);
        wb = summa_spitflat_transform_point(bb->xf, j->def.as.spring.local_anchor_b);
        break;
    case SUMMA_SPITFLAT_JOINT_WELD:
        wa = summa_spitflat_transform_point(ba->xf, j->def.as.weld.local_anchor_a);
        wb = summa_spitflat_transform_point(bb->xf, j->def.as.weld.local_anchor_b);
        break;
    case SUMMA_SPITFLAT_JOINT_MOUSE:
        wa = summa_spitflat_transform_point(bb->xf, j->def.as.mouse.local_anchor);
        wb = j->def.as.mouse.target;
        break;
    case SUMMA_SPITFLAT_JOINT_PRISMATIC:
        wa = summa_spitflat_transform_point(ba->xf, j->def.as.prismatic.local_anchor_a);
        wb = summa_spitflat_transform_point(bb->xf, j->def.as.prismatic.local_anchor_b);
        break;
    }
    KmHostValue list = km_host_list_new(5u);
    km_host_list_push(&list, km_host_string_dup(sb2_joint_type_str(j->def.type)));
    km_host_list_push(&list, km_host_int(sb2_pack_body(j->def.body_a)));
    km_host_list_push(&list, km_host_int(sb2_pack_body(j->def.body_b)));
    km_host_list_push(&list, hv_from_vec2(wa));
    km_host_list_push(&list, hv_from_vec2(wb));
    *out = list;
    return true;
}

static KmHostValue sb2_hit_to_host(const SummaSpitflatRaycastHit* h) {
    KmHostValue list = km_host_list_new(5u);
    km_host_list_push(&list, km_host_int(sb2_pack_body(h->body)));
    km_host_list_push(&list, km_host_float(h->fraction));
    km_host_list_push(&list, km_host_float(h->distance));
    km_host_list_push(&list, hv_from_vec2(h->point));
    km_host_list_push(&list, hv_from_vec2(h->normal));
    return list;
}

static bool
sb2_raw_raycast_closest(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    SummaSpitflatVec2      org = {}, dir = {};
    double                 max_dist = 100.0;
    uint32_t               mask     = SUMMA_SPITFLAT_DEFAULT_MASK;
    if (argc < 4u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec2(&argv[1], &org) || !hv_as_vec2(&argv[2], &dir) ||
        !hv_as_double(&argv[3], &max_dist)) {
        return hv_set_err(err, cap, "spitflat-raycast-closest expects (world origin dir max-dist [mask])");
    }
    if (argc >= 5u && !hv_as_u32(&argv[4], &mask)) {
        return hv_set_err(err, cap, "spitflat-raycast-closest: invalid filter mask");
    }
    const SummaSpitflatWorld* w   = sb_lookup_2d_world(ctx, wh);
    SummaSpitflatRaycastHit   hit = {};
    if (!w || !summa_spitflat_raycast_closest(w, org, dir, max_dist, mask, &hit)) {
        *out = km_host_bool(false);
        return true;
    }
    *out = sb2_hit_to_host(&hit);
    return true;
}

static bool
sb2_raw_raycast_all(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    SummaSpitflatVec2      org = {}, dir = {};
    double                 max_dist = 100.0;
    uint32_t               mask     = SUMMA_SPITFLAT_DEFAULT_MASK;
    if (argc < 4u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec2(&argv[1], &org) || !hv_as_vec2(&argv[2], &dir) ||
        !hv_as_double(&argv[3], &max_dist)) {
        return hv_set_err(err, cap, "spitflat-raycast-all expects (world origin dir max-dist [mask])");
    }
    if (argc >= 5u && !hv_as_u32(&argv[4], &mask)) {
        return hv_set_err(err, cap, "spitflat-raycast-all: invalid filter mask");
    }
    const SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (!w || w->body_count == 0u) {
        *out = km_host_list_new(0u);
        return true;
    }
    SummaSpitflatRaycastHit  stack_hits[256] = {};
    SummaSpitflatRaycastHit* hits            = stack_hits;
    uint32_t                 hit_cap         = 256u;
    if (w->body_count > 256u) {
        hits = sb_checked_calloc((size_t)w->body_count, sizeof(*hits));
        if (!hits) {
            return hv_set_err(err, cap, "spitflat-raycast-all: out of memory");
        }
        hit_cap = w->body_count;
    }
    uint32_t    n    = summa_spitflat_raycast_all(w, org, dir, max_dist, mask, hits, hit_cap);
    KmHostValue list = km_host_list_new(n);
    for (uint32_t i = 0u; i < n; ++i) {
        km_host_list_push(&list, sb2_hit_to_host(&hits[i]));
    }
    if (hits != stack_hits) {
        free(hits);
    }
    *out = list;
    return true;
}

static bool sb2_collect_body_query(const SummaSpitflatWorld* w,
                                   bool                      is_aabb,
                                   SummaSpitflatAabb         ab,
                                   SummaSpitflatVec2         pt,
                                   uint32_t                  mask,
                                   KmHostValue*              out,
                                   char*                     err,
                                   size_t                    cap) {
    if (!w || w->body_count == 0u) {
        *out = km_host_list_new(0u);
        return true;
    }
    SummaSpitflatBodyId  stack_ids[256] = {};
    SummaSpitflatBodyId* ids            = stack_ids;
    uint32_t             id_cap         = 256u;
    if (w->body_count > 256u) {
        ids = sb_checked_calloc((size_t)w->body_count, sizeof(*ids));
        if (!ids) {
            return hv_set_err(err, cap, "query: out of memory");
        }
        id_cap = w->body_count;
    }
    uint32_t    n    = is_aabb ? summa_spitflat_query_aabb(w, ab, mask, ids, id_cap)
                               : summa_spitflat_query_point(w, pt, mask, ids, id_cap);
    KmHostValue list = km_host_list_new(n);
    for (uint32_t i = 0u; i < n; ++i) {
        km_host_list_push(&list, km_host_int(sb2_pack_body(ids[i])));
    }
    if (ids != stack_ids) {
        free(ids);
    }
    *out = list;
    return true;
}

static bool
sb2_raw_query_aabb(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx  = ud;
    int64_t                wh   = 0;
    SummaSpitflatAabb      ab   = {};
    uint32_t               mask = SUMMA_SPITFLAT_DEFAULT_MASK;
    if (argc < 3u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec2(&argv[1], &ab.min) || !hv_as_vec2(&argv[2], &ab.max)) {
        return hv_set_err(err, cap, "spitflat-query-aabb expects (world min max [mask])");
    }
    if (argc >= 4u && !hv_as_u32(&argv[3], &mask)) {
        return hv_set_err(err, cap, "spitflat-query-aabb: invalid filter mask");
    }
    return sb2_collect_body_query(
        sb_lookup_2d_world(ctx, wh), true, ab, summa_spitflat_vec2_zero(), mask, out, err, cap);
}

static bool
sb2_raw_query_point(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx  = ud;
    int64_t                wh   = 0;
    SummaSpitflatVec2      pt   = {};
    uint32_t               mask = SUMMA_SPITFLAT_DEFAULT_MASK;
    if (argc < 2u || !hv_as_i64(&argv[0], &wh) || !hv_as_vec2(&argv[1], &pt)) {
        return hv_set_err(err, cap, "spitflat-query-point expects (world point [mask])");
    }
    if (argc >= 3u && !hv_as_u32(&argv[2], &mask)) {
        return hv_set_err(err, cap, "spitflat-query-point: invalid filter mask");
    }
    return sb2_collect_body_query(sb_lookup_2d_world(ctx, wh), false, (SummaSpitflatAabb){}, pt, mask, out, err, cap);
}

static const char* sb2_event_type_str(SummaSpitflatContactEventType t) {
    switch (t) {
    case SUMMA_SPITFLAT_EVENT_BEGIN:
        return "begin";
    case SUMMA_SPITFLAT_EVENT_STAY:
        return "stay";
    case SUMMA_SPITFLAT_EVENT_END:
    default:
        return "end";
    }
}

static bool
sb2_raw_contact_events(size_t argc, const KmHostValue* argv, KmHostValue* out, char* err, size_t cap, void* ud) {
    SpitballSchemeContext* ctx = ud;
    int64_t                wh  = 0;
    if (argc != 1u || !hv_as_i64(&argv[0], &wh)) {
        return hv_set_err(err, cap, "spitflat-contact-events expects (world)");
    }
    const SummaSpitflatWorld* w = sb_lookup_2d_world(ctx, wh);
    if (!w) {
        *out = km_host_list_new(0u);
        return true;
    }
    uint32_t                         cnt    = 0u;
    const SummaSpitflatContactEvent* events = summa_spitflat_world_get_events(w, &cnt);
    KmHostValue                      list   = km_host_list_new(cnt);
    for (uint32_t i = 0u; i < cnt; ++i) {
        const SummaSpitflatContactEvent* e    = &events[i];
        KmHostValue                      item = km_host_list_new(7u);
        km_host_list_push(&item, km_host_string_dup(sb2_event_type_str(e->type)));
        km_host_list_push(&item, km_host_int(sb2_pack_body(e->body_a)));
        km_host_list_push(&item, km_host_int(sb2_pack_body(e->body_b)));
        km_host_list_push(&item, km_host_bool(e->is_sensor));
        km_host_list_push(&item, hv_from_vec2(e->normal));
        km_host_list_push(&item, hv_from_vec2(e->point));
        km_host_list_push(&item, km_host_float(e->depth));
        km_host_list_push(&list, item);
    }
    *out = list;
    return true;
}

/* ── Library Registration ────────────────────────────────────────────────── */

bool spitball_scheme_register(KmCartridge* cart, SpitballSchemeContext* ctx) {
    if (!cart || !ctx) {
        return false;
    }

    const char*             parts_3d[3]  = {"summa", "spitball", "raw"};
    const KmHostNativeEntry entries_3d[] = {
        {"raw-world-create", sb3_raw_world_create, ctx},
        {"raw-world-destroy", sb3_raw_world_destroy, ctx},
        {"raw-world-step", sb3_raw_world_step, ctx},
        {"raw-world-set-gravity!", sb3_raw_world_set_gravity, ctx},
        {"raw-world-gravity", sb3_raw_world_gravity, ctx},
        {"raw-world-body-count", sb3_raw_world_body_count, ctx},
        {"raw-world-joint-count", sb3_raw_world_joint_count, ctx},
        {"raw-world-bodies", sb3_raw_world_bodies, ctx},
        {"raw-world-joints", sb3_raw_world_joints, ctx},

        {"raw-create-sphere", sb3_raw_create_sphere, ctx},
        {"raw-create-box", sb3_raw_create_box, ctx},
        {"raw-create-capsule", sb3_raw_create_capsule, ctx},
        {"raw-create-plane", sb3_raw_create_plane, ctx},
        {"raw-create-convex-hull", sb3_raw_create_convex_hull, ctx},
        {"raw-destroy-body", sb3_raw_destroy_body, ctx},
        {"raw-body-valid?", sb3_raw_body_valid, ctx},
        {"raw-body-type", sb3_raw_body_type, ctx},
        {"raw-body-shape-info", sb3_raw_body_shape_info, ctx},
        {"raw-body-position", sb3_raw_body_position, ctx},
        {"raw-body-set-position!", sb3_raw_body_set_position, ctx},
        {"raw-body-orientation", sb3_raw_body_orientation, ctx},
        {"raw-body-set-orientation!", sb3_raw_body_set_orientation, ctx},
        {"raw-body-transform", sb3_raw_body_transform, ctx},
        {"raw-body-render-matrix", sb3_raw_body_render_matrix, ctx},
        {"raw-body-aabb", sb3_raw_body_aabb, ctx},
        {"raw-body-velocity", sb3_raw_body_velocity, ctx},
        {"raw-body-set-velocity!", sb3_raw_body_set_velocity, ctx},
        {"raw-body-angular-velocity", sb3_raw_body_angular_velocity, ctx},
        {"raw-body-set-angular-velocity!", sb3_raw_body_set_angular_velocity, ctx},
        {"raw-body-mass", sb3_raw_body_mass, ctx},
        {"raw-body-set-material!", sb3_raw_body_set_material, ctx},
        {"raw-body-set-damping!", sb3_raw_body_set_damping, ctx},
        {"raw-body-set-axis-locks!", sb3_raw_body_set_axis_locks, ctx},
        {"raw-body-set-filter!", sb3_raw_body_set_filter, ctx},
        {"raw-body-set-sensor!", sb3_raw_body_set_sensor, ctx},
        {"raw-body-bullet?", sb3_raw_body_bullet, ctx},
        {"raw-body-set-bullet!", sb3_raw_body_set_bullet, ctx},
        {"raw-body-sleeping?", sb3_raw_body_sleeping, ctx},
        {"raw-body-wake!", sb3_raw_body_wake, ctx},
        {"raw-apply-force!", sb3_raw_apply_force, ctx},
        {"raw-apply-force-at-point!", sb3_raw_apply_force_at_point, ctx},
        {"raw-apply-torque!", sb3_raw_apply_torque, ctx},
        {"raw-apply-impulse!", sb3_raw_apply_impulse, ctx},
        {"raw-apply-impulse-at-point!", sb3_raw_apply_impulse_at_point, ctx},

        {"raw-create-point-joint", sb3_raw_create_point_joint, ctx},
        {"raw-create-distance-joint", sb3_raw_create_distance_joint, ctx},
        {"raw-create-spring-joint", sb3_raw_create_spring_joint, ctx},
        {"raw-create-hinge-joint", sb3_raw_create_hinge_joint, ctx},
        {"raw-create-slider-joint", sb3_raw_create_slider_joint, ctx},
        {"raw-destroy-joint", sb3_raw_destroy_joint, ctx},
        {"raw-joint-valid?", sb3_raw_joint_valid, ctx},
        {"raw-joint-set-limits!", sb3_raw_joint_set_limits, ctx},
        {"raw-joint-set-motor!", sb3_raw_joint_set_motor, ctx},
        {"raw-joint-set-motor-damping!", sb3_raw_joint_set_motor_damping, ctx},
        {"raw-joint-set-break-impulse!", sb3_raw_joint_set_break_impulse, ctx},
        {"raw-joint-reaction-impulse", sb3_raw_joint_reaction_impulse, ctx},
        {"raw-joint-hinge-angle", sb3_raw_joint_hinge_angle, ctx},
        {"raw-joint-slider-position", sb3_raw_joint_slider_position, ctx},
        {"raw-joint-anchors", sb3_raw_joint_anchors, ctx},

        {"raw-raycast-closest", sb3_raw_raycast_closest, ctx},
        {"raw-raycast-all", sb3_raw_raycast_all, ctx},
        {"raw-sphere-cast", sb3_raw_sphere_cast, ctx},
        {"raw-query-aabb", sb3_raw_query_aabb, ctx},
        {"raw-overlap-point", sb3_raw_overlap_point, ctx},
        {"raw-contact-events", sb3_raw_contact_events, ctx},
    };
    if (!km_cartridge_register_library(cart, parts_3d, 3u, entries_3d, sizeof(entries_3d) / sizeof(entries_3d[0]))) {
        return false;
    }

    const char*             parts_2d[3]  = {"summa", "spitflat", "raw"};
    const KmHostNativeEntry entries_2d[] = {
        {"raw-world-create", sb2_raw_world_create, ctx},
        {"raw-world-destroy", sb2_raw_world_destroy, ctx},
        {"raw-world-step", sb2_raw_world_step, ctx},
        {"raw-world-set-gravity!", sb2_raw_world_set_gravity, ctx},
        {"raw-world-gravity", sb2_raw_world_gravity, ctx},
        {"raw-world-body-count", sb2_raw_world_body_count, ctx},
        {"raw-world-joint-count", sb2_raw_world_joint_count, ctx},
        {"raw-world-bodies", sb2_raw_world_bodies, ctx},
        {"raw-world-joints", sb2_raw_world_joints, ctx},

        {"raw-create-circle", sb2_raw_create_circle, ctx},
        {"raw-create-box", sb2_raw_create_box, ctx},
        {"raw-create-capsule", sb2_raw_create_capsule, ctx},
        {"raw-create-segment", sb2_raw_create_segment, ctx},
        {"raw-create-polygon", sb2_raw_create_polygon, ctx},
        {"raw-destroy-body", sb2_raw_destroy_body, ctx},
        {"raw-body-valid?", sb2_raw_body_valid, ctx},
        {"raw-body-type", sb2_raw_body_type, ctx},
        {"raw-body-shape-info", sb2_raw_body_shape_info, ctx},
        {"raw-body-position", sb2_raw_body_position, ctx},
        {"raw-body-set-position!", sb2_raw_body_set_position, ctx},
        {"raw-body-angle", sb2_raw_body_angle, ctx},
        {"raw-body-set-angle!", sb2_raw_body_set_angle, ctx},
        {"raw-body-velocity", sb2_raw_body_velocity, ctx},
        {"raw-body-set-velocity!", sb2_raw_body_set_velocity, ctx},
        {"raw-body-angular-velocity", sb2_raw_body_angular_velocity, ctx},
        {"raw-body-set-angular-velocity!", sb2_raw_body_set_angular_velocity, ctx},
        {"raw-body-world-vertices", sb2_raw_body_world_vertices, ctx},
        {"raw-body-aabb", sb2_raw_body_aabb, ctx},
        {"raw-body-set-material!", sb2_raw_body_set_material, ctx},
        {"raw-body-set-damping!", sb2_raw_body_set_damping, ctx},
        {"raw-body-set-fixed-rotation!", sb2_raw_body_set_fixed_rotation, ctx},
        {"raw-body-set-filter!", sb2_raw_body_set_filter, ctx},
        {"raw-body-set-sensor!", sb2_raw_body_set_sensor, ctx},
        {"raw-body-bullet?", sb2_raw_body_bullet, ctx},
        {"raw-body-set-bullet!", sb2_raw_body_set_bullet, ctx},
        {"raw-body-sleeping?", sb2_raw_body_sleeping, ctx},
        {"raw-body-wake!", sb2_raw_body_wake, ctx},
        {"raw-apply-force!", sb2_raw_apply_force, ctx},
        {"raw-apply-force-at-point!", sb2_raw_apply_force_at_point, ctx},
        {"raw-apply-torque!", sb2_raw_apply_torque, ctx},
        {"raw-apply-impulse!", sb2_raw_apply_impulse, ctx},
        {"raw-apply-impulse-at-point!", sb2_raw_apply_impulse_at_point, ctx},

        {"raw-create-revolute-joint", sb2_raw_create_revolute_joint, ctx},
        {"raw-create-distance-joint", sb2_raw_create_distance_joint, ctx},
        {"raw-create-spring-joint", sb2_raw_create_spring_joint, ctx},
        {"raw-create-weld-joint", sb2_raw_create_weld_joint, ctx},
        {"raw-create-mouse-joint", sb2_raw_create_mouse_joint, ctx},
        {"raw-create-prismatic-joint", sb2_raw_create_prismatic_joint, ctx},
        {"raw-joint-set-target!", sb2_raw_joint_set_target, ctx},
        {"raw-destroy-joint", sb2_raw_destroy_joint, ctx},
        {"raw-joint-valid?", sb2_raw_joint_valid, ctx},
        {"raw-joint-set-limits!", sb2_raw_joint_set_limits, ctx},
        {"raw-joint-set-motor!", sb2_raw_joint_set_motor, ctx},
        {"raw-joint-set-motor-damping!", sb2_raw_joint_set_motor_damping, ctx},
        {"raw-joint-set-break-impulse!", sb2_raw_joint_set_break_impulse, ctx},
        {"raw-joint-reaction-impulse", sb2_raw_joint_reaction_impulse, ctx},
        {"raw-joint-revolute-angle", sb2_raw_joint_revolute_angle, ctx},
        {"raw-joint-prismatic-translation", sb2_raw_joint_prismatic_translation, ctx},
        {"raw-joint-anchors", sb2_raw_joint_anchors, ctx},

        {"raw-raycast-closest", sb2_raw_raycast_closest, ctx},
        {"raw-raycast-all", sb2_raw_raycast_all, ctx},
        {"raw-query-aabb", sb2_raw_query_aabb, ctx},
        {"raw-query-point", sb2_raw_query_point, ctx},
        {"raw-contact-events", sb2_raw_contact_events, ctx},
    };
    return km_cartridge_register_library(cart, parts_2d, 3u, entries_2d, sizeof(entries_2d) / sizeof(entries_2d[0]));
}
