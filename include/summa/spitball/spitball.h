#ifndef SUMMA_SPITBALL_H
#define SUMMA_SPITBALL_H

/*
 * summa/spitball/spitball.h — Bullet-inspired 3D rigid-body physics engine
 * Single-file STB-style C23 library. No external dependencies.
 * Define SUMMA_SPITBALL_IMPLEMENTATION in exactly one translation unit before
 * including this header.
 */

#include <float.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SUMMA_SPITBALL_PI 3.14159265358979323846f
#define SUMMA_SPITBALL_MAX_HULL_VERTICES 64u
#define SUMMA_SPITBALL_MAX_HULL_FACES 128u
#define SUMMA_SPITBALL_MAX_MANIFOLD_POINTS 4u

/* ── Math Types ──────────────────────────────────────────────────────────── */

typedef struct {
    float x;
    float y;
    float z;
} SummaSpitballVec3;

typedef struct {
    float x;
    float y;
    float z;
    float w;
} SummaSpitballQuat;

typedef struct {
    SummaSpitballVec3 cols[3];
} SummaSpitballMat3;

/* Column-major 4x4 render matrix: m[col * 4 + row]. */
typedef struct {
    float m[16];
} SummaSpitballMat4;

typedef struct {
    SummaSpitballVec3 position;
    SummaSpitballQuat rotation;
} SummaSpitballTransform;

typedef struct {
    SummaSpitballVec3 min;
    SummaSpitballVec3 max;
} SummaSpitballAabb;

/* ── Shapes & Mass Properties ────────────────────────────────────────────── */

typedef enum {
    SUMMA_SPITBALL_SHAPE_SPHERE = 0,
    SUMMA_SPITBALL_SHAPE_BOX,
    SUMMA_SPITBALL_SHAPE_CAPSULE,
    SUMMA_SPITBALL_SHAPE_PLANE,
    SUMMA_SPITBALL_SHAPE_CONVEX_HULL,
} SummaSpitballShapeType;

typedef struct {
    uint8_t           v0;
    uint8_t           v1;
    uint8_t           v2;
    SummaSpitballVec3 normal;
} SummaSpitballHullFace;

typedef struct {
    SummaSpitballShapeType type;
    union {
        struct {
            float radius;
        } sphere;
        struct {
            SummaSpitballVec3 half_extents;
        } box;
        struct {
            float radius;
            float half_height;
        } capsule;
        struct {
            SummaSpitballVec3 normal;
            float             distance;
        } plane;
        struct {
            SummaSpitballVec3     vertices[SUMMA_SPITBALL_MAX_HULL_VERTICES];
            uint32_t              vertex_count;
            SummaSpitballHullFace faces[SUMMA_SPITBALL_MAX_HULL_FACES];
            uint32_t              face_count;
            SummaSpitballVec3     centroid;
            float                 bounding_radius;
            SummaSpitballVec3     local_extents;
            float                 volume;
            SummaSpitballMat3     unit_inertia;
        } hull;
    } as;
} SummaSpitballShape;

typedef struct {
    float             mass;
    float             inv_mass;
    SummaSpitballMat3 local_inertia;
    SummaSpitballMat3 local_inv_inertia;
} SummaSpitballMassProps;

/* ── Generational Handles ────────────────────────────────────────────────── */

typedef struct {
    uint32_t index;
    uint32_t generation;
} SummaSpitballBodyId;

typedef struct {
    uint32_t index;
    uint32_t generation;
} SummaSpitballJointId;

#define SUMMA_SPITBALL_INVALID_BODY_ID ((SummaSpitballBodyId){0u, 0u})
#define SUMMA_SPITBALL_INVALID_JOINT_ID ((SummaSpitballJointId){0u, 0u})

inline static bool summa_spitball_body_id_eq(const SummaSpitballBodyId a, const SummaSpitballBodyId b) {
    return a.index == b.index && a.generation == b.generation;
}

inline static bool summa_spitball_joint_id_eq(const SummaSpitballJointId a, const SummaSpitballJointId b) {
    return a.index == b.index && a.generation == b.generation;
}

/* ── Rigid Body & World Descriptors ──────────────────────────────────────── */

typedef enum {
    SUMMA_SPITBALL_BODY_STATIC = 0,
    SUMMA_SPITBALL_BODY_KINEMATIC,
    SUMMA_SPITBALL_BODY_DYNAMIC,
} SummaSpitballBodyType;

enum {
    SUMMA_SPITBALL_LOCK_NONE = 0u,
    SUMMA_SPITBALL_LOCK_X    = 1u << 0u,
    SUMMA_SPITBALL_LOCK_Y    = 1u << 1u,
    SUMMA_SPITBALL_LOCK_Z    = 1u << 2u,
    SUMMA_SPITBALL_LOCK_ALL  = SUMMA_SPITBALL_LOCK_X | SUMMA_SPITBALL_LOCK_Y | SUMMA_SPITBALL_LOCK_Z,
};

typedef struct {
    SummaSpitballBodyType type;
    SummaSpitballShape    shape;
    SummaSpitballVec3     position;
    SummaSpitballQuat     rotation;
    SummaSpitballVec3     linear_velocity;
    SummaSpitballVec3     angular_velocity;
    float                 density;
    float                 mass; /* > 0 overrides density */
    float                 linear_damping;
    float                 angular_damping;
    float                 friction;
    float                 restitution;
    float                 gravity_scale;
    uint8_t               linear_lock_mask;
    uint8_t               angular_lock_mask;
    uint32_t              collision_category;
    uint32_t              collision_mask;
    bool                  is_sensor;
    bool                  can_sleep;
    void*                 user_data;
} SummaSpitballBodyDesc;

typedef struct {
    SummaSpitballVec3 gravity;
    uint32_t          solver_iterations;
    uint32_t          position_iterations;
    uint32_t          substeps;
    bool              allow_sleeping;
    float             sleep_linear_threshold;
    float             sleep_angular_threshold;
    float             sleep_time_threshold;
    float             baumgarte_beta;
    float             penetration_slop;
    float             restitution_threshold;
    float             warm_start_scale;
} SummaSpitballWorldConfig;

/* ── Contacts & Events ───────────────────────────────────────────────────── */

typedef struct {
    SummaSpitballVec3 world_point_a;
    SummaSpitballVec3 world_point_b;
    SummaSpitballVec3 local_anchor_a;
    SummaSpitballVec3 local_anchor_b;
    float             depth;
    float             normal_impulse;
    float             tangent_impulse0;
    float             tangent_impulse1;
    uint32_t          feature_id;
} SummaSpitballContactPoint;

typedef struct {
    SummaSpitballBodyId       body_a;
    SummaSpitballBodyId       body_b;
    SummaSpitballVec3         normal; /* Always points from body_a -> body_b */
    SummaSpitballVec3         t0;
    SummaSpitballVec3         t1;
    uint32_t                  point_count;
    SummaSpitballContactPoint points[SUMMA_SPITBALL_MAX_MANIFOLD_POINTS];
    float                     friction;
    float                     restitution;
    bool                      is_sensor;
} SummaSpitballContactManifold;

typedef enum {
    SUMMA_SPITBALL_EVENT_BEGIN = 0,
    SUMMA_SPITBALL_EVENT_STAY,
    SUMMA_SPITBALL_EVENT_END,
} SummaSpitballContactEventType;

typedef struct {
    SummaSpitballContactEventType type;
    SummaSpitballBodyId           body_a;
    SummaSpitballBodyId           body_b;
    bool                          is_sensor;
    SummaSpitballVec3             normal;
    SummaSpitballVec3             point;
    float                         depth;
} SummaSpitballContactEvent;

/* ── Joints ──────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_SPITBALL_JOINT_POINT = 0,
    SUMMA_SPITBALL_JOINT_DISTANCE,
    SUMMA_SPITBALL_JOINT_SPRING,
    SUMMA_SPITBALL_JOINT_HINGE,
    SUMMA_SPITBALL_JOINT_SLIDER,
} SummaSpitballJointType;

typedef struct {
    SummaSpitballJointType type;
    SummaSpitballBodyId    body_a;
    SummaSpitballBodyId    body_b;
    SummaSpitballVec3      local_anchor_a;
    SummaSpitballVec3      local_anchor_b;
    SummaSpitballVec3      local_axis_a;
    SummaSpitballVec3      local_axis_b;
    bool                   collide_connected;
    float                  rest_length; /* < 0 auto-computes from initial world anchors */
    float                  stiffness;   /* Spring k */
    float                  damping;     /* Spring c */
    bool                   enable_limits;
    float                  lower_limit;
    float                  upper_limit;
    bool                   enable_motor;
    float                  motor_speed;
    float                  max_motor_force; /* Force for slider, torque for hinge */
} SummaSpitballJointDesc;

/* ── Spatial Queries ─────────────────────────────────────────────────────── */

typedef struct {
    uint32_t            category_mask;
    bool                include_sensors;
    SummaSpitballBodyId ignore_body;
} SummaSpitballQueryFilter;

typedef struct {
    SummaSpitballBodyId body_id;
    float               fraction;
    float               distance;
    SummaSpitballVec3   point;
    SummaSpitballVec3   normal;
} SummaSpitballRaycastHit;

typedef struct SummaSpitballWorld_t SummaSpitballWorld;

/* ── Math API ────────────────────────────────────────────────────────────── */

SummaSpitballVec3 summa_spitball_vec3(float x, float y, float z);
SummaSpitballVec3 summa_spitball_vec3_zero(void);
SummaSpitballVec3 summa_spitball_vec3_add(SummaSpitballVec3 a, SummaSpitballVec3 b);
SummaSpitballVec3 summa_spitball_vec3_sub(SummaSpitballVec3 a, SummaSpitballVec3 b);
SummaSpitballVec3 summa_spitball_vec3_neg(SummaSpitballVec3 v);
SummaSpitballVec3 summa_spitball_vec3_scale(SummaSpitballVec3 v, float s);
SummaSpitballVec3 summa_spitball_vec3_mul(SummaSpitballVec3 a, SummaSpitballVec3 b);
float             summa_spitball_vec3_dot(SummaSpitballVec3 a, SummaSpitballVec3 b);
SummaSpitballVec3 summa_spitball_vec3_cross(SummaSpitballVec3 a, SummaSpitballVec3 b);
float             summa_spitball_vec3_length_sq(SummaSpitballVec3 v);
float             summa_spitball_vec3_length(SummaSpitballVec3 v);
float             summa_spitball_vec3_distance(SummaSpitballVec3 a, SummaSpitballVec3 b);
SummaSpitballVec3 summa_spitball_vec3_normalize(SummaSpitballVec3 v);
SummaSpitballVec3 summa_spitball_vec3_min(SummaSpitballVec3 a, SummaSpitballVec3 b);
SummaSpitballVec3 summa_spitball_vec3_max(SummaSpitballVec3 a, SummaSpitballVec3 b);
SummaSpitballVec3 summa_spitball_vec3_abs(SummaSpitballVec3 v);
SummaSpitballVec3 summa_spitball_vec3_lerp(SummaSpitballVec3 a, SummaSpitballVec3 b, float t);
SummaSpitballVec3 summa_spitball_vec3_clamp(SummaSpitballVec3 v, SummaSpitballVec3 lo, SummaSpitballVec3 hi);
void summa_spitball_vec3_orthonormal_basis(SummaSpitballVec3 n, SummaSpitballVec3* out_t0, SummaSpitballVec3* out_t1);

SummaSpitballQuat summa_spitball_quat(float x, float y, float z, float w);
SummaSpitballQuat summa_spitball_quat_identity(void);
SummaSpitballQuat summa_spitball_quat_from_axis_angle(SummaSpitballVec3 axis, float radians);
SummaSpitballQuat summa_spitball_quat_from_euler(float pitch_x, float yaw_y, float roll_z);
SummaSpitballQuat summa_spitball_quat_mul(SummaSpitballQuat a, SummaSpitballQuat b);
SummaSpitballQuat summa_spitball_quat_conjugate(SummaSpitballQuat q);
SummaSpitballQuat summa_spitball_quat_normalize(SummaSpitballQuat q);
SummaSpitballVec3 summa_spitball_quat_rotate_vec3(SummaSpitballQuat q, SummaSpitballVec3 v);
SummaSpitballVec3 summa_spitball_quat_inv_rotate_vec3(SummaSpitballQuat q, SummaSpitballVec3 v);
SummaSpitballMat3 summa_spitball_quat_to_mat3(SummaSpitballQuat q);
SummaSpitballQuat summa_spitball_quat_integrate(SummaSpitballQuat q, SummaSpitballVec3 angular_vel, float dt);

SummaSpitballMat3 summa_spitball_mat3_identity(void);
SummaSpitballMat3 summa_spitball_mat3_zero(void);
SummaSpitballMat3 summa_spitball_mat3_diag(SummaSpitballVec3 d);
SummaSpitballMat3 summa_spitball_mat3_transpose(SummaSpitballMat3 m);
SummaSpitballMat3 summa_spitball_mat3_mul(SummaSpitballMat3 a, SummaSpitballMat3 b);
SummaSpitballVec3 summa_spitball_mat3_mul_vec3(SummaSpitballMat3 m, SummaSpitballVec3 v);
bool              summa_spitball_mat3_inverse(SummaSpitballMat3 m, SummaSpitballMat3* out_inv);

SummaSpitballMat4 summa_spitball_mat4_identity(void);
SummaSpitballMat4 summa_spitball_transform_to_mat4(SummaSpitballTransform xf);
SummaSpitballVec3 summa_spitball_mat4_transform_point(SummaSpitballMat4 m, SummaSpitballVec3 p);
SummaSpitballVec3 summa_spitball_mat4_transform_dir(SummaSpitballMat4 m, SummaSpitballVec3 d);

SummaSpitballTransform summa_spitball_transform_identity(void);
SummaSpitballVec3      summa_spitball_transform_point(SummaSpitballTransform xf, SummaSpitballVec3 local_p);
SummaSpitballVec3      summa_spitball_transform_inv_point(SummaSpitballTransform xf, SummaSpitballVec3 world_p);
SummaSpitballVec3      summa_spitball_transform_dir(SummaSpitballTransform xf, SummaSpitballVec3 local_d);
SummaSpitballVec3      summa_spitball_transform_inv_dir(SummaSpitballTransform xf, SummaSpitballVec3 world_d);
SummaSpitballTransform summa_spitball_transform_mul(SummaSpitballTransform a, SummaSpitballTransform b);

bool              summa_spitball_aabb_overlap(SummaSpitballAabb a, SummaSpitballAabb b);
bool              summa_spitball_aabb_contains(SummaSpitballAabb outer, SummaSpitballAabb inner);
bool              summa_spitball_aabb_contains_point(SummaSpitballAabb aabb, SummaSpitballVec3 point);
SummaSpitballAabb summa_spitball_aabb_union(SummaSpitballAabb a, SummaSpitballAabb b);
SummaSpitballAabb summa_spitball_aabb_expand(SummaSpitballAabb aabb, float margin);
float             summa_spitball_aabb_surface_area(SummaSpitballAabb aabb);
bool              summa_spitball_aabb_raycast(
    SummaSpitballAabb aabb, SummaSpitballVec3 origin, SummaSpitballVec3 inv_dir, float max_distance, float* out_tmin);

/* ── Shapes & Mass API ───────────────────────────────────────────────────── */

SummaSpitballShape summa_spitball_shape_sphere(float radius);
SummaSpitballShape summa_spitball_shape_box(SummaSpitballVec3 half_extents);
SummaSpitballShape summa_spitball_shape_capsule(float radius, float half_height);
SummaSpitballShape summa_spitball_shape_plane(SummaSpitballVec3 normal, float distance);
SummaSpitballShape summa_spitball_shape_convex_hull(const SummaSpitballVec3* vertices, uint32_t count);

SummaSpitballVec3
summa_spitball_shape_support(const SummaSpitballShape* shape, SummaSpitballTransform xf, SummaSpitballVec3 world_dir);
SummaSpitballAabb      summa_spitball_shape_compute_aabb(const SummaSpitballShape* shape, SummaSpitballTransform xf);
SummaSpitballMassProps summa_spitball_shape_compute_mass(const SummaSpitballShape* shape, float density);
SummaSpitballMassProps summa_spitball_shape_compute_mass_explicit(const SummaSpitballShape* shape, float mass);

/* ── World & Body API ────────────────────────────────────────────────────── */

SummaSpitballWorldConfig summa_spitball_world_config_default(void);
SummaSpitballWorld*      summa_spitball_world_create(const SummaSpitballWorldConfig* config);
void                     summa_spitball_world_destroy(SummaSpitballWorld* world);
void                     summa_spitball_world_step(SummaSpitballWorld* world, float dt);
void                     summa_spitball_world_set_gravity(SummaSpitballWorld* world, SummaSpitballVec3 gravity);
SummaSpitballVec3        summa_spitball_world_get_gravity(const SummaSpitballWorld* world);
size_t                   summa_spitball_world_body_count(const SummaSpitballWorld* world);
size_t                   summa_spitball_world_joint_count(const SummaSpitballWorld* world);

SummaSpitballBodyDesc  summa_spitball_body_desc_default(void);
SummaSpitballBodyId    summa_spitball_world_create_body(SummaSpitballWorld* world, const SummaSpitballBodyDesc* desc);
bool                   summa_spitball_world_destroy_body(SummaSpitballWorld* world, SummaSpitballBodyId id);
bool                   summa_spitball_body_is_valid(const SummaSpitballWorld* world, SummaSpitballBodyId id);
SummaSpitballTransform summa_spitball_body_get_transform(const SummaSpitballWorld* world, SummaSpitballBodyId id);
void summa_spitball_body_set_transform(SummaSpitballWorld* world, SummaSpitballBodyId id, SummaSpitballTransform xf);
SummaSpitballVec3 summa_spitball_body_get_position(const SummaSpitballWorld* world, SummaSpitballBodyId id);
void summa_spitball_body_set_position(SummaSpitballWorld* world, SummaSpitballBodyId id, SummaSpitballVec3 pos);
SummaSpitballQuat summa_spitball_body_get_rotation(const SummaSpitballWorld* world, SummaSpitballBodyId id);
void summa_spitball_body_set_rotation(SummaSpitballWorld* world, SummaSpitballBodyId id, SummaSpitballQuat rot);
SummaSpitballVec3 summa_spitball_body_get_linear_velocity(const SummaSpitballWorld* world, SummaSpitballBodyId id);
void summa_spitball_body_set_linear_velocity(SummaSpitballWorld* world, SummaSpitballBodyId id, SummaSpitballVec3 vel);
SummaSpitballVec3 summa_spitball_body_get_angular_velocity(const SummaSpitballWorld* world, SummaSpitballBodyId id);
void              summa_spitball_body_set_angular_velocity(SummaSpitballWorld* world,
                                                           SummaSpitballBodyId id,
                                                           SummaSpitballVec3   ang_vel);
float             summa_spitball_body_get_mass(const SummaSpitballWorld* world, SummaSpitballBodyId id);
float             summa_spitball_body_get_inv_mass(const SummaSpitballWorld* world, SummaSpitballBodyId id);
SummaSpitballBodyType summa_spitball_body_get_type(const SummaSpitballWorld* world, SummaSpitballBodyId id);
void summa_spitball_body_set_type(SummaSpitballWorld* world, SummaSpitballBodyId id, SummaSpitballBodyType type);
SummaSpitballMat4 summa_spitball_body_get_render_matrix(const SummaSpitballWorld* world, SummaSpitballBodyId id);
SummaSpitballAabb summa_spitball_body_get_aabb(const SummaSpitballWorld* world, SummaSpitballBodyId id);
bool              summa_spitball_body_is_sleeping(const SummaSpitballWorld* world, SummaSpitballBodyId id);
void              summa_spitball_body_wake(SummaSpitballWorld* world, SummaSpitballBodyId id);
void              summa_spitball_body_set_sleeping(SummaSpitballWorld* world, SummaSpitballBodyId id, bool sleeping);
void*             summa_spitball_body_get_user_data(const SummaSpitballWorld* world, SummaSpitballBodyId id);
void summa_spitball_body_set_user_data(SummaSpitballWorld* world, SummaSpitballBodyId id, void* user_data);
void summa_spitball_body_set_linear_lock_mask(SummaSpitballWorld* world, SummaSpitballBodyId id, uint8_t mask);
void summa_spitball_body_set_angular_lock_mask(SummaSpitballWorld* world, SummaSpitballBodyId id, uint8_t mask);
void summa_spitball_body_set_collision_filter(SummaSpitballWorld* world,
                                              SummaSpitballBodyId id,
                                              uint32_t            category,
                                              uint32_t            mask);
void summa_spitball_body_set_sensor(SummaSpitballWorld* world, SummaSpitballBodyId id, bool is_sensor);
void summa_spitball_body_set_friction(SummaSpitballWorld* world, SummaSpitballBodyId id, float friction);
void summa_spitball_body_set_restitution(SummaSpitballWorld* world, SummaSpitballBodyId id, float restitution);
void summa_spitball_body_set_damping(SummaSpitballWorld* world,
                                     SummaSpitballBodyId id,
                                     float               linear_damping,
                                     float               angular_damping);
void summa_spitball_body_set_gravity_scale(SummaSpitballWorld* world, SummaSpitballBodyId id, float gravity_scale);
void summa_spitball_body_apply_force(SummaSpitballWorld* world, SummaSpitballBodyId id, SummaSpitballVec3 force);
void summa_spitball_body_apply_force_at_point(SummaSpitballWorld* world,
                                              SummaSpitballBodyId id,
                                              SummaSpitballVec3   force,
                                              SummaSpitballVec3   world_point);
void summa_spitball_body_apply_torque(SummaSpitballWorld* world, SummaSpitballBodyId id, SummaSpitballVec3 torque);
void summa_spitball_body_apply_impulse(SummaSpitballWorld* world, SummaSpitballBodyId id, SummaSpitballVec3 impulse);
void summa_spitball_body_apply_impulse_at_point(SummaSpitballWorld* world,
                                                SummaSpitballBodyId id,
                                                SummaSpitballVec3   impulse,
                                                SummaSpitballVec3   world_point);

/* ── Joints API ──────────────────────────────────────────────────────────── */

SummaSpitballJointDesc summa_spitball_joint_desc_default(SummaSpitballJointType type);
SummaSpitballJointId summa_spitball_world_create_joint(SummaSpitballWorld* world, const SummaSpitballJointDesc* desc);
bool                 summa_spitball_world_destroy_joint(SummaSpitballWorld* world, SummaSpitballJointId id);
bool                 summa_spitball_joint_is_valid(const SummaSpitballWorld* world, SummaSpitballJointId id);
float                summa_spitball_joint_get_hinge_angle(const SummaSpitballWorld* world, SummaSpitballJointId id);
float summa_spitball_joint_get_slider_position(const SummaSpitballWorld* world, SummaSpitballJointId id);

/* ── Spatial Queries & Events API ────────────────────────────────────────── */

SummaSpitballQueryFilter summa_spitball_query_filter_default(void);
bool                     summa_spitball_raycast_closest(const SummaSpitballWorld* world,
                                                        SummaSpitballVec3         origin,
                                                        SummaSpitballVec3         direction,
                                                        float                     max_distance,
                                                        SummaSpitballQueryFilter  filter,
                                                        SummaSpitballRaycastHit*  out_hit);
size_t                   summa_spitball_raycast_all(const SummaSpitballWorld* world,
                                                    SummaSpitballVec3         origin,
                                                    SummaSpitballVec3         direction,
                                                    float                     max_distance,
                                                    SummaSpitballQueryFilter  filter,
                                                    SummaSpitballRaycastHit*  out_hits,
                                                    size_t                    max_hits);
bool                     summa_spitball_sphere_cast(const SummaSpitballWorld* world,
                                                    SummaSpitballVec3         origin,
                                                    float                     radius,
                                                    SummaSpitballVec3         direction,
                                                    float                     max_distance,
                                                    SummaSpitballQueryFilter  filter,
                                                    SummaSpitballRaycastHit*  out_hit);
size_t                   summa_spitball_query_aabb(const SummaSpitballWorld* world,
                                                   SummaSpitballAabb         aabb,
                                                   SummaSpitballQueryFilter  filter,
                                                   SummaSpitballBodyId*      out_bodies,
                                                   size_t                    max_bodies);
size_t                   summa_spitball_overlap_point(const SummaSpitballWorld* world,
                                                      SummaSpitballVec3         point,
                                                      SummaSpitballQueryFilter  filter,
                                                      SummaSpitballBodyId*      out_bodies,
                                                      size_t                    max_bodies);

const SummaSpitballContactEvent*    summa_spitball_world_get_contact_events(const SummaSpitballWorld* world,
                                                                            size_t*                   out_count);
const SummaSpitballContactManifold* summa_spitball_world_get_manifolds(const SummaSpitballWorld* world,
                                                                       size_t*                   out_count);

#endif /* SUMMA_SPITBALL_H */

/* ── Implementation ──────────────────────────────────────────────────────── */
#ifdef SUMMA_SPITBALL_IMPLEMENTATION
#ifndef SUMMA_SPITBALL_IMPLEMENTATION_ONCE
#define SUMMA_SPITBALL_IMPLEMENTATION_ONCE

#include <stdlib.h>
#include <string.h>

#define SUMMA_SPITBALL_EPS 1e-6f
#define SUMMA_SPITBALL_BVH_FAT_MARGIN 0.1f
#define SUMMA_SPITBALL_BVH_NULL_NODE (-1)
#define SUMMA_SPITBALL_EPA_MAX_VERTS 96u
#define SUMMA_SPITBALL_EPA_MAX_FACES 192u
#define SUMMA_SPITBALL_EPA_MAX_ITER 64u
#define SUMMA_SPITBALL_GJK_MAX_ITER 48u

/* ── Checked Allocation & Memory Helpers ─────────────────────────────────── */

static void* summa_spitball__calloc(const size_t count, const size_t elem_size) {
    if (count == 0u || elem_size == 0u) {
        return nullptr;
    }
    if (count > ((size_t)PTRDIFF_MAX) / elem_size) {
        return nullptr;
    }
    return calloc(count, elem_size);
}

static void* summa_spitball__realloc(void* const ptr, const size_t count, const size_t elem_size) {
    if (elem_size == 0u || count == 0u) {
        return nullptr;
    }
    if (count > ((size_t)PTRDIFF_MAX) / elem_size) {
        return nullptr;
    }
    return realloc(ptr, count * elem_size);
}

static float summa_spitball__clampf(const float v, const float lo, const float hi) {
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

static float summa_spitball__safe_sqrtf(const float v) {
    return (v > 0.0f) ? sqrtf(v) : 0.0f;
}

/* ── Math Implementation ─────────────────────────────────────────────────── */

SummaSpitballVec3 summa_spitball_vec3(const float x, const float y, const float z) {
    return (SummaSpitballVec3){.x = x, .y = y, .z = z};
}

SummaSpitballVec3 summa_spitball_vec3_zero(void) {
    return (SummaSpitballVec3){.x = 0.0f, .y = 0.0f, .z = 0.0f};
}

SummaSpitballVec3 summa_spitball_vec3_add(const SummaSpitballVec3 a, const SummaSpitballVec3 b) {
    return (SummaSpitballVec3){.x = a.x + b.x, .y = a.y + b.y, .z = a.z + b.z};
}

SummaSpitballVec3 summa_spitball_vec3_sub(const SummaSpitballVec3 a, const SummaSpitballVec3 b) {
    return (SummaSpitballVec3){.x = a.x - b.x, .y = a.y - b.y, .z = a.z - b.z};
}

SummaSpitballVec3 summa_spitball_vec3_neg(const SummaSpitballVec3 v) {
    return (SummaSpitballVec3){.x = -v.x, .y = -v.y, .z = -v.z};
}

SummaSpitballVec3 summa_spitball_vec3_scale(const SummaSpitballVec3 v, const float s) {
    return (SummaSpitballVec3){.x = v.x * s, .y = v.y * s, .z = v.z * s};
}

SummaSpitballVec3 summa_spitball_vec3_mul(const SummaSpitballVec3 a, const SummaSpitballVec3 b) {
    return (SummaSpitballVec3){.x = a.x * b.x, .y = a.y * b.y, .z = a.z * b.z};
}

float summa_spitball_vec3_dot(const SummaSpitballVec3 a, const SummaSpitballVec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

SummaSpitballVec3 summa_spitball_vec3_cross(const SummaSpitballVec3 a, const SummaSpitballVec3 b) {
    return (SummaSpitballVec3){
        .x = a.y * b.z - a.z * b.y,
        .y = a.z * b.x - a.x * b.z,
        .z = a.x * b.y - a.y * b.x,
    };
}

float summa_spitball_vec3_length_sq(const SummaSpitballVec3 v) {
    return v.x * v.x + v.y * v.y + v.z * v.z;
}

float summa_spitball_vec3_length(const SummaSpitballVec3 v) {
    return summa_spitball__safe_sqrtf(summa_spitball_vec3_length_sq(v));
}

float summa_spitball_vec3_distance(const SummaSpitballVec3 a, const SummaSpitballVec3 b) {
    return summa_spitball_vec3_length(summa_spitball_vec3_sub(a, b));
}

SummaSpitballVec3 summa_spitball_vec3_normalize(const SummaSpitballVec3 v) {
    const float len_sq = summa_spitball_vec3_length_sq(v);
    if (len_sq <= 1e-24f) {
        return summa_spitball_vec3_zero();
    }
    const float inv_len = 1.0f / sqrtf(len_sq);
    return summa_spitball_vec3_scale(v, inv_len);
}

SummaSpitballVec3 summa_spitball_vec3_min(const SummaSpitballVec3 a, const SummaSpitballVec3 b) {
    return (SummaSpitballVec3){
        .x = a.x < b.x ? a.x : b.x,
        .y = a.y < b.y ? a.y : b.y,
        .z = a.z < b.z ? a.z : b.z,
    };
}

SummaSpitballVec3 summa_spitball_vec3_max(const SummaSpitballVec3 a, const SummaSpitballVec3 b) {
    return (SummaSpitballVec3){
        .x = a.x > b.x ? a.x : b.x,
        .y = a.y > b.y ? a.y : b.y,
        .z = a.z > b.z ? a.z : b.z,
    };
}

SummaSpitballVec3 summa_spitball_vec3_abs(const SummaSpitballVec3 v) {
    return (SummaSpitballVec3){.x = fabsf(v.x), .y = fabsf(v.y), .z = fabsf(v.z)};
}

SummaSpitballVec3 summa_spitball_vec3_lerp(const SummaSpitballVec3 a, const SummaSpitballVec3 b, const float t) {
    return (SummaSpitballVec3){
        .x = a.x + (b.x - a.x) * t,
        .y = a.y + (b.y - a.y) * t,
        .z = a.z + (b.z - a.z) * t,
    };
}

SummaSpitballVec3
summa_spitball_vec3_clamp(const SummaSpitballVec3 v, const SummaSpitballVec3 lo, const SummaSpitballVec3 hi) {
    return summa_spitball_vec3_min(summa_spitball_vec3_max(v, lo), hi);
}

void summa_spitball_vec3_orthonormal_basis(const SummaSpitballVec3  n,
                                           SummaSpitballVec3* const out_t0,
                                           SummaSpitballVec3* const out_t1) {
    const SummaSpitballVec3 ref =
        (fabsf(n.x) >= 0.57735f) ? summa_spitball_vec3(0.0f, 1.0f, 0.0f) : summa_spitball_vec3(1.0f, 0.0f, 0.0f);
    const SummaSpitballVec3 t0 = summa_spitball_vec3_normalize(summa_spitball_vec3_cross(n, ref));
    const SummaSpitballVec3 t1 = summa_spitball_vec3_cross(n, t0);
    if (out_t0 != nullptr) {
        *out_t0 = t0;
    }
    if (out_t1 != nullptr) {
        *out_t1 = t1;
    }
}

SummaSpitballQuat summa_spitball_quat(const float x, const float y, const float z, const float w) {
    return (SummaSpitballQuat){.x = x, .y = y, .z = z, .w = w};
}

SummaSpitballQuat summa_spitball_quat_identity(void) {
    return (SummaSpitballQuat){.x = 0.0f, .y = 0.0f, .z = 0.0f, .w = 1.0f};
}

SummaSpitballQuat summa_spitball_quat_from_axis_angle(const SummaSpitballVec3 axis, const float radians) {
    const SummaSpitballVec3 n = summa_spitball_vec3_normalize(axis);
    if (summa_spitball_vec3_length_sq(n) <= 1e-12f) {
        return summa_spitball_quat_identity();
    }
    const float half = 0.5f * radians;
    const float s    = sinf(half);
    return summa_spitball_quat_normalize(summa_spitball_quat(n.x * s, n.y * s, n.z * s, cosf(half)));
}

SummaSpitballQuat summa_spitball_quat_from_euler(const float pitch_x, const float yaw_y, const float roll_z) {
    const SummaSpitballQuat qx = summa_spitball_quat_from_axis_angle(summa_spitball_vec3(1.0f, 0.0f, 0.0f), pitch_x);
    const SummaSpitballQuat qy = summa_spitball_quat_from_axis_angle(summa_spitball_vec3(0.0f, 1.0f, 0.0f), yaw_y);
    const SummaSpitballQuat qz = summa_spitball_quat_from_axis_angle(summa_spitball_vec3(0.0f, 0.0f, 1.0f), roll_z);
    return summa_spitball_quat_normalize(summa_spitball_quat_mul(qz, summa_spitball_quat_mul(qy, qx)));
}

SummaSpitballQuat summa_spitball_quat_mul(const SummaSpitballQuat a, const SummaSpitballQuat b) {
    return (SummaSpitballQuat){
        .x = a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        .y = a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        .z = a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        .w = a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    };
}

SummaSpitballQuat summa_spitball_quat_conjugate(const SummaSpitballQuat q) {
    return (SummaSpitballQuat){.x = -q.x, .y = -q.y, .z = -q.z, .w = q.w};
}

SummaSpitballQuat summa_spitball_quat_normalize(const SummaSpitballQuat q) {
    const float len_sq = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    if (len_sq <= 1e-24f) {
        return summa_spitball_quat_identity();
    }
    const float inv_len = 1.0f / sqrtf(len_sq);
    return (SummaSpitballQuat){
        .x = q.x * inv_len,
        .y = q.y * inv_len,
        .z = q.z * inv_len,
        .w = q.w * inv_len,
    };
}

SummaSpitballVec3 summa_spitball_quat_rotate_vec3(const SummaSpitballQuat q, const SummaSpitballVec3 v) {
    const SummaSpitballVec3 u  = summa_spitball_vec3(q.x, q.y, q.z);
    const SummaSpitballVec3 t  = summa_spitball_vec3_scale(summa_spitball_vec3_cross(u, v), 2.0f);
    const SummaSpitballVec3 qt = summa_spitball_vec3_scale(t, q.w);
    const SummaSpitballVec3 ut = summa_spitball_vec3_cross(u, t);
    return summa_spitball_vec3_add(v, summa_spitball_vec3_add(qt, ut));
}

SummaSpitballVec3 summa_spitball_quat_inv_rotate_vec3(const SummaSpitballQuat q, const SummaSpitballVec3 v) {
    return summa_spitball_quat_rotate_vec3(summa_spitball_quat_conjugate(q), v);
}

SummaSpitballMat3 summa_spitball_quat_to_mat3(const SummaSpitballQuat q) {
    const float xx = q.x * q.x;
    const float yy = q.y * q.y;
    const float zz = q.z * q.z;
    const float xy = q.x * q.y;
    const float xz = q.x * q.z;
    const float yz = q.y * q.z;
    const float wx = q.w * q.x;
    const float wy = q.w * q.y;
    const float wz = q.w * q.z;
    return (SummaSpitballMat3){
        .cols =
            {
                summa_spitball_vec3(1.0f - 2.0f * (yy + zz), 2.0f * (xy + wz), 2.0f * (xz - wy)),
                summa_spitball_vec3(2.0f * (xy - wz), 1.0f - 2.0f * (xx + zz), 2.0f * (yz + wx)),
                summa_spitball_vec3(2.0f * (xz + wy), 2.0f * (yz - wx), 1.0f - 2.0f * (xx + yy)),
            },
    };
}

SummaSpitballQuat
summa_spitball_quat_integrate(const SummaSpitballQuat q, const SummaSpitballVec3 angular_vel, const float dt) {
    const SummaSpitballVec3 theta    = summa_spitball_vec3_scale(angular_vel, dt);
    const float             theta_sq = summa_spitball_vec3_length_sq(theta);
    SummaSpitballQuat       dq       = {};
    if (theta_sq < 1e-8f) {
        dq = summa_spitball_quat(0.5f * theta.x, 0.5f * theta.y, 0.5f * theta.z, 1.0f);
    } else {
        const float theta_len = sqrtf(theta_sq);
        const float half      = 0.5f * theta_len;
        const float s         = sinf(half) / theta_len;
        dq                    = summa_spitball_quat(theta.x * s, theta.y * s, theta.z * s, cosf(half));
    }
    return summa_spitball_quat_normalize(summa_spitball_quat_mul(dq, q));
}

SummaSpitballMat3 summa_spitball_mat3_identity(void) {
    return (SummaSpitballMat3){
        .cols =
            {
                summa_spitball_vec3(1.0f, 0.0f, 0.0f),
                summa_spitball_vec3(0.0f, 1.0f, 0.0f),
                summa_spitball_vec3(0.0f, 0.0f, 1.0f),
            },
    };
}

SummaSpitballMat3 summa_spitball_mat3_zero(void) {
    return (SummaSpitballMat3){};
}

SummaSpitballMat3 summa_spitball_mat3_diag(const SummaSpitballVec3 d) {
    return (SummaSpitballMat3){
        .cols =
            {
                summa_spitball_vec3(d.x, 0.0f, 0.0f),
                summa_spitball_vec3(0.0f, d.y, 0.0f),
                summa_spitball_vec3(0.0f, 0.0f, d.z),
            },
    };
}

SummaSpitballMat3 summa_spitball_mat3_transpose(const SummaSpitballMat3 m) {
    return (SummaSpitballMat3){
        .cols =
            {
                summa_spitball_vec3(m.cols[0].x, m.cols[1].x, m.cols[2].x),
                summa_spitball_vec3(m.cols[0].y, m.cols[1].y, m.cols[2].y),
                summa_spitball_vec3(m.cols[0].z, m.cols[1].z, m.cols[2].z),
            },
    };
}

SummaSpitballMat3 summa_spitball_mat3_mul(const SummaSpitballMat3 a, const SummaSpitballMat3 b) {
    return (SummaSpitballMat3){
        .cols =
            {
                summa_spitball_mat3_mul_vec3(a, b.cols[0]),
                summa_spitball_mat3_mul_vec3(a, b.cols[1]),
                summa_spitball_mat3_mul_vec3(a, b.cols[2]),
            },
    };
}

SummaSpitballVec3 summa_spitball_mat3_mul_vec3(const SummaSpitballMat3 m, const SummaSpitballVec3 v) {
    return (SummaSpitballVec3){
        .x = m.cols[0].x * v.x + m.cols[1].x * v.y + m.cols[2].x * v.z,
        .y = m.cols[0].y * v.x + m.cols[1].y * v.y + m.cols[2].y * v.z,
        .z = m.cols[0].z * v.x + m.cols[1].z * v.y + m.cols[2].z * v.z,
    };
}

bool summa_spitball_mat3_inverse(const SummaSpitballMat3 m, SummaSpitballMat3* const out_inv) {
    const SummaSpitballVec3 c01 = summa_spitball_vec3_cross(m.cols[1], m.cols[2]);
    const SummaSpitballVec3 c12 = summa_spitball_vec3_cross(m.cols[2], m.cols[0]);
    const SummaSpitballVec3 c20 = summa_spitball_vec3_cross(m.cols[0], m.cols[1]);
    const float             det = summa_spitball_vec3_dot(m.cols[0], c01);
    if (fabsf(det) <= 1e-18f) {
        if (out_inv != nullptr) {
            *out_inv = summa_spitball_mat3_zero();
        }
        return false;
    }
    const float inv_det = 1.0f / det;
    if (out_inv != nullptr) {
        *out_inv = summa_spitball_mat3_transpose((SummaSpitballMat3){
            .cols =
                {
                    summa_spitball_vec3_scale(c01, inv_det),
                    summa_spitball_vec3_scale(c12, inv_det),
                    summa_spitball_vec3_scale(c20, inv_det),
                },
        });
    }
    return true;
}

SummaSpitballMat4 summa_spitball_mat4_identity(void) {
    SummaSpitballMat4 out = {};
    out.m[0]              = 1.0f;
    out.m[5]              = 1.0f;
    out.m[10]             = 1.0f;
    out.m[15]             = 1.0f;
    return out;
}

SummaSpitballMat4 summa_spitball_transform_to_mat4(const SummaSpitballTransform xf) {
    const SummaSpitballMat3 r   = summa_spitball_quat_to_mat3(summa_spitball_quat_normalize(xf.rotation));
    SummaSpitballMat4       out = {};
    out.m[0]                    = r.cols[0].x;
    out.m[1]                    = r.cols[0].y;
    out.m[2]                    = r.cols[0].z;
    out.m[3]                    = 0.0f;
    out.m[4]                    = r.cols[1].x;
    out.m[5]                    = r.cols[1].y;
    out.m[6]                    = r.cols[1].z;
    out.m[7]                    = 0.0f;
    out.m[8]                    = r.cols[2].x;
    out.m[9]                    = r.cols[2].y;
    out.m[10]                   = r.cols[2].z;
    out.m[11]                   = 0.0f;
    out.m[12]                   = xf.position.x;
    out.m[13]                   = xf.position.y;
    out.m[14]                   = xf.position.z;
    out.m[15]                   = 1.0f;
    return out;
}

SummaSpitballVec3 summa_spitball_mat4_transform_point(const SummaSpitballMat4 m, const SummaSpitballVec3 p) {
    return (SummaSpitballVec3){
        .x = m.m[0] * p.x + m.m[4] * p.y + m.m[8] * p.z + m.m[12],
        .y = m.m[1] * p.x + m.m[5] * p.y + m.m[9] * p.z + m.m[13],
        .z = m.m[2] * p.x + m.m[6] * p.y + m.m[10] * p.z + m.m[14],
    };
}

SummaSpitballVec3 summa_spitball_mat4_transform_dir(const SummaSpitballMat4 m, const SummaSpitballVec3 d) {
    return (SummaSpitballVec3){
        .x = m.m[0] * d.x + m.m[4] * d.y + m.m[8] * d.z,
        .y = m.m[1] * d.x + m.m[5] * d.y + m.m[9] * d.z,
        .z = m.m[2] * d.x + m.m[6] * d.y + m.m[10] * d.z,
    };
}

SummaSpitballTransform summa_spitball_transform_identity(void) {
    return (SummaSpitballTransform){
        .position = summa_spitball_vec3_zero(),
        .rotation = summa_spitball_quat_identity(),
    };
}

SummaSpitballVec3 summa_spitball_transform_point(const SummaSpitballTransform xf, const SummaSpitballVec3 local_p) {
    return summa_spitball_vec3_add(xf.position, summa_spitball_quat_rotate_vec3(xf.rotation, local_p));
}

SummaSpitballVec3 summa_spitball_transform_inv_point(const SummaSpitballTransform xf,
                                                     const SummaSpitballVec3      world_p) {
    return summa_spitball_quat_inv_rotate_vec3(xf.rotation, summa_spitball_vec3_sub(world_p, xf.position));
}

SummaSpitballVec3 summa_spitball_transform_dir(const SummaSpitballTransform xf, const SummaSpitballVec3 local_d) {
    return summa_spitball_quat_rotate_vec3(xf.rotation, local_d);
}

SummaSpitballVec3 summa_spitball_transform_inv_dir(const SummaSpitballTransform xf, const SummaSpitballVec3 world_d) {
    return summa_spitball_quat_inv_rotate_vec3(xf.rotation, world_d);
}

SummaSpitballTransform summa_spitball_transform_mul(const SummaSpitballTransform a, const SummaSpitballTransform b) {
    return (SummaSpitballTransform){
        .position = summa_spitball_transform_point(a, b.position),
        .rotation = summa_spitball_quat_normalize(summa_spitball_quat_mul(a.rotation, b.rotation)),
    };
}

bool summa_spitball_aabb_overlap(const SummaSpitballAabb a, const SummaSpitballAabb b) {
    return (a.min.x <= b.max.x && a.max.x >= b.min.x) && (a.min.y <= b.max.y && a.max.y >= b.min.y) &&
           (a.min.z <= b.max.z && a.max.z >= b.min.z);
}

bool summa_spitball_aabb_contains(const SummaSpitballAabb outer, const SummaSpitballAabb inner) {
    return (outer.min.x <= inner.min.x && outer.max.x >= inner.max.x) &&
           (outer.min.y <= inner.min.y && outer.max.y >= inner.max.y) &&
           (outer.min.z <= inner.min.z && outer.max.z >= inner.max.z);
}

bool summa_spitball_aabb_contains_point(const SummaSpitballAabb aabb, const SummaSpitballVec3 point) {
    return (point.x >= aabb.min.x && point.x <= aabb.max.x) && (point.y >= aabb.min.y && point.y <= aabb.max.y) &&
           (point.z >= aabb.min.z && point.z <= aabb.max.z);
}

SummaSpitballAabb summa_spitball_aabb_union(const SummaSpitballAabb a, const SummaSpitballAabb b) {
    return (SummaSpitballAabb){
        .min = summa_spitball_vec3_min(a.min, b.min),
        .max = summa_spitball_vec3_max(a.max, b.max),
    };
}

SummaSpitballAabb summa_spitball_aabb_expand(const SummaSpitballAabb aabb, const float margin) {
    const SummaSpitballVec3 m = summa_spitball_vec3(margin, margin, margin);
    return (SummaSpitballAabb){
        .min = summa_spitball_vec3_sub(aabb.min, m),
        .max = summa_spitball_vec3_add(aabb.max, m),
    };
}

float summa_spitball_aabb_surface_area(const SummaSpitballAabb aabb) {
    const SummaSpitballVec3 d = summa_spitball_vec3_sub(aabb.max, aabb.min);
    return 2.0f * (d.x * d.y + d.y * d.z + d.z * d.x);
}

bool summa_spitball_aabb_raycast(const SummaSpitballAabb aabb,
                                 const SummaSpitballVec3 origin,
                                 const SummaSpitballVec3 inv_dir,
                                 const float             max_distance,
                                 float* const            out_tmin) {
    float tmin = 0.0f;
    float tmax = max_distance;

    const float o[3]    = {origin.x, origin.y, origin.z};
    const float idir[3] = {inv_dir.x, inv_dir.y, inv_dir.z};
    const float bmin[3] = {aabb.min.x, aabb.min.y, aabb.min.z};
    const float bmax[3] = {aabb.max.x, aabb.max.y, aabb.max.z};

    for (uint32_t i = 0u; i < 3u; i++) {
        if (!isfinite(idir[i])) {
            if (o[i] < bmin[i] || o[i] > bmax[i]) {
                return false;
            }
        } else {
            float t1 = (bmin[i] - o[i]) * idir[i];
            float t2 = (bmax[i] - o[i]) * idir[i];
            if (t1 > t2) {
                const float tmp = t1;
                t1              = t2;
                t2              = tmp;
            }
            if (t1 > tmin) {
                tmin = t1;
            }
            if (t2 < tmax) {
                tmax = t2;
            }
            if (tmin > tmax) {
                return false;
            }
        }
    }

    if (out_tmin != nullptr) {
        *out_tmin = tmin;
    }
    return true;
}

/* ── Convex Hull Builder & Shapes Implementation ─────────────────────────── */

static SummaSpitballMat3 summa_spitball__box_unit_inertia(const SummaSpitballVec3 he) {
    const float x2 = he.x * he.x;
    const float y2 = he.y * he.y;
    const float z2 = he.z * he.z;
    const float c  = 1.0f / 3.0f;
    return summa_spitball_mat3_diag(summa_spitball_vec3(c * (y2 + z2), c * (x2 + z2), c * (x2 + y2)));
}

static bool summa_spitball__build_convex_hull_topology(SummaSpitballShape* const shape) {
    typedef struct {
        uint8_t           v0;
        uint8_t           v1;
        uint8_t           v2;
        SummaSpitballVec3 normal;
        bool              alive;
    } TempFace;

    typedef struct {
        uint8_t a;
        uint8_t b;
    } TempEdge;

    const uint32_t n = shape->as.hull.vertex_count;
    if (n < 4u) {
        return false;
    }

    const SummaSpitballVec3* v = shape->as.hull.vertices;

    /* Pick extreme vertex pair for initial segment. */
    uint32_t min_idx[3] = {0u, 0u, 0u};
    uint32_t max_idx[3] = {0u, 0u, 0u};
    for (uint32_t i = 1u; i < n; i++) {
        if (v[i].x < v[min_idx[0]].x) {
            min_idx[0] = i;
        }
        if (v[i].x > v[max_idx[0]].x) {
            max_idx[0] = i;
        }
        if (v[i].y < v[min_idx[1]].y) {
            min_idx[1] = i;
        }
        if (v[i].y > v[max_idx[1]].y) {
            max_idx[1] = i;
        }
        if (v[i].z < v[min_idx[2]].z) {
            min_idx[2] = i;
        }
        if (v[i].z > v[max_idx[2]].z) {
            max_idx[2] = i;
        }
    }

    uint32_t i0      = 0u;
    uint32_t i1      = 0u;
    float    best_d2 = -1.0f;
    for (uint32_t a = 0u; a < 3u; a++) {
        const float d2 = summa_spitball_vec3_length_sq(summa_spitball_vec3_sub(v[max_idx[a]], v[min_idx[a]]));
        if (d2 > best_d2) {
            best_d2 = d2;
            i0      = min_idx[a];
            i1      = max_idx[a];
        }
    }
    if (best_d2 <= 1e-10f || i0 == i1) {
        return false;
    }

    const float             scale   = sqrtf(best_d2);
    const SummaSpitballVec3 seg_dir = summa_spitball_vec3_normalize(summa_spitball_vec3_sub(v[i1], v[i0]));

    /* Third vertex maximizing perpendicular distance to line (i0, i1). */
    uint32_t i2        = 0u;
    float    best_tri2 = -1.0f;
    for (uint32_t i = 0u; i < n; i++) {
        if (i == i0 || i == i1) {
            continue;
        }
        const SummaSpitballVec3 cr = summa_spitball_vec3_cross(summa_spitball_vec3_sub(v[i], v[i0]), seg_dir);
        const float             c2 = summa_spitball_vec3_length_sq(cr);
        if (c2 > best_tri2) {
            best_tri2 = c2;
            i2        = i;
        }
    }
    if (best_tri2 <= 1e-10f * best_d2) {
        return false;
    }

    const SummaSpitballVec3 base_n = summa_spitball_vec3_normalize(
        summa_spitball_vec3_cross(summa_spitball_vec3_sub(v[i1], v[i0]), summa_spitball_vec3_sub(v[i2], v[i0])));

    /* Fourth vertex maximizing distance to triangle (i0, i1, i2). */
    uint32_t i3        = 0u;
    float    best_dist = -1.0f;
    for (uint32_t i = 0u; i < n; i++) {
        if (i == i0 || i == i1 || i == i2) {
            continue;
        }
        const float d = fabsf(summa_spitball_vec3_dot(summa_spitball_vec3_sub(v[i], v[i0]), base_n));
        if (d > best_dist) {
            best_dist = d;
            i3        = i;
        }
    }
    if (best_dist <= 1e-5f * scale) {
        return false;
    }

    const SummaSpitballVec3 interior = summa_spitball_vec3_scale(
        summa_spitball_vec3_add(summa_spitball_vec3_add(v[i0], v[i1]), summa_spitball_vec3_add(v[i2], v[i3])), 0.25f);

    TempFace faces[256] = {};
    uint32_t face_count = 0u;

    const uint8_t tet[4][3] = {
        {(uint8_t)i0, (uint8_t)i1, (uint8_t)i2},
        {(uint8_t)i0, (uint8_t)i2, (uint8_t)i3},
        {(uint8_t)i0, (uint8_t)i3, (uint8_t)i1},
        {(uint8_t)i1, (uint8_t)i3, (uint8_t)i2},
    };
    for (uint32_t f = 0u; f < 4u; f++) {
        uint8_t           a  = tet[f][0];
        uint8_t           b  = tet[f][1];
        uint8_t           c  = tet[f][2];
        SummaSpitballVec3 fn = summa_spitball_vec3_normalize(
            summa_spitball_vec3_cross(summa_spitball_vec3_sub(v[b], v[a]), summa_spitball_vec3_sub(v[c], v[a])));
        if (summa_spitball_vec3_dot(fn, summa_spitball_vec3_sub(v[a], interior)) < 0.0f) {
            const uint8_t tmp = b;
            b                 = c;
            c                 = tmp;
            fn                = summa_spitball_vec3_neg(fn);
        }
        faces[face_count++] = (TempFace){.v0 = a, .v1 = b, .v2 = c, .normal = fn, .alive = true};
    }

    const float vis_eps = 1e-5f * scale;
    for (uint32_t k = 0u; k < n; k++) {
        if (k == i0 || k == i1 || k == i2 || k == i3) {
            continue;
        }
        bool any_visible = false;
        bool vis[256]    = {};
        for (uint32_t f = 0u; f < face_count; f++) {
            if (!faces[f].alive) {
                continue;
            }
            const float d = summa_spitball_vec3_dot(summa_spitball_vec3_sub(v[k], v[faces[f].v0]), faces[f].normal);
            if (d > vis_eps) {
                vis[f]      = true;
                any_visible = true;
            }
        }
        if (!any_visible) {
            continue;
        }

        TempEdge horizon[256] = {};
        uint32_t horiz_count  = 0u;
        for (uint32_t f = 0u; f < face_count; f++) {
            if (!vis[f]) {
                continue;
            }
            const uint8_t e[3][2] = {
                {faces[f].v0, faces[f].v1},
                {faces[f].v1, faces[f].v2},
                {faces[f].v2, faces[f].v0},
            };
            for (uint32_t ei = 0u; ei < 3u; ei++) {
                const uint8_t ea      = e[ei][0];
                const uint8_t eb      = e[ei][1];
                bool          matched = false;
                for (uint32_t hi = 0u; hi < horiz_count; hi++) {
                    if (horizon[hi].a == eb && horizon[hi].b == ea) {
                        horizon[hi] = horizon[--horiz_count];
                        matched     = true;
                        break;
                    }
                }
                if (!matched && horiz_count < 256u) {
                    horizon[horiz_count++] = (TempEdge){.a = ea, .b = eb};
                }
            }
            faces[f].alive = false;
        }

        /* Compact dead faces so face_count stays <= 256. */
        uint32_t write_idx = 0u;
        for (uint32_t f = 0u; f < face_count; f++) {
            if (faces[f].alive) {
                faces[write_idx++] = faces[f];
            }
        }
        face_count = write_idx;

        for (uint32_t hi = 0u; hi < horiz_count; hi++) {
            if (face_count >= 256u) {
                break;
            }
            uint8_t                 a = horizon[hi].a;
            uint8_t                 b = horizon[hi].b;
            const uint8_t           c = (uint8_t)k;
            const SummaSpitballVec3 cr =
                summa_spitball_vec3_cross(summa_spitball_vec3_sub(v[b], v[a]), summa_spitball_vec3_sub(v[c], v[a]));
            if (summa_spitball_vec3_length_sq(cr) <= 1e-20f) {
                continue;
            }
            SummaSpitballVec3 fn = summa_spitball_vec3_normalize(cr);
            if (summa_spitball_vec3_dot(fn, summa_spitball_vec3_sub(v[a], interior)) < 0.0f) {
                const uint8_t tmp = a;
                a                 = b;
                b                 = tmp;
                fn                = summa_spitball_vec3_neg(fn);
            }
            faces[face_count++] = (TempFace){.v0 = a, .v1 = b, .v2 = c, .normal = fn, .alive = true};
        }
    }

    uint32_t out_faces = 0u;
    for (uint32_t f = 0u; f < face_count && out_faces < SUMMA_SPITBALL_MAX_HULL_FACES; f++) {
        if (!faces[f].alive) {
            continue;
        }
        shape->as.hull.faces[out_faces++] = (SummaSpitballHullFace){
            .v0     = faces[f].v0,
            .v1     = faces[f].v1,
            .v2     = faces[f].v2,
            .normal = faces[f].normal,
        };
    }
    shape->as.hull.face_count = out_faces;
    if (out_faces < 4u) {
        return false;
    }

    /* Exact volume & volume-weighted centroid relative to interior point. */
    double vol6 = 0.0;
    double cx   = 0.0;
    double cy   = 0.0;
    double cz   = 0.0;
    for (uint32_t f = 0u; f < out_faces; f++) {
        const SummaSpitballHullFace hf  = shape->as.hull.faces[f];
        const SummaSpitballVec3     a   = summa_spitball_vec3_sub(v[hf.v0], interior);
        const SummaSpitballVec3     b   = summa_spitball_vec3_sub(v[hf.v1], interior);
        const SummaSpitballVec3     c   = summa_spitball_vec3_sub(v[hf.v2], interior);
        const double                det = (double)a.x * ((double)b.y * c.z - (double)b.z * c.y) +
                                          (double)a.y * ((double)b.z * c.x - (double)b.x * c.z) +
                                          (double)a.z * ((double)b.x * c.y - (double)b.y * c.x);
        vol6 += det;
        cx += det * ((double)a.x + b.x + c.x) * 0.25;
        cy += det * ((double)a.y + b.y + c.y) * 0.25;
        cz += det * ((double)a.z + b.z + c.z) * 0.25;
    }

    if (vol6 <= 1e-12) {
        return false;
    }

    const SummaSpitballVec3 centroid = summa_spitball_vec3(
        interior.x + (float)(cx / vol6), interior.y + (float)(cy / vol6), interior.z + (float)(cz / vol6));
    shape->as.hull.centroid = centroid;
    shape->as.hull.volume   = (float)(vol6 / 6.0);

    /* Exact mass-1 covariance tensor about centroid. */
    double cxx = 0.0;
    double cyy = 0.0;
    double czz = 0.0;
    double cxy = 0.0;
    double cxz = 0.0;
    double cyz = 0.0;
    for (uint32_t f = 0u; f < out_faces; f++) {
        const SummaSpitballHullFace hf  = shape->as.hull.faces[f];
        const SummaSpitballVec3     p   = summa_spitball_vec3_sub(v[hf.v0], centroid);
        const SummaSpitballVec3     q   = summa_spitball_vec3_sub(v[hf.v1], centroid);
        const SummaSpitballVec3     r   = summa_spitball_vec3_sub(v[hf.v2], centroid);
        const double                det = (double)p.x * ((double)q.y * r.z - (double)q.z * r.y) +
                                          (double)p.y * ((double)q.z * r.x - (double)q.x * r.z) +
                                          (double)p.z * ((double)q.x * r.y - (double)q.y * r.x);
        const double                w   = det / (20.0 * vol6); /* det / (120 * V) = det / (20 * 6V) */

        cxx += w * (2.0 * ((double)p.x * p.x + (double)q.x * q.x + (double)r.x * r.x) +
                    2.0 * ((double)p.x * q.x + (double)q.x * r.x + (double)r.x * p.x));
        cyy += w * (2.0 * ((double)p.y * p.y + (double)q.y * q.y + (double)r.y * r.y) +
                    2.0 * ((double)p.y * q.y + (double)q.y * r.y + (double)r.y * p.y));
        czz += w * (2.0 * ((double)p.z * p.z + (double)q.z * q.z + (double)r.z * r.z) +
                    2.0 * ((double)p.z * q.z + (double)q.z * r.z + (double)r.z * p.z));
        cxy += w * (2.0 * ((double)p.x * p.y + (double)q.x * q.y + (double)r.x * r.y) + (double)p.x * q.y +
                    (double)q.x * p.y + (double)q.x * r.y + (double)r.x * q.y + (double)r.x * p.y + (double)p.x * r.y);
        cxz += w * (2.0 * ((double)p.x * p.z + (double)q.x * q.z + (double)r.x * r.z) + (double)p.x * q.z +
                    (double)q.x * p.z + (double)q.x * r.z + (double)r.x * q.z + (double)r.x * p.z + (double)p.x * r.z);
        cyz += w * (2.0 * ((double)p.y * p.z + (double)q.y * q.z + (double)r.y * r.z) + (double)p.y * q.z +
                    (double)q.y * p.z + (double)q.y * r.z + (double)r.y * q.z + (double)r.y * p.z + (double)p.y * r.z);
    }

    const float ixx = (float)(cyy + czz);
    const float iyy = (float)(cxx + czz);
    const float izz = (float)(cxx + cyy);
    const float ixy = (float)(-cxy);
    const float ixz = (float)(-cxz);
    const float iyz = (float)(-cyz);

    shape->as.hull.unit_inertia = (SummaSpitballMat3){
        .cols =
            {
                summa_spitball_vec3(fmaxf(ixx, 1e-6f), ixy, ixz),
                summa_spitball_vec3(ixy, fmaxf(iyy, 1e-6f), iyz),
                summa_spitball_vec3(ixz, iyz, fmaxf(izz, 1e-6f)),
            },
    };
    return true;
}

SummaSpitballShape summa_spitball_shape_sphere(const float radius) {
    SummaSpitballShape s = {};
    s.type               = SUMMA_SPITBALL_SHAPE_SPHERE;
    s.as.sphere.radius   = (radius > 1e-5f) ? radius : 1e-5f;
    return s;
}

SummaSpitballShape summa_spitball_shape_box(const SummaSpitballVec3 half_extents) {
    SummaSpitballShape s    = {};
    s.type                  = SUMMA_SPITBALL_SHAPE_BOX;
    s.as.box.half_extents.x = (half_extents.x > 1e-5f) ? half_extents.x : 1e-5f;
    s.as.box.half_extents.y = (half_extents.y > 1e-5f) ? half_extents.y : 1e-5f;
    s.as.box.half_extents.z = (half_extents.z > 1e-5f) ? half_extents.z : 1e-5f;
    return s;
}

SummaSpitballShape summa_spitball_shape_capsule(const float radius, const float half_height) {
    SummaSpitballShape s     = {};
    s.type                   = SUMMA_SPITBALL_SHAPE_CAPSULE;
    s.as.capsule.radius      = (radius > 1e-5f) ? radius : 1e-5f;
    s.as.capsule.half_height = (half_height >= 0.0f) ? half_height : 0.0f;
    return s;
}

SummaSpitballShape summa_spitball_shape_plane(const SummaSpitballVec3 normal, const float distance) {
    SummaSpitballShape s = {};
    s.type               = SUMMA_SPITBALL_SHAPE_PLANE;
    SummaSpitballVec3 n  = summa_spitball_vec3_normalize(normal);
    if (summa_spitball_vec3_length_sq(n) <= 1e-12f) {
        n = summa_spitball_vec3(0.0f, 1.0f, 0.0f);
    }
    s.as.plane.normal   = n;
    s.as.plane.distance = distance;
    return s;
}

SummaSpitballShape summa_spitball_shape_convex_hull(const SummaSpitballVec3* const vertices, const uint32_t count) {
    SummaSpitballShape s = {};
    s.type               = SUMMA_SPITBALL_SHAPE_CONVEX_HULL;
    if (vertices == nullptr || count == 0u) {
        s.as.hull.vertices[0]   = summa_spitball_vec3_zero();
        s.as.hull.vertex_count  = 1u;
        s.as.hull.local_extents = summa_spitball_vec3(1e-3f, 1e-3f, 1e-3f);
        s.as.hull.unit_inertia  = summa_spitball_mat3_diag(summa_spitball_vec3(1e-3f, 1e-3f, 1e-3f));
        return s;
    }

    uint32_t unique_count = 0u;
    for (uint32_t i = 0u; i < count && unique_count < SUMMA_SPITBALL_MAX_HULL_VERTICES; i++) {
        bool dup = false;
        for (uint32_t j = 0u; j < unique_count; j++) {
            if (summa_spitball_vec3_length_sq(summa_spitball_vec3_sub(vertices[i], s.as.hull.vertices[j])) < 1e-10f) {
                dup = true;
                break;
            }
        }
        if (!dup) {
            s.as.hull.vertices[unique_count++] = vertices[i];
        }
    }
    if (unique_count == 0u) {
        s.as.hull.vertices[0] = vertices[0];
        unique_count          = 1u;
    }
    s.as.hull.vertex_count = unique_count;

    SummaSpitballVec3 vmin = s.as.hull.vertices[0];
    SummaSpitballVec3 vmax = s.as.hull.vertices[0];
    SummaSpitballVec3 avg  = summa_spitball_vec3_zero();
    float             r2   = 0.0f;
    for (uint32_t i = 0u; i < unique_count; i++) {
        const SummaSpitballVec3 p = s.as.hull.vertices[i];
        vmin                      = summa_spitball_vec3_min(vmin, p);
        vmax                      = summa_spitball_vec3_max(vmax, p);
        avg                       = summa_spitball_vec3_add(avg, p);
        const float d2            = summa_spitball_vec3_length_sq(p);
        if (d2 > r2) {
            r2 = d2;
        }
    }
    avg                       = summa_spitball_vec3_scale(avg, 1.0f / (float)unique_count);
    s.as.hull.bounding_radius = sqrtf(r2);
    s.as.hull.local_extents   = summa_spitball_vec3_scale(summa_spitball_vec3_sub(vmax, vmin), 0.5f);
    s.as.hull.local_extents.x = fmaxf(s.as.hull.local_extents.x, 1e-4f);
    s.as.hull.local_extents.y = fmaxf(s.as.hull.local_extents.y, 1e-4f);
    s.as.hull.local_extents.z = fmaxf(s.as.hull.local_extents.z, 1e-4f);
    s.as.hull.centroid        = avg;
    s.as.hull.volume       = 8.0f * s.as.hull.local_extents.x * s.as.hull.local_extents.y * s.as.hull.local_extents.z;
    s.as.hull.unit_inertia = summa_spitball__box_unit_inertia(s.as.hull.local_extents);

    summa_spitball__build_convex_hull_topology(&s);
    return s;
}

SummaSpitballVec3 summa_spitball_shape_support(const SummaSpitballShape* const shape,
                                               const SummaSpitballTransform    xf,
                                               const SummaSpitballVec3         world_dir) {
    if (shape == nullptr) {
        return xf.position;
    }
    SummaSpitballVec3 dir = summa_spitball_vec3_normalize(world_dir);
    if (summa_spitball_vec3_length_sq(dir) <= 1e-12f) {
        dir = summa_spitball_vec3(0.0f, 1.0f, 0.0f);
    }

    switch (shape->type) {
    case SUMMA_SPITBALL_SHAPE_SPHERE:
        return summa_spitball_vec3_add(xf.position, summa_spitball_vec3_scale(dir, shape->as.sphere.radius));
    case SUMMA_SPITBALL_SHAPE_BOX: {
        const SummaSpitballVec3 local_d = summa_spitball_transform_inv_dir(xf, dir);
        const SummaSpitballVec3 he      = shape->as.box.half_extents;
        const SummaSpitballVec3 local_s = summa_spitball_vec3((local_d.x >= 0.0f) ? he.x : -he.x,
                                                              (local_d.y >= 0.0f) ? he.y : -he.y,
                                                              (local_d.z >= 0.0f) ? he.z : -he.z);
        return summa_spitball_transform_point(xf, local_s);
    }
    case SUMMA_SPITBALL_SHAPE_CAPSULE: {
        const SummaSpitballVec3 local_d = summa_spitball_transform_inv_dir(xf, dir);
        const float             hh      = shape->as.capsule.half_height;
        const SummaSpitballVec3 end_pt  = summa_spitball_vec3(0.0f, (local_d.y >= 0.0f) ? hh : -hh, 0.0f);
        const SummaSpitballVec3 local_s =
            summa_spitball_vec3_add(end_pt, summa_spitball_vec3_scale(local_d, shape->as.capsule.radius));
        return summa_spitball_transform_point(xf, local_s);
    }
    case SUMMA_SPITBALL_SHAPE_CONVEX_HULL: {
        const SummaSpitballVec3 local_d = summa_spitball_transform_inv_dir(xf, dir);
        uint32_t                best_i  = 0u;
        float                   best_d  = summa_spitball_vec3_dot(shape->as.hull.vertices[0], local_d);
        for (uint32_t i = 1u; i < shape->as.hull.vertex_count; i++) {
            const float d = summa_spitball_vec3_dot(shape->as.hull.vertices[i], local_d);
            if (d > best_d) {
                best_d = d;
                best_i = i;
            }
        }
        return summa_spitball_transform_point(xf, shape->as.hull.vertices[best_i]);
    }
    case SUMMA_SPITBALL_SHAPE_PLANE:
    default:
        return xf.position;
    }
}

SummaSpitballAabb summa_spitball_shape_compute_aabb(const SummaSpitballShape* const shape,
                                                    const SummaSpitballTransform    xf) {
    if (shape == nullptr) {
        return (SummaSpitballAabb){.min = xf.position, .max = xf.position};
    }

    switch (shape->type) {
    case SUMMA_SPITBALL_SHAPE_SPHERE: {
        const float             r = shape->as.sphere.radius;
        const SummaSpitballVec3 e = summa_spitball_vec3(r, r, r);
        return (SummaSpitballAabb){
            .min = summa_spitball_vec3_sub(xf.position, e),
            .max = summa_spitball_vec3_add(xf.position, e),
        };
    }
    case SUMMA_SPITBALL_SHAPE_BOX: {
        const SummaSpitballMat3 m  = summa_spitball_quat_to_mat3(xf.rotation);
        const SummaSpitballVec3 he = shape->as.box.half_extents;
        const SummaSpitballVec3 ex =
            summa_spitball_vec3(fabsf(m.cols[0].x) * he.x + fabsf(m.cols[1].x) * he.y + fabsf(m.cols[2].x) * he.z,
                                fabsf(m.cols[0].y) * he.x + fabsf(m.cols[1].y) * he.y + fabsf(m.cols[2].y) * he.z,
                                fabsf(m.cols[0].z) * he.x + fabsf(m.cols[1].z) * he.y + fabsf(m.cols[2].z) * he.z);
        return (SummaSpitballAabb){
            .min = summa_spitball_vec3_sub(xf.position, ex),
            .max = summa_spitball_vec3_add(xf.position, ex),
        };
    }
    case SUMMA_SPITBALL_SHAPE_CAPSULE: {
        const SummaSpitballVec3 axis_y = summa_spitball_quat_rotate_vec3(
            xf.rotation, summa_spitball_vec3(0.0f, shape->as.capsule.half_height, 0.0f));
        const SummaSpitballVec3 a   = summa_spitball_vec3_sub(xf.position, axis_y);
        const SummaSpitballVec3 b   = summa_spitball_vec3_add(xf.position, axis_y);
        const float             r   = shape->as.capsule.radius;
        const SummaSpitballVec3 pad = summa_spitball_vec3(r, r, r);
        return (SummaSpitballAabb){
            .min = summa_spitball_vec3_sub(summa_spitball_vec3_min(a, b), pad),
            .max = summa_spitball_vec3_add(summa_spitball_vec3_max(a, b), pad),
        };
    }
    case SUMMA_SPITBALL_SHAPE_CONVEX_HULL: {
        SummaSpitballVec3 p0   = summa_spitball_transform_point(xf, shape->as.hull.vertices[0]);
        SummaSpitballVec3 bmin = p0;
        SummaSpitballVec3 bmax = p0;
        for (uint32_t i = 1u; i < shape->as.hull.vertex_count; i++) {
            const SummaSpitballVec3 p = summa_spitball_transform_point(xf, shape->as.hull.vertices[i]);
            bmin                      = summa_spitball_vec3_min(bmin, p);
            bmax                      = summa_spitball_vec3_max(bmax, p);
        }
        return (SummaSpitballAabb){.min = bmin, .max = bmax};
    }
    case SUMMA_SPITBALL_SHAPE_PLANE:
    default: {
        const SummaSpitballVec3 big = summa_spitball_vec3(1e5f, 1e5f, 1e5f);
        return (SummaSpitballAabb){
            .min = summa_spitball_vec3_neg(big),
            .max = big,
        };
    }
    }
}

SummaSpitballMassProps summa_spitball_shape_compute_mass_explicit(const SummaSpitballShape* const shape,
                                                                  const float                     mass) {
    SummaSpitballMassProps out = {};
    if (shape == nullptr || shape->type == SUMMA_SPITBALL_SHAPE_PLANE || mass <= 0.0f) {
        return out;
    }

    out.mass     = mass;
    out.inv_mass = 1.0f / mass;

    switch (shape->type) {
    case SUMMA_SPITBALL_SHAPE_SPHERE: {
        const float r     = shape->as.sphere.radius;
        const float i     = 0.4f * mass * r * r;
        out.local_inertia = summa_spitball_mat3_diag(summa_spitball_vec3(i, i, i));
        break;
    }
    case SUMMA_SPITBALL_SHAPE_BOX: {
        const SummaSpitballMat3 u = summa_spitball__box_unit_inertia(shape->as.box.half_extents);
        out.local_inertia =
            summa_spitball_mat3_diag(summa_spitball_vec3(u.cols[0].x * mass, u.cols[1].y * mass, u.cols[2].z * mass));
        break;
    }
    case SUMMA_SPITBALL_SHAPE_CAPSULE: {
        const float r     = shape->as.capsule.radius;
        const float hh    = shape->as.capsule.half_height;
        const float r2    = r * r;
        const float vc    = SUMMA_SPITBALL_PI * r2 * (2.0f * hh);
        const float vs    = (4.0f / 3.0f) * SUMMA_SPITBALL_PI * r2 * r;
        const float vt    = vc + vs;
        const float mc    = (vt > 1e-12f) ? (mass * (vc / vt)) : 0.0f;
        const float ms    = mass - mc;
        const float iy    = mc * 0.5f * r2 + ms * 0.4f * r2;
        const float ixz   = mc * (0.25f * r2 + (hh * hh) / 3.0f) + ms * (0.4f * r2 + hh * hh + 0.75f * r * hh);
        out.local_inertia = summa_spitball_mat3_diag(summa_spitball_vec3(ixz, iy, ixz));
        break;
    }
    case SUMMA_SPITBALL_SHAPE_CONVEX_HULL: {
        const SummaSpitballMat3 u = shape->as.hull.unit_inertia;
        out.local_inertia         = (SummaSpitballMat3){
            .cols =
                {
                    summa_spitball_vec3_scale(u.cols[0], mass),
                    summa_spitball_vec3_scale(u.cols[1], mass),
                    summa_spitball_vec3_scale(u.cols[2], mass),
                },
        };
        break;
    }
    case SUMMA_SPITBALL_SHAPE_PLANE:
    default:
        return (SummaSpitballMassProps){};
    }

    if (!summa_spitball_mat3_inverse(out.local_inertia, &out.local_inv_inertia)) {
        out.local_inv_inertia = summa_spitball_mat3_zero();
    }
    return out;
}

SummaSpitballMassProps summa_spitball_shape_compute_mass(const SummaSpitballShape* const shape, const float density) {
    if (shape == nullptr || shape->type == SUMMA_SPITBALL_SHAPE_PLANE || density <= 0.0f) {
        return (SummaSpitballMassProps){};
    }
    float volume = 1.0f;
    switch (shape->type) {
    case SUMMA_SPITBALL_SHAPE_SPHERE: {
        const float r = shape->as.sphere.radius;
        volume        = (4.0f / 3.0f) * SUMMA_SPITBALL_PI * r * r * r;
        break;
    }
    case SUMMA_SPITBALL_SHAPE_BOX: {
        const SummaSpitballVec3 he = shape->as.box.half_extents;
        volume                     = 8.0f * he.x * he.y * he.z;
        break;
    }
    case SUMMA_SPITBALL_SHAPE_CAPSULE: {
        const float r = shape->as.capsule.radius;
        volume        = SUMMA_SPITBALL_PI * r * r * (2.0f * shape->as.capsule.half_height + (4.0f / 3.0f) * r);
        break;
    }
    case SUMMA_SPITBALL_SHAPE_CONVEX_HULL:
        volume = shape->as.hull.volume;
        break;
    case SUMMA_SPITBALL_SHAPE_PLANE:
    default:
        return (SummaSpitballMassProps){};
    }
    return summa_spitball_shape_compute_mass_explicit(shape, volume * density);
}

/* ── Internal World Structures ───────────────────────────────────────────── */

typedef struct {
    bool                  alive;
    uint32_t              generation;
    SummaSpitballBodyType type;
    SummaSpitballShape    shape;

    SummaSpitballTransform transform;
    SummaSpitballVec3      linear_velocity;
    SummaSpitballVec3      angular_velocity;
    SummaSpitballVec3      force;
    SummaSpitballVec3      torque;

    SummaSpitballVec3 pseudo_v;
    SummaSpitballVec3 pseudo_w;

    float             mass;
    float             inv_mass;
    SummaSpitballVec3 inv_mass_vec;
    SummaSpitballMat3 local_inertia;
    SummaSpitballMat3 local_inv_inertia;
    SummaSpitballMat3 world_inv_inertia;

    float    linear_damping;
    float    angular_damping;
    float    friction;
    float    restitution;
    float    gravity_scale;
    uint8_t  linear_lock_mask;
    uint8_t  angular_lock_mask;
    uint32_t collision_category;
    uint32_t collision_mask;
    bool     is_sensor;
    bool     can_sleep;
    bool     is_sleeping;
    float    sleep_timer;
    void*    user_data;

    int32_t           bvh_proxy;
    SummaSpitballAabb world_aabb;
} SummaSpitballBody;

typedef struct {
    bool                   alive;
    uint32_t               generation;
    SummaSpitballJointType type;
    SummaSpitballBodyId    body_a;
    SummaSpitballBodyId    body_b;
    SummaSpitballVec3      local_anchor_a;
    SummaSpitballVec3      local_anchor_b;
    SummaSpitballVec3      local_axis_a;
    SummaSpitballVec3      local_axis_b;
    SummaSpitballVec3      local_u_a;
    SummaSpitballVec3      local_u_b;
    SummaSpitballQuat      ref_rel_rot;
    bool                   collide_connected;
    float                  rest_length;
    float                  stiffness;
    float                  damping;
    bool                   enable_limits;
    float                  lower_limit;
    float                  upper_limit;
    bool                   enable_motor;
    float                  motor_speed;
    float                  max_motor_force;

    /* Solver state */
    SummaSpitballVec3 r_a;
    SummaSpitballVec3 r_b;
    SummaSpitballVec3 r_a_eff;
    SummaSpitballVec3 world_axis;
    SummaSpitballVec3 perp_u;
    SummaSpitballVec3 perp_v;
    SummaSpitballMat3 k_inv;
    SummaSpitballMat3 k_rot_inv;
    SummaSpitballVec3 bias_vec;
    SummaSpitballVec3 ang_bias_vec;
    float             eff_scalar;
    float             bias_scalar;
    float             soft_gamma;
    float             hinge_eff_u;
    float             hinge_eff_v;
    float             hinge_eff_ax;
    float             hinge_bias_u;
    float             hinge_bias_v;
    float             slider_eff_u;
    float             slider_eff_v;
    float             slider_bias_u;
    float             slider_bias_v;
    float             limit_bias;
    int8_t            limit_dir; /* -1 = upper, +1 = lower, 0 = inactive */

    SummaSpitballVec3 impulse3;
    SummaSpitballVec3 ang_impulse3;
    float             impulse_s[4]; /* [0]=dist/motor/perp_u, [1]=perp_v/ang_v, [2]=motor, [3]=limit */
} SummaSpitballJoint;

typedef struct {
    SummaSpitballAabb aabb;
    int32_t           parent;
    int32_t           left;
    int32_t           right;
    int32_t           height;
    uint32_t          body_index;
} SummaSpitballBvhNode;

typedef struct {
    SummaSpitballBvhNode* nodes;
    int32_t               root;
    int32_t               free_list;
    size_t                count;
    size_t                cap;
} SummaSpitballBvh;

typedef struct {
    uint64_t                     key;
    uint32_t                     idx_a;
    uint32_t                     idx_b;
    SummaSpitballContactManifold manifold;
    float                        normal_mass[SUMMA_SPITBALL_MAX_MANIFOLD_POINTS];
    float                        tangent_mass0[SUMMA_SPITBALL_MAX_MANIFOLD_POINTS];
    float                        tangent_mass1[SUMMA_SPITBALL_MAX_MANIFOLD_POINTS];
    float                        restitution_bias[SUMMA_SPITBALL_MAX_MANIFOLD_POINTS];
    bool                         touching;
    bool                         prev_touching;
    bool                         touched_this_step;
} SummaSpitballManifoldEntry;

typedef struct {
    uint64_t key;
    uint32_t value_index;
    uint8_t  state; /* 0 = empty, 1 = occupied, 2 = tombstone */
} SummaSpitballPairMapSlot;

typedef struct {
    uint32_t a;
    uint32_t b;
} SummaSpitballBroadphasePair;

struct SummaSpitballWorld_t {
    SummaSpitballWorldConfig config;

    SummaSpitballBody* bodies;
    size_t             body_cap;
    size_t             body_count;
    uint32_t*          free_bodies;
    size_t             free_body_count;
    size_t             free_body_cap;

    uint32_t* plane_body_indices;
    size_t    plane_body_count;
    size_t    plane_body_cap;

    SummaSpitballJoint* joints;
    size_t              joint_cap;
    size_t              joint_count;
    uint32_t*           free_joints;
    size_t              free_joint_count;
    size_t              free_joint_cap;

    SummaSpitballBvh bvh;

    SummaSpitballManifoldEntry* manifolds;
    size_t                      manifold_count;
    size_t                      manifold_cap;

    SummaSpitballContactManifold* public_manifolds;
    size_t                        public_manifold_count;
    size_t                        public_manifold_cap;

    SummaSpitballPairMapSlot* pair_map;
    size_t                    pair_map_cap;
    size_t                    pair_map_used;

    SummaSpitballBroadphasePair* broadphase_pairs;
    size_t                       broadphase_pair_count;
    size_t                       broadphase_pair_cap;

    SummaSpitballContactEvent* events;
    size_t                     event_count;
    size_t                     event_cap;

    /* Scratch buffers for BVH queries and island BFS. */
    int32_t*  bvh_stack;
    size_t    bvh_stack_cap;
    uint8_t*  island_visited;
    uint32_t* island_queue;
    uint32_t* island_bodies;
    size_t    island_cap;
};

/* ── Body & Inertial Helpers ─────────────────────────────────────────────── */

static SummaSpitballBody* summa_spitball__get_body_mut(SummaSpitballWorld* const world, const SummaSpitballBodyId id) {
    if (world == nullptr || id.generation == 0u || id.index >= world->body_cap) {
        return nullptr;
    }
    SummaSpitballBody* const b = &world->bodies[id.index];
    if (!b->alive || b->generation != id.generation) {
        return nullptr;
    }
    return b;
}

static const SummaSpitballBody* summa_spitball__get_body(const SummaSpitballWorld* const world,
                                                         const SummaSpitballBodyId       id) {
    if (world == nullptr || id.generation == 0u || id.index >= world->body_cap) {
        return nullptr;
    }
    const SummaSpitballBody* const b = &world->bodies[id.index];
    if (!b->alive || b->generation != id.generation) {
        return nullptr;
    }
    return b;
}

static SummaSpitballJoint* summa_spitball__get_joint_mut(SummaSpitballWorld* const  world,
                                                         const SummaSpitballJointId id) {
    if (world == nullptr || id.generation == 0u || id.index >= world->joint_cap) {
        return nullptr;
    }
    SummaSpitballJoint* const j = &world->joints[id.index];
    if (!j->alive || j->generation != id.generation) {
        return nullptr;
    }
    return j;
}

static const SummaSpitballJoint* summa_spitball__get_joint(const SummaSpitballWorld* const world,
                                                           const SummaSpitballJointId      id) {
    if (world == nullptr || id.generation == 0u || id.index >= world->joint_cap) {
        return nullptr;
    }
    const SummaSpitballJoint* const j = &world->joints[id.index];
    if (!j->alive || j->generation != id.generation) {
        return nullptr;
    }
    return j;
}

static void summa_spitball__recompute_body_inertia_and_locks(SummaSpitballBody* const b) {
    if (b->type != SUMMA_SPITBALL_BODY_DYNAMIC || b->inv_mass <= 0.0f) {
        b->inv_mass_vec      = summa_spitball_vec3_zero();
        b->world_inv_inertia = summa_spitball_mat3_zero();
        return;
    }

    b->inv_mass_vec = summa_spitball_vec3((b->linear_lock_mask & SUMMA_SPITBALL_LOCK_X) ? 0.0f : b->inv_mass,
                                          (b->linear_lock_mask & SUMMA_SPITBALL_LOCK_Y) ? 0.0f : b->inv_mass,
                                          (b->linear_lock_mask & SUMMA_SPITBALL_LOCK_Z) ? 0.0f : b->inv_mass);

    const SummaSpitballMat3 r  = summa_spitball_quat_to_mat3(b->transform.rotation);
    const SummaSpitballMat3 rt = summa_spitball_mat3_transpose(r);
    SummaSpitballMat3       wi = summa_spitball_mat3_mul(summa_spitball_mat3_mul(r, b->local_inv_inertia), rt);

    /* Zero rows and columns corresponding to locked angular world axes. */
    if (b->angular_lock_mask & SUMMA_SPITBALL_LOCK_X) {
        wi.cols[0]   = summa_spitball_vec3_zero();
        wi.cols[1].x = 0.0f;
        wi.cols[2].x = 0.0f;
    }
    if (b->angular_lock_mask & SUMMA_SPITBALL_LOCK_Y) {
        wi.cols[1]   = summa_spitball_vec3_zero();
        wi.cols[0].y = 0.0f;
        wi.cols[2].y = 0.0f;
    }
    if (b->angular_lock_mask & SUMMA_SPITBALL_LOCK_Z) {
        wi.cols[2]   = summa_spitball_vec3_zero();
        wi.cols[0].z = 0.0f;
        wi.cols[1].z = 0.0f;
    }
    b->world_inv_inertia = wi;
}

static void summa_spitball__enforce_velocity_locks(SummaSpitballBody* const b) {
    if (b->type == SUMMA_SPITBALL_BODY_STATIC) {
        b->linear_velocity  = summa_spitball_vec3_zero();
        b->angular_velocity = summa_spitball_vec3_zero();
        return;
    }
    if (b->linear_lock_mask & SUMMA_SPITBALL_LOCK_X) {
        b->linear_velocity.x = 0.0f;
    }
    if (b->linear_lock_mask & SUMMA_SPITBALL_LOCK_Y) {
        b->linear_velocity.y = 0.0f;
    }
    if (b->linear_lock_mask & SUMMA_SPITBALL_LOCK_Z) {
        b->linear_velocity.z = 0.0f;
    }
    if (b->angular_lock_mask & SUMMA_SPITBALL_LOCK_X) {
        b->angular_velocity.x = 0.0f;
    }
    if (b->angular_lock_mask & SUMMA_SPITBALL_LOCK_Y) {
        b->angular_velocity.y = 0.0f;
    }
    if (b->angular_lock_mask & SUMMA_SPITBALL_LOCK_Z) {
        b->angular_velocity.z = 0.0f;
    }
}

/* ── Dynamic AABB Tree (BVH) Implementation ──────────────────────────────── */

static int32_t summa_spitball__bvh_alloc_node(SummaSpitballBvh* const bvh) {
    if (bvh->free_list == SUMMA_SPITBALL_BVH_NULL_NODE) {
        const size_t          new_cap = (bvh->cap == 0u) ? 64u : bvh->cap * 2u;
        SummaSpitballBvhNode* next =
            (SummaSpitballBvhNode*)summa_spitball__realloc(bvh->nodes, new_cap, sizeof(SummaSpitballBvhNode));
        if (next == nullptr) {
            return SUMMA_SPITBALL_BVH_NULL_NODE;
        }
        bvh->nodes = next;
        for (size_t i = bvh->cap; i < new_cap; i++) {
            bvh->nodes[i]        = (SummaSpitballBvhNode){};
            bvh->nodes[i].parent = (i + 1u < new_cap) ? (int32_t)(i + 1u) : SUMMA_SPITBALL_BVH_NULL_NODE;
            bvh->nodes[i].left   = SUMMA_SPITBALL_BVH_NULL_NODE;
            bvh->nodes[i].right  = SUMMA_SPITBALL_BVH_NULL_NODE;
            bvh->nodes[i].height = -1;
        }
        bvh->free_list = (int32_t)bvh->cap;
        bvh->cap       = new_cap;
    }
    const int32_t node_id = bvh->free_list;
    bvh->free_list        = bvh->nodes[node_id].parent;
    bvh->nodes[node_id]   = (SummaSpitballBvhNode){
        .parent = SUMMA_SPITBALL_BVH_NULL_NODE,
        .left   = SUMMA_SPITBALL_BVH_NULL_NODE,
        .right  = SUMMA_SPITBALL_BVH_NULL_NODE,
        .height = 0,
    };
    bvh->count++;
    return node_id;
}

static void summa_spitball__bvh_free_node(SummaSpitballBvh* const bvh, const int32_t node_id) {
    if (node_id < 0 || (size_t)node_id >= bvh->cap) {
        return;
    }
    bvh->nodes[node_id].parent = bvh->free_list;
    bvh->nodes[node_id].left   = SUMMA_SPITBALL_BVH_NULL_NODE;
    bvh->nodes[node_id].right  = SUMMA_SPITBALL_BVH_NULL_NODE;
    bvh->nodes[node_id].height = -1;
    bvh->free_list             = node_id;
    bvh->count--;
}

static bool summa_spitball__bvh_is_leaf(const SummaSpitballBvhNode* const n) {
    return n->left == SUMMA_SPITBALL_BVH_NULL_NODE;
}

static int32_t summa_spitball__bvh_balance(SummaSpitballBvh* const bvh, const int32_t ia) {
    SummaSpitballBvhNode* const a = &bvh->nodes[ia];
    if (summa_spitball__bvh_is_leaf(a) || a->height < 2) {
        return ia;
    }

    const int32_t               ib      = a->left;
    const int32_t               ic      = a->right;
    SummaSpitballBvhNode* const b       = &bvh->nodes[ib];
    SummaSpitballBvhNode* const c       = &bvh->nodes[ic];
    const int32_t               balance = c->height - b->height;

    if (balance > 1) {
        const int32_t               i_f = c->left;
        const int32_t               i_g = c->right;
        SummaSpitballBvhNode* const f   = &bvh->nodes[i_f];
        SummaSpitballBvhNode* const g   = &bvh->nodes[i_g];

        c->left   = ia;
        c->parent = a->parent;
        a->parent = ic;
        if (c->parent != SUMMA_SPITBALL_BVH_NULL_NODE) {
            if (bvh->nodes[c->parent].left == ia) {
                bvh->nodes[c->parent].left = ic;
            } else {
                bvh->nodes[c->parent].right = ic;
            }
        } else {
            bvh->root = ic;
        }

        if (f->height > g->height) {
            c->right  = i_f;
            a->right  = i_g;
            g->parent = ia;
            a->aabb   = summa_spitball_aabb_union(b->aabb, g->aabb);
            c->aabb   = summa_spitball_aabb_union(a->aabb, f->aabb);
            a->height = 1 + (b->height > g->height ? b->height : g->height);
            c->height = 1 + (a->height > f->height ? a->height : f->height);
        } else {
            c->right  = i_g;
            a->right  = i_f;
            f->parent = ia;
            a->aabb   = summa_spitball_aabb_union(b->aabb, f->aabb);
            c->aabb   = summa_spitball_aabb_union(a->aabb, g->aabb);
            a->height = 1 + (b->height > f->height ? b->height : f->height);
            c->height = 1 + (a->height > g->height ? a->height : g->height);
        }
        return ic;
    }

    if (balance < -1) {
        const int32_t               i_d = b->left;
        const int32_t               i_e = b->right;
        SummaSpitballBvhNode* const d   = &bvh->nodes[i_d];
        SummaSpitballBvhNode* const e   = &bvh->nodes[i_e];

        b->left   = ia;
        b->parent = a->parent;
        a->parent = ib;
        if (b->parent != SUMMA_SPITBALL_BVH_NULL_NODE) {
            if (bvh->nodes[b->parent].left == ia) {
                bvh->nodes[b->parent].left = ib;
            } else {
                bvh->nodes[b->parent].right = ib;
            }
        } else {
            bvh->root = ib;
        }

        if (d->height > e->height) {
            b->right  = i_d;
            a->left   = i_e;
            e->parent = ia;
            a->aabb   = summa_spitball_aabb_union(c->aabb, e->aabb);
            b->aabb   = summa_spitball_aabb_union(a->aabb, d->aabb);
            a->height = 1 + (c->height > e->height ? c->height : e->height);
            b->height = 1 + (a->height > d->height ? a->height : d->height);
        } else {
            b->right  = i_e;
            a->left   = i_d;
            d->parent = ia;
            a->aabb   = summa_spitball_aabb_union(c->aabb, d->aabb);
            b->aabb   = summa_spitball_aabb_union(a->aabb, e->aabb);
            a->height = 1 + (c->height > d->height ? c->height : d->height);
            b->height = 1 + (a->height > e->height ? a->height : e->height);
        }
        return ib;
    }

    return ia;
}

static void summa_spitball__bvh_insert_leaf(SummaSpitballBvh* const bvh, const int32_t leaf) {
    if (bvh->root == SUMMA_SPITBALL_BVH_NULL_NODE) {
        bvh->root               = leaf;
        bvh->nodes[leaf].parent = SUMMA_SPITBALL_BVH_NULL_NODE;
        return;
    }

    const SummaSpitballAabb leaf_aabb = bvh->nodes[leaf].aabb;
    int32_t                 index     = bvh->root;
    while (!summa_spitball__bvh_is_leaf(&bvh->nodes[index])) {
        const int32_t           left      = bvh->nodes[index].left;
        const int32_t           right     = bvh->nodes[index].right;
        const float             area      = summa_spitball_aabb_surface_area(bvh->nodes[index].aabb);
        const SummaSpitballAabb combined  = summa_spitball_aabb_union(bvh->nodes[index].aabb, leaf_aabb);
        const float             comb_area = summa_spitball_aabb_surface_area(combined);
        const float             cost      = 2.0f * comb_area;
        const float             inherit   = 2.0f * (comb_area - area);

        float cost_left  = 0.0f;
        float cost_right = 0.0f;
        if (summa_spitball__bvh_is_leaf(&bvh->nodes[left])) {
            cost_left = summa_spitball_aabb_surface_area(summa_spitball_aabb_union(leaf_aabb, bvh->nodes[left].aabb)) +
                        inherit;
        } else {
            const float old_a = summa_spitball_aabb_surface_area(bvh->nodes[left].aabb);
            const float new_a =
                summa_spitball_aabb_surface_area(summa_spitball_aabb_union(leaf_aabb, bvh->nodes[left].aabb));
            cost_left = (new_a - old_a) + inherit;
        }
        if (summa_spitball__bvh_is_leaf(&bvh->nodes[right])) {
            cost_right =
                summa_spitball_aabb_surface_area(summa_spitball_aabb_union(leaf_aabb, bvh->nodes[right].aabb)) +
                inherit;
        } else {
            const float old_a = summa_spitball_aabb_surface_area(bvh->nodes[right].aabb);
            const float new_a =
                summa_spitball_aabb_surface_area(summa_spitball_aabb_union(leaf_aabb, bvh->nodes[right].aabb));
            cost_right = (new_a - old_a) + inherit;
        }

        if (cost < cost_left && cost < cost_right) {
            break;
        }
        index = (cost_left < cost_right) ? left : right;
    }

    const int32_t sibling    = index;
    const int32_t old_parent = bvh->nodes[sibling].parent;
    const int32_t new_parent = summa_spitball__bvh_alloc_node(bvh);
    if (new_parent == SUMMA_SPITBALL_BVH_NULL_NODE) {
        return;
    }
    bvh->nodes[new_parent].parent = old_parent;
    bvh->nodes[new_parent].aabb   = summa_spitball_aabb_union(leaf_aabb, bvh->nodes[sibling].aabb);
    bvh->nodes[new_parent].height = bvh->nodes[sibling].height + 1;

    if (old_parent != SUMMA_SPITBALL_BVH_NULL_NODE) {
        if (bvh->nodes[old_parent].left == sibling) {
            bvh->nodes[old_parent].left = new_parent;
        } else {
            bvh->nodes[old_parent].right = new_parent;
        }
    } else {
        bvh->root = new_parent;
    }

    bvh->nodes[new_parent].left  = sibling;
    bvh->nodes[new_parent].right = leaf;
    bvh->nodes[sibling].parent   = new_parent;
    bvh->nodes[leaf].parent      = new_parent;

    index = bvh->nodes[leaf].parent;
    while (index != SUMMA_SPITBALL_BVH_NULL_NODE) {
        index                    = summa_spitball__bvh_balance(bvh, index);
        const int32_t left       = bvh->nodes[index].left;
        const int32_t right      = bvh->nodes[index].right;
        bvh->nodes[index].height = 1 + (bvh->nodes[left].height > bvh->nodes[right].height ? bvh->nodes[left].height
                                                                                           : bvh->nodes[right].height);
        bvh->nodes[index].aabb   = summa_spitball_aabb_union(bvh->nodes[left].aabb, bvh->nodes[right].aabb);
        index                    = bvh->nodes[index].parent;
    }
}

static void summa_spitball__bvh_remove_leaf(SummaSpitballBvh* const bvh, const int32_t leaf) {
    if (leaf == bvh->root) {
        bvh->root = SUMMA_SPITBALL_BVH_NULL_NODE;
        return;
    }
    const int32_t parent  = bvh->nodes[leaf].parent;
    const int32_t grand   = bvh->nodes[parent].parent;
    const int32_t sibling = (bvh->nodes[parent].left == leaf) ? bvh->nodes[parent].right : bvh->nodes[parent].left;

    if (grand != SUMMA_SPITBALL_BVH_NULL_NODE) {
        if (bvh->nodes[grand].left == parent) {
            bvh->nodes[grand].left = sibling;
        } else {
            bvh->nodes[grand].right = sibling;
        }
        bvh->nodes[sibling].parent = grand;
        summa_spitball__bvh_free_node(bvh, parent);

        int32_t index = grand;
        while (index != SUMMA_SPITBALL_BVH_NULL_NODE) {
            index                  = summa_spitball__bvh_balance(bvh, index);
            const int32_t left     = bvh->nodes[index].left;
            const int32_t right    = bvh->nodes[index].right;
            bvh->nodes[index].aabb = summa_spitball_aabb_union(bvh->nodes[left].aabb, bvh->nodes[right].aabb);
            bvh->nodes[index].height =
                1 + (bvh->nodes[left].height > bvh->nodes[right].height ? bvh->nodes[left].height
                                                                        : bvh->nodes[right].height);
            index = bvh->nodes[index].parent;
        }
    } else {
        bvh->root                  = sibling;
        bvh->nodes[sibling].parent = SUMMA_SPITBALL_BVH_NULL_NODE;
        summa_spitball__bvh_free_node(bvh, parent);
    }
}

static int32_t summa_spitball__bvh_create_proxy(SummaSpitballBvh* const bvh,
                                                const SummaSpitballAabb aabb,
                                                const uint32_t          body_index) {
    const int32_t proxy = summa_spitball__bvh_alloc_node(bvh);
    if (proxy == SUMMA_SPITBALL_BVH_NULL_NODE) {
        return SUMMA_SPITBALL_BVH_NULL_NODE;
    }
    bvh->nodes[proxy].aabb       = summa_spitball_aabb_expand(aabb, SUMMA_SPITBALL_BVH_FAT_MARGIN);
    bvh->nodes[proxy].body_index = body_index;
    summa_spitball__bvh_insert_leaf(bvh, proxy);
    return proxy;
}

static void summa_spitball__bvh_destroy_proxy(SummaSpitballBvh* const bvh, const int32_t proxy) {
    if (proxy == SUMMA_SPITBALL_BVH_NULL_NODE) {
        return;
    }
    summa_spitball__bvh_remove_leaf(bvh, proxy);
    summa_spitball__bvh_free_node(bvh, proxy);
}

static void summa_spitball__bvh_move_proxy(SummaSpitballBvh* const bvh,
                                           const int32_t           proxy,
                                           const SummaSpitballAabb aabb,
                                           const SummaSpitballVec3 disp) {
    if (proxy == SUMMA_SPITBALL_BVH_NULL_NODE) {
        return;
    }
    const SummaSpitballAabb fat = summa_spitball_aabb_expand(aabb, SUMMA_SPITBALL_BVH_FAT_MARGIN);
    if (summa_spitball_aabb_contains(bvh->nodes[proxy].aabb, aabb)) {
        const SummaSpitballAabb huge = summa_spitball_aabb_expand(fat, 4.0f * SUMMA_SPITBALL_BVH_FAT_MARGIN);
        if (summa_spitball_aabb_contains(huge, bvh->nodes[proxy].aabb)) {
            return;
        }
    }

    summa_spitball__bvh_remove_leaf(bvh, proxy);
    SummaSpitballAabb       swept = fat;
    const SummaSpitballVec3 d     = summa_spitball_vec3_scale(disp, 2.0f);
    if (d.x < 0.0f) {
        swept.min.x += d.x;
    } else {
        swept.max.x += d.x;
    }
    if (d.y < 0.0f) {
        swept.min.y += d.y;
    } else {
        swept.max.y += d.y;
    }
    if (d.z < 0.0f) {
        swept.min.z += d.z;
    } else {
        swept.max.z += d.z;
    }
    bvh->nodes[proxy].aabb = swept;
    summa_spitball__bvh_insert_leaf(bvh, proxy);
}

static void summa_spitball__sync_body_proxy(SummaSpitballWorld* const world,
                                            SummaSpitballBody* const  b,
                                            const SummaSpitballVec3   disp) {
    b->world_aabb = summa_spitball_shape_compute_aabb(&b->shape, b->transform);
    if (b->shape.type != SUMMA_SPITBALL_SHAPE_PLANE && b->bvh_proxy != SUMMA_SPITBALL_BVH_NULL_NODE) {
        summa_spitball__bvh_move_proxy(&world->bvh, b->bvh_proxy, b->world_aabb, disp);
    }
}

/* ── Pair Map & Event Buffer Helpers ─────────────────────────────────────── */

static uint64_t summa_spitball__pair_key(const uint32_t a, const uint32_t b) {
    const uint32_t lo = (a < b) ? a : b;
    const uint32_t hi = (a < b) ? b : a;
    return ((uint64_t)lo << 32u) | (uint64_t)hi;
}

static uint64_t summa_spitball__hash_u64(uint64_t x) {
    x ^= x >> 30u;
    x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27u;
    x *= 0x94d049bb133111ebULL;
    x ^= x >> 31u;
    return x;
}

static bool summa_spitball__pair_map_rehash(SummaSpitballWorld* const world, const size_t new_cap) {
    SummaSpitballPairMapSlot* slots =
        (SummaSpitballPairMapSlot*)summa_spitball__calloc(new_cap, sizeof(SummaSpitballPairMapSlot));
    if (slots == nullptr) {
        return false;
    }
    const size_t mask = new_cap - 1u;
    for (size_t i = 0u; i < world->pair_map_cap; i++) {
        if (world->pair_map[i].state == 1u) {
            size_t idx = (size_t)(summa_spitball__hash_u64(world->pair_map[i].key) & mask);
            while (slots[idx].state == 1u) {
                idx = (idx + 1u) & mask;
            }
            slots[idx] = world->pair_map[i];
        }
    }
    free(world->pair_map);
    world->pair_map      = slots;
    world->pair_map_cap  = new_cap;
    world->pair_map_used = world->manifold_count;
    return true;
}

static int32_t summa_spitball__pair_map_find(const SummaSpitballWorld* const world, const uint64_t key) {
    if (world->pair_map_cap == 0u || world->manifold_count == 0u) {
        return -1;
    }
    const size_t mask = world->pair_map_cap - 1u;
    size_t       idx  = (size_t)(summa_spitball__hash_u64(key) & mask);
    for (size_t probe = 0u; probe < world->pair_map_cap; probe++) {
        const SummaSpitballPairMapSlot slot = world->pair_map[idx];
        if (slot.state == 0u) {
            return -1;
        }
        if (slot.state == 1u && slot.key == key) {
            return (int32_t)slot.value_index;
        }
        idx = (idx + 1u) & mask;
    }
    return -1;
}

static bool
summa_spitball__pair_map_set(SummaSpitballWorld* const world, const uint64_t key, const uint32_t value_index) {
    if (world->pair_map_cap == 0u || (world->pair_map_used + 1u) * 10u >= world->pair_map_cap * 7u) {
        const size_t next_cap = (world->pair_map_cap == 0u) ? 128u : world->pair_map_cap * 2u;
        if (!summa_spitball__pair_map_rehash(world, next_cap)) {
            return false;
        }
    }
    const size_t mask       = world->pair_map_cap - 1u;
    size_t       idx        = (size_t)(summa_spitball__hash_u64(key) & mask);
    size_t       first_tomb = SIZE_MAX;
    for (;;) {
        SummaSpitballPairMapSlot* const slot = &world->pair_map[idx];
        if (slot->state == 0u) {
            const size_t dst     = (first_tomb != SIZE_MAX) ? first_tomb : idx;
            world->pair_map[dst] = (SummaSpitballPairMapSlot){
                .key         = key,
                .value_index = value_index,
                .state       = 1u,
            };
            if (first_tomb == SIZE_MAX) {
                world->pair_map_used++;
            }
            return true;
        }
        if (slot->state == 1u && slot->key == key) {
            slot->value_index = value_index;
            return true;
        }
        if (slot->state == 2u && first_tomb == SIZE_MAX) {
            first_tomb = idx;
        }
        idx = (idx + 1u) & mask;
    }
}

static void summa_spitball__pair_map_remove(SummaSpitballWorld* const world, const uint64_t key) {
    if (world->pair_map_cap == 0u) {
        return;
    }
    const size_t mask = world->pair_map_cap - 1u;
    size_t       idx  = (size_t)(summa_spitball__hash_u64(key) & mask);
    for (size_t probe = 0u; probe < world->pair_map_cap; probe++) {
        SummaSpitballPairMapSlot* const slot = &world->pair_map[idx];
        if (slot->state == 0u) {
            return;
        }
        if (slot->state == 1u && slot->key == key) {
            slot->state = 2u;
            return;
        }
        idx = (idx + 1u) & mask;
    }
}

static void summa_spitball__remove_manifold_at(SummaSpitballWorld* const world, const size_t m_idx) {
    if (m_idx >= world->manifold_count) {
        return;
    }
    const uint64_t dead_key = world->manifolds[m_idx].key;
    summa_spitball__pair_map_remove(world, dead_key);
    const size_t last = world->manifold_count - 1u;
    if (m_idx != last) {
        world->manifolds[m_idx] = world->manifolds[last];
        summa_spitball__pair_map_set(world, world->manifolds[m_idx].key, (uint32_t)m_idx);
    }
    world->manifold_count--;
}

static void summa_spitball__push_event(SummaSpitballWorld* const world, const SummaSpitballContactEvent ev) {
    if (world->event_count == world->event_cap) {
        const size_t               next_cap = (world->event_cap == 0u) ? 64u : world->event_cap * 2u;
        SummaSpitballContactEvent* next     = (SummaSpitballContactEvent*)summa_spitball__realloc(
            world->events, next_cap, sizeof(SummaSpitballContactEvent));
        if (next == nullptr) {
            return;
        }
        world->events    = next;
        world->event_cap = next_cap;
    }
    world->events[world->event_count++] = ev;
}

static void summa_spitball__wake_overlapping_aabb(SummaSpitballWorld* const world,
                                                  const SummaSpitballAabb   aabb,
                                                  const uint32_t            ignore_idx) {
    if (world->bvh.root == SUMMA_SPITBALL_BVH_NULL_NODE || world->bvh_stack == nullptr) {
        return;
    }
    size_t sp              = 0u;
    world->bvh_stack[sp++] = world->bvh.root;
    while (sp > 0u) {
        const int32_t              node_id = world->bvh_stack[--sp];
        const SummaSpitballBvhNode n       = world->bvh.nodes[node_id];
        if (!summa_spitball_aabb_overlap(n.aabb, aabb)) {
            continue;
        }
        if (summa_spitball__bvh_is_leaf(&n)) {
            if (n.body_index != ignore_idx && n.body_index < world->body_cap) {
                SummaSpitballBody* const other = &world->bodies[n.body_index];
                if (other->alive && other->type == SUMMA_SPITBALL_BODY_DYNAMIC && other->is_sleeping) {
                    other->is_sleeping = false;
                    other->sleep_timer = 0.0f;
                }
            }
        } else {
            if (sp + 2u > world->bvh_stack_cap) {
                const size_t next_cap = world->bvh_stack_cap * 2u;
                int32_t*     next     = (int32_t*)summa_spitball__realloc(world->bvh_stack, next_cap, sizeof(int32_t));
                if (next == nullptr) {
                    return;
                }
                world->bvh_stack     = next;
                world->bvh_stack_cap = next_cap;
            }
            world->bvh_stack[sp++] = n.left;
            world->bvh_stack[sp++] = n.right;
        }
    }
}

/* ── Narrowphase: GJK, EPA, Clipping & Analytical Fast Paths ─────────────── */

typedef struct {
    SummaSpitballVec3 v;
    SummaSpitballVec3 a;
    SummaSpitballVec3 b;
} SummaSpitballMinkPt;

typedef struct {
    SummaSpitballMinkPt pts[4];
    uint32_t            count;
} SummaSpitballSimplex;

static SummaSpitballMinkPt summa_spitball__support_mink(const SummaSpitballShape* const shape_a,
                                                        const SummaSpitballTransform    xf_a,
                                                        const SummaSpitballShape* const shape_b,
                                                        const SummaSpitballTransform    xf_b,
                                                        const SummaSpitballVec3         dir) {
    const SummaSpitballVec3 a = summa_spitball_shape_support(shape_a, xf_a, dir);
    const SummaSpitballVec3 b = summa_spitball_shape_support(shape_b, xf_b, summa_spitball_vec3_neg(dir));
    return (SummaSpitballMinkPt){
        .v = summa_spitball_vec3_sub(a, b),
        .a = a,
        .b = b,
    };
}

static bool summa_spitball__same_dir(const SummaSpitballVec3 a, const SummaSpitballVec3 b) {
    return summa_spitball_vec3_dot(a, b) > 0.0f;
}

static bool summa_spitball__gjk_line(SummaSpitballSimplex* const s, SummaSpitballVec3* const dir) {
    const SummaSpitballMinkPt a  = s->pts[1];
    const SummaSpitballMinkPt b  = s->pts[0];
    const SummaSpitballVec3   ab = summa_spitball_vec3_sub(b.v, a.v);
    const SummaSpitballVec3   ao = summa_spitball_vec3_neg(a.v);
    if (summa_spitball__same_dir(ab, ao)) {
        *dir = summa_spitball_vec3_cross(summa_spitball_vec3_cross(ab, ao), ab);
        if (summa_spitball_vec3_length_sq(*dir) <= 1e-18f) {
            return true; /* Origin lies directly on segment AB */
        }
    } else {
        s->pts[0] = a;
        s->count  = 1u;
        *dir      = ao;
    }
    return false;
}

static bool summa_spitball__gjk_triangle(SummaSpitballSimplex* const s, SummaSpitballVec3* const dir) {
    const SummaSpitballMinkPt a   = s->pts[2];
    const SummaSpitballMinkPt b   = s->pts[1];
    const SummaSpitballMinkPt c   = s->pts[0];
    const SummaSpitballVec3   ab  = summa_spitball_vec3_sub(b.v, a.v);
    const SummaSpitballVec3   ac  = summa_spitball_vec3_sub(c.v, a.v);
    const SummaSpitballVec3   ao  = summa_spitball_vec3_neg(a.v);
    const SummaSpitballVec3   abc = summa_spitball_vec3_cross(ab, ac);

    if (summa_spitball_vec3_length_sq(abc) <= 1e-18f) {
        s->pts[0] = b;
        s->pts[1] = a;
        s->count  = 2u;
        return summa_spitball__gjk_line(s, dir);
    }

    if (summa_spitball__same_dir(summa_spitball_vec3_cross(abc, ac), ao)) {
        if (summa_spitball__same_dir(ac, ao)) {
            s->pts[0] = c;
            s->pts[1] = a;
            s->count  = 2u;
            *dir      = summa_spitball_vec3_cross(summa_spitball_vec3_cross(ac, ao), ac);
        } else {
            s->pts[0] = b;
            s->pts[1] = a;
            s->count  = 2u;
            return summa_spitball__gjk_line(s, dir);
        }
    } else {
        if (summa_spitball__same_dir(summa_spitball_vec3_cross(ab, abc), ao)) {
            s->pts[0] = b;
            s->pts[1] = a;
            s->count  = 2u;
            return summa_spitball__gjk_line(s, dir);
        }
        const float d = summa_spitball_vec3_dot(abc, ao);
        if (fabsf(d) <= 1e-6f * summa_spitball_vec3_length(abc)) {
            return true; /* Origin on triangle ABC */
        }
        if (d > 0.0f) {
            *dir = abc;
        } else {
            s->pts[0] = b;
            s->pts[1] = c;
            s->pts[2] = a;
            *dir      = summa_spitball_vec3_neg(abc);
        }
    }
    return false;
}

static bool summa_spitball__gjk_tetrahedron(SummaSpitballSimplex* const s, SummaSpitballVec3* const dir) {
    const SummaSpitballMinkPt a  = s->pts[3];
    const SummaSpitballMinkPt b  = s->pts[2];
    const SummaSpitballMinkPt c  = s->pts[1];
    const SummaSpitballMinkPt d  = s->pts[0];
    const SummaSpitballVec3   ab = summa_spitball_vec3_sub(b.v, a.v);
    const SummaSpitballVec3   ac = summa_spitball_vec3_sub(c.v, a.v);
    const SummaSpitballVec3   ad = summa_spitball_vec3_sub(d.v, a.v);
    const SummaSpitballVec3   ao = summa_spitball_vec3_neg(a.v);

    SummaSpitballVec3 abc = summa_spitball_vec3_cross(ab, ac);
    SummaSpitballVec3 acd = summa_spitball_vec3_cross(ac, ad);
    SummaSpitballVec3 adb = summa_spitball_vec3_cross(ad, ab);

    /* Ensure each face normal points outward away from the opposite vertex. */
    if (summa_spitball_vec3_dot(abc, ad) > 0.0f) {
        abc = summa_spitball_vec3_neg(abc);
    }
    if (summa_spitball_vec3_dot(acd, ab) > 0.0f) {
        acd = summa_spitball_vec3_neg(acd);
    }
    if (summa_spitball_vec3_dot(adb, ac) > 0.0f) {
        adb = summa_spitball_vec3_neg(adb);
    }

    if (summa_spitball__same_dir(abc, ao)) {
        s->pts[0] = c;
        s->pts[1] = b;
        s->pts[2] = a;
        s->count  = 3u;
        return summa_spitball__gjk_triangle(s, dir);
    }
    if (summa_spitball__same_dir(acd, ao)) {
        s->pts[0] = d;
        s->pts[1] = c;
        s->pts[2] = a;
        s->count  = 3u;
        return summa_spitball__gjk_triangle(s, dir);
    }
    if (summa_spitball__same_dir(adb, ao)) {
        s->pts[0] = b;
        s->pts[1] = d;
        s->pts[2] = a;
        s->count  = 3u;
        return summa_spitball__gjk_triangle(s, dir);
    }
    return true;
}

static bool summa_spitball__gjk_intersect(const SummaSpitballShape* const shape_a,
                                          const SummaSpitballTransform    xf_a,
                                          const SummaSpitballShape* const shape_b,
                                          const SummaSpitballTransform    xf_b,
                                          SummaSpitballSimplex* const     out_simplex) {
    SummaSpitballVec3 dir = summa_spitball_vec3_sub(xf_b.position, xf_a.position);
    if (summa_spitball_vec3_length_sq(dir) <= 1e-12f) {
        dir = summa_spitball_vec3(1.0f, 0.0f, 0.0f);
    }

    SummaSpitballSimplex s = {};
    s.pts[0]               = summa_spitball__support_mink(shape_a, xf_a, shape_b, xf_b, dir);
    s.count                = 1u;
    if (summa_spitball_vec3_length_sq(s.pts[0].v) <= 1e-12f) {
        *out_simplex = s;
        return true;
    }
    dir = summa_spitball_vec3_neg(s.pts[0].v);

    for (uint32_t iter = 0u; iter < SUMMA_SPITBALL_GJK_MAX_ITER; iter++) {
        if (summa_spitball_vec3_length_sq(dir) <= 1e-18f) {
            *out_simplex = s;
            return true;
        }
        const SummaSpitballMinkPt p = summa_spitball__support_mink(shape_a, xf_a, shape_b, xf_b, dir);
        if (summa_spitball_vec3_dot(p.v, dir) < -1e-6f * summa_spitball_vec3_length(dir)) {
            return false;
        }

        /* Duplicate check: if no progress toward origin, shapes are separated unless origin is on simplex. */
        bool dup = false;
        for (uint32_t i = 0u; i < s.count; i++) {
            if (summa_spitball_vec3_length_sq(summa_spitball_vec3_sub(p.v, s.pts[i].v)) <= 1e-12f) {
                dup = true;
                break;
            }
        }
        if (dup) {
            return false;
        }

        s.pts[s.count++] = p;
        bool contains    = false;
        if (s.count == 2u) {
            contains = summa_spitball__gjk_line(&s, &dir);
        } else if (s.count == 3u) {
            contains = summa_spitball__gjk_triangle(&s, &dir);
        } else {
            contains = summa_spitball__gjk_tetrahedron(&s, &dir);
        }
        if (contains) {
            *out_simplex = s;
            return true;
        }
    }
    return false;
}

static bool summa_spitball__expand_simplex_to_tetra(const SummaSpitballShape* const shape_a,
                                                    const SummaSpitballTransform    xf_a,
                                                    const SummaSpitballShape* const shape_b,
                                                    const SummaSpitballTransform    xf_b,
                                                    SummaSpitballSimplex* const     s) {
    if (s->count == 1u) {
        const SummaSpitballVec3 dirs[6] = {
            summa_spitball_vec3(1.0f, 0.0f, 0.0f),
            summa_spitball_vec3(-1.0f, 0.0f, 0.0f),
            summa_spitball_vec3(0.0f, 1.0f, 0.0f),
            summa_spitball_vec3(0.0f, -1.0f, 0.0f),
            summa_spitball_vec3(0.0f, 0.0f, 1.0f),
            summa_spitball_vec3(0.0f, 0.0f, -1.0f),
        };
        for (uint32_t i = 0u; i < 6u; i++) {
            const SummaSpitballMinkPt p = summa_spitball__support_mink(shape_a, xf_a, shape_b, xf_b, dirs[i]);
            if (summa_spitball_vec3_length_sq(summa_spitball_vec3_sub(p.v, s->pts[0].v)) > 1e-8f) {
                s->pts[1] = p;
                s->count  = 2u;
                break;
            }
        }
        if (s->count < 2u) {
            return false;
        }
    }

    if (s->count == 2u) {
        const SummaSpitballVec3 ab = summa_spitball_vec3_sub(s->pts[1].v, s->pts[0].v);
        SummaSpitballVec3       u  = {};
        SummaSpitballVec3       v  = {};
        summa_spitball_vec3_orthonormal_basis(summa_spitball_vec3_normalize(ab), &u, &v);
        const SummaSpitballVec3 cands[4] = {u, summa_spitball_vec3_neg(u), v, summa_spitball_vec3_neg(v)};
        const SummaSpitballVec3 n_ab     = summa_spitball_vec3_normalize(ab);
        for (uint32_t i = 0u; i < 4u; i++) {
            const SummaSpitballMinkPt p  = summa_spitball__support_mink(shape_a, xf_a, shape_b, xf_b, cands[i]);
            const SummaSpitballVec3   cr = summa_spitball_vec3_cross(n_ab, summa_spitball_vec3_sub(p.v, s->pts[0].v));
            if (summa_spitball_vec3_length_sq(cr) > 1e-8f) {
                s->pts[2] = p;
                s->count  = 3u;
                break;
            }
        }
        if (s->count < 3u) {
            return false;
        }
    }

    if (s->count == 3u) {
        const SummaSpitballVec3 tri_n = summa_spitball_vec3_normalize(summa_spitball_vec3_cross(
            summa_spitball_vec3_sub(s->pts[1].v, s->pts[0].v), summa_spitball_vec3_sub(s->pts[2].v, s->pts[0].v)));
        if (summa_spitball_vec3_length_sq(tri_n) <= 1e-12f) {
            return false;
        }
        SummaSpitballMinkPt p = summa_spitball__support_mink(shape_a, xf_a, shape_b, xf_b, tri_n);
        if (fabsf(summa_spitball_vec3_dot(summa_spitball_vec3_sub(p.v, s->pts[0].v), tri_n)) <= 1e-4f) {
            p = summa_spitball__support_mink(shape_a, xf_a, shape_b, xf_b, summa_spitball_vec3_neg(tri_n));
        }
        if (fabsf(summa_spitball_vec3_dot(summa_spitball_vec3_sub(p.v, s->pts[0].v), tri_n)) <= 1e-5f) {
            return false;
        }
        s->pts[3] = p;
        s->count  = 4u;
    }

    return true;
}

static SummaSpitballVec3 summa_spitball__barycentric_triangle(const SummaSpitballVec3 p,
                                                              const SummaSpitballVec3 a,
                                                              const SummaSpitballVec3 b,
                                                              const SummaSpitballVec3 c) {
    const SummaSpitballVec3 v0  = summa_spitball_vec3_sub(b, a);
    const SummaSpitballVec3 v1  = summa_spitball_vec3_sub(c, a);
    const SummaSpitballVec3 v2  = summa_spitball_vec3_sub(p, a);
    const double            d00 = (double)summa_spitball_vec3_dot(v0, v0);
    const double            d01 = (double)summa_spitball_vec3_dot(v0, v1);
    const double            d11 = (double)summa_spitball_vec3_dot(v1, v1);
    const double            d20 = (double)summa_spitball_vec3_dot(v2, v0);
    const double            d21 = (double)summa_spitball_vec3_dot(v2, v1);
    const double            den = d00 * d11 - d01 * d01;
    if (fabs(den) <= 1e-18) {
        return summa_spitball_vec3(1.0f / 3.0f, 1.0f / 3.0f, 1.0f / 3.0f);
    }
    double v         = (d11 * d20 - d01 * d21) / den;
    double w         = (d00 * d21 - d01 * d20) / den;
    double u         = 1.0 - v - w;
    u                = (u < 0.0) ? 0.0 : (u > 1.0 ? 1.0 : u);
    v                = (v < 0.0) ? 0.0 : (v > 1.0 ? 1.0 : v);
    w                = (w < 0.0) ? 0.0 : (w > 1.0 ? 1.0 : w);
    const double sum = u + v + w;
    if (sum > 1e-12) {
        u /= sum;
        v /= sum;
        w /= sum;
    }
    return summa_spitball_vec3((float)u, (float)v, (float)w);
}

static bool summa_spitball__epa_penetration(const SummaSpitballShape* const shape_a,
                                            const SummaSpitballTransform    xf_a,
                                            const SummaSpitballShape* const shape_b,
                                            const SummaSpitballTransform    xf_b,
                                            SummaSpitballSimplex* const     simplex,
                                            SummaSpitballVec3* const        out_normal,
                                            float* const                    out_depth,
                                            SummaSpitballVec3* const        out_point_a,
                                            SummaSpitballVec3* const        out_point_b) {
    if (!summa_spitball__expand_simplex_to_tetra(shape_a, xf_a, shape_b, xf_b, simplex)) {
        return false;
    }

    typedef struct {
        uint16_t i0;
        uint16_t i1;
        uint16_t i2;
        double   nx;
        double   ny;
        double   nz;
        double   dist;
        bool     alive;
    } EpaFace;

    typedef struct {
        uint16_t a;
        uint16_t b;
    } EpaEdge;

    SummaSpitballMinkPt verts[SUMMA_SPITBALL_EPA_MAX_VERTS] = {};
    EpaFace             faces[SUMMA_SPITBALL_EPA_MAX_FACES] = {};
    uint32_t            vert_count                          = 4u;
    uint32_t            face_count                          = 0u;

    for (uint32_t i = 0u; i < 4u; i++) {
        verts[i] = simplex->pts[i];
    }

    const SummaSpitballVec3 cen =
        summa_spitball_vec3_scale(summa_spitball_vec3_add(summa_spitball_vec3_add(verts[0].v, verts[1].v),
                                                          summa_spitball_vec3_add(verts[2].v, verts[3].v)),
                                  0.25f);

    const uint16_t init_idx[4][3] = {
        {0u, 1u, 2u},
        {0u, 3u, 1u},
        {0u, 2u, 3u},
        {1u, 3u, 2u},
    };
    for (uint32_t f = 0u; f < 4u; f++) {
        uint16_t                a   = init_idx[f][0];
        uint16_t                b   = init_idx[f][1];
        uint16_t                c   = init_idx[f][2];
        const SummaSpitballVec3 ab  = summa_spitball_vec3_sub(verts[b].v, verts[a].v);
        const SummaSpitballVec3 ac  = summa_spitball_vec3_sub(verts[c].v, verts[a].v);
        double                  nx  = (double)ab.y * ac.z - (double)ab.z * ac.y;
        double                  ny  = (double)ab.z * ac.x - (double)ab.x * ac.z;
        double                  nz  = (double)ab.x * ac.y - (double)ab.y * ac.x;
        const double            len = sqrt(nx * nx + ny * ny + nz * nz);
        if (len <= 1e-12) {
            return false;
        }
        nx /= len;
        ny /= len;
        nz /= len;
        const double to_face = nx * ((double)verts[a].v.x - cen.x) + ny * ((double)verts[a].v.y - cen.y) +
                               nz * ((double)verts[a].v.z - cen.z);
        if (to_face < 0.0) {
            const uint16_t tmp = b;
            b                  = c;
            c                  = tmp;
            nx                 = -nx;
            ny                 = -ny;
            nz                 = -nz;
        }
        const double dist = nx * verts[a].v.x + ny * verts[a].v.y + nz * verts[a].v.z;
        faces[face_count++] =
            (EpaFace){.i0 = a, .i1 = b, .i2 = c, .nx = nx, .ny = ny, .nz = nz, .dist = dist, .alive = true};
    }

    uint32_t best_face = 0u;
    for (uint32_t iter = 0u; iter < SUMMA_SPITBALL_EPA_MAX_ITER; iter++) {
        best_face        = UINT32_MAX;
        double best_dist = DBL_MAX;
        for (uint32_t f = 0u; f < face_count; f++) {
            if (faces[f].alive && faces[f].dist < best_dist) {
                best_dist = faces[f].dist;
                best_face = f;
            }
        }
        if (best_face == UINT32_MAX) {
            return false;
        }

        const SummaSpitballVec3 search_n =
            summa_spitball_vec3((float)faces[best_face].nx, (float)faces[best_face].ny, (float)faces[best_face].nz);
        const SummaSpitballMinkPt p = summa_spitball__support_mink(shape_a, xf_a, shape_b, xf_b, search_n);
        const double pdist = faces[best_face].nx * p.v.x + faces[best_face].ny * p.v.y + faces[best_face].nz * p.v.z;

        if (pdist - best_dist < 1e-5 || vert_count >= SUMMA_SPITBALL_EPA_MAX_VERTS) {
            break;
        }

        const uint16_t new_v = (uint16_t)vert_count;
        verts[vert_count++]  = p;

        EpaEdge  horizon[SUMMA_SPITBALL_EPA_MAX_FACES] = {};
        uint32_t horiz_count                           = 0u;
        for (uint32_t f = 0u; f < face_count; f++) {
            if (!faces[f].alive) {
                continue;
            }
            const SummaSpitballVec3 v0 = verts[faces[f].i0].v;
            const double            d  = faces[f].nx * ((double)p.v.x - v0.x) + faces[f].ny * ((double)p.v.y - v0.y) +
                                         faces[f].nz * ((double)p.v.z - v0.z);
            if (d > 1e-7) {
                const uint16_t e[3][2] = {
                    {faces[f].i0, faces[f].i1},
                    {faces[f].i1, faces[f].i2},
                    {faces[f].i2, faces[f].i0},
                };
                for (uint32_t ei = 0u; ei < 3u; ei++) {
                    const uint16_t ea      = e[ei][0];
                    const uint16_t eb      = e[ei][1];
                    bool           matched = false;
                    for (uint32_t hi = 0u; hi < horiz_count; hi++) {
                        if (horizon[hi].a == eb && horizon[hi].b == ea) {
                            horizon[hi] = horizon[--horiz_count];
                            matched     = true;
                            break;
                        }
                    }
                    if (!matched && horiz_count < SUMMA_SPITBALL_EPA_MAX_FACES) {
                        horizon[horiz_count++] = (EpaEdge){.a = ea, .b = eb};
                    }
                }
                faces[f].alive = false;
            }
        }

        /* Compact dead faces so we have room up to SUMMA_SPITBALL_EPA_MAX_FACES. */
        uint32_t write_idx = 0u;
        for (uint32_t f = 0u; f < face_count; f++) {
            if (faces[f].alive) {
                faces[write_idx++] = faces[f];
            }
        }
        face_count = write_idx;

        if (horiz_count == 0u) {
            break;
        }

        for (uint32_t hi = 0u; hi < horiz_count && face_count < SUMMA_SPITBALL_EPA_MAX_FACES; hi++) {
            uint16_t                a  = horizon[hi].a;
            uint16_t                b  = horizon[hi].b;
            const uint16_t          c  = new_v;
            const SummaSpitballVec3 ab = summa_spitball_vec3_sub(verts[b].v, verts[a].v);
            const SummaSpitballVec3 ac = summa_spitball_vec3_sub(verts[c].v, verts[a].v);
            double                  nx = (double)ab.y * ac.z - (double)ab.z * ac.y;
            double                  ny = (double)ab.z * ac.x - (double)ab.x * ac.z;
            double                  nz = (double)ab.x * ac.y - (double)ab.y * ac.x;
            const double            l  = sqrt(nx * nx + ny * ny + nz * nz);
            if (l <= 1e-12) {
                continue;
            }
            nx /= l;
            ny /= l;
            nz /= l;
            const double to_face = nx * ((double)verts[a].v.x - cen.x) + ny * ((double)verts[a].v.y - cen.y) +
                                   nz * ((double)verts[a].v.z - cen.z);
            if (to_face < 0.0) {
                const uint16_t tmp = a;
                a                  = b;
                b                  = tmp;
                nx                 = -nx;
                ny                 = -ny;
                nz                 = -nz;
            }
            const double dist = nx * verts[a].v.x + ny * verts[a].v.y + nz * verts[a].v.z;
            faces[face_count++] =
                (EpaFace){.i0 = a, .i1 = b, .i2 = c, .nx = nx, .ny = ny, .nz = nz, .dist = dist, .alive = true};
        }
    }

    best_face        = UINT32_MAX;
    double best_dist = DBL_MAX;
    for (uint32_t f = 0u; f < face_count; f++) {
        if (faces[f].alive && faces[f].dist < best_dist) {
            best_dist = faces[f].dist;
            best_face = f;
        }
    }
    if (best_face == UINT32_MAX) {
        return false;
    }

    const EpaFace           bf   = faces[best_face];
    const SummaSpitballVec3 nrm  = summa_spitball_vec3((float)bf.nx, (float)bf.ny, (float)bf.nz);
    const SummaSpitballVec3 proj = summa_spitball_vec3_scale(nrm, (float)bf.dist);
    const SummaSpitballVec3 bary =
        summa_spitball__barycentric_triangle(proj, verts[bf.i0].v, verts[bf.i1].v, verts[bf.i2].v);

    const SummaSpitballVec3 pa =
        summa_spitball_vec3_add(summa_spitball_vec3_scale(verts[bf.i0].a, bary.x),
                                summa_spitball_vec3_add(summa_spitball_vec3_scale(verts[bf.i1].a, bary.y),
                                                        summa_spitball_vec3_scale(verts[bf.i2].a, bary.z)));
    const SummaSpitballVec3 pb =
        summa_spitball_vec3_add(summa_spitball_vec3_scale(verts[bf.i0].b, bary.x),
                                summa_spitball_vec3_add(summa_spitball_vec3_scale(verts[bf.i1].b, bary.y),
                                                        summa_spitball_vec3_scale(verts[bf.i2].b, bary.z)));

    *out_normal  = nrm;
    *out_depth   = fmaxf((float)bf.dist, 0.0f);
    *out_point_a = pa;
    *out_point_b = pb;
    return true;
}

/* ── Face Polygon Extraction & Sutherland-Hodgman Clipping ───────────────── */

#define SUMMA_SPITBALL_MAX_POLY_VERTS 16u

typedef struct {
    SummaSpitballVec3 verts[SUMMA_SPITBALL_MAX_POLY_VERTS];
    uint32_t          feat_ids[SUMMA_SPITBALL_MAX_POLY_VERTS];
    uint32_t          count;
    SummaSpitballVec3 normal;
} SummaSpitballContactPoly;

static void summa_spitball__extract_box_face(const SummaSpitballShape* const shape,
                                             const SummaSpitballTransform    xf,
                                             const SummaSpitballVec3         world_dir,
                                             SummaSpitballContactPoly* const out_poly) {
    const SummaSpitballVec3 he      = shape->as.box.half_extents;
    const SummaSpitballVec3 local_d = summa_spitball_transform_inv_dir(xf, world_dir);
    const float             ax      = fabsf(local_d.x);
    const float             ay      = fabsf(local_d.y);
    const float             az      = fabsf(local_d.z);

    uint32_t axis = 0u;
    float    sign = (local_d.x >= 0.0f) ? 1.0f : -1.0f;
    if (ay >= ax && ay >= az) {
        axis = 1u;
        sign = (local_d.y >= 0.0f) ? 1.0f : -1.0f;
    } else if (az >= ax && az >= ay) {
        axis = 2u;
        sign = (local_d.z >= 0.0f) ? 1.0f : -1.0f;
    }

    const uint32_t    face_id      = axis * 2u + (sign > 0.0f ? 1u : 0u);
    SummaSpitballVec3 local_n      = summa_spitball_vec3_zero();
    SummaSpitballVec3 local_pts[4] = {};

    if (axis == 0u) {
        local_n = summa_spitball_vec3(sign, 0.0f, 0.0f);
        if (sign > 0.0f) {
            local_pts[0] = summa_spitball_vec3(he.x, -he.y, -he.z);
            local_pts[1] = summa_spitball_vec3(he.x, he.y, -he.z);
            local_pts[2] = summa_spitball_vec3(he.x, he.y, he.z);
            local_pts[3] = summa_spitball_vec3(he.x, -he.y, he.z);
        } else {
            local_pts[0] = summa_spitball_vec3(-he.x, -he.y, he.z);
            local_pts[1] = summa_spitball_vec3(-he.x, he.y, he.z);
            local_pts[2] = summa_spitball_vec3(-he.x, he.y, -he.z);
            local_pts[3] = summa_spitball_vec3(-he.x, -he.y, -he.z);
        }
    } else if (axis == 1u) {
        local_n = summa_spitball_vec3(0.0f, sign, 0.0f);
        if (sign > 0.0f) {
            local_pts[0] = summa_spitball_vec3(-he.x, he.y, -he.z);
            local_pts[1] = summa_spitball_vec3(-he.x, he.y, he.z);
            local_pts[2] = summa_spitball_vec3(he.x, he.y, he.z);
            local_pts[3] = summa_spitball_vec3(he.x, he.y, -he.z);
        } else {
            local_pts[0] = summa_spitball_vec3(-he.x, -he.y, he.z);
            local_pts[1] = summa_spitball_vec3(-he.x, -he.y, -he.z);
            local_pts[2] = summa_spitball_vec3(he.x, -he.y, -he.z);
            local_pts[3] = summa_spitball_vec3(he.x, -he.y, he.z);
        }
    } else {
        local_n = summa_spitball_vec3(0.0f, 0.0f, sign);
        if (sign > 0.0f) {
            local_pts[0] = summa_spitball_vec3(-he.x, -he.y, he.z);
            local_pts[1] = summa_spitball_vec3(he.x, -he.y, he.z);
            local_pts[2] = summa_spitball_vec3(he.x, he.y, he.z);
            local_pts[3] = summa_spitball_vec3(-he.x, he.y, he.z);
        } else {
            local_pts[0] = summa_spitball_vec3(he.x, -he.y, -he.z);
            local_pts[1] = summa_spitball_vec3(-he.x, -he.y, -he.z);
            local_pts[2] = summa_spitball_vec3(-he.x, he.y, -he.z);
            local_pts[3] = summa_spitball_vec3(he.x, he.y, -he.z);
        }
    }

    out_poly->count  = 4u;
    out_poly->normal = summa_spitball_transform_dir(xf, local_n);
    for (uint32_t i = 0u; i < 4u; i++) {
        out_poly->verts[i]    = summa_spitball_transform_point(xf, local_pts[i]);
        out_poly->feat_ids[i] = (face_id << 4u) | i;
    }
}

static bool summa_spitball__extract_hull_face(const SummaSpitballShape* const shape,
                                              const SummaSpitballTransform    xf,
                                              const SummaSpitballVec3         world_dir,
                                              SummaSpitballContactPoly* const out_poly) {
    if (shape->as.hull.face_count == 0u || shape->as.hull.vertex_count == 0u) {
        return false;
    }
    const SummaSpitballVec3 local_d = summa_spitball_transform_inv_dir(xf, world_dir);

    /* Find the support vertex first, then choose the face containing it most aligned with local_d. */
    uint32_t sup_v  = 0u;
    float    best_d = summa_spitball_vec3_dot(shape->as.hull.vertices[0], local_d);
    for (uint32_t i = 1u; i < shape->as.hull.vertex_count; i++) {
        const float d = summa_spitball_vec3_dot(shape->as.hull.vertices[i], local_d);
        if (d > best_d) {
            best_d = d;
            sup_v  = i;
        }
    }

    uint32_t best_f     = UINT32_MAX;
    float    best_align = -2.0f;
    for (uint32_t f = 0u; f < shape->as.hull.face_count; f++) {
        const SummaSpitballHullFace hf = shape->as.hull.faces[f];
        if (hf.v0 == sup_v || hf.v1 == sup_v || hf.v2 == sup_v) {
            const float align = summa_spitball_vec3_dot(hf.normal, local_d);
            if (align > best_align) {
                best_align = align;
                best_f     = f;
            }
        }
    }
    if (best_f == UINT32_MAX) {
        return false;
    }

    const SummaSpitballVec3 fn = shape->as.hull.faces[best_f].normal;
    const float plane_d        = summa_spitball_vec3_dot(shape->as.hull.vertices[shape->as.hull.faces[best_f].v0], fn);
    const float eps            = 1e-3f * fmaxf(shape->as.hull.bounding_radius, 1.0f);

    uint32_t          coplanar[SUMMA_SPITBALL_MAX_HULL_VERTICES] = {};
    uint32_t          co_count                                   = 0u;
    SummaSpitballVec3 center                                     = summa_spitball_vec3_zero();
    for (uint32_t i = 0u; i < shape->as.hull.vertex_count; i++) {
        const float d = summa_spitball_vec3_dot(shape->as.hull.vertices[i], fn) - plane_d;
        if (fabsf(d) <= eps) {
            coplanar[co_count++] = i;
            center               = summa_spitball_vec3_add(center, shape->as.hull.vertices[i]);
        }
    }
    if (co_count < 3u) {
        return false;
    }
    center = summa_spitball_vec3_scale(center, 1.0f / (float)co_count);

    /* Sort coplanar polygon vertices CCW around fn. */
    SummaSpitballVec3 u = {};
    SummaSpitballVec3 v = {};
    summa_spitball_vec3_orthonormal_basis(fn, &u, &v);
    float angles[SUMMA_SPITBALL_MAX_HULL_VERTICES] = {};
    for (uint32_t i = 0u; i < co_count; i++) {
        const SummaSpitballVec3 r = summa_spitball_vec3_sub(shape->as.hull.vertices[coplanar[i]], center);
        angles[i]                 = atan2f(summa_spitball_vec3_dot(r, v), summa_spitball_vec3_dot(r, u));
    }
    for (uint32_t i = 1u; i < co_count; i++) {
        const float    ka = angles[i];
        const uint32_t kv = coplanar[i];
        uint32_t       j  = i;
        while (j > 0u && angles[j - 1u] > ka) {
            angles[j]   = angles[j - 1u];
            coplanar[j] = coplanar[j - 1u];
            j--;
        }
        angles[j]   = ka;
        coplanar[j] = kv;
    }

    const uint32_t out_n = (co_count <= SUMMA_SPITBALL_MAX_POLY_VERTS) ? co_count : SUMMA_SPITBALL_MAX_POLY_VERTS;
    out_poly->count      = out_n;
    out_poly->normal     = summa_spitball_transform_dir(xf, fn);
    for (uint32_t i = 0u; i < out_n; i++) {
        const uint32_t vi     = coplanar[i];
        out_poly->verts[i]    = summa_spitball_transform_point(xf, shape->as.hull.vertices[vi]);
        out_poly->feat_ids[i] = 0x1000u + vi;
    }
    return true;
}

static bool summa_spitball__extract_shape_face(const SummaSpitballShape* const shape,
                                               const SummaSpitballTransform    xf,
                                               const SummaSpitballVec3         world_dir,
                                               SummaSpitballContactPoly* const out_poly) {
    if (shape->type == SUMMA_SPITBALL_SHAPE_BOX) {
        summa_spitball__extract_box_face(shape, xf, world_dir, out_poly);
        return true;
    }
    if (shape->type == SUMMA_SPITBALL_SHAPE_CONVEX_HULL) {
        return summa_spitball__extract_hull_face(shape, xf, world_dir, out_poly);
    }
    return false;
}

static uint32_t summa_spitball__clip_poly_against_plane(const SummaSpitballVec3* const in_pts,
                                                        const uint32_t* const          in_ids,
                                                        const uint32_t                 in_count,
                                                        const SummaSpitballVec3        plane_origin,
                                                        const SummaSpitballVec3        plane_normal,
                                                        const uint32_t                 edge_tag,
                                                        SummaSpitballVec3* const       out_pts,
                                                        uint32_t* const                out_ids) {
    if (in_count == 0u) {
        return 0u;
    }
    uint32_t out_count = 0u;

    /* For 2-point segment (capsule shaft), clip endpoints without closing loop back. */
    const uint32_t start_i = (in_count == 2u) ? 0u : (in_count - 1u);
    const uint32_t end_i   = (in_count == 2u) ? 1u : 0u;

    if (in_count == 2u) {
        const SummaSpitballVec3 a  = in_pts[0];
        const SummaSpitballVec3 b  = in_pts[1];
        const float             da = summa_spitball_vec3_dot(summa_spitball_vec3_sub(a, plane_origin), plane_normal);
        const float             db = summa_spitball_vec3_dot(summa_spitball_vec3_sub(b, plane_origin), plane_normal);
        if (da <= 1e-5f) {
            out_pts[out_count] = a;
            out_ids[out_count] = in_ids[0];
            out_count++;
        }
        if ((da <= 0.0f && db > 0.0f) || (da > 0.0f && db <= 0.0f)) {
            const float denom  = da - db;
            const float t      = (fabsf(denom) > 1e-12f) ? summa_spitball__clampf(da / denom, 0.0f, 1.0f) : 0.0f;
            out_pts[out_count] = summa_spitball_vec3_lerp(a, b, t);
            out_ids[out_count] = (edge_tag << 16u) | (in_ids[1] & 0xFFFFu);
            out_count++;
        }
        if (db <= 1e-5f && out_count < SUMMA_SPITBALL_MAX_POLY_VERTS) {
            out_pts[out_count] = b;
            out_ids[out_count] = in_ids[1];
            out_count++;
        }
        return out_count;
    }

    (void)end_i;
    SummaSpitballVec3 a   = in_pts[start_i];
    uint32_t          ida = in_ids[start_i];
    float             da  = summa_spitball_vec3_dot(summa_spitball_vec3_sub(a, plane_origin), plane_normal);
    for (uint32_t i = 0u; i < in_count; i++) {
        const SummaSpitballVec3 b   = in_pts[i];
        const uint32_t          idb = in_ids[i];
        const float             db  = summa_spitball_vec3_dot(summa_spitball_vec3_sub(b, plane_origin), plane_normal);

        if (db <= 1e-5f) {
            if (da > 1e-5f) {
                const float denom = da - db;
                const float t     = (fabsf(denom) > 1e-12f) ? summa_spitball__clampf(da / denom, 0.0f, 1.0f) : 0.0f;
                if (out_count < SUMMA_SPITBALL_MAX_POLY_VERTS) {
                    out_pts[out_count] = summa_spitball_vec3_lerp(a, b, t);
                    out_ids[out_count] = (edge_tag << 16u) | (ida & 0xFFFFu);
                    out_count++;
                }
            }
            if (out_count < SUMMA_SPITBALL_MAX_POLY_VERTS) {
                out_pts[out_count] = b;
                out_ids[out_count] = idb;
                out_count++;
            }
        } else if (da <= 1e-5f) {
            const float denom = da - db;
            const float t     = (fabsf(denom) > 1e-12f) ? summa_spitball__clampf(da / denom, 0.0f, 1.0f) : 0.0f;
            if (out_count < SUMMA_SPITBALL_MAX_POLY_VERTS) {
                out_pts[out_count] = summa_spitball_vec3_lerp(a, b, t);
                out_ids[out_count] = (edge_tag << 16u) | (idb & 0xFFFFu);
                out_count++;
            }
        }
        a   = b;
        ida = idb;
        da  = db;
    }
    return out_count;
}

typedef struct {
    SummaSpitballVec3 point_a;
    SummaSpitballVec3 point_b;
    float             depth;
    uint32_t          feature_id;
} SummaSpitballRawContact;

typedef struct {
    SummaSpitballVec3       normal; /* A -> B */
    SummaSpitballRawContact points[SUMMA_SPITBALL_MAX_MANIFOLD_POINTS];
    uint32_t                count;
} SummaSpitballManifoldResult;

static void summa_spitball__reduce_contacts(const SummaSpitballRawContact* const raw,
                                            const uint32_t                       raw_count,
                                            const SummaSpitballVec3              normal,
                                            SummaSpitballRawContact* const       out_pts,
                                            uint32_t* const                      out_count) {
    if (raw_count <= SUMMA_SPITBALL_MAX_MANIFOLD_POINTS) {
        if (raw_count > 0u) {
            memcpy(out_pts, raw, raw_count * sizeof(SummaSpitballRawContact));
        }
        *out_count = raw_count;
        return;
    }

    /* 1. Keep deepest contact point. */
    uint32_t i0 = 0u;
    for (uint32_t i = 1u; i < raw_count; i++) {
        if (raw[i].depth > raw[i0].depth) {
            i0 = i;
        }
    }

    /* 2. Furthest from i0. */
    uint32_t i1    = 0u;
    float    max_d = -1.0f;
    for (uint32_t i = 0u; i < raw_count; i++) {
        const float d2 = summa_spitball_vec3_length_sq(summa_spitball_vec3_sub(raw[i].point_a, raw[i0].point_a));
        if (d2 > max_d) {
            max_d = d2;
            i1    = i;
        }
    }

    /* 3. Maximize signed triangle area along contact normal. */
    uint32_t                i2       = i1;
    float                   max_area = -1.0f;
    const SummaSpitballVec3 e01      = summa_spitball_vec3_sub(raw[i1].point_a, raw[i0].point_a);
    for (uint32_t i = 0u; i < raw_count; i++) {
        if (i == i0 || i == i1) {
            continue;
        }
        const SummaSpitballVec3 e0i = summa_spitball_vec3_sub(raw[i].point_a, raw[i0].point_a);
        const float             a2  = fabsf(summa_spitball_vec3_dot(summa_spitball_vec3_cross(e01, e0i), normal));
        if (a2 > max_area) {
            max_area = a2;
            i2       = i;
        }
    }

    /* 4. Furthest outside triangle / maximizing quad area. */
    uint32_t i3       = i2;
    float    max_quad = -1.0f;
    for (uint32_t i = 0u; i < raw_count; i++) {
        if (i == i0 || i == i1 || i == i2) {
            continue;
        }
        const float a0    = fabsf(summa_spitball_vec3_dot(
            summa_spitball_vec3_cross(summa_spitball_vec3_sub(raw[i0].point_a, raw[i].point_a),
                                      summa_spitball_vec3_sub(raw[i1].point_a, raw[i].point_a)),
            normal));
        const float a1    = fabsf(summa_spitball_vec3_dot(
            summa_spitball_vec3_cross(summa_spitball_vec3_sub(raw[i1].point_a, raw[i].point_a),
                                      summa_spitball_vec3_sub(raw[i2].point_a, raw[i].point_a)),
            normal));
        const float a2    = fabsf(summa_spitball_vec3_dot(
            summa_spitball_vec3_cross(summa_spitball_vec3_sub(raw[i2].point_a, raw[i].point_a),
                                      summa_spitball_vec3_sub(raw[i0].point_a, raw[i].point_a)),
            normal));
        const float score = a0 + a1 + a2;
        if (score > max_quad) {
            max_quad = score;
            i3       = i;
        }
    }

    const uint32_t sel[4] = {i0, i1, i2, i3};
    uint32_t       unique = 0u;
    for (uint32_t k = 0u; k < 4u; k++) {
        bool seen = false;
        for (uint32_t j = 0u; j < unique; j++) {
            if (sel[k] == sel[j]) {
                seen = true;
                break;
            }
        }
        if (!seen) {
            out_pts[unique++] = raw[sel[k]];
        }
    }
    *out_count = unique;
}

static bool summa_spitball__clip_face_manifold(const SummaSpitballShape* const    shape_a,
                                               const SummaSpitballTransform       xf_a,
                                               const SummaSpitballShape* const    shape_b,
                                               const SummaSpitballTransform       xf_b,
                                               const SummaSpitballVec3            epa_normal,
                                               SummaSpitballManifoldResult* const out_res) {
    SummaSpitballContactPoly poly_a = {};
    SummaSpitballContactPoly poly_b = {};
    bool                     has_a  = summa_spitball__extract_shape_face(shape_a, xf_a, epa_normal, &poly_a);
    bool has_b = summa_spitball__extract_shape_face(shape_b, xf_b, summa_spitball_vec3_neg(epa_normal), &poly_b);

    /* Allow capsule shaft segment to clip against a flat box/hull reference face. */
    if (!has_a && shape_a->type == SUMMA_SPITBALL_SHAPE_CAPSULE && has_b) {
        const SummaSpitballVec3 axis = summa_spitball_transform_dir(xf_a, summa_spitball_vec3(0.0f, 1.0f, 0.0f));
        if (fabsf(summa_spitball_vec3_dot(axis, poly_b.normal)) < 0.1f) {
            const float             hh = shape_a->as.capsule.half_height;
            const SummaSpitballVec3 off =
                summa_spitball_vec3_scale(summa_spitball_vec3_neg(poly_b.normal), shape_a->as.capsule.radius);
            poly_a.verts[0] = summa_spitball_vec3_add(
                summa_spitball_transform_point(xf_a, summa_spitball_vec3(0.0f, -hh, 0.0f)), off);
            poly_a.verts[1] = summa_spitball_vec3_add(
                summa_spitball_transform_point(xf_a, summa_spitball_vec3(0.0f, hh, 0.0f)), off);
            poly_a.feat_ids[0] = 0x2000u;
            poly_a.feat_ids[1] = 0x2001u;
            poly_a.count       = 2u;
            poly_a.normal      = summa_spitball_vec3_neg(poly_b.normal);
            has_a              = true;
        }
    } else if (!has_b && shape_b->type == SUMMA_SPITBALL_SHAPE_CAPSULE && has_a) {
        const SummaSpitballVec3 axis = summa_spitball_transform_dir(xf_b, summa_spitball_vec3(0.0f, 1.0f, 0.0f));
        if (fabsf(summa_spitball_vec3_dot(axis, poly_a.normal)) < 0.1f) {
            const float             hh = shape_b->as.capsule.half_height;
            const SummaSpitballVec3 off =
                summa_spitball_vec3_scale(summa_spitball_vec3_neg(poly_a.normal), shape_b->as.capsule.radius);
            poly_b.verts[0] = summa_spitball_vec3_add(
                summa_spitball_transform_point(xf_b, summa_spitball_vec3(0.0f, -hh, 0.0f)), off);
            poly_b.verts[1] = summa_spitball_vec3_add(
                summa_spitball_transform_point(xf_b, summa_spitball_vec3(0.0f, hh, 0.0f)), off);
            poly_b.feat_ids[0] = 0x2000u;
            poly_b.feat_ids[1] = 0x2001u;
            poly_b.count       = 2u;
            poly_b.normal      = summa_spitball_vec3_neg(poly_a.normal);
            has_b              = true;
        }
    }

    if (!has_a || !has_b) {
        return false;
    }

    const float align_a = (poly_a.count >= 3u) ? summa_spitball_vec3_dot(poly_a.normal, epa_normal) : -2.0f;
    const float align_b =
        (poly_b.count >= 3u) ? summa_spitball_vec3_dot(poly_b.normal, summa_spitball_vec3_neg(epa_normal)) : -2.0f;
    const float best_align = (align_a > align_b) ? align_a : align_b;
    if (best_align < 0.85f) {
        /* Edge-edge or sharp corner contact: let EPA witness stand cleanly. */
        return false;
    }

    const bool                      ref_is_a = (0.98f * align_a + 0.001f >= align_b);
    const SummaSpitballContactPoly* ref      = ref_is_a ? &poly_a : &poly_b;
    const SummaSpitballContactPoly* inc      = ref_is_a ? &poly_b : &poly_a;

    /* Normal oriented strictly A -> B. */
    const SummaSpitballVec3 contact_normal = ref_is_a ? ref->normal : summa_spitball_vec3_neg(ref->normal);

    SummaSpitballVec3 buf0[SUMMA_SPITBALL_MAX_POLY_VERTS] = {};
    SummaSpitballVec3 buf1[SUMMA_SPITBALL_MAX_POLY_VERTS] = {};
    uint32_t          id0[SUMMA_SPITBALL_MAX_POLY_VERTS]  = {};
    uint32_t          id1[SUMMA_SPITBALL_MAX_POLY_VERTS]  = {};

    const uint32_t init_count =
        (inc->count <= SUMMA_SPITBALL_MAX_POLY_VERTS) ? inc->count : SUMMA_SPITBALL_MAX_POLY_VERTS;
    if (init_count > 0u) {
        memcpy(buf0, inc->verts, init_count * sizeof(SummaSpitballVec3));
        memcpy(id0, inc->feat_ids, init_count * sizeof(uint32_t));
    }
    uint32_t count = init_count;

    for (uint32_t i = 0u; i < ref->count && count > 0u; i++) {
        const uint32_t          next_i = (i + 1u) % ref->count;
        const SummaSpitballVec3 edge   = summa_spitball_vec3_sub(ref->verts[next_i], ref->verts[i]);
        const SummaSpitballVec3 side_n = summa_spitball_vec3_normalize(summa_spitball_vec3_cross(edge, ref->normal));
        if (summa_spitball_vec3_length_sq(side_n) <= 1e-12f) {
            continue;
        }
        /* Ensure side_n points outward from reference polygon. */
        const SummaSpitballVec3 opp   = ref->verts[(i + 2u) % ref->count];
        SummaSpitballVec3       out_n = side_n;
        if (summa_spitball_vec3_dot(summa_spitball_vec3_sub(opp, ref->verts[i]), out_n) > 0.0f) {
            out_n = summa_spitball_vec3_neg(out_n);
        }
        count = summa_spitball__clip_poly_against_plane(buf0, id0, count, ref->verts[i], out_n, i + 1u, buf1, id1);
        if (count > SUMMA_SPITBALL_MAX_POLY_VERTS) {
            count = SUMMA_SPITBALL_MAX_POLY_VERTS;
        }
        if (count > 0u) {
            memcpy(buf0, buf1, count * sizeof(SummaSpitballVec3));
            memcpy(id0, id1, count * sizeof(uint32_t));
        }
    }

    if (count == 0u) {
        return false;
    }

    SummaSpitballRawContact raw[SUMMA_SPITBALL_MAX_POLY_VERTS] = {};
    uint32_t                raw_count                          = 0u;
    const SummaSpitballVec3 ref_origin                         = ref->verts[0];

    for (uint32_t i = 0u; i < count; i++) {
        const float sep   = summa_spitball_vec3_dot(summa_spitball_vec3_sub(buf0[i], ref_origin), ref->normal);
        const float depth = -sep;
        if (depth >= -1e-4f) {
            const float             clamped_d = fmaxf(depth, 0.0f);
            SummaSpitballRawContact rc        = {};
            rc.depth                          = clamped_d;
            rc.feature_id                     = (ref_is_a ? 0x00000000u : 0x80000000u) ^ id0[i];
            if (ref_is_a) {
                rc.point_b = buf0[i];
                rc.point_a = summa_spitball_vec3_add(buf0[i], summa_spitball_vec3_scale(ref->normal, clamped_d));
            } else {
                rc.point_a = buf0[i];
                rc.point_b = summa_spitball_vec3_add(buf0[i], summa_spitball_vec3_scale(ref->normal, clamped_d));
            }
            raw[raw_count++] = rc;
        }
    }

    if (raw_count == 0u) {
        return false;
    }

    out_res->normal = contact_normal;
    summa_spitball__reduce_contacts(raw, raw_count, contact_normal, out_res->points, &out_res->count);
    return out_res->count > 0u;
}

/* ── Analytical Closest-Point & Narrowphase Pairs ────────────────────────── */

static void summa_spitball__closest_pts_segments(const SummaSpitballVec3  p1,
                                                 const SummaSpitballVec3  q1,
                                                 const SummaSpitballVec3  p2,
                                                 const SummaSpitballVec3  q2,
                                                 float* const             out_s,
                                                 float* const             out_t,
                                                 SummaSpitballVec3* const out_c1,
                                                 SummaSpitballVec3* const out_c2) {
    const SummaSpitballVec3 d1 = summa_spitball_vec3_sub(q1, p1);
    const SummaSpitballVec3 d2 = summa_spitball_vec3_sub(q2, p2);
    const SummaSpitballVec3 r  = summa_spitball_vec3_sub(p1, p2);
    const float             a  = summa_spitball_vec3_dot(d1, d1);
    const float             e  = summa_spitball_vec3_dot(d2, d2);
    const float             f  = summa_spitball_vec3_dot(d2, r);
    float                   s  = 0.0f;
    float                   t  = 0.0f;

    if (a <= 1e-12f && e <= 1e-12f) {
        s = 0.0f;
        t = 0.0f;
    } else if (a <= 1e-12f) {
        s = 0.0f;
        t = summa_spitball__clampf(f / e, 0.0f, 1.0f);
    } else {
        const float c = summa_spitball_vec3_dot(d1, r);
        if (e <= 1e-12f) {
            t = 0.0f;
            s = summa_spitball__clampf(-c / a, 0.0f, 1.0f);
        } else {
            const float b     = summa_spitball_vec3_dot(d1, d2);
            const float denom = a * e - b * b;
            s                 = (denom != 0.0f) ? summa_spitball__clampf((b * f - c * e) / denom, 0.0f, 1.0f) : 0.0f;
            t                 = (b * s + f) / e;
            if (t < 0.0f) {
                t = 0.0f;
                s = summa_spitball__clampf(-c / a, 0.0f, 1.0f);
            } else if (t > 1.0f) {
                t = 1.0f;
                s = summa_spitball__clampf((b - c) / a, 0.0f, 1.0f);
            }
        }
    }

    *out_s  = s;
    *out_t  = t;
    *out_c1 = summa_spitball_vec3_add(p1, summa_spitball_vec3_scale(d1, s));
    *out_c2 = summa_spitball_vec3_add(p2, summa_spitball_vec3_scale(d2, t));
}

static bool summa_spitball__collide_sphere_sphere(const SummaSpitballShape* const    a,
                                                  const SummaSpitballTransform       xf_a,
                                                  const SummaSpitballShape* const    b,
                                                  const SummaSpitballTransform       xf_b,
                                                  SummaSpitballManifoldResult* const out_res) {
    const SummaSpitballVec3 d       = summa_spitball_vec3_sub(xf_b.position, xf_a.position);
    const float             dist_sq = summa_spitball_vec3_length_sq(d);
    const float             r_sum   = a->as.sphere.radius + b->as.sphere.radius;
    if (dist_sq > r_sum * r_sum) {
        return false;
    }
    const float             dist = sqrtf(dist_sq);
    const SummaSpitballVec3 n =
        (dist > 1e-6f) ? summa_spitball_vec3_scale(d, 1.0f / dist) : summa_spitball_vec3(0.0f, 1.0f, 0.0f);
    out_res->normal    = n;
    out_res->count     = 1u;
    out_res->points[0] = (SummaSpitballRawContact){
        .point_a    = summa_spitball_vec3_add(xf_a.position, summa_spitball_vec3_scale(n, a->as.sphere.radius)),
        .point_b    = summa_spitball_vec3_sub(xf_b.position, summa_spitball_vec3_scale(n, b->as.sphere.radius)),
        .depth      = r_sum - dist,
        .feature_id = 0u,
    };
    return true;
}

static bool summa_spitball__collide_sphere_plane(const SummaSpitballShape* const    a,
                                                 const SummaSpitballTransform       xf_a,
                                                 const SummaSpitballShape* const    b,
                                                 const SummaSpitballTransform       xf_b,
                                                 SummaSpitballManifoldResult* const out_res) {
    (void)xf_b;
    const SummaSpitballVec3 pn    = b->as.plane.normal;
    const float             sdist = summa_spitball_vec3_dot(xf_a.position, pn) - b->as.plane.distance;
    const float             depth = a->as.sphere.radius - sdist;
    if (depth < 0.0f) {
        return false;
    }
    /* A is pushed +pn, so normal (A -> B) is -pn. */
    out_res->normal    = summa_spitball_vec3_neg(pn);
    out_res->count     = 1u;
    out_res->points[0] = (SummaSpitballRawContact){
        .point_a    = summa_spitball_vec3_sub(xf_a.position, summa_spitball_vec3_scale(pn, a->as.sphere.radius)),
        .point_b    = summa_spitball_vec3_sub(xf_a.position, summa_spitball_vec3_scale(pn, sdist)),
        .depth      = depth,
        .feature_id = 0u,
    };
    return true;
}

static bool summa_spitball__collide_sphere_box(const SummaSpitballShape* const    a,
                                               const SummaSpitballTransform       xf_a,
                                               const SummaSpitballShape* const    b,
                                               const SummaSpitballTransform       xf_b,
                                               SummaSpitballManifoldResult* const out_res) {
    const SummaSpitballVec3 local_c = summa_spitball_transform_inv_point(xf_b, xf_a.position);
    const SummaSpitballVec3 he      = b->as.box.half_extents;
    const SummaSpitballVec3 clamped = summa_spitball_vec3_clamp(local_c, summa_spitball_vec3_neg(he), he);
    const SummaSpitballVec3 diff    = summa_spitball_vec3_sub(local_c, clamped);
    const float             d2      = summa_spitball_vec3_length_sq(diff);
    const float             r       = a->as.sphere.radius;

    if (d2 > r * r) {
        return false;
    }

    SummaSpitballVec3 local_n_box_to_sphere = {};
    SummaSpitballVec3 local_b_pt            = clamped;
    float             depth                 = 0.0f;

    if (d2 > 1e-12f) {
        const float d         = sqrtf(d2);
        local_n_box_to_sphere = summa_spitball_vec3_scale(diff, 1.0f / d);
        depth                 = r - d;
    } else {
        /* Sphere center is inside the box: push out toward nearest face. */
        const float dx = he.x - fabsf(local_c.x);
        const float dy = he.y - fabsf(local_c.y);
        const float dz = he.z - fabsf(local_c.z);
        if (dx <= dy && dx <= dz) {
            const float sx        = (local_c.x >= 0.0f) ? 1.0f : -1.0f;
            local_n_box_to_sphere = summa_spitball_vec3(sx, 0.0f, 0.0f);
            local_b_pt.x          = sx * he.x;
            depth                 = dx + r;
        } else if (dy <= dz) {
            const float sy        = (local_c.y >= 0.0f) ? 1.0f : -1.0f;
            local_n_box_to_sphere = summa_spitball_vec3(0.0f, sy, 0.0f);
            local_b_pt.y          = sy * he.y;
            depth                 = dy + r;
        } else {
            const float sz        = (local_c.z >= 0.0f) ? 1.0f : -1.0f;
            local_n_box_to_sphere = summa_spitball_vec3(0.0f, 0.0f, sz);
            local_b_pt.z          = sz * he.z;
            depth                 = dz + r;
        }
    }

    /* Normal must point A (sphere) -> B (box). */
    const SummaSpitballVec3 world_n =
        summa_spitball_vec3_neg(summa_spitball_transform_dir(xf_b, local_n_box_to_sphere));
    out_res->normal    = world_n;
    out_res->count     = 1u;
    out_res->points[0] = (SummaSpitballRawContact){
        .point_a    = summa_spitball_vec3_add(xf_a.position, summa_spitball_vec3_scale(world_n, r)),
        .point_b    = summa_spitball_transform_point(xf_b, local_b_pt),
        .depth      = depth,
        .feature_id = 0u,
    };
    return true;
}

static bool summa_spitball__collide_sphere_capsule(const SummaSpitballShape* const    a,
                                                   const SummaSpitballTransform       xf_a,
                                                   const SummaSpitballShape* const    b,
                                                   const SummaSpitballTransform       xf_b,
                                                   SummaSpitballManifoldResult* const out_res) {
    const float             hh = b->as.capsule.half_height;
    const SummaSpitballVec3 p0 = summa_spitball_transform_point(xf_b, summa_spitball_vec3(0.0f, -hh, 0.0f));
    const SummaSpitballVec3 p1 = summa_spitball_transform_point(xf_b, summa_spitball_vec3(0.0f, hh, 0.0f));
    const SummaSpitballVec3 ab = summa_spitball_vec3_sub(p1, p0);
    const float             l2 = summa_spitball_vec3_length_sq(ab);
    const float t = (l2 > 1e-12f)
                        ? summa_spitball__clampf(
                              summa_spitball_vec3_dot(summa_spitball_vec3_sub(xf_a.position, p0), ab) / l2, 0.0f, 1.0f)
                        : 0.0f;
    const SummaSpitballVec3 closest = summa_spitball_vec3_add(p0, summa_spitball_vec3_scale(ab, t));
    const SummaSpitballVec3 d       = summa_spitball_vec3_sub(closest, xf_a.position);
    const float             dist_sq = summa_spitball_vec3_length_sq(d);
    const float             r_sum   = a->as.sphere.radius + b->as.capsule.radius;
    if (dist_sq > r_sum * r_sum) {
        return false;
    }
    const float             dist = sqrtf(dist_sq);
    const SummaSpitballVec3 n =
        (dist > 1e-6f) ? summa_spitball_vec3_scale(d, 1.0f / dist) : summa_spitball_vec3(0.0f, 1.0f, 0.0f);
    out_res->normal    = n;
    out_res->count     = 1u;
    out_res->points[0] = (SummaSpitballRawContact){
        .point_a    = summa_spitball_vec3_add(xf_a.position, summa_spitball_vec3_scale(n, a->as.sphere.radius)),
        .point_b    = summa_spitball_vec3_sub(closest, summa_spitball_vec3_scale(n, b->as.capsule.radius)),
        .depth      = r_sum - dist,
        .feature_id = 0u,
    };
    return true;
}

static bool summa_spitball__collide_box_plane(const SummaSpitballShape* const    a,
                                              const SummaSpitballTransform       xf_a,
                                              const SummaSpitballShape* const    b,
                                              const SummaSpitballTransform       xf_b,
                                              SummaSpitballManifoldResult* const out_res) {
    (void)xf_b;
    const SummaSpitballVec3 pn     = b->as.plane.normal;
    const float             pd     = b->as.plane.distance;
    const SummaSpitballVec3 he     = a->as.box.half_extents;
    const SummaSpitballVec3 normal = summa_spitball_vec3_neg(pn);

    SummaSpitballRawContact raw[8]    = {};
    uint32_t                raw_count = 0u;
    for (uint32_t i = 0u; i < 8u; i++) {
        const SummaSpitballVec3 local_c =
            summa_spitball_vec3((i & 1u) ? he.x : -he.x, (i & 2u) ? he.y : -he.y, (i & 4u) ? he.z : -he.z);
        const SummaSpitballVec3 wc    = summa_spitball_transform_point(xf_a, local_c);
        const float             sdist = summa_spitball_vec3_dot(wc, pn) - pd;
        if (sdist <= 1e-5f) {
            const float depth = fmaxf(-sdist, 0.0f);
            raw[raw_count++]  = (SummaSpitballRawContact){
                .point_a    = wc,
                .point_b    = summa_spitball_vec3_sub(wc, summa_spitball_vec3_scale(pn, sdist)),
                .depth      = depth,
                .feature_id = i,
            };
        }
    }
    if (raw_count == 0u) {
        return false;
    }
    out_res->normal = normal;
    summa_spitball__reduce_contacts(raw, raw_count, normal, out_res->points, &out_res->count);
    return out_res->count > 0u;
}

static bool summa_spitball__collide_capsule_plane(const SummaSpitballShape* const    a,
                                                  const SummaSpitballTransform       xf_a,
                                                  const SummaSpitballShape* const    b,
                                                  const SummaSpitballTransform       xf_b,
                                                  SummaSpitballManifoldResult* const out_res) {
    (void)xf_b;
    const SummaSpitballVec3 pn      = b->as.plane.normal;
    const float             pd      = b->as.plane.distance;
    const float             r       = a->as.capsule.radius;
    const float             hh      = a->as.capsule.half_height;
    const SummaSpitballVec3 ends[2] = {
        summa_spitball_transform_point(xf_a, summa_spitball_vec3(0.0f, -hh, 0.0f)),
        summa_spitball_transform_point(xf_a, summa_spitball_vec3(0.0f, hh, 0.0f)),
    };
    uint32_t count = 0u;
    for (uint32_t i = 0u; i < 2u; i++) {
        const float sdist = summa_spitball_vec3_dot(ends[i], pn) - pd;
        const float depth = r - sdist;
        if (depth >= 0.0f) {
            out_res->points[count++] = (SummaSpitballRawContact){
                .point_a    = summa_spitball_vec3_sub(ends[i], summa_spitball_vec3_scale(pn, r)),
                .point_b    = summa_spitball_vec3_sub(ends[i], summa_spitball_vec3_scale(pn, sdist)),
                .depth      = depth,
                .feature_id = i,
            };
        }
    }
    if (count == 0u) {
        return false;
    }
    out_res->normal = summa_spitball_vec3_neg(pn);
    out_res->count  = count;
    return true;
}

static bool summa_spitball__collide_hull_plane(const SummaSpitballShape* const    a,
                                               const SummaSpitballTransform       xf_a,
                                               const SummaSpitballShape* const    b,
                                               const SummaSpitballTransform       xf_b,
                                               SummaSpitballManifoldResult* const out_res) {
    (void)xf_b;
    const SummaSpitballVec3 pn     = b->as.plane.normal;
    const float             pd     = b->as.plane.distance;
    const SummaSpitballVec3 normal = summa_spitball_vec3_neg(pn);

    SummaSpitballRawContact raw[SUMMA_SPITBALL_MAX_HULL_VERTICES] = {};
    uint32_t                raw_count                             = 0u;
    for (uint32_t i = 0u; i < a->as.hull.vertex_count; i++) {
        const SummaSpitballVec3 wv    = summa_spitball_transform_point(xf_a, a->as.hull.vertices[i]);
        const float             sdist = summa_spitball_vec3_dot(wv, pn) - pd;
        if (sdist <= 1e-5f) {
            raw[raw_count++] = (SummaSpitballRawContact){
                .point_a    = wv,
                .point_b    = summa_spitball_vec3_sub(wv, summa_spitball_vec3_scale(pn, sdist)),
                .depth      = fmaxf(-sdist, 0.0f),
                .feature_id = i,
            };
        }
    }
    if (raw_count == 0u) {
        return false;
    }
    out_res->normal = normal;
    summa_spitball__reduce_contacts(raw, raw_count, normal, out_res->points, &out_res->count);
    return out_res->count > 0u;
}

static bool summa_spitball__collide_capsule_capsule(const SummaSpitballShape* const    a,
                                                    const SummaSpitballTransform       xf_a,
                                                    const SummaSpitballShape* const    b,
                                                    const SummaSpitballTransform       xf_b,
                                                    SummaSpitballManifoldResult* const out_res) {
    const float             hha = a->as.capsule.half_height;
    const float             hhb = b->as.capsule.half_height;
    const SummaSpitballVec3 p1  = summa_spitball_transform_point(xf_a, summa_spitball_vec3(0.0f, -hha, 0.0f));
    const SummaSpitballVec3 q1  = summa_spitball_transform_point(xf_a, summa_spitball_vec3(0.0f, hha, 0.0f));
    const SummaSpitballVec3 p2  = summa_spitball_transform_point(xf_b, summa_spitball_vec3(0.0f, -hhb, 0.0f));
    const SummaSpitballVec3 q2  = summa_spitball_transform_point(xf_b, summa_spitball_vec3(0.0f, hhb, 0.0f));

    float             s  = 0.0f;
    float             t  = 0.0f;
    SummaSpitballVec3 c1 = {};
    SummaSpitballVec3 c2 = {};
    summa_spitball__closest_pts_segments(p1, q1, p2, q2, &s, &t, &c1, &c2);

    const SummaSpitballVec3 diff    = summa_spitball_vec3_sub(c2, c1);
    const float             dist_sq = summa_spitball_vec3_length_sq(diff);
    const float             r_sum   = a->as.capsule.radius + b->as.capsule.radius;
    if (dist_sq > r_sum * r_sum) {
        return false;
    }

    const float       dist = sqrtf(dist_sq);
    SummaSpitballVec3 n    = {};
    if (dist > 1e-6f) {
        n = summa_spitball_vec3_scale(diff, 1.0f / dist);
    } else {
        const SummaSpitballVec3 u1 = summa_spitball_vec3_normalize(summa_spitball_vec3_sub(q1, p1));
        const SummaSpitballVec3 u2 = summa_spitball_vec3_normalize(summa_spitball_vec3_sub(q2, p2));
        n                          = summa_spitball_vec3_normalize(summa_spitball_vec3_cross(u1, u2));
        if (summa_spitball_vec3_length_sq(n) <= 1e-12f) {
            SummaSpitballVec3 dummy = {};
            summa_spitball_vec3_orthonormal_basis(
                (summa_spitball_vec3_length_sq(u1) > 0.5f) ? u1 : summa_spitball_vec3(0.0f, 1.0f, 0.0f), &n, &dummy);
        }
    }

    out_res->normal    = n;
    out_res->count     = 1u;
    out_res->points[0] = (SummaSpitballRawContact){
        .point_a    = summa_spitball_vec3_add(c1, summa_spitball_vec3_scale(n, a->as.capsule.radius)),
        .point_b    = summa_spitball_vec3_sub(c2, summa_spitball_vec3_scale(n, b->as.capsule.radius)),
        .depth      = r_sum - dist,
        .feature_id = 0u,
    };

    /* For nearly parallel overlapping capsules, add a second endpoint contact for resting stability. */
    const SummaSpitballVec3 d1 = summa_spitball_vec3_sub(q1, p1);
    const SummaSpitballVec3 d2 = summa_spitball_vec3_sub(q2, p2);
    const float             l1 = summa_spitball_vec3_length(d1);
    const float             l2 = summa_spitball_vec3_length(d2);
    if (l1 > 1e-4f && l2 > 1e-4f) {
        const SummaSpitballVec3 u1 = summa_spitball_vec3_scale(d1, 1.0f / l1);
        const SummaSpitballVec3 u2 = summa_spitball_vec3_scale(d2, 1.0f / l2);
        if (fabsf(summa_spitball_vec3_dot(u1, u2)) > 0.995f) {
            const float p2_proj = summa_spitball_vec3_dot(summa_spitball_vec3_sub(p2, p1), u1);
            const float q2_proj = summa_spitball_vec3_dot(summa_spitball_vec3_sub(q2, p1), u1);
            const float lo      = fmaxf(0.0f, fminf(p2_proj, q2_proj));
            const float hi      = fminf(l1, fmaxf(p2_proj, q2_proj));
            if (hi - lo > 1e-3f) {
                const SummaSpitballVec3 e0a = summa_spitball_vec3_add(p1, summa_spitball_vec3_scale(u1, lo));
                const SummaSpitballVec3 e1a = summa_spitball_vec3_add(p1, summa_spitball_vec3_scale(u1, hi));
                const float             t0  = summa_spitball__clampf(
                    summa_spitball_vec3_dot(summa_spitball_vec3_sub(e0a, p2), d2) / (l2 * l2), 0.0f, 1.0f);
                const float t1 = summa_spitball__clampf(
                    summa_spitball_vec3_dot(summa_spitball_vec3_sub(e1a, p2), d2) / (l2 * l2), 0.0f, 1.0f);
                const SummaSpitballVec3 e0b = summa_spitball_vec3_add(p2, summa_spitball_vec3_scale(d2, t0));
                const SummaSpitballVec3 e1b = summa_spitball_vec3_add(p2, summa_spitball_vec3_scale(d2, t1));
                const float             d0  = summa_spitball_vec3_distance(e0a, e0b);
                const float             d1v = summa_spitball_vec3_distance(e1a, e1b);
                if (d0 <= r_sum && d1v <= r_sum) {
                    out_res->count     = 2u;
                    out_res->points[0] = (SummaSpitballRawContact){
                        .point_a    = summa_spitball_vec3_add(e0a, summa_spitball_vec3_scale(n, a->as.capsule.radius)),
                        .point_b    = summa_spitball_vec3_sub(e0b, summa_spitball_vec3_scale(n, b->as.capsule.radius)),
                        .depth      = r_sum - d0,
                        .feature_id = 0u,
                    };
                    out_res->points[1] = (SummaSpitballRawContact){
                        .point_a    = summa_spitball_vec3_add(e1a, summa_spitball_vec3_scale(n, a->as.capsule.radius)),
                        .point_b    = summa_spitball_vec3_sub(e1b, summa_spitball_vec3_scale(n, b->as.capsule.radius)),
                        .depth      = r_sum - d1v,
                        .feature_id = 1u,
                    };
                }
            }
        }
    }
    return true;
}

static bool summa_spitball__collide_gjk_epa_clip(const SummaSpitballShape* const    a,
                                                 const SummaSpitballTransform       xf_a,
                                                 const SummaSpitballShape* const    b,
                                                 const SummaSpitballTransform       xf_b,
                                                 SummaSpitballManifoldResult* const out_res) {
    SummaSpitballSimplex simplex = {};
    if (!summa_spitball__gjk_intersect(a, xf_a, b, xf_b, &simplex)) {
        return false;
    }

    SummaSpitballVec3 epa_n = {};
    float             depth = 0.0f;
    SummaSpitballVec3 pa    = {};
    SummaSpitballVec3 pb    = {};
    if (!summa_spitball__epa_penetration(a, xf_a, b, xf_b, &simplex, &epa_n, &depth, &pa, &pb)) {
        return false;
    }

    if (summa_spitball__clip_face_manifold(a, xf_a, b, xf_b, epa_n, out_res)) {
        return true;
    }

    out_res->normal    = epa_n;
    out_res->count     = 1u;
    out_res->points[0] = (SummaSpitballRawContact){
        .point_a    = pa,
        .point_b    = pb,
        .depth      = depth,
        .feature_id = 0u,
    };
    return true;
}

static bool summa_spitball__collide_shapes(const SummaSpitballShape* const    shape_a,
                                           const SummaSpitballTransform       xf_a,
                                           const SummaSpitballShape* const    shape_b,
                                           const SummaSpitballTransform       xf_b,
                                           SummaSpitballManifoldResult* const out_res) {
    if (shape_a->type > shape_b->type) {
        if (!summa_spitball__collide_shapes(shape_b, xf_b, shape_a, xf_a, out_res)) {
            return false;
        }
        out_res->normal = summa_spitball_vec3_neg(out_res->normal);
        for (uint32_t i = 0u; i < out_res->count; i++) {
            const SummaSpitballVec3 tmp = out_res->points[i].point_a;
            out_res->points[i].point_a  = out_res->points[i].point_b;
            out_res->points[i].point_b  = tmp;
        }
        return true;
    }

    if (shape_a->type == SUMMA_SPITBALL_SHAPE_SPHERE) {
        if (shape_b->type == SUMMA_SPITBALL_SHAPE_SPHERE) {
            return summa_spitball__collide_sphere_sphere(shape_a, xf_a, shape_b, xf_b, out_res);
        }
        if (shape_b->type == SUMMA_SPITBALL_SHAPE_BOX) {
            return summa_spitball__collide_sphere_box(shape_a, xf_a, shape_b, xf_b, out_res);
        }
        if (shape_b->type == SUMMA_SPITBALL_SHAPE_CAPSULE) {
            return summa_spitball__collide_sphere_capsule(shape_a, xf_a, shape_b, xf_b, out_res);
        }
        if (shape_b->type == SUMMA_SPITBALL_SHAPE_PLANE) {
            return summa_spitball__collide_sphere_plane(shape_a, xf_a, shape_b, xf_b, out_res);
        }
        return summa_spitball__collide_gjk_epa_clip(shape_a, xf_a, shape_b, xf_b, out_res);
    }

    if (shape_a->type == SUMMA_SPITBALL_SHAPE_BOX) {
        if (shape_b->type == SUMMA_SPITBALL_SHAPE_PLANE) {
            return summa_spitball__collide_box_plane(shape_a, xf_a, shape_b, xf_b, out_res);
        }
        return summa_spitball__collide_gjk_epa_clip(shape_a, xf_a, shape_b, xf_b, out_res);
    }

    if (shape_a->type == SUMMA_SPITBALL_SHAPE_CAPSULE) {
        if (shape_b->type == SUMMA_SPITBALL_SHAPE_CAPSULE) {
            return summa_spitball__collide_capsule_capsule(shape_a, xf_a, shape_b, xf_b, out_res);
        }
        if (shape_b->type == SUMMA_SPITBALL_SHAPE_PLANE) {
            return summa_spitball__collide_capsule_plane(shape_a, xf_a, shape_b, xf_b, out_res);
        }
        return summa_spitball__collide_gjk_epa_clip(shape_a, xf_a, shape_b, xf_b, out_res);
    }

    if (shape_a->type == SUMMA_SPITBALL_SHAPE_PLANE) {
        if (shape_b->type == SUMMA_SPITBALL_SHAPE_PLANE) {
            return false;
        }
        /* shape_b == CONVEX_HULL; hull-plane expects hull as A, plane as B. */
        if (!summa_spitball__collide_hull_plane(shape_b, xf_b, shape_a, xf_a, out_res)) {
            return false;
        }
        out_res->normal = summa_spitball_vec3_neg(out_res->normal);
        for (uint32_t i = 0u; i < out_res->count; i++) {
            const SummaSpitballVec3 tmp = out_res->points[i].point_a;
            out_res->points[i].point_a  = out_res->points[i].point_b;
            out_res->points[i].point_b  = tmp;
        }
        return true;
    }

    return summa_spitball__collide_gjk_epa_clip(shape_a, xf_a, shape_b, xf_b, out_res);
}

/* ── Broadphase Pair Generation & Manifold Updating ──────────────────────── */

static bool
summa_spitball__can_bodies_collide(const SummaSpitballWorld* const world, const uint32_t idx_a, const uint32_t idx_b) {
    if (idx_a == idx_b) {
        return false;
    }
    const SummaSpitballBody* const a = &world->bodies[idx_a];
    const SummaSpitballBody* const b = &world->bodies[idx_b];
    if (!a->alive || !b->alive) {
        return false;
    }
    if ((a->collision_category & b->collision_mask) == 0u || (b->collision_category & a->collision_mask) == 0u) {
        return false;
    }
    const bool a_static = (a->type == SUMMA_SPITBALL_BODY_STATIC);
    const bool b_static = (b->type == SUMMA_SPITBALL_BODY_STATIC);
    if (a_static && b_static) {
        return false;
    }
    if (a->type != SUMMA_SPITBALL_BODY_DYNAMIC && b->type != SUMMA_SPITBALL_BODY_DYNAMIC) {
        return false;
    }
    /* Check collide_connected on active joints between A and B. */
    for (size_t ji = 0u; ji < world->joint_cap; ji++) {
        const SummaSpitballJoint* const j = &world->joints[ji];
        if (!j->alive || j->collide_connected) {
            continue;
        }
        const bool match = (j->body_a.index == idx_a && j->body_b.index == idx_b) ||
                           (j->body_a.index == idx_b && j->body_b.index == idx_a);
        if (match) {
            return false;
        }
    }
    return true;
}

static void summa_spitball__push_broadphase_pair(SummaSpitballWorld* const world, const uint32_t a, const uint32_t b) {
    const uint32_t lo = (a < b) ? a : b;
    const uint32_t hi = (a < b) ? b : a;
    if (world->broadphase_pair_count == world->broadphase_pair_cap) {
        const size_t next_cap = (world->broadphase_pair_cap == 0u) ? 128u : world->broadphase_pair_cap * 2u;
        SummaSpitballBroadphasePair* next = (SummaSpitballBroadphasePair*)summa_spitball__realloc(
            world->broadphase_pairs, next_cap, sizeof(SummaSpitballBroadphasePair));
        if (next == nullptr) {
            return;
        }
        world->broadphase_pairs    = next;
        world->broadphase_pair_cap = next_cap;
    }
    world->broadphase_pairs[world->broadphase_pair_count++] = (SummaSpitballBroadphasePair){.a = lo, .b = hi};
}

static void summa_spitball__collect_broadphase_pairs(SummaSpitballWorld* const world) {
    world->broadphase_pair_count = 0u;
    if (world->bvh.root == SUMMA_SPITBALL_BVH_NULL_NODE || world->bvh_stack == nullptr) {
        return;
    }

    for (size_t i = 0u; i < world->body_cap; i++) {
        const SummaSpitballBody* const a = &world->bodies[i];
        if (!a->alive || a->shape.type == SUMMA_SPITBALL_SHAPE_PLANE || a->bvh_proxy == SUMMA_SPITBALL_BVH_NULL_NODE) {
            continue;
        }
        const SummaSpitballAabb query_aabb = world->bvh.nodes[a->bvh_proxy].aabb;

        /* 1. Query BVH against other non-plane bodies (emit only idx < other_idx to avoid duplicates). */
        size_t sp              = 0u;
        world->bvh_stack[sp++] = world->bvh.root;
        while (sp > 0u) {
            const int32_t              nid = world->bvh_stack[--sp];
            const SummaSpitballBvhNode n   = world->bvh.nodes[nid];
            if (!summa_spitball_aabb_overlap(n.aabb, query_aabb)) {
                continue;
            }
            if (summa_spitball__bvh_is_leaf(&n)) {
                if ((uint32_t)i < n.body_index &&
                    summa_spitball__can_bodies_collide(world, (uint32_t)i, n.body_index)) {
                    summa_spitball__push_broadphase_pair(world, (uint32_t)i, n.body_index);
                }
            } else {
                if (sp + 2u > world->bvh_stack_cap) {
                    const size_t next_cap = world->bvh_stack_cap * 2u;
                    int32_t*     next = (int32_t*)summa_spitball__realloc(world->bvh_stack, next_cap, sizeof(int32_t));
                    if (next == nullptr) {
                        return;
                    }
                    world->bvh_stack     = next;
                    world->bvh_stack_cap = next_cap;
                }
                world->bvh_stack[sp++] = n.left;
                world->bvh_stack[sp++] = n.right;
            }
        }

        /* 2. Check against infinite plane bodies. */
        for (size_t pi = 0u; pi < world->plane_body_count; pi++) {
            const uint32_t p_idx = world->plane_body_indices[pi];
            if (summa_spitball__can_bodies_collide(world, (uint32_t)i, p_idx)) {
                summa_spitball__push_broadphase_pair(world, (uint32_t)i, p_idx);
            }
        }
    }
}

static void summa_spitball__update_manifolds(SummaSpitballWorld* const world) {
    for (size_t m = 0u; m < world->manifold_count; m++) {
        world->manifolds[m].touched_this_step = false;
    }

    summa_spitball__collect_broadphase_pairs(world);

    for (size_t pi = 0u; pi < world->broadphase_pair_count; pi++) {
        const uint32_t           idx_a = world->broadphase_pairs[pi].a;
        const uint32_t           idx_b = world->broadphase_pairs[pi].b;
        SummaSpitballBody* const a     = &world->bodies[idx_a];
        SummaSpitballBody* const b     = &world->bodies[idx_b];

        const uint64_t key          = summa_spitball__pair_key(idx_a, idx_b);
        const int32_t  existing_idx = summa_spitball__pair_map_find(world, key);

        const bool a_inactive =
            (a->type == SUMMA_SPITBALL_BODY_STATIC) || (a->type == SUMMA_SPITBALL_BODY_DYNAMIC && a->is_sleeping) ||
            (a->type == SUMMA_SPITBALL_BODY_KINEMATIC && summa_spitball_vec3_length_sq(a->linear_velocity) <= 1e-12f &&
             summa_spitball_vec3_length_sq(a->angular_velocity) <= 1e-12f);
        const bool b_inactive =
            (b->type == SUMMA_SPITBALL_BODY_STATIC) || (b->type == SUMMA_SPITBALL_BODY_DYNAMIC && b->is_sleeping) ||
            (b->type == SUMMA_SPITBALL_BODY_KINEMATIC && summa_spitball_vec3_length_sq(b->linear_velocity) <= 1e-12f &&
             summa_spitball_vec3_length_sq(b->angular_velocity) <= 1e-12f);

        if (a_inactive && b_inactive) {
            if (existing_idx >= 0) {
                world->manifolds[existing_idx].touched_this_step = true;
            }
            continue;
        }

        SummaSpitballManifoldResult res = {};
        if (!summa_spitball__collide_shapes(&a->shape, a->transform, &b->shape, b->transform, &res)) {
            continue;
        }

        const bool is_sensor = a->is_sensor || b->is_sensor;

        /* Wake sleeping dynamic partner when touched by an awake/moving non-sensor body. */
        if (!is_sensor) {
            if (a->type == SUMMA_SPITBALL_BODY_DYNAMIC && a->is_sleeping && !b_inactive) {
                a->is_sleeping = false;
                a->sleep_timer = 0.0f;
            }
            if (b->type == SUMMA_SPITBALL_BODY_DYNAMIC && b->is_sleeping && !a_inactive) {
                b->is_sleeping = false;
                b->sleep_timer = 0.0f;
            }
        }

        SummaSpitballManifoldEntry* entry = nullptr;
        if (existing_idx >= 0) {
            entry = &world->manifolds[existing_idx];
        } else {
            if (world->manifold_count == world->manifold_cap) {
                const size_t                next_cap = (world->manifold_cap == 0u) ? 64u : world->manifold_cap * 2u;
                SummaSpitballManifoldEntry* next     = (SummaSpitballManifoldEntry*)summa_spitball__realloc(
                    world->manifolds, next_cap, sizeof(SummaSpitballManifoldEntry));
                if (next == nullptr) {
                    continue;
                }
                world->manifolds    = next;
                world->manifold_cap = next_cap;
            }
            const size_t new_idx   = world->manifold_count++;
            entry                  = &world->manifolds[new_idx];
            *entry                 = (SummaSpitballManifoldEntry){};
            entry->key             = key;
            entry->idx_a           = idx_a;
            entry->idx_b           = idx_b;
            entry->manifold.body_a = (SummaSpitballBodyId){.index = idx_a, .generation = a->generation};
            entry->manifold.body_b = (SummaSpitballBodyId){.index = idx_b, .generation = b->generation};
            summa_spitball__pair_map_set(world, key, (uint32_t)new_idx);
        }

        const SummaSpitballContactManifold old_m = entry->manifold;
        SummaSpitballVec3                  t0    = {};
        SummaSpitballVec3                  t1    = {};
        summa_spitball_vec3_orthonormal_basis(res.normal, &t0, &t1);

        entry->manifold.normal      = res.normal;
        entry->manifold.t0          = t0;
        entry->manifold.t1          = t1;
        entry->manifold.point_count = res.count;
        entry->manifold.friction    = summa_spitball__safe_sqrtf(fmaxf(a->friction, 0.0f) * fmaxf(b->friction, 0.0f));
        entry->manifold.restitution = fmaxf(a->restitution, b->restitution);
        entry->manifold.is_sensor   = is_sensor;
        entry->touching             = true;
        entry->touched_this_step    = true;

        for (uint32_t i = 0u; i < res.count; i++) {
            const SummaSpitballRawContact rc    = res.points[i];
            const SummaSpitballVec3       loc_a = summa_spitball_transform_inv_point(a->transform, rc.point_a);
            const SummaSpitballVec3       loc_b = summa_spitball_transform_inv_point(b->transform, rc.point_b);
            float                         jn    = 0.0f;
            float                         jt0   = 0.0f;
            float                         jt1   = 0.0f;

            /* Warm-start matching by feature_id first, then close local anchor fallback. */
            int32_t match = -1;
            for (uint32_t oi = 0u; oi < old_m.point_count; oi++) {
                if (old_m.points[oi].feature_id == rc.feature_id) {
                    const float da2 =
                        summa_spitball_vec3_length_sq(summa_spitball_vec3_sub(loc_a, old_m.points[oi].local_anchor_a));
                    if (da2 < 0.04f) {
                        match = (int32_t)oi;
                        break;
                    }
                }
            }
            if (match < 0) {
                float best_d2 = 0.0025f;
                for (uint32_t oi = 0u; oi < old_m.point_count; oi++) {
                    const float da2 =
                        summa_spitball_vec3_length_sq(summa_spitball_vec3_sub(loc_a, old_m.points[oi].local_anchor_a));
                    const float db2 =
                        summa_spitball_vec3_length_sq(summa_spitball_vec3_sub(loc_b, old_m.points[oi].local_anchor_b));
                    if (da2 < best_d2 && db2 < 0.01f) {
                        best_d2 = da2;
                        match   = (int32_t)oi;
                    }
                }
            }

            if (match >= 0) {
                const SummaSpitballContactPoint* const op = &old_m.points[match];
                jn                                        = op->normal_impulse;
                const SummaSpitballVec3 old_tang =
                    summa_spitball_vec3_add(summa_spitball_vec3_scale(old_m.t0, op->tangent_impulse0),
                                            summa_spitball_vec3_scale(old_m.t1, op->tangent_impulse1));
                jt0 = summa_spitball_vec3_dot(old_tang, t0);
                jt1 = summa_spitball_vec3_dot(old_tang, t1);
            }

            entry->manifold.points[i] = (SummaSpitballContactPoint){
                .world_point_a    = rc.point_a,
                .world_point_b    = rc.point_b,
                .local_anchor_a   = loc_a,
                .local_anchor_b   = loc_b,
                .depth            = rc.depth,
                .normal_impulse   = jn,
                .tangent_impulse0 = jt0,
                .tangent_impulse1 = jt1,
                .feature_id       = rc.feature_id,
            };
        }
    }

    for (size_t m = 0u; m < world->manifold_count; m++) {
        if (!world->manifolds[m].touched_this_step) {
            world->manifolds[m].touching = false;
        }
    }
}

/* ── Sequential Impulse Solver: Contacts & Joints ────────────────────────── */

static float summa_spitball__effective_mass_dir(const SummaSpitballBody* const a,
                                                const SummaSpitballBody* const b,
                                                const SummaSpitballVec3        ra,
                                                const SummaSpitballVec3        rb,
                                                const SummaSpitballVec3        dir) {
    float                   k    = summa_spitball_vec3_dot(dir, summa_spitball_vec3_mul(a->inv_mass_vec, dir)) +
                                   summa_spitball_vec3_dot(dir, summa_spitball_vec3_mul(b->inv_mass_vec, dir));
    const SummaSpitballVec3 ra_x = summa_spitball_vec3_cross(ra, dir);
    const SummaSpitballVec3 rb_x = summa_spitball_vec3_cross(rb, dir);
    k += summa_spitball_vec3_dot(ra_x, summa_spitball_mat3_mul_vec3(a->world_inv_inertia, ra_x));
    k += summa_spitball_vec3_dot(rb_x, summa_spitball_mat3_mul_vec3(b->world_inv_inertia, rb_x));
    return (k > 1e-12f) ? (1.0f / k) : 0.0f;
}

static float summa_spitball__effective_ang_mass(const SummaSpitballBody* const a,
                                                const SummaSpitballBody* const b,
                                                const SummaSpitballVec3        axis) {
    const float k = summa_spitball_vec3_dot(axis, summa_spitball_mat3_mul_vec3(a->world_inv_inertia, axis)) +
                    summa_spitball_vec3_dot(axis, summa_spitball_mat3_mul_vec3(b->world_inv_inertia, axis));
    return (k > 1e-12f) ? (1.0f / k) : 0.0f;
}

static SummaSpitballMat3 summa_spitball__skew(const SummaSpitballVec3 r) {
    return (SummaSpitballMat3){
        .cols =
            {
                summa_spitball_vec3(0.0f, r.z, -r.y),
                summa_spitball_vec3(-r.z, 0.0f, r.x),
                summa_spitball_vec3(r.y, -r.x, 0.0f),
            },
    };
}

static SummaSpitballMat3 summa_spitball__point_k_matrix(const SummaSpitballBody* const a,
                                                        const SummaSpitballBody* const b,
                                                        const SummaSpitballVec3        ra,
                                                        const SummaSpitballVec3        rb) {
    SummaSpitballMat3       k   = summa_spitball_mat3_diag(summa_spitball_vec3_add(a->inv_mass_vec, b->inv_mass_vec));
    const SummaSpitballMat3 sa  = summa_spitball__skew(ra);
    const SummaSpitballMat3 sb  = summa_spitball__skew(rb);
    const SummaSpitballMat3 tia = summa_spitball_mat3_mul(sa, summa_spitball_mat3_mul(a->world_inv_inertia, sa));
    const SummaSpitballMat3 tib = summa_spitball_mat3_mul(sb, summa_spitball_mat3_mul(b->world_inv_inertia, sb));
    for (uint32_t c = 0u; c < 3u; c++) {
        k.cols[c] = summa_spitball_vec3_sub(k.cols[c], summa_spitball_vec3_add(tia.cols[c], tib.cols[c]));
    }
    return k;
}

static void summa_spitball__apply_impulse_pair(SummaSpitballBody* const a,
                                               SummaSpitballBody* const b,
                                               const SummaSpitballVec3  ra,
                                               const SummaSpitballVec3  rb,
                                               const SummaSpitballVec3  impulse) {
    if (a->type == SUMMA_SPITBALL_BODY_DYNAMIC && !a->is_sleeping) {
        a->linear_velocity =
            summa_spitball_vec3_sub(a->linear_velocity, summa_spitball_vec3_mul(a->inv_mass_vec, impulse));
        a->angular_velocity = summa_spitball_vec3_sub(
            a->angular_velocity,
            summa_spitball_mat3_mul_vec3(a->world_inv_inertia, summa_spitball_vec3_cross(ra, impulse)));
    }
    if (b->type == SUMMA_SPITBALL_BODY_DYNAMIC && !b->is_sleeping) {
        b->linear_velocity =
            summa_spitball_vec3_add(b->linear_velocity, summa_spitball_vec3_mul(b->inv_mass_vec, impulse));
        b->angular_velocity = summa_spitball_vec3_add(
            b->angular_velocity,
            summa_spitball_mat3_mul_vec3(b->world_inv_inertia, summa_spitball_vec3_cross(rb, impulse)));
    }
}

static void summa_spitball__apply_ang_impulse_pair(SummaSpitballBody* const a,
                                                   SummaSpitballBody* const b,
                                                   const SummaSpitballVec3  ang_impulse) {
    if (a->type == SUMMA_SPITBALL_BODY_DYNAMIC && !a->is_sleeping) {
        a->angular_velocity = summa_spitball_vec3_sub(a->angular_velocity,
                                                      summa_spitball_mat3_mul_vec3(a->world_inv_inertia, ang_impulse));
    }
    if (b->type == SUMMA_SPITBALL_BODY_DYNAMIC && !b->is_sleeping) {
        b->angular_velocity = summa_spitball_vec3_add(b->angular_velocity,
                                                      summa_spitball_mat3_mul_vec3(b->world_inv_inertia, ang_impulse));
    }
}

static SummaSpitballVec3 summa_spitball__rel_vel_at(const SummaSpitballBody* const a,
                                                    const SummaSpitballBody* const b,
                                                    const SummaSpitballVec3        ra,
                                                    const SummaSpitballVec3        rb) {
    const SummaSpitballVec3 va =
        summa_spitball_vec3_add(a->linear_velocity, summa_spitball_vec3_cross(a->angular_velocity, ra));
    const SummaSpitballVec3 vb =
        summa_spitball_vec3_add(b->linear_velocity, summa_spitball_vec3_cross(b->angular_velocity, rb));
    return summa_spitball_vec3_sub(vb, va);
}

static void summa_spitball__prepare_contacts(SummaSpitballWorld* const world) {
    const float warm = world->config.warm_start_scale;
    for (size_t m = 0u; m < world->manifold_count; m++) {
        SummaSpitballManifoldEntry* const me = &world->manifolds[m];
        if (!me->touching || me->manifold.is_sensor) {
            continue;
        }
        SummaSpitballBody* const a = &world->bodies[me->idx_a];
        SummaSpitballBody* const b = &world->bodies[me->idx_b];
        if ((a->type != SUMMA_SPITBALL_BODY_DYNAMIC || a->is_sleeping) &&
            (b->type != SUMMA_SPITBALL_BODY_DYNAMIC || b->is_sleeping)) {
            continue;
        }

        const SummaSpitballVec3 n  = me->manifold.normal;
        const SummaSpitballVec3 t0 = me->manifold.t0;
        const SummaSpitballVec3 t1 = me->manifold.t1;

        for (uint32_t i = 0u; i < me->manifold.point_count; i++) {
            SummaSpitballContactPoint* const cp = &me->manifold.points[i];
            const SummaSpitballVec3          mid =
                summa_spitball_vec3_scale(summa_spitball_vec3_add(cp->world_point_a, cp->world_point_b), 0.5f);
            const SummaSpitballVec3 ra = summa_spitball_vec3_sub(mid, a->transform.position);
            const SummaSpitballVec3 rb = summa_spitball_vec3_sub(mid, b->transform.position);

            me->normal_mass[i]   = summa_spitball__effective_mass_dir(a, b, ra, rb, n);
            me->tangent_mass0[i] = summa_spitball__effective_mass_dir(a, b, ra, rb, t0);
            me->tangent_mass1[i] = summa_spitball__effective_mass_dir(a, b, ra, rb, t1);

            const SummaSpitballVec3 v_rel = summa_spitball__rel_vel_at(a, b, ra, rb);
            const float             vn    = summa_spitball_vec3_dot(v_rel, n);
            me->restitution_bias[i] =
                (vn < -world->config.restitution_threshold) ? (me->manifold.restitution * vn) : 0.0f;

            if (warm > 0.0f) {
                cp->normal_impulse *= warm;
                cp->tangent_impulse0 *= warm;
                cp->tangent_impulse1 *= warm;
                const SummaSpitballVec3 p = summa_spitball_vec3_add(
                    summa_spitball_vec3_scale(n, cp->normal_impulse),
                    summa_spitball_vec3_add(summa_spitball_vec3_scale(t0, cp->tangent_impulse0),
                                            summa_spitball_vec3_scale(t1, cp->tangent_impulse1)));
                summa_spitball__apply_impulse_pair(a, b, ra, rb, p);
            } else {
                cp->normal_impulse   = 0.0f;
                cp->tangent_impulse0 = 0.0f;
                cp->tangent_impulse1 = 0.0f;
            }
        }
    }
}

static void summa_spitball__solve_contacts_velocity(SummaSpitballWorld* const world) {
    for (size_t m = 0u; m < world->manifold_count; m++) {
        SummaSpitballManifoldEntry* const me = &world->manifolds[m];
        if (!me->touching || me->manifold.is_sensor) {
            continue;
        }
        SummaSpitballBody* const a = &world->bodies[me->idx_a];
        SummaSpitballBody* const b = &world->bodies[me->idx_b];
        if ((a->type != SUMMA_SPITBALL_BODY_DYNAMIC || a->is_sleeping) &&
            (b->type != SUMMA_SPITBALL_BODY_DYNAMIC || b->is_sleeping)) {
            continue;
        }

        const SummaSpitballVec3 n  = me->manifold.normal;
        const SummaSpitballVec3 t0 = me->manifold.t0;
        const SummaSpitballVec3 t1 = me->manifold.t1;
        const float             mu = me->manifold.friction;

        for (uint32_t i = 0u; i < me->manifold.point_count; i++) {
            SummaSpitballContactPoint* const cp = &me->manifold.points[i];
            const SummaSpitballVec3          mid =
                summa_spitball_vec3_scale(summa_spitball_vec3_add(cp->world_point_a, cp->world_point_b), 0.5f);
            const SummaSpitballVec3 ra = summa_spitball_vec3_sub(mid, a->transform.position);
            const SummaSpitballVec3 rb = summa_spitball_vec3_sub(mid, b->transform.position);

            /* 1. Normal impulse. */
            const SummaSpitballVec3 v_rel  = summa_spitball__rel_vel_at(a, b, ra, rb);
            const float             vn     = summa_spitball_vec3_dot(v_rel, n);
            const float             djn    = -(vn + me->restitution_bias[i]) * me->normal_mass[i];
            const float             old_jn = cp->normal_impulse;
            cp->normal_impulse             = fmaxf(old_jn + djn, 0.0f);
            const float apply_jn           = cp->normal_impulse - old_jn;
            if (apply_jn != 0.0f) {
                summa_spitball__apply_impulse_pair(a, b, ra, rb, summa_spitball_vec3_scale(n, apply_jn));
            }

            /* 2. 2-tangent isotropic Coulomb friction cone. */
            const SummaSpitballVec3 v_rel2 = summa_spitball__rel_vel_at(a, b, ra, rb);
            const float             djt0   = -summa_spitball_vec3_dot(v_rel2, t0) * me->tangent_mass0[i];
            const float             djt1   = -summa_spitball_vec3_dot(v_rel2, t1) * me->tangent_mass1[i];
            float                   new_t0 = cp->tangent_impulse0 + djt0;
            float                   new_t1 = cp->tangent_impulse1 + djt1;
            const float             max_f  = mu * cp->normal_impulse;
            const float             t_sq   = new_t0 * new_t0 + new_t1 * new_t1;
            if (t_sq > max_f * max_f) {
                const float t_len = sqrtf(t_sq);
                const float scale = (t_len > 1e-12f) ? (max_f / t_len) : 0.0f;
                new_t0 *= scale;
                new_t1 *= scale;
            }
            const float apply_t0 = new_t0 - cp->tangent_impulse0;
            const float apply_t1 = new_t1 - cp->tangent_impulse1;
            cp->tangent_impulse0 = new_t0;
            cp->tangent_impulse1 = new_t1;

            if (apply_t0 != 0.0f || apply_t1 != 0.0f) {
                const SummaSpitballVec3 pt = summa_spitball_vec3_add(summa_spitball_vec3_scale(t0, apply_t0),
                                                                     summa_spitball_vec3_scale(t1, apply_t1));
                summa_spitball__apply_impulse_pair(a, b, ra, rb, pt);
            }
        }
    }
}

static void summa_spitball__solve_contacts_position(SummaSpitballWorld* const world, const float sub_dt) {
    if (sub_dt <= 0.0f) {
        return;
    }
    const float beta = world->config.baumgarte_beta;
    const float slop = world->config.penetration_slop;

    for (uint32_t iter = 0u; iter < world->config.position_iterations; iter++) {
        for (size_t m = 0u; m < world->manifold_count; m++) {
            const SummaSpitballManifoldEntry* const me = &world->manifolds[m];
            if (!me->touching || me->manifold.is_sensor) {
                continue;
            }
            SummaSpitballBody* const a = &world->bodies[me->idx_a];
            SummaSpitballBody* const b = &world->bodies[me->idx_b];
            if ((a->type != SUMMA_SPITBALL_BODY_DYNAMIC || a->is_sleeping) &&
                (b->type != SUMMA_SPITBALL_BODY_DYNAMIC || b->is_sleeping)) {
                continue;
            }
            const SummaSpitballVec3 n = me->manifold.normal;
            for (uint32_t i = 0u; i < me->manifold.point_count; i++) {
                const SummaSpitballContactPoint* const cp = &me->manifold.points[i];
                const SummaSpitballVec3                mid =
                    summa_spitball_vec3_scale(summa_spitball_vec3_add(cp->world_point_a, cp->world_point_b), 0.5f);
                const SummaSpitballVec3 ra = summa_spitball_vec3_sub(mid, a->transform.position);
                const SummaSpitballVec3 rb = summa_spitball_vec3_sub(mid, b->transform.position);

                const SummaSpitballVec3 pva =
                    summa_spitball_vec3_add(a->pseudo_v, summa_spitball_vec3_cross(a->pseudo_w, ra));
                const SummaSpitballVec3 pvb =
                    summa_spitball_vec3_add(b->pseudo_v, summa_spitball_vec3_cross(b->pseudo_w, rb));
                const float pvn = summa_spitball_vec3_dot(summa_spitball_vec3_sub(pvb, pva), n);

                const float target_v = fminf((beta / sub_dt) * fmaxf(cp->depth - slop, 0.0f), 10.0f);
                const float djn      = (target_v - pvn) * me->normal_mass[i];
                if (djn <= 0.0f) {
                    continue;
                }
                const SummaSpitballVec3 p = summa_spitball_vec3_scale(n, djn);
                if (a->type == SUMMA_SPITBALL_BODY_DYNAMIC && !a->is_sleeping) {
                    a->pseudo_v = summa_spitball_vec3_sub(a->pseudo_v, summa_spitball_vec3_mul(a->inv_mass_vec, p));
                    a->pseudo_w = summa_spitball_vec3_sub(
                        a->pseudo_w,
                        summa_spitball_mat3_mul_vec3(a->world_inv_inertia, summa_spitball_vec3_cross(ra, p)));
                }
                if (b->type == SUMMA_SPITBALL_BODY_DYNAMIC && !b->is_sleeping) {
                    b->pseudo_v = summa_spitball_vec3_add(b->pseudo_v, summa_spitball_vec3_mul(b->inv_mass_vec, p));
                    b->pseudo_w = summa_spitball_vec3_add(
                        b->pseudo_w,
                        summa_spitball_mat3_mul_vec3(b->world_inv_inertia, summa_spitball_vec3_cross(rb, p)));
                }
            }
        }
    }
}

/* ── Joints Prepare & Solve ──────────────────────────────────────────────── */

static float summa_spitball__compute_hinge_angle_bodies(const SummaSpitballJoint* const j,
                                                        const SummaSpitballBody* const  a,
                                                        const SummaSpitballBody* const  b) {
    const SummaSpitballVec3 ax =
        summa_spitball_vec3_normalize(summa_spitball_transform_dir(a->transform, j->local_axis_a));
    const SummaSpitballVec3 ua =
        summa_spitball_vec3_normalize(summa_spitball_transform_dir(a->transform, j->local_u_a));
    const SummaSpitballVec3 va = summa_spitball_vec3_cross(ax, ua);
    const SummaSpitballVec3 ub =
        summa_spitball_vec3_normalize(summa_spitball_transform_dir(b->transform, j->local_u_b));
    return atan2f(summa_spitball_vec3_dot(ub, va), summa_spitball_vec3_dot(ub, ua));
}

static void summa_spitball__prepare_joints(SummaSpitballWorld* const world, const float sub_dt) {
    const float warm   = world->config.warm_start_scale;
    const float beta   = world->config.baumgarte_beta;
    const float inv_dt = (sub_dt > 0.0f) ? (1.0f / sub_dt) : 0.0f;

    for (size_t ji = 0u; ji < world->joint_cap; ji++) {
        SummaSpitballJoint* const j = &world->joints[ji];
        if (!j->alive) {
            continue;
        }
        SummaSpitballBody* const a = summa_spitball__get_body_mut(world, j->body_a);
        SummaSpitballBody* const b = summa_spitball__get_body_mut(world, j->body_b);
        if (a == nullptr || b == nullptr) {
            continue;
        }
        if ((a->type != SUMMA_SPITBALL_BODY_DYNAMIC || a->is_sleeping) &&
            (b->type != SUMMA_SPITBALL_BODY_DYNAMIC || b->is_sleeping)) {
            continue;
        }

        j->r_a                     = summa_spitball_transform_dir(a->transform, j->local_anchor_a);
        j->r_b                     = summa_spitball_transform_dir(b->transform, j->local_anchor_b);
        const SummaSpitballVec3 pa = summa_spitball_vec3_add(a->transform.position, j->r_a);
        const SummaSpitballVec3 pb = summa_spitball_vec3_add(b->transform.position, j->r_b);

        switch (j->type) {
        case SUMMA_SPITBALL_JOINT_POINT: {
            const SummaSpitballMat3 k = summa_spitball__point_k_matrix(a, b, j->r_a, j->r_b);
            if (!summa_spitball_mat3_inverse(k, &j->k_inv)) {
                j->k_inv = summa_spitball_mat3_zero();
            }
            const SummaSpitballVec3 c_err = summa_spitball_vec3_sub(pb, pa);
            j->bias_vec                   = summa_spitball_vec3_scale(c_err, beta * inv_dt);
            if (warm > 0.0f) {
                j->impulse3 = summa_spitball_vec3_scale(j->impulse3, warm);
                summa_spitball__apply_impulse_pair(a, b, j->r_a, j->r_b, j->impulse3);
            } else {
                j->impulse3 = summa_spitball_vec3_zero();
            }
            break;
        }
        case SUMMA_SPITBALL_JOINT_DISTANCE: {
            const SummaSpitballVec3 d    = summa_spitball_vec3_sub(pb, pa);
            const float             dist = summa_spitball_vec3_length(d);
            j->world_axis =
                (dist > 1e-6f) ? summa_spitball_vec3_scale(d, 1.0f / dist) : summa_spitball_vec3(0.0f, 1.0f, 0.0f);
            j->eff_scalar  = summa_spitball__effective_mass_dir(a, b, j->r_a, j->r_b, j->world_axis);
            j->bias_scalar = beta * inv_dt * (dist - j->rest_length);
            if (warm > 0.0f) {
                j->impulse_s[0] *= warm;
                summa_spitball__apply_impulse_pair(
                    a, b, j->r_a, j->r_b, summa_spitball_vec3_scale(j->world_axis, j->impulse_s[0]));
            } else {
                j->impulse_s[0] = 0.0f;
            }
            break;
        }
        case SUMMA_SPITBALL_JOINT_SPRING: {
            const SummaSpitballVec3 d    = summa_spitball_vec3_sub(pb, pa);
            const float             dist = summa_spitball_vec3_length(d);
            j->world_axis =
                (dist > 1e-6f) ? summa_spitball_vec3_scale(d, 1.0f / dist) : summa_spitball_vec3(0.0f, 1.0f, 0.0f);
            float inv_m =
                summa_spitball_vec3_dot(j->world_axis, summa_spitball_vec3_mul(a->inv_mass_vec, j->world_axis)) +
                summa_spitball_vec3_dot(j->world_axis, summa_spitball_vec3_mul(b->inv_mass_vec, j->world_axis));
            const SummaSpitballVec3 ra_x = summa_spitball_vec3_cross(j->r_a, j->world_axis);
            const SummaSpitballVec3 rb_x = summa_spitball_vec3_cross(j->r_b, j->world_axis);
            inv_m += summa_spitball_vec3_dot(ra_x, summa_spitball_mat3_mul_vec3(a->world_inv_inertia, ra_x));
            inv_m += summa_spitball_vec3_dot(rb_x, summa_spitball_mat3_mul_vec3(b->world_inv_inertia, rb_x));

            const float denom_kc = j->damping + sub_dt * j->stiffness;
            if (denom_kc > 1e-12f && sub_dt > 0.0f) {
                j->soft_gamma  = 1.0f / (sub_dt * denom_kc);
                j->bias_scalar = (j->stiffness / denom_kc) * (dist - j->rest_length);
                j->eff_scalar  = (inv_m + j->soft_gamma > 1e-12f) ? (1.0f / (inv_m + j->soft_gamma)) : 0.0f;
            } else {
                j->soft_gamma  = 0.0f;
                j->bias_scalar = 0.0f;
                j->eff_scalar  = 0.0f;
            }
            if (warm > 0.0f) {
                j->impulse_s[0] *= warm;
                summa_spitball__apply_impulse_pair(
                    a, b, j->r_a, j->r_b, summa_spitball_vec3_scale(j->world_axis, j->impulse_s[0]));
            } else {
                j->impulse_s[0] = 0.0f;
            }
            break;
        }
        case SUMMA_SPITBALL_JOINT_HINGE: {
            const SummaSpitballMat3 k = summa_spitball__point_k_matrix(a, b, j->r_a, j->r_b);
            if (!summa_spitball_mat3_inverse(k, &j->k_inv)) {
                j->k_inv = summa_spitball_mat3_zero();
            }
            j->bias_vec = summa_spitball_vec3_scale(summa_spitball_vec3_sub(pb, pa), beta * inv_dt);

            const SummaSpitballVec3 ax_a =
                summa_spitball_vec3_normalize(summa_spitball_transform_dir(a->transform, j->local_axis_a));
            const SummaSpitballVec3 ax_b =
                summa_spitball_vec3_normalize(summa_spitball_transform_dir(b->transform, j->local_axis_b));
            SummaSpitballVec3 u = {};
            SummaSpitballVec3 v = {};
            summa_spitball_vec3_orthonormal_basis(ax_a, &u, &v);
            j->world_axis = ax_a;
            j->perp_u     = u;
            j->perp_v     = v;

            const SummaSpitballVec3 e_ang = summa_spitball_vec3_cross(ax_a, ax_b);
            j->hinge_eff_u                = summa_spitball__effective_ang_mass(a, b, u);
            j->hinge_eff_v                = summa_spitball__effective_ang_mass(a, b, v);
            j->hinge_eff_ax               = summa_spitball__effective_ang_mass(a, b, ax_a);
            j->hinge_bias_u               = beta * inv_dt * summa_spitball_vec3_dot(e_ang, u);
            j->hinge_bias_v               = beta * inv_dt * summa_spitball_vec3_dot(e_ang, v);

            j->limit_dir  = 0;
            j->limit_bias = 0.0f;
            if (j->enable_limits) {
                const float angle = summa_spitball__compute_hinge_angle_bodies(j, a, b);
                if (angle < j->lower_limit) {
                    j->limit_dir  = 1;
                    j->limit_bias = beta * inv_dt * (angle - j->lower_limit);
                } else if (angle > j->upper_limit) {
                    j->limit_dir  = -1;
                    j->limit_bias = beta * inv_dt * (angle - j->upper_limit);
                } else {
                    j->impulse_s[3] = 0.0f;
                }
            } else {
                j->impulse_s[3] = 0.0f;
            }
            if (!j->enable_motor) {
                j->impulse_s[2] = 0.0f;
            }

            if (warm > 0.0f) {
                j->impulse3 = summa_spitball_vec3_scale(j->impulse3, warm);
                j->impulse_s[0] *= warm;
                j->impulse_s[1] *= warm;
                j->impulse_s[2] *= warm;
                j->impulse_s[3] *= warm;
                summa_spitball__apply_impulse_pair(a, b, j->r_a, j->r_b, j->impulse3);
                const SummaSpitballVec3 ang_p =
                    summa_spitball_vec3_add(summa_spitball_vec3_add(summa_spitball_vec3_scale(u, j->impulse_s[0]),
                                                                    summa_spitball_vec3_scale(v, j->impulse_s[1])),
                                            summa_spitball_vec3_scale(ax_a, j->impulse_s[2] + j->impulse_s[3]));
                summa_spitball__apply_ang_impulse_pair(a, b, ang_p);
            } else {
                j->impulse3     = summa_spitball_vec3_zero();
                j->impulse_s[0] = 0.0f;
                j->impulse_s[1] = 0.0f;
                j->impulse_s[2] = 0.0f;
                j->impulse_s[3] = 0.0f;
            }
            break;
        }
        case SUMMA_SPITBALL_JOINT_SLIDER: {
            const SummaSpitballVec3 ax =
                summa_spitball_vec3_normalize(summa_spitball_transform_dir(a->transform, j->local_axis_a));
            SummaSpitballVec3 u = {};
            SummaSpitballVec3 v = {};
            summa_spitball_vec3_orthonormal_basis(ax, &u, &v);
            j->world_axis = ax;
            j->perp_u     = u;
            j->perp_v     = v;
            j->r_a_eff    = summa_spitball_vec3_sub(pb, a->transform.position);

            const SummaSpitballVec3 diff = summa_spitball_vec3_sub(pb, pa);
            j->slider_eff_u              = summa_spitball__effective_mass_dir(a, b, j->r_a_eff, j->r_b, u);
            j->slider_eff_v              = summa_spitball__effective_mass_dir(a, b, j->r_a_eff, j->r_b, v);
            j->eff_scalar                = summa_spitball__effective_mass_dir(a, b, j->r_a_eff, j->r_b, ax);
            j->slider_bias_u             = beta * inv_dt * summa_spitball_vec3_dot(diff, u);
            j->slider_bias_v             = beta * inv_dt * summa_spitball_vec3_dot(diff, v);

            /* 3-DOF rotation lock. */
            SummaSpitballMat3 k_rot = {};
            for (uint32_t c = 0u; c < 3u; c++) {
                k_rot.cols[c] = summa_spitball_vec3_add(a->world_inv_inertia.cols[c], b->world_inv_inertia.cols[c]);
            }
            if (!summa_spitball_mat3_inverse(k_rot, &j->k_rot_inv)) {
                j->k_rot_inv = summa_spitball_mat3_zero();
            }
            const SummaSpitballQuat target_q = summa_spitball_quat_mul(a->transform.rotation, j->ref_rel_rot);
            SummaSpitballQuat       q_err =
                summa_spitball_quat_mul(b->transform.rotation, summa_spitball_quat_conjugate(target_q));
            if (q_err.w < 0.0f) {
                q_err = summa_spitball_quat(-q_err.x, -q_err.y, -q_err.z, -q_err.w);
            }
            const SummaSpitballVec3 e_rot = summa_spitball_vec3(2.0f * q_err.x, 2.0f * q_err.y, 2.0f * q_err.z);
            j->ang_bias_vec               = summa_spitball_vec3_scale(e_rot, beta * inv_dt);

            j->limit_dir  = 0;
            j->limit_bias = 0.0f;
            if (j->enable_limits) {
                const float slide_pos = summa_spitball_vec3_dot(diff, ax);
                if (slide_pos < j->lower_limit) {
                    j->limit_dir  = 1;
                    j->limit_bias = beta * inv_dt * (slide_pos - j->lower_limit);
                } else if (slide_pos > j->upper_limit) {
                    j->limit_dir  = -1;
                    j->limit_bias = beta * inv_dt * (slide_pos - j->upper_limit);
                } else {
                    j->impulse_s[3] = 0.0f;
                }
            } else {
                j->impulse_s[3] = 0.0f;
            }
            if (!j->enable_motor) {
                j->impulse_s[2] = 0.0f;
            }

            if (warm > 0.0f) {
                j->ang_impulse3 = summa_spitball_vec3_scale(j->ang_impulse3, warm);
                j->impulse_s[0] *= warm;
                j->impulse_s[1] *= warm;
                j->impulse_s[2] *= warm;
                j->impulse_s[3] *= warm;
                const SummaSpitballVec3 lin_p =
                    summa_spitball_vec3_add(summa_spitball_vec3_add(summa_spitball_vec3_scale(u, j->impulse_s[0]),
                                                                    summa_spitball_vec3_scale(v, j->impulse_s[1])),
                                            summa_spitball_vec3_scale(ax, j->impulse_s[2] + j->impulse_s[3]));
                summa_spitball__apply_impulse_pair(a, b, j->r_a_eff, j->r_b, lin_p);
                summa_spitball__apply_ang_impulse_pair(a, b, j->ang_impulse3);
            } else {
                j->ang_impulse3 = summa_spitball_vec3_zero();
                j->impulse_s[0] = 0.0f;
                j->impulse_s[1] = 0.0f;
                j->impulse_s[2] = 0.0f;
                j->impulse_s[3] = 0.0f;
            }
            break;
        }
        default:
            break;
        }
    }
}

static void summa_spitball__solve_joints_velocity(SummaSpitballWorld* const world, const float sub_dt) {
    for (size_t ji = 0u; ji < world->joint_cap; ji++) {
        SummaSpitballJoint* const j = &world->joints[ji];
        if (!j->alive) {
            continue;
        }
        SummaSpitballBody* const a = summa_spitball__get_body_mut(world, j->body_a);
        SummaSpitballBody* const b = summa_spitball__get_body_mut(world, j->body_b);
        if (a == nullptr || b == nullptr) {
            continue;
        }
        if ((a->type != SUMMA_SPITBALL_BODY_DYNAMIC || a->is_sleeping) &&
            (b->type != SUMMA_SPITBALL_BODY_DYNAMIC || b->is_sleeping)) {
            continue;
        }

        switch (j->type) {
        case SUMMA_SPITBALL_JOINT_POINT: {
            const SummaSpitballVec3 v_rel = summa_spitball__rel_vel_at(a, b, j->r_a, j->r_b);
            const SummaSpitballVec3 rhs   = summa_spitball_vec3_neg(summa_spitball_vec3_add(v_rel, j->bias_vec));
            const SummaSpitballVec3 dp    = summa_spitball_mat3_mul_vec3(j->k_inv, rhs);
            j->impulse3                   = summa_spitball_vec3_add(j->impulse3, dp);
            summa_spitball__apply_impulse_pair(a, b, j->r_a, j->r_b, dp);
            break;
        }
        case SUMMA_SPITBALL_JOINT_DISTANCE: {
            const float vn = summa_spitball_vec3_dot(summa_spitball__rel_vel_at(a, b, j->r_a, j->r_b), j->world_axis);
            const float dp = -(vn + j->bias_scalar) * j->eff_scalar;
            j->impulse_s[0] += dp;
            summa_spitball__apply_impulse_pair(a, b, j->r_a, j->r_b, summa_spitball_vec3_scale(j->world_axis, dp));
            break;
        }
        case SUMMA_SPITBALL_JOINT_SPRING: {
            const float vn = summa_spitball_vec3_dot(summa_spitball__rel_vel_at(a, b, j->r_a, j->r_b), j->world_axis);
            const float dp = -(vn + j->bias_scalar + j->soft_gamma * j->impulse_s[0]) * j->eff_scalar;
            j->impulse_s[0] += dp;
            summa_spitball__apply_impulse_pair(a, b, j->r_a, j->r_b, summa_spitball_vec3_scale(j->world_axis, dp));
            break;
        }
        case SUMMA_SPITBALL_JOINT_HINGE: {
            /* 3-DOF position. */
            const SummaSpitballVec3 v_rel = summa_spitball__rel_vel_at(a, b, j->r_a, j->r_b);
            const SummaSpitballVec3 rhs   = summa_spitball_vec3_neg(summa_spitball_vec3_add(v_rel, j->bias_vec));
            const SummaSpitballVec3 dp    = summa_spitball_mat3_mul_vec3(j->k_inv, rhs);
            j->impulse3                   = summa_spitball_vec3_add(j->impulse3, dp);
            summa_spitball__apply_impulse_pair(a, b, j->r_a, j->r_b, dp);

            /* 2-DOF axis alignment. */
            SummaSpitballVec3 w_rel = summa_spitball_vec3_sub(b->angular_velocity, a->angular_velocity);
            const float       du    = -(summa_spitball_vec3_dot(w_rel, j->perp_u) + j->hinge_bias_u) * j->hinge_eff_u;
            j->impulse_s[0] += du;
            summa_spitball__apply_ang_impulse_pair(a, b, summa_spitball_vec3_scale(j->perp_u, du));

            w_rel          = summa_spitball_vec3_sub(b->angular_velocity, a->angular_velocity);
            const float dv = -(summa_spitball_vec3_dot(w_rel, j->perp_v) + j->hinge_bias_v) * j->hinge_eff_v;
            j->impulse_s[1] += dv;
            summa_spitball__apply_ang_impulse_pair(a, b, summa_spitball_vec3_scale(j->perp_v, dv));

            /* Motor along hinge axis. */
            if (j->enable_motor) {
                w_rel             = summa_spitball_vec3_sub(b->angular_velocity, a->angular_velocity);
                const float wax   = summa_spitball_vec3_dot(w_rel, j->world_axis);
                const float dm    = -(wax - j->motor_speed) * j->hinge_eff_ax;
                const float max_i = fmaxf(j->max_motor_force, 0.0f) * sub_dt;
                const float old_m = j->impulse_s[2];
                j->impulse_s[2]   = summa_spitball__clampf(old_m + dm, -max_i, max_i);
                const float app_m = j->impulse_s[2] - old_m;
                if (app_m != 0.0f) {
                    summa_spitball__apply_ang_impulse_pair(a, b, summa_spitball_vec3_scale(j->world_axis, app_m));
                }
            }

            /* Angular limits. */
            if (j->limit_dir != 0) {
                w_rel             = summa_spitball_vec3_sub(b->angular_velocity, a->angular_velocity);
                const float wax   = summa_spitball_vec3_dot(w_rel, j->world_axis);
                const float dl    = -(wax + j->limit_bias) * j->hinge_eff_ax;
                const float old_l = j->impulse_s[3];
                if (j->limit_dir > 0) {
                    j->impulse_s[3] = fmaxf(old_l + dl, 0.0f);
                } else {
                    j->impulse_s[3] = fminf(old_l + dl, 0.0f);
                }
                const float app_l = j->impulse_s[3] - old_l;
                if (app_l != 0.0f) {
                    summa_spitball__apply_ang_impulse_pair(a, b, summa_spitball_vec3_scale(j->world_axis, app_l));
                }
            }
            break;
        }
        case SUMMA_SPITBALL_JOINT_SLIDER: {
            /* 2-DOF perpendicular position. */
            SummaSpitballVec3 v_rel = summa_spitball__rel_vel_at(a, b, j->r_a_eff, j->r_b);
            const float       du = -(summa_spitball_vec3_dot(v_rel, j->perp_u) + j->slider_bias_u) * j->slider_eff_u;
            j->impulse_s[0] += du;
            summa_spitball__apply_impulse_pair(a, b, j->r_a_eff, j->r_b, summa_spitball_vec3_scale(j->perp_u, du));

            v_rel          = summa_spitball__rel_vel_at(a, b, j->r_a_eff, j->r_b);
            const float dv = -(summa_spitball_vec3_dot(v_rel, j->perp_v) + j->slider_bias_v) * j->slider_eff_v;
            j->impulse_s[1] += dv;
            summa_spitball__apply_impulse_pair(a, b, j->r_a_eff, j->r_b, summa_spitball_vec3_scale(j->perp_v, dv));

            /* 3-DOF rotation lock. */
            const SummaSpitballVec3 w_rel = summa_spitball_vec3_sub(b->angular_velocity, a->angular_velocity);
            const SummaSpitballVec3 rhs   = summa_spitball_vec3_neg(summa_spitball_vec3_add(w_rel, j->ang_bias_vec));
            const SummaSpitballVec3 dang  = summa_spitball_mat3_mul_vec3(j->k_rot_inv, rhs);
            j->ang_impulse3               = summa_spitball_vec3_add(j->ang_impulse3, dang);
            summa_spitball__apply_ang_impulse_pair(a, b, dang);

            /* Motor along slide axis. */
            if (j->enable_motor) {
                v_rel             = summa_spitball__rel_vel_at(a, b, j->r_a_eff, j->r_b);
                const float vax   = summa_spitball_vec3_dot(v_rel, j->world_axis);
                const float dm    = -(vax - j->motor_speed) * j->eff_scalar;
                const float max_i = fmaxf(j->max_motor_force, 0.0f) * sub_dt;
                const float old_m = j->impulse_s[2];
                j->impulse_s[2]   = summa_spitball__clampf(old_m + dm, -max_i, max_i);
                const float app_m = j->impulse_s[2] - old_m;
                if (app_m != 0.0f) {
                    summa_spitball__apply_impulse_pair(
                        a, b, j->r_a_eff, j->r_b, summa_spitball_vec3_scale(j->world_axis, app_m));
                }
            }

            /* Linear limits along slide axis. */
            if (j->limit_dir != 0) {
                v_rel             = summa_spitball__rel_vel_at(a, b, j->r_a_eff, j->r_b);
                const float vax   = summa_spitball_vec3_dot(v_rel, j->world_axis);
                const float dl    = -(vax + j->limit_bias) * j->eff_scalar;
                const float old_l = j->impulse_s[3];
                if (j->limit_dir > 0) {
                    j->impulse_s[3] = fmaxf(old_l + dl, 0.0f);
                } else {
                    j->impulse_s[3] = fminf(old_l + dl, 0.0f);
                }
                const float app_l = j->impulse_s[3] - old_l;
                if (app_l != 0.0f) {
                    summa_spitball__apply_impulse_pair(
                        a, b, j->r_a_eff, j->r_b, summa_spitball_vec3_scale(j->world_axis, app_l));
                }
            }
            break;
        }
        default:
            break;
        }
    }
}

/* ── Island Sleeping & Contact Events ────────────────────────────────────── */

static void summa_spitball__update_sleeping(SummaSpitballWorld* const world, const float sub_dt) {
    if (!world->config.allow_sleeping || world->body_cap == 0u) {
        return;
    }

    if (world->island_cap < world->body_cap) {
        uint8_t* const vis =
            (uint8_t*)summa_spitball__realloc(world->island_visited, world->body_cap, sizeof(uint8_t));
        if (vis != nullptr) {
            world->island_visited = vis;
        }
        uint32_t* const que =
            (uint32_t*)summa_spitball__realloc(world->island_queue, world->body_cap, sizeof(uint32_t));
        if (que != nullptr) {
            world->island_queue = que;
        }
        uint32_t* const bds =
            (uint32_t*)summa_spitball__realloc(world->island_bodies, world->body_cap, sizeof(uint32_t));
        if (bds != nullptr) {
            world->island_bodies = bds;
        }
        if (vis == nullptr || que == nullptr || bds == nullptr) {
            return;
        }
        world->island_cap = world->body_cap;
    }

    const float v_thresh2 = world->config.sleep_linear_threshold * world->config.sleep_linear_threshold;
    const float w_thresh2 = world->config.sleep_angular_threshold * world->config.sleep_angular_threshold;
    const float t_thresh  = world->config.sleep_time_threshold;

    for (size_t i = 0u; i < world->body_cap; i++) {
        world->island_visited[i]   = 0u;
        SummaSpitballBody* const b = &world->bodies[i];
        if (!b->alive || b->type != SUMMA_SPITBALL_BODY_DYNAMIC) {
            continue;
        }
        if (b->is_sleeping) {
            continue;
        }
        const float v2 = summa_spitball_vec3_length_sq(b->linear_velocity);
        const float w2 = summa_spitball_vec3_length_sq(b->angular_velocity);
        if (b->can_sleep && v2 <= v_thresh2 && w2 <= w_thresh2) {
            b->sleep_timer += sub_dt;
        } else {
            b->sleep_timer = 0.0f;
        }
    }

    for (size_t seed = 0u; seed < world->body_cap; seed++) {
        if (world->island_visited[seed]) {
            continue;
        }
        const SummaSpitballBody* const sb = &world->bodies[seed];
        if (!sb->alive || sb->type != SUMMA_SPITBALL_BODY_DYNAMIC) {
            continue;
        }

        size_t q_head                 = 0u;
        size_t q_tail                 = 0u;
        size_t island_count           = 0u;
        world->island_queue[q_tail++] = (uint32_t)seed;
        world->island_visited[seed]   = 1u;

        bool can_all_sleep  = true;
        bool any_awake_fast = false;

        while (q_head < q_tail) {
            const uint32_t                 cur_idx = world->island_queue[q_head++];
            const SummaSpitballBody* const b       = &world->bodies[cur_idx];
            world->island_bodies[island_count++]   = cur_idx;

            if (!b->can_sleep || (!b->is_sleeping && b->sleep_timer < t_thresh)) {
                can_all_sleep = false;
            }
            if (!b->is_sleeping && (!b->can_sleep || b->sleep_timer == 0.0f)) {
                any_awake_fast = true;
            }

            for (size_t m = 0u; m < world->manifold_count; m++) {
                const SummaSpitballManifoldEntry* const me = &world->manifolds[m];
                if (!me->touching || me->manifold.is_sensor) {
                    continue;
                }
                uint32_t other_idx = UINT32_MAX;
                if (me->idx_a == cur_idx) {
                    other_idx = me->idx_b;
                } else if (me->idx_b == cur_idx) {
                    other_idx = me->idx_a;
                } else {
                    continue;
                }
                const SummaSpitballBody* const other = &world->bodies[other_idx];
                if (!other->alive) {
                    continue;
                }
                if (other->type == SUMMA_SPITBALL_BODY_KINEMATIC &&
                    (summa_spitball_vec3_length_sq(other->linear_velocity) > 1e-8f ||
                     summa_spitball_vec3_length_sq(other->angular_velocity) > 1e-8f)) {
                    can_all_sleep  = false;
                    any_awake_fast = true;
                } else if (other->type == SUMMA_SPITBALL_BODY_DYNAMIC && !world->island_visited[other_idx]) {
                    world->island_visited[other_idx] = 1u;
                    world->island_queue[q_tail++]    = other_idx;
                }
            }

            for (size_t ji = 0u; ji < world->joint_cap; ji++) {
                const SummaSpitballJoint* const j = &world->joints[ji];
                if (!j->alive) {
                    continue;
                }
                uint32_t other_idx = UINT32_MAX;
                if (j->body_a.index == cur_idx) {
                    other_idx = j->body_b.index;
                } else if (j->body_b.index == cur_idx) {
                    other_idx = j->body_a.index;
                } else {
                    continue;
                }
                const SummaSpitballBody* const other = &world->bodies[other_idx];
                if (!other->alive) {
                    continue;
                }
                if (other->type == SUMMA_SPITBALL_BODY_KINEMATIC &&
                    (summa_spitball_vec3_length_sq(other->linear_velocity) > 1e-8f ||
                     summa_spitball_vec3_length_sq(other->angular_velocity) > 1e-8f)) {
                    can_all_sleep  = false;
                    any_awake_fast = true;
                } else if (other->type == SUMMA_SPITBALL_BODY_DYNAMIC && !world->island_visited[other_idx]) {
                    world->island_visited[other_idx] = 1u;
                    world->island_queue[q_tail++]    = other_idx;
                }
            }
        }

        if (can_all_sleep) {
            for (size_t k = 0u; k < island_count; k++) {
                SummaSpitballBody* const b = &world->bodies[world->island_bodies[k]];
                b->is_sleeping             = true;
                b->linear_velocity         = summa_spitball_vec3_zero();
                b->angular_velocity        = summa_spitball_vec3_zero();
                b->force                   = summa_spitball_vec3_zero();
                b->torque                  = summa_spitball_vec3_zero();
            }
        } else if (any_awake_fast) {
            for (size_t k = 0u; k < island_count; k++) {
                SummaSpitballBody* const b = &world->bodies[world->island_bodies[k]];
                if (b->is_sleeping) {
                    b->is_sleeping = false;
                    b->sleep_timer = 0.0f;
                }
            }
        }
    }
}

/* ── World & Body Lifecycle Implementation ───────────────────────────────── */

SummaSpitballWorldConfig summa_spitball_world_config_default(void) {
    return (SummaSpitballWorldConfig){
        .gravity                 = summa_spitball_vec3(0.0f, -9.81f, 0.0f),
        .solver_iterations       = 16u,
        .position_iterations     = 6u,
        .substeps                = 1u,
        .allow_sleeping          = true,
        .sleep_linear_threshold  = 0.05f,
        .sleep_angular_threshold = 0.08f,
        .sleep_time_threshold    = 0.5f,
        .baumgarte_beta          = 0.2f,
        .penetration_slop        = 0.005f,
        .restitution_threshold   = 1.0f,
        .warm_start_scale        = 1.0f,
    };
}

SummaSpitballWorld* summa_spitball_world_create(const SummaSpitballWorldConfig* const config) {
    SummaSpitballWorld* const w = (SummaSpitballWorld*)summa_spitball__calloc(1u, sizeof(SummaSpitballWorld));
    if (w == nullptr) {
        return nullptr;
    }
    w->config        = (config != nullptr) ? *config : summa_spitball_world_config_default();
    w->bvh.root      = SUMMA_SPITBALL_BVH_NULL_NODE;
    w->bvh.free_list = SUMMA_SPITBALL_BVH_NULL_NODE;
    w->bvh_stack_cap = 256u;
    w->bvh_stack     = (int32_t*)summa_spitball__calloc(w->bvh_stack_cap, sizeof(int32_t));
    if (w->bvh_stack == nullptr) {
        free(w);
        return nullptr;
    }
    if (w->config.solver_iterations == 0u) {
        w->config.solver_iterations = 1u;
    }
    if (w->config.substeps == 0u) {
        w->config.substeps = 1u;
    }
    return w;
}

void summa_spitball_world_destroy(SummaSpitballWorld* const world) {
    if (world == nullptr) {
        return;
    }
    free(world->bodies);
    free(world->free_bodies);
    free(world->plane_body_indices);
    free(world->joints);
    free(world->free_joints);
    free(world->bvh.nodes);
    free(world->manifolds);
    free(world->public_manifolds);
    free(world->pair_map);
    free(world->broadphase_pairs);
    free(world->events);
    free(world->bvh_stack);
    free(world->island_visited);
    free(world->island_queue);
    free(world->island_bodies);
    free(world);
}

void summa_spitball_world_set_gravity(SummaSpitballWorld* const world, const SummaSpitballVec3 gravity) {
    if (world == nullptr) {
        return;
    }
    world->config.gravity = gravity;
    for (size_t i = 0u; i < world->body_cap; i++) {
        if (world->bodies[i].alive && world->bodies[i].type == SUMMA_SPITBALL_BODY_DYNAMIC &&
            world->bodies[i].gravity_scale != 0.0f) {
            world->bodies[i].is_sleeping = false;
            world->bodies[i].sleep_timer = 0.0f;
        }
    }
}

SummaSpitballVec3 summa_spitball_world_get_gravity(const SummaSpitballWorld* const world) {
    return (world != nullptr) ? world->config.gravity : summa_spitball_vec3_zero();
}

size_t summa_spitball_world_body_count(const SummaSpitballWorld* const world) {
    return (world != nullptr) ? world->body_count : 0u;
}

size_t summa_spitball_world_joint_count(const SummaSpitballWorld* const world) {
    return (world != nullptr) ? world->joint_count : 0u;
}

static void summa_spitball__sync_public_manifolds(SummaSpitballWorld* const world) {
    if (world == nullptr) {
        return;
    }
    if (world->manifold_count > world->public_manifold_cap) {
        const size_t                  nc = world->manifold_count;
        SummaSpitballContactManifold* np = (SummaSpitballContactManifold*)summa_spitball__realloc(
            world->public_manifolds, nc, sizeof(SummaSpitballContactManifold));
        if (np == nullptr) {
            world->public_manifold_count = 0u;
            return;
        }
        world->public_manifolds    = np;
        world->public_manifold_cap = nc;
    }
    size_t active = 0u;
    for (size_t i = 0u; i < world->manifold_count; i++) {
        if (world->manifolds[i].touching) {
            world->public_manifolds[active++] = world->manifolds[i].manifold;
        }
    }
    world->public_manifold_count = active;
}

void summa_spitball_world_step(SummaSpitballWorld* const world, const float dt) {
    if (world == nullptr || dt <= 0.0f) {
        return;
    }

    const uint32_t substeps = (world->config.substeps > 0u) ? world->config.substeps : 1u;
    const float    sub_dt   = dt / (float)substeps;

    /* Preserve pre-step touching flags across substeps so BEGIN/STAY/END reflect the full world_step. */
    bool* const step_prev =
        (world->manifold_cap > 0u) ? (bool*)summa_spitball__calloc(world->manifold_cap, sizeof(bool)) : nullptr;
    for (size_t m = 0u; m < world->manifold_count && step_prev != nullptr; m++) {
        step_prev[m] = world->manifolds[m].prev_touching;
    }
    const size_t initial_manifold_count = world->manifold_count;

    for (uint32_t sub = 0u; sub < substeps; sub++) {
        /* 1. Broadphase & Narrowphase */
        summa_spitball__update_manifolds(world);

        /* 2. Integrate external forces, gravity, torques, and damping */
        for (size_t i = 0u; i < world->body_cap; i++) {
            SummaSpitballBody* const b = &world->bodies[i];
            if (!b->alive) {
                continue;
            }
            b->pseudo_v = summa_spitball_vec3_zero();
            b->pseudo_w = summa_spitball_vec3_zero();
            if (b->type != SUMMA_SPITBALL_BODY_DYNAMIC || b->is_sleeping) {
                continue;
            }

            const SummaSpitballVec3 g_accel = summa_spitball_vec3_scale(world->config.gravity, b->gravity_scale);
            const SummaSpitballVec3 f_accel = summa_spitball_vec3_mul(b->inv_mass_vec, b->force);
            b->linear_velocity              = summa_spitball_vec3_add(
                b->linear_velocity, summa_spitball_vec3_scale(summa_spitball_vec3_add(g_accel, f_accel), sub_dt));

            const SummaSpitballVec3 w_accel = summa_spitball_mat3_mul_vec3(b->world_inv_inertia, b->torque);
            b->angular_velocity =
                summa_spitball_vec3_add(b->angular_velocity, summa_spitball_vec3_scale(w_accel, sub_dt));

            const float ld      = 1.0f / (1.0f + fmaxf(b->linear_damping, 0.0f) * sub_dt);
            const float ad      = 1.0f / (1.0f + fmaxf(b->angular_damping, 0.0f) * sub_dt);
            b->linear_velocity  = summa_spitball_vec3_scale(b->linear_velocity, ld);
            b->angular_velocity = summa_spitball_vec3_scale(b->angular_velocity, ad);

            summa_spitball__enforce_velocity_locks(b);
        }

        /* 3. Prepare constraints & warm start */
        summa_spitball__prepare_joints(world, sub_dt);
        summa_spitball__prepare_contacts(world);

        /* 4. PGS Velocity iterations */
        for (uint32_t iter = 0u; iter < world->config.solver_iterations; iter++) {
            summa_spitball__solve_joints_velocity(world, sub_dt);
            summa_spitball__solve_contacts_velocity(world);
        }

        /* 5. Split-impulse position stabilization */
        summa_spitball__solve_contacts_position(world, sub_dt);

        /* 6. Integrate positions & orientations */
        for (size_t i = 0u; i < world->body_cap; i++) {
            SummaSpitballBody* const b = &world->bodies[i];
            if (!b->alive || b->type == SUMMA_SPITBALL_BODY_STATIC) {
                continue;
            }
            if (b->type == SUMMA_SPITBALL_BODY_DYNAMIC && b->is_sleeping) {
                continue;
            }

            summa_spitball__enforce_velocity_locks(b);
            if (b->linear_lock_mask & SUMMA_SPITBALL_LOCK_X) {
                b->pseudo_v.x = 0.0f;
            }
            if (b->linear_lock_mask & SUMMA_SPITBALL_LOCK_Y) {
                b->pseudo_v.y = 0.0f;
            }
            if (b->linear_lock_mask & SUMMA_SPITBALL_LOCK_Z) {
                b->pseudo_v.z = 0.0f;
            }
            if (b->angular_lock_mask & SUMMA_SPITBALL_LOCK_X) {
                b->pseudo_w.x = 0.0f;
            }
            if (b->angular_lock_mask & SUMMA_SPITBALL_LOCK_Y) {
                b->pseudo_w.y = 0.0f;
            }
            if (b->angular_lock_mask & SUMMA_SPITBALL_LOCK_Z) {
                b->pseudo_w.z = 0.0f;
            }

            const SummaSpitballVec3 total_v = summa_spitball_vec3_add(b->linear_velocity, b->pseudo_v);
            const SummaSpitballVec3 total_w = summa_spitball_vec3_add(b->angular_velocity, b->pseudo_w);
            const SummaSpitballVec3 disp    = summa_spitball_vec3_scale(total_v, sub_dt);
            b->transform.position           = summa_spitball_vec3_add(b->transform.position, disp);
            b->transform.rotation           = summa_spitball_quat_integrate(b->transform.rotation, total_w, sub_dt);

            summa_spitball__recompute_body_inertia_and_locks(b);
            summa_spitball__sync_body_proxy(world, b, disp);

            b->force  = summa_spitball_vec3_zero();
            b->torque = summa_spitball_vec3_zero();
        }

        /* 7. Island sleeping */
        summa_spitball__update_sleeping(world, sub_dt);
    }

    /* Emit per-step BEGIN / STAY / END events and remove stale manifolds. */
    world->event_count = 0u;
    size_t m           = 0u;
    while (m < world->manifold_count) {
        SummaSpitballManifoldEntry* const me = &world->manifolds[m];
        /* Note: manifolds created during substeps weren't in step_prev, so their prev_touching is false. */
        const bool was_touching =
            (m < initial_manifold_count && step_prev != nullptr) ? step_prev[m] : me->prev_touching;
        const bool              now_touching = me->touching;
        const SummaSpitballVec3 rep_pt =
            (me->manifold.point_count > 0u) ? me->manifold.points[0].world_point_a : summa_spitball_vec3_zero();
        const float rep_depth = (me->manifold.point_count > 0u) ? me->manifold.points[0].depth : 0.0f;

        if (!was_touching && now_touching) {
            summa_spitball__push_event(world,
                                       (SummaSpitballContactEvent){
                                           .type      = SUMMA_SPITBALL_EVENT_BEGIN,
                                           .body_a    = me->manifold.body_a,
                                           .body_b    = me->manifold.body_b,
                                           .is_sensor = me->manifold.is_sensor,
                                           .normal    = me->manifold.normal,
                                           .point     = rep_pt,
                                           .depth     = rep_depth,
                                       });
            me->prev_touching = true;
            m++;
        } else if (was_touching && now_touching) {
            summa_spitball__push_event(world,
                                       (SummaSpitballContactEvent){
                                           .type      = SUMMA_SPITBALL_EVENT_STAY,
                                           .body_a    = me->manifold.body_a,
                                           .body_b    = me->manifold.body_b,
                                           .is_sensor = me->manifold.is_sensor,
                                           .normal    = me->manifold.normal,
                                           .point     = rep_pt,
                                           .depth     = rep_depth,
                                       });
            me->prev_touching = true;
            m++;
        } else if (was_touching && !now_touching) {
            summa_spitball__push_event(world,
                                       (SummaSpitballContactEvent){
                                           .type      = SUMMA_SPITBALL_EVENT_END,
                                           .body_a    = me->manifold.body_a,
                                           .body_b    = me->manifold.body_b,
                                           .is_sensor = me->manifold.is_sensor,
                                           .normal    = me->manifold.normal,
                                           .point     = rep_pt,
                                           .depth     = 0.0f,
                                       });
            /* Swap-pop with matching step_prev tracking if index < initial_manifold_count. */
            const size_t last = world->manifold_count - 1u;
            if (step_prev != nullptr && m < initial_manifold_count && last < initial_manifold_count) {
                step_prev[m] = step_prev[last];
            } else if (step_prev != nullptr && m < initial_manifold_count && last >= initial_manifold_count) {
                step_prev[m] = world->manifolds[last].prev_touching;
            }
            summa_spitball__remove_manifold_at(world, m);
        } else {
            const size_t last = world->manifold_count - 1u;
            if (step_prev != nullptr && m < initial_manifold_count) {
                step_prev[m] =
                    (last < initial_manifold_count) ? step_prev[last] : world->manifolds[last].prev_touching;
            }
            summa_spitball__remove_manifold_at(world, m);
        }
    }
    free(step_prev);
    summa_spitball__sync_public_manifolds(world);
}

SummaSpitballBodyDesc summa_spitball_body_desc_default(void) {
    return (SummaSpitballBodyDesc){
        .type               = SUMMA_SPITBALL_BODY_DYNAMIC,
        .shape              = summa_spitball_shape_sphere(0.5f),
        .position           = summa_spitball_vec3_zero(),
        .rotation           = summa_spitball_quat_identity(),
        .linear_velocity    = summa_spitball_vec3_zero(),
        .angular_velocity   = summa_spitball_vec3_zero(),
        .density            = 1.0f,
        .mass               = 0.0f,
        .linear_damping     = 0.01f,
        .angular_damping    = 0.02f,
        .friction           = 0.5f,
        .restitution        = 0.0f,
        .gravity_scale      = 1.0f,
        .linear_lock_mask   = SUMMA_SPITBALL_LOCK_NONE,
        .angular_lock_mask  = SUMMA_SPITBALL_LOCK_NONE,
        .collision_category = 1u,
        .collision_mask     = 0xFFFFFFFFu,
        .is_sensor          = false,
        .can_sleep          = true,
        .user_data          = nullptr,
    };
}

SummaSpitballBodyId summa_spitball_world_create_body(SummaSpitballWorld* const          world,
                                                     const SummaSpitballBodyDesc* const desc) {
    if (world == nullptr || desc == nullptr) {
        return SUMMA_SPITBALL_INVALID_BODY_ID;
    }

    uint32_t slot_idx = 0u;
    if (world->free_body_count > 0u) {
        slot_idx = world->free_bodies[--world->free_body_count];
    } else {
        const size_t             new_cap = (world->body_cap == 0u) ? 64u : world->body_cap * 2u;
        SummaSpitballBody* const next =
            (SummaSpitballBody*)summa_spitball__realloc(world->bodies, new_cap, sizeof(SummaSpitballBody));
        if (next == nullptr) {
            return SUMMA_SPITBALL_INVALID_BODY_ID;
        }
        world->bodies = next;
        for (size_t i = world->body_cap; i < new_cap; i++) {
            world->bodies[i]            = (SummaSpitballBody){};
            world->bodies[i].generation = 1u;
            world->bodies[i].bvh_proxy  = SUMMA_SPITBALL_BVH_NULL_NODE;
        }
        slot_idx        = (uint32_t)world->body_cap;
        world->body_cap = new_cap;
        for (size_t i = new_cap; i > (size_t)slot_idx + 1u; i--) {
            if (world->free_body_count == world->free_body_cap) {
                const size_t    fc = (world->free_body_cap == 0u) ? 64u : world->free_body_cap * 2u;
                uint32_t* const fn = (uint32_t*)summa_spitball__realloc(world->free_bodies, fc, sizeof(uint32_t));
                if (fn == nullptr) {
                    break;
                }
                world->free_bodies   = fn;
                world->free_body_cap = fc;
            }
            world->free_bodies[world->free_body_count++] = (uint32_t)(i - 1u);
        }
    }

    SummaSpitballBody* const b = &world->bodies[slot_idx];
    const uint32_t           g = (b->generation == 0u) ? 1u : b->generation;
    *b                         = (SummaSpitballBody){};
    b->alive                   = true;
    b->generation              = g;
    b->type               = (desc->shape.type == SUMMA_SPITBALL_SHAPE_PLANE) ? SUMMA_SPITBALL_BODY_STATIC : desc->type;
    b->shape              = desc->shape;
    b->transform.position = desc->position;
    b->transform.rotation = summa_spitball_quat_normalize(desc->rotation);
    b->linear_velocity = (b->type == SUMMA_SPITBALL_BODY_STATIC) ? summa_spitball_vec3_zero() : desc->linear_velocity;
    b->angular_velocity =
        (b->type == SUMMA_SPITBALL_BODY_STATIC) ? summa_spitball_vec3_zero() : desc->angular_velocity;
    b->linear_damping     = desc->linear_damping;
    b->angular_damping    = desc->angular_damping;
    b->friction           = desc->friction;
    b->restitution        = desc->restitution;
    b->gravity_scale      = desc->gravity_scale;
    b->linear_lock_mask   = desc->linear_lock_mask;
    b->angular_lock_mask  = desc->angular_lock_mask;
    b->collision_category = desc->collision_category;
    b->collision_mask     = desc->collision_mask;
    b->is_sensor          = desc->is_sensor;
    b->can_sleep          = desc->can_sleep;
    b->user_data          = desc->user_data;
    b->bvh_proxy          = SUMMA_SPITBALL_BVH_NULL_NODE;

    if (b->type == SUMMA_SPITBALL_BODY_DYNAMIC) {
        const SummaSpitballMassProps mp =
            (desc->mass > 0.0f)
                ? summa_spitball_shape_compute_mass_explicit(&b->shape, desc->mass)
                : summa_spitball_shape_compute_mass(&b->shape, desc->density > 0.0f ? desc->density : 1.0f);
        b->mass              = mp.mass;
        b->inv_mass          = mp.inv_mass;
        b->local_inertia     = mp.local_inertia;
        b->local_inv_inertia = mp.local_inv_inertia;
    }

    summa_spitball__recompute_body_inertia_and_locks(b);
    summa_spitball__enforce_velocity_locks(b);
    b->world_aabb = summa_spitball_shape_compute_aabb(&b->shape, b->transform);

    if (b->shape.type == SUMMA_SPITBALL_SHAPE_PLANE) {
        if (world->plane_body_count == world->plane_body_cap) {
            const size_t    pc = (world->plane_body_cap == 0u) ? 8u : world->plane_body_cap * 2u;
            uint32_t* const pn = (uint32_t*)summa_spitball__realloc(world->plane_body_indices, pc, sizeof(uint32_t));
            if (pn != nullptr) {
                world->plane_body_indices = pn;
                world->plane_body_cap     = pc;
            }
        }
        if (world->plane_body_count < world->plane_body_cap) {
            world->plane_body_indices[world->plane_body_count++] = slot_idx;
        }
    } else {
        b->bvh_proxy = summa_spitball__bvh_create_proxy(&world->bvh, b->world_aabb, slot_idx);
    }

    world->body_count++;
    return (SummaSpitballBodyId){.index = slot_idx, .generation = g};
}

bool summa_spitball_world_destroy_body(SummaSpitballWorld* const world, const SummaSpitballBodyId id) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b == nullptr) {
        return false;
    }

    const SummaSpitballAabb old_aabb = summa_spitball_aabb_expand(b->world_aabb, 0.05f);

    /* Remove any joints attached to this body. */
    for (size_t ji = 0u; ji < world->joint_cap; ji++) {
        if (world->joints[ji].alive && (summa_spitball_body_id_eq(world->joints[ji].body_a, id) ||
                                        summa_spitball_body_id_eq(world->joints[ji].body_b, id))) {
            const SummaSpitballJointId jid = {.index = (uint32_t)ji, .generation = world->joints[ji].generation};
            summa_spitball_world_destroy_joint(world, jid);
        }
    }

    /* Remove any manifolds referencing this body. */
    size_t m = 0u;
    while (m < world->manifold_count) {
        if (world->manifolds[m].idx_a == id.index || world->manifolds[m].idx_b == id.index) {
            summa_spitball__remove_manifold_at(world, m);
        } else {
            m++;
        }
    }
    summa_spitball__sync_public_manifolds(world);

    if (b->shape.type == SUMMA_SPITBALL_SHAPE_PLANE) {
        for (size_t pi = 0u; pi < world->plane_body_count; pi++) {
            if (world->plane_body_indices[pi] == id.index) {
                world->plane_body_indices[pi] = world->plane_body_indices[--world->plane_body_count];
                break;
            }
        }
    } else {
        summa_spitball__bvh_destroy_proxy(&world->bvh, b->bvh_proxy);
        b->bvh_proxy = SUMMA_SPITBALL_BVH_NULL_NODE;
    }

    summa_spitball__wake_overlapping_aabb(world, old_aabb, id.index);

    uint32_t next_gen = b->generation + 1u;
    if (next_gen == 0u) {
        next_gen = 1u;
    }
    *b            = (SummaSpitballBody){};
    b->alive      = false;
    b->generation = next_gen;
    b->bvh_proxy  = SUMMA_SPITBALL_BVH_NULL_NODE;

    if (world->free_body_count == world->free_body_cap) {
        const size_t    fc = (world->free_body_cap == 0u) ? 64u : world->free_body_cap * 2u;
        uint32_t* const fn = (uint32_t*)summa_spitball__realloc(world->free_bodies, fc, sizeof(uint32_t));
        if (fn != nullptr) {
            world->free_bodies   = fn;
            world->free_body_cap = fc;
        }
    }
    if (world->free_body_count < world->free_body_cap) {
        world->free_bodies[world->free_body_count++] = id.index;
    }
    world->body_count--;
    return true;
}

bool summa_spitball_body_is_valid(const SummaSpitballWorld* const world, const SummaSpitballBodyId id) {
    return summa_spitball__get_body(world, id) != nullptr;
}

SummaSpitballTransform summa_spitball_body_get_transform(const SummaSpitballWorld* const world,
                                                         const SummaSpitballBodyId       id) {
    const SummaSpitballBody* const b = summa_spitball__get_body(world, id);
    return (b != nullptr) ? b->transform : summa_spitball_transform_identity();
}

void summa_spitball_body_set_transform(SummaSpitballWorld* const    world,
                                       const SummaSpitballBodyId    id,
                                       const SummaSpitballTransform xf) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b == nullptr) {
        return;
    }
    const SummaSpitballAabb old_aabb = summa_spitball_aabb_expand(b->world_aabb, 0.05f);
    const SummaSpitballVec3 disp     = summa_spitball_vec3_sub(xf.position, b->transform.position);
    b->transform.position            = xf.position;
    b->transform.rotation            = summa_spitball_quat_normalize(xf.rotation);
    summa_spitball__recompute_body_inertia_and_locks(b);
    summa_spitball__sync_body_proxy(world, b, disp);
    summa_spitball_body_wake(world, id);
    summa_spitball__wake_overlapping_aabb(world, old_aabb, id.index);
    summa_spitball__wake_overlapping_aabb(world, summa_spitball_aabb_expand(b->world_aabb, 0.05f), id.index);
}

SummaSpitballVec3 summa_spitball_body_get_position(const SummaSpitballWorld* const world,
                                                   const SummaSpitballBodyId       id) {
    const SummaSpitballBody* const b = summa_spitball__get_body(world, id);
    return (b != nullptr) ? b->transform.position : summa_spitball_vec3_zero();
}

void summa_spitball_body_set_position(SummaSpitballWorld* const world,
                                      const SummaSpitballBodyId id,
                                      const SummaSpitballVec3   pos) {
    const SummaSpitballBody* const b = summa_spitball__get_body(world, id);
    if (b == nullptr) {
        return;
    }
    summa_spitball_body_set_transform(
        world, id, (SummaSpitballTransform){.position = pos, .rotation = b->transform.rotation});
}

SummaSpitballQuat summa_spitball_body_get_rotation(const SummaSpitballWorld* const world,
                                                   const SummaSpitballBodyId       id) {
    const SummaSpitballBody* const b = summa_spitball__get_body(world, id);
    return (b != nullptr) ? b->transform.rotation : summa_spitball_quat_identity();
}

void summa_spitball_body_set_rotation(SummaSpitballWorld* const world,
                                      const SummaSpitballBodyId id,
                                      const SummaSpitballQuat   rot) {
    const SummaSpitballBody* const b = summa_spitball__get_body(world, id);
    if (b == nullptr) {
        return;
    }
    summa_spitball_body_set_transform(
        world, id, (SummaSpitballTransform){.position = b->transform.position, .rotation = rot});
}

SummaSpitballVec3 summa_spitball_body_get_linear_velocity(const SummaSpitballWorld* const world,
                                                          const SummaSpitballBodyId       id) {
    const SummaSpitballBody* const b = summa_spitball__get_body(world, id);
    return (b != nullptr) ? b->linear_velocity : summa_spitball_vec3_zero();
}

void summa_spitball_body_set_linear_velocity(SummaSpitballWorld* const world,
                                             const SummaSpitballBodyId id,
                                             const SummaSpitballVec3   vel) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b == nullptr || b->type == SUMMA_SPITBALL_BODY_STATIC) {
        return;
    }
    b->linear_velocity = vel;
    summa_spitball__enforce_velocity_locks(b);
    if (summa_spitball_vec3_length_sq(b->linear_velocity) > 0.0f) {
        summa_spitball_body_wake(world, id);
    }
}

SummaSpitballVec3 summa_spitball_body_get_angular_velocity(const SummaSpitballWorld* const world,
                                                           const SummaSpitballBodyId       id) {
    const SummaSpitballBody* const b = summa_spitball__get_body(world, id);
    return (b != nullptr) ? b->angular_velocity : summa_spitball_vec3_zero();
}

void summa_spitball_body_set_angular_velocity(SummaSpitballWorld* const world,
                                              const SummaSpitballBodyId id,
                                              const SummaSpitballVec3   ang_vel) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b == nullptr || b->type == SUMMA_SPITBALL_BODY_STATIC) {
        return;
    }
    b->angular_velocity = ang_vel;
    summa_spitball__enforce_velocity_locks(b);
    if (summa_spitball_vec3_length_sq(b->angular_velocity) > 0.0f) {
        summa_spitball_body_wake(world, id);
    }
}

float summa_spitball_body_get_mass(const SummaSpitballWorld* const world, const SummaSpitballBodyId id) {
    const SummaSpitballBody* const b = summa_spitball__get_body(world, id);
    return (b != nullptr) ? b->mass : 0.0f;
}

float summa_spitball_body_get_inv_mass(const SummaSpitballWorld* const world, const SummaSpitballBodyId id) {
    const SummaSpitballBody* const b = summa_spitball__get_body(world, id);
    return (b != nullptr) ? b->inv_mass : 0.0f;
}

SummaSpitballBodyType summa_spitball_body_get_type(const SummaSpitballWorld* const world,
                                                   const SummaSpitballBodyId       id) {
    const SummaSpitballBody* const b = summa_spitball__get_body(world, id);
    return (b != nullptr) ? b->type : SUMMA_SPITBALL_BODY_STATIC;
}

void summa_spitball_body_set_type(SummaSpitballWorld* const   world,
                                  const SummaSpitballBodyId   id,
                                  const SummaSpitballBodyType type) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b == nullptr || b->shape.type == SUMMA_SPITBALL_SHAPE_PLANE) {
        return;
    }
    b->type = type;
    if (type == SUMMA_SPITBALL_BODY_STATIC) {
        b->mass              = 0.0f;
        b->inv_mass          = 0.0f;
        b->local_inertia     = summa_spitball_mat3_zero();
        b->local_inv_inertia = summa_spitball_mat3_zero();
        b->linear_velocity   = summa_spitball_vec3_zero();
        b->angular_velocity  = summa_spitball_vec3_zero();
        b->force             = summa_spitball_vec3_zero();
        b->torque            = summa_spitball_vec3_zero();
        b->is_sleeping       = false;
    } else if (type == SUMMA_SPITBALL_BODY_KINEMATIC) {
        b->mass              = 0.0f;
        b->inv_mass          = 0.0f;
        b->local_inertia     = summa_spitball_mat3_zero();
        b->local_inv_inertia = summa_spitball_mat3_zero();
        b->force             = summa_spitball_vec3_zero();
        b->torque            = summa_spitball_vec3_zero();
        b->is_sleeping       = false;
    } else {
        const SummaSpitballMassProps mp = summa_spitball_shape_compute_mass(&b->shape, 1.0f);
        b->mass                         = mp.mass;
        b->inv_mass                     = mp.inv_mass;
        b->local_inertia                = mp.local_inertia;
        b->local_inv_inertia            = mp.local_inv_inertia;
        b->is_sleeping                  = false;
        b->sleep_timer                  = 0.0f;
    }
    summa_spitball__recompute_body_inertia_and_locks(b);
}

SummaSpitballMat4 summa_spitball_body_get_render_matrix(const SummaSpitballWorld* const world,
                                                        const SummaSpitballBodyId       id) {
    const SummaSpitballBody* const b = summa_spitball__get_body(world, id);
    return (b != nullptr) ? summa_spitball_transform_to_mat4(b->transform) : summa_spitball_mat4_identity();
}

SummaSpitballAabb summa_spitball_body_get_aabb(const SummaSpitballWorld* const world, const SummaSpitballBodyId id) {
    const SummaSpitballBody* const b = summa_spitball__get_body(world, id);
    return (b != nullptr) ? b->world_aabb : (SummaSpitballAabb){};
}

bool summa_spitball_body_is_sleeping(const SummaSpitballWorld* const world, const SummaSpitballBodyId id) {
    const SummaSpitballBody* const b = summa_spitball__get_body(world, id);
    return (b != nullptr) && b->is_sleeping;
}

void summa_spitball_body_wake(SummaSpitballWorld* const world, const SummaSpitballBodyId id) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b == nullptr || b->type != SUMMA_SPITBALL_BODY_DYNAMIC) {
        return;
    }
    b->is_sleeping = false;
    b->sleep_timer = 0.0f;
}

void summa_spitball_body_set_sleeping(SummaSpitballWorld* const world,
                                      const SummaSpitballBodyId id,
                                      const bool                sleeping) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b == nullptr || b->type != SUMMA_SPITBALL_BODY_DYNAMIC) {
        return;
    }
    b->is_sleeping = sleeping;
    b->sleep_timer = 0.0f;
    if (sleeping) {
        b->linear_velocity  = summa_spitball_vec3_zero();
        b->angular_velocity = summa_spitball_vec3_zero();
        b->force            = summa_spitball_vec3_zero();
        b->torque           = summa_spitball_vec3_zero();
    }
}

void* summa_spitball_body_get_user_data(const SummaSpitballWorld* const world, const SummaSpitballBodyId id) {
    const SummaSpitballBody* const b = summa_spitball__get_body(world, id);
    return (b != nullptr) ? b->user_data : nullptr;
}

void summa_spitball_body_set_user_data(SummaSpitballWorld* const world,
                                       const SummaSpitballBodyId id,
                                       void* const               user_data) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b != nullptr) {
        b->user_data = user_data;
    }
}

void summa_spitball_body_set_linear_lock_mask(SummaSpitballWorld* const world,
                                              const SummaSpitballBodyId id,
                                              const uint8_t             mask) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b == nullptr) {
        return;
    }
    b->linear_lock_mask = mask & SUMMA_SPITBALL_LOCK_ALL;
    summa_spitball__recompute_body_inertia_and_locks(b);
    summa_spitball__enforce_velocity_locks(b);
}

void summa_spitball_body_set_angular_lock_mask(SummaSpitballWorld* const world,
                                               const SummaSpitballBodyId id,
                                               const uint8_t             mask) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b == nullptr) {
        return;
    }
    b->angular_lock_mask = mask & SUMMA_SPITBALL_LOCK_ALL;
    summa_spitball__recompute_body_inertia_and_locks(b);
    summa_spitball__enforce_velocity_locks(b);
}

void summa_spitball_body_set_collision_filter(SummaSpitballWorld* const world,
                                              const SummaSpitballBodyId id,
                                              const uint32_t            category,
                                              const uint32_t            mask) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b == nullptr) {
        return;
    }
    b->collision_category = category;
    b->collision_mask     = mask;
    summa_spitball_body_wake(world, id);
}

void summa_spitball_body_set_sensor(SummaSpitballWorld* const world,
                                    const SummaSpitballBodyId id,
                                    const bool                is_sensor) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b != nullptr) {
        b->is_sensor = is_sensor;
    }
}

void summa_spitball_body_set_friction(SummaSpitballWorld* const world,
                                      const SummaSpitballBodyId id,
                                      const float               friction) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b != nullptr) {
        b->friction = fmaxf(friction, 0.0f);
    }
}

void summa_spitball_body_set_restitution(SummaSpitballWorld* const world,
                                         const SummaSpitballBodyId id,
                                         const float               restitution) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b != nullptr) {
        b->restitution = summa_spitball__clampf(restitution, 0.0f, 1.0f);
    }
}

void summa_spitball_body_set_damping(SummaSpitballWorld* const world,
                                     const SummaSpitballBodyId id,
                                     const float               linear_damping,
                                     const float               angular_damping) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b != nullptr) {
        b->linear_damping  = fmaxf(linear_damping, 0.0f);
        b->angular_damping = fmaxf(angular_damping, 0.0f);
    }
}

void summa_spitball_body_set_gravity_scale(SummaSpitballWorld* const world,
                                           const SummaSpitballBodyId id,
                                           const float               gravity_scale) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b != nullptr) {
        b->gravity_scale = gravity_scale;
        summa_spitball_body_wake(world, id);
    }
}

void summa_spitball_body_apply_force(SummaSpitballWorld* const world,
                                     const SummaSpitballBodyId id,
                                     const SummaSpitballVec3   force) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b == nullptr || b->type != SUMMA_SPITBALL_BODY_DYNAMIC) {
        return;
    }
    b->force = summa_spitball_vec3_add(b->force, force);
    if (summa_spitball_vec3_length_sq(force) > 0.0f) {
        summa_spitball_body_wake(world, id);
    }
}

void summa_spitball_body_apply_force_at_point(SummaSpitballWorld* const world,
                                              const SummaSpitballBodyId id,
                                              const SummaSpitballVec3   force,
                                              const SummaSpitballVec3   world_point) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b == nullptr || b->type != SUMMA_SPITBALL_BODY_DYNAMIC) {
        return;
    }
    const SummaSpitballVec3 r = summa_spitball_vec3_sub(world_point, b->transform.position);
    b->force                  = summa_spitball_vec3_add(b->force, force);
    b->torque                 = summa_spitball_vec3_add(b->torque, summa_spitball_vec3_cross(r, force));
    if (summa_spitball_vec3_length_sq(force) > 0.0f) {
        summa_spitball_body_wake(world, id);
    }
}

void summa_spitball_body_apply_torque(SummaSpitballWorld* const world,
                                      const SummaSpitballBodyId id,
                                      const SummaSpitballVec3   torque) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b == nullptr || b->type != SUMMA_SPITBALL_BODY_DYNAMIC) {
        return;
    }
    b->torque = summa_spitball_vec3_add(b->torque, torque);
    if (summa_spitball_vec3_length_sq(torque) > 0.0f) {
        summa_spitball_body_wake(world, id);
    }
}

void summa_spitball_body_apply_impulse(SummaSpitballWorld* const world,
                                       const SummaSpitballBodyId id,
                                       const SummaSpitballVec3   impulse) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b == nullptr || b->type != SUMMA_SPITBALL_BODY_DYNAMIC) {
        return;
    }
    b->linear_velocity =
        summa_spitball_vec3_add(b->linear_velocity, summa_spitball_vec3_mul(b->inv_mass_vec, impulse));
    summa_spitball__enforce_velocity_locks(b);
    if (summa_spitball_vec3_length_sq(impulse) > 0.0f) {
        summa_spitball_body_wake(world, id);
    }
}

void summa_spitball_body_apply_impulse_at_point(SummaSpitballWorld* const world,
                                                const SummaSpitballBodyId id,
                                                const SummaSpitballVec3   impulse,
                                                const SummaSpitballVec3   world_point) {
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, id);
    if (b == nullptr || b->type != SUMMA_SPITBALL_BODY_DYNAMIC) {
        return;
    }
    const SummaSpitballVec3 r = summa_spitball_vec3_sub(world_point, b->transform.position);
    b->linear_velocity =
        summa_spitball_vec3_add(b->linear_velocity, summa_spitball_vec3_mul(b->inv_mass_vec, impulse));
    b->angular_velocity = summa_spitball_vec3_add(
        b->angular_velocity,
        summa_spitball_mat3_mul_vec3(b->world_inv_inertia, summa_spitball_vec3_cross(r, impulse)));
    summa_spitball__enforce_velocity_locks(b);
    if (summa_spitball_vec3_length_sq(impulse) > 0.0f) {
        summa_spitball_body_wake(world, id);
    }
}

/* ── Joints Lifecycle API Implementation ─────────────────────────────────── */

SummaSpitballJointDesc summa_spitball_joint_desc_default(const SummaSpitballJointType type) {
    return (SummaSpitballJointDesc){
        .type              = type,
        .body_a            = SUMMA_SPITBALL_INVALID_BODY_ID,
        .body_b            = SUMMA_SPITBALL_INVALID_BODY_ID,
        .local_anchor_a    = summa_spitball_vec3_zero(),
        .local_anchor_b    = summa_spitball_vec3_zero(),
        .local_axis_a      = summa_spitball_vec3(0.0f, 1.0f, 0.0f),
        .local_axis_b      = summa_spitball_vec3(0.0f, 1.0f, 0.0f),
        .collide_connected = false,
        .rest_length       = -1.0f,
        .stiffness         = 50.0f,
        .damping           = 2.0f,
        .enable_limits     = false,
        .lower_limit       = 0.0f,
        .upper_limit       = 0.0f,
        .enable_motor      = false,
        .motor_speed       = 0.0f,
        .max_motor_force   = 10.0f,
    };
}

SummaSpitballJointId summa_spitball_world_create_joint(SummaSpitballWorld* const           world,
                                                       const SummaSpitballJointDesc* const desc) {
    if (world == nullptr || desc == nullptr) {
        return SUMMA_SPITBALL_INVALID_JOINT_ID;
    }
    SummaSpitballBody* const a = summa_spitball__get_body_mut(world, desc->body_a);
    SummaSpitballBody* const b = summa_spitball__get_body_mut(world, desc->body_b);
    if (a == nullptr || b == nullptr || summa_spitball_body_id_eq(desc->body_a, desc->body_b)) {
        return SUMMA_SPITBALL_INVALID_JOINT_ID;
    }

    uint32_t slot_idx = 0u;
    if (world->free_joint_count > 0u) {
        slot_idx = world->free_joints[--world->free_joint_count];
    } else {
        const size_t              new_cap = (world->joint_cap == 0u) ? 32u : world->joint_cap * 2u;
        SummaSpitballJoint* const next =
            (SummaSpitballJoint*)summa_spitball__realloc(world->joints, new_cap, sizeof(SummaSpitballJoint));
        if (next == nullptr) {
            return SUMMA_SPITBALL_INVALID_JOINT_ID;
        }
        world->joints = next;
        for (size_t i = world->joint_cap; i < new_cap; i++) {
            world->joints[i]            = (SummaSpitballJoint){};
            world->joints[i].generation = 1u;
        }
        slot_idx         = (uint32_t)world->joint_cap;
        world->joint_cap = new_cap;
        for (size_t i = new_cap; i > (size_t)slot_idx + 1u; i--) {
            if (world->free_joint_count == world->free_joint_cap) {
                const size_t    fc = (world->free_joint_cap == 0u) ? 32u : world->free_joint_cap * 2u;
                uint32_t* const fn = (uint32_t*)summa_spitball__realloc(world->free_joints, fc, sizeof(uint32_t));
                if (fn == nullptr) {
                    break;
                }
                world->free_joints    = fn;
                world->free_joint_cap = fc;
            }
            world->free_joints[world->free_joint_count++] = (uint32_t)(i - 1u);
        }
    }

    SummaSpitballJoint* const j = &world->joints[slot_idx];
    const uint32_t            g = (j->generation == 0u) ? 1u : j->generation;
    *j                          = (SummaSpitballJoint){};
    j->alive                    = true;
    j->generation               = g;
    j->type                     = desc->type;
    j->body_a                   = desc->body_a;
    j->body_b                   = desc->body_b;
    j->local_anchor_a           = desc->local_anchor_a;
    j->local_anchor_b           = desc->local_anchor_b;
    j->local_axis_a             = summa_spitball_vec3_normalize(desc->local_axis_a);
    if (summa_spitball_vec3_length_sq(j->local_axis_a) <= 1e-12f) {
        j->local_axis_a = summa_spitball_vec3(0.0f, 1.0f, 0.0f);
    }
    j->local_axis_b = summa_spitball_vec3_normalize(desc->local_axis_b);
    if (summa_spitball_vec3_length_sq(j->local_axis_b) <= 1e-12f) {
        j->local_axis_b = j->local_axis_a;
    }

    SummaSpitballVec3 dummy = {};
    summa_spitball_vec3_orthonormal_basis(j->local_axis_a, &j->local_u_a, &dummy);
    const SummaSpitballVec3 world_u_a = summa_spitball_transform_dir(a->transform, j->local_u_a);
    j->local_u_b   = summa_spitball_vec3_normalize(summa_spitball_transform_inv_dir(b->transform, world_u_a));
    j->ref_rel_rot = summa_spitball_quat_normalize(
        summa_spitball_quat_mul(summa_spitball_quat_conjugate(a->transform.rotation), b->transform.rotation));

    j->collide_connected = desc->collide_connected;
    if (desc->rest_length < 0.0f) {
        const SummaSpitballVec3 pa = summa_spitball_transform_point(a->transform, j->local_anchor_a);
        const SummaSpitballVec3 pb = summa_spitball_transform_point(b->transform, j->local_anchor_b);
        j->rest_length             = summa_spitball_vec3_distance(pa, pb);
    } else {
        j->rest_length = desc->rest_length;
    }
    j->stiffness       = desc->stiffness;
    j->damping         = desc->damping;
    j->enable_limits   = desc->enable_limits;
    j->lower_limit     = desc->lower_limit;
    j->upper_limit     = desc->upper_limit;
    j->enable_motor    = desc->enable_motor;
    j->motor_speed     = desc->motor_speed;
    j->max_motor_force = desc->max_motor_force;

    summa_spitball_body_wake(world, desc->body_a);
    summa_spitball_body_wake(world, desc->body_b);
    world->joint_count++;
    return (SummaSpitballJointId){.index = slot_idx, .generation = g};
}

bool summa_spitball_world_destroy_joint(SummaSpitballWorld* const world, const SummaSpitballJointId id) {
    SummaSpitballJoint* const j = summa_spitball__get_joint_mut(world, id);
    if (j == nullptr) {
        return false;
    }
    summa_spitball_body_wake(world, j->body_a);
    summa_spitball_body_wake(world, j->body_b);

    uint32_t next_gen = j->generation + 1u;
    if (next_gen == 0u) {
        next_gen = 1u;
    }
    *j            = (SummaSpitballJoint){};
    j->alive      = false;
    j->generation = next_gen;

    if (world->free_joint_count == world->free_joint_cap) {
        const size_t    fc = (world->free_joint_cap == 0u) ? 32u : world->free_joint_cap * 2u;
        uint32_t* const fn = (uint32_t*)summa_spitball__realloc(world->free_joints, fc, sizeof(uint32_t));
        if (fn != nullptr) {
            world->free_joints    = fn;
            world->free_joint_cap = fc;
        }
    }
    if (world->free_joint_count < world->free_joint_cap) {
        world->free_joints[world->free_joint_count++] = id.index;
    }
    world->joint_count--;
    return true;
}

bool summa_spitball_joint_is_valid(const SummaSpitballWorld* const world, const SummaSpitballJointId id) {
    return summa_spitball__get_joint(world, id) != nullptr;
}

float summa_spitball_joint_get_hinge_angle(const SummaSpitballWorld* const world, const SummaSpitballJointId id) {
    const SummaSpitballJoint* const j = summa_spitball__get_joint(world, id);
    if (j == nullptr) {
        return 0.0f;
    }
    const SummaSpitballBody* const a = summa_spitball__get_body(world, j->body_a);
    const SummaSpitballBody* const b = summa_spitball__get_body(world, j->body_b);
    if (a == nullptr || b == nullptr) {
        return 0.0f;
    }
    return summa_spitball__compute_hinge_angle_bodies(j, a, b);
}

float summa_spitball_joint_get_slider_position(const SummaSpitballWorld* const world, const SummaSpitballJointId id) {
    const SummaSpitballJoint* const j = summa_spitball__get_joint(world, id);
    if (j == nullptr) {
        return 0.0f;
    }
    const SummaSpitballBody* const a = summa_spitball__get_body(world, j->body_a);
    const SummaSpitballBody* const b = summa_spitball__get_body(world, j->body_b);
    if (a == nullptr || b == nullptr) {
        return 0.0f;
    }
    const SummaSpitballVec3 pa = summa_spitball_transform_point(a->transform, j->local_anchor_a);
    const SummaSpitballVec3 pb = summa_spitball_transform_point(b->transform, j->local_anchor_b);
    const SummaSpitballVec3 ax =
        summa_spitball_vec3_normalize(summa_spitball_transform_dir(a->transform, j->local_axis_a));
    return summa_spitball_vec3_dot(summa_spitball_vec3_sub(pb, pa), ax);
}

/* ── Spatial Queries & Events Implementation ─────────────────────────────── */

SummaSpitballQueryFilter summa_spitball_query_filter_default(void) {
    return (SummaSpitballQueryFilter){
        .category_mask   = 0xFFFFFFFFu,
        .include_sensors = false,
        .ignore_body     = SUMMA_SPITBALL_INVALID_BODY_ID,
    };
}

static bool summa_spitball__filter_allows(const SummaSpitballBody* const b,
                                          const uint32_t                 idx,
                                          const SummaSpitballQueryFilter filter) {
    if (!b->alive) {
        return false;
    }
    if (!filter.include_sensors && b->is_sensor) {
        return false;
    }
    if ((b->collision_category & filter.category_mask) == 0u) {
        return false;
    }
    if (filter.ignore_body.generation != 0u && filter.ignore_body.index == idx &&
        filter.ignore_body.generation == b->generation) {
        return false;
    }
    return true;
}

static SummaSpitballVec3 summa_spitball__gjk_closest_on_simplex(const SummaSpitballVec3* const pts,
                                                                uint32_t* const                count_io,
                                                                SummaSpitballVec3* const       work_pts) {
    const uint32_t n = *count_io;
    if (n == 1u) {
        work_pts[0] = pts[0];
        return pts[0];
    }
    if (n == 2u) {
        const SummaSpitballVec3 a  = pts[0];
        const SummaSpitballVec3 b  = pts[1];
        const SummaSpitballVec3 ab = summa_spitball_vec3_sub(b, a);
        const float             l2 = summa_spitball_vec3_length_sq(ab);
        if (l2 <= 1e-18f) {
            work_pts[0] = a;
            *count_io   = 1u;
            return a;
        }
        const float t = -summa_spitball_vec3_dot(a, ab) / l2;
        if (t <= 0.0f) {
            work_pts[0] = a;
            *count_io   = 1u;
            return a;
        }
        if (t >= 1.0f) {
            work_pts[0] = b;
            *count_io   = 1u;
            return b;
        }
        work_pts[0] = a;
        work_pts[1] = b;
        return summa_spitball_vec3_add(a, summa_spitball_vec3_scale(ab, t));
    }
    if (n == 3u) {
        const SummaSpitballVec3 a  = pts[0];
        const SummaSpitballVec3 b  = pts[1];
        const SummaSpitballVec3 c  = pts[2];
        const SummaSpitballVec3 ab = summa_spitball_vec3_sub(b, a);
        const SummaSpitballVec3 ac = summa_spitball_vec3_sub(c, a);
        const SummaSpitballVec3 ap = summa_spitball_vec3_neg(a);
        const float             d1 = summa_spitball_vec3_dot(ab, ap);
        const float             d2 = summa_spitball_vec3_dot(ac, ap);
        if (d1 <= 0.0f && d2 <= 0.0f) {
            work_pts[0] = a;
            *count_io   = 1u;
            return a;
        }
        const SummaSpitballVec3 bp = summa_spitball_vec3_neg(b);
        const float             d3 = summa_spitball_vec3_dot(ab, bp);
        const float             d4 = summa_spitball_vec3_dot(ac, bp);
        if (d3 >= 0.0f && d4 <= d3) {
            work_pts[0] = b;
            *count_io   = 1u;
            return b;
        }
        const float vc = d1 * d4 - d3 * d2;
        if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) {
            const float v = d1 / (d1 - d3);
            work_pts[0]   = a;
            work_pts[1]   = b;
            *count_io     = 2u;
            return summa_spitball_vec3_add(a, summa_spitball_vec3_scale(ab, v));
        }
        const SummaSpitballVec3 cp = summa_spitball_vec3_neg(c);
        const float             d5 = summa_spitball_vec3_dot(ab, cp);
        const float             d6 = summa_spitball_vec3_dot(ac, cp);
        if (d6 >= 0.0f && d5 <= d6) {
            work_pts[0] = c;
            *count_io   = 1u;
            return c;
        }
        const float vb = d5 * d2 - d1 * d6;
        if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) {
            const float w = d2 / (d2 - d6);
            work_pts[0]   = a;
            work_pts[1]   = c;
            *count_io     = 2u;
            return summa_spitball_vec3_add(a, summa_spitball_vec3_scale(ac, w));
        }
        const float va = d3 * d6 - d5 * d4;
        if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f) {
            const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
            work_pts[0]   = b;
            work_pts[1]   = c;
            *count_io     = 2u;
            return summa_spitball_vec3_add(b, summa_spitball_vec3_scale(summa_spitball_vec3_sub(c, b), w));
        }
        const float denom = 1.0f / (va + vb + vc);
        const float v     = vb * denom;
        const float w     = vc * denom;
        work_pts[0]       = a;
        work_pts[1]       = b;
        work_pts[2]       = c;
        return summa_spitball_vec3_add(
            a, summa_spitball_vec3_add(summa_spitball_vec3_scale(ab, v), summa_spitball_vec3_scale(ac, w)));
    }

    /* 4 points (tetrahedron): test faces against origin and recurse on closest triangle face. */
    SummaSpitballVec3 best_pt     = pts[0];
    float             best_d2     = FLT_MAX;
    SummaSpitballVec3 best_wp[3]  = {};
    uint32_t          best_n      = 1u;
    const uint32_t    faces[4][3] = {
        {0u, 1u, 2u},
        {0u, 2u, 3u},
        {0u, 3u, 1u},
        {1u, 3u, 2u},
    };
    const uint32_t opp[4] = {3u, 1u, 2u, 0u};
    bool           inside = true;
    for (uint32_t f = 0u; f < 4u; f++) {
        const SummaSpitballVec3 a = pts[faces[f][0]];
        const SummaSpitballVec3 b = pts[faces[f][1]];
        const SummaSpitballVec3 c = pts[faces[f][2]];
        const SummaSpitballVec3 d = pts[opp[f]];
        SummaSpitballVec3 fn = summa_spitball_vec3_cross(summa_spitball_vec3_sub(b, a), summa_spitball_vec3_sub(c, a));
        if (summa_spitball_vec3_dot(fn, summa_spitball_vec3_sub(d, a)) > 0.0f) {
            fn = summa_spitball_vec3_neg(fn);
        }
        if (summa_spitball_vec3_dot(fn, summa_spitball_vec3_neg(a)) > 0.0f) {
            inside                            = false;
            SummaSpitballVec3       tri[3]    = {a, b, c};
            SummaSpitballVec3       tri_wp[3] = {};
            uint32_t                tri_n     = 3u;
            const SummaSpitballVec3 q         = summa_spitball__gjk_closest_on_simplex(tri, &tri_n, tri_wp);
            const float             d2        = summa_spitball_vec3_length_sq(q);
            if (d2 < best_d2) {
                best_d2 = d2;
                best_pt = q;
                best_n  = tri_n;
                for (uint32_t k = 0u; k < tri_n; k++) {
                    best_wp[k] = tri_wp[k];
                }
            }
        }
    }
    if (inside) {
        return summa_spitball_vec3_zero();
    }
    *count_io = best_n;
    for (uint32_t k = 0u; k < best_n; k++) {
        work_pts[k] = best_wp[k];
    }
    return best_pt;
}

static bool summa_spitball__gjk_raycast_shape(const SummaSpitballShape* const shape,
                                              const SummaSpitballTransform    xf,
                                              const SummaSpitballVec3         origin,
                                              const SummaSpitballVec3         dir_unit,
                                              const float                     max_distance,
                                              const float                     dilate_radius,
                                              float* const                    out_distance,
                                              SummaSpitballVec3* const        out_normal) {
    const SummaSpitballVec3 r       = summa_spitball_vec3_scale(dir_unit, max_distance);
    float                   lambda  = 0.0f;
    SummaSpitballVec3       x       = origin;
    SummaSpitballVec3       nrm     = summa_spitball_vec3_zero();
    SummaSpitballVec3       simp[4] = {};
    uint32_t                scount  = 0u;

    /* Initial support vector v from shape center toward ray origin. */
    SummaSpitballVec3 v = summa_spitball_vec3_sub(x, xf.position);
    if (summa_spitball_vec3_length_sq(v) <= 1e-12f) {
        v = summa_spitball_vec3_neg(dir_unit);
    }

    for (uint32_t iter = 0u; iter < 64u; iter++) {
        const float v_len2 = summa_spitball_vec3_length_sq(v);
        if (v_len2 <= 1e-10f) {
            *out_distance = lambda * max_distance;
            *out_normal   = (summa_spitball_vec3_length_sq(nrm) > 1e-12f) ? nrm : summa_spitball_vec3_neg(dir_unit);
            return true;
        }

        const SummaSpitballVec3 v_unit = summa_spitball_vec3_scale(v, 1.0f / sqrtf(v_len2));
        SummaSpitballVec3       p      = summa_spitball_shape_support(shape, xf, v_unit);
        if (dilate_radius > 0.0f) {
            p = summa_spitball_vec3_add(p, summa_spitball_vec3_scale(v_unit, dilate_radius));
        }
        const SummaSpitballVec3 w = summa_spitball_vec3_sub(x, p);

        if (summa_spitball_vec3_dot(w, v_unit) > 1e-6f) {
            const float r_dot_v = summa_spitball_vec3_dot(r, v_unit);
            if (r_dot_v >= 0.0f) {
                return false;
            }
            const float delta = -summa_spitball_vec3_dot(w, v_unit) / r_dot_v;
            lambda += delta;
            if (lambda > 1.0f) {
                return false;
            }
            x      = summa_spitball_vec3_add(origin, summa_spitball_vec3_scale(r, lambda));
            nrm    = v_unit;
            scount = 0u;
        }

        /* Add (p - x) relative to current x into simplex and compute closest point to origin. */
        if (scount < 4u) {
            const SummaSpitballVec3 rel_p = summa_spitball_vec3_sub(p, x);
            bool                    dup   = false;
            for (uint32_t i = 0u; i < scount; i++) {
                if (summa_spitball_vec3_length_sq(summa_spitball_vec3_sub(rel_p, simp[i])) <= 1e-12f) {
                    dup = true;
                    break;
                }
            }
            if (!dup) {
                simp[scount++] = rel_p;
            } else if (summa_spitball_vec3_dot(w, v_unit) <= 1e-6f) {
                *out_distance = lambda * max_distance;
                *out_normal = (summa_spitball_vec3_length_sq(nrm) > 1e-12f) ? nrm : summa_spitball_vec3_neg(dir_unit);
                return true;
            }
        }

        SummaSpitballVec3       work[4] = {};
        const SummaSpitballVec3 c       = summa_spitball__gjk_closest_on_simplex(simp, &scount, work);
        for (uint32_t i = 0u; i < scount; i++) {
            simp[i] = work[i];
        }
        /* Closest point on shape to x is q = x + c, so vector from q toward x is -c. */
        v = summa_spitball_vec3_neg(c);
    }

    if (summa_spitball_vec3_length_sq(v) <= 1e-6f) {
        *out_distance = lambda * max_distance;
        *out_normal   = (summa_spitball_vec3_length_sq(nrm) > 1e-12f) ? nrm : summa_spitball_vec3_neg(dir_unit);
        return true;
    }
    return false;
}

static bool summa_spitball__raycast_body(const SummaSpitballBody* const b,
                                         const uint32_t                 idx,
                                         const SummaSpitballVec3        origin,
                                         const SummaSpitballVec3        dir_unit,
                                         const float                    max_distance,
                                         SummaSpitballRaycastHit* const out_hit) {
    float             t   = 0.0f;
    SummaSpitballVec3 nrm = summa_spitball_vec3_zero();
    bool              hit = false;

    switch (b->shape.type) {
    case SUMMA_SPITBALL_SHAPE_PLANE: {
        const SummaSpitballVec3 pn    = b->shape.as.plane.normal;
        const float             sdist = summa_spitball_vec3_dot(origin, pn) - b->shape.as.plane.distance;
        const float             denom = summa_spitball_vec3_dot(dir_unit, pn);
        if (sdist < 0.0f) {
            t   = 0.0f;
            nrm = pn;
            hit = true;
        } else if (denom < -1e-7f) {
            const float d = -sdist / denom;
            if (d >= 0.0f && d <= max_distance) {
                t   = d;
                nrm = pn;
                hit = true;
            }
        }
        break;
    }
    case SUMMA_SPITBALL_SHAPE_SPHERE: {
        const SummaSpitballVec3 oc = summa_spitball_vec3_sub(origin, b->transform.position);
        const float             r  = b->shape.as.sphere.radius;
        const float             hb = summa_spitball_vec3_dot(oc, dir_unit);
        const float             c  = summa_spitball_vec3_dot(oc, oc) - r * r;
        if (c <= 0.0f) {
            t   = 0.0f;
            nrm = (summa_spitball_vec3_length_sq(oc) > 1e-12f) ? summa_spitball_vec3_normalize(oc)
                                                               : summa_spitball_vec3_neg(dir_unit);
            hit = true;
        } else {
            const float disc = hb * hb - c;
            if (disc >= 0.0f) {
                const float d = -hb - sqrtf(disc);
                if (d >= 0.0f && d <= max_distance) {
                    t = d;
                    const SummaSpitballVec3 hp =
                        summa_spitball_vec3_add(origin, summa_spitball_vec3_scale(dir_unit, d));
                    nrm = summa_spitball_vec3_normalize(summa_spitball_vec3_sub(hp, b->transform.position));
                    hit = true;
                }
            }
        }
        break;
    }
    case SUMMA_SPITBALL_SHAPE_BOX: {
        const SummaSpitballVec3 lo     = summa_spitball_transform_inv_point(b->transform, origin);
        const SummaSpitballVec3 ld     = summa_spitball_transform_inv_dir(b->transform, dir_unit);
        const SummaSpitballVec3 he     = b->shape.as.box.half_extents;
        float                   tmn    = 0.0f;
        float                   tmx    = max_distance;
        int32_t                 hit_ax = -1;
        float                   hit_sg = 0.0f;
        const float             o[3]   = {lo.x, lo.y, lo.z};
        const float             d[3]   = {ld.x, ld.y, ld.z};
        const float             h[3]   = {he.x, he.y, he.z};
        bool                    ok     = true;
        for (uint32_t i = 0u; i < 3u; i++) {
            if (fabsf(d[i]) < 1e-8f) {
                if (o[i] < -h[i] || o[i] > h[i]) {
                    ok = false;
                    break;
                }
            } else {
                const float inv = 1.0f / d[i];
                float       t1  = (-h[i] - o[i]) * inv;
                float       t2  = (h[i] - o[i]) * inv;
                float       sg  = -1.0f;
                if (t1 > t2) {
                    const float tmp = t1;
                    t1              = t2;
                    t2              = tmp;
                    sg              = 1.0f;
                }
                if (t1 > tmn) {
                    tmn    = t1;
                    hit_ax = (int32_t)i;
                    hit_sg = sg;
                }
                if (t2 < tmx) {
                    tmx = t2;
                }
                if (tmn > tmx) {
                    ok = false;
                    break;
                }
            }
        }
        if (ok) {
            t = tmn;
            if (hit_ax >= 0) {
                SummaSpitballVec3 ln = summa_spitball_vec3_zero();
                if (hit_ax == 0) {
                    ln.x = hit_sg;
                } else if (hit_ax == 1) {
                    ln.y = hit_sg;
                } else {
                    ln.z = hit_sg;
                }
                nrm = summa_spitball_transform_dir(b->transform, ln);
            } else {
                nrm = summa_spitball_vec3_neg(dir_unit);
            }
            hit = true;
        }
        break;
    }
    case SUMMA_SPITBALL_SHAPE_CAPSULE:
    case SUMMA_SPITBALL_SHAPE_CONVEX_HULL:
        hit =
            summa_spitball__gjk_raycast_shape(&b->shape, b->transform, origin, dir_unit, max_distance, 0.0f, &t, &nrm);
        break;
    default:
        break;
    }

    if (!hit) {
        return false;
    }
    *out_hit = (SummaSpitballRaycastHit){
        .body_id  = (SummaSpitballBodyId){.index = idx, .generation = b->generation},
        .fraction = (max_distance > 0.0f) ? (t / max_distance) : 0.0f,
        .distance = t,
        .point    = summa_spitball_vec3_add(origin, summa_spitball_vec3_scale(dir_unit, t)),
        .normal   = nrm,
    };
    return true;
}

bool summa_spitball_raycast_closest(const SummaSpitballWorld* const world,
                                    const SummaSpitballVec3         origin,
                                    const SummaSpitballVec3         direction,
                                    const float                     max_distance,
                                    const SummaSpitballQueryFilter  filter,
                                    SummaSpitballRaycastHit* const  out_hit) {
    if (world == nullptr || max_distance < 0.0f) {
        return false;
    }
    const SummaSpitballVec3 dir_u = summa_spitball_vec3_normalize(direction);
    if (summa_spitball_vec3_length_sq(dir_u) <= 1e-12f) {
        return false;
    }

    SummaSpitballRaycastHit best    = {.fraction = 2.0f, .distance = max_distance + 1.0f};
    bool                    found   = false;
    float                   best_t  = max_distance;
    const SummaSpitballVec3 inv_dir = summa_spitball_vec3((fabsf(dir_u.x) > 1e-12f) ? (1.0f / dir_u.x) : INFINITY,
                                                          (fabsf(dir_u.y) > 1e-12f) ? (1.0f / dir_u.y) : INFINITY,
                                                          (fabsf(dir_u.z) > 1e-12f) ? (1.0f / dir_u.z) : INFINITY);

    for (size_t pi = 0u; pi < world->plane_body_count; pi++) {
        const uint32_t                 idx = world->plane_body_indices[pi];
        const SummaSpitballBody* const b   = &world->bodies[idx];
        if (!summa_spitball__filter_allows(b, idx, filter)) {
            continue;
        }
        SummaSpitballRaycastHit h = {};
        if (summa_spitball__raycast_body(b, idx, origin, dir_u, best_t, &h)) {
            best   = h;
            best_t = h.distance;
            found  = true;
        }
    }

    if (world->bvh.root != SUMMA_SPITBALL_BVH_NULL_NODE) {
        int32_t local_stack[256] = {};
        size_t  sp               = 0u;
        local_stack[sp++]        = world->bvh.root;
        while (sp > 0u) {
            const int32_t              nid  = local_stack[--sp];
            const SummaSpitballBvhNode n    = world->bvh.nodes[nid];
            float                      tmin = 0.0f;
            if (!summa_spitball_aabb_raycast(n.aabb, origin, inv_dir, best_t, &tmin)) {
                continue;
            }
            if (summa_spitball__bvh_is_leaf(&n)) {
                const SummaSpitballBody* const b = &world->bodies[n.body_index];
                if (!summa_spitball__filter_allows(b, n.body_index, filter)) {
                    continue;
                }
                SummaSpitballRaycastHit h = {};
                if (summa_spitball__raycast_body(b, n.body_index, origin, dir_u, best_t, &h)) {
                    best   = h;
                    best_t = h.distance;
                    found  = true;
                }
            } else if (sp + 2u <= 256u) {
                local_stack[sp++] = n.left;
                local_stack[sp++] = n.right;
            }
        }
    }

    if (found && out_hit != nullptr) {
        *out_hit = best;
    }
    return found;
}

static void summa_spitball__insert_sorted_hit(SummaSpitballRaycastHit* const out_hits,
                                              size_t* const                  count,
                                              const size_t                   max_hits,
                                              const SummaSpitballRaycastHit  hit) {
    if (*count < max_hits) {
        out_hits[(*count)++] = hit;
    } else if (hit.distance < out_hits[max_hits - 1u].distance) {
        out_hits[max_hits - 1u] = hit;
    } else {
        return;
    }
    size_t i = *count - 1u;
    while (i > 0u && out_hits[i - 1u].distance > out_hits[i].distance) {
        const SummaSpitballRaycastHit tmp = out_hits[i - 1u];
        out_hits[i - 1u]                  = out_hits[i];
        out_hits[i]                       = tmp;
        i--;
    }
}

size_t summa_spitball_raycast_all(const SummaSpitballWorld* const world,
                                  const SummaSpitballVec3         origin,
                                  const SummaSpitballVec3         direction,
                                  const float                     max_distance,
                                  const SummaSpitballQueryFilter  filter,
                                  SummaSpitballRaycastHit* const  out_hits,
                                  const size_t                    max_hits) {
    if (world == nullptr || out_hits == nullptr || max_hits == 0u || max_distance < 0.0f) {
        return 0u;
    }
    const SummaSpitballVec3 dir_u = summa_spitball_vec3_normalize(direction);
    if (summa_spitball_vec3_length_sq(dir_u) <= 1e-12f) {
        return 0u;
    }

    size_t                  hit_count = 0u;
    const SummaSpitballVec3 inv_dir   = summa_spitball_vec3((fabsf(dir_u.x) > 1e-12f) ? (1.0f / dir_u.x) : INFINITY,
                                                            (fabsf(dir_u.y) > 1e-12f) ? (1.0f / dir_u.y) : INFINITY,
                                                            (fabsf(dir_u.z) > 1e-12f) ? (1.0f / dir_u.z) : INFINITY);

    for (size_t pi = 0u; pi < world->plane_body_count; pi++) {
        const uint32_t                 idx = world->plane_body_indices[pi];
        const SummaSpitballBody* const b   = &world->bodies[idx];
        if (!summa_spitball__filter_allows(b, idx, filter)) {
            continue;
        }
        SummaSpitballRaycastHit h = {};
        if (summa_spitball__raycast_body(b, idx, origin, dir_u, max_distance, &h)) {
            summa_spitball__insert_sorted_hit(out_hits, &hit_count, max_hits, h);
        }
    }

    if (world->bvh.root != SUMMA_SPITBALL_BVH_NULL_NODE) {
        int32_t local_stack[256] = {};
        size_t  sp               = 0u;
        local_stack[sp++]        = world->bvh.root;
        while (sp > 0u) {
            const int32_t              nid  = local_stack[--sp];
            const SummaSpitballBvhNode n    = world->bvh.nodes[nid];
            float                      tmin = 0.0f;
            if (!summa_spitball_aabb_raycast(n.aabb, origin, inv_dir, max_distance, &tmin)) {
                continue;
            }
            if (summa_spitball__bvh_is_leaf(&n)) {
                const SummaSpitballBody* const b = &world->bodies[n.body_index];
                if (!summa_spitball__filter_allows(b, n.body_index, filter)) {
                    continue;
                }
                SummaSpitballRaycastHit h = {};
                if (summa_spitball__raycast_body(b, n.body_index, origin, dir_u, max_distance, &h)) {
                    summa_spitball__insert_sorted_hit(out_hits, &hit_count, max_hits, h);
                }
            } else if (sp + 2u <= 256u) {
                local_stack[sp++] = n.left;
                local_stack[sp++] = n.right;
            }
        }
    }
    return hit_count;
}

bool summa_spitball_sphere_cast(const SummaSpitballWorld* const world,
                                const SummaSpitballVec3         origin,
                                const float                     radius,
                                const SummaSpitballVec3         direction,
                                const float                     max_distance,
                                const SummaSpitballQueryFilter  filter,
                                SummaSpitballRaycastHit* const  out_hit) {
    if (world == nullptr || radius < 0.0f || max_distance < 0.0f) {
        return false;
    }
    if (radius <= 1e-6f) {
        return summa_spitball_raycast_closest(world, origin, direction, max_distance, filter, out_hit);
    }
    const SummaSpitballVec3 dir_u = summa_spitball_vec3_normalize(direction);
    if (summa_spitball_vec3_length_sq(dir_u) <= 1e-12f) {
        return false;
    }

    SummaSpitballRaycastHit best    = {.fraction = 2.0f, .distance = max_distance + 1.0f};
    bool                    found   = false;
    float                   best_t  = max_distance;
    const SummaSpitballVec3 inv_dir = summa_spitball_vec3((fabsf(dir_u.x) > 1e-12f) ? (1.0f / dir_u.x) : INFINITY,
                                                          (fabsf(dir_u.y) > 1e-12f) ? (1.0f / dir_u.y) : INFINITY,
                                                          (fabsf(dir_u.z) > 1e-12f) ? (1.0f / dir_u.z) : INFINITY);

    for (size_t pi = 0u; pi < world->plane_body_count; pi++) {
        const uint32_t                 idx = world->plane_body_indices[pi];
        const SummaSpitballBody* const b   = &world->bodies[idx];
        if (!summa_spitball__filter_allows(b, idx, filter)) {
            continue;
        }
        const SummaSpitballVec3 pn    = b->shape.as.plane.normal;
        const float             sdist = summa_spitball_vec3_dot(origin, pn) - b->shape.as.plane.distance;
        const float             denom = summa_spitball_vec3_dot(dir_u, pn);
        float                   d     = -1.0f;
        if (sdist <= radius) {
            d = 0.0f;
        } else if (denom < -1e-7f) {
            const float cand = (radius - sdist) / denom;
            if (cand >= 0.0f && cand <= best_t) {
                d = cand;
            }
        }
        if (d >= 0.0f && d <= best_t) {
            const SummaSpitballVec3 center_hit = summa_spitball_vec3_add(origin, summa_spitball_vec3_scale(dir_u, d));
            best_t                             = d;
            found                              = true;
            best                               = (SummaSpitballRaycastHit){
                .body_id  = (SummaSpitballBodyId){.index = idx, .generation = b->generation},
                .fraction = (max_distance > 0.0f) ? (d / max_distance) : 0.0f,
                .distance = d,
                .point    = summa_spitball_vec3_sub(center_hit, summa_spitball_vec3_scale(pn, radius)),
                .normal   = pn,
            };
        }
    }

    if (world->bvh.root != SUMMA_SPITBALL_BVH_NULL_NODE) {
        int32_t local_stack[256] = {};
        size_t  sp               = 0u;
        local_stack[sp++]        = world->bvh.root;
        while (sp > 0u) {
            const int32_t              nid  = local_stack[--sp];
            const SummaSpitballBvhNode n    = world->bvh.nodes[nid];
            const SummaSpitballAabb    exp  = summa_spitball_aabb_expand(n.aabb, radius);
            float                      tmin = 0.0f;
            if (!summa_spitball_aabb_raycast(exp, origin, inv_dir, best_t, &tmin)) {
                continue;
            }
            if (summa_spitball__bvh_is_leaf(&n)) {
                const SummaSpitballBody* const b = &world->bodies[n.body_index];
                if (!summa_spitball__filter_allows(b, n.body_index, filter)) {
                    continue;
                }
                float             d   = 0.0f;
                SummaSpitballVec3 nrm = {};
                if (summa_spitball__gjk_raycast_shape(
                        &b->shape, b->transform, origin, dir_u, best_t, radius, &d, &nrm)) {
                    const SummaSpitballVec3 center_hit =
                        summa_spitball_vec3_add(origin, summa_spitball_vec3_scale(dir_u, d));
                    best_t = d;
                    found  = true;
                    best   = (SummaSpitballRaycastHit){
                        .body_id  = (SummaSpitballBodyId){.index = n.body_index, .generation = b->generation},
                        .fraction = (max_distance > 0.0f) ? (d / max_distance) : 0.0f,
                        .distance = d,
                        .point    = summa_spitball_vec3_sub(center_hit, summa_spitball_vec3_scale(nrm, radius)),
                        .normal   = nrm,
                    };
                }
            } else if (sp + 2u <= 256u) {
                local_stack[sp++] = n.left;
                local_stack[sp++] = n.right;
            }
        }
    }

    if (found && out_hit != nullptr) {
        *out_hit = best;
    }
    return found;
}

size_t summa_spitball_query_aabb(const SummaSpitballWorld* const world,
                                 const SummaSpitballAabb         aabb,
                                 const SummaSpitballQueryFilter  filter,
                                 SummaSpitballBodyId* const      out_bodies,
                                 const size_t                    max_bodies) {
    if (world == nullptr || out_bodies == nullptr || max_bodies == 0u) {
        return 0u;
    }
    size_t count = 0u;

    for (size_t pi = 0u; pi < world->plane_body_count && count < max_bodies; pi++) {
        const uint32_t                 idx = world->plane_body_indices[pi];
        const SummaSpitballBody* const b   = &world->bodies[idx];
        if (!summa_spitball__filter_allows(b, idx, filter)) {
            continue;
        }
        const SummaSpitballVec3 pn         = b->shape.as.plane.normal;
        const SummaSpitballVec3 min_corner = summa_spitball_vec3((pn.x >= 0.0f) ? aabb.min.x : aabb.max.x,
                                                                 (pn.y >= 0.0f) ? aabb.min.y : aabb.max.y,
                                                                 (pn.z >= 0.0f) ? aabb.min.z : aabb.max.z);
        if (summa_spitball_vec3_dot(min_corner, pn) <= b->shape.as.plane.distance) {
            out_bodies[count++] = (SummaSpitballBodyId){.index = idx, .generation = b->generation};
        }
    }

    if (world->bvh.root != SUMMA_SPITBALL_BVH_NULL_NODE) {
        int32_t local_stack[256] = {};
        size_t  sp               = 0u;
        local_stack[sp++]        = world->bvh.root;
        while (sp > 0u && count < max_bodies) {
            const int32_t              nid = local_stack[--sp];
            const SummaSpitballBvhNode n   = world->bvh.nodes[nid];
            if (!summa_spitball_aabb_overlap(n.aabb, aabb)) {
                continue;
            }
            if (summa_spitball__bvh_is_leaf(&n)) {
                const SummaSpitballBody* const b = &world->bodies[n.body_index];
                if (summa_spitball__filter_allows(b, n.body_index, filter) &&
                    summa_spitball_aabb_overlap(b->world_aabb, aabb)) {
                    out_bodies[count++] = (SummaSpitballBodyId){.index = n.body_index, .generation = b->generation};
                }
            } else if (sp + 2u <= 256u) {
                local_stack[sp++] = n.left;
                local_stack[sp++] = n.right;
            }
        }
    }
    return count;
}

static bool summa_spitball__point_in_shape(const SummaSpitballShape* const shape,
                                           const SummaSpitballTransform    xf,
                                           const SummaSpitballVec3         point) {
    switch (shape->type) {
    case SUMMA_SPITBALL_SHAPE_PLANE:
        return summa_spitball_vec3_dot(point, shape->as.plane.normal) <= shape->as.plane.distance;
    case SUMMA_SPITBALL_SHAPE_SPHERE:
        return summa_spitball_vec3_length_sq(summa_spitball_vec3_sub(point, xf.position)) <=
               shape->as.sphere.radius * shape->as.sphere.radius;
    case SUMMA_SPITBALL_SHAPE_BOX: {
        const SummaSpitballVec3 lp = summa_spitball_transform_inv_point(xf, point);
        const SummaSpitballVec3 he = shape->as.box.half_extents;
        return fabsf(lp.x) <= he.x && fabsf(lp.y) <= he.y && fabsf(lp.z) <= he.z;
    }
    case SUMMA_SPITBALL_SHAPE_CAPSULE: {
        const SummaSpitballVec3 lp = summa_spitball_transform_inv_point(xf, point);
        const float             hh = shape->as.capsule.half_height;
        const float             cy = summa_spitball__clampf(lp.y, -hh, hh);
        const SummaSpitballVec3 d  = summa_spitball_vec3(lp.x, lp.y - cy, lp.z);
        return summa_spitball_vec3_length_sq(d) <= shape->as.capsule.radius * shape->as.capsule.radius;
    }
    case SUMMA_SPITBALL_SHAPE_CONVEX_HULL: {
        const SummaSpitballVec3 lp = summa_spitball_transform_inv_point(xf, point);
        if (shape->as.hull.face_count > 0u) {
            for (uint32_t f = 0u; f < shape->as.hull.face_count; f++) {
                const SummaSpitballHullFace hf = shape->as.hull.faces[f];
                const float                 d =
                    summa_spitball_vec3_dot(summa_spitball_vec3_sub(lp, shape->as.hull.vertices[hf.v0]), hf.normal);
                if (d > 1e-5f) {
                    return false;
                }
            }
            return true;
        }
        const SummaSpitballShape pt = summa_spitball_shape_sphere(1e-5f);
        SummaSpitballSimplex     s  = {};
        return summa_spitball__gjk_intersect(
            shape,
            xf,
            &pt,
            (SummaSpitballTransform){.position = point, .rotation = summa_spitball_quat_identity()},
            &s);
    }
    default:
        return false;
    }
}

size_t summa_spitball_overlap_point(const SummaSpitballWorld* const world,
                                    const SummaSpitballVec3         point,
                                    const SummaSpitballQueryFilter  filter,
                                    SummaSpitballBodyId* const      out_bodies,
                                    const size_t                    max_bodies) {
    if (world == nullptr || out_bodies == nullptr || max_bodies == 0u) {
        return 0u;
    }
    size_t count = 0u;

    for (size_t pi = 0u; pi < world->plane_body_count && count < max_bodies; pi++) {
        const uint32_t                 idx = world->plane_body_indices[pi];
        const SummaSpitballBody* const b   = &world->bodies[idx];
        if (summa_spitball__filter_allows(b, idx, filter) &&
            summa_spitball__point_in_shape(&b->shape, b->transform, point)) {
            out_bodies[count++] = (SummaSpitballBodyId){.index = idx, .generation = b->generation};
        }
    }

    if (world->bvh.root != SUMMA_SPITBALL_BVH_NULL_NODE) {
        const SummaSpitballAabb pt_aabb          = {.min = point, .max = point};
        int32_t                 local_stack[256] = {};
        size_t                  sp               = 0u;
        local_stack[sp++]                        = world->bvh.root;
        while (sp > 0u && count < max_bodies) {
            const int32_t              nid = local_stack[--sp];
            const SummaSpitballBvhNode n   = world->bvh.nodes[nid];
            if (!summa_spitball_aabb_overlap(n.aabb, pt_aabb)) {
                continue;
            }
            if (summa_spitball__bvh_is_leaf(&n)) {
                const SummaSpitballBody* const b = &world->bodies[n.body_index];
                if (summa_spitball__filter_allows(b, n.body_index, filter) &&
                    summa_spitball_aabb_contains_point(b->world_aabb, point) &&
                    summa_spitball__point_in_shape(&b->shape, b->transform, point)) {
                    out_bodies[count++] = (SummaSpitballBodyId){.index = n.body_index, .generation = b->generation};
                }
            } else if (sp + 2u <= 256u) {
                local_stack[sp++] = n.left;
                local_stack[sp++] = n.right;
            }
        }
    }
    return count;
}

const SummaSpitballContactEvent* summa_spitball_world_get_contact_events(const SummaSpitballWorld* const world,
                                                                         size_t* const                   out_count) {
    if (world == nullptr) {
        if (out_count != nullptr) {
            *out_count = 0u;
        }
        return nullptr;
    }
    if (out_count != nullptr) {
        *out_count = world->event_count;
    }
    return world->events;
}

const SummaSpitballContactManifold* summa_spitball_world_get_manifolds(const SummaSpitballWorld* const world,
                                                                       size_t* const                   out_count) {
    if (world == nullptr) {
        if (out_count != nullptr) {
            *out_count = 0u;
        }
        return nullptr;
    }
    if (out_count != nullptr) {
        *out_count = world->public_manifold_count;
    }
    return world->public_manifolds;
}

#endif /* SUMMA_SPITBALL_IMPLEMENTATION_ONCE */
#endif /* SUMMA_SPITBALL_IMPLEMENTATION */
