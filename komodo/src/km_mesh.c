#include <komodo/km_mesh.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum {
    KM_MESH_SLOT_BITS = 16,
    KM_MESH_SLOT_MASK = (1 << KM_MESH_SLOT_BITS) - 1,
    KM_MESH_MAX       = KM_MESH_SLOT_MASK,
    KM_MESH_GEN_MASK  = 0xFFFF,
};

/* ── Vectors ── */

static float km_dot3(KmVec3 a, KmVec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static KmVec3 km_cross3(KmVec3 a, KmVec3 b) {
    return (KmVec3){a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

static bool km_finite3(KmVec3 v) {
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

/* False for a zero or non-finite vector. Divides by the largest part first so that squaring cannot overflow. */
static bool km_normalize3(KmVec3 v, KmVec3* out) {
    const float m = fmaxf(fabsf(v.x), fmaxf(fabsf(v.y), fabsf(v.z)));
    if (!km_finite3(v) || !(m > 0.0f))
        return false;
    const KmVec3 s   = {v.x / m, v.y / m, v.z / m};
    const float  len = sqrtf(km_dot3(s, s));
    *out             = (KmVec3){s.x / len, s.y / len, s.z / len};
    return true;
}

static KmVec3 km_color_to_vec3(KmColor c) {
    return (KmVec3){(float)c.r / 255.0f, (float)c.g / 255.0f, (float)c.b / 255.0f};
}

/* Returns `buf`, or a larger copy of it; nullptr, leaving `buf` alone, when out of memory. */
static void* km_grow(void* buf, size_t* cap, size_t need, size_t item_size) {
    if (need <= *cap)
        return buf;
    size_t next = *cap ? *cap : 64u;
    while (next < need)
        next *= 2u;
    void* grown = realloc(buf, next * item_size);
    if (grown)
        *cap = next;
    return grown;
}

/* ── Mesh store ── */

static KmMesh* km_mesh_get_mut(const KmMeshStore* store, KmMeshId id) {
    const uint32_t slot = id & KM_MESH_SLOT_MASK;
    if (!store || slot == 0u || slot > store->count)
        return nullptr;
    KmMesh* m = &store->slots[slot - 1u];
    return m->in_use && m->generation == (id >> KM_MESH_SLOT_BITS) ? m : nullptr;
}

void km_mesh_store_init(KmMeshStore* store) {
    if (store)
        *store = (KmMeshStore){0};
}

void km_mesh_store_free(KmMeshStore* store) {
    if (!store)
        return;
    for (uint32_t i = 0; i < store->count; ++i) {
        free(store->slots[i].vertices);
        free(store->slots[i].indices);
    }
    free(store->slots);
    *store = (KmMeshStore){0};
}

/* Fills in everything of `out` but its generation and version. */
static bool km_mesh_build(const KmMeshVertex* vertices,
                          size_t              vertex_count,
                          const uint32_t*     indices,
                          size_t              index_count,
                          KmTextureId         texture,
                          KmMesh*             out) {
    if (vertex_count > UINT32_MAX || index_count > UINT32_MAX || index_count % 3u != 0u ||
        (vertex_count > 0u && !vertices) || (index_count > 0u && !indices))
        return false;
    bool see_through = false;
    for (size_t i = 0u; i < vertex_count; ++i) {
        const KmMeshVertex* v = &vertices[i];
        if (!km_finite3(v->position) || !km_finite3(v->normal) || !isfinite(v->uv.x) || !isfinite(v->uv.y))
            return false;
        see_through = see_through || v->color.a < 255u;
    }
    for (size_t i = 0u; i < index_count; ++i) {
        if (indices[i] >= vertex_count)
            return false;
    }
    KmMesh mesh = {
        .vertex_count = (uint32_t)vertex_count,
        .index_count  = (uint32_t)index_count,
        .texture      = texture,
        .see_through  = see_through,
        .in_use       = true,
    };
    if (index_count > 0u) {
        mesh.vertices = malloc(vertex_count * sizeof(*vertices));
        mesh.indices  = malloc(index_count * sizeof(*indices));
        if (!mesh.vertices || !mesh.indices) {
            free(mesh.vertices);
            free(mesh.indices);
            return false;
        }
        memcpy(mesh.vertices, vertices, vertex_count * sizeof(*vertices));
        memcpy(mesh.indices, indices, index_count * sizeof(*indices));
    }
    *out = mesh;
    return true;
}

KmMeshId km_mesh_create(KmMeshStore*        store,
                        const KmMeshVertex* vertices,
                        size_t              vertex_count,
                        const uint32_t*     indices,
                        size_t              index_count,
                        KmTextureId         texture) {
    if (!store)
        return 0u;
    uint32_t slot = 0u;
    while (slot < store->count && store->slots[slot].in_use)
        slot++;
    if (slot == store->count) {
        KmMesh* slots =
            slot < KM_MESH_MAX ? km_grow(store->slots, &store->capacity, (size_t)slot + 1u, sizeof(KmMesh)) : nullptr;
        if (!slots)
            return 0u;
        store->slots       = slots;
        store->slots[slot] = (KmMesh){0};
    }
    KmMesh mesh = {0};
    if (!km_mesh_build(vertices, vertex_count, indices, index_count, texture, &mesh))
        return 0u;
    if (slot == store->count)
        store->count++;
    mesh.generation    = (store->slots[slot].generation + 1u) & KM_MESH_GEN_MASK;
    mesh.version       = ++store->last_version;
    store->slots[slot] = mesh;
    return (mesh.generation << KM_MESH_SLOT_BITS) | (slot + 1u);
}

bool km_mesh_set(KmMeshStore*        store,
                 KmMeshId            id,
                 const KmMeshVertex* vertices,
                 size_t              vertex_count,
                 const uint32_t*     indices,
                 size_t              index_count,
                 KmTextureId         texture) {
    KmMesh* const old  = km_mesh_get_mut(store, id);
    KmMesh        mesh = {0};
    if (!old || !km_mesh_build(vertices, vertex_count, indices, index_count, texture, &mesh))
        return false;
    mesh.generation = old->generation;
    mesh.version    = ++store->last_version;
    free(old->vertices);
    free(old->indices);
    *old = mesh;
    return true;
}

bool km_mesh_destroy(KmMeshStore* store, KmMeshId id) {
    KmMesh* const m = km_mesh_get_mut(store, id);
    if (!m)
        return false;
    free(m->vertices);
    free(m->indices);
    *m = (KmMesh){.generation = m->generation};
    return true;
}

const KmMesh* km_mesh_get(const KmMeshStore* store, KmMeshId id) {
    return km_mesh_get_mut(store, id);
}

/* ── Scene ── */

void km_scene_reset(KmScene* scene) {
    if (!scene)
        return;
    *scene = (KmScene){
        .sun_dir   = {0.48f, 0.8f, 0.36f},
        .sun_color = {0.7f, 0.7f, 0.7f},
        .ambient   = {0.35f, 0.35f, 0.35f},
        .draws     = scene->draws,
        .draw_cap  = scene->draw_cap,
    };
}

void km_scene_free(KmScene* scene) {
    if (!scene)
        return;
    free(scene->draws);
    *scene = (KmScene){0};
}

bool km_scene_set_camera(KmScene* scene, double x, double y, double z, KmVec3 dir, KmVec3 up, float fov_y) {
    KmVec3 forward = {0};
    KmVec3 up_unit = {0};
    if (!scene || !isfinite(x) || !isfinite(y) || !isfinite(z) || !km_normalize3(dir, &forward) ||
        !km_normalize3(up, &up_unit) || !(fov_y > 0.0f && fov_y < 3.14159265f))
        return false;
    KmVec3 side = km_cross3(forward, up_unit);
    if (km_dot3(side, side) < 1e-10f) {
        /* Looking along `up`: any axis across the view will do. */
        side = km_cross3(forward, fabsf(forward.z) < 0.9f ? (KmVec3){0.0f, 0.0f, -1.0f} : (KmVec3){0.0f, 1.0f, 0.0f});
    }
    KmVec3 right = {0};
    if (!km_normalize3(side, &right))
        return false;
    scene->has_camera = true;
    scene->camera     = (KmCamera){
        .x       = x,
        .y       = y,
        .z       = z,
        .right   = right,
        .up      = km_cross3(right, forward),
        .forward = forward,
        .fov_y   = fov_y,
    };
    return true;
}

bool km_scene_set_sun(KmScene* scene, KmVec3 toward_sun, KmColor color) {
    KmVec3 dir = {0};
    if (!scene || !km_normalize3(toward_sun, &dir))
        return false;
    scene->sun_dir   = dir;
    scene->sun_color = km_color_to_vec3(color);
    return true;
}

void km_scene_set_ambient(KmScene* scene, KmColor color) {
    if (scene)
        scene->ambient = km_color_to_vec3(color);
}

bool km_scene_set_haze(KmScene* scene, float start, float end, KmColor color) {
    if (!scene || !isfinite(start) || !isfinite(end) || start < 0.0f || !(end > start))
        return false;
    scene->has_haze   = true;
    scene->haze_start = start;
    scene->haze_end   = end;
    scene->haze_color = km_color_to_vec3(color);
    return true;
}

bool km_scene_draw(KmScene* scene, KmMeshId mesh, const KmTransform* transform, KmColor tint) {
    if (!scene || !transform || mesh == 0u || !isfinite(transform->x) || !isfinite(transform->y) ||
        !isfinite(transform->z))
        return false;
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            if (!isfinite(transform->basis[r][c]))
                return false;
        }
    }
    KmMeshDraw* draws = km_grow(scene->draws, &scene->draw_cap, scene->draw_count + 1u, sizeof(KmMeshDraw));
    if (!draws)
        return false;
    scene->draws                      = draws;
    scene->draws[scene->draw_count++] = (KmMeshDraw){.mesh = mesh, .tint = tint, .transform = *transform};
    return true;
}

KmTransform
km_transform_euler(double x, double y, double z, float yaw, float pitch, float roll, float sx, float sy, float sz) {
    const float cy = cosf(yaw), sn_y = sinf(yaw);
    const float cp = cosf(pitch), sp = sinf(pitch);
    const float cr = cosf(roll), sr = sinf(roll);
    return (KmTransform){
        .basis =
            {
                {(cy * cr + sn_y * sp * sr) * sx, (sn_y * sp * cr - cy * sr) * sy, sn_y * cp * sz},
                {cp * sr * sx, cp * cr * sy, -sp * sz},
                {(cy * sp * sr - sn_y * cr) * sx, (sn_y * sr + cy * sp * cr) * sy, cy * cp * sz},
            },
        .x = x,
        .y = y,
        .z = z,
    };
}

/* ── Draw order ── */

typedef struct {
    size_t   index;
    double   distance2;
    KmMeshId mesh;
    bool     see_through;
} KmSortKey;

static int km_sort_key_compare(const void* pa, const void* pb) {
    const KmSortKey* a = pa;
    const KmSortKey* b = pb;
    if (a->see_through != b->see_through)
        return a->see_through ? 1 : -1;
    if (a->see_through && a->distance2 != b->distance2)
        return a->distance2 > b->distance2 ? -1 : 1;
    if (!a->see_through && a->mesh != b->mesh)
        return a->mesh < b->mesh ? -1 : 1;
    return a->index < b->index ? -1 : (a->index > b->index ? 1 : 0);
}

bool km_scene_build_frame(const KmScene* scene, const KmMeshStore* meshes, KmSceneFrame* out) {
    if (!out)
        return false;
    out->instance_count = 0u;
    out->batch_count    = 0u;
    if (!scene || !meshes || !scene->has_camera || scene->draw_count == 0u)
        return true;
    KmSortKey* keys = km_grow(out->sort_buf, &out->sort_cap, scene->draw_count, sizeof(KmSortKey));
    if (!keys)
        return false;
    out->sort_buf             = keys;
    KmMeshInstance* instances = km_grow(out->instances, &out->instance_cap, scene->draw_count, sizeof(KmMeshInstance));
    if (!instances)
        return false;
    out->instances = instances;

    const KmCamera* cam = &scene->camera;
    size_t          n   = 0u;
    for (size_t i = 0u; i < scene->draw_count; ++i) {
        const KmMeshDraw* d    = &scene->draws[i];
        const KmMesh*     mesh = km_mesh_get(meshes, d->mesh);
        if (!mesh || mesh->index_count == 0u || d->tint.a == 0u)
            continue;
        const double dx = d->transform.x - cam->x;
        const double dy = d->transform.y - cam->y;
        const double dz = d->transform.z - cam->z;
        if (!isfinite((float)dx) || !isfinite((float)dy) || !isfinite((float)dz))
            continue;
        keys[n++] = (KmSortKey){
            .index       = i,
            .distance2   = dx * dx + dy * dy + dz * dz,
            .mesh        = d->mesh,
            .see_through = mesh->see_through || d->tint.a < 255u,
        };
    }
    if (n == 0u)
        return true;
    qsort(keys, n, sizeof(*keys), km_sort_key_compare);

    for (size_t i = 0u; i < n; ++i) {
        const KmMeshDraw*  d         = &scene->draws[keys[i].index];
        const KmTransform* t         = &d->transform;
        const float        offset[3] = {(float)(t->x - cam->x), (float)(t->y - cam->y), (float)(t->z - cam->z)};
        KmMeshInstance*    inst      = &out->instances[i];
        inst->tint                   = d->tint;
        for (int r = 0; r < 3; ++r) {
            memcpy(inst->rows[r], t->basis[r], sizeof(t->basis[r]));
            inst->rows[r][3] = offset[r];
        }
        KmMeshBatch* last = out->batch_count > 0u ? &out->batches[out->batch_count - 1u] : nullptr;
        if (last && last->mesh == d->mesh && last->see_through == keys[i].see_through) {
            last->count++;
            continue;
        }
        KmMeshBatch* batches = km_grow(out->batches, &out->batch_cap, out->batch_count + 1u, sizeof(KmMeshBatch));
        if (!batches) {
            out->batch_count = 0u;
            return false;
        }
        out->batches = batches;
        out->batches[out->batch_count++] =
            (KmMeshBatch){.mesh = d->mesh, .see_through = keys[i].see_through, .first = i, .count = 1u};
    }
    out->instance_count = n;
    return true;
}

void km_scene_frame_free(KmSceneFrame* frame) {
    if (!frame)
        return;
    free(frame->instances);
    free(frame->batches);
    free(frame->sort_buf);
    *frame = (KmSceneFrame){0};
}

void km_camera_matrix(const KmCamera* cam, float aspect, float out[16]) {
    const float fy = 1.0f / tanf(cam->fov_y * 0.5f);
    const float fx = fy / aspect;
    /* Clip z is constant and clip w is the view distance, so depth is KM_CAMERA_NEAR / distance. */
    const float m[16] = {
        cam->right.x * fx,
        cam->up.x * fy,
        0.0f,
        cam->forward.x,
        cam->right.y * fx,
        cam->up.y * fy,
        0.0f,
        cam->forward.y,
        cam->right.z * fx,
        cam->up.z * fy,
        0.0f,
        cam->forward.z,
        0.0f,
        0.0f,
        KM_CAMERA_NEAR,
        0.0f,
    };
    memcpy(out, m, sizeof(m));
}

/* ── Shaders ── km_raster.c computes the same thing; change both together. */

const char* km_mesh_vert_shader_scm(void) {
    return "(shader :vertex\n"
           "  (uniforms (0 :mat4 view-proj) (1 :vec4 sun-dir) (2 :vec4 sun-color) (3 :vec4 ambient))\n"
           "  (inputs (0 :vec3 pos) (1 :vec3 normal) (2 :vec2 uv) (3 :vec4 color)\n"
           "          (4 :vec4 row0) (5 :vec4 row1) (6 :vec4 row2) (7 :vec4 tint))\n"
           "  (outputs (0 :vec2 v-uv) (1 :vec4 v-color) (2 :vec3 v-rel))\n"
           "  (body\n"
           "    (let ((p (vec4 pos 1.0))\n"
           "          (rel (vec3 (dot row0 p) (dot row1 p) (dot row2 p)))\n"
           /* Normals go through the cofactor matrix, which stays right under uneven scale and mirroring. */
           "          (c0 (cross (.xyz row1) (.xyz row2)))\n"
           "          (c1 (cross (.xyz row2) (.xyz row0)))\n"
           "          (c2 (cross (.xyz row0) (.xyz row1)))\n"
           "          (n (vec3 (dot c0 normal) (dot c1 normal) (dot c2 normal)))\n"
           "          (facing (if (< (dot (.xyz row0) c0) 0.0) -1.0 1.0))\n"
           "          (lambert (max 0.0 (/ (* facing (dot n (.xyz sun-dir))) (max (length n) 1e-20))))\n"
           "          (light (+ (.xyz ambient) (* (.xyz sun-color) lambert))))\n"
           "      (set! gl-position (* view-proj (vec4 rel 1.0)))\n"
           "      (set! v-uv uv)\n"
           "      (set! v-color (* (* color tint) (vec4 light 1.0)))\n"
           "      (set! v-rel rel))))";
}

const char* km_mesh_frag_shader_scm(void) {
    /* haze-params: start, 1 / (end - start), and 1 for solid meshes, whose alpha is not meant to be used. */
    return "(shader :fragment\n"
           "  (uniforms (0 :vec4 haze-color) (1 :vec4 haze-params))\n"
           "  (samplers (0 tex))\n"
           "  (inputs (0 :vec2 v-uv) (1 :vec4 v-color) (2 :vec3 v-rel))\n"
           "  (outputs (0 :vec4 frag-color))\n"
           "  (body\n"
           "    (let ((c (* (sample tex v-uv) v-color))\n"
           "          (lit (min (.xyz c) (vec3 1.0 1.0 1.0)))\n"
           "          (h (clamp (* (- (length v-rel) (.x haze-params)) (.y haze-params)) 0.0 1.0))\n"
           "          (rgb (+ lit (* (- (.xyz haze-color) lit) h))))\n"
           "      (set! frag-color (vec4 rgb (max (.w c) (.z haze-params)))))))";
}
