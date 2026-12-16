#ifndef SUMMA_MODELER_H
#define SUMMA_MODELER_H

/*
 * summa/modeler/modeler.h — zero-dep C23 3D mesh + half-edge kernel, modifiers, UV/rigging, glTF/OBJ/DRON & Spitball
 * hull. No external dependencies. C23.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/arena/arena.h>
#include <summa/dron/dron.h>
#include <summa/json/json.h>
#include <summa/spitball/spitball.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef struct {
    float u, v;
} SummaModelerVec2;

typedef struct {
    float x, y, z;
} SummaModelerVec3;

typedef struct {
    float r, g, b, a;
} SummaModelerColor;

typedef struct {
    char  name[32];
    float albedo[3];
    float roughness;
    float metallic;
} SummaModelerMatSlot;

typedef struct {
    SummaModelerVec3  pos;
    SummaModelerVec3  normal;
    SummaModelerVec2  uv;
    SummaModelerColor color;
    uint16_t          bone_idx[2];
    float             bone_weight[2];
    bool              selected;
} SummaModelerVertex;

typedef struct {
    uint32_t         vert_offset;
    uint32_t         vert_count;
    uint32_t         material_idx;
    bool             smooth;
    bool             selected;
    SummaModelerVec3 normal;
} SummaModelerFace;

typedef struct {
    uint32_t origin_vert;
    uint32_t target_vert;
    int32_t  face_idx;
    int32_t  next;
    int32_t  prev;
    int32_t  twin;
    bool     seam;
    bool     selected;
} SummaModelerHalfEdge;

typedef enum {
    SUMMA_MODELER_MODE_OBJECT = 0,
    SUMMA_MODELER_MODE_VERTEX = 1,
    SUMMA_MODELER_MODE_EDGE   = 2,
    SUMMA_MODELER_MODE_FACE   = 3,
} SummaModelerEditMode;

typedef enum {
    SUMMA_MODELER_SHADE_WIREFRAME = 0,
    SUMMA_MODELER_SHADE_SOLID     = 1,
    SUMMA_MODELER_SHADE_TEXTURED  = 2,
    SUMMA_MODELER_SHADE_XRAY      = 3,
} SummaModelerShadeMode;

typedef enum {
    SUMMA_MODELER_MOD_MIRROR    = 0,
    SUMMA_MODELER_MOD_SUBDIVIDE = 1,
    SUMMA_MODELER_MOD_BEVEL     = 2,
    SUMMA_MODELER_MOD_SOLIDIFY  = 3,
} SummaModelerModKind;

typedef struct {
    SummaModelerModKind kind;
    bool                enabled;
    int                 axis;   /* 0=X, 1=Y, 2=Z for Mirror */
    int                 levels; /* Subdivisions */
    float               param;  /* Bevel width / Solidify thickness */
} SummaModelerModifier;

typedef enum {
    SUMMA_MODELER_UV_BOX    = 0,
    SUMMA_MODELER_UV_PLANAR = 1,
    SUMMA_MODELER_UV_SMART  = 2,
} SummaModelerUvMode;

enum {
    SUMMA_MODELER_AXIS_ALL = 0,
    SUMMA_MODELER_AXIS_X   = 1,
    SUMMA_MODELER_AXIS_Y   = 2,
    SUMMA_MODELER_AXIS_Z   = 4,
    SUMMA_MODELER_MAX_UNDO = 32,
};

typedef struct {
    char             name[32];
    int32_t          parent;
    SummaModelerVec3 head;
    SummaModelerVec3 tail;
    SummaModelerVec3 rot_euler;
} SummaModelerBone;

typedef struct {
    float            time;
    uint32_t         bone_idx;
    SummaModelerVec3 rot_euler;
} SummaModelerKeyframe;

typedef struct {
    SummaArenaMark      mark;
    uint32_t            vert_count;
    uint32_t            corner_count;
    uint32_t            face_count;
    SummaModelerVertex* verts;
    uint32_t*           corners;
    SummaModelerFace*   faces;
} SummaModelerUndoSnap;

typedef struct {
    SummaModelerVertex* verts;
    uint32_t            vert_count;
    uint32_t            vert_cap;

    uint32_t* corners;
    uint32_t  corner_count;
    uint32_t  corner_cap;

    SummaModelerFace* faces;
    uint32_t          face_count;
    uint32_t          face_cap;

    SummaModelerHalfEdge* half_edges;
    uint32_t              half_edge_count;
    uint32_t              half_edge_cap;

    SummaModelerModifier* modifiers;
    size_t                modifier_count;
    size_t                modifier_cap;

    SummaModelerMatSlot* materials;
    size_t               material_count;
    size_t               material_cap;

    SummaModelerBone* bones;
    size_t            bone_count;
    size_t            bone_cap;

    SummaModelerKeyframe* keyframes;
    size_t                keyframe_count;
    size_t                keyframe_cap;

    SummaArena           undo_arena;
    SummaModelerUndoSnap undo_snaps[SUMMA_MODELER_MAX_UNDO];
    size_t               undo_len;
    size_t               undo_cursor;

    SummaModelerEditMode  edit_mode;
    SummaModelerShadeMode shade_mode;
    bool                  show_normals;
    uint32_t              axis_lock;
} SummaModelerMesh;

/* ── API ──────────────────────────────────────────────────────────────────── */

bool summa_modeler_mesh_init(SummaModelerMesh* m);
void summa_modeler_mesh_free(SummaModelerMesh* m);
void summa_modeler_free_ptr(void* p);
void summa_modeler_mesh_clear_geom(SummaModelerMesh* m);
bool summa_modeler_mesh_copy_geom(SummaModelerMesh* dst, const SummaModelerMesh* src);

uint32_t summa_modeler_add_vertex(SummaModelerMesh* m, float x, float y, float z, float u, float v);
int32_t
summa_modeler_add_face(SummaModelerMesh* m, const uint32_t* v_indices, uint32_t count, uint32_t mat_idx, bool smooth);
bool summa_modeler_rebuild_half_edges(SummaModelerMesh* m);
void summa_modeler_recompute_normals(SummaModelerMesh* m);

/* Undo / Redo via SummaArena */
bool summa_modeler_push_undo(SummaModelerMesh* m);
bool summa_modeler_undo(SummaModelerMesh* m);
bool summa_modeler_redo(SummaModelerMesh* m);

/* Primitives */
bool summa_modeler_make_cube(SummaModelerMesh* m, float size, uint32_t subdivs);
bool summa_modeler_make_plane(SummaModelerMesh* m, float size, uint32_t subdivs);
bool summa_modeler_make_sphere(SummaModelerMesh* m, float radius, uint32_t segs, uint32_t rings);
bool summa_modeler_make_icosphere(SummaModelerMesh* m, float radius, uint32_t subdivs);
bool summa_modeler_make_cylinder(SummaModelerMesh* m, float radius, float height, uint32_t segs);
bool summa_modeler_make_cone(SummaModelerMesh* m, float radius, float height, uint32_t segs);
bool summa_modeler_make_torus(SummaModelerMesh* m, float major_r, float minor_r, uint32_t maj_segs, uint32_t min_segs);

/* Selection */
void summa_modeler_select_all(SummaModelerMesh* m, bool selected);
void summa_modeler_select_box(
    SummaModelerMesh* m, float min_x, float min_y, float min_z, float max_x, float max_y, float max_z);
void summa_modeler_select_face(SummaModelerMesh* m, uint32_t face_idx, bool clear_first);
bool summa_modeler_select_edge_loop(SummaModelerMesh* m, uint32_t half_edge_idx);
bool summa_modeler_select_edge_ring(SummaModelerMesh* m, uint32_t half_edge_idx);

/* Transforms & Edit Tools */
void summa_modeler_translate_selected(SummaModelerMesh* m, float dx, float dy, float dz, uint32_t axis_mask);
void summa_modeler_rotate_selected(SummaModelerMesh* m, float rx, float ry, float rz, uint32_t axis_mask);
void summa_modeler_scale_selected(SummaModelerMesh* m, float sx, float sy, float sz, uint32_t axis_mask);
bool summa_modeler_extrude_selected_faces(SummaModelerMesh* m, float dist);
bool summa_modeler_inset_selected_faces(SummaModelerMesh* m, float amount);
bool summa_modeler_bevel_selected(SummaModelerMesh* m, float width);
bool summa_modeler_subdivide_faces(SummaModelerMesh* m, bool selected_only);
bool summa_modeler_loop_cut(SummaModelerMesh* m, int axis, float plane_pos);
bool summa_modeler_merge_selected_verts(SummaModelerMesh* m);
bool summa_modeler_bridge_faces(SummaModelerMesh* m, uint32_t face_a, uint32_t face_b);
bool summa_modeler_mirror_geometry(SummaModelerMesh* m, int axis);
void summa_modeler_set_smooth_shading(SummaModelerMesh* m, bool smooth, bool selected_only);

/* UVs, Modifiers & Rigging */
bool    summa_modeler_mark_seam(SummaModelerMesh* m, uint32_t half_edge_idx, bool seam);
void    summa_modeler_unwrap_uv(SummaModelerMesh* m, SummaModelerUvMode mode);
int32_t summa_modeler_add_modifier(SummaModelerMesh* m, SummaModelerModKind kind, int axis, int levels, float param);
bool    summa_modeler_eval_modifiers(const SummaModelerMesh* src, SummaModelerMesh* out_eval);
int32_t summa_modeler_add_bone(
    SummaModelerMesh* m, const char* name, int32_t parent, SummaModelerVec3 head, SummaModelerVec3 tail);
bool summa_modeler_add_keyframe(SummaModelerMesh* m, float time, uint32_t bone_idx, SummaModelerVec3 rot_euler);
bool summa_modeler_eval_pose(const SummaModelerMesh* src, float time, SummaModelerMesh* out_posed);

/* Serialization, Interchange & Physics Collision */
bool summa_modeler_to_dron_text(const SummaModelerMesh* m, bool pretty, char** out_text, size_t* out_len);
bool summa_modeler_from_dron_text(const char* text, SummaModelerMesh* out_m, char* err_buf, size_t err_cap);
bool summa_modeler_export_obj(const SummaModelerMesh* m, char** out_text, size_t* out_len);
bool summa_modeler_import_obj(const char* obj_text, SummaModelerMesh* out_m);
bool summa_modeler_export_gltf_json(const SummaModelerMesh* m, bool pretty, char** out_text, size_t* out_len);
bool summa_modeler_export_glb(const SummaModelerMesh* m, uint8_t** out_bytes, size_t* out_len);
SummaSpitballShape summa_modeler_build_spitball_hull(const SummaModelerMesh* m);

/* Software 3D Viewport Renderer */
bool summa_modeler_render_viewport(const SummaModelerMesh* m,
                                   float                   cam_yaw,
                                   float                   cam_pitch,
                                   float                   cam_dist,
                                   float                   pan_x,
                                   float                   pan_y,
                                   SummaModelerShadeMode   shade_mode,
                                   bool                    show_normals,
                                   const uint8_t*          tex_rgba,
                                   uint32_t                tex_w,
                                   uint32_t                tex_h,
                                   uint32_t                out_w,
                                   uint32_t                out_h,
                                   uint8_t*                out_rgba);

#ifdef __cplusplus
}
#endif

#endif /* SUMMA_MODELER_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_MODELER_IMPLEMENTATION
#ifndef SUMMA_MODELER_IMPLEMENTATION_ONCE
#define SUMMA_MODELER_IMPLEMENTATION_ONCE

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const float SUMMA_MOD_PI = 3.14159265358979323846f;

