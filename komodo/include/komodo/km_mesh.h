#ifndef KOMODO_KM_MESH_H
#define KOMODO_KM_MESH_H

/*
 * komodo/km_mesh.h — 3D meshes, the camera and lights of a frame, and the draw order both renderers share.
 *
 * World space is right-handed with +Y up. Positions of the camera and of each copy are doubles; everything a renderer
 * sees is relative to the camera, so a float keeps its precision near the viewer however far away the origin is.
 */

#include <komodo/km_texture.h>
#include <komodo/km_types.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 0 = none. Holds a slot and a generation, so the handle of a freed mesh never names a later one. */
typedef uint32_t KmMeshId;

/* Distance to the near plane. Depth is stored as KM_CAMERA_NEAR / view distance in a 32-bit float with no far plane,
 * which keeps the same relative precision (about 1 part in 10 million) at every distance. */
#define KM_CAMERA_NEAR 0.01f

typedef struct {
    KmVec3  position;
    KmVec3  normal;
    KmVec2  uv;
    KmColor color;
} KmMeshVertex;

typedef struct {
    KmMeshVertex* vertices;
    uint32_t*     indices;
    uint32_t      vertex_count;
    uint32_t      index_count;
    KmTextureId   texture;
    bool          see_through; /* some vertex color has alpha below 255 */
    uint64_t      version;     /* never repeats within a store */
    uint32_t      generation;
    bool          in_use;
} KmMesh;

typedef struct {
    KmMesh*  slots;
    uint32_t count;
    size_t   capacity;
    uint64_t last_version;
} KmMeshStore;

void km_mesh_store_init(KmMeshStore* store);
void km_mesh_store_free(KmMeshStore* store);

/* The data is copied. Fails when a vertex is not finite, an index is out of range, or the index count is not a
 * multiple of 3. An empty mesh is valid and draws nothing. */
KmMeshId      km_mesh_create(KmMeshStore*        store,
                             const KmMeshVertex* vertices,
                             size_t              vertex_count,
                             const uint32_t*     indices,
                             size_t              index_count,
                             KmTextureId         texture);
bool          km_mesh_set(KmMeshStore*        store,
                          KmMeshId            id,
                          const KmMeshVertex* vertices,
                          size_t              vertex_count,
                          const uint32_t*     indices,
                          size_t              index_count,
                          KmTextureId         texture);
bool          km_mesh_destroy(KmMeshStore* store, KmMeshId id);
const KmMesh* km_mesh_get(const KmMeshStore* store, KmMeshId id);

typedef struct {
    double x, y, z;
    KmVec3 right;
    KmVec3 up;
    KmVec3 forward;
    float  fov_y; /* radians */
} KmCamera;

/* Where one copy of a mesh goes: `basis` rows turn mesh coordinates into world directions, then x, y, z are added. */
typedef struct {
    float  basis[3][3];
    double x, y, z;
} KmTransform;

typedef struct {
    KmMeshId    mesh;
    KmColor     tint;
    KmTransform transform;
} KmMeshDraw;

/* The 3D part of one frame. Emptied, with the lights back at their defaults, by km_draw_reset. */
typedef struct {
    bool        has_camera;
    KmCamera    camera;
    KmVec3      sun_dir; /* unit vector toward the sun */
    KmVec3      sun_color;
    KmVec3      ambient;
    bool        has_haze;
    float       haze_start;
    float       haze_end;
    KmVec3      haze_color;
    KmMeshDraw* draws;
    size_t      draw_count;
    size_t      draw_cap;
} KmScene;

void km_scene_reset(KmScene* scene);
void km_scene_free(KmScene* scene);

/* These return false, changing nothing, when a value is not finite or makes no sense (a zero direction, a field of
 * view outside 0..pi, haze that ends before it starts). `up` may be parallel to `dir`; another axis is used then. */
bool km_scene_set_camera(KmScene* scene, double x, double y, double z, KmVec3 dir, KmVec3 up, float fov_y);
bool km_scene_set_sun(KmScene* scene, KmVec3 toward_sun, KmColor color);
void km_scene_set_ambient(KmScene* scene, KmColor color);
bool km_scene_set_haze(KmScene* scene, float start, float end, KmColor color);
bool km_scene_draw(KmScene* scene, KmMeshId mesh, const KmTransform* transform, KmColor tint);

/* Turns by yaw (about +Y), pitch (about +X), and roll (about +Z), applied roll first, after scaling. */
KmTransform
km_transform_euler(double x, double y, double z, float yaw, float pitch, float roll, float sx, float sy, float sz);

/* ── What the renderers consume ── */

/* One copy, ready to draw: rows of a 3x4 matrix from mesh coordinates to camera-relative world coordinates. */
typedef struct {
    float   rows[3][4];
    KmColor tint;
} KmMeshInstance;

typedef struct {
    KmMeshId mesh;
    bool     see_through;
    size_t   first;
    size_t   count;
} KmMeshBatch;

typedef struct {
    KmMeshInstance* instances;
    size_t          instance_count;
    size_t          instance_cap;
    KmMeshBatch*    batches;
    size_t          batch_count;
    size_t          batch_cap;
    void*           sort_buf;
    size_t          sort_cap;
} KmSceneFrame;

/* Orders the frame's draws: solid copies first, grouped by mesh, then see-through copies from far to near. Draws of a
 * mesh freed since are skipped. Reuses the memory in `out`; returns false when out of memory. */
bool km_scene_build_frame(const KmScene* scene, const KmMeshStore* meshes, KmSceneFrame* out);
void km_scene_frame_free(KmSceneFrame* frame);

/* Column-major matrix from camera-relative world coordinates to clip space. */
void km_camera_matrix(const KmCamera* cam, float aspect, float out[16]);

const char* km_mesh_vert_shader_scm(void);
const char* km_mesh_frag_shader_scm(void);

#endif /* KOMODO_KM_MESH_H */