static SummaModelerVec3 summa_mod__v3_add(SummaModelerVec3 a, SummaModelerVec3 b) {
    return (SummaModelerVec3){a.x + b.x, a.y + b.y, a.z + b.z};
}
static SummaModelerVec3 summa_mod__v3_sub(SummaModelerVec3 a, SummaModelerVec3 b) {
    return (SummaModelerVec3){a.x - b.x, a.y - b.y, a.z - b.z};
}
static SummaModelerVec3 summa_mod__v3_scale(SummaModelerVec3 a, float s) {
    return (SummaModelerVec3){a.x * s, a.y * s, a.z * s};
}
static float summa_mod__v3_dot(SummaModelerVec3 a, SummaModelerVec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
static SummaModelerVec3 summa_mod__v3_cross(SummaModelerVec3 a, SummaModelerVec3 b) {
    return (SummaModelerVec3){a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
static SummaModelerVec3 summa_mod__v3_norm(SummaModelerVec3 v) {
    float l = sqrtf(summa_mod__v3_dot(v, v));
    return l > 1e-6f ? summa_mod__v3_scale(v, 1.0f / l) : (SummaModelerVec3){0.0f, 1.0f, 0.0f};
}

void summa_modeler_free_ptr(void* p) {
    free(p);
}

bool summa_modeler_mesh_init(SummaModelerMesh* m) {
    if (!m)
        return false;
    memset(m, 0, sizeof(*m));
    if (!summa_arena_init(&m->undo_arena, 65536u))
        return false;
    m->material_cap = 2u;
    m->materials    = calloc(m->material_cap, sizeof(SummaModelerMatSlot));
    if (!m->materials) {
        summa_arena_dispose(&m->undo_arena);
        return false;
    }
    m->material_count = 1u;
    snprintf(m->materials[0].name, sizeof(m->materials[0].name), "Default");
    m->materials[0].albedo[0] = 0.72f;
    m->materials[0].albedo[1] = 0.76f;
    m->materials[0].albedo[2] = 0.82f;
    m->materials[0].roughness = 0.45f;
    m->materials[0].metallic  = 0.1f;
    m->shade_mode             = SUMMA_MODELER_SHADE_SOLID;
    m->edit_mode              = SUMMA_MODELER_MODE_FACE;
    return true;
}

void summa_modeler_mesh_free(SummaModelerMesh* m) {
    if (!m)
        return;
    free(m->verts);
    free(m->corners);
    free(m->faces);
    free(m->half_edges);
    free(m->modifiers);
    free(m->materials);
    free(m->bones);
    free(m->keyframes);
    summa_arena_dispose(&m->undo_arena);
    memset(m, 0, sizeof(*m));
}

void summa_modeler_mesh_clear_geom(SummaModelerMesh* m) {
    if (!m)
        return;
    m->vert_count      = 0u;
    m->corner_count    = 0u;
    m->face_count      = 0u;
    m->half_edge_count = 0u;
}

bool summa_modeler_mesh_copy_geom(SummaModelerMesh* dst, const SummaModelerMesh* src) {
    if (!dst || !src)
        return false;
    summa_modeler_mesh_clear_geom(dst);
    for (uint32_t i = 0; i < src->vert_count; ++i) {
        if (src->vert_count > dst->vert_cap) {
            uint32_t            nc = src->vert_count;
            SummaModelerVertex* nv = realloc(dst->verts, nc * sizeof(SummaModelerVertex));
            if (!nv)
                return false;
            dst->verts    = nv;
            dst->vert_cap = nc;
        }
        dst->verts[i] = src->verts[i];
    }
    dst->vert_count = src->vert_count;
    if (src->corner_count > dst->corner_cap) {
        uint32_t  nc  = src->corner_count;
        uint32_t* nci = realloc(dst->corners, nc * sizeof(uint32_t));
        if (!nci)
            return false;
        dst->corners    = nci;
        dst->corner_cap = nc;
    }
    if (src->corner_count)
        memcpy(dst->corners, src->corners, src->corner_count * sizeof(uint32_t));
    dst->corner_count = src->corner_count;
    if (src->face_count > dst->face_cap) {
        uint32_t          nf  = src->face_count;
        SummaModelerFace* nfa = realloc(dst->faces, nf * sizeof(SummaModelerFace));
        if (!nfa)
            return false;
        dst->faces    = nfa;
        dst->face_cap = nf;
    }
    if (src->face_count)
        memcpy(dst->faces, src->faces, src->face_count * sizeof(SummaModelerFace));
    dst->face_count = src->face_count;
    return summa_modeler_rebuild_half_edges(dst);
}

uint32_t summa_modeler_add_vertex(SummaModelerMesh* m, float x, float y, float z, float u, float v) {
    if (!m)
        return UINT32_MAX;
    if (m->vert_count == m->vert_cap) {
        uint32_t            nc = m->vert_cap ? m->vert_cap * 2u : 32u;
        SummaModelerVertex* nv = realloc(m->verts, nc * sizeof(SummaModelerVertex));
        if (!nv)
            return UINT32_MAX;
        m->verts    = nv;
        m->vert_cap = nc;
    }
    uint32_t idx  = m->vert_count++;
    m->verts[idx] = (SummaModelerVertex){
        .pos    = {x, y, z},
        .normal = {0.0f, 1.0f, 0.0f},
        .uv     = {u, v},
        .color  = {1.0f, 1.0f, 1.0f, 1.0f},
    };
    return idx;
}

int32_t
summa_modeler_add_face(SummaModelerMesh* m, const uint32_t* v_indices, uint32_t count, uint32_t mat_idx, bool smooth) {
    if (!m || !v_indices || count < 3u)
        return -1;
    if (m->corner_count + count > m->corner_cap) {
        uint32_t nc = m->corner_cap ? m->corner_cap * 2u : 64u;
        while (nc < m->corner_count + count)
            nc *= 2u;
        uint32_t* nci = realloc(m->corners, nc * sizeof(uint32_t));
        if (!nci)
            return -1;
        m->corners    = nci;
        m->corner_cap = nc;
    }
    if (m->face_count == m->face_cap) {
        uint32_t          nf  = m->face_cap ? m->face_cap * 2u : 16u;
        SummaModelerFace* nfa = realloc(m->faces, nf * sizeof(SummaModelerFace));
        if (!nfa)
            return -1;
        m->faces    = nfa;
        m->face_cap = nf;
    }
    uint32_t off = m->corner_count;
    for (uint32_t i = 0; i < count; ++i)
        m->corners[off + i] = v_indices[i];
    m->corner_count += count;
    int32_t fidx   = (int32_t)m->face_count++;
    m->faces[fidx] = (SummaModelerFace){
        .vert_offset  = off,
        .vert_count   = count,
        .material_idx = mat_idx,
        .smooth       = smooth,
    };
    return fidx;
}

bool summa_modeler_rebuild_half_edges(SummaModelerMesh* m) {
    if (!m)
        return false;
    m->half_edge_count = 0u;
    if (m->corner_count == 0u)
        return true;
    if (m->corner_count > m->half_edge_cap) {
        SummaModelerHalfEdge* nh = realloc(m->half_edges, m->corner_count * sizeof(SummaModelerHalfEdge));
        if (!nh)
            return false;
        m->half_edges    = nh;
        m->half_edge_cap = m->corner_count;
    }
    for (uint32_t f = 0; f < m->face_count; ++f) {
        const SummaModelerFace* fa   = &m->faces[f];
        uint32_t                base = m->half_edge_count;
        for (uint32_t k = 0; k < fa->vert_count; ++k) {
            uint32_t va       = m->corners[fa->vert_offset + k];
            uint32_t vb       = m->corners[fa->vert_offset + ((k + 1u) % fa->vert_count)];
            uint32_t he       = m->half_edge_count++;
            m->half_edges[he] = (SummaModelerHalfEdge){
                .origin_vert = va,
                .target_vert = vb,
                .face_idx    = (int32_t)f,
                .next        = (int32_t)(base + ((k + 1u) % fa->vert_count)),
                .prev        = (int32_t)(base + ((k + fa->vert_count - 1u) % fa->vert_count)),
                .twin        = -1,
            };
        }
    }
    for (uint32_t i = 0; i < m->half_edge_count; ++i) {
        if (m->half_edges[i].twin >= 0)
            continue;
        uint32_t a = m->half_edges[i].origin_vert;
        uint32_t b = m->half_edges[i].target_vert;
        for (uint32_t j = i + 1u; j < m->half_edge_count; ++j) {
            if (m->half_edges[j].origin_vert == b && m->half_edges[j].target_vert == a) {
                m->half_edges[i].twin = (int32_t)j;
                m->half_edges[j].twin = (int32_t)i;
                break;
            }
        }
    }
    return true;
}

void summa_modeler_recompute_normals(SummaModelerMesh* m) {
    if (!m)
        return;
    for (uint32_t v = 0; v < m->vert_count; ++v)
        m->verts[v].normal = (SummaModelerVec3){0.0f, 0.0f, 0.0f};
    for (uint32_t f = 0; f < m->face_count; ++f) {
        SummaModelerFace* fa = &m->faces[f];
        if (fa->vert_count < 3u)
            continue;
        SummaModelerVec3 p0 = m->verts[m->corners[fa->vert_offset]].pos;
        SummaModelerVec3 p1 = m->verts[m->corners[fa->vert_offset + 1u]].pos;
        SummaModelerVec3 p2 = m->verts[m->corners[fa->vert_offset + 2u]].pos;
        SummaModelerVec3 fn =
            summa_mod__v3_norm(summa_mod__v3_cross(summa_mod__v3_sub(p1, p0), summa_mod__v3_sub(p2, p0)));
        fa->normal = fn;
        for (uint32_t k = 0; k < fa->vert_count; ++k) {
            uint32_t vi         = m->corners[fa->vert_offset + k];
            m->verts[vi].normal = summa_mod__v3_add(m->verts[vi].normal, fn);
        }
    }
    for (uint32_t v = 0; v < m->vert_count; ++v)
        m->verts[v].normal = summa_mod__v3_norm(m->verts[v].normal);
}

bool summa_modeler_push_undo(SummaModelerMesh* m) {
    if (!m)
        return false;
    if (m->undo_cursor < m->undo_len) {
        SummaArenaMark rewind_mk = m->undo_snaps[m->undo_cursor].mark;
        summa_arena_rewind(&m->undo_arena, rewind_mk);
        m->undo_len = m->undo_cursor;
    }
    if (m->undo_len >= SUMMA_MODELER_MAX_UNDO) {
        summa_arena_reset(&m->undo_arena);
        m->undo_len    = 0u;
        m->undo_cursor = 0u;
    }
    SummaArenaMark       mk   = summa_arena_mark(&m->undo_arena);
    size_t               vsz  = (size_t)m->vert_count * sizeof(SummaModelerVertex);
    size_t               csz  = (size_t)m->corner_count * sizeof(uint32_t);
    size_t               fsz  = (size_t)m->face_count * sizeof(SummaModelerFace);
    SummaModelerUndoSnap snap = {
        .mark         = mk,
        .vert_count   = m->vert_count,
        .corner_count = m->corner_count,
        .face_count   = m->face_count,
        .verts        = vsz ? summa_arena_memdup(&m->undo_arena, m->verts, vsz) : nullptr,
        .corners      = csz ? summa_arena_memdup(&m->undo_arena, m->corners, csz) : nullptr,
        .faces        = fsz ? summa_arena_memdup(&m->undo_arena, m->faces, fsz) : nullptr,
    };
    m->undo_snaps[m->undo_len++] = snap;
    m->undo_cursor               = m->undo_len;
    return true;
}

static bool summa_mod__restore_snap(SummaModelerMesh* m, const SummaModelerUndoSnap* s) {
    if (s->vert_count > m->vert_cap) {
        SummaModelerVertex* nv = realloc(m->verts, (size_t)s->vert_count * sizeof(SummaModelerVertex));
        if (!nv)
            return false;
        m->verts    = nv;
        m->vert_cap = s->vert_count;
    }
    if (s->corner_count > m->corner_cap) {
        uint32_t* nc = realloc(m->corners, (size_t)s->corner_count * sizeof(uint32_t));
        if (!nc)
            return false;
        m->corners    = nc;
        m->corner_cap = s->corner_count;
    }
    if (s->face_count > m->face_cap) {
        SummaModelerFace* nf = realloc(m->faces, (size_t)s->face_count * sizeof(SummaModelerFace));
        if (!nf)
            return false;
        m->faces    = nf;
        m->face_cap = s->face_count;
    }
    m->vert_count   = s->vert_count;
    m->corner_count = s->corner_count;
    m->face_count   = s->face_count;
    if (s->vert_count && s->verts)
        memcpy(m->verts, s->verts, s->vert_count * sizeof(SummaModelerVertex));
    if (s->corner_count && s->corners)
        memcpy(m->corners, s->corners, s->corner_count * sizeof(uint32_t));
    if (s->face_count && s->faces)
        memcpy(m->faces, s->faces, s->face_count * sizeof(SummaModelerFace));
    summa_modeler_recompute_normals(m);
    return summa_modeler_rebuild_half_edges(m);
}

bool summa_modeler_undo(SummaModelerMesh* m) {
    if (!m || m->undo_cursor == 0u)
        return false;
    if (m->undo_cursor == m->undo_len && m->undo_len < SUMMA_MODELER_MAX_UNDO) {
        size_t         saved_cursor = m->undo_cursor;
        SummaArenaMark mk           = summa_arena_mark(&m->undo_arena);
        size_t         vsz          = (size_t)m->vert_count * sizeof(SummaModelerVertex);
        size_t         csz          = (size_t)m->corner_count * sizeof(uint32_t);
        size_t         fsz          = (size_t)m->face_count * sizeof(SummaModelerFace);
        m->undo_snaps[saved_cursor] = (SummaModelerUndoSnap){
            .mark         = mk,
            .vert_count   = m->vert_count,
            .corner_count = m->corner_count,
            .face_count   = m->face_count,
            .verts        = vsz ? summa_arena_memdup(&m->undo_arena, m->verts, vsz) : nullptr,
            .corners      = csz ? summa_arena_memdup(&m->undo_arena, m->corners, csz) : nullptr,
            .faces        = fsz ? summa_arena_memdup(&m->undo_arena, m->faces, fsz) : nullptr,
        };
        m->undo_len++;
    }
    return summa_mod__restore_snap(m, &m->undo_snaps[--m->undo_cursor]);
}

bool summa_modeler_redo(SummaModelerMesh* m) {
    if (!m || m->undo_cursor + 1u >= m->undo_len)
        return false;
    return summa_mod__restore_snap(m, &m->undo_snaps[++m->undo_cursor]);
}
bool summa_modeler_make_plane(SummaModelerMesh* m, float size, uint32_t subdivs) {
    if (!m)
        return false;
    summa_modeler_push_undo(m);
    summa_modeler_mesh_clear_geom(m);
    uint32_t n    = subdivs + 1u;
    float    half = size * 0.5f;
    for (uint32_t z = 0; z <= n; ++z) {
        float tz = (float)z / (float)n;
        for (uint32_t x = 0; x <= n; ++x) {
            float tx = (float)x / (float)n;
            summa_modeler_add_vertex(m, -half + size * tx, 0.0f, -half + size * tz, tx, tz);
        }
    }
    uint32_t row = n + 1u;
    for (uint32_t z = 0; z < n; ++z) {
        for (uint32_t x = 0; x < n; ++x) {
            uint32_t q[4] = {z * row + x, (z + 1u) * row + x, (z + 1u) * row + x + 1u, z * row + x + 1u};
            summa_modeler_add_face(m, q, 4u, 0u, false);
        }
    }
    summa_modeler_recompute_normals(m);
    return summa_modeler_rebuild_half_edges(m);
}

bool summa_modeler_make_cube(SummaModelerMesh* m, float size, uint32_t subdivs) {
    if (!m)
        return false;
    summa_modeler_push_undo(m);
    summa_modeler_mesh_clear_geom(m);
    float              h       = size * 0.5f;
    static const float P[8][3] = {
        {-1, -1, 1}, {1, -1, 1}, {1, 1, 1}, {-1, 1, 1}, {-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1}};
    static const uint32_t F[6][4] = {
        {0, 1, 2, 3}, {5, 4, 7, 6}, {4, 0, 3, 7}, {1, 5, 6, 2}, {3, 2, 6, 7}, {4, 5, 1, 0}};
    for (int i = 0; i < 8; ++i)
        summa_modeler_add_vertex(
            m, P[i][0] * h, P[i][1] * h, P[i][2] * h, (P[i][0] + 1.0f) * 0.5f, (P[i][1] + 1.0f) * 0.5f);
    for (int f = 0; f < 6; ++f)
        summa_modeler_add_face(m, F[f], 4u, 0u, false);
    summa_modeler_recompute_normals(m);
    summa_modeler_rebuild_half_edges(m);
    for (uint32_t s = 0; s < subdivs && s < 3u; ++s)
        summa_modeler_subdivide_faces(m, false);
    return true;
}

bool summa_modeler_make_sphere(SummaModelerMesh* m, float radius, uint32_t segs, uint32_t rings) {
    if (!m || segs < 4u || rings < 3u)
        return false;
    summa_modeler_push_undo(m);
    summa_modeler_mesh_clear_geom(m);
    for (uint32_t r = 0; r <= rings; ++r) {
        float v   = (float)r / (float)rings;
        float phi = v * SUMMA_MOD_PI;
        for (uint32_t s = 0; s <= segs; ++s) {
            float u     = (float)s / (float)segs;
            float theta = u * 2.0f * SUMMA_MOD_PI;
            float x     = sinf(phi) * cosf(theta) * radius;
            float y     = cosf(phi) * radius;
            float z     = sinf(phi) * sinf(theta) * radius;
            summa_modeler_add_vertex(m, x, y, z, u, v);
        }
    }
    uint32_t row = segs + 1u;
    for (uint32_t r = 0; r < rings; ++r) {
        for (uint32_t s = 0; s < segs; ++s) {
            uint32_t q[4] = {r * row + s, r * row + s + 1u, (r + 1u) * row + s + 1u, (r + 1u) * row + s};
            summa_modeler_add_face(m, q, 4u, 0u, true);
        }
    }
    summa_modeler_recompute_normals(m);
    return summa_modeler_rebuild_half_edges(m);
}

bool summa_modeler_make_icosphere(SummaModelerMesh* m, float radius, uint32_t subdivs) {
    if (!m)
        return false;
    summa_modeler_push_undo(m);
    summa_modeler_mesh_clear_geom(m);
    float                 t           = (1.0f + sqrtf(5.0f)) * 0.5f;
    SummaModelerVec3      V[12]       = {{-1, t, 0},
                                         {1, t, 0},
                                         {-1, -t, 0},
                                         {1, -t, 0},
                                         {0, -1, t},
                                         {0, 1, t},
                                         {0, -1, -t},
                                         {0, 1, -t},
                                         {t, 0, -1},
                                         {t, 0, 1},
                                         {-t, 0, -1},
                                         {-t, 0, 1}};
    static const uint32_t TRIS[20][3] = {{0, 11, 5}, {0, 5, 1},  {0, 1, 7},   {0, 7, 10}, {0, 10, 11},
                                         {1, 5, 9},  {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8},
                                         {3, 9, 4},  {3, 4, 2},  {3, 2, 6},   {3, 6, 8},  {3, 8, 9},
                                         {4, 9, 5},  {2, 4, 11}, {6, 2, 10},  {8, 6, 7},  {9, 8, 1}};
    for (int i = 0; i < 12; ++i) {
        SummaModelerVec3 n = summa_mod__v3_norm(V[i]);
        summa_modeler_add_vertex(m,
                                 n.x * radius,
                                 n.y * radius,
                                 n.z * radius,
                                 0.5f + atan2f(n.z, n.x) / (2.0f * SUMMA_MOD_PI),
                                 0.5f - asinf(n.y) / SUMMA_MOD_PI);
    }
    for (int i = 0; i < 20; ++i)
        summa_modeler_add_face(m, TRIS[i], 3u, 0u, true);
    for (uint32_t s = 0; s < subdivs && s < 2u; ++s) {
        summa_modeler_subdivide_faces(m, false);
        for (uint32_t v = 0; v < m->vert_count; ++v) {
            SummaModelerVec3 n = summa_mod__v3_norm(m->verts[v].pos);
            m->verts[v].pos    = summa_mod__v3_scale(n, radius);
        }
    }
    summa_modeler_recompute_normals(m);
    return summa_modeler_rebuild_half_edges(m);
}

bool summa_modeler_make_cylinder(SummaModelerMesh* m, float radius, float height, uint32_t segs) {
    if (!m || segs < 3u)
        return false;
    summa_modeler_push_undo(m);
    summa_modeler_mesh_clear_geom(m);
    float hy = height * 0.5f;
    for (uint32_t i = 0; i < segs; ++i) {
        float a = ((float)i / (float)segs) * 2.0f * SUMMA_MOD_PI;
        float x = cosf(a) * radius, z = sinf(a) * radius;
        summa_modeler_add_vertex(m, x, -hy, z, (float)i / (float)segs, 0.0f);
        summa_modeler_add_vertex(m, x, hy, z, (float)i / (float)segs, 1.0f);
    }
    uint32_t bot_c = summa_modeler_add_vertex(m, 0.0f, -hy, 0.0f, 0.5f, 0.5f);
    uint32_t top_c = summa_modeler_add_vertex(m, 0.0f, hy, 0.0f, 0.5f, 0.5f);
    for (uint32_t i = 0; i < segs; ++i) {
        uint32_t n    = (i + 1u) % segs;
        uint32_t q[4] = {i * 2u, n * 2u, n * 2u + 1u, i * 2u + 1u};
        summa_modeler_add_face(m, q, 4u, 0u, true);
        uint32_t tb[3] = {bot_c, n * 2u, i * 2u};
        uint32_t tt[3] = {top_c, i * 2u + 1u, n * 2u + 1u};
        summa_modeler_add_face(m, tb, 3u, 0u, false);
        summa_modeler_add_face(m, tt, 3u, 0u, false);
    }
    summa_modeler_recompute_normals(m);
    return summa_modeler_rebuild_half_edges(m);
}

bool summa_modeler_make_cone(SummaModelerMesh* m, float radius, float height, uint32_t segs) {
    if (!m || segs < 3u)
        return false;
    summa_modeler_push_undo(m);
    summa_modeler_mesh_clear_geom(m);
    float hy = height * 0.5f;
    for (uint32_t i = 0; i < segs; ++i) {
        float a = ((float)i / (float)segs) * 2.0f * SUMMA_MOD_PI;
        summa_modeler_add_vertex(m, cosf(a) * radius, -hy, sinf(a) * radius, (float)i / (float)segs, 0.0f);
    }
    uint32_t apex  = summa_modeler_add_vertex(m, 0.0f, hy, 0.0f, 0.5f, 1.0f);
    uint32_t bot_c = summa_modeler_add_vertex(m, 0.0f, -hy, 0.0f, 0.5f, 0.5f);
    for (uint32_t i = 0; i < segs; ++i) {
        uint32_t n     = (i + 1u) % segs;
        uint32_t ts[3] = {i, n, apex};
        uint32_t tb[3] = {bot_c, n, i};
        summa_modeler_add_face(m, ts, 3u, 0u, true);
        summa_modeler_add_face(m, tb, 3u, 0u, false);
    }
    summa_modeler_recompute_normals(m);
    return summa_modeler_rebuild_half_edges(m);
}

bool summa_modeler_make_torus(
    SummaModelerMesh* m, float major_r, float minor_r, uint32_t maj_segs, uint32_t min_segs) {
    if (!m || maj_segs < 4u || min_segs < 3u)
        return false;
    summa_modeler_push_undo(m);
    summa_modeler_mesh_clear_geom(m);
    for (uint32_t i = 0; i <= maj_segs; ++i) {
        float u = (float)i / (float)maj_segs;
        float a = u * 2.0f * SUMMA_MOD_PI;
        for (uint32_t j = 0; j <= min_segs; ++j) {
            float v = (float)j / (float)min_segs;
            float b = v * 2.0f * SUMMA_MOD_PI;
            float r = major_r + minor_r * cosf(b);
            summa_modeler_add_vertex(m, r * cosf(a), minor_r * sinf(b), r * sinf(a), u, v);
        }
    }
    uint32_t row = min_segs + 1u;
    for (uint32_t i = 0; i < maj_segs; ++i) {
        for (uint32_t j = 0; j < min_segs; ++j) {
            uint32_t q[4] = {i * row + j, (i + 1u) * row + j, (i + 1u) * row + j + 1u, i * row + j + 1u};
            summa_modeler_add_face(m, q, 4u, 0u, true);
        }
    }
    summa_modeler_recompute_normals(m);
    return summa_modeler_rebuild_half_edges(m);
}

void summa_modeler_select_all(SummaModelerMesh* m, bool selected) {
    if (!m)
        return;
    for (uint32_t i = 0; i < m->vert_count; ++i)
        m->verts[i].selected = selected;
    for (uint32_t i = 0; i < m->face_count; ++i)
        m->faces[i].selected = selected;
    for (uint32_t i = 0; i < m->half_edge_count; ++i)
        m->half_edges[i].selected = selected;
}

void summa_modeler_select_box(
    SummaModelerMesh* m, float min_x, float min_y, float min_z, float max_x, float max_y, float max_z) {
    if (!m)
        return;
    summa_modeler_select_all(m, false);
    for (uint32_t i = 0; i < m->vert_count; ++i) {
        SummaModelerVec3 p = m->verts[i].pos;
        if (p.x >= min_x && p.x <= max_x && p.y >= min_y && p.y <= max_y && p.z >= min_z && p.z <= max_z)
            m->verts[i].selected = true;
    }
    for (uint32_t f = 0; f < m->face_count; ++f) {
        bool all = true;
        for (uint32_t k = 0; k < m->faces[f].vert_count; ++k) {
            if (!m->verts[m->corners[m->faces[f].vert_offset + k]].selected) {
                all = false;
                break;
            }
        }
        m->faces[f].selected = all;
    }
}

void summa_modeler_select_face(SummaModelerMesh* m, uint32_t face_idx, bool clear_first) {
    if (!m || face_idx >= m->face_count)
        return;
    if (clear_first)
        summa_modeler_select_all(m, false);
    m->faces[face_idx].selected = true;
    for (uint32_t k = 0; k < m->faces[face_idx].vert_count; ++k)
        m->verts[m->corners[m->faces[face_idx].vert_offset + k]].selected = true;
}

bool summa_modeler_select_edge_loop(SummaModelerMesh* m, uint32_t half_edge_idx) {
    if (!m || half_edge_idx >= m->half_edge_count)
        return false;
    int32_t cur = (int32_t)half_edge_idx;
    for (uint32_t steps = 0; steps < m->half_edge_count && cur >= 0; ++steps) {
        if (m->half_edges[cur].selected)
            break;
        m->half_edges[cur].selected                       = true;
        m->verts[m->half_edges[cur].origin_vert].selected = true;
        m->verts[m->half_edges[cur].target_vert].selected = true;
        if (m->half_edges[cur].twin >= 0)
            m->half_edges[m->half_edges[cur].twin].selected = true;
        int32_t nxt = m->half_edges[cur].next;
        if (nxt < 0 || m->half_edges[nxt].twin < 0)
            break;
        int32_t tw = m->half_edges[nxt].twin;
        cur        = m->half_edges[tw].next;
    }
    return true;
}

bool summa_modeler_select_edge_ring(SummaModelerMesh* m, uint32_t half_edge_idx) {
    if (!m || half_edge_idx >= m->half_edge_count)
        return false;
    int32_t cur = (int32_t)half_edge_idx;
    for (uint32_t steps = 0; steps < m->half_edge_count && cur >= 0; ++steps) {
        if (m->half_edges[cur].selected)
            break;
        m->half_edges[cur].selected = true;
        int32_t opp                 = m->half_edges[cur].next;
        if (opp < 0)
            break;
        opp = m->half_edges[opp].next;
        if (opp < 0)
            break;
        m->half_edges[opp].selected = true;
        cur                         = m->half_edges[opp].twin;
    }
    return true;
}

void summa_modeler_translate_selected(SummaModelerMesh* m, float dx, float dy, float dz, uint32_t axis_mask) {
    if (!m)
        return;
    summa_modeler_push_undo(m);
    if (axis_mask != 0u) {
        if (!(axis_mask & SUMMA_MODELER_AXIS_X))
            dx = 0.0f;
        if (!(axis_mask & SUMMA_MODELER_AXIS_Y))
            dy = 0.0f;
        if (!(axis_mask & SUMMA_MODELER_AXIS_Z))
            dz = 0.0f;
    }
    for (uint32_t v = 0; v < m->vert_count; ++v) {
        if (m->verts[v].selected) {
            m->verts[v].pos.x += dx;
            m->verts[v].pos.y += dy;
            m->verts[v].pos.z += dz;
        }
    }
    summa_modeler_recompute_normals(m);
}

void summa_modeler_rotate_selected(SummaModelerMesh* m, float rx, float ry, float rz, uint32_t axis_mask) {
    if (!m)
        return;
    summa_modeler_push_undo(m);
    if (axis_mask != 0u) {
        if (!(axis_mask & SUMMA_MODELER_AXIS_X))
            rx = 0.0f;
        if (!(axis_mask & SUMMA_MODELER_AXIS_Y))
            ry = 0.0f;
        if (!(axis_mask & SUMMA_MODELER_AXIS_Z))
            rz = 0.0f;
    }
    SummaModelerVec3 ctr = {0};
    uint32_t         cnt = 0u;
    for (uint32_t v = 0; v < m->vert_count; ++v) {
        if (m->verts[v].selected) {
            ctr = summa_mod__v3_add(ctr, m->verts[v].pos);
            cnt++;
        }
    }
    if (cnt == 0u)
        return;
    ctr      = summa_mod__v3_scale(ctr, 1.0f / (float)cnt);
    float cx = cosf(rx), sx = sinf(rx), cy = cosf(ry), sy = sinf(ry), cz = cosf(rz), sz = sinf(rz);
    for (uint32_t v = 0; v < m->vert_count; ++v) {
        if (!m->verts[v].selected)
            continue;
        SummaModelerVec3 p  = summa_mod__v3_sub(m->verts[v].pos, ctr);
        float            y1 = p.y * cx - p.z * sx, z1 = p.y * sx + p.z * cx;
        float            x2 = p.x * cy + z1 * sy, z2 = -p.x * sy + z1 * cy;
        float            x3 = x2 * cz - y1 * sz, y3 = x2 * sz + y1 * cz;
        m->verts[v].pos = summa_mod__v3_add(ctr, (SummaModelerVec3){x3, y3, z2});
    }
    summa_modeler_recompute_normals(m);
}

void summa_modeler_scale_selected(SummaModelerMesh* m, float sx, float sy, float sz, uint32_t axis_mask) {
    if (!m)
        return;
    summa_modeler_push_undo(m);
    if (axis_mask != 0u) {
        if (!(axis_mask & SUMMA_MODELER_AXIS_X))
            sx = 1.0f;
        if (!(axis_mask & SUMMA_MODELER_AXIS_Y))
            sy = 1.0f;
        if (!(axis_mask & SUMMA_MODELER_AXIS_Z))
            sz = 1.0f;
    }
    SummaModelerVec3 ctr = {0};
    uint32_t         cnt = 0u;
    for (uint32_t v = 0; v < m->vert_count; ++v) {
        if (m->verts[v].selected) {
            ctr = summa_mod__v3_add(ctr, m->verts[v].pos);
            cnt++;
        }
    }
    if (cnt == 0u)
        return;
    ctr = summa_mod__v3_scale(ctr, 1.0f / (float)cnt);
    for (uint32_t v = 0; v < m->vert_count; ++v) {
        if (!m->verts[v].selected)
            continue;
        SummaModelerVec3 p = summa_mod__v3_sub(m->verts[v].pos, ctr);
        m->verts[v].pos    = (SummaModelerVec3){ctr.x + p.x * sx, ctr.y + p.y * sy, ctr.z + p.z * sz};
    }
    summa_modeler_recompute_normals(m);
}

bool summa_modeler_extrude_selected_faces(SummaModelerMesh* m, float dist) {
    if (!m || m->face_count == 0u)
        return false;
    summa_modeler_push_undo(m);
    uint32_t orig_fc = m->face_count;
    bool     any     = false;
    for (uint32_t f = 0; f < orig_fc; ++f) {
        if (!m->faces[f].selected || m->faces[f].vert_count < 3u)
            continue;
        any                  = true;
        uint32_t         vc  = m->faces[f].vert_count;
        uint32_t         off = m->faces[f].vert_offset;
        SummaModelerVec3 n   = m->faces[f].normal;
        uint32_t         old_v[16], new_v[16];
        if (vc > 16u)
            vc = 16u;
        for (uint32_t k = 0; k < vc; ++k) {
            old_v[k]              = m->corners[off + k];
            SummaModelerVertex ov = m->verts[old_v[k]];
            new_v[k]              = summa_modeler_add_vertex(
                m, ov.pos.x + n.x * dist, ov.pos.y + n.y * dist, ov.pos.z + n.z * dist, ov.uv.u, ov.uv.v);
            m->verts[new_v[k]].selected = true;
            m->verts[old_v[k]].selected = false;
        }
        /* Replace cap face corners with extruded vertices */
        for (uint32_t k = 0; k < vc; ++k)
            m->corners[off + k] = new_v[k];
        /* Add side quads */
        for (uint32_t k = 0; k < vc; ++k) {
            uint32_t kn   = (k + 1u) % vc;
            uint32_t q[4] = {old_v[k], old_v[kn], new_v[kn], new_v[k]};
            summa_modeler_add_face(m, q, 4u, m->faces[f].material_idx, m->faces[f].smooth);
        }
    }
    summa_modeler_recompute_normals(m);
    summa_modeler_rebuild_half_edges(m);
    return any;
}

bool summa_modeler_inset_selected_faces(SummaModelerMesh* m, float amount) {
    if (!m || amount <= 0.0f || amount >= 0.95f)
        return false;
    summa_modeler_push_undo(m);
    uint32_t orig_fc = m->face_count;
    bool     any     = false;
    for (uint32_t f = 0; f < orig_fc; ++f) {
        if (!m->faces[f].selected || m->faces[f].vert_count < 3u)
            continue;
        any          = true;
        uint32_t vc  = m->faces[f].vert_count;
        uint32_t off = m->faces[f].vert_offset;
        if (vc > 16u)
            vc = 16u;
        SummaModelerVec3 ctr = {0};
        for (uint32_t k = 0; k < vc; ++k)
            ctr = summa_mod__v3_add(ctr, m->verts[m->corners[off + k]].pos);
        ctr = summa_mod__v3_scale(ctr, 1.0f / (float)vc);
        uint32_t old_v[16], new_v[16];
        for (uint32_t k = 0; k < vc; ++k) {
            old_v[k]              = m->corners[off + k];
            SummaModelerVertex ov = m->verts[old_v[k]];
            SummaModelerVec3   p =
                summa_mod__v3_add(ov.pos, summa_mod__v3_scale(summa_mod__v3_sub(ctr, ov.pos), amount));
            new_v[k]                    = summa_modeler_add_vertex(m, p.x, p.y, p.z, ov.uv.u, ov.uv.v);
            m->verts[new_v[k]].selected = true;
        }
        for (uint32_t k = 0; k < vc; ++k)
            m->corners[off + k] = new_v[k];
        for (uint32_t k = 0; k < vc; ++k) {
            uint32_t kn   = (k + 1u) % vc;
            uint32_t q[4] = {old_v[k], old_v[kn], new_v[kn], new_v[k]};
            summa_modeler_add_face(m, q, 4u, m->faces[f].material_idx, m->faces[f].smooth);
        }
    }
    summa_modeler_recompute_normals(m);
    return summa_modeler_rebuild_half_edges(m) && any;
}

bool summa_modeler_bevel_selected(SummaModelerMesh* m, float width) {
    if (!m || width <= 0.0f)
        return false;
    /* Inset then slight normal push produces a clean chamfered bevel on selected faces */
    if (!summa_modeler_inset_selected_faces(m, width < 0.45f ? width : 0.45f))
        return false;
    return summa_modeler_extrude_selected_faces(m, width * 0.4f);
}

bool summa_modeler_subdivide_faces(SummaModelerMesh* m, bool selected_only) {
    if (!m || m->face_count == 0u)
        return false;
    summa_modeler_push_undo(m);
    SummaModelerMesh tmp = {0};
    if (!summa_modeler_mesh_init(&tmp))
        return false;
    summa_modeler_mesh_copy_geom(&tmp, m);
    summa_modeler_mesh_clear_geom(m);

    for (uint32_t v = 0; v < tmp.vert_count; ++v) {
        uint32_t nv = summa_modeler_add_vertex(
            m, tmp.verts[v].pos.x, tmp.verts[v].pos.y, tmp.verts[v].pos.z, tmp.verts[v].uv.u, tmp.verts[v].uv.v);
        m->verts[nv].selected = tmp.verts[v].selected;
    }

    for (uint32_t f = 0; f < tmp.face_count; ++f) {
        const SummaModelerFace* fa = &tmp.faces[f];
        if ((selected_only && !fa->selected) || fa->vert_count < 3u || fa->vert_count > 16u) {
            summa_modeler_add_face(m, &tmp.corners[fa->vert_offset], fa->vert_count, fa->material_idx, fa->smooth);
            continue;
        }
        uint32_t         vc = fa->vert_count;
        SummaModelerVec3 fc = {0};
        SummaModelerVec2 fu = {0};
        uint32_t         corner_v[16], edge_v[16];
        for (uint32_t k = 0; k < vc; ++k) {
            corner_v[k] = tmp.corners[fa->vert_offset + k];
            fc          = summa_mod__v3_add(fc, tmp.verts[corner_v[k]].pos);
            fu.u += tmp.verts[corner_v[k]].uv.u;
            fu.v += tmp.verts[corner_v[k]].uv.v;
        }
        fc = summa_mod__v3_scale(fc, 1.0f / (float)vc);
        fu.u /= (float)vc;
        fu.v /= (float)vc;
        uint32_t center_v = vc == 3u ? UINT32_MAX : summa_modeler_add_vertex(m, fc.x, fc.y, fc.z, fu.u, fu.v);
        for (uint32_t k = 0; k < vc; ++k) {
            uint32_t         va = corner_v[k], vb = corner_v[(k + 1u) % vc];
            SummaModelerVec3 mp = summa_mod__v3_scale(summa_mod__v3_add(tmp.verts[va].pos, tmp.verts[vb].pos), 0.5f);
            float            mu = 0.5f * (tmp.verts[va].uv.u + tmp.verts[vb].uv.u);
            float            mv = 0.5f * (tmp.verts[va].uv.v + tmp.verts[vb].uv.v);
            edge_v[k]           = summa_modeler_add_vertex(m, mp.x, mp.y, mp.z, mu, mv);
        }
        if (vc == 3u) {
            uint32_t t0[3] = {corner_v[0], edge_v[0], edge_v[2]};
            uint32_t t1[3] = {edge_v[0], corner_v[1], edge_v[1]};
            uint32_t t2[3] = {edge_v[2], edge_v[1], corner_v[2]};
            uint32_t t3[3] = {edge_v[0], edge_v[1], edge_v[2]};
            summa_modeler_add_face(m, t0, 3u, fa->material_idx, fa->smooth);
            summa_modeler_add_face(m, t1, 3u, fa->material_idx, fa->smooth);
            summa_modeler_add_face(m, t2, 3u, fa->material_idx, fa->smooth);
            summa_modeler_add_face(m, t3, 3u, fa->material_idx, fa->smooth);
        } else {
            for (uint32_t k = 0; k < vc; ++k) {
                uint32_t kp   = (k + vc - 1u) % vc;
                uint32_t q[4] = {corner_v[k], edge_v[k], center_v, edge_v[kp]};
                summa_modeler_add_face(m, q, 4u, fa->material_idx, fa->smooth);
            }
        }
    }
    summa_modeler_mesh_free(&tmp);
    summa_modeler_recompute_normals(m);
    return summa_modeler_rebuild_half_edges(m);
}

bool summa_modeler_loop_cut(SummaModelerMesh* m, int axis, float plane_pos) {
    if (!m || m->face_count == 0u || axis < 0 || axis > 2)
        return false;
    summa_modeler_push_undo(m);
    SummaModelerMesh tmp = {0};
    if (!summa_modeler_mesh_init(&tmp))
        return false;
    summa_modeler_mesh_copy_geom(&tmp, m);
    summa_modeler_mesh_clear_geom(m);

    for (uint32_t v = 0; v < tmp.vert_count; ++v)
        summa_modeler_add_vertex(
            m, tmp.verts[v].pos.x, tmp.verts[v].pos.y, tmp.verts[v].pos.z, tmp.verts[v].uv.u, tmp.verts[v].uv.v);

    for (uint32_t f = 0; f < tmp.face_count; ++f) {
        const SummaModelerFace* fa = &tmp.faces[f];
        if (fa->vert_count != 4u) {
            summa_modeler_add_face(m, &tmp.corners[fa->vert_offset], fa->vert_count, fa->material_idx, fa->smooth);
            continue;
        }
        uint32_t c[4];
        int      neg = 0, pos_c = 0;
        for (int k = 0; k < 4; ++k) {
            c[k]    = tmp.corners[fa->vert_offset + (uint32_t)k];
            float p = axis == 0 ? tmp.verts[c[k]].pos.x : (axis == 1 ? tmp.verts[c[k]].pos.y : tmp.verts[c[k]].pos.z);
            if (p < plane_pos - 1e-4f)
                neg++;
            else if (p > plane_pos + 1e-4f)
                pos_c++;
        }
        if (neg > 0 && pos_c > 0) {
            uint32_t m0    = summa_modeler_add_vertex(m,
                                                      0.5f * (tmp.verts[c[0]].pos.x + tmp.verts[c[1]].pos.x),
                                                      0.5f * (tmp.verts[c[0]].pos.y + tmp.verts[c[1]].pos.y),
                                                      0.5f * (tmp.verts[c[0]].pos.z + tmp.verts[c[1]].pos.z),
                                                      tmp.verts[c[0]].uv.u,
                                                      tmp.verts[c[0]].uv.v);
            uint32_t m1    = summa_modeler_add_vertex(m,
                                                      0.5f * (tmp.verts[c[2]].pos.x + tmp.verts[c[3]].pos.x),
                                                      0.5f * (tmp.verts[c[2]].pos.y + tmp.verts[c[3]].pos.y),
                                                      0.5f * (tmp.verts[c[2]].pos.z + tmp.verts[c[3]].pos.z),
                                                      tmp.verts[c[2]].uv.u,
                                                      tmp.verts[c[2]].uv.v);
            uint32_t qa[4] = {c[0], m0, m1, c[3]};
            uint32_t qb[4] = {m0, c[1], c[2], m1};
            summa_modeler_add_face(m, qa, 4u, fa->material_idx, fa->smooth);
            summa_modeler_add_face(m, qb, 4u, fa->material_idx, fa->smooth);
        } else {
            summa_modeler_add_face(m, c, 4u, fa->material_idx, fa->smooth);
        }
    }
    summa_modeler_mesh_free(&tmp);
    summa_modeler_recompute_normals(m);
    return summa_modeler_rebuild_half_edges(m);
}

bool summa_modeler_merge_selected_verts(SummaModelerMesh* m) {
    if (!m)
        return false;
    SummaModelerVec3 ctr   = {0};
    int32_t          first = -1;
    uint32_t         cnt   = 0u;
    for (uint32_t v = 0; v < m->vert_count; ++v) {
        if (m->verts[v].selected) {
            if (first < 0)
                first = (int32_t)v;
            ctr = summa_mod__v3_add(ctr, m->verts[v].pos);
            cnt++;
        }
    }
    if (cnt < 2u || first < 0)
        return false;
    summa_modeler_push_undo(m);
    ctr                 = summa_mod__v3_scale(ctr, 1.0f / (float)cnt);
    m->verts[first].pos = ctr;
    for (uint32_t i = 0; i < m->corner_count; ++i) {
        if (m->verts[m->corners[i]].selected)
            m->corners[i] = (uint32_t)first;
    }
    summa_modeler_recompute_normals(m);
    return summa_modeler_rebuild_half_edges(m);
}

bool summa_modeler_bridge_faces(SummaModelerMesh* m, uint32_t face_a, uint32_t face_b) {
    if (!m || face_a >= m->face_count || face_b >= m->face_count || face_a == face_b)
        return false;
    uint32_t va = m->faces[face_a].vert_count;
    uint32_t vb = m->faces[face_b].vert_count;
    uint32_t n  = va < vb ? va : vb;
    if (n < 3u)
        return false;
    summa_modeler_push_undo(m);
    uint32_t oa = m->faces[face_a].vert_offset;
    uint32_t ob = m->faces[face_b].vert_offset;
    for (uint32_t k = 0; k < n; ++k) {
        uint32_t kn   = (k + 1u) % n;
        uint32_t q[4] = {m->corners[oa + k], m->corners[oa + kn], m->corners[ob + kn], m->corners[ob + k]};
        summa_modeler_add_face(m, q, 4u, m->faces[face_a].material_idx, m->faces[face_a].smooth);
    }
    summa_modeler_recompute_normals(m);
    return summa_modeler_rebuild_half_edges(m);
}

bool summa_modeler_mirror_geometry(SummaModelerMesh* m, int axis) {
    if (!m || axis < 0 || axis > 2)
        return false;
    summa_modeler_push_undo(m);
    uint32_t base_v = m->vert_count;
    uint32_t base_f = m->face_count;
    for (uint32_t v = 0; v < base_v; ++v) {
        SummaModelerVec3 p = m->verts[v].pos;
        if (axis == 0)
            p.x = -p.x;
        else if (axis == 1)
            p.y = -p.y;
        else
            p.z = -p.z;
        summa_modeler_add_vertex(m, p.x, p.y, p.z, m->verts[v].uv.u, m->verts[v].uv.v);
    }
    for (uint32_t f = 0; f < base_f; ++f) {
        const SummaModelerFace* fa = &m->faces[f];
        uint32_t                rev[16];
        uint32_t                vc = fa->vert_count > 16u ? 16u : fa->vert_count;
        for (uint32_t k = 0; k < vc; ++k)
            rev[k] = base_v + m->corners[fa->vert_offset + (vc - 1u - k)];
        summa_modeler_add_face(m, rev, vc, fa->material_idx, fa->smooth);
    }
    summa_modeler_recompute_normals(m);
    return summa_modeler_rebuild_half_edges(m);
}

void summa_modeler_set_smooth_shading(SummaModelerMesh* m, bool smooth, bool selected_only) {
    if (!m)
        return;
    for (uint32_t f = 0; f < m->face_count; ++f) {
        if (!selected_only || m->faces[f].selected)
            m->faces[f].smooth = smooth;
    }
}

bool summa_modeler_mark_seam(SummaModelerMesh* m, uint32_t half_edge_idx, bool seam) {
    if (!m || half_edge_idx >= m->half_edge_count)
        return false;
    m->half_edges[half_edge_idx].seam = seam;
    if (m->half_edges[half_edge_idx].twin >= 0)
        m->half_edges[m->half_edges[half_edge_idx].twin].seam = seam;
    return true;
}

void summa_modeler_unwrap_uv(SummaModelerMesh* m, SummaModelerUvMode mode) {
    if (!m || m->vert_count == 0u)
        return;
    SummaModelerVec3 mn = m->verts[0].pos, mx = m->verts[0].pos;
    for (uint32_t v = 1u; v < m->vert_count; ++v) {
        SummaModelerVec3 p = m->verts[v].pos;
        if (p.x < mn.x)
            mn.x = p.x;
        if (p.x > mx.x)
            mx.x = p.x;
        if (p.y < mn.y)
            mn.y = p.y;
        if (p.y > mx.y)
            mx.y = p.y;
        if (p.z < mn.z)
            mn.z = p.z;
        if (p.z > mx.z)
            mx.z = p.z;
    }
    float sx = (mx.x - mn.x) > 1e-4f ? (mx.x - mn.x) : 1.0f;
    float sy = (mx.y - mn.y) > 1e-4f ? (mx.y - mn.y) : 1.0f;
    float sz = (mx.z - mn.z) > 1e-4f ? (mx.z - mn.z) : 1.0f;
    for (uint32_t v = 0; v < m->vert_count; ++v) {
        SummaModelerVec3 p = m->verts[v].pos;
        SummaModelerVec3 n = m->verts[v].normal;
        if (mode == SUMMA_MODELER_UV_PLANAR) {
            m->verts[v].uv.u = (p.x - mn.x) / sx;
            m->verts[v].uv.v = (p.z - mn.z) / sz;
        } else {
            float ax = fabsf(n.x), ay = fabsf(n.y), az = fabsf(n.z);
            if (ax >= ay && ax >= az) {
                m->verts[v].uv.u = (p.z - mn.z) / sz;
                m->verts[v].uv.v = (p.y - mn.y) / sy;
            } else if (ay >= ax && ay >= az) {
                m->verts[v].uv.u = (p.x - mn.x) / sx;
                m->verts[v].uv.v = (p.z - mn.z) / sz;
            } else {
                m->verts[v].uv.u = (p.x - mn.x) / sx;
                m->verts[v].uv.v = (p.y - mn.y) / sy;
            }
        }
    }
}

int32_t summa_modeler_add_modifier(SummaModelerMesh* m, SummaModelerModKind kind, int axis, int levels, float param) {
    if (!m)
        return -1;
    if (m->modifier_count == m->modifier_cap) {
        size_t                nc = m->modifier_cap ? m->modifier_cap * 2u : 4u;
        SummaModelerModifier* nm = realloc(m->modifiers, nc * sizeof(SummaModelerModifier));
        if (!nm)
            return -1;
        m->modifiers    = nm;
        m->modifier_cap = nc;
    }
    int32_t idx       = (int32_t)m->modifier_count++;
    m->modifiers[idx] = (SummaModelerModifier){
        .kind = kind, .enabled = true, .axis = axis, .levels = levels < 1 ? 1 : levels, .param = param};
    return idx;
}

bool summa_modeler_eval_modifiers(const SummaModelerMesh* src, SummaModelerMesh* out_eval) {
    if (!src || !out_eval)
        return false;
    if (!summa_modeler_mesh_init(out_eval))
        return false;
    if (!summa_modeler_mesh_copy_geom(out_eval, src)) {
        summa_modeler_mesh_free(out_eval);
        return false;
    }
    for (size_t i = 0; i < src->modifier_count; ++i) {
        const SummaModelerModifier* md = &src->modifiers[i];
        if (!md->enabled)
            continue;
        if (md->kind == SUMMA_MODELER_MOD_MIRROR)
            summa_modeler_mirror_geometry(out_eval, md->axis);
        else if (md->kind == SUMMA_MODELER_MOD_SUBDIVIDE) {
            for (int l = 0; l < md->levels && l < 2; ++l)
                summa_modeler_subdivide_faces(out_eval, false);
        } else if (md->kind == SUMMA_MODELER_MOD_BEVEL) {
            summa_modeler_select_all(out_eval, true);
            summa_modeler_bevel_selected(out_eval, md->param > 0.01f ? md->param : 0.1f);
        } else if (md->kind == SUMMA_MODELER_MOD_SOLIDIFY) {
            summa_modeler_select_all(out_eval, true);
            summa_modeler_extrude_selected_faces(out_eval, md->param);
        }
    }
    return true;
}

int32_t summa_modeler_add_bone(
    SummaModelerMesh* m, const char* name, int32_t parent, SummaModelerVec3 head, SummaModelerVec3 tail) {
    if (!m)
        return -1;
    if (m->bone_count == m->bone_cap) {
        size_t            nc = m->bone_cap ? m->bone_cap * 2u : 4u;
        SummaModelerBone* nb = realloc(m->bones, nc * sizeof(SummaModelerBone));
        if (!nb)
            return -1;
        m->bones    = nb;
        m->bone_cap = nc;
    }
    int32_t           idx = (int32_t)m->bone_count++;
    SummaModelerBone* b   = &m->bones[idx];
    memset(b, 0, sizeof(*b));
    snprintf(b->name, sizeof(b->name), "%.31s", (name && *name) ? name : "Bone");
    b->parent = parent;
    b->head   = head;
    b->tail   = tail;
    return idx;
}

bool summa_modeler_add_keyframe(SummaModelerMesh* m, float time, uint32_t bone_idx, SummaModelerVec3 rot_euler) {
    if (!m || bone_idx >= m->bone_count)
        return false;
    if (m->keyframe_count == m->keyframe_cap) {
        size_t                nc = m->keyframe_cap ? m->keyframe_cap * 2u : 8u;
        SummaModelerKeyframe* nk = realloc(m->keyframes, nc * sizeof(SummaModelerKeyframe));
        if (!nk)
            return false;
        m->keyframes    = nk;
        m->keyframe_cap = nc;
    }
    m->keyframes[m->keyframe_count++] =
        (SummaModelerKeyframe){.time = time, .bone_idx = bone_idx, .rot_euler = rot_euler};
    return true;
}

bool summa_modeler_eval_pose(const SummaModelerMesh* src, float time, SummaModelerMesh* out_posed) {
    if (!src || !out_posed)
        return false;
    if (!summa_modeler_mesh_init(out_posed))
        return false;
    if (!summa_modeler_mesh_copy_geom(out_posed, src)) {
        summa_modeler_mesh_free(out_posed);
        return false;
    }
    if (src->bone_count == 0u)
        return true;
    for (uint32_t b = 0; b < (uint32_t)src->bone_count; ++b) {
        SummaModelerVec3            rot = src->bones[b].rot_euler;
        const SummaModelerKeyframe *k0 = nullptr, *k1 = nullptr;
        for (size_t k = 0; k < src->keyframe_count; ++k) {
            if (src->keyframes[k].bone_idx != b)
                continue;
            if (src->keyframes[k].time <= time && (!k0 || src->keyframes[k].time > k0->time))
                k0 = &src->keyframes[k];
            if (src->keyframes[k].time >= time && (!k1 || src->keyframes[k].time < k1->time))
                k1 = &src->keyframes[k];
        }
        if (k0 && k1 && k1 != k0) {
            float t = (time - k0->time) / (k1->time - k0->time);
            rot.x   = k0->rot_euler.x + (k1->rot_euler.x - k0->rot_euler.x) * t;
            rot.y   = k0->rot_euler.y + (k1->rot_euler.y - k0->rot_euler.y) * t;
            rot.z   = k0->rot_euler.z + (k1->rot_euler.z - k0->rot_euler.z) * t;
        } else if (k0) {
            rot = k0->rot_euler;
        }
        float            cy = cosf(rot.y), sy = sinf(rot.y);
        float            cz = cosf(rot.z), sz = sinf(rot.z);
        SummaModelerVec3 pivot = src->bones[b].head;
        for (uint32_t v = 0; v < out_posed->vert_count; ++v) {
            float w = out_posed->verts[v].bone_idx[0] == b ? out_posed->verts[v].bone_weight[0] : 0.0f;
            if (w <= 0.0f && src->verts[v].bone_weight[0] == 0.0f && b == 0u)
                w = 0.0f;
            if (w > 0.001f) {
                SummaModelerVec3 p  = summa_mod__v3_sub(out_posed->verts[v].pos, pivot);
                float            x1 = p.x * cy + p.z * sy, z1 = -p.x * sy + p.z * cy;
                float            x2 = x1 * cz - p.y * sz, y2 = x1 * sz + p.y * cz;
                SummaModelerVec3 rp     = summa_mod__v3_add(pivot, (SummaModelerVec3){x2, y2, z1});
                out_posed->verts[v].pos = summa_mod__v3_add(
                    out_posed->verts[v].pos, summa_mod__v3_scale(summa_mod__v3_sub(rp, out_posed->verts[v].pos), w));
            }
        }
    }
    summa_modeler_recompute_normals(out_posed);
    return true;
}
static double summa_mod__dron_num(const SummaDron* v, double fb) {
    if (!v)
        return fb;
    if (v->type == SummaDronFloat)
        return v->as.floating;
    if (v->type == SummaDronInt)
        return (double)v->as.integer;
    return fb;
}

bool summa_modeler_to_dron_text(const SummaModelerMesh* m, bool pretty, char** out_text, size_t* out_len) {
    if (!m || !out_text)
        return false;
    SummaDron root = summa_dron_make_map();
    summa_dron_map_set(&root, summa_dron_make_keyword("version"), summa_dron_make_int(1));

    SummaDron verts = summa_dron_make_list();
    for (uint32_t v = 0; v < m->vert_count; ++v) {
        const SummaModelerVertex* vx = &m->verts[v];
        SummaDron                 vl = summa_dron_make_list();
        summa_dron_list_push(&vl, summa_dron_make_float(vx->pos.x));
        summa_dron_list_push(&vl, summa_dron_make_float(vx->pos.y));
        summa_dron_list_push(&vl, summa_dron_make_float(vx->pos.z));
        summa_dron_list_push(&vl, summa_dron_make_float(vx->uv.u));
        summa_dron_list_push(&vl, summa_dron_make_float(vx->uv.v));
        summa_dron_list_push(&verts, vl);
    }
    summa_dron_map_set(&root, summa_dron_make_keyword("verts"), verts);

    SummaDron faces = summa_dron_make_list();
    for (uint32_t f = 0; f < m->face_count; ++f) {
        const SummaModelerFace* fa = &m->faces[f];
        SummaDron               fm = summa_dron_make_map();
        SummaDron               il = summa_dron_make_list();
        for (uint32_t k = 0; k < fa->vert_count; ++k)
            summa_dron_list_push(&il, summa_dron_make_int((int64_t)m->corners[fa->vert_offset + k]));
        summa_dron_map_set(&fm, summa_dron_make_keyword("indices"), il);
        summa_dron_map_set(&fm, summa_dron_make_keyword("mat"), summa_dron_make_int((int64_t)fa->material_idx));
        summa_dron_map_set(&fm, summa_dron_make_keyword("smooth"), summa_dron_make_bool(fa->smooth));
        summa_dron_list_push(&faces, fm);
    }
    summa_dron_map_set(&root, summa_dron_make_keyword("faces"), faces);

    SummaDron mods = summa_dron_make_list();
    for (size_t i = 0; i < m->modifier_count; ++i) {
        const SummaModelerModifier* md = &m->modifiers[i];
        SummaDron                   mm = summa_dron_make_map();
        summa_dron_map_set(&mm, summa_dron_make_keyword("kind"), summa_dron_make_int((int64_t)md->kind));
        summa_dron_map_set(&mm, summa_dron_make_keyword("enabled"), summa_dron_make_bool(md->enabled));
        summa_dron_map_set(&mm, summa_dron_make_keyword("axis"), summa_dron_make_int(md->axis));
        summa_dron_map_set(&mm, summa_dron_make_keyword("levels"), summa_dron_make_int(md->levels));
        summa_dron_map_set(&mm, summa_dron_make_keyword("param"), summa_dron_make_float(md->param));
        summa_dron_list_push(&mods, mm);
    }
    summa_dron_map_set(&root, summa_dron_make_keyword("modifiers"), mods);

    SummaDron            t   = summa_dron_make_tagged("MeshAsset", root);
    SummaDronBytesResult res = summa_dron_format_text(&t, pretty);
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

bool summa_modeler_from_dron_text(const char* text, SummaModelerMesh* out_m, char* err_buf, size_t err_cap) {
    if (!text || !out_m)
        return false;
    SummaDronResult parsed = summa_dron_parse_text(text, strlen(text));
    if (!parsed.ok) {
        if (err_buf && err_cap)
            snprintf(err_buf, err_cap, "mesh dron parse: %.160s", parsed.error.message);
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
    if (!summa_modeler_mesh_init(out_m)) {
        summa_dron_free(&parsed.value);
        return false;
    }
    const SummaDron* vl = summa_dron_map_get_keyword(m, "verts");
    if (vl && vl->type == SummaDronList) {
        for (size_t i = 0; i < vl->as.list.len; ++i) {
            const SummaDron* row = &vl->as.list.items[i];
            if (row->type == SummaDronList && row->as.list.len >= 3u) {
                float x = (float)summa_mod__dron_num(&row->as.list.items[0], 0.0);
                float y = (float)summa_mod__dron_num(&row->as.list.items[1], 0.0);
                float z = (float)summa_mod__dron_num(&row->as.list.items[2], 0.0);
                float u = row->as.list.len > 3u ? (float)summa_mod__dron_num(&row->as.list.items[3], 0.0) : 0.0f;
                float v = row->as.list.len > 4u ? (float)summa_mod__dron_num(&row->as.list.items[4], 0.0) : 0.0f;
                summa_modeler_add_vertex(out_m, x, y, z, u, v);
            }
        }
    }
    const SummaDron* fl = summa_dron_map_get_keyword(m, "faces");
    if (fl && fl->type == SummaDronList) {
        for (size_t i = 0; i < fl->as.list.len; ++i) {
            const SummaDron* fm = &fl->as.list.items[i];
            if (fm->type != SummaDronMap)
                continue;
            const SummaDron* il = summa_dron_map_get_keyword(fm, "indices");
            const SummaDron* mt = summa_dron_map_get_keyword(fm, "mat");
            const SummaDron* sm = summa_dron_map_get_keyword(fm, "smooth");
            if (il && il->type == SummaDronList && il->as.list.len >= 3u) {
                uint32_t idx_buf[16];
                uint32_t cnt = il->as.list.len > 16u ? 16u : (uint32_t)il->as.list.len;
                for (uint32_t k = 0; k < cnt; ++k)
                    idx_buf[k] = (uint32_t)il->as.list.items[k].as.integer;
                summa_modeler_add_face(out_m,
                                       idx_buf,
                                       cnt,
                                       mt && mt->type == SummaDronInt ? (uint32_t)mt->as.integer : 0u,
                                       sm && sm->type == SummaDronBool ? sm->as.boolean : false);
            }
        }
    }
    const SummaDron* ml = summa_dron_map_get_keyword(m, "modifiers");
    if (ml && ml->type == SummaDronList) {
        for (size_t i = 0; i < ml->as.list.len; ++i) {
            const SummaDron* mm = &ml->as.list.items[i];
            if (mm->type != SummaDronMap)
                continue;
            const SummaDron* kd = summa_dron_map_get_keyword(mm, "kind");
            const SummaDron* ax = summa_dron_map_get_keyword(mm, "axis");
            const SummaDron* lv = summa_dron_map_get_keyword(mm, "levels");
            const SummaDron* pr = summa_dron_map_get_keyword(mm, "param");
            summa_modeler_add_modifier(out_m,
                                       kd && kd->type == SummaDronInt ? (SummaModelerModKind)kd->as.integer : 0,
                                       ax && ax->type == SummaDronInt ? (int)ax->as.integer : 0,
                                       lv && lv->type == SummaDronInt ? (int)lv->as.integer : 1,
                                       (float)summa_mod__dron_num(pr, 0.1));
        }
    }
    summa_modeler_recompute_normals(out_m);
    summa_modeler_rebuild_half_edges(out_m);
    summa_dron_free(&parsed.value);
    return true;
}

bool summa_modeler_export_obj(const SummaModelerMesh* m, char** out_text, size_t* out_len) {
    if (!m || !out_text)
        return false;
    size_t cap = 256u + (size_t)m->vert_count * 96u + (size_t)m->face_count * 64u;
    char*  buf = malloc(cap);
    if (!buf)
        return false;
    int pos = snprintf(buf, cap, "# Summa Modeler OBJ\no Mesh\n");
    for (uint32_t v = 0; v < m->vert_count && (size_t)pos + 64u < cap; ++v)
        pos += snprintf(buf + pos,
                        cap - (size_t)pos,
                        "v %.5f %.5f %.5f\n",
                        m->verts[v].pos.x,
                        m->verts[v].pos.y,
                        m->verts[v].pos.z);
    for (uint32_t v = 0; v < m->vert_count && (size_t)pos + 64u < cap; ++v)
        pos += snprintf(buf + pos, cap - (size_t)pos, "vt %.5f %.5f\n", m->verts[v].uv.u, m->verts[v].uv.v);
    for (uint32_t v = 0; v < m->vert_count && (size_t)pos + 64u < cap; ++v)
        pos += snprintf(buf + pos,
                        cap - (size_t)pos,
                        "vn %.5f %.5f %.5f\n",
                        m->verts[v].normal.x,
                        m->verts[v].normal.y,
                        m->verts[v].normal.z);
    for (uint32_t f = 0; f < m->face_count && (size_t)pos + 64u < cap; ++f) {
        pos += snprintf(buf + pos, cap - (size_t)pos, "f");
        for (uint32_t k = 0; k < m->faces[f].vert_count && (size_t)pos + 24u < cap; ++k) {
            uint32_t vi = m->corners[m->faces[f].vert_offset + k] + 1u;
            pos += snprintf(buf + pos, cap - (size_t)pos, " %u/%u/%u", vi, vi, vi);
        }
        pos += snprintf(buf + pos, cap - (size_t)pos, "\n");
    }
    *out_text = buf;
    if (out_len)
        *out_len = (size_t)pos;
    return true;
}

bool summa_modeler_import_obj(const char* obj_text, SummaModelerMesh* out_m) {
    if (!obj_text || !out_m || !summa_modeler_mesh_init(out_m))
        return false;
    const char* p = obj_text;
    while (*p) {
        if (p[0] == 'v' && p[1] == ' ') {
            float x = 0, y = 0, z = 0;
            if (sscanf(p + 2, "%f %f %f", &x, &y, &z) == 3)
                summa_modeler_add_vertex(out_m, x, y, z, 0.0f, 0.0f);
        } else if (p[0] == 'f' && p[1] == ' ') {
            uint32_t    idx[16];
            uint32_t    cnt = 0u;
            const char* q   = p + 2;
            while (*q && *q != '\n' && *q != '\r' && cnt < 16u) {
                while (*q == ' ' || *q == '\t')
                    ++q;
                if (!*q || *q == '\n' || *q == '\r')
                    break;
                unsigned long vi = strtoul(q, nullptr, 10);
                if (vi > 0u && vi <= out_m->vert_count)
                    idx[cnt++] = (uint32_t)(vi - 1u);
                while (*q && *q != ' ' && *q != '\t' && *q != '\n' && *q != '\r')
                    ++q;
            }
            if (cnt >= 3u)
                summa_modeler_add_face(out_m, idx, cnt, 0u, false);
        }
        while (*p && *p != '\n')
            ++p;
        if (*p == '\n')
            ++p;
    }
    summa_modeler_recompute_normals(out_m);
    return summa_modeler_rebuild_half_edges(out_m);
}

static size_t summa_mod__build_gltf_bin(
    const SummaModelerMesh* m, uint8_t** out_bin, uint32_t* out_idx_cnt, float min_p[3], float max_p[3]) {
    /* Fan-triangulate faces + pack interleaved or sequential POS(vec3) + NORM(vec3) + UV(vec2) + IDX(u32) */
    uint32_t tri_cnt = 0u;
    for (uint32_t f = 0; f < m->face_count; ++f) {
        if (m->faces[f].vert_count >= 3u)
            tri_cnt += (m->faces[f].vert_count - 2u);
    }
    uint32_t idx_cnt = tri_cnt * 3u;
    size_t   pos_sz  = (size_t)m->vert_count * 12u;
    size_t   nrm_sz  = (size_t)m->vert_count * 12u;
    size_t   uv_sz   = (size_t)m->vert_count * 8u;
    size_t   idx_sz  = (size_t)idx_cnt * 4u;
    size_t   total   = pos_sz + nrm_sz + uv_sz + idx_sz;
    uint8_t* bin     = calloc(total ? total : 4u, 1u);
    if (!bin)
        return 0u;

    min_p[0] = min_p[1] = min_p[2] = 0.0f;
    max_p[0] = max_p[1] = max_p[2] = 0.0f;
    if (m->vert_count > 0u) {
        min_p[0] = max_p[0] = m->verts[0].pos.x;
        min_p[1] = max_p[1] = m->verts[0].pos.y;
        min_p[2] = max_p[2] = m->verts[0].pos.z;
    }
    for (uint32_t v = 0; v < m->vert_count; ++v) {
        float p[3] = {m->verts[v].pos.x, m->verts[v].pos.y, m->verts[v].pos.z};
        float n[3] = {m->verts[v].normal.x, m->verts[v].normal.y, m->verts[v].normal.z};
        float t[2] = {m->verts[v].uv.u, m->verts[v].uv.v};
        for (int a = 0; a < 3; ++a) {
            if (p[a] < min_p[a])
                min_p[a] = p[a];
            if (p[a] > max_p[a])
                max_p[a] = p[a];
        }
        memcpy(bin + (size_t)v * 12u, p, 12u);
        memcpy(bin + pos_sz + (size_t)v * 12u, n, 12u);
        memcpy(bin + pos_sz + nrm_sz + (size_t)v * 8u, t, 8u);
    }
    uint32_t* idst = (uint32_t*)(bin + pos_sz + nrm_sz + uv_sz);
    uint32_t  iw   = 0u;
    for (uint32_t f = 0; f < m->face_count; ++f) {
        uint32_t vc = m->faces[f].vert_count, off = m->faces[f].vert_offset;
        for (uint32_t k = 1u; k + 1u < vc; ++k) {
            idst[iw++] = m->corners[off];
            idst[iw++] = m->corners[off + k];
            idst[iw++] = m->corners[off + k + 1u];
        }
    }
    *out_bin     = bin;
    *out_idx_cnt = idx_cnt;
    return total;
}

static char* summa_mod__b64_encode(const uint8_t* data, size_t len) {
    static const char T[65] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t            olen  = ((len + 2u) / 3u) * 4u;
    char*             out   = malloc(olen + 1u);
    if (!out)
        return nullptr;
    size_t j = 0u;
    for (size_t i = 0; i < len; i += 3u) {
        uint32_t b0 = data[i];
        uint32_t b1 = (i + 1u < len) ? data[i + 1u] : 0u;
        uint32_t b2 = (i + 2u < len) ? data[i + 2u] : 0u;
        uint32_t v  = (b0 << 16u) | (b1 << 8u) | b2;
        out[j++]    = T[(v >> 18u) & 63u];
        out[j++]    = T[(v >> 12u) & 63u];
        out[j++]    = (i + 1u < len) ? T[(v >> 6u) & 63u] : '=';
        out[j++]    = (i + 2u < len) ? T[v & 63u] : '=';
    }
    out[j] = '\0';
    return out;
}

static SummaJsonValue summa_mod__build_gltf_dom(const SummaModelerMesh* m,
                                                size_t                  bin_len,
                                                uint32_t                idx_cnt,
                                                const float             min_p[3],
                                                const float             max_p[3],
                                                const char*             uri_or_null) {
    SummaJsonValue root  = summa_json_object();
    SummaJsonValue asset = summa_json_object();
    summa_json_object_set(&asset, "version", summa_json_string("2.0"));
    summa_json_object_set(&asset, "generator", summa_json_string("Summa Modeler"));
    summa_json_object_set(&root, "asset", asset);

    SummaJsonValue buffers = summa_json_array();
    SummaJsonValue b0      = summa_json_object();
    summa_json_object_set(&b0, "byteLength", summa_json_number((double)bin_len));
    if (uri_or_null)
        summa_json_object_set(&b0, "uri", summa_json_string(uri_or_null));
    summa_json_array_push(&buffers, b0);
    summa_json_object_set(&root, "buffers", buffers);

    size_t         pos_sz = (size_t)m->vert_count * 12u, nrm_sz = pos_sz, uv_sz = (size_t)m->vert_count * 8u,
                   idx_sz  = (size_t)idx_cnt * 4u;
    size_t         offs[4] = {0u, pos_sz, pos_sz + nrm_sz, pos_sz + nrm_sz + uv_sz};
    size_t         szs[4]  = {pos_sz, nrm_sz, uv_sz, idx_sz};
    int            tgts[4] = {34962, 34962, 34962, 34963};
    SummaJsonValue bvs     = summa_json_array();
    for (int i = 0; i < 4; ++i) {
        SummaJsonValue bv = summa_json_object();
        summa_json_object_set(&bv, "buffer", summa_json_number(0));
        summa_json_object_set(&bv, "byteOffset", summa_json_number((double)offs[i]));
        summa_json_object_set(&bv, "byteLength", summa_json_number((double)szs[i]));
        summa_json_object_set(&bv, "target", summa_json_number((double)tgts[i]));
        summa_json_array_push(&bvs, bv);
    }
    summa_json_object_set(&root, "bufferViews", bvs);

    SummaJsonValue accs      = summa_json_array();
    const char*    atypes[4] = {"VEC3", "VEC3", "VEC2", "SCALAR"};
    int            ctypes[4] = {5126, 5126, 5126, 5125};
    uint32_t       cnts[4]   = {m->vert_count, m->vert_count, m->vert_count, idx_cnt};
    for (int i = 0; i < 4; ++i) {
        SummaJsonValue ac = summa_json_object();
        summa_json_object_set(&ac, "bufferView", summa_json_number((double)i));
        summa_json_object_set(&ac, "componentType", summa_json_number((double)ctypes[i]));
        summa_json_object_set(&ac, "count", summa_json_number((double)cnts[i]));
        summa_json_object_set(&ac, "type", summa_json_string(atypes[i]));
        if (i == 0) {
            SummaJsonValue mn = summa_json_array(), mx = summa_json_array();
            for (int k = 0; k < 3; ++k) {
                summa_json_array_push(&mn, summa_json_number(min_p[k]));
                summa_json_array_push(&mx, summa_json_number(max_p[k]));
            }
            summa_json_object_set(&ac, "min", mn);
            summa_json_object_set(&ac, "max", mx);
        }
        summa_json_array_push(&accs, ac);
    }
    summa_json_object_set(&root, "accessors", accs);

    SummaJsonValue attrs = summa_json_object();
    summa_json_object_set(&attrs, "POSITION", summa_json_number(0));
    summa_json_object_set(&attrs, "NORMAL", summa_json_number(1));
    summa_json_object_set(&attrs, "TEXCOORD_0", summa_json_number(2));
    SummaJsonValue prim = summa_json_object();
    summa_json_object_set(&prim, "attributes", attrs);
    summa_json_object_set(&prim, "indices", summa_json_number(3));
    SummaJsonValue prims = summa_json_array();
    summa_json_array_push(&prims, prim);
    SummaJsonValue mesh = summa_json_object();
    summa_json_object_set(&mesh, "primitives", prims);
    SummaJsonValue meshes = summa_json_array();
    summa_json_array_push(&meshes, mesh);
    summa_json_object_set(&root, "meshes", meshes);

    SummaJsonValue node = summa_json_object();
    summa_json_object_set(&node, "mesh", summa_json_number(0));
    SummaJsonValue nodes = summa_json_array();
    summa_json_array_push(&nodes, node);
    summa_json_object_set(&root, "nodes", nodes);

    SummaJsonValue sc_nodes = summa_json_array();
    summa_json_array_push(&sc_nodes, summa_json_number(0));
    SummaJsonValue scene = summa_json_object();
    summa_json_object_set(&scene, "nodes", sc_nodes);
    SummaJsonValue scenes = summa_json_array();
    summa_json_array_push(&scenes, scene);
    summa_json_object_set(&root, "scenes", scenes);
    summa_json_object_set(&root, "scene", summa_json_number(0));
    return root;
}

bool summa_modeler_export_gltf_json(const SummaModelerMesh* m, bool pretty, char** out_text, size_t* out_len) {
    if (!m || !out_text)
        return false;
    uint8_t* bin     = nullptr;
    uint32_t idx_cnt = 0u;
    float    min_p[3], max_p[3];
    size_t   bin_len = summa_mod__build_gltf_bin(m, &bin, &idx_cnt, min_p, max_p);
    if (!bin)
        return false;
    char* b64 = summa_mod__b64_encode(bin, bin_len);
    free(bin);
    if (!b64)
        return false;
    size_t ulen = strlen(b64) + 64u;
    char*  uri  = malloc(ulen);
    if (!uri) {
        free(b64);
        return false;
    }
    snprintf(uri, ulen, "data:application/octet-stream;base64,%s", b64);
    free(b64);

    SummaJsonValue dom = summa_mod__build_gltf_dom(m, bin_len, idx_cnt, min_p, max_p, uri);
    free(uri);
    SummaJsonStringResult res = summa_json_stringify(&dom, pretty);
    summa_json_free(&dom);
    if (!res.ok)
        return false;
    *out_text = res.data;
    if (out_len)
        *out_len = res.len;
    return true;
}

static void summa_mod__w32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
    p[2] = (uint8_t)((v >> 16u) & 0xFFu);
    p[3] = (uint8_t)((v >> 24u) & 0xFFu);
}

bool summa_modeler_export_glb(const SummaModelerMesh* m, uint8_t** out_bytes, size_t* out_len) {
    if (!m || !out_bytes || !out_len)
        return false;
    uint8_t* bin     = nullptr;
    uint32_t idx_cnt = 0u;
    float    min_p[3], max_p[3];
    size_t   bin_len = summa_mod__build_gltf_bin(m, &bin, &idx_cnt, min_p, max_p);
    if (!bin)
        return false;
    SummaJsonValue        dom = summa_mod__build_gltf_dom(m, bin_len, idx_cnt, min_p, max_p, nullptr);
    SummaJsonStringResult j   = summa_json_stringify(&dom, false);
    summa_json_free(&dom);
    if (!j.ok) {
        free(bin);
        return false;
    }
    size_t   j_pad = (j.len + 3u) & ~3u;
    size_t   b_pad = (bin_len + 3u) & ~3u;
    size_t   total = 12u + 8u + j_pad + 8u + b_pad;
    uint8_t* glb   = malloc(total);
    if (!glb) {
        free(bin);
        summa_json_free_string(&j);
        return false;
    }
    summa_mod__w32(glb + 0u, 0x46546C67u); /* "glTF" */
    summa_mod__w32(glb + 4u, 2u);
    summa_mod__w32(glb + 8u, (uint32_t)total);
    summa_mod__w32(glb + 12u, (uint32_t)j_pad);
    summa_mod__w32(glb + 16u, 0x4E4F534Au); /* "JSON" */
    memcpy(glb + 20u, j.data, j.len);
    for (size_t i = j.len; i < j_pad; ++i)
        glb[20u + i] = ' ';
    size_t b_hdr = 20u + j_pad;
    summa_mod__w32(glb + b_hdr + 0u, (uint32_t)b_pad);
    summa_mod__w32(glb + b_hdr + 4u, 0x004E4942u); /* "BIN\0" */
    memcpy(glb + b_hdr + 8u, bin, bin_len);
    for (size_t i = bin_len; i < b_pad; ++i)
        glb[b_hdr + 8u + i] = 0u;
    summa_json_free_string(&j);
    free(bin);
    *out_bytes = glb;
    *out_len   = total;
    return true;
}

SummaSpitballShape summa_modeler_build_spitball_hull(const SummaModelerMesh* m) {
    if (!m || m->vert_count == 0u)
        return summa_spitball_shape_box((SummaSpitballVec3){0.5f, 0.5f, 0.5f});
    SummaSpitballVec3 pts[SUMMA_SPITBALL_MAX_HULL_VERTICES];
    uint32_t          n       = m->vert_count;
    uint32_t          out_cnt = 0u;
    if (n <= SUMMA_SPITBALL_MAX_HULL_VERTICES) {
        for (uint32_t i = 0; i < n; ++i)
            pts[out_cnt++] = (SummaSpitballVec3){m->verts[i].pos.x, m->verts[i].pos.y, m->verts[i].pos.z};
    } else {
        for (uint32_t i = 0; i < SUMMA_SPITBALL_MAX_HULL_VERTICES; ++i) {
            uint32_t si    = (uint32_t)(((uint64_t)i * n) / SUMMA_SPITBALL_MAX_HULL_VERTICES);
            pts[out_cnt++] = (SummaSpitballVec3){m->verts[si].pos.x, m->verts[si].pos.y, m->verts[si].pos.z};
        }
    }
    return summa_spitball_shape_convex_hull(pts, out_cnt);
}

/* ── Software 3D Orbit Viewport Rasterizer ───────────────────────────────── */

static void
summa_mod__put_px(uint8_t* rgba, uint32_t w, uint32_t h, int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if (x < 0 || y < 0 || (uint32_t)x >= w || (uint32_t)y >= h)
        return;
    uint8_t* p = rgba + ((size_t)y * w + (size_t)x) * 4u;
    p[0]       = r;
    p[1]       = g;
    p[2]       = b;
    p[3]       = a;
}

static void summa_mod__draw_line2d(
    uint8_t* rgba, uint32_t w, uint32_t h, int x0, int y0, int x1, int y1, uint8_t r, uint8_t g, uint8_t b) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        summa_mod__put_px(rgba, w, h, x0, y0, r, g, b, 255u);
        if (x0 == x1 && y0 == y1)
            break;
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

static void summa_mod__draw_line2d_z(uint8_t*     rgba,
                                     const float* zbuf,
                                     uint32_t     w,
                                     uint32_t     h,
                                     int          x0,
                                     int          y0,
                                     float        z0,
                                     int          x1,
                                     int          y1,
                                     float        z1,
                                     float        z_bias,
                                     uint8_t      r,
                                     uint8_t      g,
                                     uint8_t      b) {
    int   dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int   dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int   err    = dx + dy;
    int   steps  = dx > -dy ? dx : -dy;
    int   step_i = 0;
    float inv_s  = steps > 0 ? 1.0f / (float)steps : 0.0f;
    for (;;) {
        if (x0 >= 0 && y0 >= 0 && (uint32_t)x0 < w && (uint32_t)y0 < h) {
            float t = (float)step_i * inv_s;
            float z = z0 + (z1 - z0) * t;
            if (!zbuf || z <= zbuf[(size_t)y0 * w + (size_t)x0] + z_bias)
                summa_mod__put_px(rgba, w, h, x0, y0, r, g, b, 255u);
        }
        if (x0 == x1 && y0 == y1)
            break;
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
        step_i++;
    }
}

typedef struct {
    float sx, sy, z_cam;
    float u, v;
    float light;
} SummaModProjV;

static SummaModProjV summa_mod__project(SummaModelerVec3 p,
                                        SummaModelerVec3 n,
                                        SummaModelerVec2 uv,
                                        float            cy,
                                        float            sy,
                                        float            cp,
                                        float            sp,
                                        float            dist,
                                        float            pan_x,
                                        float            pan_y,
                                        uint32_t         w,
                                        uint32_t         h) {
    float rx = p.x * cy - p.z * sy;
    float rz = p.x * sy + p.z * cy;
    float ry = p.y * cp - rz * sp;
    float zc = p.y * sp + rz * cp + dist;
    if (zc < 0.15f)
        zc = 0.15f;
    float f   = (float)(w < h ? w : h) * 0.92f;
    float sx  = (float)w * 0.5f + ((rx + pan_x) / zc) * f;
    float sy2 = (float)h * 0.5f - ((ry + pan_y) / zc) * f;
    float nrx = n.x * cy - n.z * sy;
    float nrz = n.x * sy + n.z * cy;
    float nry = n.y * cp - nrz * sp;
    float nzc = n.y * sp + nrz * cp;
    float ndl = nrx * 0.35f + nry * 0.65f - nzc * 0.67f;
    if (ndl < 0.0f)
        ndl = 0.0f;
    float hemi  = 0.30f + 0.14f * (n.y * 0.5f + 0.5f);
    float light = hemi + (1.0f - hemi) * 0.82f * ndl;
    if (light > 1.0f)
        light = 1.0f;
    return (SummaModProjV){.sx = sx, .sy = sy2, .z_cam = zc, .u = uv.u, .v = uv.v, .light = light};
}

static float summa_mod__edge(float ax, float ay, float bx, float by, float cx, float cy) {
    return (cx - ax) * (by - ay) - (cy - ay) * (bx - ax);
}

bool summa_modeler_render_viewport(const SummaModelerMesh* m,
                                   float                   cam_yaw,
                                   float                   cam_pitch,
                                   float                   cam_dist,
                                   float                   pan_x,
                                   float                   pan_y,
                                   SummaModelerShadeMode   shade_mode,
                                   bool                    show_normals,
                                   const uint8_t*          tex_rgba,
                                   uint32_t                tex_w,
                                   uint32_t                tex_h,
                                   uint32_t                out_w,
                                   uint32_t                out_h,
                                   uint8_t*                out_rgba) {
    if (!m || !out_rgba || out_w == 0u || out_h == 0u)
        return false;
    size_t n_px = (size_t)out_w * (size_t)out_h;
    for (size_t i = 0; i < n_px; ++i) {
        out_rgba[i * 4u + 0u] = 24u;
        out_rgba[i * 4u + 1u] = 28u;
        out_rgba[i * 4u + 2u] = 36u;
        out_rgba[i * 4u + 3u] = 255u;
    }
    float* zbuf = malloc(n_px * sizeof(float));
    if (!zbuf)
        return false;
    for (size_t i = 0; i < n_px; ++i)
        zbuf[i] = 1e9f;

    float cy = cosf(cam_yaw), sy = sinf(cam_yaw), cp = cosf(cam_pitch), sp = sinf(cam_pitch);
    float dist = cam_dist > 0.6f ? cam_dist : 0.6f;

    /* Draw floor grid and X/Y/Z axis guides */
    for (int g = -3; g <= 3; ++g) {
        SummaModelerVec3 dummy_n = {0, 1, 0};
        SummaModelerVec2 z_uv    = {0, 0};
        uint8_t          lr = (g == 0) ? 74u : 56u, lg = (g == 0) ? 132u : 64u, lb = (g == 0) ? 205u : 80u;
        SummaModProjV    a = summa_mod__project((SummaModelerVec3){(float)g * 0.5f, -0.5f, -1.5f},
                                                dummy_n,
                                                z_uv,
                                                cy,
                                                sy,
                                                cp,
                                                sp,
                                                dist,
                                                pan_x,
                                                pan_y,
                                                out_w,
                                                out_h);
        SummaModProjV    b = summa_mod__project((SummaModelerVec3){(float)g * 0.5f, -0.5f, 1.5f},
                                                dummy_n,
                                                z_uv,
                                                cy,
                                                sy,
                                                cp,
                                                sp,
                                                dist,
                                                pan_x,
                                                pan_y,
                                                out_w,
                                                out_h);
        summa_mod__draw_line2d(out_rgba, out_w, out_h, (int)a.sx, (int)a.sy, (int)b.sx, (int)b.sy, lr, lg, lb);

        uint8_t       xr = (g == 0) ? 195u : 56u, xg = (g == 0) ? 72u : 64u, xb = (g == 0) ? 78u : 80u;
        SummaModProjV c = summa_mod__project((SummaModelerVec3){-1.5f, -0.5f, (float)g * 0.5f},
                                             dummy_n,
                                             z_uv,
                                             cy,
                                             sy,
                                             cp,
                                             sp,
                                             dist,
                                             pan_x,
                                             pan_y,
                                             out_w,
                                             out_h);
        SummaModProjV d = summa_mod__project((SummaModelerVec3){1.5f, -0.5f, (float)g * 0.5f},
                                             dummy_n,
                                             z_uv,
                                             cy,
                                             sy,
                                             cp,
                                             sp,
                                             dist,
                                             pan_x,
                                             pan_y,
                                             out_w,
                                             out_h);
        summa_mod__draw_line2d(out_rgba, out_w, out_h, (int)c.sx, (int)c.sy, (int)d.sx, (int)d.sy, xr, xg, xb);
    }
    {
        SummaModelerVec3 dummy_n = {0, 1, 0};
        SummaModelerVec2 z_uv    = {0, 0};
        SummaModProjV    y0      = summa_mod__project(
            (SummaModelerVec3){0.0f, -0.5f, 0.0f}, dummy_n, z_uv, cy, sy, cp, sp, dist, pan_x, pan_y, out_w, out_h);
        SummaModProjV y1 = summa_mod__project(
            (SummaModelerVec3){0.0f, 1.35f, 0.0f}, dummy_n, z_uv, cy, sy, cp, sp, dist, pan_x, pan_y, out_w, out_h);
        summa_mod__draw_line2d(
            out_rgba, out_w, out_h, (int)y0.sx, (int)y0.sy, (int)y1.sx, (int)y1.sy, 80u, 190u, 100u);
    }

    for (uint32_t f = 0; f < m->face_count; ++f) {
        const SummaModelerFace* fa  = &m->faces[f];
        uint32_t                vc  = fa->vert_count;
        uint32_t                off = fa->vert_offset;
        if (vc < 3u)
            continue;
        bool sel = fa->selected;
        if (shade_mode != SUMMA_MODELER_SHADE_WIREFRAME) {
            for (uint32_t k = 1u; k + 1u < vc; ++k) {
                const SummaModelerVertex* v0   = &m->verts[m->corners[off]];
                const SummaModelerVertex* v1   = &m->verts[m->corners[off + k]];
                const SummaModelerVertex* v2   = &m->verts[m->corners[off + k + 1u]];
                SummaModProjV             p0   = summa_mod__project(v0->pos,
                                                                    fa->smooth ? v0->normal : fa->normal,
                                                                    v0->uv,
                                                                    cy,
                                                                    sy,
                                                                    cp,
                                                                    sp,
                                                                    dist,
                                                                    pan_x,
                                                                    pan_y,
                                                                    out_w,
                                                                    out_h);
                SummaModProjV             p1   = summa_mod__project(v1->pos,
                                                                    fa->smooth ? v1->normal : fa->normal,
                                                                    v1->uv,
                                                                    cy,
                                                                    sy,
                                                                    cp,
                                                                    sp,
                                                                    dist,
                                                                    pan_x,
                                                                    pan_y,
                                                                    out_w,
                                                                    out_h);
                SummaModProjV             p2   = summa_mod__project(v2->pos,
                                                                    fa->smooth ? v2->normal : fa->normal,
                                                                    v2->uv,
                                                                    cy,
                                                                    sy,
                                                                    cp,
                                                                    sp,
                                                                    dist,
                                                                    pan_x,
                                                                    pan_y,
                                                                    out_w,
                                                                    out_h);
                float                     area = summa_mod__edge(p0.sx, p0.sy, p1.sx, p1.sy, p2.sx, p2.sy);
                if (fabsf(area) < 0.25f)
                    continue;
                int minx = (int)floorf(fminf(p0.sx, fminf(p1.sx, p2.sx)));
                int maxx = (int)ceilf(fmaxf(p0.sx, fmaxf(p1.sx, p2.sx)));
                int miny = (int)floorf(fminf(p0.sy, fminf(p1.sy, p2.sy)));
                int maxy = (int)ceilf(fmaxf(p0.sy, fmaxf(p1.sy, p2.sy)));
                if (minx < 0)
                    minx = 0;
                if (maxx >= (int)out_w)
                    maxx = (int)out_w - 1;
                if (miny < 0)
                    miny = 0;
                if (maxy >= (int)out_h)
                    maxy = (int)out_h - 1;
                float inv_area = 1.0f / area;
                for (int y = miny; y <= maxy; ++y) {
                    for (int x = minx; x <= maxx; ++x) {
                        float px = (float)x + 0.5f, py = (float)y + 0.5f;
                        float w0 = summa_mod__edge(p1.sx, p1.sy, p2.sx, p2.sy, px, py) * inv_area;
                        float w1 = summa_mod__edge(p2.sx, p2.sy, p0.sx, p0.sy, px, py) * inv_area;
                        float w2 = summa_mod__edge(p0.sx, p0.sy, p1.sx, p1.sy, px, py) * inv_area;
                        if (w0 < 0.0f || w1 < 0.0f || w2 < 0.0f)
                            continue;
                        float z = w0 * p0.z_cam + w1 * p1.z_cam + w2 * p2.z_cam;
                        if (shade_mode == SUMMA_MODELER_SHADE_XRAY) {
                            uint8_t* dst = out_rgba + ((size_t)y * out_w + (size_t)x) * 4u;
                            dst[0]       = (uint8_t)(dst[0] * 0.7f + 45.0f);
                            dst[1]       = (uint8_t)(dst[1] * 0.7f + 65.0f);
                            dst[2]       = (uint8_t)(dst[2] * 0.7f + 90.0f);
                            continue;
                        }
                        if (z < zbuf[(size_t)y * out_w + (size_t)x]) {
                            zbuf[(size_t)y * out_w + (size_t)x] = z;
                            float lit                           = w0 * p0.light + w1 * p1.light + w2 * p2.light;
                            float br = sel ? 1.0f : 0.72f, bg = sel ? 0.68f : 0.78f, bb = sel ? 0.35f : 0.88f;
                            if (shade_mode == SUMMA_MODELER_SHADE_TEXTURED) {
                                float tu = w0 * p0.u + w1 * p1.u + w2 * p2.u;
                                float tv = w0 * p0.v + w1 * p1.v + w2 * p2.v;
                                if (tex_rgba && tex_w > 0u && tex_h > 0u) {
                                    uint32_t       tx = (uint32_t)(fabsf(tu - floorf(tu)) * (float)tex_w) % tex_w;
                                    uint32_t       ty = (uint32_t)(fabsf(tv - floorf(tv)) * (float)tex_h) % tex_h;
                                    const uint8_t* tp = tex_rgba + ((size_t)ty * tex_w + tx) * 4u;
                                    br                = (float)tp[0] / 255.0f;
                                    bg                = (float)tp[1] / 255.0f;
                                    bb                = (float)tp[2] / 255.0f;
                                } else {
                                    int chk = ((int)floorf(tu * 4.0f) + (int)floorf(tv * 4.0f)) & 1;
                                    br      = sel ? 1.0f : (chk ? 0.80f : 0.56f);
                                    bg      = sel ? 0.72f : (chk ? 0.84f : 0.62f);
                                    bb      = sel ? 0.40f : (chk ? 0.92f : 0.72f);
                                }
                            }
                            uint8_t r8 = (uint8_t)((br * lit > 1.0f ? 1.0f : br * lit) * 255.0f);
                            uint8_t g8 = (uint8_t)((bg * lit > 1.0f ? 1.0f : bg * lit) * 255.0f);
                            uint8_t b8 = (uint8_t)((bb * lit > 1.0f ? 1.0f : bb * lit) * 255.0f);
                            summa_mod__put_px(out_rgba, out_w, out_h, x, y, r8, g8, b8, 255u);
                        }
                    }
                }
            }
        }
        /* Wireframe edges overlay (depth-tested in opaque Solid/Textured modes) */
        const float* edge_z =
            (shade_mode == SUMMA_MODELER_SHADE_SOLID || shade_mode == SUMMA_MODELER_SHADE_TEXTURED) ? zbuf : nullptr;
        float edge_bias = sel ? 0.045f : 0.025f;
        for (uint32_t k = 0; k < vc; ++k) {
            const SummaModelerVertex* va = &m->verts[m->corners[off + k]];
            const SummaModelerVertex* vb = &m->verts[m->corners[off + ((k + 1u) % vc)]];
            SummaModProjV             pa =
                summa_mod__project(va->pos, va->normal, va->uv, cy, sy, cp, sp, dist, pan_x, pan_y, out_w, out_h);
            SummaModProjV pb =
                summa_mod__project(vb->pos, vb->normal, vb->uv, cy, sy, cp, sp, dist, pan_x, pan_y, out_w, out_h);
            uint8_t cr = sel ? 255u : (shade_mode == SUMMA_MODELER_SHADE_WIREFRAME ? 140u : 28u);
            uint8_t cg = sel ? 190u : (shade_mode == SUMMA_MODELER_SHADE_WIREFRAME ? 220u : 34u);
            uint8_t cb = sel ? 64u : (shade_mode == SUMMA_MODELER_SHADE_WIREFRAME ? 255u : 44u);
            summa_mod__draw_line2d_z(out_rgba,
                                     edge_z,
                                     out_w,
                                     out_h,
                                     (int)pa.sx,
                                     (int)pa.sy,
                                     pa.z_cam,
                                     (int)pb.sx,
                                     (int)pb.sy,
                                     pb.z_cam,
                                     edge_bias,
                                     cr,
                                     cg,
                                     cb);
        }
        if (show_normals) {
            SummaModelerVec3 fc = {0};
            for (uint32_t k = 0; k < vc; ++k)
                fc = summa_mod__v3_add(fc, m->verts[m->corners[off + k]].pos);
            fc                   = summa_mod__v3_scale(fc, 1.0f / (float)vc);
            SummaModelerVec3 tip = summa_mod__v3_add(fc, summa_mod__v3_scale(fa->normal, 0.25f));
            SummaModProjV    p0  = summa_mod__project(
                fc, fa->normal, (SummaModelerVec2){0, 0}, cy, sy, cp, sp, dist, pan_x, pan_y, out_w, out_h);
            SummaModProjV p1 = summa_mod__project(
                tip, fa->normal, (SummaModelerVec2){0, 0}, cy, sy, cp, sp, dist, pan_x, pan_y, out_w, out_h);
            summa_mod__draw_line2d_z(out_rgba,
                                     edge_z,
                                     out_w,
                                     out_h,
                                     (int)p0.sx,
                                     (int)p0.sy,
                                     p0.z_cam,
                                     (int)p1.sx,
                                     (int)p1.sy,
                                     p1.z_cam,
                                     0.03f,
                                     80u,
                                     240u,
                                     220u);
        }
    }
    free(zbuf);
    return true;
}

#endif /* SUMMA_MODELER_IMPLEMENTATION_ONCE */
#endif /* SUMMA_MODELER_IMPLEMENTATION */
