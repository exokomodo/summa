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
    bool                  is_bullet;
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
    bool              enable_ccd;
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
    float                  motor_damping;   /* Viscous damping / compliance for motor (> 0 enables CFM damping) */
    float                  break_impulse;   /* > 0 breaks and removes joint when reaction impulse exceeds threshold */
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
bool summa_spitball_body_is_bullet(const SummaSpitballWorld* world, SummaSpitballBodyId id);
void summa_spitball_body_set_bullet(SummaSpitballWorld* world, SummaSpitballBodyId id, bool is_bullet);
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
void  summa_spitball_joint_set_limits(
    SummaSpitballWorld* world, SummaSpitballJointId id, bool enable_limits, float lower_limit, float upper_limit);
void summa_spitball_joint_set_motor(
    SummaSpitballWorld* world, SummaSpitballJointId id, bool enable_motor, float motor_speed, float max_motor_force);
void  summa_spitball_joint_set_motor_damping(SummaSpitballWorld* world, SummaSpitballJointId id, float motor_damping);
void  summa_spitball_joint_set_break_impulse(SummaSpitballWorld* world, SummaSpitballJointId id, float break_impulse);
float summa_spitball_joint_get_reaction_impulse(const SummaSpitballWorld* world, SummaSpitballJointId id);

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

#if defined(__has_attribute)
#if __has_attribute(noinline)
#define SUMMA_SPITBALL__NOINLINE __attribute__((noinline))
#endif
#if __has_attribute(always_inline)
#define SUMMA_SPITBALL__ALWAYS_INLINE __attribute__((always_inline)) inline
#endif
#endif
#ifndef SUMMA_SPITBALL__NOINLINE
#define SUMMA_SPITBALL__NOINLINE
#endif
#ifndef SUMMA_SPITBALL__ALWAYS_INLINE
#define SUMMA_SPITBALL__ALWAYS_INLINE inline
#endif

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

inline static float summa_spitball__safe_sqrtf(const float v) {
    return (v > 0.0f) ? sqrtf(v) : 0.0f;
}

inline static SummaSpitballVec3 summa_spitball__v3(const float x, const float y, const float z) {
    return (SummaSpitballVec3){.x = x, .y = y, .z = z};
}

inline static SummaSpitballVec3 summa_spitball__v3_add(const SummaSpitballVec3 a, const SummaSpitballVec3 b) {
    return (SummaSpitballVec3){.x = a.x + b.x, .y = a.y + b.y, .z = a.z + b.z};
}

inline static SummaSpitballVec3 summa_spitball__v3_sub(const SummaSpitballVec3 a, const SummaSpitballVec3 b) {
    return (SummaSpitballVec3){.x = a.x - b.x, .y = a.y - b.y, .z = a.z - b.z};
}

inline static SummaSpitballVec3 summa_spitball__v3_neg(const SummaSpitballVec3 v) {
    return (SummaSpitballVec3){.x = -v.x, .y = -v.y, .z = -v.z};
}

inline static SummaSpitballVec3 summa_spitball__v3_scale(const SummaSpitballVec3 v, const float s) {
    return (SummaSpitballVec3){.x = v.x * s, .y = v.y * s, .z = v.z * s};
}

inline static SummaSpitballVec3 summa_spitball__v3_mul(const SummaSpitballVec3 a, const SummaSpitballVec3 b) {
    return (SummaSpitballVec3){.x = a.x * b.x, .y = a.y * b.y, .z = a.z * b.z};
}

inline static float summa_spitball__v3_dot(const SummaSpitballVec3 a, const SummaSpitballVec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline static SummaSpitballVec3 summa_spitball__v3_cross(const SummaSpitballVec3 a, const SummaSpitballVec3 b) {
    return (SummaSpitballVec3){
        .x = a.y * b.z - a.z * b.y,
        .y = a.z * b.x - a.x * b.z,
        .z = a.x * b.y - a.y * b.x,
    };
}

inline static float summa_spitball__v3_len_sq(const SummaSpitballVec3 v) {
    return v.x * v.x + v.y * v.y + v.z * v.z;
}

inline static SummaSpitballVec3
summa_spitball__v3_lerp(const SummaSpitballVec3 a, const SummaSpitballVec3 b, const float t) {
    return (SummaSpitballVec3){
        .x = a.x + (b.x - a.x) * t,
        .y = a.y + (b.y - a.y) * t,
        .z = a.z + (b.z - a.z) * t,
    };
}

inline static SummaSpitballVec3 summa_spitball__v3_min(const SummaSpitballVec3 a, const SummaSpitballVec3 b) {
    return (SummaSpitballVec3){
        .x = a.x < b.x ? a.x : b.x,
        .y = a.y < b.y ? a.y : b.y,
        .z = a.z < b.z ? a.z : b.z,
    };
}

inline static SummaSpitballVec3 summa_spitball__v3_max(const SummaSpitballVec3 a, const SummaSpitballVec3 b) {
    return (SummaSpitballVec3){
        .x = a.x > b.x ? a.x : b.x,
        .y = a.y > b.y ? a.y : b.y,
        .z = a.z > b.z ? a.z : b.z,
    };
}

inline static SummaSpitballVec3 summa_spitball__v3_normalize(const SummaSpitballVec3 v) {
    const float len_sq = summa_spitball__v3_len_sq(v);
    if (len_sq <= 1e-24f) {
        return (SummaSpitballVec3){0.0f, 0.0f, 0.0f};
    }
    return summa_spitball__v3_scale(v, 1.0f / sqrtf(len_sq));
}

inline static SummaSpitballMat3 summa_spitball__quat_to_mat3(const SummaSpitballQuat q) {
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
                {1.0f - 2.0f * (yy + zz), 2.0f * (xy + wz), 2.0f * (xz - wy)},
                {2.0f * (xy - wz), 1.0f - 2.0f * (xx + zz), 2.0f * (yz + wx)},
                {2.0f * (xz + wy), 2.0f * (yz - wx), 1.0f - 2.0f * (xx + yy)},
            },
    };
}

inline static SummaSpitballVec3 summa_spitball__mat3_mul_v3(const SummaSpitballMat3 m, const SummaSpitballVec3 v) {
    return (SummaSpitballVec3){
        .x = m.cols[0].x * v.x + m.cols[1].x * v.y + m.cols[2].x * v.z,
        .y = m.cols[0].y * v.x + m.cols[1].y * v.y + m.cols[2].y * v.z,
        .z = m.cols[0].z * v.x + m.cols[1].z * v.y + m.cols[2].z * v.z,
    };
}

inline static SummaSpitballVec3 summa_spitball__mat3_tmul_v3(const SummaSpitballMat3 m, const SummaSpitballVec3 v) {
    return (SummaSpitballVec3){
        .x = summa_spitball__v3_dot(m.cols[0], v),
        .y = summa_spitball__v3_dot(m.cols[1], v),
        .z = summa_spitball__v3_dot(m.cols[2], v),
    };
}

inline static SummaSpitballVec3 summa_spitball__quat_rot(const SummaSpitballQuat q, const SummaSpitballVec3 v) {
    const SummaSpitballVec3 u  = {q.x, q.y, q.z};
    const SummaSpitballVec3 t  = summa_spitball__v3_scale(summa_spitball__v3_cross(u, v), 2.0f);
    const SummaSpitballVec3 qt = summa_spitball__v3_scale(t, q.w);
    const SummaSpitballVec3 ut = summa_spitball__v3_cross(u, t);
    return summa_spitball__v3_add(v, summa_spitball__v3_add(qt, ut));
}

inline static SummaSpitballVec3 summa_spitball__quat_inv_rot(const SummaSpitballQuat q, const SummaSpitballVec3 v) {
    const SummaSpitballVec3 u  = {-q.x, -q.y, -q.z};
    const SummaSpitballVec3 t  = summa_spitball__v3_scale(summa_spitball__v3_cross(u, v), 2.0f);
    const SummaSpitballVec3 qt = summa_spitball__v3_scale(t, q.w);
    const SummaSpitballVec3 ut = summa_spitball__v3_cross(u, t);
    return summa_spitball__v3_add(v, summa_spitball__v3_add(qt, ut));
}

inline static bool summa_spitball__aabb_overlap(const SummaSpitballAabb a, const SummaSpitballAabb b) {
    return (a.min.x <= b.max.x && a.max.x >= b.min.x) && (a.min.y <= b.max.y && a.max.y >= b.min.y) &&
           (a.min.z <= b.max.z && a.max.z >= b.min.z);
}

inline static SummaSpitballAabb summa_spitball__aabb_union(const SummaSpitballAabb a, const SummaSpitballAabb b) {
    return (SummaSpitballAabb){
        .min = summa_spitball__v3_min(a.min, b.min),
        .max = summa_spitball__v3_max(a.max, b.max),
    };
}

inline static bool summa_spitball__aabb_raycast(const SummaSpitballAabb aabb,
                                                const SummaSpitballVec3 origin,
                                                const SummaSpitballVec3 inv_dir,
                                                const float             max_distance,
                                                float* const            out_tmin) {
    float tmin = 0.0f;
    float tmax = max_distance;

    if (!isfinite(inv_dir.x)) {
        if (origin.x < aabb.min.x || origin.x > aabb.max.x) {
            return false;
        }
    } else {
        float t1 = (aabb.min.x - origin.x) * inv_dir.x;
        float t2 = (aabb.max.x - origin.x) * inv_dir.x;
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

    if (!isfinite(inv_dir.y)) {
        if (origin.y < aabb.min.y || origin.y > aabb.max.y) {
            return false;
        }
    } else {
        float t1 = (aabb.min.y - origin.y) * inv_dir.y;
        float t2 = (aabb.max.y - origin.y) * inv_dir.y;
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

    if (!isfinite(inv_dir.z)) {
        if (origin.z < aabb.min.z || origin.z > aabb.max.z) {
            return false;
        }
    } else {
        float t1 = (aabb.min.z - origin.z) * inv_dir.z;
        float t2 = (aabb.max.z - origin.z) * inv_dir.z;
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

    if (out_tmin != nullptr) {
        *out_tmin = tmin;
    }
    return true;
}

inline static bool summa_spitball__aabb_raycast_fast(const SummaSpitballAabb aabb,
                                                     const SummaSpitballVec3 inv_dir,
                                                     const SummaSpitballVec3 neg_orig_inv,
                                                     const float             max_distance,
                                                     float* const            out_tmin) {
    const float tx1 = aabb.min.x * inv_dir.x + neg_orig_inv.x;
    const float tx2 = aabb.max.x * inv_dir.x + neg_orig_inv.x;
    const float ty1 = aabb.min.y * inv_dir.y + neg_orig_inv.y;
    const float ty2 = aabb.max.y * inv_dir.y + neg_orig_inv.y;
    const float tz1 = aabb.min.z * inv_dir.z + neg_orig_inv.z;
    const float tz2 = aabb.max.z * inv_dir.z + neg_orig_inv.z;

    const float tmin_x = (tx1 < tx2) ? tx1 : tx2;
    const float tmax_x = (tx1 > tx2) ? tx1 : tx2;
    const float tmin_y = (ty1 < ty2) ? ty1 : ty2;
    const float tmax_y = (ty1 > ty2) ? ty1 : ty2;
    const float tmin_z = (tz1 < tz2) ? tz1 : tz2;
    const float tmax_z = (tz1 > tz2) ? tz1 : tz2;

    float tmin = (tmin_x > 0.0f) ? tmin_x : 0.0f;
    if (tmin_y > tmin) {
        tmin = tmin_y;
    }
    if (tmin_z > tmin) {
        tmin = tmin_z;
    }

    float tmax = (tmax_x < max_distance) ? tmax_x : max_distance;
    if (tmax_y < tmax) {
        tmax = tmax_y;
    }
    if (tmax_z < tmax) {
        tmax = tmax_z;
    }

    if (tmin <= tmax) {
        *out_tmin = tmin;
        return true;
    }
    return false;
}

inline static void summa_spitball__orthonormal_basis(const SummaSpitballVec3  n,
                                                     SummaSpitballVec3* const out_t0,
                                                     SummaSpitballVec3* const out_t1) {
    const SummaSpitballVec3 ref =
        (fabsf(n.x) >= 0.57735f) ? summa_spitball__v3(0.0f, 1.0f, 0.0f) : summa_spitball__v3(1.0f, 0.0f, 0.0f);
    const SummaSpitballVec3 t0 = summa_spitball__v3_normalize(summa_spitball__v3_cross(n, ref));
    *out_t0                    = t0;
    *out_t1                    = summa_spitball__v3_cross(n, t0);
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
        const SummaSpitballShape* hull;
    } as;
} SummaSpitballShapeView;

inline static SummaSpitballShapeView summa_spitball__shape_view_from_shape(const SummaSpitballShape* const s) {
    SummaSpitballShapeView v = {};
    if (s == nullptr) {
        v.type = SUMMA_SPITBALL_SHAPE_PLANE;
        return v;
    }
    v.type = s->type;
    switch (s->type) {
    case SUMMA_SPITBALL_SHAPE_SPHERE:
        v.as.sphere.radius = s->as.sphere.radius;
        break;
    case SUMMA_SPITBALL_SHAPE_BOX:
        v.as.box.half_extents = s->as.box.half_extents;
        break;
    case SUMMA_SPITBALL_SHAPE_CAPSULE:
        v.as.capsule.radius      = s->as.capsule.radius;
        v.as.capsule.half_height = s->as.capsule.half_height;
        break;
    case SUMMA_SPITBALL_SHAPE_PLANE:
        v.as.plane.normal   = s->as.plane.normal;
        v.as.plane.distance = s->as.plane.distance;
        break;
    case SUMMA_SPITBALL_SHAPE_CONVEX_HULL:
        v.as.hull = s;
        break;
    default:
        break;
    }
    return v;
}

static SummaSpitballVec3 summa_spitball__shape_view_support(const SummaSpitballShapeView* const view,
                                                            const SummaSpitballTransform        xf,
                                                            const SummaSpitballVec3             world_dir) {
    if (view == nullptr) {
        return xf.position;
    }
    SummaSpitballVec3 dir = summa_spitball__v3_normalize(world_dir);
    if (summa_spitball__v3_len_sq(dir) <= 1e-12f) {
        dir = summa_spitball__v3(0.0f, 1.0f, 0.0f);
    }

    switch (view->type) {
    case SUMMA_SPITBALL_SHAPE_SPHERE:
        return summa_spitball__v3_add(xf.position, summa_spitball__v3_scale(dir, view->as.sphere.radius));
    case SUMMA_SPITBALL_SHAPE_BOX: {
        const SummaSpitballVec3 local_d = summa_spitball__quat_inv_rot(xf.rotation, dir);
        const SummaSpitballVec3 he      = view->as.box.half_extents;
        const SummaSpitballVec3 local_s = summa_spitball__v3((local_d.x >= 0.0f) ? he.x : -he.x,
                                                             (local_d.y >= 0.0f) ? he.y : -he.y,
                                                             (local_d.z >= 0.0f) ? he.z : -he.z);
        return summa_spitball__v3_add(xf.position, summa_spitball__quat_rot(xf.rotation, local_s));
    }
    case SUMMA_SPITBALL_SHAPE_CAPSULE: {
        const SummaSpitballVec3 local_d = summa_spitball__quat_inv_rot(xf.rotation, dir);
        const float             hh      = view->as.capsule.half_height;
        const SummaSpitballVec3 end_pt  = summa_spitball__v3(0.0f, (local_d.y >= 0.0f) ? hh : -hh, 0.0f);
        const SummaSpitballVec3 local_s =
            summa_spitball__v3_add(end_pt, summa_spitball__v3_scale(local_d, view->as.capsule.radius));
        return summa_spitball__v3_add(xf.position, summa_spitball__quat_rot(xf.rotation, local_s));
    }
    case SUMMA_SPITBALL_SHAPE_CONVEX_HULL: {
        const SummaSpitballShape* const hull = view->as.hull;
        if (hull == nullptr || hull->as.hull.vertex_count == 0u) {
            return xf.position;
        }
        const SummaSpitballVec3 local_d = summa_spitball__quat_inv_rot(xf.rotation, dir);
        uint32_t                best_i  = 0u;
        float                   best_d  = summa_spitball__v3_dot(hull->as.hull.vertices[0], local_d);
        for (uint32_t i = 1u; i < hull->as.hull.vertex_count; i++) {
            const float d = summa_spitball__v3_dot(hull->as.hull.vertices[i], local_d);
            if (d > best_d) {
                best_d = d;
                best_i = i;
            }
        }
        return summa_spitball__v3_add(xf.position,
                                      summa_spitball__quat_rot(xf.rotation, hull->as.hull.vertices[best_i]));
    }
    case SUMMA_SPITBALL_SHAPE_PLANE:
    default:
        return xf.position;
    }
}

inline static SummaSpitballAabb summa_spitball__shape_view_compute_aabb_rot(const SummaSpitballShapeView* const view,
                                                                            const SummaSpitballVec3             pos,
                                                                            const SummaSpitballMat3             m) {
    if (view == nullptr) {
        return (SummaSpitballAabb){.min = pos, .max = pos};
    }

    switch (view->type) {
    case SUMMA_SPITBALL_SHAPE_SPHERE: {
        const float             r = view->as.sphere.radius;
        const SummaSpitballVec3 e = summa_spitball__v3(r, r, r);
        return (SummaSpitballAabb){
            .min = summa_spitball__v3_sub(pos, e),
            .max = summa_spitball__v3_add(pos, e),
        };
    }
    case SUMMA_SPITBALL_SHAPE_BOX: {
        const SummaSpitballVec3 he = view->as.box.half_extents;
        const SummaSpitballVec3 ex =
            summa_spitball__v3(fabsf(m.cols[0].x) * he.x + fabsf(m.cols[1].x) * he.y + fabsf(m.cols[2].x) * he.z,
                               fabsf(m.cols[0].y) * he.x + fabsf(m.cols[1].y) * he.y + fabsf(m.cols[2].y) * he.z,
                               fabsf(m.cols[0].z) * he.x + fabsf(m.cols[1].z) * he.y + fabsf(m.cols[2].z) * he.z);
        return (SummaSpitballAabb){
            .min = summa_spitball__v3_sub(pos, ex),
            .max = summa_spitball__v3_add(pos, ex),
        };
    }
    case SUMMA_SPITBALL_SHAPE_CAPSULE: {
        const SummaSpitballVec3 axis_y = summa_spitball__v3_scale(m.cols[1], view->as.capsule.half_height);
        const SummaSpitballVec3 a      = summa_spitball__v3_sub(pos, axis_y);
        const SummaSpitballVec3 b      = summa_spitball__v3_add(pos, axis_y);
        const float             r      = view->as.capsule.radius;
        const SummaSpitballVec3 pad    = summa_spitball__v3(r, r, r);
        return (SummaSpitballAabb){
            .min = summa_spitball__v3_sub(summa_spitball__v3_min(a, b), pad),
            .max = summa_spitball__v3_add(summa_spitball__v3_max(a, b), pad),
        };
    }
    case SUMMA_SPITBALL_SHAPE_CONVEX_HULL: {
        const SummaSpitballShape* const hull = view->as.hull;
        if (hull == nullptr || hull->as.hull.vertex_count == 0u) {
            return (SummaSpitballAabb){.min = pos, .max = pos};
        }
        const SummaSpitballVec3 p0 =
            summa_spitball__v3_add(pos, summa_spitball__mat3_mul_v3(m, hull->as.hull.vertices[0]));
        SummaSpitballVec3 bmin = p0;
        SummaSpitballVec3 bmax = p0;
        for (uint32_t i = 1u; i < hull->as.hull.vertex_count; i++) {
            const SummaSpitballVec3 p =
                summa_spitball__v3_add(pos, summa_spitball__mat3_mul_v3(m, hull->as.hull.vertices[i]));
            bmin = summa_spitball__v3_min(bmin, p);
            bmax = summa_spitball__v3_max(bmax, p);
        }
        return (SummaSpitballAabb){.min = bmin, .max = bmax};
    }
    case SUMMA_SPITBALL_SHAPE_PLANE:
    default: {
        const SummaSpitballVec3 big = summa_spitball__v3(1e5f, 1e5f, 1e5f);
        return (SummaSpitballAabb){
            .min = summa_spitball__v3_neg(big),
            .max = big,
        };
    }
    }
}

static SummaSpitballAabb summa_spitball__shape_view_compute_aabb(const SummaSpitballShapeView* const view,
                                                                 const SummaSpitballTransform        xf) {
    if (view == nullptr) {
        return (SummaSpitballAabb){.min = xf.position, .max = xf.position};
    }
    if (view->type == SUMMA_SPITBALL_SHAPE_SPHERE) {
        const float             r = view->as.sphere.radius;
        const SummaSpitballVec3 e = summa_spitball__v3(r, r, r);
        return (SummaSpitballAabb){
            .min = summa_spitball__v3_sub(xf.position, e),
            .max = summa_spitball__v3_add(xf.position, e),
        };
    }
    const SummaSpitballMat3 m = (view->type == SUMMA_SPITBALL_SHAPE_PLANE) ? summa_spitball_mat3_identity()
                                                                           : summa_spitball__quat_to_mat3(xf.rotation);
    return summa_spitball__shape_view_compute_aabb_rot(view, xf.position, m);
}

static SummaSpitballMassProps
summa_spitball__shape_view_compute_mass_explicit(const SummaSpitballShapeView* const view, const float mass) {
    SummaSpitballMassProps out = {};
    if (view == nullptr || view->type == SUMMA_SPITBALL_SHAPE_PLANE || mass <= 0.0f) {
        return out;
    }

    out.mass     = mass;
    out.inv_mass = 1.0f / mass;

    switch (view->type) {
    case SUMMA_SPITBALL_SHAPE_SPHERE: {
        const float r     = view->as.sphere.radius;
        const float i     = 0.4f * mass * r * r;
        out.local_inertia = summa_spitball_mat3_diag(summa_spitball__v3(i, i, i));
        break;
    }
    case SUMMA_SPITBALL_SHAPE_BOX: {
        const SummaSpitballMat3 u = summa_spitball__box_unit_inertia(view->as.box.half_extents);
        out.local_inertia =
            summa_spitball_mat3_diag(summa_spitball__v3(u.cols[0].x * mass, u.cols[1].y * mass, u.cols[2].z * mass));
        break;
    }
    case SUMMA_SPITBALL_SHAPE_CAPSULE: {
        const float r     = view->as.capsule.radius;
        const float hh    = view->as.capsule.half_height;
        const float r2    = r * r;
        const float vc    = SUMMA_SPITBALL_PI * r2 * (2.0f * hh);
        const float vs    = (4.0f / 3.0f) * SUMMA_SPITBALL_PI * r2 * r;
        const float vt    = vc + vs;
        const float mc    = (vt > 1e-12f) ? (mass * (vc / vt)) : 0.0f;
        const float ms    = mass - mc;
        const float iy    = mc * 0.5f * r2 + ms * 0.4f * r2;
        const float ixz   = mc * (0.25f * r2 + (hh * hh) / 3.0f) + ms * (0.4f * r2 + hh * hh + 0.75f * r * hh);
        out.local_inertia = summa_spitball_mat3_diag(summa_spitball__v3(ixz, iy, ixz));
        break;
    }
    case SUMMA_SPITBALL_SHAPE_CONVEX_HULL: {
        if (view->as.hull == nullptr) {
            return (SummaSpitballMassProps){};
        }
        const SummaSpitballMat3 u = view->as.hull->as.hull.unit_inertia;
        out.local_inertia         = (SummaSpitballMat3){
            .cols =
                {
                    summa_spitball__v3_scale(u.cols[0], mass),
                    summa_spitball__v3_scale(u.cols[1], mass),
                    summa_spitball__v3_scale(u.cols[2], mass),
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

static SummaSpitballMassProps summa_spitball__shape_view_compute_mass(const SummaSpitballShapeView* const view,
                                                                      const float                         density) {
    if (view == nullptr || view->type == SUMMA_SPITBALL_SHAPE_PLANE || density <= 0.0f) {
        return (SummaSpitballMassProps){};
    }
    float volume = 1.0f;
    switch (view->type) {
    case SUMMA_SPITBALL_SHAPE_SPHERE: {
        const float r = view->as.sphere.radius;
        volume        = (4.0f / 3.0f) * SUMMA_SPITBALL_PI * r * r * r;
        break;
    }
    case SUMMA_SPITBALL_SHAPE_BOX: {
        const SummaSpitballVec3 he = view->as.box.half_extents;
        volume                     = 8.0f * he.x * he.y * he.z;
        break;
    }
    case SUMMA_SPITBALL_SHAPE_CAPSULE: {
        const float r = view->as.capsule.radius;
        volume        = SUMMA_SPITBALL_PI * r * r * (2.0f * view->as.capsule.half_height + (4.0f / 3.0f) * r);
        break;
    }
    case SUMMA_SPITBALL_SHAPE_CONVEX_HULL:
        volume = (view->as.hull != nullptr) ? view->as.hull->as.hull.volume : 0.0f;
        break;
    case SUMMA_SPITBALL_SHAPE_PLANE:
    default:
        return (SummaSpitballMassProps){};
    }
    return summa_spitball__shape_view_compute_mass_explicit(view, volume * density);
}

SummaSpitballVec3 summa_spitball_shape_support(const SummaSpitballShape* const shape,
                                               const SummaSpitballTransform    xf,
                                               const SummaSpitballVec3         world_dir) {
    if (shape == nullptr) {
        return xf.position;
    }
    const SummaSpitballShapeView view = summa_spitball__shape_view_from_shape(shape);
    return summa_spitball__shape_view_support(&view, xf, world_dir);
}

SummaSpitballAabb summa_spitball_shape_compute_aabb(const SummaSpitballShape* const shape,
                                                    const SummaSpitballTransform    xf) {
    if (shape == nullptr) {
        return (SummaSpitballAabb){.min = xf.position, .max = xf.position};
    }
    const SummaSpitballShapeView view = summa_spitball__shape_view_from_shape(shape);
    return summa_spitball__shape_view_compute_aabb(&view, xf);
}

SummaSpitballMassProps summa_spitball_shape_compute_mass_explicit(const SummaSpitballShape* const shape,
                                                                  const float                     mass) {
    if (shape == nullptr) {
        return (SummaSpitballMassProps){};
    }
    const SummaSpitballShapeView view = summa_spitball__shape_view_from_shape(shape);
    return summa_spitball__shape_view_compute_mass_explicit(&view, mass);
}

SummaSpitballMassProps summa_spitball_shape_compute_mass(const SummaSpitballShape* const shape, const float density) {
    if (shape == nullptr) {
        return (SummaSpitballMassProps){};
    }
    const SummaSpitballShapeView view = summa_spitball__shape_view_from_shape(shape);
    return summa_spitball__shape_view_compute_mass(&view, density);
}

/* ── Internal World Structures ───────────────────────────────────────────── */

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
            uint32_t hull_index;
        } hull;
    } as;
} SummaSpitballBodyShape;

/* Cold scheme-facing body view synced lazily via summa_spitball__get_body(). */
typedef struct {
    uint32_t               generation;
    uint8_t                alive;
    uint8_t                type;
    SummaSpitballTransform transform;
    SummaSpitballShape     shape;
} SummaSpitballBody;

/* Compact ~240B hot simulation body used exclusively inside physics/query paths. */
typedef struct {
    uint32_t               generation;
    uint8_t                alive;
    uint8_t                type;
    uint8_t                linear_lock_mask;
    uint8_t                angular_lock_mask;
    uint8_t                is_sensor;
    uint8_t                can_sleep;
    uint8_t                is_sleeping;
    uint8_t                is_bullet;
    uint8_t                ccd_handled;
    uint8_t                is_diag_inertia;
    uint8_t                is_isotropic_inertia;
    uint8_t                bvh_dirty;
    uint8_t                is_bsph_regular;
    SummaSpitballBodyShape shape;

    SummaSpitballTransform transform;
    SummaSpitballMat3      rot;
    SummaSpitballVec3      linear_velocity;
    SummaSpitballVec3      angular_velocity;
    SummaSpitballVec3      force;
    SummaSpitballVec3      torque;

    float             mass;
    float             inv_mass;
    SummaSpitballVec3 inv_mass_vec;
    SummaSpitballMat3 local_inv_inertia;
    SummaSpitballMat3 world_inv_inertia;

    float    linear_damping;
    float    angular_damping;
    float    friction;
    float    restitution;
    float    gravity_scale;
    float    sleep_timer;
    float    bounding_radius;
    float    inner_radius;
    uint32_t collision_category;
    uint32_t collision_mask;
    uint32_t non_colliding_joint_count;
    void*    user_data;

    int32_t           bvh_proxy;
    SummaSpitballAabb world_aabb;
} SummaSpitballSimBody;

typedef struct {
    float    min_a, max_a;
    float    min_b, max_b;
    float    min_c, max_c;
    uint32_t body_idx;
    uint32_t flags; /* bit 0: active, bit 1: dynamic */
} SummaSpitballSapEntry;

typedef struct {
    bool                   alive;
    uint32_t               generation;
    SummaSpitballJointType type;
    SummaSpitballBodyId    body_a;
    SummaSpitballBodyId    body_b;
    uint32_t               idx_a;
    uint32_t               idx_b;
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
    float                  motor_damping;
    float                  break_impulse;
    float                  reaction_impulse;
    float                  substep_impulse;
    float                  prev_hinge_angle;
    bool                   has_prev_hinge_angle;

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
    float             motor_eff;
    float             motor_gamma;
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
    int8_t            limit_dir;      /* -1 = upper, +1 = lower, 2 = locked, 0 = inactive */
    int8_t            prev_limit_dir; /* Previous step limit state for safe warm-starting */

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
    SummaSpitballVec3            sphere_jt;
    float                        twist_impulse;
    bool                         has_sphere_jt;
    bool                         touching;
    bool                         prev_touching;
    bool                         step_start_touching;
    bool                         touched_this_step;
} SummaSpitballManifoldEntry;

typedef struct {
    float v[4];
} SummaSpitballSimd4Float4;

typedef struct {
    float j_ax[4], j_ay[4], j_az[4];
    float j_bx[4], j_by[4], j_bz[4];
    float i_ax[4], i_ay[4], i_az[4];
    float i_bx[4], i_by[4], i_bz[4];
    float nm[4], rb_bias[4], jn[4];
} SummaSpitballSimd4NormPt;

typedef struct {
    uint32_t ia[4], ib[4];
    float    ima[4], imb[4];
    float    nx[4], ny[4], nz[4];
    float    mu[4], nm[4], rb_bias[4], jn[4];
    float    ra_len[4], rb_len[4], ira[4], irb[4];
    float    tm[4], jtx[4], jty[4], jtz[4];
    float    _pad[4];
} SummaSpitballSimd4SphereBlk;

typedef struct {
    uint32_t ia[4];
    float    ima[4];
    float    nx[4], ny[4], nz[4];
    float    mu[4], nm[4], rb_bias[4], jn[4];
    float    ra_len[4], ira[4], tm[4];
    float    jtx[4], jty[4], jtz[4];
    float    _pad[4];
} SummaSpitballSimd4SphereStaticBlk;

typedef struct {
    float j_ax[4], j_ay[4], j_az[4];
    float i_ax[4], i_ay[4], i_az[4];
    float nm[4], rb_bias[4], jn[4];
} SummaSpitballSimd4NormPtStatic;

typedef struct {
    uint32_t ia[4], ib[4];
    float    ima[4], imb[4], mu[4];
    float    nx[4], ny[4], nz[4];
    float    t0x[4], t0y[4], t0z[4];
    float    t1x[4], t1y[4], t1z[4];
    float    j_ax[4], j_ay[4], j_az[4];
    float    j_bx[4], j_by[4], j_bz[4];
    float    i_ax[4], i_ay[4], i_az[4];
    float    i_bx[4], i_by[4], i_bz[4];
    float    nm[4], rb_bias[4], jn[4];
    float    rax[4], ray[4], raz[4];
    float    rbx[4], rby[4], rbz[4];
    float    t0_iax[4], t0_iay[4], t0_iaz[4];
    float    t0_ibx[4], t0_iby[4], t0_ibz[4];
    float    t1_iax[4], t1_iay[4], t1_iaz[4];
    float    t1_ibx[4], t1_iby[4], t1_ibz[4];
    float    tm0[4], tm1[4], jt0[4], jt1[4];
} SummaSpitballSimd4Gen1Blk;

typedef struct {
    uint32_t ia[4];
    float    ima[4], mu[4];
    float    nx[4], ny[4], nz[4];
    float    t0x[4], t0y[4], t0z[4];
    float    t1x[4], t1y[4], t1z[4];
    float    rax[4], ray[4], raz[4];
    float    t0_iax[4], t0_iay[4], t0_iaz[4];
    float    t1_iax[4], t1_iay[4], t1_iaz[4];
    float    tm0[4], tm1[4], jt0[4], jt1[4];
    float    twist_r[4], twist_m[4], j_twist[4];
    float    tw_iax[4], tw_iay[4], tw_iaz[4];
    uint32_t pt_off, pt_cnt, has_pos, _pad;
} SummaSpitballSimd4GenStaticBlk;

typedef struct {
    uint32_t ia[4], ib[4];
    float    ima[4], imb[4], mu[4];
    float    nx[4], ny[4], nz[4];
    float    t0x[4], t0y[4], t0z[4];
    float    t1x[4], t1y[4], t1z[4];
    float    rax[4], ray[4], raz[4];
    float    rbx[4], rby[4], rbz[4];
    float    t0_iax[4], t0_iay[4], t0_iaz[4];
    float    t0_ibx[4], t0_iby[4], t0_ibz[4];
    float    t1_iax[4], t1_iay[4], t1_iaz[4];
    float    t1_ibx[4], t1_iby[4], t1_ibz[4];
    float    tm0[4], tm1[4], jt0[4], jt1[4];
    float    twist_r[4], twist_m[4], j_twist[4];
    float    tw_iax[4], tw_iay[4], tw_iaz[4];
    float    tw_ibx[4], tw_iby[4], tw_ibz[4];
    uint32_t pt_off, pt_cnt, has_pos, _pad;
} SummaSpitballSimd4GenBlk;

typedef struct {
    uint32_t man_idx[4];
    float    pos_bias[4];
    uint8_t  pt_cnt[4];
    uint8_t  has_pos;
    uint8_t  _pad[11];
} SummaSpitballSimd4Meta;

typedef struct {
    SummaSpitballVec3 v;
    float             _pad0;
    SummaSpitballVec3 w;
    float             _pad1;
} SummaSpitballSolverVel;

typedef struct {
    /* Cache line 0: velocity normal + position solver */
    SummaSpitballVec3 ra;
    float             normal_mass;
    SummaSpitballVec3 rb;
    float             restitution_bias;
    SummaSpitballVec3 i_ra_x_n;
    float             jn;
    SummaSpitballVec3 i_rb_x_n;
    float             pos_bias;

    /* Cache line 1: velocity tangent friction */
    SummaSpitballVec3 i_ra_x_t0;
    float             tangent_mass0;
    SummaSpitballVec3 i_rb_x_t0;
    float             tangent_mass1;
    SummaSpitballVec3 i_ra_x_t1;
    float             jt0;
    SummaSpitballVec3 i_rb_x_t1;
    float             jt1;
} SummaSpitballSolverContactPt;

typedef struct {
    uint32_t          idx_a;
    uint32_t          idx_b;
    uint32_t          manifold_idx;
    uint32_t          pt_offset;
    uint32_t          point_count;
    float             friction;
    SummaSpitballVec3 n;
    SummaSpitballVec3 t0;
    SummaSpitballVec3 t1;
    SummaSpitballVec3 inv_m_a_n;
    SummaSpitballVec3 inv_m_b_n;
    SummaSpitballVec3 inv_m_a_t0;
    SummaSpitballVec3 inv_m_b_t0;
    SummaSpitballVec3 inv_m_a_t1;
    SummaSpitballVec3 inv_m_b_t1;
} SummaSpitballSolverManifold;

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

    SummaSpitballBody*    bodies;
    SummaSpitballSimBody* sim_bodies;
    size_t                body_cap;
    size_t                body_count;
    uint32_t*             free_bodies;
    size_t                free_body_count;
    size_t                free_body_cap;

    SummaSpitballShape* hull_pool;
    size_t              hull_cap;
    uint32_t*           free_hulls;
    size_t              free_hull_count;
    size_t              free_hull_cap;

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
    bool                          public_manifolds_dirty;
    bool                          events_dirty;

    SummaSpitballPairMapSlot* pair_map;
    size_t                    pair_map_cap;
    size_t                    pair_map_used;

    SummaSpitballBroadphasePair* broadphase_pairs;
    size_t                       broadphase_pair_count;
    size_t                       broadphase_pair_cap;

    SummaSpitballSapEntry* sap_entries;
    size_t                 sap_count;
    size_t                 sap_cap;
    float*                 sap_soa_f;
    uint32_t*              sap_soa_u;
    size_t                 sap_soa_cap;
    uint8_t                sap_axis;
    bool                   sap_dirty;
    bool                   sap_is_bsph;
    bool                   sap_split_large;
    uint32_t               sap_large_indices[32];
    size_t                 sap_large_count;
    size_t                 sap_non_plane_count;
    uint32_t               sap_axis_tick;
    bool                   bvh_dirty;
    bool                   has_custom_filters;
    size_t                 non_colliding_joint_total;

    SummaSpitballContactEvent* events;
    size_t                     event_count;
    size_t                     event_cap;

    /* Scratch buffers for BVH queries, island CSR BFS, and SIMD4 + scalar solver. */
    int32_t*                           bvh_stack;
    size_t                             bvh_stack_cap;
    uint8_t*                           island_visited;
    uint8_t*                           island_kin_wake;
    uint32_t*                          island_queue;
    uint32_t*                          island_bodies;
    uint32_t*                          island_head;
    uint32_t*                          island_cursor;
    size_t                             island_cap;
    uint32_t*                          island_adj;
    size_t                             island_adj_cap;
    SummaSpitballSolverVel*            solver_vels;
    SummaSpitballSolverVel*            solver_pseudo_vels;
    size_t                             solver_vel_cap;
    uint32_t*                          solver_color_masks;
    size_t                             solver_color_cap;
    uint32_t*                          solver_bucket_heads;
    size_t                             solver_bucket_cap;
    uint32_t*                          solver_man_next;
    size_t                             solver_man_cap;
    SummaSpitballSimd4SphereBlk*       simd_sphere_blks;
    size_t                             simd_sphere_blk_count;
    size_t                             simd_sphere_blk_cap;
    SummaSpitballSimd4Meta*            simd_sphere_meta;
    size_t                             simd_sphere_meta_cap;
    SummaSpitballSimd4SphereStaticBlk* simd_sphere_st_blks;
    size_t                             simd_sphere_st_blk_count;
    size_t                             simd_sphere_st_blk_cap;
    SummaSpitballSimd4Meta*            simd_sphere_st_meta;
    size_t                             simd_sphere_st_meta_cap;
    SummaSpitballSimd4Gen1Blk*         simd_gen1_blks;
    size_t                             simd_gen1_blk_count;
    size_t                             simd_gen1_blk_cap;
    SummaSpitballSimd4Meta*            simd_gen1_meta;
    size_t                             simd_gen1_meta_cap;
    SummaSpitballSimd4GenBlk*          simd_gen_blks;
    size_t                             simd_gen_blk_count;
    size_t                             simd_gen_blk_cap;
    SummaSpitballSimd4NormPt*          simd_gen_pts;
    size_t                             simd_gen_pt_count;
    size_t                             simd_gen_pt_cap;
    SummaSpitballSimd4Float4*          simd_gen_pos_bias;
    size_t                             simd_gen_pos_bias_cap;
    SummaSpitballSimd4Meta*            simd_gen_meta;
    size_t                             simd_gen_meta_cap;
    size_t                             simd_gen_pc_off[5];
    size_t                             simd_gen_pc_cnt[5];
    SummaSpitballSimd4GenStaticBlk*    simd_gen_st_blks;
    size_t                             simd_gen_st_blk_count;
    size_t                             simd_gen_st_blk_cap;
    SummaSpitballSimd4NormPtStatic*    simd_gen_st_pts;
    size_t                             simd_gen_st_pt_count;
    size_t                             simd_gen_st_pt_cap;
    SummaSpitballSimd4Float4*          simd_gen_st_pos_bias;
    size_t                             simd_gen_st_pos_bias_cap;
    SummaSpitballSimd4Meta*            simd_gen_st_meta;
    size_t                             simd_gen_st_meta_cap;
    SummaSpitballSolverManifold*       solver_manifolds;
    size_t                             solver_manifold_count;
    size_t                             solver_manifold_cap;
    SummaSpitballSolverContactPt*      solver_pts;
    size_t                             solver_pt_count;
    size_t                             solver_pt_cap;
    bool                               solver_has_pos_error;
    uint32_t*                          active_joints;
    size_t                             active_joint_count;
    size_t                             active_joint_cap;
};

/* ── Body, Hull Pool & Inertial Helpers ──────────────────────────────────── */

static uint32_t summa_spitball__hull_alloc(SummaSpitballWorld* const world, const SummaSpitballShape* const shape) {
    uint32_t idx = UINT32_MAX;
    if (world->free_hull_count > 0u) {
        idx = world->free_hulls[--world->free_hull_count];
    } else {
        const size_t              new_cap = (world->hull_cap == 0u) ? 16u : world->hull_cap * 2u;
        SummaSpitballShape* const next =
            (SummaSpitballShape*)summa_spitball__realloc(world->hull_pool, new_cap, sizeof(SummaSpitballShape));
        if (next == nullptr) {
            return UINT32_MAX;
        }
        world->hull_pool = next;
        idx              = (uint32_t)world->hull_cap;
        world->hull_cap  = new_cap;
        for (size_t i = new_cap; i > (size_t)idx + 1u; i--) {
            if (world->free_hull_count == world->free_hull_cap) {
                const size_t    fc = (world->free_hull_cap == 0u) ? 16u : world->free_hull_cap * 2u;
                uint32_t* const fn = (uint32_t*)summa_spitball__realloc(world->free_hulls, fc, sizeof(uint32_t));
                if (fn == nullptr) {
                    break;
                }
                world->free_hulls    = fn;
                world->free_hull_cap = fc;
            }
            world->free_hulls[world->free_hull_count++] = (uint32_t)(i - 1u);
        }
    }
    world->hull_pool[idx] = *shape;
    return idx;
}

static void summa_spitball__hull_free(SummaSpitballWorld* const world, const uint32_t hull_index) {
    if ((size_t)hull_index >= world->hull_cap) {
        return;
    }
    if (world->free_hull_count == world->free_hull_cap) {
        const size_t    fc = (world->free_hull_cap == 0u) ? 16u : world->free_hull_cap * 2u;
        uint32_t* const fn = (uint32_t*)summa_spitball__realloc(world->free_hulls, fc, sizeof(uint32_t));
        if (fn == nullptr) {
            return;
        }
        world->free_hulls    = fn;
        world->free_hull_cap = fc;
    }
    world->free_hulls[world->free_hull_count++] = hull_index;
}

static void summa_spitball__compute_body_bsphere(SummaSpitballSimBody* const     b,
                                                 const SummaSpitballWorld* const world) {
    switch (b->shape.type) {
    case SUMMA_SPITBALL_SHAPE_SPHERE:
        b->bounding_radius = b->shape.as.sphere.radius;
        b->inner_radius    = b->shape.as.sphere.radius;
        b->is_bsph_regular = 1u;
        break;
    case SUMMA_SPITBALL_SHAPE_BOX: {
        const float hx     = b->shape.as.box.half_extents.x;
        const float hy     = b->shape.as.box.half_extents.y;
        const float hz     = b->shape.as.box.half_extents.z;
        b->bounding_radius = sqrtf(hx * hx + hy * hy + hz * hz);
        const float min_e  = fminf(hx, fminf(hy, hz));
        const float max_e  = fmaxf(hx, fmaxf(hy, hz));
        b->inner_radius    = min_e;
        b->is_bsph_regular = (min_e > 1e-6f && max_e <= 2.5f * min_e) ? 1u : 0u;
        break;
    }
    case SUMMA_SPITBALL_SHAPE_CAPSULE: {
        const float r      = b->shape.as.capsule.radius;
        const float hh     = b->shape.as.capsule.half_height;
        b->bounding_radius = r + hh;
        b->inner_radius    = r;
        b->is_bsph_regular = (r > 1e-6f && hh <= 2.0f * r) ? 1u : 0u;
        break;
    }
    case SUMMA_SPITBALL_SHAPE_CONVEX_HULL: {
        const SummaSpitballShape* const hull =
            (b->shape.as.hull.hull_index < world->hull_cap) ? &world->hull_pool[b->shape.as.hull.hull_index] : nullptr;
        if (hull != nullptr) {
            b->bounding_radius            = hull->as.hull.bounding_radius;
            const SummaSpitballVec3 e     = hull->as.hull.local_extents;
            const float             min_e = fminf(e.x, fminf(e.y, e.z));
            const float             max_e = fmaxf(e.x, fmaxf(e.y, e.z));
            float                   in_r  = min_e;
            if (hull->as.hull.face_count > 0u) {
                float min_face_d = FLT_MAX;
                for (uint32_t f = 0u; f < hull->as.hull.face_count; f++) {
                    const SummaSpitballHullFace* const hf = &hull->as.hull.faces[f];
                    const float                        fd = summa_spitball__v3_dot(
                        summa_spitball__v3_sub(hull->as.hull.vertices[hf->v0], hull->as.hull.centroid), hf->normal);
                    if (fd > 0.0f && fd < min_face_d) {
                        min_face_d = fd;
                    }
                }
                if (min_face_d < FLT_MAX) {
                    in_r = min_face_d;
                }
            }
            b->inner_radius    = fmaxf(in_r, 0.05f * b->bounding_radius);
            b->is_bsph_regular = (b->bounding_radius > 0.0f && min_e > 1e-6f && max_e <= 2.5f * min_e) ? 1u : 0u;
        } else {
            b->bounding_radius = 0.0f;
            b->inner_radius    = 0.0f;
            b->is_bsph_regular = 0u;
        }
        break;
    }
    case SUMMA_SPITBALL_SHAPE_PLANE:
    default:
        b->bounding_radius = 0.0f;
        b->inner_radius    = 0.0f;
        b->is_bsph_regular = 0u;
        break;
    }
}

inline static SummaSpitballShapeView summa_spitball__body_shape_view(const SummaSpitballWorld* const     world,
                                                                     const SummaSpitballBodyShape* const bs) {
    SummaSpitballShapeView v = {};
    v.type                   = bs->type;
    switch (bs->type) {
    case SUMMA_SPITBALL_SHAPE_SPHERE:
        v.as.sphere.radius = bs->as.sphere.radius;
        break;
    case SUMMA_SPITBALL_SHAPE_BOX:
        v.as.box.half_extents = bs->as.box.half_extents;
        break;
    case SUMMA_SPITBALL_SHAPE_CAPSULE:
        v.as.capsule.radius      = bs->as.capsule.radius;
        v.as.capsule.half_height = bs->as.capsule.half_height;
        break;
    case SUMMA_SPITBALL_SHAPE_PLANE:
        v.as.plane.normal   = bs->as.plane.normal;
        v.as.plane.distance = bs->as.plane.distance;
        break;
    case SUMMA_SPITBALL_SHAPE_CONVEX_HULL:
        v.as.hull = (bs->as.hull.hull_index < world->hull_cap) ? &world->hull_pool[bs->as.hull.hull_index] : nullptr;
        break;
    default:
        break;
    }
    return v;
}

inline static bool summa_spitball__body_is_active(const SummaSpitballSimBody* const b) {
    if (b->type == SUMMA_SPITBALL_BODY_DYNAMIC) {
        return !b->is_sleeping;
    }
    if (b->type == SUMMA_SPITBALL_BODY_KINEMATIC) {
        return (summa_spitball__v3_len_sq(b->linear_velocity) > 1e-12f ||
                summa_spitball__v3_len_sq(b->angular_velocity) > 1e-12f);
    }
    return false;
}

inline static SummaSpitballSimBody* summa_spitball__get_sim_body_mut(SummaSpitballWorld* const world,
                                                                     const SummaSpitballBodyId id) {
    if (world == nullptr || id.generation == 0u || id.index >= world->body_cap) {
        return nullptr;
    }
    SummaSpitballSimBody* const b = &world->sim_bodies[id.index];
    if (!b->alive || b->generation != id.generation) {
        return nullptr;
    }
    return b;
}

inline static const SummaSpitballSimBody* summa_spitball__get_sim_body(const SummaSpitballWorld* const world,
                                                                       const SummaSpitballBodyId       id) {
    if (world == nullptr || id.generation == 0u || id.index >= world->body_cap) {
        return nullptr;
    }
    const SummaSpitballSimBody* const b = &world->sim_bodies[id.index];
    if (!b->alive || b->generation != id.generation) {
        return nullptr;
    }
    return b;
}

inline static const SummaSpitballBody* summa_spitball__get_body(const SummaSpitballWorld* const world,
                                                                const SummaSpitballBodyId       id) {
    if (world == nullptr || id.generation == 0u || id.index >= world->body_cap) {
        return nullptr;
    }
    const SummaSpitballSimBody* const sim = &world->sim_bodies[id.index];
    if (!sim->alive || sim->generation != id.generation) {
        return nullptr;
    }
    SummaSpitballBody* const b = &((SummaSpitballWorld*)(uintptr_t)world)->bodies[id.index];
    b->transform               = sim->transform;
    b->type                    = sim->type;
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

static void summa_spitball__recompute_body_inertia_and_locks(SummaSpitballSimBody* const b) {
    if (b->type != SUMMA_SPITBALL_BODY_DYNAMIC || b->inv_mass <= 0.0f) {
        b->inv_mass_vec      = summa_spitball_vec3_zero();
        b->world_inv_inertia = summa_spitball_mat3_zero();
        return;
    }

    b->inv_mass_vec = summa_spitball__v3((b->linear_lock_mask & SUMMA_SPITBALL_LOCK_X) ? 0.0f : b->inv_mass,
                                         (b->linear_lock_mask & SUMMA_SPITBALL_LOCK_Y) ? 0.0f : b->inv_mass,
                                         (b->linear_lock_mask & SUMMA_SPITBALL_LOCK_Z) ? 0.0f : b->inv_mass);

    SummaSpitballMat3 wi = {};
    if (b->is_isotropic_inertia) {
        const float d = b->local_inv_inertia.cols[0].x;
        wi            = (SummaSpitballMat3){
            .cols = {{d, 0.0f, 0.0f}, {0.0f, d, 0.0f}, {0.0f, 0.0f, d}},
        };
    } else if (b->is_diag_inertia) {
        const SummaSpitballMat3 r  = b->rot;
        const float             dx = b->local_inv_inertia.cols[0].x;
        const float             dy = b->local_inv_inertia.cols[1].y;
        const float             dz = b->local_inv_inertia.cols[2].z;
        const SummaSpitballVec3 c0 = r.cols[0];
        const SummaSpitballVec3 c1 = r.cols[1];
        const SummaSpitballVec3 c2 = r.cols[2];
        const float             xx = dx * c0.x * c0.x + dy * c1.x * c1.x + dz * c2.x * c2.x;
        const float             yy = dx * c0.y * c0.y + dy * c1.y * c1.y + dz * c2.y * c2.y;
        const float             zz = dx * c0.z * c0.z + dy * c1.z * c1.z + dz * c2.z * c2.z;
        const float             xy = dx * c0.x * c0.y + dy * c1.x * c1.y + dz * c2.x * c2.y;
        const float             xz = dx * c0.x * c0.z + dy * c1.x * c1.z + dz * c2.x * c2.z;
        const float             yz = dx * c0.y * c0.z + dy * c1.y * c1.z + dz * c2.y * c2.z;
        wi                         = (SummaSpitballMat3){
            .cols = {{xx, xy, xz}, {xy, yy, yz}, {xz, yz, zz}},
        };
    } else {
        const SummaSpitballMat3 r  = b->rot;
        const SummaSpitballMat3 rt = summa_spitball_mat3_transpose(r);
        wi                         = summa_spitball_mat3_mul(summa_spitball_mat3_mul(r, b->local_inv_inertia), rt);
    }

    /* Zero rows and columns corresponding to locked angular world axes. */
    if (b->angular_lock_mask != 0u) {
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
    }
    b->world_inv_inertia = wi;
}

static void summa_spitball__enforce_velocity_locks(SummaSpitballSimBody* const b) {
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

inline static bool summa_spitball__bvh_is_leaf(const SummaSpitballBvhNode* const n) {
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

static void summa_spitball__ensure_bvh_synced(const SummaSpitballWorld* const cworld) {
    if (cworld == nullptr || !cworld->bvh_dirty) {
        return;
    }
    SummaSpitballWorld* const world = (SummaSpitballWorld*)(uintptr_t)cworld;
    const SummaSpitballVec3   zero  = {};
    for (size_t i = 0u; i < world->body_cap; i++) {
        SummaSpitballSimBody* const b = &world->sim_bodies[i];
        if (!b->alive || !b->bvh_dirty) {
            continue;
        }
        if (b->shape.type != SUMMA_SPITBALL_SHAPE_PLANE && b->bvh_proxy != SUMMA_SPITBALL_BVH_NULL_NODE) {
            summa_spitball__bvh_move_proxy(&world->bvh, b->bvh_proxy, b->world_aabb, zero);
        }
        b->bvh_dirty = 0u;
    }
    world->bvh_dirty = false;
}

inline static void summa_spitball__sync_body_proxy(SummaSpitballWorld* const world, SummaSpitballSimBody* const b) {
    const SummaSpitballVec3 p = b->transform.position;
    if (b->shape.type == SUMMA_SPITBALL_SHAPE_SPHERE) {
        const float r = b->shape.as.sphere.radius;
        b->world_aabb = (SummaSpitballAabb){
            .min = {p.x - r, p.y - r, p.z - r},
            .max = {p.x + r, p.y + r, p.z + r},
        };
    } else if (b->shape.type == SUMMA_SPITBALL_SHAPE_BOX) {
        const SummaSpitballVec3 he = b->shape.as.box.half_extents;
        const SummaSpitballMat3 rt = b->rot;
        const float ex = fabsf(rt.cols[0].x) * he.x + fabsf(rt.cols[1].x) * he.y + fabsf(rt.cols[2].x) * he.z;
        const float ey = fabsf(rt.cols[0].y) * he.x + fabsf(rt.cols[1].y) * he.y + fabsf(rt.cols[2].y) * he.z;
        const float ez = fabsf(rt.cols[0].z) * he.x + fabsf(rt.cols[1].z) * he.y + fabsf(rt.cols[2].z) * he.z;
        b->world_aabb  = (SummaSpitballAabb){
            .min = {p.x - ex, p.y - ey, p.z - ez},
            .max = {p.x + ex, p.y + ey, p.z + ez},
        };
    } else {
        const SummaSpitballShapeView view = summa_spitball__body_shape_view(world, &b->shape);
        b->world_aabb                     = summa_spitball__shape_view_compute_aabb_rot(&view, p, b->rot);
    }
    if (b->shape.type != SUMMA_SPITBALL_SHAPE_PLANE && b->bvh_proxy != SUMMA_SPITBALL_BVH_NULL_NODE) {
        b->bvh_dirty     = 1u;
        world->bvh_dirty = true;
    }
}

/* ── Pair Map & Event Buffer Helpers ─────────────────────────────────────── */

static uint64_t summa_spitball__pair_key(const uint32_t a, const uint32_t b) {
    const uint32_t lo = (a < b) ? a : b;
    const uint32_t hi = (a < b) ? b : a;
    return ((uint64_t)lo << 32u) | (uint64_t)hi;
}

inline static uint64_t summa_spitball__hash_u64(const uint64_t x) {
    const uint64_t lo = x & 0xFFFFFFFFu;
    const uint64_t hi = x >> 32u;
    const uint64_t h  = (lo * 0x9E3779B185EBCA87ULL) ^ (hi * 0xC2B2AE3D27D4EB4FULL);
    return h ^ (h >> 33u);
}

static bool summa_spitball__pair_map_rehash(SummaSpitballWorld* const world, const size_t new_cap) {
    SummaSpitballPairMapSlot* slots =
        (SummaSpitballPairMapSlot*)summa_spitball__calloc(new_cap, sizeof(SummaSpitballPairMapSlot));
    if (slots == nullptr) {
        return false;
    }
    const size_t mask   = new_cap - 1u;
    size_t       placed = 0u;
    for (size_t i = 0u; i < world->pair_map_cap; i++) {
        if (world->pair_map[i].state == 1u) {
            size_t idx = (size_t)(summa_spitball__hash_u64(world->pair_map[i].key) & mask);
            while (slots[idx].state == 1u) {
                idx = (idx + 1u) & mask;
            }
            slots[idx] = world->pair_map[i];
            placed++;
        }
    }
    free(world->pair_map);
    world->pair_map      = slots;
    world->pair_map_cap  = new_cap;
    world->pair_map_used = placed;
    return true;
}

inline static int32_t summa_spitball__pair_map_find(const SummaSpitballWorld* const world, const uint64_t key) {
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
        size_t next_cap = 128u;
        if (world->pair_map_cap > 0u) {
            next_cap = ((world->manifold_count + 1u) * 4u >= world->pair_map_cap) ? (world->pair_map_cap * 2u)
                                                                                  : world->pair_map_cap;
        }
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
    summa_spitball__ensure_bvh_synced(world);
    if (world->bvh.root == SUMMA_SPITBALL_BVH_NULL_NODE || world->bvh_stack == nullptr) {
        return;
    }
    const SummaSpitballBvhNode* const nodes = world->bvh.nodes;
    size_t                            sp    = 0u;
    world->bvh_stack[sp++]                  = world->bvh.root;
    while (sp > 0u) {
        const int32_t                     node_id = world->bvh_stack[--sp];
        const SummaSpitballBvhNode* const n       = &nodes[node_id];
        if (!summa_spitball__aabb_overlap(n->aabb, aabb)) {
            continue;
        }
        if (summa_spitball__bvh_is_leaf(n)) {
            if (n->body_index != ignore_idx && n->body_index < world->body_cap) {
                SummaSpitballSimBody* const other = &world->sim_bodies[n->body_index];
                if (other->alive && other->type == SUMMA_SPITBALL_BODY_DYNAMIC && other->is_sleeping) {
                    other->is_sleeping = 0u;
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
            world->bvh_stack[sp++] = n->left;
            world->bvh_stack[sp++] = n->right;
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

inline static SummaSpitballVec3 summa_spitball__support_mat(const SummaSpitballShapeView* const view,
                                                            const SummaSpitballTransform        xf,
                                                            const SummaSpitballMat3             rot,
                                                            const SummaSpitballVec3             world_dir) {
    switch (view->type) {
    case SUMMA_SPITBALL_SHAPE_SPHERE: {
        const SummaSpitballVec3 dir = summa_spitball__v3_normalize(world_dir);
        const SummaSpitballVec3 d =
            (summa_spitball__v3_len_sq(dir) > 1e-12f) ? dir : summa_spitball__v3(0.0f, 1.0f, 0.0f);
        return summa_spitball__v3_add(xf.position, summa_spitball__v3_scale(d, view->as.sphere.radius));
    }
    case SUMMA_SPITBALL_SHAPE_BOX: {
        const SummaSpitballVec3 local_d = summa_spitball__mat3_tmul_v3(rot, world_dir);
        const SummaSpitballVec3 he      = view->as.box.half_extents;
        const SummaSpitballVec3 local_s = summa_spitball__v3((local_d.x >= 0.0f) ? he.x : -he.x,
                                                             (local_d.y >= 0.0f) ? he.y : -he.y,
                                                             (local_d.z >= 0.0f) ? he.z : -he.z);
        return summa_spitball__v3_add(xf.position, summa_spitball__mat3_mul_v3(rot, local_s));
    }
    case SUMMA_SPITBALL_SHAPE_CAPSULE: {
        SummaSpitballVec3 dir = summa_spitball__v3_normalize(world_dir);
        if (summa_spitball__v3_len_sq(dir) <= 1e-12f) {
            dir = summa_spitball__v3(0.0f, 1.0f, 0.0f);
        }
        const float             dot_y = summa_spitball__v3_dot(rot.cols[1], dir);
        const float             end_y = (dot_y >= 0.0f) ? view->as.capsule.half_height : -view->as.capsule.half_height;
        const SummaSpitballVec3 cap_c =
            summa_spitball__v3_add(xf.position, summa_spitball__v3_scale(rot.cols[1], end_y));
        return summa_spitball__v3_add(cap_c, summa_spitball__v3_scale(dir, view->as.capsule.radius));
    }
    case SUMMA_SPITBALL_SHAPE_CONVEX_HULL: {
        const SummaSpitballShape* const hull = view->as.hull;
        if (hull == nullptr || hull->as.hull.vertex_count == 0u) {
            return xf.position;
        }
        const SummaSpitballVec3  local_d = summa_spitball__mat3_tmul_v3(rot, world_dir);
        const SummaSpitballVec3* verts   = hull->as.hull.vertices;
        const uint32_t           vcnt    = hull->as.hull.vertex_count;
        uint32_t                 best_i  = 0u;
        float                    best_d  = summa_spitball__v3_dot(verts[0], local_d);
        for (uint32_t i = 1u; i < vcnt; i++) {
            const float d = summa_spitball__v3_dot(verts[i], local_d);
            if (d > best_d) {
                best_d = d;
                best_i = i;
            }
        }
        return summa_spitball__v3_add(xf.position, summa_spitball__mat3_mul_v3(rot, verts[best_i]));
    }
    case SUMMA_SPITBALL_SHAPE_PLANE:
    default:
        return xf.position;
    }
}

inline static SummaSpitballMinkPt summa_spitball__support_mink(const SummaSpitballShapeView* const shape_a,
                                                               const SummaSpitballTransform        xf_a,
                                                               const SummaSpitballMat3             rot_a,
                                                               const SummaSpitballShapeView* const shape_b,
                                                               const SummaSpitballTransform        xf_b,
                                                               const SummaSpitballMat3             rot_b,
                                                               const SummaSpitballVec3             dir) {
    const SummaSpitballVec3 a = summa_spitball__support_mat(shape_a, xf_a, rot_a, dir);
    const SummaSpitballVec3 b = summa_spitball__support_mat(shape_b, xf_b, rot_b, summa_spitball__v3_neg(dir));
    return (SummaSpitballMinkPt){
        .v = summa_spitball__v3_sub(a, b),
        .a = a,
        .b = b,
    };
}

inline static bool summa_spitball__same_dir(const SummaSpitballVec3 a, const SummaSpitballVec3 b) {
    return summa_spitball__v3_dot(a, b) > 0.0f;
}

static bool summa_spitball__gjk_line(SummaSpitballSimplex* const s, SummaSpitballVec3* const dir) {
    const SummaSpitballMinkPt a  = s->pts[1];
    const SummaSpitballMinkPt b  = s->pts[0];
    const SummaSpitballVec3   ab = summa_spitball__v3_sub(b.v, a.v);
    const SummaSpitballVec3   ao = summa_spitball__v3_neg(a.v);
    if (summa_spitball__same_dir(ab, ao)) {
        *dir = summa_spitball__v3_cross(summa_spitball__v3_cross(ab, ao), ab);
        if (summa_spitball__v3_len_sq(*dir) <= 1e-18f) {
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
    const SummaSpitballVec3   ab  = summa_spitball__v3_sub(b.v, a.v);
    const SummaSpitballVec3   ac  = summa_spitball__v3_sub(c.v, a.v);
    const SummaSpitballVec3   ao  = summa_spitball__v3_neg(a.v);
    const SummaSpitballVec3   abc = summa_spitball__v3_cross(ab, ac);

    if (summa_spitball__v3_len_sq(abc) <= 1e-18f) {
        s->pts[0] = b;
        s->pts[1] = a;
        s->count  = 2u;
        return summa_spitball__gjk_line(s, dir);
    }

    if (summa_spitball__same_dir(summa_spitball__v3_cross(abc, ac), ao)) {
        if (summa_spitball__same_dir(ac, ao)) {
            s->pts[0] = c;
            s->pts[1] = a;
            s->count  = 2u;
            *dir      = summa_spitball__v3_cross(summa_spitball__v3_cross(ac, ao), ac);
        } else {
            s->pts[0] = b;
            s->pts[1] = a;
            s->count  = 2u;
            return summa_spitball__gjk_line(s, dir);
        }
    } else {
        if (summa_spitball__same_dir(summa_spitball__v3_cross(ab, abc), ao)) {
            s->pts[0] = b;
            s->pts[1] = a;
            s->count  = 2u;
            return summa_spitball__gjk_line(s, dir);
        }
        const float d = summa_spitball__v3_dot(abc, ao);
        if (d * d <= 1e-12f * summa_spitball__v3_len_sq(abc)) {
            return true; /* Origin on triangle ABC */
        }
        if (d > 0.0f) {
            *dir = abc;
        } else {
            s->pts[0] = b;
            s->pts[1] = c;
            s->pts[2] = a;
            *dir      = summa_spitball__v3_neg(abc);
        }
    }
    return false;
}

static bool summa_spitball__gjk_tetrahedron(SummaSpitballSimplex* const s, SummaSpitballVec3* const dir) {
    const SummaSpitballMinkPt a  = s->pts[3];
    const SummaSpitballMinkPt b  = s->pts[2];
    const SummaSpitballMinkPt c  = s->pts[1];
    const SummaSpitballMinkPt d  = s->pts[0];
    const SummaSpitballVec3   ab = summa_spitball__v3_sub(b.v, a.v);
    const SummaSpitballVec3   ac = summa_spitball__v3_sub(c.v, a.v);
    const SummaSpitballVec3   ad = summa_spitball__v3_sub(d.v, a.v);
    const SummaSpitballVec3   ao = summa_spitball__v3_neg(a.v);

    SummaSpitballVec3 abc = summa_spitball__v3_cross(ab, ac);
    SummaSpitballVec3 acd = summa_spitball__v3_cross(ac, ad);
    SummaSpitballVec3 adb = summa_spitball__v3_cross(ad, ab);

    /* Ensure each face normal points outward away from the opposite vertex. */
    if (summa_spitball__v3_dot(abc, ad) > 0.0f) {
        abc = summa_spitball__v3_neg(abc);
    }
    if (summa_spitball__v3_dot(acd, ab) > 0.0f) {
        acd = summa_spitball__v3_neg(acd);
    }
    if (summa_spitball__v3_dot(adb, ac) > 0.0f) {
        adb = summa_spitball__v3_neg(adb);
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

static bool summa_spitball__gjk_intersect(const SummaSpitballShapeView* const shape_a,
                                          const SummaSpitballTransform        xf_a,
                                          const SummaSpitballMat3             rot_a,
                                          const SummaSpitballShapeView* const shape_b,
                                          const SummaSpitballTransform        xf_b,
                                          const SummaSpitballMat3             rot_b,
                                          SummaSpitballSimplex* const         out_simplex) {
    SummaSpitballVec3 dir = summa_spitball__v3_sub(xf_b.position, xf_a.position);
    if (summa_spitball__v3_len_sq(dir) <= 1e-12f) {
        dir = summa_spitball__v3(1.0f, 0.0f, 0.0f);
    }

    SummaSpitballSimplex s = {};
    s.pts[0]               = summa_spitball__support_mink(shape_a, xf_a, rot_a, shape_b, xf_b, rot_b, dir);
    s.count                = 1u;
    if (summa_spitball__v3_len_sq(s.pts[0].v) <= 1e-12f) {
        *out_simplex = s;
        return true;
    }
    dir = summa_spitball__v3_neg(s.pts[0].v);

    for (uint32_t iter = 0u; iter < SUMMA_SPITBALL_GJK_MAX_ITER; iter++) {
        const float dir_len2 = summa_spitball__v3_len_sq(dir);
        if (dir_len2 <= 1e-18f) {
            *out_simplex = s;
            return true;
        }
        const SummaSpitballMinkPt p  = summa_spitball__support_mink(shape_a, xf_a, rot_a, shape_b, xf_b, rot_b, dir);
        const float               dp = summa_spitball__v3_dot(p.v, dir);
        if (dp < 0.0f && dp * dp > 1e-12f * dir_len2) {
            return false;
        }

        /* Duplicate check: if no progress toward origin, shapes are separated unless origin is on simplex. */
        bool dup = false;
        for (uint32_t i = 0u; i < s.count; i++) {
            if (summa_spitball__v3_len_sq(summa_spitball__v3_sub(p.v, s.pts[i].v)) <= 1e-12f) {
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

static bool summa_spitball__expand_simplex_to_tetra(const SummaSpitballShapeView* const shape_a,
                                                    const SummaSpitballTransform        xf_a,
                                                    const SummaSpitballMat3             rot_a,
                                                    const SummaSpitballShapeView* const shape_b,
                                                    const SummaSpitballTransform        xf_b,
                                                    const SummaSpitballMat3             rot_b,
                                                    SummaSpitballSimplex* const         s) {
    if (s->count == 1u) {
        const SummaSpitballVec3 dirs[6] = {
            {1.0f, 0.0f, 0.0f},
            {-1.0f, 0.0f, 0.0f},
            {0.0f, 1.0f, 0.0f},
            {0.0f, -1.0f, 0.0f},
            {0.0f, 0.0f, 1.0f},
            {0.0f, 0.0f, -1.0f},
        };
        for (uint32_t i = 0u; i < 6u; i++) {
            const SummaSpitballMinkPt p =
                summa_spitball__support_mink(shape_a, xf_a, rot_a, shape_b, xf_b, rot_b, dirs[i]);
            if (summa_spitball__v3_len_sq(summa_spitball__v3_sub(p.v, s->pts[0].v)) > 1e-8f) {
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
        const SummaSpitballVec3 ab   = summa_spitball__v3_sub(s->pts[1].v, s->pts[0].v);
        const SummaSpitballVec3 n_ab = summa_spitball__v3_normalize(ab);
        SummaSpitballVec3       u    = {};
        SummaSpitballVec3       v    = {};
        summa_spitball_vec3_orthonormal_basis(n_ab, &u, &v);
        const SummaSpitballVec3 cands[4] = {u, summa_spitball__v3_neg(u), v, summa_spitball__v3_neg(v)};
        for (uint32_t i = 0u; i < 4u; i++) {
            const SummaSpitballMinkPt p =
                summa_spitball__support_mink(shape_a, xf_a, rot_a, shape_b, xf_b, rot_b, cands[i]);
            const SummaSpitballVec3 cr = summa_spitball__v3_cross(n_ab, summa_spitball__v3_sub(p.v, s->pts[0].v));
            if (summa_spitball__v3_len_sq(cr) > 1e-8f) {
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
        const SummaSpitballVec3 tri_n = summa_spitball__v3_normalize(summa_spitball__v3_cross(
            summa_spitball__v3_sub(s->pts[1].v, s->pts[0].v), summa_spitball__v3_sub(s->pts[2].v, s->pts[0].v)));
        if (summa_spitball__v3_len_sq(tri_n) <= 1e-12f) {
            return false;
        }
        SummaSpitballMinkPt p = summa_spitball__support_mink(shape_a, xf_a, rot_a, shape_b, xf_b, rot_b, tri_n);
        if (fabsf(summa_spitball__v3_dot(summa_spitball__v3_sub(p.v, s->pts[0].v), tri_n)) <= 1e-4f) {
            p = summa_spitball__support_mink(
                shape_a, xf_a, rot_a, shape_b, xf_b, rot_b, summa_spitball__v3_neg(tri_n));
        }
        if (fabsf(summa_spitball__v3_dot(summa_spitball__v3_sub(p.v, s->pts[0].v), tri_n)) <= 1e-5f) {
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
    const SummaSpitballVec3 v0  = summa_spitball__v3_sub(b, a);
    const SummaSpitballVec3 v1  = summa_spitball__v3_sub(c, a);
    const SummaSpitballVec3 v2  = summa_spitball__v3_sub(p, a);
    const double            d00 = (double)summa_spitball__v3_dot(v0, v0);
    const double            d01 = (double)summa_spitball__v3_dot(v0, v1);
    const double            d11 = (double)summa_spitball__v3_dot(v1, v1);
    const double            d20 = (double)summa_spitball__v3_dot(v2, v0);
    const double            d21 = (double)summa_spitball__v3_dot(v2, v1);
    const double            den = d00 * d11 - d01 * d01;
    if (fabs(den) <= 1e-18) {
        return summa_spitball__v3(1.0f / 3.0f, 1.0f / 3.0f, 1.0f / 3.0f);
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
    return summa_spitball__v3((float)u, (float)v, (float)w);
}

static bool summa_spitball__epa_penetration(const SummaSpitballShapeView* const shape_a,
                                            const SummaSpitballTransform        xf_a,
                                            const SummaSpitballMat3             rot_a,
                                            const SummaSpitballShapeView* const shape_b,
                                            const SummaSpitballTransform        xf_b,
                                            const SummaSpitballMat3             rot_b,
                                            SummaSpitballSimplex* const         simplex,
                                            SummaSpitballVec3* const            out_normal,
                                            float* const                        out_depth,
                                            SummaSpitballVec3* const            out_point_a,
                                            SummaSpitballVec3* const            out_point_b) {
    if (!summa_spitball__expand_simplex_to_tetra(shape_a, xf_a, rot_a, shape_b, xf_b, rot_b, simplex)) {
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

    SummaSpitballMinkPt verts[SUMMA_SPITBALL_EPA_MAX_VERTS];
    EpaFace             faces[SUMMA_SPITBALL_EPA_MAX_FACES];
    uint32_t            vert_count = 4u;
    uint32_t            face_count = 0u;

    for (uint32_t i = 0u; i < 4u; i++) {
        verts[i] = simplex->pts[i];
    }

    const SummaSpitballVec3 cen =
        summa_spitball__v3_scale(summa_spitball__v3_add(summa_spitball__v3_add(verts[0].v, verts[1].v),
                                                        summa_spitball__v3_add(verts[2].v, verts[3].v)),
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
        const SummaSpitballVec3 ab  = summa_spitball__v3_sub(verts[b].v, verts[a].v);
        const SummaSpitballVec3 ac  = summa_spitball__v3_sub(verts[c].v, verts[a].v);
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
            summa_spitball__v3((float)faces[best_face].nx, (float)faces[best_face].ny, (float)faces[best_face].nz);
        const SummaSpitballMinkPt p =
            summa_spitball__support_mink(shape_a, xf_a, rot_a, shape_b, xf_b, rot_b, search_n);
        const double pdist = faces[best_face].nx * p.v.x + faces[best_face].ny * p.v.y + faces[best_face].nz * p.v.z;

        if (pdist - best_dist < 1e-5 || vert_count >= SUMMA_SPITBALL_EPA_MAX_VERTS) {
            break;
        }

        const uint16_t new_v = (uint16_t)vert_count;
        verts[vert_count++]  = p;

        EpaEdge  horizon[SUMMA_SPITBALL_EPA_MAX_FACES];
        uint32_t horiz_count = 0u;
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
            const SummaSpitballVec3 ab = summa_spitball__v3_sub(verts[b].v, verts[a].v);
            const SummaSpitballVec3 ac = summa_spitball__v3_sub(verts[c].v, verts[a].v);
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
    const SummaSpitballVec3 nrm  = summa_spitball__v3((float)bf.nx, (float)bf.ny, (float)bf.nz);
    const SummaSpitballVec3 proj = summa_spitball__v3_scale(nrm, (float)bf.dist);
    const SummaSpitballVec3 bary =
        summa_spitball__barycentric_triangle(proj, verts[bf.i0].v, verts[bf.i1].v, verts[bf.i2].v);

    const SummaSpitballVec3 pa =
        summa_spitball__v3_add(summa_spitball__v3_scale(verts[bf.i0].a, bary.x),
                               summa_spitball__v3_add(summa_spitball__v3_scale(verts[bf.i1].a, bary.y),
                                                      summa_spitball__v3_scale(verts[bf.i2].a, bary.z)));
    const SummaSpitballVec3 pb =
        summa_spitball__v3_add(summa_spitball__v3_scale(verts[bf.i0].b, bary.x),
                               summa_spitball__v3_add(summa_spitball__v3_scale(verts[bf.i1].b, bary.y),
                                                      summa_spitball__v3_scale(verts[bf.i2].b, bary.z)));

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

static void summa_spitball__extract_box_face(const SummaSpitballShapeView* const shape,
                                             const SummaSpitballTransform        xf,
                                             const SummaSpitballMat3             rot,
                                             const SummaSpitballVec3             world_dir,
                                             SummaSpitballContactPoly* const     out_poly) {
    const SummaSpitballVec3 he      = shape->as.box.half_extents;
    const SummaSpitballVec3 local_d = summa_spitball__mat3_tmul_v3(rot, world_dir);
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
    SummaSpitballVec3 local_n      = {};
    SummaSpitballVec3 local_pts[4] = {};

    if (axis == 0u) {
        local_n = summa_spitball__v3(sign, 0.0f, 0.0f);
        if (sign > 0.0f) {
            local_pts[0] = summa_spitball__v3(he.x, -he.y, -he.z);
            local_pts[1] = summa_spitball__v3(he.x, he.y, -he.z);
            local_pts[2] = summa_spitball__v3(he.x, he.y, he.z);
            local_pts[3] = summa_spitball__v3(he.x, -he.y, he.z);
        } else {
            local_pts[0] = summa_spitball__v3(-he.x, -he.y, he.z);
            local_pts[1] = summa_spitball__v3(-he.x, he.y, he.z);
            local_pts[2] = summa_spitball__v3(-he.x, he.y, -he.z);
            local_pts[3] = summa_spitball__v3(-he.x, -he.y, -he.z);
        }
    } else if (axis == 1u) {
        local_n = summa_spitball__v3(0.0f, sign, 0.0f);
        if (sign > 0.0f) {
            local_pts[0] = summa_spitball__v3(-he.x, he.y, -he.z);
            local_pts[1] = summa_spitball__v3(-he.x, he.y, he.z);
            local_pts[2] = summa_spitball__v3(he.x, he.y, he.z);
            local_pts[3] = summa_spitball__v3(he.x, he.y, -he.z);
        } else {
            local_pts[0] = summa_spitball__v3(-he.x, -he.y, he.z);
            local_pts[1] = summa_spitball__v3(-he.x, -he.y, -he.z);
            local_pts[2] = summa_spitball__v3(he.x, -he.y, -he.z);
            local_pts[3] = summa_spitball__v3(he.x, -he.y, he.z);
        }
    } else {
        local_n = summa_spitball__v3(0.0f, 0.0f, sign);
        if (sign > 0.0f) {
            local_pts[0] = summa_spitball__v3(-he.x, -he.y, he.z);
            local_pts[1] = summa_spitball__v3(he.x, -he.y, he.z);
            local_pts[2] = summa_spitball__v3(he.x, he.y, he.z);
            local_pts[3] = summa_spitball__v3(-he.x, he.y, he.z);
        } else {
            local_pts[0] = summa_spitball__v3(he.x, -he.y, -he.z);
            local_pts[1] = summa_spitball__v3(-he.x, -he.y, -he.z);
            local_pts[2] = summa_spitball__v3(-he.x, he.y, -he.z);
            local_pts[3] = summa_spitball__v3(he.x, he.y, -he.z);
        }
    }

    out_poly->count  = 4u;
    out_poly->normal = summa_spitball__mat3_mul_v3(rot, local_n);
    for (uint32_t i = 0u; i < 4u; i++) {
        out_poly->verts[i]    = summa_spitball__v3_add(xf.position, summa_spitball__mat3_mul_v3(rot, local_pts[i]));
        out_poly->feat_ids[i] = (face_id << 4u) | i;
    }
}

static bool summa_spitball__extract_hull_face(const SummaSpitballShapeView* const shape,
                                              const SummaSpitballTransform        xf,
                                              const SummaSpitballMat3             rot,
                                              const SummaSpitballVec3             world_dir,
                                              SummaSpitballContactPoly* const     out_poly) {
    const SummaSpitballShape* const hull = shape->as.hull;
    if (hull == nullptr || hull->as.hull.face_count == 0u || hull->as.hull.vertex_count == 0u) {
        return false;
    }
    const SummaSpitballVec3* const     verts   = hull->as.hull.vertices;
    const uint32_t                     vcnt    = hull->as.hull.vertex_count;
    const SummaSpitballHullFace* const faces   = hull->as.hull.faces;
    const uint32_t                     fcnt    = hull->as.hull.face_count;
    const SummaSpitballVec3            local_d = summa_spitball__mat3_tmul_v3(rot, world_dir);

    /* Find the support vertex first, then choose the face containing it most aligned with local_d. */
    uint32_t sup_v  = 0u;
    float    best_d = summa_spitball__v3_dot(verts[0], local_d);
    for (uint32_t i = 1u; i < vcnt; i++) {
        const float d = summa_spitball__v3_dot(verts[i], local_d);
        if (d > best_d) {
            best_d = d;
            sup_v  = i;
        }
    }

    uint32_t best_f     = UINT32_MAX;
    float    best_align = -2.0f;
    for (uint32_t f = 0u; f < fcnt; f++) {
        const SummaSpitballHullFace hf = faces[f];
        if (hf.v0 == sup_v || hf.v1 == sup_v || hf.v2 == sup_v) {
            const float align = summa_spitball__v3_dot(hf.normal, local_d);
            if (align > best_align) {
                best_align = align;
                best_f     = f;
            }
        }
    }
    if (best_f == UINT32_MAX) {
        return false;
    }

    const SummaSpitballVec3 fn      = faces[best_f].normal;
    const float             plane_d = summa_spitball__v3_dot(verts[faces[best_f].v0], fn);
    const float             eps     = 1e-3f * fmaxf(hull->as.hull.bounding_radius, 1.0f);

    uint32_t coplanar[SUMMA_SPITBALL_MAX_HULL_VERTICES];
    uint32_t co_count = 0u;
    for (uint32_t i = 0u; i < vcnt; i++) {
        const float d = summa_spitball__v3_dot(verts[i], fn) - plane_d;
        if (fabsf(d) <= eps) {
            coplanar[co_count++] = i;
        }
    }
    if (co_count < 3u) {
        return false;
    }

    if (co_count == 3u) {
        const SummaSpitballVec3 e01 = summa_spitball__v3_sub(verts[coplanar[1]], verts[coplanar[0]]);
        const SummaSpitballVec3 e02 = summa_spitball__v3_sub(verts[coplanar[2]], verts[coplanar[0]]);
        if (summa_spitball__v3_dot(summa_spitball__v3_cross(e01, e02), fn) < 0.0f) {
            const uint32_t tmp = coplanar[1];
            coplanar[1]        = coplanar[2];
            coplanar[2]        = tmp;
        }
    } else {
        SummaSpitballVec3 center = {};
        for (uint32_t i = 0u; i < co_count; i++) {
            center = summa_spitball__v3_add(center, verts[coplanar[i]]);
        }
        center = summa_spitball__v3_scale(center, 1.0f / (float)co_count);

        /* Sort coplanar polygon vertices CCW around fn. */
        SummaSpitballVec3 u = {};
        SummaSpitballVec3 v = {};
        summa_spitball_vec3_orthonormal_basis(fn, &u, &v);
        float angles[SUMMA_SPITBALL_MAX_HULL_VERTICES];
        for (uint32_t i = 0u; i < co_count; i++) {
            const SummaSpitballVec3 r = summa_spitball__v3_sub(verts[coplanar[i]], center);
            angles[i]                 = atan2f(summa_spitball__v3_dot(r, v), summa_spitball__v3_dot(r, u));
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
    }

    const uint32_t out_n = (co_count <= SUMMA_SPITBALL_MAX_POLY_VERTS) ? co_count : SUMMA_SPITBALL_MAX_POLY_VERTS;
    out_poly->count      = out_n;
    out_poly->normal     = summa_spitball__mat3_mul_v3(rot, fn);
    for (uint32_t i = 0u; i < out_n; i++) {
        const uint32_t vi     = coplanar[i];
        out_poly->verts[i]    = summa_spitball__v3_add(xf.position, summa_spitball__mat3_mul_v3(rot, verts[vi]));
        out_poly->feat_ids[i] = 0x1000u + vi;
    }
    return true;
}

static bool summa_spitball__extract_shape_face(const SummaSpitballShapeView* const shape,
                                               const SummaSpitballTransform        xf,
                                               const SummaSpitballMat3             rot,
                                               const SummaSpitballVec3             world_dir,
                                               SummaSpitballContactPoly* const     out_poly) {
    if (shape->type == SUMMA_SPITBALL_SHAPE_BOX) {
        summa_spitball__extract_box_face(shape, xf, rot, world_dir, out_poly);
        return true;
    }
    if (shape->type == SUMMA_SPITBALL_SHAPE_CONVEX_HULL) {
        return summa_spitball__extract_hull_face(shape, xf, rot, world_dir, out_poly);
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

    if (in_count == 2u) {
        const SummaSpitballVec3 a  = in_pts[0];
        const SummaSpitballVec3 b  = in_pts[1];
        const float             da = summa_spitball__v3_dot(summa_spitball__v3_sub(a, plane_origin), plane_normal);
        const float             db = summa_spitball__v3_dot(summa_spitball__v3_sub(b, plane_origin), plane_normal);
        if (da <= 1e-5f) {
            out_pts[out_count] = a;
            out_ids[out_count] = in_ids[0];
            out_count++;
        }
        if ((da <= 0.0f && db > 0.0f) || (da > 0.0f && db <= 0.0f)) {
            const float denom  = da - db;
            const float t      = (fabsf(denom) > 1e-12f) ? summa_spitball__clampf(da / denom, 0.0f, 1.0f) : 0.0f;
            out_pts[out_count] = summa_spitball__v3_lerp(a, b, t);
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

    SummaSpitballVec3 a   = in_pts[start_i];
    uint32_t          ida = in_ids[start_i];
    float             da  = summa_spitball__v3_dot(summa_spitball__v3_sub(a, plane_origin), plane_normal);
    for (uint32_t i = 0u; i < in_count; i++) {
        const SummaSpitballVec3 b   = in_pts[i];
        const uint32_t          idb = in_ids[i];
        const float             db  = summa_spitball__v3_dot(summa_spitball__v3_sub(b, plane_origin), plane_normal);

        if (db <= 1e-5f) {
            if (da > 1e-5f) {
                const float denom = da - db;
                const float t     = (fabsf(denom) > 1e-12f) ? summa_spitball__clampf(da / denom, 0.0f, 1.0f) : 0.0f;
                if (out_count < SUMMA_SPITBALL_MAX_POLY_VERTS) {
                    out_pts[out_count] = summa_spitball__v3_lerp(a, b, t);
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
                out_pts[out_count] = summa_spitball__v3_lerp(a, b, t);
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
        const float d2 = summa_spitball__v3_len_sq(summa_spitball__v3_sub(raw[i].point_a, raw[i0].point_a));
        if (d2 > max_d) {
            max_d = d2;
            i1    = i;
        }
    }

    /* 3. Maximize signed triangle area along contact normal. */
    uint32_t                i2       = i1;
    float                   max_area = -1.0f;
    const SummaSpitballVec3 e01      = summa_spitball__v3_sub(raw[i1].point_a, raw[i0].point_a);
    for (uint32_t i = 0u; i < raw_count; i++) {
        if (i == i0 || i == i1) {
            continue;
        }
        const SummaSpitballVec3 e0i = summa_spitball__v3_sub(raw[i].point_a, raw[i0].point_a);
        const float             a2  = fabsf(summa_spitball__v3_dot(summa_spitball__v3_cross(e01, e0i), normal));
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
        const float a0 = fabsf(
            summa_spitball__v3_dot(summa_spitball__v3_cross(summa_spitball__v3_sub(raw[i0].point_a, raw[i].point_a),
                                                            summa_spitball__v3_sub(raw[i1].point_a, raw[i].point_a)),
                                   normal));
        const float a1 = fabsf(
            summa_spitball__v3_dot(summa_spitball__v3_cross(summa_spitball__v3_sub(raw[i1].point_a, raw[i].point_a),
                                                            summa_spitball__v3_sub(raw[i2].point_a, raw[i].point_a)),
                                   normal));
        const float a2 = fabsf(
            summa_spitball__v3_dot(summa_spitball__v3_cross(summa_spitball__v3_sub(raw[i2].point_a, raw[i].point_a),
                                                            summa_spitball__v3_sub(raw[i0].point_a, raw[i].point_a)),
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

static bool summa_spitball__clip_face_manifold(const SummaSpitballShapeView* const shape_a,
                                               const SummaSpitballTransform        xf_a,
                                               const SummaSpitballMat3             rot_a,
                                               const SummaSpitballShapeView* const shape_b,
                                               const SummaSpitballTransform        xf_b,
                                               const SummaSpitballMat3             rot_b,
                                               const SummaSpitballVec3             epa_normal,
                                               SummaSpitballManifoldResult* const  out_res) {
    SummaSpitballContactPoly poly_a = {};
    SummaSpitballContactPoly poly_b = {};
    bool                     has_a  = summa_spitball__extract_shape_face(shape_a, xf_a, rot_a, epa_normal, &poly_a);
    bool has_b = summa_spitball__extract_shape_face(shape_b, xf_b, rot_b, summa_spitball__v3_neg(epa_normal), &poly_b);

    /* Allow capsule shaft segment to clip against a flat box/hull reference face. */
    if (!has_a && shape_a->type == SUMMA_SPITBALL_SHAPE_CAPSULE && has_b) {
        const SummaSpitballVec3 axis = rot_a.cols[1];
        if (fabsf(summa_spitball__v3_dot(axis, poly_b.normal)) < 0.1f) {
            const float             hh = shape_a->as.capsule.half_height;
            const SummaSpitballVec3 ax = summa_spitball__v3_scale(axis, hh);
            const SummaSpitballVec3 off =
                summa_spitball__v3_scale(summa_spitball__v3_neg(poly_b.normal), shape_a->as.capsule.radius);
            poly_a.verts[0]    = summa_spitball__v3_add(summa_spitball__v3_sub(xf_a.position, ax), off);
            poly_a.verts[1]    = summa_spitball__v3_add(summa_spitball__v3_add(xf_a.position, ax), off);
            poly_a.feat_ids[0] = 0x2000u;
            poly_a.feat_ids[1] = 0x2001u;
            poly_a.count       = 2u;
            poly_a.normal      = summa_spitball__v3_neg(poly_b.normal);
            has_a              = true;
        }
    } else if (!has_b && shape_b->type == SUMMA_SPITBALL_SHAPE_CAPSULE && has_a) {
        const SummaSpitballVec3 axis = rot_b.cols[1];
        if (fabsf(summa_spitball__v3_dot(axis, poly_a.normal)) < 0.1f) {
            const float             hh = shape_b->as.capsule.half_height;
            const SummaSpitballVec3 ax = summa_spitball__v3_scale(axis, hh);
            const SummaSpitballVec3 off =
                summa_spitball__v3_scale(summa_spitball__v3_neg(poly_a.normal), shape_b->as.capsule.radius);
            poly_b.verts[0]    = summa_spitball__v3_add(summa_spitball__v3_sub(xf_b.position, ax), off);
            poly_b.verts[1]    = summa_spitball__v3_add(summa_spitball__v3_add(xf_b.position, ax), off);
            poly_b.feat_ids[0] = 0x2000u;
            poly_b.feat_ids[1] = 0x2001u;
            poly_b.count       = 2u;
            poly_b.normal      = summa_spitball__v3_neg(poly_a.normal);
            has_b              = true;
        }
    }

    if (!has_a || !has_b) {
        return false;
    }

    const float align_a = (poly_a.count >= 3u) ? summa_spitball__v3_dot(poly_a.normal, epa_normal) : -2.0f;
    const float align_b =
        (poly_b.count >= 3u) ? summa_spitball__v3_dot(poly_b.normal, summa_spitball__v3_neg(epa_normal)) : -2.0f;
    const float best_align = (align_a > align_b) ? align_a : align_b;
    if (best_align < 0.85f) {
        /* Edge-edge or sharp corner contact: let EPA witness stand cleanly. */
        return false;
    }

    const bool                      ref_is_a = (0.98f * align_a + 0.001f >= align_b);
    const SummaSpitballContactPoly* ref      = ref_is_a ? &poly_a : &poly_b;
    const SummaSpitballContactPoly* inc      = ref_is_a ? &poly_b : &poly_a;

    /* Normal oriented strictly A -> B. */
    const SummaSpitballVec3 contact_normal = ref_is_a ? ref->normal : summa_spitball__v3_neg(ref->normal);

    SummaSpitballVec3 buf0[SUMMA_SPITBALL_MAX_POLY_VERTS];
    SummaSpitballVec3 buf1[SUMMA_SPITBALL_MAX_POLY_VERTS];
    uint32_t          id0[SUMMA_SPITBALL_MAX_POLY_VERTS];
    uint32_t          id1[SUMMA_SPITBALL_MAX_POLY_VERTS];

    const uint32_t init_count =
        (inc->count <= SUMMA_SPITBALL_MAX_POLY_VERTS) ? inc->count : SUMMA_SPITBALL_MAX_POLY_VERTS;
    if (init_count > 0u) {
        memcpy(buf0, inc->verts, init_count * sizeof(SummaSpitballVec3));
        memcpy(id0, inc->feat_ids, init_count * sizeof(uint32_t));
    }
    uint32_t count = init_count;

    for (uint32_t i = 0u; i < ref->count && count > 0u; i++) {
        const uint32_t          next_i = (i + 1u) % ref->count;
        const SummaSpitballVec3 edge   = summa_spitball__v3_sub(ref->verts[next_i], ref->verts[i]);
        const SummaSpitballVec3 side_n = summa_spitball__v3_normalize(summa_spitball__v3_cross(edge, ref->normal));
        if (summa_spitball__v3_len_sq(side_n) <= 1e-12f) {
            continue;
        }
        /* Ensure side_n points outward from reference polygon. */
        const SummaSpitballVec3 opp   = ref->verts[(i + 2u) % ref->count];
        SummaSpitballVec3       out_n = side_n;
        if (summa_spitball__v3_dot(summa_spitball__v3_sub(opp, ref->verts[i]), out_n) > 0.0f) {
            out_n = summa_spitball__v3_neg(out_n);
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

    SummaSpitballRawContact raw[SUMMA_SPITBALL_MAX_POLY_VERTS];
    uint32_t                raw_count  = 0u;
    const SummaSpitballVec3 ref_origin = ref->verts[0];

    for (uint32_t i = 0u; i < count; i++) {
        const float sep   = summa_spitball__v3_dot(summa_spitball__v3_sub(buf0[i], ref_origin), ref->normal);
        const float depth = -sep;
        if (depth >= -1e-4f) {
            const float             clamped_d = fmaxf(depth, 0.0f);
            SummaSpitballRawContact rc        = {};
            rc.depth                          = clamped_d;
            rc.feature_id                     = (ref_is_a ? 0x00000000u : 0x80000000u) ^ id0[i];
            if (ref_is_a) {
                rc.point_b = buf0[i];
                rc.point_a = summa_spitball__v3_add(buf0[i], summa_spitball__v3_scale(ref->normal, clamped_d));
            } else {
                rc.point_a = buf0[i];
                rc.point_b = summa_spitball__v3_add(buf0[i], summa_spitball__v3_scale(ref->normal, clamped_d));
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
    const SummaSpitballVec3 d1 = summa_spitball__v3_sub(q1, p1);
    const SummaSpitballVec3 d2 = summa_spitball__v3_sub(q2, p2);
    const SummaSpitballVec3 r  = summa_spitball__v3_sub(p1, p2);
    const float             a  = summa_spitball__v3_dot(d1, d1);
    const float             e  = summa_spitball__v3_dot(d2, d2);
    const float             f  = summa_spitball__v3_dot(d2, r);
    float                   s  = 0.0f;
    float                   t  = 0.0f;

    if (a <= 1e-12f && e <= 1e-12f) {
        s = 0.0f;
        t = 0.0f;
    } else if (a <= 1e-12f) {
        s = 0.0f;
        t = summa_spitball__clampf(f / e, 0.0f, 1.0f);
    } else {
        const float c = summa_spitball__v3_dot(d1, r);
        if (e <= 1e-12f) {
            t = 0.0f;
            s = summa_spitball__clampf(-c / a, 0.0f, 1.0f);
        } else {
            const float b     = summa_spitball__v3_dot(d1, d2);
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
    *out_c1 = summa_spitball__v3_add(p1, summa_spitball__v3_scale(d1, s));
    *out_c2 = summa_spitball__v3_add(p2, summa_spitball__v3_scale(d2, t));
}

static bool summa_spitball__collide_sphere_sphere(const SummaSpitballShapeView* const a,
                                                  const SummaSpitballTransform        xf_a,
                                                  const SummaSpitballShapeView* const b,
                                                  const SummaSpitballTransform        xf_b,
                                                  SummaSpitballManifoldResult* const  out_res) {
    const SummaSpitballVec3 d       = summa_spitball__v3_sub(xf_b.position, xf_a.position);
    const float             dist_sq = summa_spitball__v3_len_sq(d);
    const float             r_sum   = a->as.sphere.radius + b->as.sphere.radius;
    if (dist_sq > r_sum * r_sum) {
        return false;
    }
    const float             dist = sqrtf(dist_sq);
    const SummaSpitballVec3 n =
        (dist > 1e-6f) ? summa_spitball__v3_scale(d, 1.0f / dist) : summa_spitball__v3(0.0f, 1.0f, 0.0f);
    out_res->normal    = n;
    out_res->count     = 1u;
    out_res->points[0] = (SummaSpitballRawContact){
        .point_a    = summa_spitball__v3_add(xf_a.position, summa_spitball__v3_scale(n, a->as.sphere.radius)),
        .point_b    = summa_spitball__v3_sub(xf_b.position, summa_spitball__v3_scale(n, b->as.sphere.radius)),
        .depth      = r_sum - dist,
        .feature_id = 0u,
    };
    return true;
}

static bool summa_spitball__collide_sphere_plane(const SummaSpitballShapeView* const a,
                                                 const SummaSpitballTransform        xf_a,
                                                 const SummaSpitballShapeView* const b,
                                                 const SummaSpitballTransform        xf_b,
                                                 SummaSpitballManifoldResult* const  out_res) {
    (void)xf_b;
    const SummaSpitballVec3 pn    = b->as.plane.normal;
    const float             sdist = summa_spitball__v3_dot(xf_a.position, pn) - b->as.plane.distance;
    const float             depth = a->as.sphere.radius - sdist;
    if (depth < 0.0f) {
        return false;
    }
    /* A is pushed +pn, so normal (A -> B) is -pn. */
    out_res->normal    = summa_spitball__v3_neg(pn);
    out_res->count     = 1u;
    out_res->points[0] = (SummaSpitballRawContact){
        .point_a    = summa_spitball__v3_sub(xf_a.position, summa_spitball__v3_scale(pn, a->as.sphere.radius)),
        .point_b    = summa_spitball__v3_sub(xf_a.position, summa_spitball__v3_scale(pn, sdist)),
        .depth      = depth,
        .feature_id = 0u,
    };
    return true;
}

static bool summa_spitball__collide_sphere_box(const SummaSpitballShapeView* const a,
                                               const SummaSpitballTransform        xf_a,
                                               const SummaSpitballShapeView* const b,
                                               const SummaSpitballTransform        xf_b,
                                               const SummaSpitballMat3             rot_b,
                                               SummaSpitballManifoldResult* const  out_res) {
    const SummaSpitballVec3 local_c =
        summa_spitball__mat3_tmul_v3(rot_b, summa_spitball__v3_sub(xf_a.position, xf_b.position));
    const SummaSpitballVec3 he      = b->as.box.half_extents;
    const SummaSpitballVec3 clamped = summa_spitball__v3(summa_spitball__clampf(local_c.x, -he.x, he.x),
                                                         summa_spitball__clampf(local_c.y, -he.y, he.y),
                                                         summa_spitball__clampf(local_c.z, -he.z, he.z));
    const SummaSpitballVec3 diff    = summa_spitball__v3_sub(local_c, clamped);
    const float             d2      = summa_spitball__v3_len_sq(diff);
    const float             r       = a->as.sphere.radius;

    if (d2 > r * r) {
        return false;
    }

    SummaSpitballVec3 local_n_box_to_sphere = {};
    SummaSpitballVec3 local_b_pt            = clamped;
    float             depth                 = 0.0f;

    if (d2 > 1e-12f) {
        const float d         = sqrtf(d2);
        local_n_box_to_sphere = summa_spitball__v3_scale(diff, 1.0f / d);
        depth                 = r - d;
    } else {
        /* Sphere center is inside the box: push out toward nearest face. */
        const float dx = he.x - fabsf(local_c.x);
        const float dy = he.y - fabsf(local_c.y);
        const float dz = he.z - fabsf(local_c.z);
        if (dx <= dy && dx <= dz) {
            const float sx        = (local_c.x >= 0.0f) ? 1.0f : -1.0f;
            local_n_box_to_sphere = summa_spitball__v3(sx, 0.0f, 0.0f);
            local_b_pt.x          = sx * he.x;
            depth                 = dx + r;
        } else if (dy <= dz) {
            const float sy        = (local_c.y >= 0.0f) ? 1.0f : -1.0f;
            local_n_box_to_sphere = summa_spitball__v3(0.0f, sy, 0.0f);
            local_b_pt.y          = sy * he.y;
            depth                 = dy + r;
        } else {
            const float sz        = (local_c.z >= 0.0f) ? 1.0f : -1.0f;
            local_n_box_to_sphere = summa_spitball__v3(0.0f, 0.0f, sz);
            local_b_pt.z          = sz * he.z;
            depth                 = dz + r;
        }
    }

    /* Normal must point A (sphere) -> B (box). */
    const SummaSpitballVec3 world_n =
        summa_spitball__v3_neg(summa_spitball__mat3_mul_v3(rot_b, local_n_box_to_sphere));
    out_res->normal    = world_n;
    out_res->count     = 1u;
    out_res->points[0] = (SummaSpitballRawContact){
        .point_a    = summa_spitball__v3_add(xf_a.position, summa_spitball__v3_scale(world_n, r)),
        .point_b    = summa_spitball__v3_add(xf_b.position, summa_spitball__mat3_mul_v3(rot_b, local_b_pt)),
        .depth      = depth,
        .feature_id = 0u,
    };
    return true;
}

static bool summa_spitball__collide_sphere_capsule(const SummaSpitballShapeView* const a,
                                                   const SummaSpitballTransform        xf_a,
                                                   const SummaSpitballShapeView* const b,
                                                   const SummaSpitballTransform        xf_b,
                                                   const SummaSpitballMat3             rot_b,
                                                   SummaSpitballManifoldResult* const  out_res) {
    const float             hh = b->as.capsule.half_height;
    const SummaSpitballVec3 ax = summa_spitball__v3_scale(rot_b.cols[1], hh);
    const SummaSpitballVec3 p0 = summa_spitball__v3_sub(xf_b.position, ax);
    const SummaSpitballVec3 p1 = summa_spitball__v3_add(xf_b.position, ax);
    const SummaSpitballVec3 ab = summa_spitball__v3_sub(p1, p0);
    const float             l2 = summa_spitball__v3_len_sq(ab);
    const float t = (l2 > 1e-12f)
                        ? summa_spitball__clampf(
                              summa_spitball__v3_dot(summa_spitball__v3_sub(xf_a.position, p0), ab) / l2, 0.0f, 1.0f)
                        : 0.0f;
    const SummaSpitballVec3 closest = summa_spitball__v3_add(p0, summa_spitball__v3_scale(ab, t));
    const SummaSpitballVec3 d       = summa_spitball__v3_sub(closest, xf_a.position);
    const float             dist_sq = summa_spitball__v3_len_sq(d);
    const float             r_sum   = a->as.sphere.radius + b->as.capsule.radius;
    if (dist_sq > r_sum * r_sum) {
        return false;
    }
    const float             dist = sqrtf(dist_sq);
    const SummaSpitballVec3 n =
        (dist > 1e-6f) ? summa_spitball__v3_scale(d, 1.0f / dist) : summa_spitball__v3(0.0f, 1.0f, 0.0f);
    out_res->normal    = n;
    out_res->count     = 1u;
    out_res->points[0] = (SummaSpitballRawContact){
        .point_a    = summa_spitball__v3_add(xf_a.position, summa_spitball__v3_scale(n, a->as.sphere.radius)),
        .point_b    = summa_spitball__v3_sub(closest, summa_spitball__v3_scale(n, b->as.capsule.radius)),
        .depth      = r_sum - dist,
        .feature_id = 0u,
    };
    return true;
}

static bool summa_spitball__collide_box_plane(const SummaSpitballShapeView* const a,
                                              const SummaSpitballTransform        xf_a,
                                              const SummaSpitballMat3             rot,
                                              const SummaSpitballShapeView* const b,
                                              const SummaSpitballTransform        xf_b,
                                              SummaSpitballManifoldResult* const  out_res) {
    (void)xf_b;
    const SummaSpitballVec3 pn     = b->as.plane.normal;
    const float             pd     = b->as.plane.distance;
    const SummaSpitballVec3 he     = a->as.box.half_extents;
    const SummaSpitballVec3 ax     = summa_spitball__v3_scale(rot.cols[0], he.x);
    const SummaSpitballVec3 ay     = summa_spitball__v3_scale(rot.cols[1], he.y);
    const SummaSpitballVec3 az     = summa_spitball__v3_scale(rot.cols[2], he.z);
    const float             dx     = summa_spitball__v3_dot(ax, pn);
    const float             dy     = summa_spitball__v3_dot(ay, pn);
    const float             dz     = summa_spitball__v3_dot(az, pn);
    const float             c_dist = summa_spitball__v3_dot(xf_a.position, pn) - pd;
    const float             r_eff  = fabsf(dx) + fabsf(dy) + fabsf(dz);
    if (c_dist - r_eff > 1e-5f) {
        return false;
    }

    const SummaSpitballVec3 normal = summa_spitball__v3_neg(pn);
    SummaSpitballRawContact raw[8];
    uint32_t                raw_count = 0u;
    for (uint32_t i = 0u; i < 8u; i++) {
        const float sx    = (i & 1u) ? 1.0f : -1.0f;
        const float sy    = (i & 2u) ? 1.0f : -1.0f;
        const float sz    = (i & 4u) ? 1.0f : -1.0f;
        const float sdist = c_dist + sx * dx + sy * dy + sz * dz;
        if (sdist <= 1e-5f) {
            const SummaSpitballVec3 wc = {
                .x = xf_a.position.x + sx * ax.x + sy * ay.x + sz * az.x,
                .y = xf_a.position.y + sx * ax.y + sy * ay.y + sz * az.y,
                .z = xf_a.position.z + sx * ax.z + sy * ay.z + sz * az.z,
            };
            raw[raw_count++] = (SummaSpitballRawContact){
                .point_a    = wc,
                .point_b    = summa_spitball__v3_sub(wc, summa_spitball__v3_scale(pn, sdist)),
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

static bool summa_spitball__collide_capsule_plane(const SummaSpitballShapeView* const a,
                                                  const SummaSpitballTransform        xf_a,
                                                  const SummaSpitballMat3             rot_a,
                                                  const SummaSpitballShapeView* const b,
                                                  const SummaSpitballTransform        xf_b,
                                                  SummaSpitballManifoldResult* const  out_res) {
    (void)xf_b;
    const SummaSpitballVec3 pn      = b->as.plane.normal;
    const float             pd      = b->as.plane.distance;
    const float             r       = a->as.capsule.radius;
    const SummaSpitballVec3 ax      = summa_spitball__v3_scale(rot_a.cols[1], a->as.capsule.half_height);
    const SummaSpitballVec3 ends[2] = {
        summa_spitball__v3_sub(xf_a.position, ax),
        summa_spitball__v3_add(xf_a.position, ax),
    };
    uint32_t count = 0u;
    for (uint32_t i = 0u; i < 2u; i++) {
        const float sdist = summa_spitball__v3_dot(ends[i], pn) - pd;
        const float depth = r - sdist;
        if (depth >= 0.0f) {
            out_res->points[count++] = (SummaSpitballRawContact){
                .point_a    = summa_spitball__v3_sub(ends[i], summa_spitball__v3_scale(pn, r)),
                .point_b    = summa_spitball__v3_sub(ends[i], summa_spitball__v3_scale(pn, sdist)),
                .depth      = depth,
                .feature_id = i,
            };
        }
    }
    if (count == 0u) {
        return false;
    }
    out_res->normal = summa_spitball__v3_neg(pn);
    out_res->count  = count;
    return true;
}

static bool summa_spitball__collide_hull_plane(const SummaSpitballShapeView* const a,
                                               const SummaSpitballTransform        xf_a,
                                               const SummaSpitballMat3             rot,
                                               const SummaSpitballShapeView* const b,
                                               const SummaSpitballTransform        xf_b,
                                               SummaSpitballManifoldResult* const  out_res) {
    (void)xf_b;
    const SummaSpitballShape* const hull = a->as.hull;
    if (hull == nullptr || hull->as.hull.vertex_count == 0u) {
        return false;
    }
    const SummaSpitballVec3 pn     = b->as.plane.normal;
    const float             pd     = b->as.plane.distance;
    const float             c_dist = summa_spitball__v3_dot(xf_a.position, pn) - pd;
    if (c_dist - hull->as.hull.bounding_radius > 1e-5f) {
        return false;
    }

    const SummaSpitballVec3        local_pn = summa_spitball__mat3_tmul_v3(rot, pn);
    const SummaSpitballVec3* const verts    = hull->as.hull.vertices;
    const uint32_t                 vcnt     = hull->as.hull.vertex_count;
    const SummaSpitballVec3        normal   = summa_spitball__v3_neg(pn);

    SummaSpitballRawContact raw[SUMMA_SPITBALL_MAX_HULL_VERTICES];
    uint32_t                raw_count = 0u;
    for (uint32_t i = 0u; i < vcnt; i++) {
        const float sdist = c_dist + summa_spitball__v3_dot(verts[i], local_pn);
        if (sdist <= 1e-5f) {
            const SummaSpitballVec3 wv =
                summa_spitball__v3_add(xf_a.position, summa_spitball__mat3_mul_v3(rot, verts[i]));
            raw[raw_count++] = (SummaSpitballRawContact){
                .point_a    = wv,
                .point_b    = summa_spitball__v3_sub(wv, summa_spitball__v3_scale(pn, sdist)),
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

static bool summa_spitball__collide_capsule_capsule(const SummaSpitballShapeView* const a,
                                                    const SummaSpitballTransform        xf_a,
                                                    const SummaSpitballMat3             rot_a,
                                                    const SummaSpitballShapeView* const b,
                                                    const SummaSpitballTransform        xf_b,
                                                    const SummaSpitballMat3             rot_b,
                                                    SummaSpitballManifoldResult* const  out_res) {
    const float             hha = a->as.capsule.half_height;
    const float             hhb = b->as.capsule.half_height;
    const SummaSpitballVec3 axa = summa_spitball__v3_scale(rot_a.cols[1], hha);
    const SummaSpitballVec3 axb = summa_spitball__v3_scale(rot_b.cols[1], hhb);
    const SummaSpitballVec3 p1  = summa_spitball__v3_sub(xf_a.position, axa);
    const SummaSpitballVec3 q1  = summa_spitball__v3_add(xf_a.position, axa);
    const SummaSpitballVec3 p2  = summa_spitball__v3_sub(xf_b.position, axb);
    const SummaSpitballVec3 q2  = summa_spitball__v3_add(xf_b.position, axb);

    float             s  = 0.0f;
    float             t  = 0.0f;
    SummaSpitballVec3 c1 = {};
    SummaSpitballVec3 c2 = {};
    summa_spitball__closest_pts_segments(p1, q1, p2, q2, &s, &t, &c1, &c2);

    const SummaSpitballVec3 diff    = summa_spitball__v3_sub(c2, c1);
    const float             dist_sq = summa_spitball__v3_len_sq(diff);
    const float             r_sum   = a->as.capsule.radius + b->as.capsule.radius;
    if (dist_sq > r_sum * r_sum) {
        return false;
    }

    const float       dist = sqrtf(dist_sq);
    SummaSpitballVec3 n    = {};
    if (dist > 1e-6f) {
        n = summa_spitball__v3_scale(diff, 1.0f / dist);
    } else {
        const SummaSpitballVec3 u1 = summa_spitball__v3_normalize(summa_spitball__v3_sub(q1, p1));
        const SummaSpitballVec3 u2 = summa_spitball__v3_normalize(summa_spitball__v3_sub(q2, p2));
        n                          = summa_spitball__v3_normalize(summa_spitball__v3_cross(u1, u2));
        if (summa_spitball__v3_len_sq(n) <= 1e-12f) {
            SummaSpitballVec3 dummy = {};
            summa_spitball__orthonormal_basis(
                (summa_spitball__v3_len_sq(u1) > 0.5f) ? u1 : summa_spitball__v3(0.0f, 1.0f, 0.0f), &n, &dummy);
        }
    }

    out_res->normal    = n;
    out_res->count     = 1u;
    out_res->points[0] = (SummaSpitballRawContact){
        .point_a    = summa_spitball__v3_add(c1, summa_spitball__v3_scale(n, a->as.capsule.radius)),
        .point_b    = summa_spitball__v3_sub(c2, summa_spitball__v3_scale(n, b->as.capsule.radius)),
        .depth      = r_sum - dist,
        .feature_id = 0u,
    };

    /* For nearly parallel overlapping capsules, add a second endpoint contact for resting stability. */
    const SummaSpitballVec3 d1 = summa_spitball__v3_sub(q1, p1);
    const SummaSpitballVec3 d2 = summa_spitball__v3_sub(q2, p2);
    const float             l1 = sqrtf(summa_spitball__v3_len_sq(d1));
    const float             l2 = sqrtf(summa_spitball__v3_len_sq(d2));
    if (l1 > 1e-4f && l2 > 1e-4f) {
        const SummaSpitballVec3 u1 = summa_spitball__v3_scale(d1, 1.0f / l1);
        const SummaSpitballVec3 u2 = summa_spitball__v3_scale(d2, 1.0f / l2);
        if (fabsf(summa_spitball__v3_dot(u1, u2)) > 0.995f) {
            const float p2_proj = summa_spitball__v3_dot(summa_spitball__v3_sub(p2, p1), u1);
            const float q2_proj = summa_spitball__v3_dot(summa_spitball__v3_sub(q2, p1), u1);
            const float lo      = fmaxf(0.0f, fminf(p2_proj, q2_proj));
            const float hi      = fminf(l1, fmaxf(p2_proj, q2_proj));
            if (hi - lo > 1e-3f) {
                const SummaSpitballVec3 e0a = summa_spitball__v3_add(p1, summa_spitball__v3_scale(u1, lo));
                const SummaSpitballVec3 e1a = summa_spitball__v3_add(p1, summa_spitball__v3_scale(u1, hi));
                const float             t0  = summa_spitball__clampf(
                    summa_spitball__v3_dot(summa_spitball__v3_sub(e0a, p2), d2) / (l2 * l2), 0.0f, 1.0f);
                const float t1 = summa_spitball__clampf(
                    summa_spitball__v3_dot(summa_spitball__v3_sub(e1a, p2), d2) / (l2 * l2), 0.0f, 1.0f);
                const SummaSpitballVec3 e0b = summa_spitball__v3_add(p2, summa_spitball__v3_scale(d2, t0));
                const SummaSpitballVec3 e1b = summa_spitball__v3_add(p2, summa_spitball__v3_scale(d2, t1));
                const float             d0  = sqrtf(summa_spitball__v3_len_sq(summa_spitball__v3_sub(e0a, e0b)));
                const float             d1v = sqrtf(summa_spitball__v3_len_sq(summa_spitball__v3_sub(e1a, e1b)));
                if (d0 <= r_sum && d1v <= r_sum) {
                    out_res->count     = 2u;
                    out_res->points[0] = (SummaSpitballRawContact){
                        .point_a    = summa_spitball__v3_add(e0a, summa_spitball__v3_scale(n, a->as.capsule.radius)),
                        .point_b    = summa_spitball__v3_sub(e0b, summa_spitball__v3_scale(n, b->as.capsule.radius)),
                        .depth      = r_sum - d0,
                        .feature_id = 0u,
                    };
                    out_res->points[1] = (SummaSpitballRawContact){
                        .point_a    = summa_spitball__v3_add(e1a, summa_spitball__v3_scale(n, a->as.capsule.radius)),
                        .point_b    = summa_spitball__v3_sub(e1b, summa_spitball__v3_scale(n, b->as.capsule.radius)),
                        .depth      = r_sum - d1v,
                        .feature_id = 1u,
                    };
                }
            }
        }
    }
    return true;
}

typedef struct {
    float    x, y, z;
    uint32_t id;
} SummaSpitballBoxClipV;

static SUMMA_SPITBALL__ALWAYS_INLINE uint32_t
summa_spitball__clip_box_plane(const SummaSpitballBoxClipV* restrict const in_pts,
                               const uint32_t in_count,
                               const uint32_t axis,
                               const float    sign,
                               const float    limit,
                               const uint32_t edge_tag,
                               SummaSpitballBoxClipV* restrict const out_pts) {
    if (in_count == 0u)
        return 0u;
    const float           lim       = limit + 1e-5f;
    uint32_t              out_count = 0u;
    SummaSpitballBoxClipV a         = in_pts[in_count - 1u];
    float                 da        = sign * ((axis == 0u) ? a.x : a.y) - lim;
    for (uint32_t i = 0u; i < in_count; i++) {
        const SummaSpitballBoxClipV b  = in_pts[i];
        const float                 db = sign * ((axis == 0u) ? b.x : b.y) - lim;
        if (db <= 0.0f) {
            if (da > 0.0f) {
                const float t        = da / (da - db);
                out_pts[out_count++] = (SummaSpitballBoxClipV){a.x + (b.x - a.x) * t,
                                                               a.y + (b.y - a.y) * t,
                                                               a.z + (b.z - a.z) * t,
                                                               (a.id & 0xFFFF00FFu) | (edge_tag << 8u)};
            }
            out_pts[out_count++] = b;
        } else if (da <= 0.0f) {
            const float t        = da / (da - db);
            out_pts[out_count++] = (SummaSpitballBoxClipV){a.x + (b.x - a.x) * t,
                                                           a.y + (b.y - a.y) * t,
                                                           a.z + (b.z - a.z) * t,
                                                           (b.id & 0xFFFF00FFu) | (edge_tag << 8u)};
        }
        a  = b;
        da = db;
    }
    return out_count;
}
static SUMMA_SPITBALL__NOINLINE uint32_t summa_spitball__reduce_box_pts(const SummaSpitballBoxClipV* const pts,
                                                                        const float* const                 depths,
                                                                        const uint32_t                     raw_count,
                                                                        uint32_t sel_idx[4]) {
    uint32_t i0 = 0u;
    for (uint32_t i = 1u; i < raw_count; i++)
        if (depths[i] > depths[i0])
            i0 = i;
    uint32_t i1 = 0u;
    float    md = -1.0f;
    for (uint32_t i = 0u; i < raw_count; i++) {
        const float dx = pts[i].x - pts[i0].x, dy = pts[i].y - pts[i0].y, d2 = dx * dx + dy * dy;
        if (d2 > md) {
            md = d2;
            i1 = i;
        }
    }
    uint32_t    i2  = i1;
    float       ma  = -1.0f;
    const float x01 = pts[i1].x - pts[i0].x, y01 = pts[i1].y - pts[i0].y;
    for (uint32_t i = 0u; i < raw_count; i++) {
        if (i == i0 || i == i1)
            continue;
        const float ar = fabsf(x01 * (pts[i].y - pts[i0].y) - y01 * (pts[i].x - pts[i0].x));
        if (ar > ma) {
            ma = ar;
            i2 = i;
        }
    }
    uint32_t i3 = i2;
    float    mq = -1.0f;
    for (uint32_t i = 0u; i < raw_count; i++) {
        if (i == i0 || i == i1 || i == i2)
            continue;
        const float dx0 = pts[i0].x - pts[i].x, dy0 = pts[i0].y - pts[i].y, dx1 = pts[i1].x - pts[i].x,
                    dy1 = pts[i1].y - pts[i].y, dx2 = pts[i2].x - pts[i].x, dy2 = pts[i2].y - pts[i].y;
        const float q = fabsf(dx0 * dy1 - dy0 * dx1) + fabsf(dx1 * dy2 - dy1 * dx2) + fabsf(dx2 * dy0 - dy2 * dx0);
        if (q > mq) {
            mq = q;
            i3 = i;
        }
    }
    const uint32_t cands[4] = {i0, i1, i2, i3};
    uint32_t       out_n    = 0u;
    for (uint32_t k = 0u; k < 4u; k++) {
        bool seen = false;
        for (uint32_t j = 0u; j < out_n; j++)
            if (cands[k] == sel_idx[j]) {
                seen = true;
                break;
            }
        if (!seen)
            sel_idx[out_n++] = cands[k];
    }
    return out_n;
}
typedef struct {
    float r[3][3];
    float t[3];
    float tb[3];
} SummaSpitballBoxSatData;

static SUMMA_SPITBALL__ALWAYS_INLINE bool
summa_spitball__build_box_face_core(const SummaSpitballVec3 he_a,
                                    const SummaSpitballVec3 pa,
                                    const SummaSpitballMat3* restrict const rot_a,
                                    const SummaSpitballVec3 he_b,
                                    const SummaSpitballVec3 pb,
                                    const SummaSpitballMat3* restrict const rot_b,
                                    const SummaSpitballBoxSatData* restrict const sd,
                                    const uint32_t ref_info,
                                    SummaSpitballManifoldResult* restrict const out_res) {
    static const uint8_t next1[3] = {1u, 2u, 0u}, next2[3] = {2u, 0u, 1u};
    const bool           ref_is_a = (ref_info >= 4u);
    const uint32_t       ref_ax   = ref_info & 3u;
    const uint32_t       u_ax = next1[ref_ax], v_ax = next2[ref_ax];
    const float          ref0 = ref_is_a ? he_a.x : he_b.x, ref1 = ref_is_a ? he_a.y : he_b.y,
                         ref2 = ref_is_a ? he_a.z : he_b.z;
    const float          inc0 = ref_is_a ? he_b.x : he_a.x, inc1 = ref_is_a ? he_b.y : he_a.y,
                         inc2     = ref_is_a ? he_b.z : he_a.z;
    const float          hu       = (u_ax == 0u) ? ref0 : ((u_ax == 1u) ? ref1 : ref2);
    const float          hv       = (v_ax == 0u) ? ref0 : ((v_ax == 1u) ? ref1 : ref2);
    const float          hw       = (ref_ax == 0u) ? ref0 : ((ref_ax == 1u) ? ref1 : ref2);
    const float          t_w_raw  = ref_is_a ? sd->t[ref_ax] : -sd->tb[ref_ax];
    const float          t_u      = ref_is_a ? sd->t[u_ax] : -sd->tb[u_ax];
    const float          t_v      = ref_is_a ? sd->t[v_ax] : -sd->tb[v_ax];
    const float          ref_sign = (t_w_raw >= 0.0f) ? 1.0f : -1.0f;
    const float          r0       = ref_is_a ? sd->r[ref_ax][0] : sd->r[0][ref_ax];
    const float          r1       = ref_is_a ? sd->r[ref_ax][1] : sd->r[1][ref_ax];
    const float          r2       = ref_is_a ? sd->r[ref_ax][2] : sd->r[2][ref_ax];
    const float          a0 = fabsf(r0), a1 = fabsf(r1), a2 = fabsf(r2);
    uint32_t             inc_ax = 0u;
    float                best_r = r0, best_a = a0;
    if (a1 > best_a) {
        inc_ax = 1u;
        best_r = r1;
        best_a = a1;
    }
    if (a2 > best_a) {
        inc_ax = 2u;
        best_r = r2;
    }
    const float    inc_sign = (ref_sign * best_r >= 0.0f) ? -1.0f : 1.0f;
    const uint32_t inc_u = next1[inc_ax], inc_v = next2[inc_ax];
    const float    ie_a   = inc_sign * ((inc_ax == 0u) ? inc0 : ((inc_ax == 1u) ? inc1 : inc2));
    const float    ie_u   = (inc_u == 0u) ? inc0 : ((inc_u == 1u) ? inc1 : inc2);
    const float    ie_v   = (inc_v == 0u) ? inc0 : ((inc_v == 1u) ? inc1 : inc2);
    const float    r_u_ia = ref_is_a ? sd->r[u_ax][inc_ax] : sd->r[inc_ax][u_ax];
    const float    r_v_ia = ref_is_a ? sd->r[v_ax][inc_ax] : sd->r[inc_ax][v_ax];
    const float    r_u_iu = ref_is_a ? sd->r[u_ax][inc_u] : sd->r[inc_u][u_ax];
    const float    r_v_iu = ref_is_a ? sd->r[v_ax][inc_u] : sd->r[inc_u][v_ax];
    const float    r_w_iu = ref_is_a ? sd->r[ref_ax][inc_u] : sd->r[inc_u][ref_ax];
    const float    r_u_iv = ref_is_a ? sd->r[u_ax][inc_v] : sd->r[inc_v][u_ax];
    const float    r_v_iv = ref_is_a ? sd->r[v_ax][inc_v] : sd->r[inc_v][v_ax];
    const float    r_w_iv = ref_is_a ? sd->r[ref_ax][inc_v] : sd->r[inc_v][ref_ax];
    const float    cx = t_u + r_u_ia * ie_a, cy = t_v + r_v_ia * ie_a, cz = ref_sign * (t_w_raw + best_r * ie_a);
    const float    dux = r_u_iu * ie_u, duy = r_v_iu * ie_u, duz = ref_sign * r_w_iu * ie_u;
    const float    dvx = r_u_iv * ie_v, dvy = r_v_iv * ie_v, dvz = ref_sign * r_w_iv * ie_v;
    const uint32_t ref_fid        = ref_ax * 2u + (ref_sign > 0.0f ? 1u : 0u);
    const uint32_t inc_fid        = inc_ax * 2u + (inc_sign > 0.0f ? 1u : 0u);
    const uint32_t base_id        = (ref_is_a ? 0x00000000u : 0x80000000u) | (ref_fid << 20u) | (inc_fid << 16u);
    SummaSpitballBoxClipV buf0[8] = {
        {cx - dux - dvx, cy - duy - dvy, cz - duz - dvz, base_id | 0u},
        {cx + dux - dvx, cy + duy - dvy, cz + duz - dvz, base_id | 1u},
        {cx + dux + dvx, cy + duy + dvy, cz + duz + dvz, base_id | 2u},
        {cx - dux + dvx, cy - duy + dvy, cz - duz + dvz, base_id | 3u},
    };
    SummaSpitballBoxClipV  buf1[8];
    SummaSpitballBoxClipV *src = buf0, *dst = buf1;
    uint32_t               cnt = 4u;
    const float            ex = fabsf(dux) + fabsf(dvx), ey = fabsf(duy) + fabsf(dvy);
    if (fabsf(cx) + ex > hu + 1e-5f || fabsf(cy) + ey > hv + 1e-5f) {
        if (cx + ex > hu + 1e-5f) {
            cnt = summa_spitball__clip_box_plane(src, cnt, 0u, 1.0f, hu, 1u, dst);
            if (cnt == 0u)
                return false;
            SummaSpitballBoxClipV* t = src;
            src                      = dst;
            dst                      = t;
        }
        if (-cx + ex > hu + 1e-5f) {
            cnt = summa_spitball__clip_box_plane(src, cnt, 0u, -1.0f, hu, 2u, dst);
            if (cnt == 0u)
                return false;
            SummaSpitballBoxClipV* t = src;
            src                      = dst;
            dst                      = t;
        }
        if (cy + ey > hv + 1e-5f) {
            cnt = summa_spitball__clip_box_plane(src, cnt, 1u, 1.0f, hv, 3u, dst);
            if (cnt == 0u)
                return false;
            SummaSpitballBoxClipV* t = src;
            src                      = dst;
            dst                      = t;
        }
        if (-cy + ey > hv + 1e-5f) {
            cnt = summa_spitball__clip_box_plane(src, cnt, 1u, -1.0f, hv, 4u, dst);
            if (cnt == 0u)
                return false;
            SummaSpitballBoxClipV* t = src;
            src                      = dst;
            dst                      = t;
        }
    }
    float    raw_depths[8];
    uint32_t raw_count = 0u;
    for (uint32_t i = 0u; i < cnt; i++) {
        const float depth = hw - src[i].z;
        if (depth >= -1e-4f) {
            dst[raw_count]        = src[i];
            raw_depths[raw_count] = fmaxf(depth, 0.0f);
            raw_count++;
        }
    }
    if (raw_count == 0u)
        return false;
    uint32_t sel_idx[4] = {0u, 1u, 2u, 3u};
    uint32_t out_n      = raw_count;
    if (raw_count > 4u)
        out_n = summa_spitball__reduce_box_pts(dst, raw_depths, raw_count, sel_idx);
    const SummaSpitballVec3        ref_pos = ref_is_a ? pa : pb;
    const SummaSpitballMat3* const ref_rot = ref_is_a ? rot_a : rot_b;
    const SummaSpitballVec3        U = ref_rot->cols[u_ax], V = ref_rot->cols[v_ax];
    const SummaSpitballVec3        W = summa_spitball__v3_scale(ref_rot->cols[ref_ax], ref_sign);
    out_res->normal                  = ref_is_a ? W : summa_spitball__v3_neg(W);
    out_res->count                   = out_n;
    const SummaSpitballVec3 ref_base = summa_spitball__v3_add(ref_pos, summa_spitball__v3_scale(W, hw));
    for (uint32_t k = 0u; k < out_n; k++) {
        const uint32_t              si    = sel_idx[k];
        const SummaSpitballBoxClipV pr    = dst[si];
        const float                 depth = raw_depths[si];
        const SummaSpitballVec3     p_ref = {ref_base.x + U.x * pr.x + V.x * pr.y,
                                             ref_base.y + U.y * pr.x + V.y * pr.y,
                                             ref_base.z + U.z * pr.x + V.z * pr.y};
        const SummaSpitballVec3     p_inc = summa_spitball__v3_sub(p_ref, summa_spitball__v3_scale(W, depth));
        out_res->points[k]                = (SummaSpitballRawContact){.point_a    = ref_is_a ? p_ref : p_inc,
                                                                      .point_b    = ref_is_a ? p_inc : p_ref,
                                                                      .depth      = depth,
                                                                      .feature_id = pr.id};
    }
    return true;
}

static SUMMA_SPITBALL__NOINLINE bool
summa_spitball__build_box_face_bodies(const SummaSpitballSimBody* restrict const a,
                                      const SummaSpitballSimBody* restrict const b,
                                      const SummaSpitballBoxSatData* restrict const sd,
                                      const uint32_t ref_info,
                                      SummaSpitballManifoldResult* restrict const out_res) {
    return summa_spitball__build_box_face_core(a->shape.as.box.half_extents,
                                               a->transform.position,
                                               &a->rot,
                                               b->shape.as.box.half_extents,
                                               b->transform.position,
                                               &b->rot,
                                               sd,
                                               ref_info,
                                               out_res);
}

static SUMMA_SPITBALL__NOINLINE void
summa_spitball__build_box_edge_bodies(const SummaSpitballSimBody* restrict const a,
                                      const SummaSpitballSimBody* restrict const b,
                                      const uint32_t edge_info,
                                      const float    best_edge_pen,
                                      SummaSpitballManifoldResult* restrict const out_res) {
    const uint32_t          ei = edge_info >> 2u, ej = edge_info & 3u;
    const SummaSpitballVec3 he_a = a->shape.as.box.half_extents, he_b = b->shape.as.box.half_extents;
    const float             ea[3] = {he_a.x, he_a.y, he_a.z}, eb[3] = {he_b.x, he_b.y, he_b.z};
    const SummaSpitballVec3 t_world = summa_spitball__v3_sub(b->transform.position, a->transform.position);
    SummaSpitballVec3 axis = summa_spitball__v3_normalize(summa_spitball__v3_cross(a->rot.cols[ei], b->rot.cols[ej]));
    if (summa_spitball__v3_dot(axis, t_world) < 0.0f)
        axis = summa_spitball__v3_neg(axis);
    SummaSpitballVec3 ca = a->transform.position;
    for (uint32_t k = 0u; k < 3u; k++)
        if (k != ei)
            ca = summa_spitball__v3_add(
                ca,
                summa_spitball__v3_scale(a->rot.cols[k],
                                         (summa_spitball__v3_dot(axis, a->rot.cols[k]) >= 0.0f) ? ea[k] : -ea[k]));
    const SummaSpitballVec3 ha_v = summa_spitball__v3_scale(a->rot.cols[ei], ea[ei]);
    SummaSpitballVec3       cb   = b->transform.position;
    for (uint32_t k = 0u; k < 3u; k++)
        if (k != ej)
            cb = summa_spitball__v3_add(
                cb,
                summa_spitball__v3_scale(b->rot.cols[k],
                                         (summa_spitball__v3_dot(axis, b->rot.cols[k]) <= 0.0f) ? eb[k] : -eb[k]));
    const SummaSpitballVec3 hb_v = summa_spitball__v3_scale(b->rot.cols[ej], eb[ej]);
    float                   sp = 0.0f, tp = 0.0f;
    SummaSpitballVec3       pt_a = {}, pt_b = {};
    summa_spitball__closest_pts_segments(summa_spitball__v3_sub(ca, ha_v),
                                         summa_spitball__v3_add(ca, ha_v),
                                         summa_spitball__v3_sub(cb, hb_v),
                                         summa_spitball__v3_add(cb, hb_v),
                                         &sp,
                                         &tp,
                                         &pt_a,
                                         &pt_b);
    out_res->normal    = axis;
    out_res->count     = 1u;
    out_res->points[0] = (SummaSpitballRawContact){
        .point_a = pt_a, .point_b = pt_b, .depth = best_edge_pen, .feature_id = 0x40000000u | (ei << 4u) | ej};
}

static SUMMA_SPITBALL__NOINLINE bool
summa_spitball__collide_box_box_bodies(const SummaSpitballSimBody* restrict const a,
                                       const SummaSpitballSimBody* restrict const b,
                                       SummaSpitballManifoldResult* restrict const out_res) {
    const float             eax = a->shape.as.box.half_extents.x, eay = a->shape.as.box.half_extents.y,
                            eaz = a->shape.as.box.half_extents.z;
    const float             ebx = b->shape.as.box.half_extents.x, eby = b->shape.as.box.half_extents.y,
                            ebz     = b->shape.as.box.half_extents.z;
    const SummaSpitballVec3 t_world = summa_spitball__v3_sub(b->transform.position, a->transform.position);
    const SummaSpitballVec3 b0 = b->rot.cols[0], b1 = b->rot.cols[1], b2 = b->rot.cols[2];
    const float             bx[4] = {b0.x, b1.x, b2.x, t_world.x};
    const float             by[4] = {b0.y, b1.y, b2.y, t_world.y};
    const float             bz[4] = {b0.z, b1.z, b2.z, t_world.z};

    const SummaSpitballVec3 a0 = a->rot.cols[0];
    float                   r0[4], ar0[4];
    for (uint32_t k = 0u; k < 4u; k++) {
        r0[k]  = a0.x * bx[k] + a0.y * by[k] + a0.z * bz[k];
        ar0[k] = fabsf(r0[k]);
    }
    const float pa0 = (eax + ebx * ar0[0] + eby * ar0[1] + ebz * ar0[2]) - ar0[3];
    if (pa0 < 0.0f)
        return false;

    const SummaSpitballVec3 a1 = a->rot.cols[1];
    float                   r1[4], ar1[4];
    for (uint32_t k = 0u; k < 4u; k++) {
        r1[k]  = a1.x * bx[k] + a1.y * by[k] + a1.z * bz[k];
        ar1[k] = fabsf(r1[k]);
    }
    const float pa1 = (eay + ebx * ar1[0] + eby * ar1[1] + ebz * ar1[2]) - ar1[3];
    if (pa1 < 0.0f)
        return false;

    const SummaSpitballVec3 a2 = a->rot.cols[2];
    float                   r2[4], ar2[4];
    for (uint32_t k = 0u; k < 4u; k++) {
        r2[k]  = a2.x * bx[k] + a2.y * by[k] + a2.z * bz[k];
        ar2[k] = fabsf(r2[k]);
    }
    const float pa2 = (eaz + ebx * ar2[0] + eby * ar2[1] + ebz * ar2[2]) - ar2[3];
    if (pa2 < 0.0f)
        return false;

    const float tx = r0[3], ty = r1[3], tz = r2[3];
    const float ebv[4] = {ebx, eby, ebz, 0.0f};
    float       tb[4], pb[4];
    for (uint32_t k = 0u; k < 4u; k++) {
        tb[k] = tx * r0[k] + ty * r1[k] + tz * r2[k];
        pb[k] = (ebv[k] + eax * ar0[k] + eay * ar1[k] + eaz * ar2[k]) - fabsf(tb[k]);
    }
    if (pb[0] < 0.0f || pb[1] < 0.0f || pb[2] < 0.0f)
        return false;

    float    best_a_pen = pa0;
    uint32_t best_a_ax  = 0u;
    if (pa1 < best_a_pen) {
        best_a_pen = pa1;
        best_a_ax  = 1u;
    }
    if (pa2 < best_a_pen) {
        best_a_pen = pa2;
        best_a_ax  = 2u;
    }
    float    best_b_pen = pb[0];
    uint32_t best_b_ax  = 0u;
    if (pb[1] < best_b_pen) {
        best_b_pen = pb[1];
        best_b_ax  = 1u;
    }
    if (pb[2] < best_b_pen) {
        best_b_pen = pb[2];
        best_b_ax  = 2u;
    }
    const bool  ref_is_a      = (best_b_pen >= 0.98f * best_a_pen - 1e-4f);
    const float best_face_pen = ref_is_a ? best_a_pen : best_b_pen;
    const float edge_thresh   = fmaxf(0.95f * best_face_pen - 1e-4f, 0.0f);
    float       best_num = edge_thresh, best_num_sq = edge_thresh * edge_thresh, best_ls = 1.0f;
    int32_t     best_edge = -1;

    /* Vectorized 3x3 edge-edge cross axes (3 groups of 4-wide SIMD; lane 3 is dummy valid). */
    const float e_rb1[4] = {eby, ebz, ebx, 1.0f};
    const float e_rb2[4] = {ebz, ebx, eby, 1.0f};
    {
        const float ar0_p1[4] = {ar0[2], ar0[0], ar0[1], 1.0f};
        const float ar0_p2[4] = {ar0[1], ar0[2], ar0[0], 1.0f};
        float       ls[4], pu[4];
        for (uint32_t k = 0u; k < 4u; k++) {
            ls[k]          = 1.0f - r0[k] * r0[k];
            const float ra = eay * ar2[k] + eaz * ar1[k];
            const float rb = e_rb1[k] * ar0_p1[k] + e_rb2[k] * ar0_p2[k];
            pu[k]          = (ra + rb) - fabsf(tz * r1[k] - ty * r2[k]);
        }
        if ((ls[0] >= 1e-5f && pu[0] < 0.0f) || (ls[1] >= 1e-5f && pu[1] < 0.0f) || (ls[2] >= 1e-5f && pu[2] < 0.0f))
            return false;
        for (uint32_t j = 0u; j < 3u; j++) {
            if (ls[j] >= 1e-5f) {
                const float pu2 = pu[j] * pu[j];
                if (pu2 * best_ls < best_num_sq * ls[j]) {
                    best_num    = pu[j];
                    best_num_sq = pu2;
                    best_ls     = ls[j];
                    best_edge   = (int32_t)j;
                }
            }
        }
    }
    {
        const float ar1_p1[4] = {ar1[2], ar1[0], ar1[1], 1.0f};
        const float ar1_p2[4] = {ar1[1], ar1[2], ar1[0], 1.0f};
        float       ls[4], pu[4];
        for (uint32_t k = 0u; k < 4u; k++) {
            ls[k]          = 1.0f - r1[k] * r1[k];
            const float ra = eaz * ar0[k] + eax * ar2[k];
            const float rb = e_rb1[k] * ar1_p1[k] + e_rb2[k] * ar1_p2[k];
            pu[k]          = (ra + rb) - fabsf(tx * r2[k] - tz * r0[k]);
        }
        if ((ls[0] >= 1e-5f && pu[0] < 0.0f) || (ls[1] >= 1e-5f && pu[1] < 0.0f) || (ls[2] >= 1e-5f && pu[2] < 0.0f))
            return false;
        for (uint32_t j = 0u; j < 3u; j++) {
            if (ls[j] >= 1e-5f) {
                const float pu2 = pu[j] * pu[j];
                if (pu2 * best_ls < best_num_sq * ls[j]) {
                    best_num    = pu[j];
                    best_num_sq = pu2;
                    best_ls     = ls[j];
                    best_edge   = 4 + (int32_t)j;
                }
            }
        }
    }
    {
        const float ar2_p1[4] = {ar2[2], ar2[0], ar2[1], 1.0f};
        const float ar2_p2[4] = {ar2[1], ar2[2], ar2[0], 1.0f};
        float       ls[4], pu[4];
        for (uint32_t k = 0u; k < 4u; k++) {
            ls[k]          = 1.0f - r2[k] * r2[k];
            const float ra = eax * ar1[k] + eay * ar0[k];
            const float rb = e_rb1[k] * ar2_p1[k] + e_rb2[k] * ar2_p2[k];
            pu[k]          = (ra + rb) - fabsf(ty * r0[k] - tx * r1[k]);
        }
        if ((ls[0] >= 1e-5f && pu[0] < 0.0f) || (ls[1] >= 1e-5f && pu[1] < 0.0f) || (ls[2] >= 1e-5f && pu[2] < 0.0f))
            return false;
        for (uint32_t j = 0u; j < 3u; j++) {
            if (ls[j] >= 1e-5f) {
                const float pu2 = pu[j] * pu[j];
                if (pu2 * best_ls < best_num_sq * ls[j]) {
                    best_num    = pu[j];
                    best_num_sq = pu2;
                    best_ls     = ls[j];
                    best_edge   = 8 + (int32_t)j;
                }
            }
        }
    }

    if (best_edge < 0) {
        const SummaSpitballBoxSatData sd = {{{r0[0], r0[1], r0[2]}, {r1[0], r1[1], r1[2]}, {r2[0], r2[1], r2[2]}},
                                            {tx, ty, tz},
                                            {tb[0], tb[1], tb[2]}};
        return summa_spitball__build_box_face_bodies(
            a, b, &sd, (ref_is_a ? 4u : 0u) | (ref_is_a ? best_a_ax : best_b_ax), out_res);
    }
    summa_spitball__build_box_edge_bodies(a, b, (uint32_t)best_edge, best_num / sqrtf(best_ls), out_res);
    return true;
}

static SUMMA_SPITBALL__NOINLINE bool summa_spitball__collide_box_box(const SummaSpitballShapeView* const a,
                                                                     const SummaSpitballTransform        xf_a,
                                                                     const SummaSpitballMat3             rot_a,
                                                                     const SummaSpitballShapeView* const b,
                                                                     const SummaSpitballTransform        xf_b,
                                                                     const SummaSpitballMat3             rot_b,
                                                                     SummaSpitballManifoldResult* const  out_res) {
    SummaSpitballSimBody ba      = {};
    ba.shape.as.box.half_extents = a->as.box.half_extents;
    ba.transform                 = xf_a;
    ba.rot                       = rot_a;
    SummaSpitballSimBody bb      = {};
    bb.shape.as.box.half_extents = b->as.box.half_extents;
    bb.transform                 = xf_b;
    bb.rot                       = rot_b;
    return summa_spitball__collide_box_box_bodies(&ba, &bb, out_res);
}

static bool summa_spitball__collide_gjk_epa_clip(const SummaSpitballShapeView* const a,
                                                 const SummaSpitballTransform        xf_a,
                                                 const SummaSpitballMat3             rot_a,
                                                 const SummaSpitballShapeView* const b,
                                                 const SummaSpitballTransform        xf_b,
                                                 const SummaSpitballMat3             rot_b,
                                                 SummaSpitballManifoldResult* const  out_res) {
    SummaSpitballSimplex simplex = {};
    if (!summa_spitball__gjk_intersect(a, xf_a, rot_a, b, xf_b, rot_b, &simplex)) {
        return false;
    }

    SummaSpitballVec3 epa_n = {};
    float             depth = 0.0f;
    SummaSpitballVec3 pa    = {};
    SummaSpitballVec3 pb    = {};
    if (!summa_spitball__epa_penetration(a, xf_a, rot_a, b, xf_b, rot_b, &simplex, &epa_n, &depth, &pa, &pb)) {
        return false;
    }

    if (summa_spitball__clip_face_manifold(a, xf_a, rot_a, b, xf_b, rot_b, epa_n, out_res)) {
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

static bool summa_spitball__collide_capsule_box(const SummaSpitballShapeView* const cap,
                                                const SummaSpitballTransform        xf_cap,
                                                const SummaSpitballMat3             rot_cap,
                                                const SummaSpitballShapeView* const box,
                                                const SummaSpitballTransform        xf_box,
                                                const SummaSpitballMat3             rot_box,
                                                SummaSpitballManifoldResult* const  out_res) {
    const float             hh   = cap->as.capsule.half_height;
    const float             r    = cap->as.capsule.radius;
    const SummaSpitballVec3 ax_w = summa_spitball__v3_scale(rot_cap.cols[1], hh);
    const SummaSpitballVec3 p0_w = summa_spitball__v3_sub(xf_cap.position, ax_w);
    const SummaSpitballVec3 p1_w = summa_spitball__v3_add(xf_cap.position, ax_w);

    const SummaSpitballVec3 a = summa_spitball__mat3_tmul_v3(rot_box, summa_spitball__v3_sub(p0_w, xf_box.position));
    const SummaSpitballVec3 b = summa_spitball__mat3_tmul_v3(rot_box, summa_spitball__v3_sub(p1_w, xf_box.position));
    const SummaSpitballVec3 d = summa_spitball__v3_sub(b, a);

    const float oa[3] = {a.x, a.y, a.z};
    const float da[3] = {d.x, d.y, d.z};
    const float he[3] = {box->as.box.half_extents.x, box->as.box.half_extents.y, box->as.box.half_extents.z};

    /* Quick segment-AABB slab test: deep core penetrations defer to GJK/EPA + clipping. */
    float t_enter  = 0.0f;
    float t_exit   = 1.0f;
    bool  slab_hit = true;
    for (uint32_t k = 0u; k < 3u; k++) {
        if (fabsf(da[k]) <= 1e-8f) {
            if (oa[k] < -he[k] || oa[k] > he[k]) {
                slab_hit = false;
                break;
            }
        } else {
            const float inv = 1.0f / da[k];
            float       t1  = (-he[k] - oa[k]) * inv;
            float       t2  = (he[k] - oa[k]) * inv;
            if (t1 > t2) {
                const float tmp = t1;
                t1              = t2;
                t2              = tmp;
            }
            if (t1 > t_enter) {
                t_enter = t1;
            }
            if (t2 < t_exit) {
                t_exit = t2;
            }
            if (t_enter > t_exit) {
                slab_hit = false;
                break;
            }
        }
    }
    if (slab_hit) {
        return summa_spitball__collide_gjk_epa_clip(cap, xf_cap, rot_cap, box, xf_box, rot_box, out_res);
    }

    /* Partition [0, 1] at slab plane crossings so distance-squared is quadratic on each piece. */
    float    ts[8];
    uint32_t nt = 0u;
    ts[nt++]    = 0.0f;
    ts[nt++]    = 1.0f;
    for (uint32_t k = 0u; k < 3u; k++) {
        if (fabsf(da[k]) > 1e-8f) {
            const float inv  = 1.0f / da[k];
            const float t_lo = (-he[k] - oa[k]) * inv;
            const float t_hi = (he[k] - oa[k]) * inv;
            if (t_lo > 1e-6f && t_lo < 1.0f - 1e-6f) {
                ts[nt++] = t_lo;
            }
            if (t_hi > 1e-6f && t_hi < 1.0f - 1e-6f) {
                ts[nt++] = t_hi;
            }
        }
    }
    for (uint32_t i = 1u; i < nt; i++) {
        const float key = ts[i];
        uint32_t    j   = i;
        while (j > 0u && ts[j - 1u] > key) {
            ts[j] = ts[j - 1u];
            j--;
        }
        ts[j] = key;
    }

    float best_d2   = FLT_MAX;
    float best_q[3] = {oa[0], oa[1], oa[2]};
    float best_c[3] = {
        summa_spitball__clampf(oa[0], -he[0], he[0]),
        summa_spitball__clampf(oa[1], -he[1], he[1]),
        summa_spitball__clampf(oa[2], -he[2], he[2]),
    };

    for (uint32_t m = 0u; m + 1u < nt; m++) {
        const float t0_i = ts[m];
        const float t1_i = ts[m + 1u];
        if (t1_i <= t0_i + 1e-7f) {
            continue;
        }
        const float tm = 0.5f * (t0_i + t1_i);
        float       A  = 0.0f;
        float       B  = 0.0f;
        for (uint32_t k = 0u; k < 3u; k++) {
            const float qm = oa[k] + tm * da[k];
            if (qm < -he[k]) {
                A += da[k] * da[k];
                B += da[k] * (oa[k] + he[k]);
            } else if (qm > he[k]) {
                A += da[k] * da[k];
                B += da[k] * (oa[k] - he[k]);
            }
        }
        const float t_star = (A > 1e-12f) ? summa_spitball__clampf(-B / A, t0_i, t1_i) : tm;
        float       q[3];
        float       c[3];
        float       d2 = 0.0f;
        for (uint32_t k = 0u; k < 3u; k++) {
            q[k]           = oa[k] + t_star * da[k];
            c[k]           = summa_spitball__clampf(q[k], -he[k], he[k]);
            const float dk = q[k] - c[k];
            d2 += dk * dk;
        }
        if (d2 < best_d2) {
            best_d2 = d2;
            for (uint32_t k = 0u; k < 3u; k++) {
                best_q[k] = q[k];
                best_c[k] = c[k];
            }
        }
    }

    if (best_d2 > r * r) {
        return false;
    }

    const float             dist   = sqrtf(best_d2);
    const SummaSpitballVec3 q_loc  = summa_spitball__v3(best_q[0], best_q[1], best_q[2]);
    const SummaSpitballVec3 c_loc  = summa_spitball__v3(best_c[0], best_c[1], best_c[2]);
    const SummaSpitballVec3 diff_l = summa_spitball__v3_sub(c_loc, q_loc);
    SummaSpitballVec3       n_loc  = {};
    if (dist > 1e-6f) {
        n_loc = summa_spitball__v3_scale(diff_l, 1.0f / dist);
    } else {
        float    min_pen = FLT_MAX;
        uint32_t best_ax = 0u;
        float    best_sg = -1.0f;
        for (uint32_t k = 0u; k < 3u; k++) {
            const float pen_pos = he[k] - best_q[k];
            const float pen_neg = he[k] + best_q[k];
            if (pen_pos < min_pen) {
                min_pen = pen_pos;
                best_ax = k;
                best_sg = -1.0f;
            }
            if (pen_neg < min_pen) {
                min_pen = pen_neg;
                best_ax = k;
                best_sg = 1.0f;
            }
        }
        float nl[3] = {0.0f, 0.0f, 0.0f};
        nl[best_ax] = best_sg;
        n_loc       = summa_spitball__v3(nl[0], nl[1], nl[2]);
    }

    const SummaSpitballVec3 world_n = summa_spitball__v3_normalize(summa_spitball__mat3_mul_v3(rot_box, n_loc));

    /* Emit 2-point contact manifold when capsule shaft lies flat across a box face. */
    const float nl_arr[3] = {n_loc.x, n_loc.y, n_loc.z};
    uint32_t    face_ax   = 0u;
    if (fabsf(nl_arr[1]) > fabsf(nl_arr[0])) {
        face_ax = 1u;
    }
    if (fabsf(nl_arr[2]) > fabsf(nl_arr[face_ax])) {
        face_ax = 2u;
    }
    const float d_len2 = summa_spitball__v3_len_sq(d);
    if (d_len2 > 1e-8f && fabsf(nl_arr[face_ax]) > 0.96f &&
        fabsf(summa_spitball__v3_dot(d, n_loc)) < 0.25f * sqrtf(d_len2)) {
        const uint32_t tan_axes[2] = {(face_ax + 1u) % 3u, (face_ax + 2u) % 3u};
        const uint32_t face_tag    = (face_ax << 2u) | ((nl_arr[face_ax] >= 0.0f) ? 2u : 0u);
        float          ct0         = 0.0f;
        float          ct1         = 1.0f;
        bool           clip_ok     = true;
        for (uint32_t ti = 0u; ti < 2u; ti++) {
            const uint32_t k = tan_axes[ti];
            if (fabsf(da[k]) <= 1e-8f) {
                if (oa[k] < -he[k] || oa[k] > he[k]) {
                    clip_ok = false;
                    break;
                }
            } else {
                const float inv = 1.0f / da[k];
                float       e0  = (-he[k] - oa[k]) * inv;
                float       e1  = (he[k] - oa[k]) * inv;
                if (e0 > e1) {
                    const float tmp = e0;
                    e0              = e1;
                    e1              = tmp;
                }
                if (e0 > ct0) {
                    ct0 = e0;
                }
                if (e1 < ct1) {
                    ct1 = e1;
                }
                if (ct0 > ct1) {
                    clip_ok = false;
                    break;
                }
            }
        }
        if (clip_ok && (ct1 - ct0) > 1e-3f) {
            const float ts_emit[2] = {ct0, ct1};
            uint32_t    emitted    = 0u;
            for (uint32_t ci = 0u; ci < 2u; ci++) {
                const SummaSpitballVec3 qi     = summa_spitball__v3_add(a, summa_spitball__v3_scale(d, ts_emit[ci]));
                const SummaSpitballVec3 ci_loc = summa_spitball__v3(summa_spitball__clampf(qi.x, -he[0], he[0]),
                                                                    summa_spitball__clampf(qi.y, -he[1], he[1]),
                                                                    summa_spitball__clampf(qi.z, -he[2], he[2]));
                const float             dd     = sqrtf(summa_spitball__v3_len_sq(summa_spitball__v3_sub(ci_loc, qi)));
                if (dd <= r + 1e-4f) {
                    const SummaSpitballVec3 qw =
                        summa_spitball__v3_add(xf_box.position, summa_spitball__mat3_mul_v3(rot_box, qi));
                    const SummaSpitballVec3 cw =
                        summa_spitball__v3_add(xf_box.position, summa_spitball__mat3_mul_v3(rot_box, ci_loc));
                    out_res->points[emitted++] = (SummaSpitballRawContact){
                        .point_a    = summa_spitball__v3_add(qw, summa_spitball__v3_scale(world_n, r)),
                        .point_b    = cw,
                        .depth      = fmaxf(r - dd, 0.0f),
                        .feature_id = 0x3000u | (face_tag << 4u) | ci,
                    };
                }
            }
            if (emitted > 0u) {
                out_res->normal = world_n;
                out_res->count  = emitted;
                return true;
            }
        }
    }

    const SummaSpitballVec3 qw = summa_spitball__v3_add(xf_box.position, summa_spitball__mat3_mul_v3(rot_box, q_loc));
    const SummaSpitballVec3 cw = summa_spitball__v3_add(xf_box.position, summa_spitball__mat3_mul_v3(rot_box, c_loc));
    out_res->normal            = world_n;
    out_res->count             = 1u;
    out_res->points[0]         = (SummaSpitballRawContact){
        .point_a    = summa_spitball__v3_add(qw, summa_spitball__v3_scale(world_n, r)),
        .point_b    = cw,
        .depth      = fmaxf(r - dist, 0.0f),
        .feature_id = 0x3000u,
    };
    return true;
}

static bool summa_spitball__point_in_hull_face(const SummaSpitballVec3* const verts,
                                               const SummaSpitballHullFace*   hf,
                                               const SummaSpitballVec3        p) {
    const SummaSpitballVec3 v0 = verts[hf->v0];
    const SummaSpitballVec3 v1 = verts[hf->v1];
    const SummaSpitballVec3 v2 = verts[hf->v2];
    const SummaSpitballVec3 n  = hf->normal;
    if (summa_spitball__v3_dot(summa_spitball__v3_cross(summa_spitball__v3_sub(v1, v0), summa_spitball__v3_sub(p, v0)),
                               n) < -1e-5f) {
        return false;
    }
    if (summa_spitball__v3_dot(summa_spitball__v3_cross(summa_spitball__v3_sub(v2, v1), summa_spitball__v3_sub(p, v1)),
                               n) < -1e-5f) {
        return false;
    }
    if (summa_spitball__v3_dot(summa_spitball__v3_cross(summa_spitball__v3_sub(v0, v2), summa_spitball__v3_sub(p, v2)),
                               n) < -1e-5f) {
        return false;
    }
    return true;
}

static bool summa_spitball__collide_capsule_hull(const SummaSpitballShapeView* const cap,
                                                 const SummaSpitballTransform        xf_cap,
                                                 const SummaSpitballMat3             rot_cap,
                                                 const SummaSpitballShapeView* const hull_v,
                                                 const SummaSpitballTransform        xf_hull,
                                                 const SummaSpitballMat3             rot_hull,
                                                 SummaSpitballManifoldResult* const  out_res) {
    const SummaSpitballShape* const hull = hull_v->as.hull;
    if (hull == nullptr || hull->as.hull.face_count < 4u) {
        return summa_spitball__collide_gjk_epa_clip(cap, xf_cap, rot_cap, hull_v, xf_hull, rot_hull, out_res);
    }

    const float             hh   = cap->as.capsule.half_height;
    const float             r    = cap->as.capsule.radius;
    const SummaSpitballVec3 ax_w = summa_spitball__v3_scale(rot_cap.cols[1], hh);
    const SummaSpitballVec3 p0_w = summa_spitball__v3_sub(xf_cap.position, ax_w);
    const SummaSpitballVec3 p1_w = summa_spitball__v3_add(xf_cap.position, ax_w);

    const SummaSpitballVec3 a = summa_spitball__mat3_tmul_v3(rot_hull, summa_spitball__v3_sub(p0_w, xf_hull.position));
    const SummaSpitballVec3 b = summa_spitball__mat3_tmul_v3(rot_hull, summa_spitball__v3_sub(p1_w, xf_hull.position));

    const SummaSpitballVec3* const     verts     = hull->as.hull.vertices;
    const SummaSpitballHullFace* const faces     = hull->as.hull.faces;
    const uint32_t                     fc        = hull->as.hull.face_count;
    float                              best_dmin = -FLT_MAX;
    uint32_t                           best_f    = 0u;
    float                              best_da   = 0.0f;
    float                              best_db   = 0.0f;

    for (uint32_t f = 0u; f < fc; f++) {
        const SummaSpitballHullFace* const hf   = &faces[f];
        const SummaSpitballVec3            v0   = verts[hf->v0];
        const SummaSpitballVec3            fn   = hf->normal;
        const float                        da   = summa_spitball__v3_dot(summa_spitball__v3_sub(a, v0), fn);
        const float                        db   = summa_spitball__v3_dot(summa_spitball__v3_sub(b, v0), fn);
        const float                        dmin = (da < db) ? da : db;
        if (dmin > r) {
            return false;
        }
        if (dmin > best_dmin) {
            best_dmin = dmin;
            best_f    = f;
            best_da   = da;
            best_db   = db;
        }
    }

    if (best_dmin > 0.0f) {
        const SummaSpitballVec3 best_fn  = faces[best_f].normal;
        const SummaSpitballVec3 ends[2]  = {a, b};
        const float             dists[2] = {best_da, best_db};
        const SummaSpitballVec3 world_n =
            summa_spitball__v3_normalize(summa_spitball__mat3_mul_v3(rot_hull, summa_spitball__v3_neg(best_fn)));
        uint32_t emitted = 0u;
        for (uint32_t ei = 0u; ei < 2u; ei++) {
            if (dists[ei] > r + 1e-4f) {
                continue;
            }
            const SummaSpitballVec3 q_proj =
                summa_spitball__v3_sub(ends[ei], summa_spitball__v3_scale(best_fn, dists[ei]));
            for (uint32_t f = 0u; f < fc; f++) {
                const SummaSpitballHullFace* const hf = &faces[f];
                if (summa_spitball__v3_dot(hf->normal, best_fn) > 0.9999f &&
                    summa_spitball__point_in_hull_face(verts, hf, q_proj)) {
                    const SummaSpitballVec3 qw =
                        summa_spitball__v3_add(xf_hull.position, summa_spitball__mat3_mul_v3(rot_hull, ends[ei]));
                    const SummaSpitballVec3 bw =
                        summa_spitball__v3_add(xf_hull.position, summa_spitball__mat3_mul_v3(rot_hull, q_proj));
                    out_res->points[emitted++] = (SummaSpitballRawContact){
                        .point_a    = summa_spitball__v3_add(qw, summa_spitball__v3_scale(world_n, r)),
                        .point_b    = bw,
                        .depth      = fmaxf(r - dists[ei], 0.0f),
                        .feature_id = 0x5000u | (best_f << 2u) | ei,
                    };
                    break;
                }
            }
        }
        if (emitted > 0u) {
            out_res->normal = world_n;
            out_res->count  = emitted;
            return true;
        }
    }

    return summa_spitball__collide_gjk_epa_clip(cap, xf_cap, rot_cap, hull_v, xf_hull, rot_hull, out_res);
}

static bool summa_spitball__reject_box_hull(const SummaSpitballShapeView* const box,
                                            const SummaSpitballTransform        xf_box,
                                            const SummaSpitballMat3             rot_box,
                                            const SummaSpitballShapeView* const hull_v,
                                            const SummaSpitballTransform        xf_hull,
                                            const SummaSpitballMat3             rot_hull) {
    const SummaSpitballShape* const hull = hull_v->as.hull;
    if (hull == nullptr || hull->as.hull.face_count < 4u) {
        return false;
    }
    const SummaSpitballVec3 d_c   = summa_spitball__v3_sub(xf_box.position, xf_hull.position);
    const SummaSpitballVec3 he    = box->as.box.half_extents;
    const float             br_b  = sqrtf(summa_spitball__v3_len_sq(he));
    const float             br_h  = hull->as.hull.bounding_radius;
    const float             r_sum = br_b + br_h;
    if (br_h > 0.0f && summa_spitball__v3_len_sq(d_c) > r_sum * r_sum) {
        return true;
    }

    const SummaSpitballVec3 c_loc = summa_spitball__mat3_tmul_v3(rot_hull, d_c);
    const SummaSpitballVec3 u0    = summa_spitball__mat3_tmul_v3(rot_hull, rot_box.cols[0]);
    const SummaSpitballVec3 u1    = summa_spitball__mat3_tmul_v3(rot_hull, rot_box.cols[1]);
    const SummaSpitballVec3 u2    = summa_spitball__mat3_tmul_v3(rot_hull, rot_box.cols[2]);

    const SummaSpitballVec3* const     verts = hull->as.hull.vertices;
    const SummaSpitballHullFace* const faces = hull->as.hull.faces;
    const uint32_t                     fc    = hull->as.hull.face_count;
    for (uint32_t f = 0u; f < fc; f++) {
        const SummaSpitballHullFace* const hf     = &faces[f];
        const SummaSpitballVec3            fn     = hf->normal;
        const float                        r_proj = fabsf(summa_spitball__v3_dot(u0, fn)) * he.x +
                                                    fabsf(summa_spitball__v3_dot(u1, fn)) * he.y +
                                                    fabsf(summa_spitball__v3_dot(u2, fn)) * he.z;
        const float dist = summa_spitball__v3_dot(summa_spitball__v3_sub(c_loc, verts[hf->v0]), fn);
        if (dist - r_proj > 1e-5f) {
            return true;
        }
    }
    return false;
}

static bool summa_spitball__collide_shapes(const SummaSpitballShapeView* const shape_a,
                                           const SummaSpitballTransform        xf_a,
                                           const SummaSpitballMat3             rot_a,
                                           const SummaSpitballShapeView* const shape_b,
                                           const SummaSpitballTransform        xf_b,
                                           const SummaSpitballMat3             rot_b,
                                           SummaSpitballManifoldResult* const  out_res) {
    if (shape_a->type > shape_b->type) {
        if (!summa_spitball__collide_shapes(shape_b, xf_b, rot_b, shape_a, xf_a, rot_a, out_res)) {
            return false;
        }
        out_res->normal = summa_spitball__v3_neg(out_res->normal);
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
            return summa_spitball__collide_sphere_box(shape_a, xf_a, shape_b, xf_b, rot_b, out_res);
        }
        if (shape_b->type == SUMMA_SPITBALL_SHAPE_CAPSULE) {
            return summa_spitball__collide_sphere_capsule(shape_a, xf_a, shape_b, xf_b, rot_b, out_res);
        }
        if (shape_b->type == SUMMA_SPITBALL_SHAPE_PLANE) {
            return summa_spitball__collide_sphere_plane(shape_a, xf_a, shape_b, xf_b, out_res);
        }
        return summa_spitball__collide_gjk_epa_clip(shape_a, xf_a, rot_a, shape_b, xf_b, rot_b, out_res);
    }

    if (shape_a->type == SUMMA_SPITBALL_SHAPE_BOX) {
        if (shape_b->type == SUMMA_SPITBALL_SHAPE_BOX) {
            return summa_spitball__collide_box_box(shape_a, xf_a, rot_a, shape_b, xf_b, rot_b, out_res);
        }
        if (shape_b->type == SUMMA_SPITBALL_SHAPE_CAPSULE) {
            if (!summa_spitball__collide_capsule_box(shape_b, xf_b, rot_b, shape_a, xf_a, rot_a, out_res)) {
                return false;
            }
            out_res->normal = summa_spitball__v3_neg(out_res->normal);
            for (uint32_t i = 0u; i < out_res->count; i++) {
                const SummaSpitballVec3 tmp = out_res->points[i].point_a;
                out_res->points[i].point_a  = out_res->points[i].point_b;
                out_res->points[i].point_b  = tmp;
            }
            return true;
        }
        if (shape_b->type == SUMMA_SPITBALL_SHAPE_PLANE) {
            return summa_spitball__collide_box_plane(shape_a, xf_a, rot_a, shape_b, xf_b, out_res);
        }
        if (summa_spitball__reject_box_hull(shape_a, xf_a, rot_a, shape_b, xf_b, rot_b)) {
            return false;
        }
        return summa_spitball__collide_gjk_epa_clip(shape_a, xf_a, rot_a, shape_b, xf_b, rot_b, out_res);
    }

    if (shape_a->type == SUMMA_SPITBALL_SHAPE_CAPSULE) {
        if (shape_b->type == SUMMA_SPITBALL_SHAPE_CAPSULE) {
            return summa_spitball__collide_capsule_capsule(shape_a, xf_a, rot_a, shape_b, xf_b, rot_b, out_res);
        }
        if (shape_b->type == SUMMA_SPITBALL_SHAPE_PLANE) {
            return summa_spitball__collide_capsule_plane(shape_a, xf_a, rot_a, shape_b, xf_b, out_res);
        }
        if (shape_b->type == SUMMA_SPITBALL_SHAPE_CONVEX_HULL) {
            return summa_spitball__collide_capsule_hull(shape_a, xf_a, rot_a, shape_b, xf_b, rot_b, out_res);
        }
        return summa_spitball__collide_gjk_epa_clip(shape_a, xf_a, rot_a, shape_b, xf_b, rot_b, out_res);
    }

    if (shape_a->type == SUMMA_SPITBALL_SHAPE_PLANE) {
        if (shape_b->type == SUMMA_SPITBALL_SHAPE_PLANE) {
            return false;
        }
        /* shape_b == CONVEX_HULL; hull-plane expects hull as A, plane as B. */
        if (!summa_spitball__collide_hull_plane(shape_b, xf_b, rot_b, shape_a, xf_a, out_res)) {
            return false;
        }
        out_res->normal = summa_spitball__v3_neg(out_res->normal);
        for (uint32_t i = 0u; i < out_res->count; i++) {
            const SummaSpitballVec3 tmp = out_res->points[i].point_a;
            out_res->points[i].point_a  = out_res->points[i].point_b;
            out_res->points[i].point_b  = tmp;
        }
        return true;
    }

    if (shape_a->as.hull != nullptr && shape_b->as.hull != nullptr) {
        const float ra = shape_a->as.hull->as.hull.bounding_radius;
        const float rb = shape_b->as.hull->as.hull.bounding_radius;
        if (ra > 0.0f && rb > 0.0f) {
            const SummaSpitballVec3 d     = summa_spitball__v3_sub(xf_b.position, xf_a.position);
            const float             r_sum = ra + rb;
            if (summa_spitball__v3_len_sq(d) > r_sum * r_sum) {
                return false;
            }
        }
    }
    return summa_spitball__collide_gjk_epa_clip(shape_a, xf_a, rot_a, shape_b, xf_b, rot_b, out_res);
}

/* ── Broadphase Pair Generation & Manifold Updating ──────────────────────── */

inline static bool
summa_spitball__can_bodies_collide(const SummaSpitballWorld* const world, const uint32_t idx_a, const uint32_t idx_b) {
    if (idx_a == idx_b) {
        return false;
    }
    const SummaSpitballSimBody* const a = &world->sim_bodies[idx_a];
    const SummaSpitballSimBody* const b = &world->sim_bodies[idx_b];
    if (!a->alive || !b->alive) {
        return false;
    }
    if ((a->collision_category & b->collision_mask) == 0u || (b->collision_category & a->collision_mask) == 0u) {
        return false;
    }
    if (a->type != SUMMA_SPITBALL_BODY_DYNAMIC && b->type != SUMMA_SPITBALL_BODY_DYNAMIC) {
        return false;
    }
    /* Short-circuit joint exclusion scan unless both bodies belong to at least one non-colliding joint. */
    if (a->non_colliding_joint_count > 0u && b->non_colliding_joint_count > 0u) {
        for (size_t ji = 0u; ji < world->joint_cap; ji++) {
            const SummaSpitballJoint* const j = &world->joints[ji];
            if (!j->alive || j->collide_connected) {
                continue;
            }
            if ((j->idx_a == idx_a && j->idx_b == idx_b) || (j->idx_a == idx_b && j->idx_b == idx_a)) {
                return false;
            }
        }
    }
    return true;
}

inline static void
summa_spitball__push_broadphase_pair(SummaSpitballWorld* const world, const uint32_t a, const uint32_t b) {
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

static SUMMA_SPITBALL__NOINLINE bool summa_spitball__grow_broadphase_pairs(SummaSpitballWorld* const world,
                                                                           const size_t              need) {
    size_t next_cap = (world->broadphase_pair_cap == 0u) ? 256u : world->broadphase_pair_cap * 2u;
    while (next_cap < need) {
        next_cap *= 2u;
    }
    SummaSpitballBroadphasePair* const next = (SummaSpitballBroadphasePair*)summa_spitball__realloc(
        world->broadphase_pairs, next_cap, sizeof(SummaSpitballBroadphasePair));
    if (next == nullptr) {
        return false;
    }
    world->broadphase_pairs    = next;
    world->broadphase_pair_cap = next_cap;
    return true;
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__sap_sweep_soa_fast(SummaSpitballWorld* restrict const world,
                                                                        const size_t n,
                                                                        const float* restrict const min_a,
                                                                        const float* restrict const max_a,
                                                                        const float* restrict const min_b,
                                                                        const float* restrict const max_b,
                                                                        const float* restrict const min_c,
                                                                        const float* restrict const max_c,
                                                                        const uint32_t* restrict const bidx,
                                                                        const uint32_t* restrict const flgs) {
    SummaSpitballBroadphasePair* pairs = world->broadphase_pairs;
    size_t                       cnt = world->broadphase_pair_count, cap = world->broadphase_pair_cap;
    for (size_t i = 0u; i < n; i++) {
        const float ma = max_a[i];
        size_t      j  = i + 1u;
        if (min_a[j] > ma)
            continue;
        if (cnt + (n - i) + 8u > cap) {
            world->broadphase_pair_count = cnt;
            if (!summa_spitball__grow_broadphase_pairs(world, cnt + (n - i) + 8u)) {
                world->broadphase_pair_count = cnt;
                return;
            }
            pairs = world->broadphase_pairs;
            cap   = world->broadphase_pair_cap;
        }
        const float    mb0 = min_b[i], mb1 = max_b[i], mc0 = min_c[i], mc1 = max_c[i];
        const uint32_t fi = flgs[i], id_i = bidx[i];
        while (min_a[j + 7u] <= ma) {
            uint32_t m0[4], m1[4];
            for (uint32_t l = 0u; l < 4u; l++) {
                const size_t k = j + l;
                m0[l] = (uint32_t)((mb1 >= min_b[k]) & (mb0 <= max_b[k]) & (mc1 >= min_c[k]) & (mc0 <= max_c[k]) &
                                   (((fi | flgs[k]) & 3u) == 3u));
            }
            for (uint32_t l = 0u; l < 4u; l++) {
                const size_t k = j + 4u + l;
                m1[l] = (uint32_t)((mb1 >= min_b[k]) & (mb0 <= max_b[k]) & (mc1 >= min_c[k]) & (mc0 <= max_c[k]) &
                                   (((fi | flgs[k]) & 3u) == 3u));
            }
            if (((m0[0] | m1[0]) | (m0[1] | m1[1]) | (m0[2] | m1[2]) | (m0[3] | m1[3])) != 0u) {
                for (uint32_t l = 0u; l < 4u; l++) {
                    const uint32_t id_j = bidx[j + l];
                    pairs[cnt]          = (SummaSpitballBroadphasePair){.a = (id_i < id_j) ? id_i : id_j,
                                                                        .b = (id_i < id_j) ? id_j : id_i};
                    cnt += m0[l];
                }
                for (uint32_t l = 0u; l < 4u; l++) {
                    const uint32_t id_j = bidx[j + 4u + l];
                    pairs[cnt]          = (SummaSpitballBroadphasePair){.a = (id_i < id_j) ? id_i : id_j,
                                                                        .b = (id_i < id_j) ? id_j : id_i};
                    cnt += m1[l];
                }
            }
            j += 8u;
        }
        while (min_a[j] <= ma) {
            uint32_t m[4];
            for (uint32_t l = 0u; l < 4u; l++) {
                const size_t k = j + l;
                m[l] = (uint32_t)((min_a[k] <= ma) & (mb1 >= min_b[k]) & (mb0 <= max_b[k]) & (mc1 >= min_c[k]) &
                                  (mc0 <= max_c[k]) & (((fi | flgs[k]) & 3u) == 3u));
            }
            if ((m[0] | m[1] | m[2] | m[3]) != 0u) {
                for (uint32_t l = 0u; l < 4u; l++) {
                    const uint32_t id_j = bidx[j + l];
                    pairs[cnt]          = (SummaSpitballBroadphasePair){.a = (id_i < id_j) ? id_i : id_j,
                                                                        .b = (id_i < id_j) ? id_j : id_i};
                    cnt += m[l];
                }
            }
            j += 4u;
        }
    }
    world->broadphase_pair_count = cnt;
}
static SUMMA_SPITBALL__NOINLINE void summa_spitball__sap_sweep_soa_filt(SummaSpitballWorld* restrict const world,
                                                                        const size_t n,
                                                                        const float* restrict const min_a,
                                                                        const float* restrict const max_a,
                                                                        const float* restrict const min_b,
                                                                        const float* restrict const max_b,
                                                                        const float* restrict const min_c,
                                                                        const float* restrict const max_c,
                                                                        const uint32_t* restrict const bidx,
                                                                        const uint32_t* restrict const flgs) {
    for (size_t i = 0u; i < n; i++) {
        const float ma = max_a[i];
        size_t      j  = i + 1u;
        if (min_a[j] > ma)
            continue;
        const float    mb0 = min_b[i], mb1 = max_b[i], mc0 = min_c[i], mc1 = max_c[i];
        const uint32_t fi = flgs[i], id_i = bidx[i];
        do {
            uint32_t m[4];
            for (uint32_t l = 0u; l < 4u; l++) {
                const size_t k = j + l;
                m[l] = (uint32_t)((min_a[k] <= ma) & (mb1 >= min_b[k]) & (mb0 <= max_b[k]) & (mc1 >= min_c[k]) &
                                  (mc0 <= max_c[k]) & (((fi | flgs[k]) & 3u) == 3u));
            }
            if ((m[0] | m[1] | m[2] | m[3]) != 0u) {
                for (uint32_t l = 0u; l < 4u; l++)
                    if (m[l] != 0u && summa_spitball__can_bodies_collide(world, id_i, bidx[j + l]))
                        summa_spitball__push_broadphase_pair(world, id_i, bidx[j + l]);
            }
            j += 4u;
        } while (min_a[j] <= ma);
    }
}
static SUMMA_SPITBALL__NOINLINE void summa_spitball__sap_sweep_bsph_fast(SummaSpitballWorld* restrict const world,
                                                                         const size_t n,
                                                                         const float* restrict const min_a,
                                                                         const float* restrict const max_a,
                                                                         const float* restrict const cx,
                                                                         const float* restrict const cy,
                                                                         const float* restrict const cz,
                                                                         const float* restrict const rad,
                                                                         const uint32_t* restrict const bidx,
                                                                         const uint32_t* restrict const flgs) {
    SummaSpitballBroadphasePair* pairs = world->broadphase_pairs;
    size_t                       cnt = world->broadphase_pair_count, cap = world->broadphase_pair_cap;
    for (size_t i = 0u; i < n; i++) {
        const float ma = max_a[i];
        size_t      j  = i + 1u;
        if (min_a[j] > ma)
            continue;
        if (cnt + (n - i) + 8u > cap) {
            world->broadphase_pair_count = cnt;
            if (!summa_spitball__grow_broadphase_pairs(world, cnt + (n - i) + 8u)) {
                world->broadphase_pair_count = cnt;
                return;
            }
            pairs = world->broadphase_pairs;
            cap   = world->broadphase_pair_cap;
        }
        const float    xi = cx[i], yi = cy[i], zi = cz[i], ri = rad[i];
        const uint32_t fi = flgs[i], id_i = bidx[i];
        while (min_a[j + 7u] <= ma) {
            uint32_t m0[4], m1[4];
            for (uint32_t l = 0u; l < 4u; l++) {
                const size_t k  = j + l;
                const float  dx = cx[k] - xi, dy = cy[k] - yi, dz = cz[k] - zi, rs = ri + rad[k];
                m0[l] = (uint32_t)(((dx * dx + dy * dy + dz * dz) <= rs * rs) & (((fi | flgs[k]) & 3u) == 3u));
            }
            for (uint32_t l = 0u; l < 4u; l++) {
                const size_t k  = j + 4u + l;
                const float  dx = cx[k] - xi, dy = cy[k] - yi, dz = cz[k] - zi, rs = ri + rad[k];
                m1[l] = (uint32_t)(((dx * dx + dy * dy + dz * dz) <= rs * rs) & (((fi | flgs[k]) & 3u) == 3u));
            }
            if (((m0[0] | m1[0]) | (m0[1] | m1[1]) | (m0[2] | m1[2]) | (m0[3] | m1[3])) != 0u) {
                for (uint32_t l = 0u; l < 4u; l++) {
                    const uint32_t id_j = bidx[j + l];
                    pairs[cnt]          = (SummaSpitballBroadphasePair){.a = (id_i < id_j) ? id_i : id_j,
                                                                        .b = (id_i < id_j) ? id_j : id_i};
                    cnt += m0[l];
                }
                for (uint32_t l = 0u; l < 4u; l++) {
                    const uint32_t id_j = bidx[j + 4u + l];
                    pairs[cnt]          = (SummaSpitballBroadphasePair){.a = (id_i < id_j) ? id_i : id_j,
                                                                        .b = (id_i < id_j) ? id_j : id_i};
                    cnt += m1[l];
                }
            }
            j += 8u;
        }
        while (min_a[j] <= ma) {
            uint32_t m[4];
            for (uint32_t l = 0u; l < 4u; l++) {
                const size_t k  = j + l;
                const float  dx = cx[k] - xi, dy = cy[k] - yi, dz = cz[k] - zi, rs = ri + rad[k];
                m[l] = (uint32_t)((min_a[k] <= ma) & ((dx * dx + dy * dy + dz * dz) <= rs * rs) &
                                  (((fi | flgs[k]) & 3u) == 3u));
            }
            if ((m[0] | m[1] | m[2] | m[3]) != 0u) {
                for (uint32_t l = 0u; l < 4u; l++) {
                    const uint32_t id_j = bidx[j + l];
                    pairs[cnt]          = (SummaSpitballBroadphasePair){.a = (id_i < id_j) ? id_i : id_j,
                                                                        .b = (id_i < id_j) ? id_j : id_i};
                    cnt += m[l];
                }
            }
            j += 4u;
        }
    }
    world->broadphase_pair_count = cnt;
}
static SUMMA_SPITBALL__NOINLINE void summa_spitball__sap_sweep_bsph_filt(SummaSpitballWorld* restrict const world,
                                                                         const size_t n,
                                                                         const float* restrict const min_a,
                                                                         const float* restrict const max_a,
                                                                         const float* restrict const cx,
                                                                         const float* restrict const cy,
                                                                         const float* restrict const cz,
                                                                         const float* restrict const rad,
                                                                         const uint32_t* restrict const bidx,
                                                                         const uint32_t* restrict const flgs) {
    for (size_t i = 0u; i < n; i++) {
        const float ma = max_a[i];
        size_t      j  = i + 1u;
        if (min_a[j] > ma)
            continue;
        const float    xi = cx[i], yi = cy[i], zi = cz[i], ri = rad[i];
        const uint32_t fi = flgs[i], id_i = bidx[i];
        do {
            uint32_t m[4];
            for (uint32_t l = 0u; l < 4u; l++) {
                const size_t k  = j + l;
                const float  dx = cx[k] - xi, dy = cy[k] - yi, dz = cz[k] - zi, rs = ri + rad[k];
                m[l] = (uint32_t)((min_a[k] <= ma) & ((dx * dx + dy * dy + dz * dz) <= rs * rs) &
                                  (((fi | flgs[k]) & 3u) == 3u));
            }
            if ((m[0] | m[1] | m[2] | m[3]) != 0u) {
                for (uint32_t l = 0u; l < 4u; l++)
                    if (m[l] != 0u && summa_spitball__can_bodies_collide(world, id_i, bidx[j + l]))
                        summa_spitball__push_broadphase_pair(world, id_i, bidx[j + l]);
            }
            j += 4u;
        } while (min_a[j] <= ma);
    }
}
inline static void summa_spitball__sap_fill_bsph(SummaSpitballSapEntry* const      dst,
                                                 const uint32_t                    body_idx,
                                                 const SummaSpitballSimBody* const b,
                                                 const uint8_t                     axis,
                                                 const bool                        active) {
    const SummaSpitballVec3 p     = b->transform.position;
    const float             r_eff = b->bounding_radius + 1e-3f;
    const float             ca    = (axis == 0u) ? p.x : ((axis == 1u) ? p.y : p.z);
    dst->min_a                    = ca - r_eff;
    dst->max_a                    = ca + r_eff;
    dst->min_b                    = p.x;
    dst->max_b                    = p.y;
    dst->min_c                    = p.z;
    dst->max_c                    = r_eff;
    dst->body_idx                 = body_idx;
    dst->flags                    = (active ? 1u : 0u) | ((b->type == SUMMA_SPITBALL_BODY_DYNAMIC) ? 2u : 0u);
}

inline static void summa_spitball__sap_fill_entry(SummaSpitballSapEntry* const      dst,
                                                  const uint32_t                    body_idx,
                                                  const SummaSpitballSimBody* const b,
                                                  const uint8_t                     axis,
                                                  const bool                        active) {
    const SummaSpitballAabb aabb   = b->world_aabb;
    const float             margin = 1e-3f;
    if (axis == 0u) {
        dst->min_a = aabb.min.x - margin;
        dst->max_a = aabb.max.x + margin;
        dst->min_b = aabb.min.y - margin;
        dst->max_b = aabb.max.y + margin;
        dst->min_c = aabb.min.z - margin;
        dst->max_c = aabb.max.z + margin;
    } else if (axis == 1u) {
        dst->min_a = aabb.min.y - margin;
        dst->max_a = aabb.max.y + margin;
        dst->min_b = aabb.min.z - margin;
        dst->max_b = aabb.max.z + margin;
        dst->min_c = aabb.min.x - margin;
        dst->max_c = aabb.max.x + margin;
    } else {
        dst->min_a = aabb.min.z - margin;
        dst->max_a = aabb.max.z + margin;
        dst->min_b = aabb.min.x - margin;
        dst->max_b = aabb.max.x + margin;
        dst->min_c = aabb.min.y - margin;
        dst->max_c = aabb.max.y + margin;
    }
    dst->body_idx = body_idx;
    dst->flags    = (active ? 1u : 0u) | ((b->type == SUMMA_SPITBALL_BODY_DYNAMIC) ? 2u : 0u);
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__collect_broadphase_pairs_bvh(SummaSpitballWorld* const world) {
    summa_spitball__ensure_bvh_synced(world);
    if (world->bvh.root == SUMMA_SPITBALL_BVH_NULL_NODE || world->bvh_stack == nullptr) {
        return;
    }

    for (size_t i = 0u; i < world->body_cap; i++) {
        const SummaSpitballSimBody* const a = &world->sim_bodies[i];
        if (!a->alive || a->shape.type == SUMMA_SPITBALL_SHAPE_PLANE || a->bvh_proxy == SUMMA_SPITBALL_BVH_NULL_NODE ||
            !summa_spitball__body_is_active(a)) {
            continue;
        }
        const SummaSpitballAabb tight_a = summa_spitball_aabb_expand(a->world_aabb, 2e-3f);

        /* 1. Query BVH against other non-plane bodies; deduplicate active-active via i < other_idx. */
        size_t sp              = 0u;
        world->bvh_stack[sp++] = world->bvh.root;
        while (sp > 0u) {
            const int32_t                     nid = world->bvh_stack[--sp];
            const SummaSpitballBvhNode* const n   = &world->bvh.nodes[nid];
            if (!summa_spitball__aabb_overlap(n->aabb, tight_a)) {
                continue;
            }
            if (summa_spitball__bvh_is_leaf(n)) {
                const uint32_t                    other_idx = n->body_index;
                const SummaSpitballSimBody* const b         = &world->sim_bodies[other_idx];
                if (other_idx == (uint32_t)i || !b->alive) {
                    continue;
                }
                if (summa_spitball__body_is_active(b) && (uint32_t)i >= other_idx) {
                    continue;
                }
                if (!summa_spitball__aabb_overlap(tight_a, b->world_aabb)) {
                    continue;
                }
                if (summa_spitball__can_bodies_collide(world, (uint32_t)i, other_idx)) {
                    summa_spitball__push_broadphase_pair(world, (uint32_t)i, other_idx);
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
                world->bvh_stack[sp++] = n->left;
                world->bvh_stack[sp++] = n->right;
            }
        }

        /* 2. Check against infinite plane bodies using tight AABB support projection. */
        for (size_t pi = 0u; pi < world->plane_body_count; pi++) {
            const uint32_t                    p_idx = world->plane_body_indices[pi];
            const SummaSpitballSimBody* const pb    = &world->sim_bodies[p_idx];
            if (!pb->alive) {
                continue;
            }
            const SummaSpitballVec3 pn       = pb->shape.as.plane.normal;
            const float             pd       = pb->shape.as.plane.distance;
            const float             min_proj = ((pn.x >= 0.0f) ? tight_a.min.x : tight_a.max.x) * pn.x +
                                               ((pn.y >= 0.0f) ? tight_a.min.y : tight_a.max.y) * pn.y +
                                               ((pn.z >= 0.0f) ? tight_a.min.z : tight_a.max.z) * pn.z - pd;
            if (min_proj <= 0.0f && summa_spitball__can_bodies_collide(world, (uint32_t)i, p_idx)) {
                summa_spitball__push_broadphase_pair(world, (uint32_t)i, p_idx);
            }
        }
    }
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__collect_broadphase_pairs(SummaSpitballWorld* const world) {
    world->broadphase_pair_count = 0u;
    const bool fast_filter       = !world->has_custom_filters && (world->non_colliding_joint_total == 0u);
    const bool need_rebuild      = world->sap_dirty || ((world->sap_axis_tick++ & 31u) == 0u);
    size_t     non_plane_count = world->sap_non_plane_count, active_count = 0u, large_count = world->sap_large_count;
    uint8_t    best_axis   = (world->sap_axis < 3u) ? world->sap_axis : 0u;
    bool       split_large = world->sap_split_large, use_bsph = world->sap_is_bsph;
    if (need_rebuild) {
        non_plane_count         = 0u;
        large_count             = 0u;
        size_t sphere_reg_count = 0u;
        float  sx = 0.0f, sy = 0.0f, sz = 0.0f, sxx = 0.0f, syy = 0.0f, szz = 0.0f;
        for (size_t i = 0u; i < world->body_cap; i++) {
            const SummaSpitballSimBody* const b = &world->sim_bodies[i];
            if (!b->alive || b->shape.type == SUMMA_SPITBALL_SHAPE_PLANE)
                continue;
            non_plane_count++;
            if (summa_spitball__body_is_active(b))
                active_count++;
            if (!b->is_bsph_regular) {
                if (large_count < 32u)
                    world->sap_large_indices[large_count] = (uint32_t)i;
                large_count++;
            } else if (b->shape.type == SUMMA_SPITBALL_SHAPE_SPHERE)
                sphere_reg_count++;
            const float cx = 0.5f * (b->world_aabb.min.x + b->world_aabb.max.x),
                        cy = 0.5f * (b->world_aabb.min.y + b->world_aabb.max.y),
                        cz = 0.5f * (b->world_aabb.min.z + b->world_aabb.max.z);
            sx += cx;
            sy += cy;
            sz += cz;
            sxx += cx * cx;
            syy += cy * cy;
            szz += cz * cz;
        }
        world->sap_non_plane_count = non_plane_count;
        world->sap_large_count     = large_count;
        if (active_count == 0u || non_plane_count == 0u)
            return;
        if (active_count <= 16u || active_count * 4u < non_plane_count) {
            summa_spitball__collect_broadphase_pairs_bvh(world);
            return;
        }
        const float inv_n   = 1.0f / (float)non_plane_count;
        const float vars[3] = {fmaxf(sxx - sx * sx * inv_n, 0.0f),
                               fmaxf(syy - sy * sy * inv_n, 0.0f),
                               fmaxf(szz - sz * sz * inv_n, 0.0f)};
        best_axis           = (vars[1] > vars[0]) ? 1u : 0u;
        if (vars[2] > vars[best_axis])
            best_axis = 2u;
        const uint8_t prev_axis = (world->sap_axis < 3u) ? world->sap_axis : 0u;
        if (!world->sap_dirty && best_axis != prev_axis && vars[best_axis] <= 1.25f * vars[prev_axis])
            best_axis = prev_axis;
        split_large            = (large_count <= 32u && large_count * 4u <= non_plane_count);
        const size_t n_reg     = split_large ? (non_plane_count - large_count) : non_plane_count;
        use_bsph               = split_large && (sphere_reg_count * 2u >= n_reg);
        world->sap_split_large = split_large;
    }
    const size_t n = split_large ? (non_plane_count - large_count) : non_plane_count;
    if (n > world->sap_cap) {
        size_t next_cap = (world->sap_cap == 0u) ? 128u : world->sap_cap;
        while (next_cap < n)
            next_cap *= 2u;
        SummaSpitballSapEntry* const next = (SummaSpitballSapEntry*)summa_spitball__realloc(
            world->sap_entries, next_cap, sizeof(SummaSpitballSapEntry));
        if (next == nullptr) {
            summa_spitball__collect_broadphase_pairs_bvh(world);
            return;
        }
        world->sap_entries = next;
        world->sap_cap     = next_cap;
    }
    const size_t stride = n + 8u;
    if (stride > world->sap_soa_cap) {
        size_t next_cap = (world->sap_soa_cap == 0u) ? 132u : world->sap_soa_cap;
        while (next_cap < stride)
            next_cap *= 2u;
        float* const nf = (float*)summa_spitball__realloc(world->sap_soa_f, 6u * next_cap, sizeof(float));
        if (nf != nullptr)
            world->sap_soa_f = nf;
        uint32_t* const nu = (uint32_t*)summa_spitball__realloc(world->sap_soa_u, 2u * next_cap, sizeof(uint32_t));
        if (nu != nullptr)
            world->sap_soa_u = nu;
        if (nf == nullptr || nu == nullptr) {
            summa_spitball__collect_broadphase_pairs_bvh(world);
            return;
        }
        world->sap_soa_cap = next_cap;
    }
    SummaSpitballSapEntry* const entries = world->sap_entries;
    if (!world->sap_dirty && (world->sap_is_bsph == use_bsph) && world->sap_count == n &&
        world->sap_axis == best_axis) {
        active_count = 0u;
        if (use_bsph) {
            for (size_t k = 0u; k < n; k++) {
                const uint32_t                    b_idx = entries[k].body_idx;
                const SummaSpitballSimBody* const b     = &world->sim_bodies[b_idx];
                const bool                        act   = summa_spitball__body_is_active(b);
                active_count += act ? 1u : 0u;
                summa_spitball__sap_fill_bsph(&entries[k], b_idx, b, best_axis, act);
            }
        } else {
            for (size_t k = 0u; k < n; k++) {
                const uint32_t                    b_idx = entries[k].body_idx;
                const SummaSpitballSimBody* const b     = &world->sim_bodies[b_idx];
                const bool                        act   = summa_spitball__body_is_active(b);
                active_count += act ? 1u : 0u;
                summa_spitball__sap_fill_entry(&entries[k], b_idx, b, best_axis, act);
            }
        }
        if (split_large)
            for (size_t li = 0u; li < large_count; li++)
                if (summa_spitball__body_is_active(&world->sim_bodies[world->sap_large_indices[li]]))
                    active_count++;
        if (active_count == 0u)
            return;
        if (active_count <= 16u || active_count * 4u < non_plane_count) {
            summa_spitball__collect_broadphase_pairs_bvh(world);
            return;
        }
        for (size_t i = 1u; i < n; i++) {
            const SummaSpitballSapEntry key = entries[i];
            size_t                      j   = i;
            while (j > 0u && entries[j - 1u].min_a > key.min_a) {
                entries[j] = entries[j - 1u];
                j--;
            }
            entries[j] = key;
        }
    } else {
        size_t k = 0u;
        for (size_t i = 0u; i < world->body_cap; i++) {
            const SummaSpitballSimBody* const b = &world->sim_bodies[i];
            if (!b->alive || b->shape.type == SUMMA_SPITBALL_SHAPE_PLANE)
                continue;
            if (split_large && !b->is_bsph_regular)
                continue;
            if (use_bsph)
                summa_spitball__sap_fill_bsph(
                    &entries[k++], (uint32_t)i, b, best_axis, summa_spitball__body_is_active(b));
            else
                summa_spitball__sap_fill_entry(
                    &entries[k++], (uint32_t)i, b, best_axis, summa_spitball__body_is_active(b));
        }
        world->sap_count                  = k;
        world->sap_axis                   = best_axis;
        world->sap_is_bsph                = use_bsph;
        world->sap_dirty                  = false;
        static const size_t ciura_gaps[6] = {132u, 57u, 23u, 10u, 4u, 1u};
        for (size_t gi = 0u; gi < 6u; gi++) {
            const size_t gap = ciura_gaps[gi];
            if (gap >= n)
                continue;
            for (size_t i = gap; i < n; i++) {
                const SummaSpitballSapEntry key = entries[i];
                size_t                      j   = i;
                while (j >= gap && entries[j - gap].min_a > key.min_a) {
                    entries[j] = entries[j - gap];
                    j -= gap;
                }
                entries[j] = key;
            }
        }
    }
    float *const f0 = world->sap_soa_f, *const f1 = f0 + stride, *const f2 = f1 + stride, *const f3 = f2 + stride,
                 *const f4 = f3 + stride, *const f5 = f4 + stride;
    uint32_t *const bidx = world->sap_soa_u, *const flgs = bidx + stride;
    for (size_t i = 0u; i < n; i++) {
        f0[i]   = entries[i].min_a;
        f1[i]   = entries[i].max_a;
        f2[i]   = entries[i].min_b;
        f3[i]   = entries[i].max_b;
        f4[i]   = entries[i].min_c;
        f5[i]   = entries[i].max_c;
        bidx[i] = entries[i].body_idx;
        flgs[i] = entries[i].flags;
    }
    if (use_bsph) {
        for (size_t i = n; i < n + 8u; i++) {
            f0[i]   = FLT_MAX;
            f1[i]   = FLT_MAX;
            f2[i]   = 1e9f;
            f3[i]   = 1e9f;
            f4[i]   = 1e9f;
            f5[i]   = 0.0f;
            bidx[i] = 0u;
            flgs[i] = 0u;
        }
        if (n > 0u) {
            if (fast_filter)
                summa_spitball__sap_sweep_bsph_fast(world, n, f0, f1, f2, f3, f4, f5, bidx, flgs);
            else
                summa_spitball__sap_sweep_bsph_filt(world, n, f0, f1, f2, f3, f4, f5, bidx, flgs);
        }
        for (size_t li = 0u; li < large_count; li++) {
            const uint32_t                    l_idx = world->sap_large_indices[li];
            const SummaSpitballSimBody* const lb    = &world->sim_bodies[l_idx];
            const SummaSpitballAabb           la    = summa_spitball_aabb_expand(lb->world_aabb, 1e-3f);
            const uint32_t                    fl =
                (summa_spitball__body_is_active(lb) ? 1u : 0u) | ((lb->type == SUMMA_SPITBALL_BODY_DYNAMIC) ? 2u : 0u);
            for (size_t k = 0u; k < n; k++) {
                if (((fl | flgs[k]) & 3u) != 3u)
                    continue;
                const float rk = f5[k];
                if (f2[k] + rk >= la.min.x && f2[k] - rk <= la.max.x && f3[k] + rk >= la.min.y &&
                    f3[k] - rk <= la.max.y && f4[k] + rk >= la.min.z && f4[k] - rk <= la.max.z) {
                    const uint32_t b_idx = bidx[k];
                    if (fast_filter || summa_spitball__can_bodies_collide(world, l_idx, b_idx))
                        summa_spitball__push_broadphase_pair(world, l_idx, b_idx);
                }
            }
            for (size_t lj = li + 1u; lj < large_count; lj++) {
                const uint32_t                    r_idx = world->sap_large_indices[lj];
                const SummaSpitballSimBody* const rb    = &world->sim_bodies[r_idx];
                const uint32_t                    fl_r  = (summa_spitball__body_is_active(rb) ? 1u : 0u) |
                                                          ((rb->type == SUMMA_SPITBALL_BODY_DYNAMIC) ? 2u : 0u);
                if (((fl | fl_r) & 3u) == 3u && summa_spitball__aabb_overlap(la, rb->world_aabb) &&
                    (fast_filter || summa_spitball__can_bodies_collide(world, l_idx, r_idx)))
                    summa_spitball__push_broadphase_pair(world, l_idx, r_idx);
            }
        }
        for (size_t pi = 0u; pi < world->plane_body_count; pi++) {
            const uint32_t                    p_idx = world->plane_body_indices[pi];
            const SummaSpitballSimBody* const pb    = &world->sim_bodies[p_idx];
            if (!pb->alive)
                continue;
            const SummaSpitballVec3 pn     = pb->shape.as.plane.normal;
            const float             pn_len = sqrtf(summa_spitball__v3_len_sq(pn));
            const float pd_eff = pb->shape.as.plane.distance + 2e-3f * (fabsf(pn.x) + fabsf(pn.y) + fabsf(pn.z));
            for (size_t k = 0u; k < n; k++)
                if ((flgs[k] & 3u) == 3u && (f2[k] * pn.x + f3[k] * pn.y + f4[k] * pn.z - f5[k] * pn_len <= pd_eff)) {
                    const uint32_t b_idx = bidx[k];
                    if (fast_filter || summa_spitball__can_bodies_collide(world, b_idx, p_idx))
                        summa_spitball__push_broadphase_pair(world, b_idx, p_idx);
                }
            for (size_t li = 0u; li < large_count; li++) {
                const uint32_t                    l_idx = world->sap_large_indices[li];
                const SummaSpitballSimBody* const lb    = &world->sim_bodies[l_idx];
                if (lb->type != SUMMA_SPITBALL_BODY_DYNAMIC || lb->is_sleeping)
                    continue;
                const SummaSpitballAabb ab = lb->world_aabb;
                const float             mp = ((pn.x >= 0.0f) ? ab.min.x : ab.max.x) * pn.x +
                                             ((pn.y >= 0.0f) ? ab.min.y : ab.max.y) * pn.y +
                                             ((pn.z >= 0.0f) ? ab.min.z : ab.max.z) * pn.z;
                if (mp <= pd_eff && (fast_filter || summa_spitball__can_bodies_collide(world, l_idx, p_idx)))
                    summa_spitball__push_broadphase_pair(world, l_idx, p_idx);
            }
        }
    } else {
        for (size_t i = n; i < n + 8u; i++) {
            f0[i]   = FLT_MAX;
            f1[i]   = FLT_MAX;
            f2[i]   = FLT_MAX;
            f3[i]   = -FLT_MAX;
            f4[i]   = FLT_MAX;
            f5[i]   = -FLT_MAX;
            bidx[i] = 0u;
            flgs[i] = 0u;
        }
        if (n > 0u) {
            if (fast_filter)
                summa_spitball__sap_sweep_soa_fast(world, n, f0, f1, f2, f3, f4, f5, bidx, flgs);
            else
                summa_spitball__sap_sweep_soa_filt(world, n, f0, f1, f2, f3, f4, f5, bidx, flgs);
        }
        if (split_large) {
            for (size_t li = 0u; li < large_count; li++) {
                const uint32_t                    l_idx = world->sap_large_indices[li];
                const SummaSpitballSimBody* const lb    = &world->sim_bodies[l_idx];
                const SummaSpitballAabb           la    = summa_spitball_aabb_expand(lb->world_aabb, 1e-3f);
                const float    la_min_a = (best_axis == 0u) ? la.min.x : ((best_axis == 1u) ? la.min.y : la.min.z),
                               la_max_a = (best_axis == 0u) ? la.max.x : ((best_axis == 1u) ? la.max.y : la.max.z);
                const float    la_min_b = (best_axis == 0u) ? la.min.y : ((best_axis == 1u) ? la.min.z : la.min.x),
                               la_max_b = (best_axis == 0u) ? la.max.y : ((best_axis == 1u) ? la.max.z : la.max.x);
                const float    la_min_c = (best_axis == 0u) ? la.min.z : ((best_axis == 1u) ? la.min.x : la.min.y),
                               la_max_c = (best_axis == 0u) ? la.max.z : ((best_axis == 1u) ? la.max.x : la.max.y);
                const uint32_t fl       = (summa_spitball__body_is_active(lb) ? 1u : 0u) |
                                          ((lb->type == SUMMA_SPITBALL_BODY_DYNAMIC) ? 2u : 0u);
                for (size_t k = 0u; k < n; k++) {
                    if (f0[k] > la_max_a)
                        break;
                    if (((fl | flgs[k]) & 3u) == 3u && f1[k] >= la_min_a && f3[k] >= la_min_b && f2[k] <= la_max_b &&
                        f5[k] >= la_min_c && f4[k] <= la_max_c) {
                        const uint32_t b_idx = bidx[k];
                        if (fast_filter || summa_spitball__can_bodies_collide(world, l_idx, b_idx))
                            summa_spitball__push_broadphase_pair(world, l_idx, b_idx);
                    }
                }
                for (size_t lj = li + 1u; lj < large_count; lj++) {
                    const uint32_t                    r_idx = world->sap_large_indices[lj];
                    const SummaSpitballSimBody* const rb    = &world->sim_bodies[r_idx];
                    const uint32_t                    fl_r  = (summa_spitball__body_is_active(rb) ? 1u : 0u) |
                                                              ((rb->type == SUMMA_SPITBALL_BODY_DYNAMIC) ? 2u : 0u);
                    if (((fl | fl_r) & 3u) == 3u && summa_spitball__aabb_overlap(la, rb->world_aabb) &&
                        (fast_filter || summa_spitball__can_bodies_collide(world, l_idx, r_idx)))
                        summa_spitball__push_broadphase_pair(world, l_idx, r_idx);
                }
            }
        }
        for (size_t pi = 0u; pi < world->plane_body_count; pi++) {
            const uint32_t                    p_idx = world->plane_body_indices[pi];
            const SummaSpitballSimBody* const pb    = &world->sim_bodies[p_idx];
            if (!pb->alive)
                continue;
            const SummaSpitballVec3 pn = pb->shape.as.plane.normal;
            const float pd_eff     = pb->shape.as.plane.distance + 2e-3f * (fabsf(pn.x) + fabsf(pn.y) + fabsf(pn.z));
            const float* const px0 = (best_axis == 0u) ? f0 : ((best_axis == 1u) ? f4 : f2);
            const float* const px1 = (best_axis == 0u) ? f1 : ((best_axis == 1u) ? f5 : f3);
            const float* const py0 = (best_axis == 0u) ? f2 : ((best_axis == 1u) ? f0 : f4);
            const float* const py1 = (best_axis == 0u) ? f3 : ((best_axis == 1u) ? f1 : f5);
            const float* const pz0 = (best_axis == 0u) ? f4 : ((best_axis == 1u) ? f2 : f0);
            const float* const pz1 = (best_axis == 0u) ? f5 : ((best_axis == 1u) ? f3 : f1);
            if (pn.x == 0.0f && pn.z == 0.0f && pn.y > 0.0f) {
                const float y_lim = pd_eff / pn.y + 1e-3f;
                for (size_t k = 0u; k < n; k++) {
                    if ((flgs[k] & 3u) == 3u && py0[k] <= y_lim) {
                        const uint32_t b_idx = bidx[k];
                        if (fast_filter || summa_spitball__can_bodies_collide(world, b_idx, p_idx))
                            summa_spitball__push_broadphase_pair(world, b_idx, p_idx);
                    }
                }
            } else {
                const float* const sx     = (pn.x >= 0.0f) ? px0 : px1;
                const float* const sy     = (pn.y >= 0.0f) ? py0 : py1;
                const float* const sz     = (pn.z >= 0.0f) ? pz0 : pz1;
                const float        pd_pad = pd_eff + 1e-3f * (fabsf(pn.x) + fabsf(pn.y) + fabsf(pn.z));
                for (size_t k = 0u; k < n; k++) {
                    if ((flgs[k] & 3u) == 3u && (sx[k] * pn.x + sy[k] * pn.y + sz[k] * pn.z <= pd_pad)) {
                        const uint32_t b_idx = bidx[k];
                        if (fast_filter || summa_spitball__can_bodies_collide(world, b_idx, p_idx))
                            summa_spitball__push_broadphase_pair(world, b_idx, p_idx);
                    }
                }
            }
            if (split_large) {
                for (size_t li = 0u; li < large_count; li++) {
                    const uint32_t                    l_idx = world->sap_large_indices[li];
                    const SummaSpitballSimBody* const lb    = &world->sim_bodies[l_idx];
                    if (lb->type != SUMMA_SPITBALL_BODY_DYNAMIC || lb->is_sleeping)
                        continue;
                    const SummaSpitballAabb ab = lb->world_aabb;
                    const float             mp = ((pn.x >= 0.0f) ? ab.min.x : ab.max.x) * pn.x +
                                                 ((pn.y >= 0.0f) ? ab.min.y : ab.max.y) * pn.y +
                                                 ((pn.z >= 0.0f) ? ab.min.z : ab.max.z) * pn.z;
                    if (mp <= pd_eff && (fast_filter || summa_spitball__can_bodies_collide(world, l_idx, p_idx)))
                        summa_spitball__push_broadphase_pair(world, l_idx, p_idx);
                }
            }
        }
    }
}
static SUMMA_SPITBALL__NOINLINE SummaSpitballManifoldEntry*
summa_spitball__alloc_manifold(SummaSpitballWorld* const         world,
                               const uint64_t                    key,
                               const uint32_t                    idx_a,
                               const uint32_t                    idx_b,
                               const SummaSpitballSimBody* const a,
                               const SummaSpitballSimBody* const b) {
    if (world->manifold_count == world->manifold_cap) {
        const size_t                next_cap = (world->manifold_cap == 0u) ? 64u : world->manifold_cap * 2u;
        SummaSpitballManifoldEntry* next     = (SummaSpitballManifoldEntry*)summa_spitball__realloc(
            world->manifolds, next_cap, sizeof(SummaSpitballManifoldEntry));
        if (next == nullptr)
            return nullptr;
        world->manifolds    = next;
        world->manifold_cap = next_cap;
    }
    const size_t                      new_idx = world->manifold_count++;
    SummaSpitballManifoldEntry* const entry   = &world->manifolds[new_idx];
    *entry                                    = (SummaSpitballManifoldEntry){};
    entry->key                                = key;
    entry->idx_a                              = idx_a;
    entry->idx_b                              = idx_b;
    entry->manifold.body_a                    = (SummaSpitballBodyId){.index = idx_a, .generation = a->generation};
    entry->manifold.body_b                    = (SummaSpitballBodyId){.index = idx_b, .generation = b->generation};
    summa_spitball__pair_map_set(world, key, (uint32_t)new_idx);
    return entry;
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__update_manifolds(SummaSpitballWorld* const world) {
    /* Preserve resting manifolds between inactive bodies without running BVH/SAP queries or pair-map lookups. */
    for (size_t m = 0u; m < world->manifold_count; m++) {
        SummaSpitballManifoldEntry* const me = &world->manifolds[m];
        if (me->touching) {
            const SummaSpitballSimBody* const ma = &world->sim_bodies[me->idx_a];
            const SummaSpitballSimBody* const mb = &world->sim_bodies[me->idx_b];
            me->touched_this_step =
                ma->alive && mb->alive && !summa_spitball__body_is_active(ma) && !summa_spitball__body_is_active(mb);
        } else {
            me->touched_this_step = false;
        }
    }

    summa_spitball__collect_broadphase_pairs(world);

    for (size_t pi = 0u; pi < world->broadphase_pair_count; pi++) {
        const uint32_t              idx_a = world->broadphase_pairs[pi].a;
        const uint32_t              idx_b = world->broadphase_pairs[pi].b;
        SummaSpitballSimBody* const a     = &world->sim_bodies[idx_a];
        SummaSpitballSimBody* const b     = &world->sim_bodies[idx_b];

        const bool a_inactive = !summa_spitball__body_is_active(a);
        const bool b_inactive = !summa_spitball__body_is_active(b);

        if (a_inactive && b_inactive) {
            const uint64_t key          = summa_spitball__pair_key(idx_a, idx_b);
            const int32_t  existing_idx = summa_spitball__pair_map_find(world, key);
            if (existing_idx >= 0) {
                world->manifolds[existing_idx].touched_this_step = true;
            }
            continue;
        }

        SummaSpitballManifoldResult res;
        if (a->shape.type == SUMMA_SPITBALL_SHAPE_SPHERE && b->shape.type == SUMMA_SPITBALL_SHAPE_SPHERE) {
            const SummaSpitballVec3 d       = summa_spitball__v3_sub(b->transform.position, a->transform.position);
            const float             r_a     = a->shape.as.sphere.radius;
            const float             r_b     = b->shape.as.sphere.radius;
            const float             r_sum   = r_a + r_b;
            const float             dist_sq = summa_spitball__v3_len_sq(d);
            if (dist_sq > r_sum * r_sum)
                continue;
            const float             dist = sqrtf(dist_sq);
            const SummaSpitballVec3 n =
                (dist > 1e-6f) ? summa_spitball__v3_scale(d, 1.0f / dist) : summa_spitball__v3(0.0f, 1.0f, 0.0f);
            res.normal    = n;
            res.count     = 1u;
            res.points[0] = (SummaSpitballRawContact){
                .point_a    = summa_spitball__v3_add(a->transform.position, summa_spitball__v3_scale(n, r_a)),
                .point_b    = summa_spitball__v3_sub(b->transform.position, summa_spitball__v3_scale(n, r_b)),
                .depth      = r_sum - dist,
                .feature_id = 0u,
            };
        } else if (a->shape.type == SUMMA_SPITBALL_SHAPE_BOX && b->shape.type == SUMMA_SPITBALL_SHAPE_BOX) {
            const SummaSpitballVec3 d     = summa_spitball__v3_sub(b->transform.position, a->transform.position);
            const float             r_sum = a->bounding_radius + b->bounding_radius;
            if (summa_spitball__v3_len_sq(d) > r_sum * r_sum)
                continue;
            if (!summa_spitball__collide_box_box_bodies(a, b, &res))
                continue;
        } else {
            if (a->shape.type != SUMMA_SPITBALL_SHAPE_PLANE && b->shape.type != SUMMA_SPITBALL_SHAPE_PLANE) {
                const SummaSpitballVec3 d     = summa_spitball__v3_sub(b->transform.position, a->transform.position);
                const float             r_sum = a->bounding_radius + b->bounding_radius;
                if (summa_spitball__v3_len_sq(d) > r_sum * r_sum)
                    continue;
            }
            const SummaSpitballShapeView view_a = summa_spitball__body_shape_view(world, &a->shape);
            const SummaSpitballShapeView view_b = summa_spitball__body_shape_view(world, &b->shape);
            if (!summa_spitball__collide_shapes(&view_a, a->transform, a->rot, &view_b, b->transform, b->rot, &res)) {
                continue;
            }
        }

        const uint64_t key          = summa_spitball__pair_key(idx_a, idx_b);
        const int32_t  existing_idx = summa_spitball__pair_map_find(world, key);
        const bool     is_existing  = (existing_idx >= 0);
        const bool     is_sensor    = (a->is_sensor != 0u) || (b->is_sensor != 0u);

        if (!is_sensor) {
            if (a->type == SUMMA_SPITBALL_BODY_DYNAMIC && a->is_sleeping && !b_inactive) {
                a->is_sleeping = 0u;
                a->sleep_timer = 0.0f;
            }
            if (b->type == SUMMA_SPITBALL_BODY_DYNAMIC && b->is_sleeping && !a_inactive) {
                b->is_sleeping = 0u;
                b->sleep_timer = 0.0f;
            }
        }

        SummaSpitballManifoldEntry* const entry = is_existing
                                                      ? &world->manifolds[existing_idx]
                                                      : summa_spitball__alloc_manifold(world, key, idx_a, idx_b, a, b);
        if (entry == nullptr)
            continue;

        const float combined_friction =
            (a->friction == b->friction)
                ? fmaxf(a->friction, 0.0f)
                : summa_spitball__safe_sqrtf(fmaxf(a->friction, 0.0f) * fmaxf(b->friction, 0.0f));
        const float combined_restitution = fmaxf(a->restitution, b->restitution);

        const bool use_sphere_jt =
            (res.count == 1u) &&
            ((a->shape.type == SUMMA_SPITBALL_SHAPE_SPHERE && b->shape.type != SUMMA_SPITBALL_SHAPE_CONVEX_HULL) ||
             (b->shape.type == SUMMA_SPITBALL_SHAPE_SPHERE && a->shape.type != SUMMA_SPITBALL_SHAPE_CONVEX_HULL));

        if (use_sphere_jt) {
            const SummaSpitballRawContact rc   = res.points[0];
            float                         jn   = 0.0f;
            SummaSpitballVec3             jt_w = {};
            if (is_existing && entry->manifold.point_count > 0u) {
                const SummaSpitballContactPoint* const op = &entry->manifold.points[0];
                const float ndot                          = summa_spitball__v3_dot(res.normal, entry->manifold.normal);
                if (op->feature_id == rc.feature_id && ndot > 0.85f) {
                    jn = op->normal_impulse;
                    const SummaSpitballVec3 old_jt =
                        entry->has_sphere_jt ? entry->sphere_jt
                                             : summa_spitball__v3_add(
                                                   summa_spitball__v3_scale(entry->manifold.t0, op->tangent_impulse0),
                                                   summa_spitball__v3_scale(entry->manifold.t1, op->tangent_impulse1));
                    const float dn = summa_spitball__v3_dot(old_jt, res.normal);
                    jt_w           = summa_spitball__v3_sub(old_jt, summa_spitball__v3_scale(res.normal, dn));
                }
            }

            entry->manifold.normal                   = res.normal;
            entry->manifold.point_count              = 1u;
            entry->manifold.friction                 = combined_friction;
            entry->manifold.restitution              = combined_restitution;
            entry->manifold.is_sensor                = is_sensor;
            entry->touching                          = true;
            entry->touched_this_step                 = true;
            entry->sphere_jt                         = jt_w;
            entry->has_sphere_jt                     = true;
            entry->manifold.points[0].world_point_a  = rc.point_a;
            entry->manifold.points[0].world_point_b  = rc.point_b;
            entry->manifold.points[0].depth          = rc.depth;
            entry->manifold.points[0].normal_impulse = jn;
            entry->manifold.points[0].feature_id     = rc.feature_id;
            continue;
        }

        SummaSpitballVec3 t0 = {}, t1 = {};
        summa_spitball__orthonormal_basis(res.normal, &t0, &t1);
        SummaSpitballVec3 old_la[SUMMA_SPITBALL_MAX_MANIFOLD_POINTS];
        SummaSpitballVec3 old_lb[SUMMA_SPITBALL_MAX_MANIFOLD_POINTS];
        float             old_jn[SUMMA_SPITBALL_MAX_MANIFOLD_POINTS], old_jt0[SUMMA_SPITBALL_MAX_MANIFOLD_POINTS],
            old_jt1[SUMMA_SPITBALL_MAX_MANIFOLD_POINTS];
        uint32_t   old_fid[SUMMA_SPITBALL_MAX_MANIFOLD_POINTS];
        bool       old_used[SUMMA_SPITBALL_MAX_MANIFOLD_POINTS] = {};
        uint32_t   old_pt_count                                 = 0u;
        const bool normal_aligned =
            is_existing && (summa_spitball__v3_dot(res.normal, entry->manifold.normal) > 0.85f);
        if (normal_aligned && entry->manifold.point_count > 0u) {
            old_pt_count                = entry->manifold.point_count;
            const SummaSpitballVec3 ot0 = entry->manifold.t0, ot1 = entry->manifold.t1;
            const float             c00 = summa_spitball__v3_dot(ot0, t0), c01 = summa_spitball__v3_dot(ot0, t1);
            const float             c10 = summa_spitball__v3_dot(ot1, t0), c11 = summa_spitball__v3_dot(ot1, t1);
            for (uint32_t oi = 0u; oi < old_pt_count; oi++) {
                const SummaSpitballContactPoint* const op = &entry->manifold.points[oi];
                old_la[oi]                                = op->local_anchor_a;
                old_lb[oi]                                = op->local_anchor_b;
                old_jn[oi]                                = op->normal_impulse;
                old_jt0[oi]                               = op->tangent_impulse0 * c00 + op->tangent_impulse1 * c10;
                old_jt1[oi]                               = op->tangent_impulse0 * c01 + op->tangent_impulse1 * c11;
                old_fid[oi]                               = op->feature_id;
            }
        } else {
            entry->twist_impulse = 0.0f;
        }
        if (res.count < 2u) {
            entry->twist_impulse = 0.0f;
        }
        entry->manifold.normal      = res.normal;
        entry->manifold.t0          = t0;
        entry->manifold.t1          = t1;
        entry->manifold.point_count = res.count;
        entry->manifold.friction    = combined_friction;
        entry->manifold.restitution = combined_restitution;
        entry->manifold.is_sensor   = is_sensor;
        entry->touching             = true;
        entry->touched_this_step    = true;
        entry->sphere_jt            = summa_spitball_vec3_zero();
        entry->has_sphere_jt        = false;
        const bool skip_tmul_a = (a->type == SUMMA_SPITBALL_BODY_STATIC) &&
                                 (a->rot.cols[0].x == 1.0f && a->rot.cols[1].y == 1.0f && a->rot.cols[2].z == 1.0f);
        const bool skip_tmul_b = (b->type == SUMMA_SPITBALL_BODY_STATIC) &&
                                 (b->rot.cols[0].x == 1.0f && b->rot.cols[1].y == 1.0f && b->rot.cols[2].z == 1.0f);
        const SummaSpitballVec3 pos_a = a->transform.position;
        const SummaSpitballVec3 pos_b = b->transform.position;
        for (uint32_t i = 0u; i < res.count; i++) {
            const SummaSpitballRawContact rc    = res.points[i];
            const SummaSpitballVec3       rel_a = summa_spitball__v3_sub(rc.point_a, pos_a);
            const SummaSpitballVec3       rel_b = summa_spitball__v3_sub(rc.point_b, pos_b);
            const SummaSpitballVec3       loc_a = skip_tmul_a ? rel_a : summa_spitball__mat3_tmul_v3(a->rot, rel_a);
            const SummaSpitballVec3       loc_b = skip_tmul_b ? rel_b : summa_spitball__mat3_tmul_v3(b->rot, rel_b);
            float                         jn = 0.0f, jt0 = 0.0f, jt1 = 0.0f;
            if (old_pt_count > 0u) {
                int32_t match = -1;
                if (rc.feature_id != 0u || (res.count == 1u && old_pt_count == 1u)) {
                    float best_fid_d2 = 0.08f;
                    for (uint32_t oi = 0u; oi < old_pt_count; oi++) {
                        if (old_used[oi] || old_fid[oi] != rc.feature_id) {
                            continue;
                        }
                        const float da2 = summa_spitball__v3_len_sq(summa_spitball__v3_sub(loc_a, old_la[oi]));
                        const float db2 = summa_spitball__v3_len_sq(summa_spitball__v3_sub(loc_b, old_lb[oi]));
                        if (da2 + db2 < best_fid_d2) {
                            best_fid_d2 = da2 + db2;
                            match       = (int32_t)oi;
                        }
                    }
                }
                if (match < 0) {
                    float best_d2 = 0.01f;
                    for (uint32_t oi = 0u; oi < old_pt_count; oi++) {
                        if (old_used[oi]) {
                            continue;
                        }
                        const float da2 = summa_spitball__v3_len_sq(summa_spitball__v3_sub(loc_a, old_la[oi]));
                        const float db2 = summa_spitball__v3_len_sq(summa_spitball__v3_sub(loc_b, old_lb[oi]));
                        if (da2 + db2 < best_d2) {
                            best_d2 = da2 + db2;
                            match   = (int32_t)oi;
                        }
                    }
                }
                if (match >= 0) {
                    old_used[match] = true;
                    jn              = old_jn[match];
                    jt0             = old_jt0[match];
                    jt1             = old_jt1[match];
                }
            }
            SummaSpitballContactPoint* const cp = &entry->manifold.points[i];
            cp->world_point_a                   = rc.point_a;
            cp->world_point_b                   = rc.point_b;
            cp->local_anchor_a                  = loc_a;
            cp->local_anchor_b                  = loc_b;
            cp->depth                           = rc.depth;
            cp->normal_impulse                  = jn;
            cp->tangent_impulse0                = jt0;
            cp->tangent_impulse1                = jt1;
            cp->feature_id                      = rc.feature_id;
        }
    }

    for (size_t m = 0u; m < world->manifold_count; m++) {
        if (!world->manifolds[m].touched_this_step) {
            world->manifolds[m].touching = false;
        }
    }
}

/* ── Sequential Impulse Solver: Contacts & Joints ────────────────────────── */

inline static float summa_spitball__effective_mass_dir(const SummaSpitballSimBody* const a,
                                                       const SummaSpitballSimBody* const b,
                                                       const SummaSpitballVec3           ra,
                                                       const SummaSpitballVec3           rb,
                                                       const SummaSpitballVec3           dir) {
    float                   k    = summa_spitball__v3_dot(dir, summa_spitball__v3_mul(a->inv_mass_vec, dir)) +
                                   summa_spitball__v3_dot(dir, summa_spitball__v3_mul(b->inv_mass_vec, dir));
    const SummaSpitballVec3 ra_x = summa_spitball__v3_cross(ra, dir);
    const SummaSpitballVec3 rb_x = summa_spitball__v3_cross(rb, dir);
    k += summa_spitball__v3_dot(ra_x, summa_spitball__mat3_mul_v3(a->world_inv_inertia, ra_x));
    k += summa_spitball__v3_dot(rb_x, summa_spitball__mat3_mul_v3(b->world_inv_inertia, rb_x));
    return (k > 1e-12f) ? (1.0f / k) : 0.0f;
}

inline static float summa_spitball__effective_ang_mass(const SummaSpitballSimBody* const a,
                                                       const SummaSpitballSimBody* const b,
                                                       const SummaSpitballVec3           axis) {
    const float k = summa_spitball__v3_dot(axis, summa_spitball__mat3_mul_v3(a->world_inv_inertia, axis)) +
                    summa_spitball__v3_dot(axis, summa_spitball__mat3_mul_v3(b->world_inv_inertia, axis));
    return (k > 1e-12f) ? (1.0f / k) : 0.0f;
}

static SummaSpitballMat3 summa_spitball__skew(const SummaSpitballVec3 r) {
    return (SummaSpitballMat3){
        .cols =
            {
                summa_spitball__v3(0.0f, r.z, -r.y),
                summa_spitball__v3(-r.z, 0.0f, r.x),
                summa_spitball__v3(r.y, -r.x, 0.0f),
            },
    };
}

static SummaSpitballMat3 summa_spitball__point_k_matrix(const SummaSpitballSimBody* const a,
                                                        const SummaSpitballSimBody* const b,
                                                        const SummaSpitballVec3           ra,
                                                        const SummaSpitballVec3           rb) {
    SummaSpitballMat3       k   = summa_spitball_mat3_diag(summa_spitball__v3_add(a->inv_mass_vec, b->inv_mass_vec));
    const SummaSpitballMat3 sa  = summa_spitball__skew(ra);
    const SummaSpitballMat3 sb  = summa_spitball__skew(rb);
    const SummaSpitballMat3 tia = summa_spitball_mat3_mul(sa, summa_spitball_mat3_mul(a->world_inv_inertia, sa));
    const SummaSpitballMat3 tib = summa_spitball_mat3_mul(sb, summa_spitball_mat3_mul(b->world_inv_inertia, sb));
    for (uint32_t c = 0u; c < 3u; c++) {
        k.cols[c] = summa_spitball__v3_sub(k.cols[c], summa_spitball__v3_add(tia.cols[c], tib.cols[c]));
    }
    return k;
}

inline static void summa_spitball__apply_impulse_pair_sv(const SummaSpitballSimBody* const a,
                                                         const SummaSpitballSimBody* const b,
                                                         SummaSpitballSolverVel* const     sv_a,
                                                         SummaSpitballSolverVel* const     sv_b,
                                                         const SummaSpitballVec3           ra,
                                                         const SummaSpitballVec3           rb,
                                                         const SummaSpitballVec3           impulse) {
    if (a->type == SUMMA_SPITBALL_BODY_DYNAMIC && !a->is_sleeping) {
        sv_a->v = summa_spitball__v3_sub(sv_a->v, summa_spitball__v3_mul(a->inv_mass_vec, impulse));
        sv_a->w = summa_spitball__v3_sub(
            sv_a->w, summa_spitball__mat3_mul_v3(a->world_inv_inertia, summa_spitball__v3_cross(ra, impulse)));
    }
    if (b->type == SUMMA_SPITBALL_BODY_DYNAMIC && !b->is_sleeping) {
        sv_b->v = summa_spitball__v3_add(sv_b->v, summa_spitball__v3_mul(b->inv_mass_vec, impulse));
        sv_b->w = summa_spitball__v3_add(
            sv_b->w, summa_spitball__mat3_mul_v3(b->world_inv_inertia, summa_spitball__v3_cross(rb, impulse)));
    }
}

inline static void summa_spitball__apply_ang_impulse_pair_sv(const SummaSpitballSimBody* const a,
                                                             const SummaSpitballSimBody* const b,
                                                             SummaSpitballSolverVel* const     sv_a,
                                                             SummaSpitballSolverVel* const     sv_b,
                                                             const SummaSpitballVec3           ang_impulse) {
    if (a->type == SUMMA_SPITBALL_BODY_DYNAMIC && !a->is_sleeping) {
        sv_a->w = summa_spitball__v3_sub(sv_a->w, summa_spitball__mat3_mul_v3(a->world_inv_inertia, ang_impulse));
    }
    if (b->type == SUMMA_SPITBALL_BODY_DYNAMIC && !b->is_sleeping) {
        sv_b->w = summa_spitball__v3_add(sv_b->w, summa_spitball__mat3_mul_v3(b->world_inv_inertia, ang_impulse));
    }
}

inline static SummaSpitballVec3 summa_spitball__rel_vel_at_sv(const SummaSpitballSolverVel* const sv_a,
                                                              const SummaSpitballSolverVel* const sv_b,
                                                              const SummaSpitballVec3             ra,
                                                              const SummaSpitballVec3             rb) {
    const SummaSpitballVec3 va = summa_spitball__v3_add(sv_a->v, summa_spitball__v3_cross(sv_a->w, ra));
    const SummaSpitballVec3 vb = summa_spitball__v3_add(sv_b->v, summa_spitball__v3_cross(sv_b->w, rb));
    return summa_spitball__v3_sub(vb, va);
}

inline static uint32_t summa_spitball__ctz32(const uint32_t x) {
    static const uint8_t table[32] = {
        0u,  1u,  28u, 2u,  29u, 14u, 24u, 3u, 30u, 22u, 20u, 15u, 25u, 17u, 4u,  8u,
        31u, 27u, 13u, 23u, 21u, 19u, 16u, 7u, 26u, 12u, 18u, 6u,  11u, 5u,  10u, 9u,
    };
    return (uint32_t)table[((uint32_t)((x & (0u - x)) * 0x077CB531u)) >> 27u];
}

static SUMMA_SPITBALL__NOINLINE void* summa_spitball__grow_array(
    void* const ptr, size_t* const cap_io, const size_t needed, const size_t min_cap, const size_t elem_size) {
    size_t next_cap = (*cap_io == 0u) ? min_cap : *cap_io;
    while (next_cap < needed) {
        next_cap *= 2u;
    }
    void* const next = summa_spitball__realloc(ptr, next_cap, elem_size);
    if (next != nullptr) {
        *cap_io = next_cap;
    }
    return next;
}

inline static SummaSpitballVec3 summa_spitball__apply_world_inv_inertia(const SummaSpitballSimBody* const b,
                                                                        const SummaSpitballVec3           v) {
    if (b->is_isotropic_inertia && b->angular_lock_mask == 0u) {
        return summa_spitball__v3_scale(v, b->local_inv_inertia.cols[0].x);
    }
    return summa_spitball__mat3_mul_v3(b->world_inv_inertia, v);
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__pack_scalar_contact(SummaSpitballWorld* const world,
                                                                         const size_t              manifold_idx,
                                                                         const float               warm,
                                                                         const float               inv_dt,
                                                                         const float               slop) {
    SummaSpitballManifoldEntry* const me       = &world->manifolds[manifold_idx];
    const SummaSpitballSimBody* const a        = &world->sim_bodies[me->idx_a];
    const SummaSpitballSimBody* const b        = &world->sim_bodies[me->idx_b];
    const bool                        a_dyn    = (a->type == SUMMA_SPITBALL_BODY_DYNAMIC && !a->is_sleeping);
    const bool                        b_dyn    = (b->type == SUMMA_SPITBALL_BODY_DYNAMIC && !b->is_sleeping);
    const uint32_t                    pt_count = me->manifold.point_count;

    if (world->solver_manifold_count + 1u > world->solver_manifold_cap) {
        void* const p = summa_spitball__grow_array(world->solver_manifolds,
                                                   &world->solver_manifold_cap,
                                                   world->solver_manifold_count + 1u,
                                                   64u,
                                                   sizeof(SummaSpitballSolverManifold));
        if (p == nullptr) {
            return;
        }
        world->solver_manifolds = (SummaSpitballSolverManifold*)p;
    }
    if (world->solver_pt_count + pt_count > world->solver_pt_cap) {
        void* const p = summa_spitball__grow_array(world->solver_pts,
                                                   &world->solver_pt_cap,
                                                   world->solver_pt_count + pt_count,
                                                   256u,
                                                   sizeof(SummaSpitballSolverContactPt));
        if (p == nullptr) {
            return;
        }
        world->solver_pts = (SummaSpitballSolverContactPt*)p;
    }

    if (me->has_sphere_jt) {
        SummaSpitballVec3 nt0 = {};
        SummaSpitballVec3 nt1 = {};
        summa_spitball__orthonormal_basis(me->manifold.normal, &nt0, &nt1);
        me->manifold.t0 = nt0;
        me->manifold.t1 = nt1;
        if (pt_count > 0u) {
            me->manifold.points[0].tangent_impulse0 = summa_spitball__v3_dot(me->sphere_jt, nt0);
            me->manifold.points[0].tangent_impulse1 = summa_spitball__v3_dot(me->sphere_jt, nt1);
        }
        me->has_sphere_jt = false;
    }

    const SummaSpitballVec3 zero  = {};
    const SummaSpitballVec3 n     = me->manifold.normal;
    const SummaSpitballVec3 t0    = me->manifold.t0;
    const SummaSpitballVec3 t1    = me->manifold.t1;
    const SummaSpitballVec3 a_im  = a_dyn ? a->inv_mass_vec : zero;
    const SummaSpitballVec3 b_im  = b_dyn ? b->inv_mass_vec : zero;
    const SummaSpitballVec3 ima_n = summa_spitball__v3_mul(a_im, n);
    const SummaSpitballVec3 imb_n = summa_spitball__v3_mul(b_im, n);
    const SummaSpitballVec3 ima_0 = summa_spitball__v3_mul(a_im, t0);
    const SummaSpitballVec3 imb_0 = summa_spitball__v3_mul(b_im, t0);
    const SummaSpitballVec3 ima_1 = summa_spitball__v3_mul(a_im, t1);
    const SummaSpitballVec3 imb_1 = summa_spitball__v3_mul(b_im, t1);

    const float k_lin_n  = summa_spitball__v3_dot(n, ima_n) + summa_spitball__v3_dot(n, imb_n);
    const float k_lin_t0 = summa_spitball__v3_dot(t0, ima_0) + summa_spitball__v3_dot(t0, imb_0);
    const float k_lin_t1 = summa_spitball__v3_dot(t1, ima_1) + summa_spitball__v3_dot(t1, imb_1);

    const uint32_t pt_offset                                = (uint32_t)world->solver_pt_count;
    world->solver_manifolds[world->solver_manifold_count++] = (SummaSpitballSolverManifold){
        .idx_a        = me->idx_a,
        .idx_b        = me->idx_b,
        .manifold_idx = (uint32_t)manifold_idx,
        .pt_offset    = pt_offset,
        .point_count  = pt_count,
        .friction     = me->manifold.friction,
        .n            = n,
        .t0           = t0,
        .t1           = t1,
        .inv_m_a_n    = ima_n,
        .inv_m_b_n    = imb_n,
        .inv_m_a_t0   = ima_0,
        .inv_m_b_t0   = imb_0,
        .inv_m_a_t1   = ima_1,
        .inv_m_b_t1   = imb_1,
    };

    SummaSpitballSolverVel* const sv_a = &world->solver_vels[me->idx_a];
    SummaSpitballSolverVel* const sv_b = &world->solver_vels[me->idx_b];
    const SummaSpitballVec3       va0  = sv_a->v;
    const SummaSpitballVec3       wa0  = sv_a->w;
    const SummaSpitballVec3       vb0  = sv_b->v;
    const SummaSpitballVec3       wb0  = sv_b->w;
    SummaSpitballVec3             va   = va0;
    SummaSpitballVec3             wa   = wa0;
    SummaSpitballVec3             vb   = vb0;
    SummaSpitballVec3             wb   = wb0;

    for (uint32_t i = 0u; i < pt_count; i++) {
        SummaSpitballContactPoint* const cp = &me->manifold.points[i];
        const SummaSpitballVec3          mid =
            summa_spitball__v3_scale(summa_spitball__v3_add(cp->world_point_a, cp->world_point_b), 0.5f);
        const SummaSpitballVec3 ra = summa_spitball__v3_sub(mid, a->transform.position);
        const SummaSpitballVec3 rb = summa_spitball__v3_sub(mid, b->transform.position);

        const SummaSpitballVec3 ra_x_n  = summa_spitball__v3_cross(ra, n);
        const SummaSpitballVec3 rb_x_n  = summa_spitball__v3_cross(rb, n);
        const SummaSpitballVec3 ra_x_t0 = summa_spitball__v3_cross(ra, t0);
        const SummaSpitballVec3 rb_x_t0 = summa_spitball__v3_cross(rb, t0);
        const SummaSpitballVec3 ra_x_t1 = summa_spitball__v3_cross(ra, t1);
        const SummaSpitballVec3 rb_x_t1 = summa_spitball__v3_cross(rb, t1);

        const SummaSpitballVec3 i_ra_x_n  = a_dyn ? summa_spitball__apply_world_inv_inertia(a, ra_x_n) : zero;
        const SummaSpitballVec3 i_rb_x_n  = b_dyn ? summa_spitball__apply_world_inv_inertia(b, rb_x_n) : zero;
        const SummaSpitballVec3 i_ra_x_t0 = a_dyn ? summa_spitball__apply_world_inv_inertia(a, ra_x_t0) : zero;
        const SummaSpitballVec3 i_rb_x_t0 = b_dyn ? summa_spitball__apply_world_inv_inertia(b, rb_x_t0) : zero;
        const SummaSpitballVec3 i_ra_x_t1 = a_dyn ? summa_spitball__apply_world_inv_inertia(a, ra_x_t1) : zero;
        const SummaSpitballVec3 i_rb_x_t1 = b_dyn ? summa_spitball__apply_world_inv_inertia(b, rb_x_t1) : zero;

        const float kn = k_lin_n + summa_spitball__v3_dot(ra_x_n, i_ra_x_n) + summa_spitball__v3_dot(rb_x_n, i_rb_x_n);
        const float kt0 =
            k_lin_t0 + summa_spitball__v3_dot(ra_x_t0, i_ra_x_t0) + summa_spitball__v3_dot(rb_x_t0, i_rb_x_t0);
        const float kt1 =
            k_lin_t1 + summa_spitball__v3_dot(ra_x_t1, i_ra_x_t1) + summa_spitball__v3_dot(rb_x_t1, i_rb_x_t1);

        const SummaSpitballVec3 pva = summa_spitball__v3_add(va0, summa_spitball__v3_cross(wa0, ra));
        const SummaSpitballVec3 pvb = summa_spitball__v3_add(vb0, summa_spitball__v3_cross(wb0, rb));
        const float             vn  = summa_spitball__v3_dot(summa_spitball__v3_sub(pvb, pva), n);
        const float rest_bias = (vn < -world->config.restitution_threshold) ? (me->manifold.restitution * vn) : 0.0f;

        const float pen      = cp->depth - slop;
        const float pos_bias = (inv_dt > 0.0f && pen > 0.0f) ? fminf(inv_dt * pen, 10.0f) : 0.0f;
        if (pos_bias > 0.0f) {
            world->solver_has_pos_error = true;
        }

        float jn  = 0.0f;
        float jt0 = 0.0f;
        float jt1 = 0.0f;
        if (warm > 0.0f) {
            jn                   = cp->normal_impulse * warm;
            jt0                  = cp->tangent_impulse0 * warm;
            jt1                  = cp->tangent_impulse1 * warm;
            cp->normal_impulse   = jn;
            cp->tangent_impulse0 = jt0;
            cp->tangent_impulse1 = jt1;

            va = summa_spitball__v3_sub(
                va,
                summa_spitball__v3_add(summa_spitball__v3_scale(ima_n, jn),
                                       summa_spitball__v3_add(summa_spitball__v3_scale(ima_0, jt0),
                                                              summa_spitball__v3_scale(ima_1, jt1))));
            wa = summa_spitball__v3_sub(
                wa,
                summa_spitball__v3_add(summa_spitball__v3_scale(i_ra_x_n, jn),
                                       summa_spitball__v3_add(summa_spitball__v3_scale(i_ra_x_t0, jt0),
                                                              summa_spitball__v3_scale(i_ra_x_t1, jt1))));
            vb = summa_spitball__v3_add(
                vb,
                summa_spitball__v3_add(summa_spitball__v3_scale(imb_n, jn),
                                       summa_spitball__v3_add(summa_spitball__v3_scale(imb_0, jt0),
                                                              summa_spitball__v3_scale(imb_1, jt1))));
            wb = summa_spitball__v3_add(
                wb,
                summa_spitball__v3_add(summa_spitball__v3_scale(i_rb_x_n, jn),
                                       summa_spitball__v3_add(summa_spitball__v3_scale(i_rb_x_t0, jt0),
                                                              summa_spitball__v3_scale(i_rb_x_t1, jt1))));
        } else {
            cp->normal_impulse   = 0.0f;
            cp->tangent_impulse0 = 0.0f;
            cp->tangent_impulse1 = 0.0f;
        }

        world->solver_pts[world->solver_pt_count++] = (SummaSpitballSolverContactPt){
            .ra               = ra,
            .normal_mass      = (kn > 1e-12f) ? (1.0f / kn) : 0.0f,
            .rb               = rb,
            .restitution_bias = rest_bias,
            .i_ra_x_n         = i_ra_x_n,
            .jn               = jn,
            .i_rb_x_n         = i_rb_x_n,
            .pos_bias         = pos_bias,
            .i_ra_x_t0        = i_ra_x_t0,
            .tangent_mass0    = (kt0 > 1e-12f) ? (1.0f / kt0) : 0.0f,
            .i_rb_x_t0        = i_rb_x_t0,
            .tangent_mass1    = (kt1 > 1e-12f) ? (1.0f / kt1) : 0.0f,
            .i_ra_x_t1        = i_ra_x_t1,
            .jt0              = jt0,
            .i_rb_x_t1        = i_rb_x_t1,
            .jt1              = jt1,
        };
    }

    sv_a->v = va;
    sv_a->w = wa;
    sv_b->v = vb;
    sv_b->w = wb;
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__pack_simd4_sphere(SummaSpitballWorld* const world,
                                                                       const uint32_t            max_color,
                                                                       const uint32_t            max_blks,
                                                                       const float               warm,
                                                                       const float               inv_dt,
                                                                       const float               slop) {
    if (max_blks == 0u)
        return;
    if (max_blks > world->simd_sphere_blk_cap) {
        void* const p = summa_spitball__grow_array(
            world->simd_sphere_blks, &world->simd_sphere_blk_cap, max_blks, 32u, sizeof(SummaSpitballSimd4SphereBlk));
        if (p == nullptr)
            return;
        world->simd_sphere_blks = (SummaSpitballSimd4SphereBlk*)p;
    }
    if (max_blks > world->simd_sphere_meta_cap) {
        void* const p = summa_spitball__grow_array(
            world->simd_sphere_meta, &world->simd_sphere_meta_cap, max_blks, 32u, sizeof(SummaSpitballSimd4Meta));
        if (p == nullptr)
            return;
        world->simd_sphere_meta = (SummaSpitballSimd4Meta*)p;
    }
    SummaSpitballSolverVel* restrict const vels          = world->solver_vels;
    SummaSpitballManifoldEntry* restrict const manifolds = world->manifolds;
    const SummaSpitballSimBody* restrict const bodies    = world->sim_bodies;
    const uint32_t* restrict const heads                 = world->solver_bucket_heads;
    const uint32_t* restrict const man_next              = world->solver_man_next;
    SummaSpitballSimd4SphereBlk* restrict const blks     = world->simd_sphere_blks;
    SummaSpitballSimd4Meta* restrict const metas         = world->simd_sphere_meta;
    const uint32_t dummy_base                            = (uint32_t)world->body_cap;
    const float    rest_th                               = world->config.restitution_threshold;
    size_t         blk_count                             = 0u;
    bool           any_pos                               = false;

    for (uint32_t c = 0u; c <= max_color; c++) {
        uint32_t m_idx = heads[c * 7u];
        while (m_idx != UINT32_MAX) {
            SummaSpitballSimd4SphereBlk* restrict const blk = &blks[blk_count];
            SummaSpitballSimd4Meta* restrict const meta     = &metas[blk_count];
            blk_count++;
            meta->has_pos = 0u;
            uint32_t l    = 0u;
            for (; l < 4u && m_idx != UINT32_MAX; l++) {
                const uint32_t mi                          = m_idx;
                m_idx                                      = man_next[mi];
                const SummaSpitballManifoldEntry* const me = &manifolds[mi];
                const uint32_t                          ia = me->idx_a, ib = me->idx_b;
                const SummaSpitballSimBody *const a = &bodies[ia], *const b = &bodies[ib];
                const float                            ima = a->inv_mass, imb = b->inv_mass;
                const SummaSpitballVec3                n    = me->manifold.normal;
                const SummaSpitballContactPoint* const cp   = &me->manifold.points[0];
                const float                            ra_l = a->shape.as.sphere.radius - 0.5f * cp->depth;
                const float                            rb_l = b->shape.as.sphere.radius - 0.5f * cp->depth;
                const float                            ira  = ra_l * a->local_inv_inertia.cols[0].x;
                const float                            irb  = rb_l * b->local_inv_inertia.cols[0].x;
                const float                            kn = ima + imb, kt = kn + ra_l * ira + rb_l * irb;
                const float                            nm = (kn > 1e-12f) ? (1.0f / kn) : 0.0f;
                const float                            tm = (kt > 1e-12f) ? (1.0f / kt) : 0.0f;
                SummaSpitballSolverVel *const sv_a = &vels[ia], *const sv_b = &vels[ib];
                const float vn       = summa_spitball__v3_dot(summa_spitball__v3_sub(sv_b->v, sv_a->v), n);
                const float rb_bias  = (vn < -rest_th) ? (me->manifold.restitution * vn * nm) : 0.0f;
                const float pen      = cp->depth - slop;
                const float pos_bias = (inv_dt > 0.0f && pen > 0.0f) ? fminf(inv_dt * pen, 10.0f) : 0.0f;
                if (pos_bias > 0.0f) {
                    meta->has_pos = 1u;
                    any_pos       = true;
                }
                float             jn   = 0.0f;
                SummaSpitballVec3 jt_w = {};
                if (warm > 0.0f) {
                    jn   = cp->normal_impulse * warm;
                    jt_w = me->has_sphere_jt
                               ? ((warm == 1.0f) ? me->sphere_jt : summa_spitball__v3_scale(me->sphere_jt, warm))
                               : summa_spitball__v3_add(
                                     summa_spitball__v3_scale(me->manifold.t0, cp->tangent_impulse0 * warm),
                                     summa_spitball__v3_scale(me->manifold.t1, cp->tangent_impulse1 * warm));
                    const SummaSpitballVec3 p_lin  = summa_spitball__v3_add(summa_spitball__v3_scale(n, jn), jt_w);
                    const SummaSpitballVec3 dj_x_n = summa_spitball__v3_cross(jt_w, n);
                    sv_a->v = summa_spitball__v3_sub(sv_a->v, summa_spitball__v3_scale(p_lin, ima));
                    sv_a->w = summa_spitball__v3_add(sv_a->w, summa_spitball__v3_scale(dj_x_n, ira));
                    sv_b->v = summa_spitball__v3_add(sv_b->v, summa_spitball__v3_scale(p_lin, imb));
                    sv_b->w = summa_spitball__v3_add(sv_b->w, summa_spitball__v3_scale(dj_x_n, irb));
                }
                blk->ia[l]        = ia;
                blk->ib[l]        = ib;
                blk->ima[l]       = ima;
                blk->imb[l]       = imb;
                blk->nx[l]        = n.x;
                blk->ny[l]        = n.y;
                blk->nz[l]        = n.z;
                blk->mu[l]        = me->manifold.friction;
                blk->nm[l]        = nm;
                blk->rb_bias[l]   = rb_bias;
                blk->jn[l]        = jn;
                blk->ra_len[l]    = ra_l;
                blk->rb_len[l]    = rb_l;
                blk->ira[l]       = ira;
                blk->irb[l]       = irb;
                blk->tm[l]        = tm;
                blk->jtx[l]       = jt_w.x;
                blk->jty[l]       = jt_w.y;
                blk->jtz[l]       = jt_w.z;
                meta->pos_bias[l] = pos_bias;
                meta->man_idx[l]  = mi;
                meta->pt_cnt[l]   = 0u;
            }
            for (; l < 4u; l++) {
                blk->ia[l]        = dummy_base + l;
                blk->ib[l]        = dummy_base + l;
                blk->ima[l]       = 0.0f;
                blk->imb[l]       = 0.0f;
                blk->nx[l]        = 0.0f;
                blk->ny[l]        = 0.0f;
                blk->nz[l]        = 0.0f;
                blk->mu[l]        = 0.0f;
                blk->nm[l]        = 0.0f;
                blk->rb_bias[l]   = 0.0f;
                blk->jn[l]        = 0.0f;
                blk->ra_len[l]    = 0.0f;
                blk->rb_len[l]    = 0.0f;
                blk->ira[l]       = 0.0f;
                blk->irb[l]       = 0.0f;
                blk->tm[l]        = 0.0f;
                blk->jtx[l]       = 0.0f;
                blk->jty[l]       = 0.0f;
                blk->jtz[l]       = 0.0f;
                meta->pos_bias[l] = 0.0f;
                meta->man_idx[l]  = UINT32_MAX;
                meta->pt_cnt[l]   = 0u;
            }
        }
    }
    world->simd_sphere_blk_count = blk_count;
    if (any_pos)
        world->solver_has_pos_error = true;
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__pack_simd4_sphere_static(SummaSpitballWorld* const world,
                                                                              const uint32_t            max_color,
                                                                              const uint32_t            max_blks,
                                                                              const float               warm,
                                                                              const float               inv_dt,
                                                                              const float               slop) {
    if (max_blks == 0u)
        return;
    if (max_blks > world->simd_sphere_st_blk_cap) {
        void* const p = summa_spitball__grow_array(world->simd_sphere_st_blks,
                                                   &world->simd_sphere_st_blk_cap,
                                                   max_blks,
                                                   32u,
                                                   sizeof(SummaSpitballSimd4SphereStaticBlk));
        if (p == nullptr)
            return;
        world->simd_sphere_st_blks = (SummaSpitballSimd4SphereStaticBlk*)p;
    }
    if (max_blks > world->simd_sphere_st_meta_cap) {
        void* const p = summa_spitball__grow_array(world->simd_sphere_st_meta,
                                                   &world->simd_sphere_st_meta_cap,
                                                   max_blks,
                                                   32u,
                                                   sizeof(SummaSpitballSimd4Meta));
        if (p == nullptr)
            return;
        world->simd_sphere_st_meta = (SummaSpitballSimd4Meta*)p;
    }
    SummaSpitballSolverVel* restrict const vels            = world->solver_vels;
    SummaSpitballManifoldEntry* restrict const manifolds   = world->manifolds;
    const SummaSpitballSimBody* restrict const bodies      = world->sim_bodies;
    const uint32_t* restrict const heads                   = world->solver_bucket_heads;
    const uint32_t* restrict const man_next                = world->solver_man_next;
    SummaSpitballSimd4SphereStaticBlk* restrict const blks = world->simd_sphere_st_blks;
    SummaSpitballSimd4Meta* restrict const metas           = world->simd_sphere_st_meta;
    const uint32_t dummy_base                              = (uint32_t)world->body_cap;
    const float    rest_th                                 = world->config.restitution_threshold;
    size_t         blk_count                               = 0u;
    bool           any_pos                                 = false;

    for (uint32_t c = 0u; c <= max_color; c++) {
        uint32_t sm_idx = heads[c * 7u + 1u];
        while (sm_idx != UINT32_MAX) {
            SummaSpitballSimd4SphereStaticBlk* restrict const blk = &blks[blk_count];
            SummaSpitballSimd4Meta* restrict const meta           = &metas[blk_count];
            blk_count++;
            meta->has_pos = 0u;
            uint32_t l    = 0u;
            for (; l < 4u && sm_idx != UINT32_MAX; l++) {
                const uint32_t mi                          = sm_idx;
                sm_idx                                     = man_next[mi];
                const SummaSpitballManifoldEntry* const me = &manifolds[mi];
                const SummaSpitballSimBody *const a = &bodies[me->idx_a], *const b = &bodies[me->idx_b];
                const bool     flipped                  = !(a->type == SUMMA_SPITBALL_BODY_DYNAMIC && !a->is_sleeping);
                const uint32_t dyn_idx                  = flipped ? me->idx_b : me->idx_a;
                const SummaSpitballSimBody* const dyn_b = flipped ? b : a;
                const SummaSpitballVec3           n_eff =
                    flipped ? summa_spitball__v3_neg(me->manifold.normal) : me->manifold.normal;
                const SummaSpitballContactPoint* const cp = &me->manifold.points[0];
                const float ima = dyn_b->inv_mass, ra_l = dyn_b->shape.as.sphere.radius - 0.5f * cp->depth;
                const float ira = ra_l * dyn_b->local_inv_inertia.cols[0].x, kt = ima + ra_l * ira;
                const float nm = (ima > 1e-12f) ? (1.0f / ima) : 0.0f, tm = (kt > 1e-12f) ? (1.0f / kt) : 0.0f;
                SummaSpitballSolverVel* const sv      = &vels[dyn_idx];
                const float                   vn      = -summa_spitball__v3_dot(sv->v, n_eff);
                const float                   rb_bias = (vn < -rest_th) ? (me->manifold.restitution * vn * nm) : 0.0f;
                const float                   pen     = cp->depth - slop;
                const float pos_bias = (inv_dt > 0.0f && pen > 0.0f) ? fminf(inv_dt * pen, 10.0f) : 0.0f;
                if (pos_bias > 0.0f) {
                    meta->has_pos = 1u;
                    any_pos       = true;
                }
                float             jn    = 0.0f;
                SummaSpitballVec3 j_eff = {};
                if (warm > 0.0f) {
                    jn = cp->normal_impulse * warm;
                    const SummaSpitballVec3 jt_w =
                        me->has_sphere_jt
                            ? ((warm == 1.0f) ? me->sphere_jt : summa_spitball__v3_scale(me->sphere_jt, warm))
                            : summa_spitball__v3_add(
                                  summa_spitball__v3_scale(me->manifold.t0, cp->tangent_impulse0 * warm),
                                  summa_spitball__v3_scale(me->manifold.t1, cp->tangent_impulse1 * warm));
                    j_eff                         = flipped ? summa_spitball__v3_neg(jt_w) : jt_w;
                    const SummaSpitballVec3 p_lin = summa_spitball__v3_add(summa_spitball__v3_scale(n_eff, jn), j_eff);
                    const SummaSpitballVec3 dj_x_n = summa_spitball__v3_cross(j_eff, n_eff);
                    sv->v = summa_spitball__v3_sub(sv->v, summa_spitball__v3_scale(p_lin, ima));
                    sv->w = summa_spitball__v3_add(sv->w, summa_spitball__v3_scale(dj_x_n, ira));
                }
                blk->ia[l]        = dyn_idx;
                blk->ima[l]       = ima;
                blk->nx[l]        = n_eff.x;
                blk->ny[l]        = n_eff.y;
                blk->nz[l]        = n_eff.z;
                blk->mu[l]        = me->manifold.friction;
                blk->nm[l]        = nm;
                blk->rb_bias[l]   = rb_bias;
                blk->jn[l]        = jn;
                blk->ra_len[l]    = ra_l;
                blk->ira[l]       = ira;
                blk->tm[l]        = tm;
                blk->jtx[l]       = j_eff.x;
                blk->jty[l]       = j_eff.y;
                blk->jtz[l]       = j_eff.z;
                meta->pos_bias[l] = pos_bias;
                meta->man_idx[l]  = mi;
                meta->pt_cnt[l]   = flipped ? 1u : 0u;
            }
            for (; l < 4u; l++) {
                blk->ia[l]        = dummy_base + l;
                blk->ima[l]       = 0.0f;
                blk->nx[l]        = 0.0f;
                blk->ny[l]        = 0.0f;
                blk->nz[l]        = 0.0f;
                blk->mu[l]        = 0.0f;
                blk->nm[l]        = 0.0f;
                blk->rb_bias[l]   = 0.0f;
                blk->jn[l]        = 0.0f;
                blk->ra_len[l]    = 0.0f;
                blk->ira[l]       = 0.0f;
                blk->tm[l]        = 0.0f;
                blk->jtx[l]       = 0.0f;
                blk->jty[l]       = 0.0f;
                blk->jtz[l]       = 0.0f;
                meta->pos_bias[l] = 0.0f;
                meta->man_idx[l]  = UINT32_MAX;
                meta->pt_cnt[l]   = 0u;
            }
        }
    }
    world->simd_sphere_st_blk_count = blk_count;
    if (any_pos)
        world->solver_has_pos_error = true;
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__pack_simd4_gen1(SummaSpitballWorld* const world,
                                                                     const uint32_t            max_color,
                                                                     const uint32_t            max_blks,
                                                                     const float               warm,
                                                                     const float               inv_dt,
                                                                     const float               slop) {
    if (max_blks == 0u)
        return;
    if (max_blks > world->simd_gen1_blk_cap) {
        void* const p = summa_spitball__grow_array(
            world->simd_gen1_blks, &world->simd_gen1_blk_cap, max_blks, 32u, sizeof(SummaSpitballSimd4Gen1Blk));
        if (p == nullptr)
            return;
        world->simd_gen1_blks = (SummaSpitballSimd4Gen1Blk*)p;
    }
    if (max_blks > world->simd_gen1_meta_cap) {
        void* const p = summa_spitball__grow_array(
            world->simd_gen1_meta, &world->simd_gen1_meta_cap, max_blks, 32u, sizeof(SummaSpitballSimd4Meta));
        if (p == nullptr)
            return;
        world->simd_gen1_meta = (SummaSpitballSimd4Meta*)p;
    }
    SummaSpitballSolverVel* restrict const vels          = world->solver_vels;
    SummaSpitballManifoldEntry* restrict const manifolds = world->manifolds;
    const SummaSpitballSimBody* restrict const bodies    = world->sim_bodies;
    const uint32_t* restrict const heads                 = world->solver_bucket_heads;
    const uint32_t* restrict const man_next              = world->solver_man_next;
    SummaSpitballSimd4Gen1Blk* restrict const blks       = world->simd_gen1_blks;
    SummaSpitballSimd4Meta* restrict const metas         = world->simd_gen1_meta;
    const uint32_t dummy_base                            = (uint32_t)world->body_cap;
    const float    rest_th                               = world->config.restitution_threshold;
    size_t         blk_count                             = 0u;
    bool           any_pos                               = false;

    for (uint32_t c = 0u; c <= max_color; c++) {
        uint32_t g1_idx = heads[c * 7u + 2u];
        while (g1_idx != UINT32_MAX) {
            SummaSpitballSimd4Gen1Blk* restrict const blk = &blks[blk_count];
            SummaSpitballSimd4Meta* restrict const meta   = &metas[blk_count];
            blk_count++;
            meta->has_pos = 0u;
            uint32_t l    = 0u;
            for (; l < 4u && g1_idx != UINT32_MAX; l++) {
                const uint32_t mi                          = g1_idx;
                g1_idx                                     = man_next[mi];
                const SummaSpitballManifoldEntry* const me = &manifolds[mi];
                const uint32_t                          ia = me->idx_a, ib = me->idx_b;
                const SummaSpitballSimBody *const a = &bodies[ia], *const b = &bodies[ib];
                const float             ima = a->inv_mass, imb = b->inv_mass, k_lin = ima + imb;
                const SummaSpitballVec3 n  = me->manifold.normal;
                SummaSpitballVec3       t0 = me->manifold.t0, t1 = me->manifold.t1;
                if (me->has_sphere_jt)
                    summa_spitball__orthonormal_basis(n, &t0, &t1);
                SummaSpitballSolverVel *const sv_a = &vels[ia], *const sv_b = &vels[ib];
                const SummaSpitballVec3                va = sv_a->v, wa = sv_a->w, vb = sv_b->v, wb = sv_b->w;
                const SummaSpitballContactPoint* const cp = &me->manifold.points[0];
                const SummaSpitballVec3                mid =
                    summa_spitball__v3_scale(summa_spitball__v3_add(cp->world_point_a, cp->world_point_b), 0.5f);
                const SummaSpitballVec3 ra  = summa_spitball__v3_sub(mid, a->transform.position);
                const SummaSpitballVec3 rb  = summa_spitball__v3_sub(mid, b->transform.position);
                const SummaSpitballVec3 j_a = summa_spitball__v3_cross(ra, n), j_b = summa_spitball__v3_cross(rb, n);
                const SummaSpitballVec3 i_a = summa_spitball__apply_world_inv_inertia(a, j_a);
                const SummaSpitballVec3 i_b = summa_spitball__apply_world_inv_inertia(b, j_b);
                const float kn       = k_lin + summa_spitball__v3_dot(j_a, i_a) + summa_spitball__v3_dot(j_b, i_b);
                const float nm       = (kn > 1e-12f) ? (1.0f / kn) : 0.0f;
                const float vn       = summa_spitball__v3_dot(summa_spitball__v3_sub(vb, va), n) +
                                       summa_spitball__v3_dot(wb, j_b) - summa_spitball__v3_dot(wa, j_a);
                const float rb_nm    = (vn < -rest_th) ? (me->manifold.restitution * vn * nm) : 0.0f;
                const float pen      = cp->depth - slop;
                const float pos_bias = (inv_dt > 0.0f && pen > 0.0f) ? fminf(inv_dt * pen, 10.0f) : 0.0f;
                if (pos_bias > 0.0f) {
                    meta->has_pos = 1u;
                    any_pos       = true;
                }
                const SummaSpitballVec3 t0_ja = summa_spitball__v3_cross(ra, t0),
                                        t0_jb = summa_spitball__v3_cross(rb, t0);
                const SummaSpitballVec3 t0_ia = summa_spitball__apply_world_inv_inertia(a, t0_ja);
                const SummaSpitballVec3 t0_ib = summa_spitball__apply_world_inv_inertia(b, t0_jb);
                const SummaSpitballVec3 t1_ja = summa_spitball__v3_cross(ra, t1),
                                        t1_jb = summa_spitball__v3_cross(rb, t1);
                const SummaSpitballVec3 t1_ia = summa_spitball__apply_world_inv_inertia(a, t1_ja);
                const SummaSpitballVec3 t1_ib = summa_spitball__apply_world_inv_inertia(b, t1_jb);
                const float kt0 = k_lin + summa_spitball__v3_dot(t0_ja, t0_ia) + summa_spitball__v3_dot(t0_jb, t0_ib);
                const float kt1 = k_lin + summa_spitball__v3_dot(t1_ja, t1_ia) + summa_spitball__v3_dot(t1_jb, t1_ib);
                float       jn = 0.0f, jt0 = 0.0f, jt1 = 0.0f;
                if (warm > 0.0f) {
                    jn = cp->normal_impulse * warm;
                    jt0 =
                        (me->has_sphere_jt ? summa_spitball__v3_dot(me->sphere_jt, t0) : cp->tangent_impulse0) * warm;
                    jt1 =
                        (me->has_sphere_jt ? summa_spitball__v3_dot(me->sphere_jt, t1) : cp->tangent_impulse1) * warm;
                    const SummaSpitballVec3 p_lin = summa_spitball__v3(n.x * jn + t0.x * jt0 + t1.x * jt1,
                                                                       n.y * jn + t0.y * jt0 + t1.y * jt1,
                                                                       n.z * jn + t0.z * jt0 + t1.z * jt1);
                    sv_a->v                       = summa_spitball__v3_sub(va, summa_spitball__v3_scale(p_lin, ima));
                    sv_a->w                       = summa_spitball__v3_sub(
                        wa,
                        summa_spitball__v3_add(summa_spitball__v3_scale(i_a, jn),
                                               summa_spitball__v3_add(summa_spitball__v3_scale(t0_ia, jt0),
                                                                      summa_spitball__v3_scale(t1_ia, jt1))));
                    sv_b->v = summa_spitball__v3_add(vb, summa_spitball__v3_scale(p_lin, imb));
                    sv_b->w = summa_spitball__v3_add(
                        wb,
                        summa_spitball__v3_add(summa_spitball__v3_scale(i_b, jn),
                                               summa_spitball__v3_add(summa_spitball__v3_scale(t0_ib, jt0),
                                                                      summa_spitball__v3_scale(t1_ib, jt1))));
                }
                blk->ia[l]        = ia;
                blk->ib[l]        = ib;
                blk->ima[l]       = ima;
                blk->imb[l]       = imb;
                blk->mu[l]        = me->manifold.friction;
                blk->nx[l]        = n.x;
                blk->ny[l]        = n.y;
                blk->nz[l]        = n.z;
                blk->t0x[l]       = t0.x;
                blk->t0y[l]       = t0.y;
                blk->t0z[l]       = t0.z;
                blk->t1x[l]       = t1.x;
                blk->t1y[l]       = t1.y;
                blk->t1z[l]       = t1.z;
                blk->j_ax[l]      = j_a.x;
                blk->j_ay[l]      = j_a.y;
                blk->j_az[l]      = j_a.z;
                blk->j_bx[l]      = j_b.x;
                blk->j_by[l]      = j_b.y;
                blk->j_bz[l]      = j_b.z;
                blk->i_ax[l]      = i_a.x;
                blk->i_ay[l]      = i_a.y;
                blk->i_az[l]      = i_a.z;
                blk->i_bx[l]      = i_b.x;
                blk->i_by[l]      = i_b.y;
                blk->i_bz[l]      = i_b.z;
                blk->nm[l]        = nm;
                blk->rb_bias[l]   = rb_nm;
                blk->jn[l]        = jn;
                blk->rax[l]       = ra.x;
                blk->ray[l]       = ra.y;
                blk->raz[l]       = ra.z;
                blk->rbx[l]       = rb.x;
                blk->rby[l]       = rb.y;
                blk->rbz[l]       = rb.z;
                blk->t0_iax[l]    = t0_ia.x;
                blk->t0_iay[l]    = t0_ia.y;
                blk->t0_iaz[l]    = t0_ia.z;
                blk->t0_ibx[l]    = t0_ib.x;
                blk->t0_iby[l]    = t0_ib.y;
                blk->t0_ibz[l]    = t0_ib.z;
                blk->t1_iax[l]    = t1_ia.x;
                blk->t1_iay[l]    = t1_ia.y;
                blk->t1_iaz[l]    = t1_ia.z;
                blk->t1_ibx[l]    = t1_ib.x;
                blk->t1_iby[l]    = t1_ib.y;
                blk->t1_ibz[l]    = t1_ib.z;
                blk->tm0[l]       = (kt0 > 1e-12f) ? (1.0f / kt0) : 0.0f;
                blk->tm1[l]       = (kt1 > 1e-12f) ? (1.0f / kt1) : 0.0f;
                blk->jt0[l]       = jt0;
                blk->jt1[l]       = jt1;
                meta->pos_bias[l] = pos_bias;
                meta->man_idx[l]  = mi;
                meta->pt_cnt[l]   = 1u;
            }
            for (; l < 4u; l++) {
                blk->ia[l]        = dummy_base + l;
                blk->ib[l]        = dummy_base + l;
                blk->ima[l]       = 0.0f;
                blk->imb[l]       = 0.0f;
                blk->mu[l]        = 0.0f;
                blk->nx[l]        = 0.0f;
                blk->ny[l]        = 0.0f;
                blk->nz[l]        = 0.0f;
                blk->t0x[l]       = 0.0f;
                blk->t0y[l]       = 0.0f;
                blk->t0z[l]       = 0.0f;
                blk->t1x[l]       = 0.0f;
                blk->t1y[l]       = 0.0f;
                blk->t1z[l]       = 0.0f;
                blk->j_ax[l]      = 0.0f;
                blk->j_ay[l]      = 0.0f;
                blk->j_az[l]      = 0.0f;
                blk->j_bx[l]      = 0.0f;
                blk->j_by[l]      = 0.0f;
                blk->j_bz[l]      = 0.0f;
                blk->i_ax[l]      = 0.0f;
                blk->i_ay[l]      = 0.0f;
                blk->i_az[l]      = 0.0f;
                blk->i_bx[l]      = 0.0f;
                blk->i_by[l]      = 0.0f;
                blk->i_bz[l]      = 0.0f;
                blk->nm[l]        = 0.0f;
                blk->rb_bias[l]   = 0.0f;
                blk->jn[l]        = 0.0f;
                blk->rax[l]       = 0.0f;
                blk->ray[l]       = 0.0f;
                blk->raz[l]       = 0.0f;
                blk->rbx[l]       = 0.0f;
                blk->rby[l]       = 0.0f;
                blk->rbz[l]       = 0.0f;
                blk->t0_iax[l]    = 0.0f;
                blk->t0_iay[l]    = 0.0f;
                blk->t0_iaz[l]    = 0.0f;
                blk->t0_ibx[l]    = 0.0f;
                blk->t0_iby[l]    = 0.0f;
                blk->t0_ibz[l]    = 0.0f;
                blk->t1_iax[l]    = 0.0f;
                blk->t1_iay[l]    = 0.0f;
                blk->t1_iaz[l]    = 0.0f;
                blk->t1_ibx[l]    = 0.0f;
                blk->t1_iby[l]    = 0.0f;
                blk->t1_ibz[l]    = 0.0f;
                blk->tm0[l]       = 0.0f;
                blk->tm1[l]       = 0.0f;
                blk->jt0[l]       = 0.0f;
                blk->jt1[l]       = 0.0f;
                meta->pos_bias[l] = 0.0f;
                meta->man_idx[l]  = UINT32_MAX;
                meta->pt_cnt[l]   = 0u;
            }
        }
    }
    world->simd_gen1_blk_count = blk_count;
    if (any_pos)
        world->solver_has_pos_error = true;
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__pack_simd4_gen_static(SummaSpitballWorld* const world,
                                                                           const uint32_t            max_color,
                                                                           const uint32_t            max_blks,
                                                                           const float               warm,
                                                                           const float               inv_dt,
                                                                           const float               slop) {
    if (max_blks == 0u)
        return;
    const size_t max_pts = (size_t)max_blks * SUMMA_SPITBALL_MAX_MANIFOLD_POINTS;
    if (max_blks > world->simd_gen_st_blk_cap) {
        void* const p = summa_spitball__grow_array(world->simd_gen_st_blks,
                                                   &world->simd_gen_st_blk_cap,
                                                   max_blks,
                                                   32u,
                                                   sizeof(SummaSpitballSimd4GenStaticBlk));
        if (p == nullptr)
            return;
        world->simd_gen_st_blks = (SummaSpitballSimd4GenStaticBlk*)p;
    }
    if (max_blks > world->simd_gen_st_meta_cap) {
        void* const p = summa_spitball__grow_array(
            world->simd_gen_st_meta, &world->simd_gen_st_meta_cap, max_blks, 32u, sizeof(SummaSpitballSimd4Meta));
        if (p == nullptr)
            return;
        world->simd_gen_st_meta = (SummaSpitballSimd4Meta*)p;
    }
    if (max_pts > world->simd_gen_st_pt_cap) {
        void* const p = summa_spitball__grow_array(
            world->simd_gen_st_pts, &world->simd_gen_st_pt_cap, max_pts, 64u, sizeof(SummaSpitballSimd4NormPtStatic));
        if (p == nullptr)
            return;
        world->simd_gen_st_pts = (SummaSpitballSimd4NormPtStatic*)p;
    }
    if (max_pts > world->simd_gen_st_pos_bias_cap) {
        void* const p = summa_spitball__grow_array(world->simd_gen_st_pos_bias,
                                                   &world->simd_gen_st_pos_bias_cap,
                                                   max_pts,
                                                   64u,
                                                   sizeof(SummaSpitballSimd4Float4));
        if (p == nullptr)
            return;
        world->simd_gen_st_pos_bias = (SummaSpitballSimd4Float4*)p;
    }
    SummaSpitballSolverVel* restrict const vels            = world->solver_vels;
    SummaSpitballManifoldEntry* restrict const manifolds   = world->manifolds;
    const SummaSpitballSimBody* restrict const bodies      = world->sim_bodies;
    const uint32_t* restrict const heads                   = world->solver_bucket_heads;
    const uint32_t* restrict const man_next                = world->solver_man_next;
    SummaSpitballSimd4GenStaticBlk* restrict const blks    = world->simd_gen_st_blks;
    SummaSpitballSimd4Meta* restrict const metas           = world->simd_gen_st_meta;
    SummaSpitballSimd4NormPtStatic* restrict const all_pts = world->simd_gen_st_pts;
    SummaSpitballSimd4Float4* restrict const all_pb        = world->simd_gen_st_pos_bias;
    const uint32_t dummy_base                              = (uint32_t)world->body_cap;
    const float    rest_th                                 = world->config.restitution_threshold;
    size_t         blk_count = 0u, pt_count = 0u;
    bool           any_pos = false;

    for (uint32_t c = 0u; c <= max_color; c++) {
        uint32_t gs_idx = heads[c * 7u + 6u];
        while (gs_idx != UINT32_MAX) {
            uint32_t l0 = UINT32_MAX, l1 = UINT32_MAX, l2 = UINT32_MAX, l3 = UINT32_MAX;
            uint32_t cnt = 0u, max_pc = 0u;
            uint32_t cur = gs_idx;
            if (cur != UINT32_MAX) {
                l0           = cur;
                uint32_t lpc = manifolds[cur].manifold.point_count;
                if (lpc > max_pc)
                    max_pc = lpc;
                cur = man_next[cur];
                cnt = 1u;
            }
            if (cur != UINT32_MAX) {
                l1           = cur;
                uint32_t lpc = manifolds[cur].manifold.point_count;
                if (lpc > max_pc)
                    max_pc = lpc;
                cur = man_next[cur];
                cnt = 2u;
            }
            if (cur != UINT32_MAX) {
                l2           = cur;
                uint32_t lpc = manifolds[cur].manifold.point_count;
                if (lpc > max_pc)
                    max_pc = lpc;
                cur = man_next[cur];
                cnt = 3u;
            }
            if (cur != UINT32_MAX) {
                l3           = cur;
                uint32_t lpc = manifolds[cur].manifold.point_count;
                if (lpc > max_pc)
                    max_pc = lpc;
                cur = man_next[cur];
                cnt = 4u;
            }
            gs_idx                                             = cur;
            SummaSpitballSimd4GenStaticBlk* restrict const blk = &blks[blk_count];
            SummaSpitballSimd4Meta* restrict const meta        = &metas[blk_count];
            SummaSpitballSimd4NormPtStatic* restrict const pts = &all_pts[pt_count];
            SummaSpitballSimd4Float4* restrict const pb_a      = &all_pb[pt_count];
            blk->pt_off                                        = (uint32_t)pt_count;
            blk->pt_cnt                                        = max_pc;
            blk->has_pos                                       = 0u;
            blk->_pad                                          = 0u;
            meta->has_pos                                      = 0u;
            blk_count++;
            pt_count += max_pc;
            for (uint32_t l = 0u; l < cnt; l++) {
                const uint32_t                          mi = (l == 0u) ? l0 : ((l == 1u) ? l1 : ((l == 2u) ? l2 : l3));
                const SummaSpitballManifoldEntry* const me = &manifolds[mi];
                const SummaSpitballSimBody *const a = &bodies[me->idx_a], *const b = &bodies[me->idx_b];
                const bool     flipped                = !(a->type == SUMMA_SPITBALL_BODY_DYNAMIC && !a->is_sleeping);
                const uint32_t dyn_idx                = flipped ? me->idx_b : me->idx_a;
                const SummaSpitballSimBody* const db  = flipped ? b : a;
                const float                       ima = db->inv_mass;
                const SummaSpitballVec3           n =
                    flipped ? summa_spitball__v3_neg(me->manifold.normal) : me->manifold.normal;
                SummaSpitballVec3 t0 = me->manifold.t0, t1 = me->manifold.t1;
                if (me->has_sphere_jt)
                    summa_spitball__orthonormal_basis(n, &t0, &t1);
                if (flipped) {
                    t0 = summa_spitball__v3_neg(t0);
                    t1 = summa_spitball__v3_neg(t1);
                }
                const uint32_t lpc                = me->manifold.point_count;
                const float    inv_pc             = 1.0f / (float)lpc;
                blk->ia[l]                        = dyn_idx;
                blk->ima[l]                       = ima;
                blk->mu[l]                        = me->manifold.friction;
                blk->nx[l]                        = n.x;
                blk->ny[l]                        = n.y;
                blk->nz[l]                        = n.z;
                blk->t0x[l]                       = t0.x;
                blk->t0y[l]                       = t0.y;
                blk->t0z[l]                       = t0.z;
                blk->t1x[l]                       = t1.x;
                blk->t1y[l]                       = t1.y;
                blk->t1z[l]                       = t1.z;
                meta->man_idx[l]                  = mi;
                meta->pt_cnt[l]                   = (uint8_t)((lpc & 0x0Fu) | (flipped ? 0x80u : 0u));
                SummaSpitballSolverVel* const sv  = &vels[dyn_idx];
                const SummaSpitballVec3       va0 = sv->v, wa0 = sv->w;
                SummaSpitballVec3             va = va0, wa = wa0, ra_sum = {};
                float                         ra_sq = 0.0f, jn_sum = 0.0f, warm_jt0 = 0.0f, warm_jt1 = 0.0f;
                const float                   rest   = me->manifold.restitution;
                const SummaSpitballVec3       pos_db = db->transform.position;
                for (uint32_t p = 0u; p < lpc; p++) {
                    const SummaSpitballContactPoint* const cp = &me->manifold.points[p];
                    const SummaSpitballVec3                mid =
                        summa_spitball__v3_scale(summa_spitball__v3_add(cp->world_point_a, cp->world_point_b), 0.5f);
                    const SummaSpitballVec3 ra = summa_spitball__v3_sub(mid, pos_db);
                    ra_sum                     = summa_spitball__v3_add(ra_sum, ra);
                    ra_sq += summa_spitball__v3_len_sq(ra);
                    const SummaSpitballVec3 j_a = summa_spitball__v3_cross(ra, n),
                                            i_a = summa_spitball__apply_world_inv_inertia(db, j_a);
                    const float kn = ima + summa_spitball__v3_dot(j_a, i_a), nm = (kn > 1e-12f) ? (1.0f / kn) : 0.0f;
                    const float vn       = -(summa_spitball__v3_dot(va0, n) + summa_spitball__v3_dot(wa0, j_a));
                    const float rb_nm    = (vn < -rest_th) ? (rest * vn * nm) : 0.0f;
                    const float pen      = cp->depth - slop,
                                pos_bias = (inv_dt > 0.0f && pen > 0.0f) ? fminf(inv_dt * pen, 10.0f) : 0.0f;
                    if (pos_bias > 0.0f) {
                        blk->has_pos = 1u;
                        any_pos      = true;
                    }
                    float jn = 0.0f;
                    if (warm > 0.0f) {
                        jn = cp->normal_impulse * warm;
                        jn_sum += jn;
                        warm_jt0 += (me->has_sphere_jt ? summa_spitball__v3_dot(me->sphere_jt, me->manifold.t0)
                                                       : cp->tangent_impulse0) *
                                    warm;
                        warm_jt1 += (me->has_sphere_jt ? summa_spitball__v3_dot(me->sphere_jt, me->manifold.t1)
                                                       : cp->tangent_impulse1) *
                                    warm;
                        wa = summa_spitball__v3_sub(wa, summa_spitball__v3_scale(i_a, jn));
                    }
                    pts[p].j_ax[l]    = j_a.x;
                    pts[p].j_ay[l]    = j_a.y;
                    pts[p].j_az[l]    = j_a.z;
                    pts[p].i_ax[l]    = i_a.x;
                    pts[p].i_ay[l]    = i_a.y;
                    pts[p].i_az[l]    = i_a.z;
                    pts[p].nm[l]      = nm;
                    pts[p].rb_bias[l] = rb_nm;
                    pts[p].jn[l]      = jn;
                    pb_a[p].v[l]      = pos_bias;
                }
                if (jn_sum != 0.0f)
                    va = summa_spitball__v3_sub(va, summa_spitball__v3_scale(n, ima * jn_sum));
                for (uint32_t p = lpc; p < max_pc; p++) {
                    pts[p].j_ax[l]    = 0.0f;
                    pts[p].j_ay[l]    = 0.0f;
                    pts[p].j_az[l]    = 0.0f;
                    pts[p].i_ax[l]    = 0.0f;
                    pts[p].i_ay[l]    = 0.0f;
                    pts[p].i_az[l]    = 0.0f;
                    pts[p].nm[l]      = 0.0f;
                    pts[p].rb_bias[l] = 0.0f;
                    pts[p].jn[l]      = 0.0f;
                    pb_a[p].v[l]      = 0.0f;
                }
                const SummaSpitballVec3 ra_c  = summa_spitball__v3_scale(ra_sum, inv_pc);
                const SummaSpitballVec3 t0_ja = summa_spitball__v3_cross(ra_c, t0),
                                        t0_ia = summa_spitball__apply_world_inv_inertia(db, t0_ja);
                const SummaSpitballVec3 t1_ja = summa_spitball__v3_cross(ra_c, t1),
                                        t1_ia = summa_spitball__apply_world_inv_inertia(db, t1_ja);
                const float             kt0   = ima + summa_spitball__v3_dot(t0_ja, t0_ia),
                                        kt1   = ima + summa_spitball__v3_dot(t1_ja, t1_ia);
                blk->rax[l]                   = ra_c.x;
                blk->ray[l]                   = ra_c.y;
                blk->raz[l]                   = ra_c.z;
                blk->t0_iax[l]                = t0_ia.x;
                blk->t0_iay[l]                = t0_ia.y;
                blk->t0_iaz[l]                = t0_ia.z;
                blk->t1_iax[l]                = t1_ia.x;
                blk->t1_iay[l]                = t1_ia.y;
                blk->t1_iaz[l]                = t1_ia.z;
                blk->tm0[l]                   = (kt0 > 1e-12f) ? (1.0f / kt0) : 0.0f;
                blk->tm1[l]                   = (kt1 > 1e-12f) ? (1.0f / kt1) : 0.0f;
                blk->jt0[l]                   = warm_jt0;
                blk->jt1[l]                   = warm_jt1;
                if (warm > 0.0f && (warm_jt0 != 0.0f || warm_jt1 != 0.0f)) {
                    const SummaSpitballVec3 p_tang = summa_spitball__v3_add(summa_spitball__v3_scale(t0, warm_jt0),
                                                                            summa_spitball__v3_scale(t1, warm_jt1));
                    va                             = summa_spitball__v3_sub(va, summa_spitball__v3_scale(p_tang, ima));
                    wa = summa_spitball__v3_sub(wa,
                                                summa_spitball__v3_add(summa_spitball__v3_scale(t0_ia, warm_jt0),
                                                                       summa_spitball__v3_scale(t1_ia, warm_jt1)));
                }
                if (lpc >= 2u) {
                    const float twist_r = sqrtf(fmaxf(ra_sq * inv_pc - summa_spitball__v3_len_sq(ra_c), 0.0f));
                    const SummaSpitballVec3 ia_n = summa_spitball__apply_world_inv_inertia(db, n);
                    const float k_tw             = summa_spitball__v3_dot(n, ia_n),
                                j_tw =
                                    (warm > 0.0f) ? ((flipped ? -me->twist_impulse : me->twist_impulse) * warm) : 0.0f;
                    blk->twist_r[l] = twist_r;
                    blk->twist_m[l] = (k_tw > 1e-12f) ? (1.0f / k_tw) : 0.0f;
                    blk->j_twist[l] = j_tw;
                    blk->tw_iax[l]  = ia_n.x;
                    blk->tw_iay[l]  = ia_n.y;
                    blk->tw_iaz[l]  = ia_n.z;
                    if (j_tw != 0.0f)
                        wa = summa_spitball__v3_sub(wa, summa_spitball__v3_scale(ia_n, j_tw));
                } else {
                    blk->twist_r[l] = 0.0f;
                    blk->twist_m[l] = 0.0f;
                    blk->j_twist[l] = 0.0f;
                    blk->tw_iax[l]  = 0.0f;
                    blk->tw_iay[l]  = 0.0f;
                    blk->tw_iaz[l]  = 0.0f;
                }
                sv->v = va;
                sv->w = wa;
            }
            for (uint32_t l = cnt; l < 4u; l++) {
                blk->ia[l]       = dummy_base + l;
                blk->ima[l]      = 0.0f;
                blk->mu[l]       = 0.0f;
                blk->nx[l]       = 0.0f;
                blk->ny[l]       = 0.0f;
                blk->nz[l]       = 0.0f;
                blk->t0x[l]      = 0.0f;
                blk->t0y[l]      = 0.0f;
                blk->t0z[l]      = 0.0f;
                blk->t1x[l]      = 0.0f;
                blk->t1y[l]      = 0.0f;
                blk->t1z[l]      = 0.0f;
                blk->rax[l]      = 0.0f;
                blk->ray[l]      = 0.0f;
                blk->raz[l]      = 0.0f;
                blk->t0_iax[l]   = 0.0f;
                blk->t0_iay[l]   = 0.0f;
                blk->t0_iaz[l]   = 0.0f;
                blk->t1_iax[l]   = 0.0f;
                blk->t1_iay[l]   = 0.0f;
                blk->t1_iaz[l]   = 0.0f;
                blk->tm0[l]      = 0.0f;
                blk->tm1[l]      = 0.0f;
                blk->jt0[l]      = 0.0f;
                blk->jt1[l]      = 0.0f;
                blk->twist_r[l]  = 0.0f;
                blk->twist_m[l]  = 0.0f;
                blk->j_twist[l]  = 0.0f;
                blk->tw_iax[l]   = 0.0f;
                blk->tw_iay[l]   = 0.0f;
                blk->tw_iaz[l]   = 0.0f;
                meta->man_idx[l] = UINT32_MAX;
                meta->pt_cnt[l]  = 0u;
                for (uint32_t p = 0u; p < max_pc; p++) {
                    pts[p].j_ax[l]    = 0.0f;
                    pts[p].j_ay[l]    = 0.0f;
                    pts[p].j_az[l]    = 0.0f;
                    pts[p].i_ax[l]    = 0.0f;
                    pts[p].i_ay[l]    = 0.0f;
                    pts[p].i_az[l]    = 0.0f;
                    pts[p].nm[l]      = 0.0f;
                    pts[p].rb_bias[l] = 0.0f;
                    pts[p].jn[l]      = 0.0f;
                    pb_a[p].v[l]      = 0.0f;
                }
            }
        }
    }
    world->simd_gen_st_blk_count = blk_count;
    world->simd_gen_st_pt_count  = pt_count;
    if (any_pos)
        world->solver_has_pos_error = true;
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__pack_simd4_general(SummaSpitballWorld* restrict const world,
                                                                        const uint32_t max_color,
                                                                        const float    warm,
                                                                        const float    inv_dt,
                                                                        const float    slop) {
    SummaSpitballSolverVel* restrict const vels                = world->solver_vels;
    const SummaSpitballManifoldEntry* restrict const manifolds = world->manifolds;
    const SummaSpitballSimBody* restrict const bodies          = world->sim_bodies;
    const uint32_t* restrict const heads                       = world->solver_bucket_heads;
    const uint32_t* restrict const man_next                    = world->solver_man_next;
    SummaSpitballSimd4GenBlk* restrict const blks              = world->simd_gen_blks;
    SummaSpitballSimd4Meta* restrict const metas               = world->simd_gen_meta;
    SummaSpitballSimd4NormPt* restrict const all_pts           = world->simd_gen_pts;
    SummaSpitballSimd4Float4* restrict const all_pb            = world->simd_gen_pos_bias;
    const uint32_t dummy_base                                  = (uint32_t)world->body_cap;
    const float    rest_th                                     = world->config.restitution_threshold;
    size_t         blk_count = 0u, pt_count = 0u;
    bool           any_pos = false;

    for (uint32_t pc = 2u; pc <= SUMMA_SPITBALL_MAX_MANIFOLD_POINTS; pc++) {
        const size_t pc_start = blk_count;
        const float  inv_pc   = 1.0f / (float)pc;
        for (uint32_t c = 0u; c <= max_color; c++) {
            uint32_t gm_idx = heads[c * 7u + 1u + pc];
            while (gm_idx != UINT32_MAX) {
                SummaSpitballSimd4GenBlk* restrict const blk  = &blks[blk_count];
                SummaSpitballSimd4Meta* restrict const meta   = &metas[blk_count];
                SummaSpitballSimd4NormPt* restrict const pts  = &all_pts[pt_count];
                SummaSpitballSimd4Float4* restrict const pb_a = &all_pb[pt_count];
                blk->pt_off                                   = (uint32_t)pt_count;
                blk->pt_cnt                                   = pc;
                blk->has_pos                                  = 0u;
                blk->_pad                                     = 0u;
                meta->has_pos                                 = 0u;
                blk_count++;
                pt_count += pc;
                uint32_t l = 0u;
                for (; l < 4u && gm_idx != UINT32_MAX; l++) {
                    const uint32_t mi                                   = gm_idx;
                    gm_idx                                              = man_next[mi];
                    const SummaSpitballManifoldEntry* restrict const me = &manifolds[mi];
                    const uint32_t ia = me->idx_a, ib = me->idx_b;
                    const SummaSpitballSimBody* restrict const a = &bodies[ia], * restrict const b = &bodies[ib];
                    const float             ima = a->inv_mass, imb = b->inv_mass, k_lin = ima + imb;
                    const SummaSpitballVec3 n     = me->manifold.normal;
                    const SummaSpitballVec3 pos_a = a->transform.position, pos_b = b->transform.position;
                    blk->ia[l]                                  = ia;
                    blk->ib[l]                                  = ib;
                    blk->ima[l]                                 = ima;
                    blk->imb[l]                                 = imb;
                    blk->mu[l]                                  = me->manifold.friction;
                    blk->nx[l]                                  = n.x;
                    blk->ny[l]                                  = n.y;
                    blk->nz[l]                                  = n.z;
                    meta->man_idx[l]                            = mi;
                    meta->pt_cnt[l]                             = (uint8_t)pc;
                    SummaSpitballSolverVel* restrict const sv_a = &vels[ia], * restrict const sv_b = &vels[ib];
                    const float v_rel_n         = summa_spitball__v3_dot(summa_spitball__v3_sub(sv_b->v, sv_a->v), n);
                    const SummaSpitballVec3 wa0 = sv_a->w, wb0 = sv_b->w;
                    SummaSpitballVec3       wa = wa0, wb = wb0, ra_sum = {};
                    float                   ra_sq = 0.0f, jn_sum = 0.0f, warm_jt0 = 0.0f, warm_jt1 = 0.0f;
                    const float             rest = me->manifold.restitution;
                    for (uint32_t p = 0u; p < pc; p++) {
                        const SummaSpitballContactPoint* const cp  = &me->manifold.points[p];
                        const SummaSpitballVec3                mid = summa_spitball__v3_scale(
                            summa_spitball__v3_add(cp->world_point_a, cp->world_point_b), 0.5f);
                        const SummaSpitballVec3 ra = summa_spitball__v3_sub(mid, pos_a),
                                                rb = summa_spitball__v3_sub(mid, pos_b);
                        ra_sum                     = summa_spitball__v3_add(ra_sum, ra);
                        ra_sq += summa_spitball__v3_len_sq(ra);
                        const SummaSpitballVec3 j_a = summa_spitball__v3_cross(ra, n),
                                                j_b = summa_spitball__v3_cross(rb, n);
                        const SummaSpitballVec3 i_a = summa_spitball__mat3_mul_v3(a->world_inv_inertia, j_a);
                        const SummaSpitballVec3 i_b = summa_spitball__mat3_mul_v3(b->world_inv_inertia, j_b);
                        const float kn = k_lin + summa_spitball__v3_dot(j_a, i_a) + summa_spitball__v3_dot(j_b, i_b);
                        const float nm = (kn > 1e-12f) ? (1.0f / kn) : 0.0f;
                        const float vn = v_rel_n + summa_spitball__v3_dot(wb0, j_b) - summa_spitball__v3_dot(wa0, j_a);
                        const float rb_nm    = (vn < -rest_th) ? (rest * vn * nm) : 0.0f;
                        const float pen      = cp->depth - slop;
                        const float pos_bias = (inv_dt > 0.0f && pen > 0.0f) ? fminf(inv_dt * pen, 10.0f) : 0.0f;
                        if (pos_bias > 0.0f) {
                            blk->has_pos = 1u;
                            any_pos      = true;
                        }
                        float jn = 0.0f;
                        if (warm > 0.0f) {
                            jn = cp->normal_impulse * warm;
                            jn_sum += jn;
                            warm_jt0 += cp->tangent_impulse0 * warm;
                            warm_jt1 += cp->tangent_impulse1 * warm;
                            wa = summa_spitball__v3_sub(wa, summa_spitball__v3_scale(i_a, jn));
                            wb = summa_spitball__v3_add(wb, summa_spitball__v3_scale(i_b, jn));
                        }
                        pts[p].j_ax[l]    = j_a.x;
                        pts[p].j_ay[l]    = j_a.y;
                        pts[p].j_az[l]    = j_a.z;
                        pts[p].j_bx[l]    = j_b.x;
                        pts[p].j_by[l]    = j_b.y;
                        pts[p].j_bz[l]    = j_b.z;
                        pts[p].i_ax[l]    = i_a.x;
                        pts[p].i_ay[l]    = i_a.y;
                        pts[p].i_az[l]    = i_a.z;
                        pts[p].i_bx[l]    = i_b.x;
                        pts[p].i_by[l]    = i_b.y;
                        pts[p].i_bz[l]    = i_b.z;
                        pts[p].nm[l]      = nm;
                        pts[p].rb_bias[l] = rb_nm;
                        pts[p].jn[l]      = jn;
                        pb_a[p].v[l]      = pos_bias;
                    }
                    const SummaSpitballVec3 t0 = me->manifold.t0, t1 = me->manifold.t1;
                    blk->t0x[l]                   = t0.x;
                    blk->t0y[l]                   = t0.y;
                    blk->t0z[l]                   = t0.z;
                    blk->t1x[l]                   = t1.x;
                    blk->t1y[l]                   = t1.y;
                    blk->t1z[l]                   = t1.z;
                    const SummaSpitballVec3 ra_c  = summa_spitball__v3_scale(ra_sum, inv_pc);
                    const SummaSpitballVec3 rb_c  = summa_spitball__v3_add(ra_c, summa_spitball__v3_sub(pos_a, pos_b));
                    const SummaSpitballVec3 t0_ja = summa_spitball__v3_cross(ra_c, t0),
                                            t0_jb = summa_spitball__v3_cross(rb_c, t0);
                    const SummaSpitballVec3 t0_ia = summa_spitball__mat3_mul_v3(a->world_inv_inertia, t0_ja);
                    const SummaSpitballVec3 t0_ib = summa_spitball__mat3_mul_v3(b->world_inv_inertia, t0_jb);
                    const SummaSpitballVec3 t1_ja = summa_spitball__v3_cross(ra_c, t1),
                                            t1_jb = summa_spitball__v3_cross(rb_c, t1);
                    const SummaSpitballVec3 t1_ia = summa_spitball__mat3_mul_v3(a->world_inv_inertia, t1_ja);
                    const SummaSpitballVec3 t1_ib = summa_spitball__mat3_mul_v3(b->world_inv_inertia, t1_jb);
                    const float             kt0 =
                        k_lin + summa_spitball__v3_dot(t0_ja, t0_ia) + summa_spitball__v3_dot(t0_jb, t0_ib);
                    const float kt1 =
                        k_lin + summa_spitball__v3_dot(t1_ja, t1_ia) + summa_spitball__v3_dot(t1_jb, t1_ib);
                    blk->rax[l]    = ra_c.x;
                    blk->ray[l]    = ra_c.y;
                    blk->raz[l]    = ra_c.z;
                    blk->rbx[l]    = rb_c.x;
                    blk->rby[l]    = rb_c.y;
                    blk->rbz[l]    = rb_c.z;
                    blk->t0_iax[l] = t0_ia.x;
                    blk->t0_iay[l] = t0_ia.y;
                    blk->t0_iaz[l] = t0_ia.z;
                    blk->t0_ibx[l] = t0_ib.x;
                    blk->t0_iby[l] = t0_ib.y;
                    blk->t0_ibz[l] = t0_ib.z;
                    blk->t1_iax[l] = t1_ia.x;
                    blk->t1_iay[l] = t1_ia.y;
                    blk->t1_iaz[l] = t1_ia.z;
                    blk->t1_ibx[l] = t1_ib.x;
                    blk->t1_iby[l] = t1_ib.y;
                    blk->t1_ibz[l] = t1_ib.z;
                    blk->tm0[l]    = (kt0 > 1e-12f) ? (1.0f / kt0) : 0.0f;
                    blk->tm1[l]    = (kt1 > 1e-12f) ? (1.0f / kt1) : 0.0f;
                    blk->jt0[l]    = warm_jt0;
                    blk->jt1[l]    = warm_jt1;
                    if (jn_sum != 0.0f || warm_jt0 != 0.0f || warm_jt1 != 0.0f) {
                        const SummaSpitballVec3 p_lin = {
                            n.x * jn_sum + t0.x * warm_jt0 + t1.x * warm_jt1,
                            n.y * jn_sum + t0.y * warm_jt0 + t1.y * warm_jt1,
                            n.z * jn_sum + t0.z * warm_jt0 + t1.z * warm_jt1,
                        };
                        sv_a->v = summa_spitball__v3_sub(sv_a->v, summa_spitball__v3_scale(p_lin, ima));
                        sv_b->v = summa_spitball__v3_add(sv_b->v, summa_spitball__v3_scale(p_lin, imb));
                        wa = summa_spitball__v3_sub(wa,
                                                    summa_spitball__v3_add(summa_spitball__v3_scale(t0_ia, warm_jt0),
                                                                           summa_spitball__v3_scale(t1_ia, warm_jt1)));
                        wb = summa_spitball__v3_add(wb,
                                                    summa_spitball__v3_add(summa_spitball__v3_scale(t0_ib, warm_jt0),
                                                                           summa_spitball__v3_scale(t1_ib, warm_jt1)));
                    }
                    const float twist_r = sqrtf(fmaxf(ra_sq * inv_pc - summa_spitball__v3_len_sq(ra_c), 0.0f));
                    const SummaSpitballVec3 ia_n = summa_spitball__mat3_mul_v3(a->world_inv_inertia, n);
                    const SummaSpitballVec3 ib_n = summa_spitball__mat3_mul_v3(b->world_inv_inertia, n);
                    const float             k_tw = summa_spitball__v3_dot(n, ia_n) + summa_spitball__v3_dot(n, ib_n);
                    const float             j_tw = (warm > 0.0f) ? (me->twist_impulse * warm) : 0.0f;
                    blk->twist_r[l]              = twist_r;
                    blk->twist_m[l]              = (k_tw > 1e-12f) ? (1.0f / k_tw) : 0.0f;
                    blk->j_twist[l]              = j_tw;
                    blk->tw_iax[l]               = ia_n.x;
                    blk->tw_iay[l]               = ia_n.y;
                    blk->tw_iaz[l]               = ia_n.z;
                    blk->tw_ibx[l]               = ib_n.x;
                    blk->tw_iby[l]               = ib_n.y;
                    blk->tw_ibz[l]               = ib_n.z;
                    if (j_tw != 0.0f) {
                        wa = summa_spitball__v3_sub(wa, summa_spitball__v3_scale(ia_n, j_tw));
                        wb = summa_spitball__v3_add(wb, summa_spitball__v3_scale(ib_n, j_tw));
                    }
                    sv_a->w = wa;
                    sv_b->w = wb;
                }
                for (; l < 4u; l++) {
                    blk->ia[l]       = dummy_base + l;
                    blk->ib[l]       = dummy_base + l;
                    blk->ima[l]      = 0.0f;
                    blk->imb[l]      = 0.0f;
                    blk->mu[l]       = 0.0f;
                    blk->nx[l]       = 0.0f;
                    blk->ny[l]       = 0.0f;
                    blk->nz[l]       = 0.0f;
                    blk->t0x[l]      = 0.0f;
                    blk->t0y[l]      = 0.0f;
                    blk->t0z[l]      = 0.0f;
                    blk->t1x[l]      = 0.0f;
                    blk->t1y[l]      = 0.0f;
                    blk->t1z[l]      = 0.0f;
                    blk->rax[l]      = 0.0f;
                    blk->ray[l]      = 0.0f;
                    blk->raz[l]      = 0.0f;
                    blk->rbx[l]      = 0.0f;
                    blk->rby[l]      = 0.0f;
                    blk->rbz[l]      = 0.0f;
                    blk->t0_iax[l]   = 0.0f;
                    blk->t0_iay[l]   = 0.0f;
                    blk->t0_iaz[l]   = 0.0f;
                    blk->t0_ibx[l]   = 0.0f;
                    blk->t0_iby[l]   = 0.0f;
                    blk->t0_ibz[l]   = 0.0f;
                    blk->t1_iax[l]   = 0.0f;
                    blk->t1_iay[l]   = 0.0f;
                    blk->t1_iaz[l]   = 0.0f;
                    blk->t1_ibx[l]   = 0.0f;
                    blk->t1_iby[l]   = 0.0f;
                    blk->t1_ibz[l]   = 0.0f;
                    blk->tm0[l]      = 0.0f;
                    blk->tm1[l]      = 0.0f;
                    blk->jt0[l]      = 0.0f;
                    blk->jt1[l]      = 0.0f;
                    blk->twist_r[l]  = 0.0f;
                    blk->twist_m[l]  = 0.0f;
                    blk->j_twist[l]  = 0.0f;
                    blk->tw_iax[l]   = 0.0f;
                    blk->tw_iay[l]   = 0.0f;
                    blk->tw_iaz[l]   = 0.0f;
                    blk->tw_ibx[l]   = 0.0f;
                    blk->tw_iby[l]   = 0.0f;
                    blk->tw_ibz[l]   = 0.0f;
                    meta->man_idx[l] = UINT32_MAX;
                    meta->pt_cnt[l]  = 0u;
                    for (uint32_t p = 0u; p < pc; p++) {
                        pts[p].j_ax[l]    = 0.0f;
                        pts[p].j_ay[l]    = 0.0f;
                        pts[p].j_az[l]    = 0.0f;
                        pts[p].j_bx[l]    = 0.0f;
                        pts[p].j_by[l]    = 0.0f;
                        pts[p].j_bz[l]    = 0.0f;
                        pts[p].i_ax[l]    = 0.0f;
                        pts[p].i_ay[l]    = 0.0f;
                        pts[p].i_az[l]    = 0.0f;
                        pts[p].i_bx[l]    = 0.0f;
                        pts[p].i_by[l]    = 0.0f;
                        pts[p].i_bz[l]    = 0.0f;
                        pts[p].nm[l]      = 0.0f;
                        pts[p].rb_bias[l] = 0.0f;
                        pts[p].jn[l]      = 0.0f;
                        pb_a[p].v[l]      = 0.0f;
                    }
                }
            }
        }
        world->simd_gen_pc_off[pc] = pc_start;
        world->simd_gen_pc_cnt[pc] = blk_count - pc_start;
    }
    world->simd_gen_blk_count = blk_count;
    world->simd_gen_pt_count  = pt_count;
    if (any_pos)
        world->solver_has_pos_error = true;
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__prepare_contacts(SummaSpitballWorld* const world,
                                                                      const float               sub_dt) {
    world->simd_sphere_blk_count    = 0u;
    world->simd_sphere_st_blk_count = 0u;
    world->simd_gen1_blk_count      = 0u;
    world->simd_gen_blk_count       = 0u;
    world->simd_gen_pt_count        = 0u;
    world->simd_gen_st_blk_count    = 0u;
    world->simd_gen_st_pt_count     = 0u;
    for (uint32_t pc = 0u; pc < 5u; pc++) {
        world->simd_gen_pc_off[pc] = 0u;
        world->simd_gen_pc_cnt[pc] = 0u;
    }
    world->solver_manifold_count = 0u;
    world->solver_pt_count       = 0u;
    world->solver_has_pos_error  = false;
    if (world->manifold_count == 0u || world->body_cap == 0u)
        return;
    if (world->body_cap > world->solver_color_cap) {
        void* const p = summa_spitball__grow_array(
            world->solver_color_masks, &world->solver_color_cap, world->body_cap, 128u, sizeof(uint32_t));
        if (p == nullptr)
            return;
        world->solver_color_masks = (uint32_t*)p;
    }
    memset(world->solver_color_masks, 0, world->body_cap * sizeof(uint32_t));
    enum {
        SUMMA_SPITBALL__NUM_COLORS        = 31u,
        SUMMA_SPITBALL__BUCKETS_PER_COLOR = 7u
    };
    const size_t total_buckets = (size_t)SUMMA_SPITBALL__NUM_COLORS * (size_t)SUMMA_SPITBALL__BUCKETS_PER_COLOR;
    if (total_buckets > world->solver_bucket_cap) {
        void* const p = summa_spitball__grow_array(
            world->solver_bucket_heads, &world->solver_bucket_cap, total_buckets, total_buckets, sizeof(uint32_t));
        if (p == nullptr)
            return;
        world->solver_bucket_heads = (uint32_t*)p;
    }
    memset(world->solver_bucket_heads, 0xFF, total_buckets * sizeof(uint32_t));
    if (world->manifold_count > world->solver_man_cap) {
        void* const p = summa_spitball__grow_array(
            world->solver_man_next, &world->solver_man_cap, world->manifold_count, 128u, sizeof(uint32_t));
        if (p == nullptr)
            return;
        world->solver_man_next = (uint32_t*)p;
    }
    const float warm = world->config.warm_start_scale, beta = world->config.baumgarte_beta,
                slop      = world->config.penetration_slop;
    const float inv_dt    = (sub_dt > 0.0f) ? (beta / sub_dt) : 0.0f;
    int32_t     max_color = -1;
    uint32_t    b_cnt[7]  = {};
    for (size_t m = 0u; m < world->manifold_count; m++) {
        SummaSpitballManifoldEntry* const me = &world->manifolds[m];
        if (!me->touching || me->manifold.is_sensor || me->manifold.point_count == 0u)
            continue;
        const SummaSpitballSimBody *const a = &world->sim_bodies[me->idx_a], *const b = &world->sim_bodies[me->idx_b];
        const bool a_dyn = (a->type == SUMMA_SPITBALL_BODY_DYNAMIC && !a->is_sleeping),
                   b_dyn = (b->type == SUMMA_SPITBALL_BODY_DYNAMIC && !b->is_sleeping);
        if (!a_dyn && !b_dyn)
            continue;
        const uint32_t pt_count  = me->manifold.point_count;
        const bool simd_eligible = (a->type != SUMMA_SPITBALL_BODY_KINEMATIC) &&
                                   (b->type != SUMMA_SPITBALL_BODY_KINEMATIC) &&
                                   (!a_dyn || a->linear_lock_mask == 0u) && (!b_dyn || b->linear_lock_mask == 0u) &&
                                   (pt_count <= SUMMA_SPITBALL_MAX_MANIFOLD_POINTS);
        const uint32_t mask_a    = a_dyn ? world->solver_color_masks[me->idx_a] : 0u,
                       mask_b    = b_dyn ? world->solver_color_masks[me->idx_b] : 0u;
        const uint32_t avail     = ~(mask_a | mask_b) & 0x7FFFFFFFu;
        if (!simd_eligible || avail == 0u) {
            summa_spitball__pack_scalar_contact(world, m, warm, inv_dt, slop);
            continue;
        }
        const uint32_t color = summa_spitball__ctz32(avail), color_bit = 1u << color;
        if (a_dyn)
            world->solver_color_masks[me->idx_a] |= color_bit;
        if (b_dyn)
            world->solver_color_masks[me->idx_b] |= color_bit;
        if ((int32_t)color > max_color)
            max_color = (int32_t)color;
        const bool a_free_sph = a_dyn && a->shape.type == SUMMA_SPITBALL_SHAPE_SPHERE && a->is_isotropic_inertia &&
                                a->angular_lock_mask == 0u;
        const bool b_free_sph = b_dyn && b->shape.type == SUMMA_SPITBALL_SHAPE_SPHERE && b->is_isotropic_inertia &&
                                b->angular_lock_mask == 0u;
        uint32_t   bucket;
        if (!a_dyn || !b_dyn) {
            if (pt_count == 1u && ((a_free_sph && b->shape.type != SUMMA_SPITBALL_SHAPE_CONVEX_HULL) ||
                                   (b_free_sph && a->shape.type != SUMMA_SPITBALL_SHAPE_CONVEX_HULL)))
                bucket = 1u;
            else
                bucket = 6u;
        } else if (pt_count == 1u) {
            bucket = (a_free_sph && b_free_sph) ? 0u : 2u;
        } else {
            bucket = 1u + pt_count;
        }
        b_cnt[bucket]++;
        const uint32_t bucket_idx              = color * 7u + bucket;
        world->solver_man_next[m]              = world->solver_bucket_heads[bucket_idx];
        world->solver_bucket_heads[bucket_idx] = (uint32_t)m;
    }
    if (max_color < 0)
        return;
    const uint32_t mc = (uint32_t)max_color;
    if (b_cnt[0] > 0u)
        summa_spitball__pack_simd4_sphere(world, mc, b_cnt[0], warm, inv_dt, slop);
    if (b_cnt[1] > 0u)
        summa_spitball__pack_simd4_sphere_static(world, mc, b_cnt[1], warm, inv_dt, slop);
    if (b_cnt[2] > 0u)
        summa_spitball__pack_simd4_gen1(world, mc, b_cnt[2], warm, inv_dt, slop);
    const uint32_t gen_blks = b_cnt[3] + b_cnt[4] + b_cnt[5];
    if (gen_blks > 0u) {
        const uint32_t gen_pts = b_cnt[3] * 2u + b_cnt[4] * 3u + b_cnt[5] * 4u;
        bool           ok      = true;
        if (gen_blks > world->simd_gen_blk_cap) {
            void* const p = summa_spitball__grow_array(
                world->simd_gen_blks, &world->simd_gen_blk_cap, gen_blks, 32u, sizeof(SummaSpitballSimd4GenBlk));
            if (p == nullptr)
                ok = false;
            else
                world->simd_gen_blks = (SummaSpitballSimd4GenBlk*)p;
        }
        if (ok && gen_blks > world->simd_gen_meta_cap) {
            void* const p = summa_spitball__grow_array(
                world->simd_gen_meta, &world->simd_gen_meta_cap, gen_blks, 32u, sizeof(SummaSpitballSimd4Meta));
            if (p == nullptr)
                ok = false;
            else
                world->simd_gen_meta = (SummaSpitballSimd4Meta*)p;
        }
        if (ok && gen_pts > world->simd_gen_pt_cap) {
            void* const p = summa_spitball__grow_array(
                world->simd_gen_pts, &world->simd_gen_pt_cap, gen_pts, 64u, sizeof(SummaSpitballSimd4NormPt));
            if (p == nullptr)
                ok = false;
            else
                world->simd_gen_pts = (SummaSpitballSimd4NormPt*)p;
        }
        if (ok && gen_pts > world->simd_gen_pos_bias_cap) {
            void* const p = summa_spitball__grow_array(world->simd_gen_pos_bias,
                                                       &world->simd_gen_pos_bias_cap,
                                                       gen_pts,
                                                       64u,
                                                       sizeof(SummaSpitballSimd4Float4));
            if (p == nullptr)
                ok = false;
            else
                world->simd_gen_pos_bias = (SummaSpitballSimd4Float4*)p;
        }
        if (ok)
            summa_spitball__pack_simd4_general(world, mc, warm, inv_dt, slop);
    }
    if (b_cnt[6] > 0u)
        summa_spitball__pack_simd4_gen_static(world, mc, b_cnt[6], warm, inv_dt, slop);
}
static SUMMA_SPITBALL__ALWAYS_INLINE void
summa_spitball__solve_simd4_sphere_blk(SummaSpitballSolverVel* restrict const vels,
                                       SummaSpitballSimd4SphereBlk* restrict const blk) {
    const uint32_t ia0 = blk->ia[0], ia1 = blk->ia[1], ia2 = blk->ia[2], ia3 = blk->ia[3];
    const uint32_t ib0 = blk->ib[0], ib1 = blk->ib[1], ib2 = blk->ib[2], ib3 = blk->ib[3];

    float vax[4] = {vels[ia0].v.x, vels[ia1].v.x, vels[ia2].v.x, vels[ia3].v.x};
    float vay[4] = {vels[ia0].v.y, vels[ia1].v.y, vels[ia2].v.y, vels[ia3].v.y};
    float vaz[4] = {vels[ia0].v.z, vels[ia1].v.z, vels[ia2].v.z, vels[ia3].v.z};
    float wax[4] = {vels[ia0].w.x, vels[ia1].w.x, vels[ia2].w.x, vels[ia3].w.x};
    float way[4] = {vels[ia0].w.y, vels[ia1].w.y, vels[ia2].w.y, vels[ia3].w.y};
    float waz[4] = {vels[ia0].w.z, vels[ia1].w.z, vels[ia2].w.z, vels[ia3].w.z};

    float vbx[4] = {vels[ib0].v.x, vels[ib1].v.x, vels[ib2].v.x, vels[ib3].v.x};
    float vby[4] = {vels[ib0].v.y, vels[ib1].v.y, vels[ib2].v.y, vels[ib3].v.y};
    float vbz[4] = {vels[ib0].v.z, vels[ib1].v.z, vels[ib2].v.z, vels[ib3].v.z};
    float wbx[4] = {vels[ib0].w.x, vels[ib1].w.x, vels[ib2].w.x, vels[ib3].w.x};
    float wby[4] = {vels[ib0].w.y, vels[ib1].w.y, vels[ib2].w.y, vels[ib3].w.y};
    float wbz[4] = {vels[ib0].w.z, vels[ib1].w.z, vels[ib2].w.z, vels[ib3].w.z};

    for (uint32_t l = 0u; l < 4u; l++) {
        const float nx = blk->nx[l], ny = blk->ny[l], nz = blk->nz[l];
        const float dvx = vbx[l] - vax[l], dvy = vby[l] - vay[l], dvz = vbz[l] - vaz[l];
        const float vn = (dvx * nx + dvy * ny) + dvz * nz;

        const float old_jn = blk->jn[l];
        const float new_jn = fmaxf((old_jn - blk->rb_bias[l]) - vn * blk->nm[l], 0.0f);
        const float ap     = new_jn - old_jn;
        blk->jn[l]         = new_jn;

        const float rwx   = blk->rb_len[l] * wbx[l] + blk->ra_len[l] * wax[l];
        const float rwy   = blk->rb_len[l] * wby[l] + blk->ra_len[l] * way[l];
        const float rwz   = blk->rb_len[l] * wbz[l] + blk->ra_len[l] * waz[l];
        const float vtx   = (dvx - vn * nx) - (rwy * nz - rwz * ny);
        const float vty   = (dvy - vn * ny) - (rwz * nx - rwx * nz);
        const float vtz   = (dvz - vn * nz) - (rwx * ny - rwy * nx);
        const float tm    = blk->tm[l];
        float       njx   = blk->jtx[l] - vtx * tm;
        float       njy   = blk->jty[l] - vty * tm;
        float       njz   = blk->jtz[l] - vtz * tm;
        const float max_f = blk->mu[l] * new_jn;
        const float t_sq  = (njx * njx + njy * njy) + njz * njz;
        const float scale = (t_sq > max_f * max_f) ? (max_f / sqrtf(t_sq + 1e-24f)) : 1.0f;
        njx *= scale;
        njy *= scale;
        njz *= scale;
        const float djx = njx - blk->jtx[l];
        const float djy = njy - blk->jty[l];
        const float djz = njz - blk->jtz[l];
        blk->jtx[l]     = njx;
        blk->jty[l]     = njy;
        blk->jtz[l]     = njz;

        const float px  = nx * ap + djx;
        const float py  = ny * ap + djy;
        const float pz  = nz * ap + djz;
        const float ima = blk->ima[l], imb = blk->imb[l];
        vax[l] -= px * ima;
        vay[l] -= py * ima;
        vaz[l] -= pz * ima;
        vbx[l] += px * imb;
        vby[l] += py * imb;
        vbz[l] += pz * imb;

        const float tx = djy * nz - djz * ny;
        const float ty = djz * nx - djx * nz;
        const float tz = djx * ny - djy * nx;
        wax[l] += tx * blk->ira[l];
        way[l] += ty * blk->ira[l];
        waz[l] += tz * blk->ira[l];
        wbx[l] += tx * blk->irb[l];
        wby[l] += ty * blk->irb[l];
        wbz[l] += tz * blk->irb[l];
    }

    vels[ia0].v = summa_spitball__v3(vax[0], vay[0], vaz[0]);
    vels[ia0].w = summa_spitball__v3(wax[0], way[0], waz[0]);
    vels[ia1].v = summa_spitball__v3(vax[1], vay[1], vaz[1]);
    vels[ia1].w = summa_spitball__v3(wax[1], way[1], waz[1]);
    vels[ia2].v = summa_spitball__v3(vax[2], vay[2], vaz[2]);
    vels[ia2].w = summa_spitball__v3(wax[2], way[2], waz[2]);
    vels[ia3].v = summa_spitball__v3(vax[3], vay[3], vaz[3]);
    vels[ia3].w = summa_spitball__v3(wax[3], way[3], waz[3]);
    vels[ib0].v = summa_spitball__v3(vbx[0], vby[0], vbz[0]);
    vels[ib0].w = summa_spitball__v3(wbx[0], wby[0], wbz[0]);
    vels[ib1].v = summa_spitball__v3(vbx[1], vby[1], vbz[1]);
    vels[ib1].w = summa_spitball__v3(wbx[1], wby[1], wbz[1]);
    vels[ib2].v = summa_spitball__v3(vbx[2], vby[2], vbz[2]);
    vels[ib2].w = summa_spitball__v3(wbx[2], wby[2], wbz[2]);
    vels[ib3].v = summa_spitball__v3(vbx[3], vby[3], vbz[3]);
    vels[ib3].w = summa_spitball__v3(wbx[3], wby[3], wbz[3]);
}

static SUMMA_SPITBALL__NOINLINE void
summa_spitball__solve_simd4_sphere(SummaSpitballSolverVel* restrict const vels,
                                   SummaSpitballSimd4SphereBlk* restrict const blks,
                                   const size_t count,
                                   const bool   reverse) {
    if (!reverse) {
        for (size_t b = 0u; b < count; b++) {
            summa_spitball__solve_simd4_sphere_blk(vels, &blks[b]);
        }
    } else {
        for (size_t b = count; b-- > 0u;) {
            summa_spitball__solve_simd4_sphere_blk(vels, &blks[b]);
        }
    }
}

static SUMMA_SPITBALL__ALWAYS_INLINE void
summa_spitball__solve_simd4_sphere_static_blk(SummaSpitballSolverVel* restrict const vels,
                                              SummaSpitballSimd4SphereStaticBlk* restrict const blk) {
    const uint32_t ia0 = blk->ia[0], ia1 = blk->ia[1], ia2 = blk->ia[2], ia3 = blk->ia[3];

    float vax[4] = {vels[ia0].v.x, vels[ia1].v.x, vels[ia2].v.x, vels[ia3].v.x};
    float vay[4] = {vels[ia0].v.y, vels[ia1].v.y, vels[ia2].v.y, vels[ia3].v.y};
    float vaz[4] = {vels[ia0].v.z, vels[ia1].v.z, vels[ia2].v.z, vels[ia3].v.z};
    float wax[4] = {vels[ia0].w.x, vels[ia1].w.x, vels[ia2].w.x, vels[ia3].w.x};
    float way[4] = {vels[ia0].w.y, vels[ia1].w.y, vels[ia2].w.y, vels[ia3].w.y};
    float waz[4] = {vels[ia0].w.z, vels[ia1].w.z, vels[ia2].w.z, vels[ia3].w.z};

    for (uint32_t l = 0u; l < 4u; l++) {
        const float nx = blk->nx[l], ny = blk->ny[l], nz = blk->nz[l];
        const float vn     = -((vax[l] * nx + vay[l] * ny) + vaz[l] * nz);
        const float old_jn = blk->jn[l];
        const float new_jn = fmaxf((old_jn - blk->rb_bias[l]) - vn * blk->nm[l], 0.0f);
        const float ap     = new_jn - old_jn;
        blk->jn[l]         = new_jn;

        const float ral = blk->ra_len[l];
        const float rwx = ral * wax[l], rwy = ral * way[l], rwz = ral * waz[l];
        const float vtx   = (-vax[l] - vn * nx) - (rwy * nz - rwz * ny);
        const float vty   = (-vay[l] - vn * ny) - (rwz * nx - rwx * nz);
        const float vtz   = (-vaz[l] - vn * nz) - (rwx * ny - rwy * nx);
        const float tm    = blk->tm[l];
        float       njx   = blk->jtx[l] - vtx * tm;
        float       njy   = blk->jty[l] - vty * tm;
        float       njz   = blk->jtz[l] - vtz * tm;
        const float max_f = blk->mu[l] * new_jn;
        const float t_sq  = (njx * njx + njy * njy) + njz * njz;
        const float scale = (t_sq > max_f * max_f) ? (max_f / sqrtf(t_sq + 1e-24f)) : 1.0f;
        njx *= scale;
        njy *= scale;
        njz *= scale;
        const float djx = njx - blk->jtx[l];
        const float djy = njy - blk->jty[l];
        const float djz = njz - blk->jtz[l];
        blk->jtx[l]     = njx;
        blk->jty[l]     = njy;
        blk->jtz[l]     = njz;

        const float ima = blk->ima[l];
        vax[l] -= (nx * ap + djx) * ima;
        vay[l] -= (ny * ap + djy) * ima;
        vaz[l] -= (nz * ap + djz) * ima;
        const float ira = blk->ira[l];
        wax[l] += (djy * nz - djz * ny) * ira;
        way[l] += (djz * nx - djx * nz) * ira;
        waz[l] += (djx * ny - djy * nx) * ira;
    }

    vels[ia0].v = summa_spitball__v3(vax[0], vay[0], vaz[0]);
    vels[ia0].w = summa_spitball__v3(wax[0], way[0], waz[0]);
    vels[ia1].v = summa_spitball__v3(vax[1], vay[1], vaz[1]);
    vels[ia1].w = summa_spitball__v3(wax[1], way[1], waz[1]);
    vels[ia2].v = summa_spitball__v3(vax[2], vay[2], vaz[2]);
    vels[ia2].w = summa_spitball__v3(wax[2], way[2], waz[2]);
    vels[ia3].v = summa_spitball__v3(vax[3], vay[3], vaz[3]);
    vels[ia3].w = summa_spitball__v3(wax[3], way[3], waz[3]);
}

static SUMMA_SPITBALL__NOINLINE void
summa_spitball__solve_simd4_sphere_static(SummaSpitballSolverVel* restrict const vels,
                                          SummaSpitballSimd4SphereStaticBlk* restrict const blks,
                                          const size_t count,
                                          const bool   reverse) {
    if (!reverse) {
        for (size_t b = 0u; b < count; b++) {
            summa_spitball__solve_simd4_sphere_static_blk(vels, &blks[b]);
        }
    } else {
        for (size_t b = count; b-- > 0u;) {
            summa_spitball__solve_simd4_sphere_static_blk(vels, &blks[b]);
        }
    }
}

static SUMMA_SPITBALL__ALWAYS_INLINE void
summa_spitball__solve_simd4_gen1_blk(SummaSpitballSolverVel* restrict const vels,
                                     SummaSpitballSimd4Gen1Blk* restrict const blk) {
    const uint32_t ia0 = blk->ia[0], ia1 = blk->ia[1], ia2 = blk->ia[2], ia3 = blk->ia[3], ib0 = blk->ib[0],
                   ib1 = blk->ib[1], ib2 = blk->ib[2], ib3 = blk->ib[3];
    float          vax[4] = {vels[ia0].v.x, vels[ia1].v.x, vels[ia2].v.x, vels[ia3].v.x},
                   vay[4] = {vels[ia0].v.y, vels[ia1].v.y, vels[ia2].v.y, vels[ia3].v.y},
                   vaz[4] = {vels[ia0].v.z, vels[ia1].v.z, vels[ia2].v.z, vels[ia3].v.z};
    float          wax[4] = {vels[ia0].w.x, vels[ia1].w.x, vels[ia2].w.x, vels[ia3].w.x},
                   way[4] = {vels[ia0].w.y, vels[ia1].w.y, vels[ia2].w.y, vels[ia3].w.y},
                   waz[4] = {vels[ia0].w.z, vels[ia1].w.z, vels[ia2].w.z, vels[ia3].w.z};
    float          vbx[4] = {vels[ib0].v.x, vels[ib1].v.x, vels[ib2].v.x, vels[ib3].v.x},
                   vby[4] = {vels[ib0].v.y, vels[ib1].v.y, vels[ib2].v.y, vels[ib3].v.y},
                   vbz[4] = {vels[ib0].v.z, vels[ib1].v.z, vels[ib2].v.z, vels[ib3].v.z};
    float          wbx[4] = {vels[ib0].w.x, vels[ib1].w.x, vels[ib2].w.x, vels[ib3].w.x},
                   wby[4] = {vels[ib0].w.y, vels[ib1].w.y, vels[ib2].w.y, vels[ib3].w.y},
                   wbz[4] = {vels[ib0].w.z, vels[ib1].w.z, vels[ib2].w.z, vels[ib3].w.z};
    for (uint32_t l = 0u; l < 4u; l++) {
        const float vn_l =
            ((vbx[l] - vax[l]) * blk->nx[l] + (vby[l] - vay[l]) * blk->ny[l]) + (vbz[l] - vaz[l]) * blk->nz[l];
        const float wa_j = (wax[l] * blk->j_ax[l] + way[l] * blk->j_ay[l]) + waz[l] * blk->j_az[l];
        const float wb_j = (wbx[l] * blk->j_bx[l] + wby[l] * blk->j_by[l]) + wbz[l] * blk->j_bz[l];
        const float vn = vn_l + (wb_j - wa_j), old_jn = blk->jn[l],
                    new_jn = fmaxf((old_jn - blk->rb_bias[l]) - vn * blk->nm[l], 0.0f), ap = new_jn - old_jn;
        blk->jn[l]     = new_jn;
        const float pa = ap * blk->ima[l], pb = ap * blk->imb[l];
        vax[l] -= blk->nx[l] * pa;
        vay[l] -= blk->ny[l] * pa;
        vaz[l] -= blk->nz[l] * pa;
        vbx[l] += blk->nx[l] * pb;
        vby[l] += blk->ny[l] * pb;
        vbz[l] += blk->nz[l] * pb;
        wax[l] -= blk->i_ax[l] * ap;
        way[l] -= blk->i_ay[l] * ap;
        waz[l] -= blk->i_az[l] * ap;
        wbx[l] += blk->i_bx[l] * ap;
        wby[l] += blk->i_by[l] * ap;
        wbz[l] += blk->i_bz[l] * ap;
        const float rvx = (vbx[l] - vax[l]) + (wby[l] * blk->rbz[l] - wbz[l] * blk->rby[l]) -
                          (way[l] * blk->raz[l] - waz[l] * blk->ray[l]);
        const float rvy = (vby[l] - vay[l]) + (wbz[l] * blk->rbx[l] - wbx[l] * blk->rbz[l]) -
                          (waz[l] * blk->rax[l] - wax[l] * blk->raz[l]);
        const float rvz = (vbz[l] - vaz[l]) + (wbx[l] * blk->rby[l] - wby[l] * blk->rbx[l]) -
                          (wax[l] * blk->ray[l] - way[l] * blk->rax[l]);
        const float vt0 = (rvx * blk->t0x[l] + rvy * blk->t0y[l]) + rvz * blk->t0z[l],
                    vt1 = (rvx * blk->t1x[l] + rvy * blk->t1y[l]) + rvz * blk->t1z[l];
        float       nt0 = blk->jt0[l] - vt0 * blk->tm0[l], nt1 = blk->jt1[l] - vt1 * blk->tm1[l];
        const float max_f = blk->mu[l] * new_jn, t_sq = nt0 * nt0 + nt1 * nt1,
                    scale = (t_sq > max_f * max_f) ? (max_f / sqrtf(t_sq + 1e-24f)) : 1.0f;
        nt0 *= scale;
        nt1 *= scale;
        const float a0 = nt0 - blk->jt0[l], a1 = nt1 - blk->jt1[l];
        blk->jt0[l]    = nt0;
        blk->jt1[l]    = nt1;
        const float px = blk->t0x[l] * a0 + blk->t1x[l] * a1, py = blk->t0y[l] * a0 + blk->t1y[l] * a1,
                    pz = blk->t0z[l] * a0 + blk->t1z[l] * a1;
        vax[l] -= px * blk->ima[l];
        vay[l] -= py * blk->ima[l];
        vaz[l] -= pz * blk->ima[l];
        vbx[l] += px * blk->imb[l];
        vby[l] += py * blk->imb[l];
        vbz[l] += pz * blk->imb[l];
        wax[l] -= blk->t0_iax[l] * a0 + blk->t1_iax[l] * a1;
        way[l] -= blk->t0_iay[l] * a0 + blk->t1_iay[l] * a1;
        waz[l] -= blk->t0_iaz[l] * a0 + blk->t1_iaz[l] * a1;
        wbx[l] += blk->t0_ibx[l] * a0 + blk->t1_ibx[l] * a1;
        wby[l] += blk->t0_iby[l] * a0 + blk->t1_iby[l] * a1;
        wbz[l] += blk->t0_ibz[l] * a0 + blk->t1_ibz[l] * a1;
    }
    vels[ia0].v = summa_spitball__v3(vax[0], vay[0], vaz[0]);
    vels[ia0].w = summa_spitball__v3(wax[0], way[0], waz[0]);
    vels[ia1].v = summa_spitball__v3(vax[1], vay[1], vaz[1]);
    vels[ia1].w = summa_spitball__v3(wax[1], way[1], waz[1]);
    vels[ia2].v = summa_spitball__v3(vax[2], vay[2], vaz[2]);
    vels[ia2].w = summa_spitball__v3(wax[2], way[2], waz[2]);
    vels[ia3].v = summa_spitball__v3(vax[3], vay[3], vaz[3]);
    vels[ia3].w = summa_spitball__v3(wax[3], way[3], waz[3]);
    vels[ib0].v = summa_spitball__v3(vbx[0], vby[0], vbz[0]);
    vels[ib0].w = summa_spitball__v3(wbx[0], wby[0], wbz[0]);
    vels[ib1].v = summa_spitball__v3(vbx[1], vby[1], vbz[1]);
    vels[ib1].w = summa_spitball__v3(wbx[1], wby[1], wbz[1]);
    vels[ib2].v = summa_spitball__v3(vbx[2], vby[2], vbz[2]);
    vels[ib2].w = summa_spitball__v3(wbx[2], wby[2], wbz[2]);
    vels[ib3].v = summa_spitball__v3(vbx[3], vby[3], vbz[3]);
    vels[ib3].w = summa_spitball__v3(wbx[3], wby[3], wbz[3]);
}
static SUMMA_SPITBALL__NOINLINE void summa_spitball__solve_simd4_gen1(SummaSpitballSolverVel* restrict const vels,
                                                                      SummaSpitballSimd4Gen1Blk* restrict const blks,
                                                                      const size_t count,
                                                                      const bool   reverse) {
    if (!reverse) {
        for (size_t b = 0u; b < count; b++)
            summa_spitball__solve_simd4_gen1_blk(vels, &blks[b]);
    } else {
        for (size_t b = count; b-- > 0u;)
            summa_spitball__solve_simd4_gen1_blk(vels, &blks[b]);
    }
}
static SUMMA_SPITBALL__ALWAYS_INLINE void
summa_spitball__solve_simd4_gen_pt(SummaSpitballSimd4NormPt* restrict const pt,
                                   const float k_lin[4],
                                   float       vn_l[4],
                                   float       sum_ap[4],
                                   float       sum_jn[4],
                                   float       wax[4],
                                   float       way[4],
                                   float       waz[4],
                                   float       wbx[4],
                                   float       wby[4],
                                   float       wbz[4]) {
    for (uint32_t l = 0u; l < 4u; l++) {
        const float wa_j   = (wax[l] * pt->j_ax[l] + way[l] * pt->j_ay[l]) + waz[l] * pt->j_az[l];
        const float wb_j   = (wbx[l] * pt->j_bx[l] + wby[l] * pt->j_by[l]) + wbz[l] * pt->j_bz[l];
        const float vn     = vn_l[l] + (wb_j - wa_j);
        const float old_jn = pt->jn[l];
        const float new_jn = fmaxf((old_jn - pt->rb_bias[l]) - vn * pt->nm[l], 0.0f);
        const float ap     = new_jn - old_jn;
        pt->jn[l]          = new_jn;
        vn_l[l] += ap * k_lin[l];
        sum_ap[l] += ap;
        sum_jn[l] += new_jn;
        wax[l] -= pt->i_ax[l] * ap;
        way[l] -= pt->i_ay[l] * ap;
        waz[l] -= pt->i_az[l] * ap;
        wbx[l] += pt->i_bx[l] * ap;
        wby[l] += pt->i_by[l] * ap;
        wbz[l] += pt->i_bz[l] * ap;
    }
}
static SUMMA_SPITBALL__ALWAYS_INLINE void
summa_spitball__solve_simd4_gen_n_blk(SummaSpitballSolverVel* restrict const vels,
                                      SummaSpitballSimd4GenBlk* restrict const blk,
                                      SummaSpitballSimd4NormPt* restrict const mpts,
                                      const uint32_t pc,
                                      const bool     reverse_pts) {
    const uint32_t ia0 = blk->ia[0], ia1 = blk->ia[1], ia2 = blk->ia[2], ia3 = blk->ia[3], ib0 = blk->ib[0],
                   ib1 = blk->ib[1], ib2 = blk->ib[2], ib3 = blk->ib[3];
    float          vn_l[4], k_lin[4], sum_ap[4] = {0.0f, 0.0f, 0.0f, 0.0f}, sum_jn[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    {
        const float dvx[4] = {vels[ib0].v.x - vels[ia0].v.x,
                              vels[ib1].v.x - vels[ia1].v.x,
                              vels[ib2].v.x - vels[ia2].v.x,
                              vels[ib3].v.x - vels[ia3].v.x};
        const float dvy[4] = {vels[ib0].v.y - vels[ia0].v.y,
                              vels[ib1].v.y - vels[ia1].v.y,
                              vels[ib2].v.y - vels[ia2].v.y,
                              vels[ib3].v.y - vels[ia3].v.y};
        const float dvz[4] = {vels[ib0].v.z - vels[ia0].v.z,
                              vels[ib1].v.z - vels[ia1].v.z,
                              vels[ib2].v.z - vels[ia2].v.z,
                              vels[ib3].v.z - vels[ia3].v.z};
        for (uint32_t l = 0u; l < 4u; l++) {
            vn_l[l]  = (dvx[l] * blk->nx[l] + dvy[l] * blk->ny[l]) + dvz[l] * blk->nz[l];
            k_lin[l] = blk->ima[l] + blk->imb[l];
        }
    }
    float wax[4] = {vels[ia0].w.x, vels[ia1].w.x, vels[ia2].w.x, vels[ia3].w.x},
          way[4] = {vels[ia0].w.y, vels[ia1].w.y, vels[ia2].w.y, vels[ia3].w.y},
          waz[4] = {vels[ia0].w.z, vels[ia1].w.z, vels[ia2].w.z, vels[ia3].w.z};
    float wbx[4] = {vels[ib0].w.x, vels[ib1].w.x, vels[ib2].w.x, vels[ib3].w.x},
          wby[4] = {vels[ib0].w.y, vels[ib1].w.y, vels[ib2].w.y, vels[ib3].w.y},
          wbz[4] = {vels[ib0].w.z, vels[ib1].w.z, vels[ib2].w.z, vels[ib3].w.z};
    if (!reverse_pts) {
        summa_spitball__solve_simd4_gen_pt(&mpts[0], k_lin, vn_l, sum_ap, sum_jn, wax, way, waz, wbx, wby, wbz);
        summa_spitball__solve_simd4_gen_pt(&mpts[1], k_lin, vn_l, sum_ap, sum_jn, wax, way, waz, wbx, wby, wbz);
        if (pc >= 3u)
            summa_spitball__solve_simd4_gen_pt(&mpts[2], k_lin, vn_l, sum_ap, sum_jn, wax, way, waz, wbx, wby, wbz);
        if (pc >= 4u)
            summa_spitball__solve_simd4_gen_pt(&mpts[3], k_lin, vn_l, sum_ap, sum_jn, wax, way, waz, wbx, wby, wbz);
    } else {
        if (pc >= 4u)
            summa_spitball__solve_simd4_gen_pt(&mpts[3], k_lin, vn_l, sum_ap, sum_jn, wax, way, waz, wbx, wby, wbz);
        if (pc >= 3u)
            summa_spitball__solve_simd4_gen_pt(&mpts[2], k_lin, vn_l, sum_ap, sum_jn, wax, way, waz, wbx, wby, wbz);
        summa_spitball__solve_simd4_gen_pt(&mpts[1], k_lin, vn_l, sum_ap, sum_jn, wax, way, waz, wbx, wby, wbz);
        summa_spitball__solve_simd4_gen_pt(&mpts[0], k_lin, vn_l, sum_ap, sum_jn, wax, way, waz, wbx, wby, wbz);
    }
    float vax[4] = {vels[ia0].v.x, vels[ia1].v.x, vels[ia2].v.x, vels[ia3].v.x},
          vay[4] = {vels[ia0].v.y, vels[ia1].v.y, vels[ia2].v.y, vels[ia3].v.y},
          vaz[4] = {vels[ia0].v.z, vels[ia1].v.z, vels[ia2].v.z, vels[ia3].v.z};
    float vbx[4] = {vels[ib0].v.x, vels[ib1].v.x, vels[ib2].v.x, vels[ib3].v.x},
          vby[4] = {vels[ib0].v.y, vels[ib1].v.y, vels[ib2].v.y, vels[ib3].v.y},
          vbz[4] = {vels[ib0].v.z, vels[ib1].v.z, vels[ib2].v.z, vels[ib3].v.z};
    for (uint32_t l = 0u; l < 4u; l++) {
        const float rvx = (vbx[l] - vax[l]) + (wby[l] * blk->rbz[l] - wbz[l] * blk->rby[l]) -
                          (way[l] * blk->raz[l] - waz[l] * blk->ray[l]);
        const float rvy = (vby[l] - vay[l]) + (wbz[l] * blk->rbx[l] - wbx[l] * blk->rbz[l]) -
                          (waz[l] * blk->rax[l] - wax[l] * blk->raz[l]);
        const float rvz = (vbz[l] - vaz[l]) + (wbx[l] * blk->rby[l] - wby[l] * blk->rbx[l]) -
                          (wax[l] * blk->ray[l] - way[l] * blk->rax[l]);
        const float vt0 = (rvx * blk->t0x[l] + rvy * blk->t0y[l]) + rvz * blk->t0z[l],
                    vt1 = (rvx * blk->t1x[l] + rvy * blk->t1y[l]) + rvz * blk->t1z[l];
        float       nt0 = blk->jt0[l] - vt0 * blk->tm0[l], nt1 = blk->jt1[l] - vt1 * blk->tm1[l];
        const float max_f = blk->mu[l] * sum_jn[l], t_sq = nt0 * nt0 + nt1 * nt1,
                    scale = (t_sq > max_f * max_f) ? (max_f / sqrtf(t_sq + 1e-24f)) : 1.0f;
        nt0 *= scale;
        nt1 *= scale;
        const float a0 = nt0 - blk->jt0[l], a1 = nt1 - blk->jt1[l];
        blk->jt0[l]     = nt0;
        blk->jt1[l]     = nt1;
        const float sap = sum_ap[l];
        const float px  = (blk->nx[l] * sap + blk->t0x[l] * a0) + blk->t1x[l] * a1;
        const float py  = (blk->ny[l] * sap + blk->t0y[l] * a0) + blk->t1y[l] * a1;
        const float pz  = (blk->nz[l] * sap + blk->t0z[l] * a0) + blk->t1z[l] * a1;
        const float ima = blk->ima[l], imb = blk->imb[l];
        vax[l] -= px * ima;
        vay[l] -= py * ima;
        vaz[l] -= pz * ima;
        vbx[l] += px * imb;
        vby[l] += py * imb;
        vbz[l] += pz * imb;
        wax[l] -= blk->t0_iax[l] * a0 + blk->t1_iax[l] * a1;
        way[l] -= blk->t0_iay[l] * a0 + blk->t1_iay[l] * a1;
        waz[l] -= blk->t0_iaz[l] * a0 + blk->t1_iaz[l] * a1;
        wbx[l] += blk->t0_ibx[l] * a0 + blk->t1_ibx[l] * a1;
        wby[l] += blk->t0_iby[l] * a0 + blk->t1_iby[l] * a1;
        wbz[l] += blk->t0_ibz[l] * a0 + blk->t1_ibz[l] * a1;
        const float wn =
            ((wbx[l] - wax[l]) * blk->nx[l] + (wby[l] - way[l]) * blk->ny[l]) + (wbz[l] - waz[l]) * blk->nz[l];
        const float max_tw = max_f * blk->twist_r[l], old_j = blk->j_twist[l],
                    new_j = fminf(fmaxf(old_j - wn * blk->twist_m[l], -max_tw), max_tw), ap = new_j - old_j;
        blk->j_twist[l] = new_j;
        wax[l] -= blk->tw_iax[l] * ap;
        way[l] -= blk->tw_iay[l] * ap;
        waz[l] -= blk->tw_iaz[l] * ap;
        wbx[l] += blk->tw_ibx[l] * ap;
        wby[l] += blk->tw_iby[l] * ap;
        wbz[l] += blk->tw_ibz[l] * ap;
    }
    vels[ia0].v = summa_spitball__v3(vax[0], vay[0], vaz[0]);
    vels[ia0].w = summa_spitball__v3(wax[0], way[0], waz[0]);
    vels[ia1].v = summa_spitball__v3(vax[1], vay[1], vaz[1]);
    vels[ia1].w = summa_spitball__v3(wax[1], way[1], waz[1]);
    vels[ia2].v = summa_spitball__v3(vax[2], vay[2], vaz[2]);
    vels[ia2].w = summa_spitball__v3(wax[2], way[2], waz[2]);
    vels[ia3].v = summa_spitball__v3(vax[3], vay[3], vaz[3]);
    vels[ia3].w = summa_spitball__v3(wax[3], way[3], waz[3]);
    vels[ib0].v = summa_spitball__v3(vbx[0], vby[0], vbz[0]);
    vels[ib0].w = summa_spitball__v3(wbx[0], wby[0], wbz[0]);
    vels[ib1].v = summa_spitball__v3(vbx[1], vby[1], vbz[1]);
    vels[ib1].w = summa_spitball__v3(wbx[1], wby[1], wbz[1]);
    vels[ib2].v = summa_spitball__v3(vbx[2], vby[2], vbz[2]);
    vels[ib2].w = summa_spitball__v3(wbx[2], wby[2], wbz[2]);
    vels[ib3].v = summa_spitball__v3(vbx[3], vby[3], vbz[3]);
    vels[ib3].w = summa_spitball__v3(wbx[3], wby[3], wbz[3]);
}
static SUMMA_SPITBALL__NOINLINE void summa_spitball__solve_simd4_gen2(SummaSpitballSolverVel* restrict const vels,
                                                                      SummaSpitballSimd4GenBlk* restrict const blks,
                                                                      SummaSpitballSimd4NormPt* restrict const pts,
                                                                      const size_t count,
                                                                      const bool   reverse) {
    if (!reverse) {
        for (size_t b = 0u; b < count; b++)
            summa_spitball__solve_simd4_gen_n_blk(vels, &blks[b], &pts[blks[b].pt_off], 2u, false);
    } else {
        for (size_t b = count; b-- > 0u;)
            summa_spitball__solve_simd4_gen_n_blk(vels, &blks[b], &pts[blks[b].pt_off], 2u, true);
    }
}
static SUMMA_SPITBALL__NOINLINE void summa_spitball__solve_simd4_gen3(SummaSpitballSolverVel* restrict const vels,
                                                                      SummaSpitballSimd4GenBlk* restrict const blks,
                                                                      SummaSpitballSimd4NormPt* restrict const pts,
                                                                      const size_t count,
                                                                      const bool   reverse) {
    if (!reverse) {
        for (size_t b = 0u; b < count; b++)
            summa_spitball__solve_simd4_gen_n_blk(vels, &blks[b], &pts[blks[b].pt_off], 3u, false);
    } else {
        for (size_t b = count; b-- > 0u;)
            summa_spitball__solve_simd4_gen_n_blk(vels, &blks[b], &pts[blks[b].pt_off], 3u, true);
    }
}
static SUMMA_SPITBALL__NOINLINE void summa_spitball__solve_simd4_gen4(SummaSpitballSolverVel* restrict const vels,
                                                                      SummaSpitballSimd4GenBlk* restrict const blks,
                                                                      SummaSpitballSimd4NormPt* restrict const pts,
                                                                      const size_t count,
                                                                      const bool   reverse) {
    if (!reverse) {
        for (size_t b = 0u; b < count; b++)
            summa_spitball__solve_simd4_gen_n_blk(vels, &blks[b], &pts[blks[b].pt_off], 4u, false);
    } else {
        for (size_t b = count; b-- > 0u;)
            summa_spitball__solve_simd4_gen_n_blk(vels, &blks[b], &pts[blks[b].pt_off], 4u, true);
    }
}
static SUMMA_SPITBALL__ALWAYS_INLINE void
summa_spitball__solve_simd4_gen_static_blk(SummaSpitballSolverVel* restrict const vels,
                                           SummaSpitballSimd4GenStaticBlk* restrict const blk,
                                           SummaSpitballSimd4NormPtStatic* restrict const pts,
                                           const bool reverse_pts) {
    const uint32_t ia0 = blk->ia[0], ia1 = blk->ia[1], ia2 = blk->ia[2], ia3 = blk->ia[3];
    float          vax[4] = {vels[ia0].v.x, vels[ia1].v.x, vels[ia2].v.x, vels[ia3].v.x},
                   vay[4] = {vels[ia0].v.y, vels[ia1].v.y, vels[ia2].v.y, vels[ia3].v.y},
                   vaz[4] = {vels[ia0].v.z, vels[ia1].v.z, vels[ia2].v.z, vels[ia3].v.z};
    float          wax[4] = {vels[ia0].w.x, vels[ia1].w.x, vels[ia2].w.x, vels[ia3].w.x},
                   way[4] = {vels[ia0].w.y, vels[ia1].w.y, vels[ia2].w.y, vels[ia3].w.y},
                   waz[4] = {vels[ia0].w.z, vels[ia1].w.z, vels[ia2].w.z, vels[ia3].w.z};
    float          vn_l[4], sum_ap[4] = {0.0f, 0.0f, 0.0f, 0.0f}, sum_jn[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    for (uint32_t l = 0u; l < 4u; l++)
        vn_l[l] = -((vax[l] * blk->nx[l] + vay[l] * blk->ny[l]) + vaz[l] * blk->nz[l]);
    const uint32_t pc                             = blk->pt_cnt;
    SummaSpitballSimd4NormPtStatic* restrict mpts = &pts[blk->pt_off];
    for (uint32_t p_step = 0u; p_step < pc; p_step++) {
        const uint32_t p                            = reverse_pts ? (pc - 1u - p_step) : p_step;
        SummaSpitballSimd4NormPtStatic* restrict pt = &mpts[p];
        for (uint32_t l = 0u; l < 4u; l++) {
            const float wa_j   = (wax[l] * pt->j_ax[l] + way[l] * pt->j_ay[l]) + waz[l] * pt->j_az[l];
            const float old_jn = pt->jn[l],
                        new_jn = fmaxf((old_jn - pt->rb_bias[l]) - (vn_l[l] - wa_j) * pt->nm[l], 0.0f),
                        ap     = new_jn - old_jn;
            pt->jn[l]          = new_jn;
            vn_l[l] += ap * blk->ima[l];
            sum_ap[l] += ap;
            sum_jn[l] += new_jn;
            wax[l] -= pt->i_ax[l] * ap;
            way[l] -= pt->i_ay[l] * ap;
            waz[l] -= pt->i_az[l] * ap;
        }
    }
    for (uint32_t l = 0u; l < 4u; l++) {
        const float rvx = -vax[l] - (way[l] * blk->raz[l] - waz[l] * blk->ray[l]),
                    rvy = -vay[l] - (waz[l] * blk->rax[l] - wax[l] * blk->raz[l]),
                    rvz = -vaz[l] - (wax[l] * blk->ray[l] - way[l] * blk->rax[l]);
        const float vt0 = (rvx * blk->t0x[l] + rvy * blk->t0y[l]) + rvz * blk->t0z[l],
                    vt1 = (rvx * blk->t1x[l] + rvy * blk->t1y[l]) + rvz * blk->t1z[l];
        float       nt0 = blk->jt0[l] - vt0 * blk->tm0[l], nt1 = blk->jt1[l] - vt1 * blk->tm1[l];
        const float max_f = blk->mu[l] * sum_jn[l], t_sq = nt0 * nt0 + nt1 * nt1,
                    scale = (t_sq > max_f * max_f) ? (max_f / sqrtf(t_sq + 1e-24f)) : 1.0f;
        nt0 *= scale;
        nt1 *= scale;
        const float a0 = nt0 - blk->jt0[l], a1 = nt1 - blk->jt1[l];
        blk->jt0[l]     = nt0;
        blk->jt1[l]     = nt1;
        const float sap = sum_ap[l], ima = blk->ima[l];
        const float px = (blk->nx[l] * sap + blk->t0x[l] * a0) + blk->t1x[l] * a1;
        const float py = (blk->ny[l] * sap + blk->t0y[l] * a0) + blk->t1y[l] * a1;
        const float pz = (blk->nz[l] * sap + blk->t0z[l] * a0) + blk->t1z[l] * a1;
        vax[l] -= px * ima;
        vay[l] -= py * ima;
        vaz[l] -= pz * ima;
        wax[l] -= blk->t0_iax[l] * a0 + blk->t1_iax[l] * a1;
        way[l] -= blk->t0_iay[l] * a0 + blk->t1_iay[l] * a1;
        waz[l] -= blk->t0_iaz[l] * a0 + blk->t1_iaz[l] * a1;
        const float wn     = -((wax[l] * blk->nx[l] + way[l] * blk->ny[l]) + waz[l] * blk->nz[l]);
        const float max_tw = max_f * blk->twist_r[l], old_j = blk->j_twist[l],
                    new_j = fminf(fmaxf(old_j - wn * blk->twist_m[l], -max_tw), max_tw), ap = new_j - old_j;
        blk->j_twist[l] = new_j;
        wax[l] -= blk->tw_iax[l] * ap;
        way[l] -= blk->tw_iay[l] * ap;
        waz[l] -= blk->tw_iaz[l] * ap;
    }
    vels[ia0].v = summa_spitball__v3(vax[0], vay[0], vaz[0]);
    vels[ia0].w = summa_spitball__v3(wax[0], way[0], waz[0]);
    vels[ia1].v = summa_spitball__v3(vax[1], vay[1], vaz[1]);
    vels[ia1].w = summa_spitball__v3(wax[1], way[1], waz[1]);
    vels[ia2].v = summa_spitball__v3(vax[2], vay[2], vaz[2]);
    vels[ia2].w = summa_spitball__v3(wax[2], way[2], waz[2]);
    vels[ia3].v = summa_spitball__v3(vax[3], vay[3], vaz[3]);
    vels[ia3].w = summa_spitball__v3(wax[3], way[3], waz[3]);
}
static SUMMA_SPITBALL__NOINLINE void
summa_spitball__solve_simd4_gen_static(SummaSpitballSolverVel* restrict const vels,
                                       SummaSpitballSimd4GenStaticBlk* restrict const blks,
                                       SummaSpitballSimd4NormPtStatic* restrict const pts,
                                       const size_t count,
                                       const bool   reverse) {
    if (!reverse) {
        for (size_t b = 0u; b < count; b++)
            summa_spitball__solve_simd4_gen_static_blk(vels, &blks[b], pts, false);
    } else {
        for (size_t b = count; b-- > 0u;)
            summa_spitball__solve_simd4_gen_static_blk(vels, &blks[b], pts, true);
    }
}
static SUMMA_SPITBALL__ALWAYS_INLINE bool
summa_spitball__solve_simd4_pos_sphere_blk(SummaSpitballSolverVel* restrict const pvels,
                                           const SummaSpitballSimd4SphereBlk* restrict const blk,
                                           const SummaSpitballSimd4Meta* restrict const meta) {
    if (!meta->has_pos) {
        return false;
    }
    const uint32_t ia0 = blk->ia[0], ia1 = blk->ia[1], ia2 = blk->ia[2], ia3 = blk->ia[3];
    const uint32_t ib0 = blk->ib[0], ib1 = blk->ib[1], ib2 = blk->ib[2], ib3 = blk->ib[3];

    float vax[4] = {pvels[ia0].v.x, pvels[ia1].v.x, pvels[ia2].v.x, pvels[ia3].v.x};
    float vay[4] = {pvels[ia0].v.y, pvels[ia1].v.y, pvels[ia2].v.y, pvels[ia3].v.y};
    float vaz[4] = {pvels[ia0].v.z, pvels[ia1].v.z, pvels[ia2].v.z, pvels[ia3].v.z};
    float vbx[4] = {pvels[ib0].v.x, pvels[ib1].v.x, pvels[ib2].v.x, pvels[ib3].v.x};
    float vby[4] = {pvels[ib0].v.y, pvels[ib1].v.y, pvels[ib2].v.y, pvels[ib3].v.y};
    float vbz[4] = {pvels[ib0].v.z, pvels[ib1].v.z, pvels[ib2].v.z, pvels[ib3].v.z};

    float djns[4];
    for (uint32_t l = 0u; l < 4u; l++) {
        const float pvn =
            (vbx[l] - vax[l]) * blk->nx[l] + (vby[l] - vay[l]) * blk->ny[l] + (vbz[l] - vaz[l]) * blk->nz[l];
        const float djn = fmaxf((meta->pos_bias[l] - pvn) * blk->nm[l], 0.0f);
        djns[l]         = djn;
        const float pa  = djn * blk->ima[l];
        const float pb  = djn * blk->imb[l];
        vax[l] -= blk->nx[l] * pa;
        vay[l] -= blk->ny[l] * pa;
        vaz[l] -= blk->nz[l] * pa;
        vbx[l] += blk->nx[l] * pb;
        vby[l] += blk->ny[l] * pb;
        vbz[l] += blk->nz[l] * pb;
    }
    if (djns[0] > 1e-6f || djns[1] > 1e-6f || djns[2] > 1e-6f || djns[3] > 1e-6f) {
        pvels[ia0].v = summa_spitball__v3(vax[0], vay[0], vaz[0]);
        pvels[ia1].v = summa_spitball__v3(vax[1], vay[1], vaz[1]);
        pvels[ia2].v = summa_spitball__v3(vax[2], vay[2], vaz[2]);
        pvels[ia3].v = summa_spitball__v3(vax[3], vay[3], vaz[3]);
        pvels[ib0].v = summa_spitball__v3(vbx[0], vby[0], vbz[0]);
        pvels[ib1].v = summa_spitball__v3(vbx[1], vby[1], vbz[1]);
        pvels[ib2].v = summa_spitball__v3(vbx[2], vby[2], vbz[2]);
        pvels[ib3].v = summa_spitball__v3(vbx[3], vby[3], vbz[3]);
        return true;
    }
    return false;
}

static SUMMA_SPITBALL__NOINLINE bool
summa_spitball__solve_simd4_pos_sphere(SummaSpitballSolverVel* restrict const pvels,
                                       const SummaSpitballSimd4SphereBlk* restrict const blks,
                                       const SummaSpitballSimd4Meta* restrict const metas,
                                       const size_t count,
                                       const bool   reverse) {
    bool any_applied = false;
    if (!reverse) {
        for (size_t b = 0u; b < count; b++) {
            if (summa_spitball__solve_simd4_pos_sphere_blk(pvels, &blks[b], &metas[b])) {
                any_applied = true;
            }
        }
    } else {
        for (size_t b = count; b-- > 0u;) {
            if (summa_spitball__solve_simd4_pos_sphere_blk(pvels, &blks[b], &metas[b])) {
                any_applied = true;
            }
        }
    }
    return any_applied;
}

static SUMMA_SPITBALL__ALWAYS_INLINE bool
summa_spitball__solve_simd4_pos_sphere_static_blk(SummaSpitballSolverVel* restrict const pvels,
                                                  const SummaSpitballSimd4SphereStaticBlk* restrict const blk,
                                                  const SummaSpitballSimd4Meta* restrict const meta) {
    if (!meta->has_pos) {
        return false;
    }
    const uint32_t ia0 = blk->ia[0], ia1 = blk->ia[1], ia2 = blk->ia[2], ia3 = blk->ia[3];

    float vax[4] = {pvels[ia0].v.x, pvels[ia1].v.x, pvels[ia2].v.x, pvels[ia3].v.x};
    float vay[4] = {pvels[ia0].v.y, pvels[ia1].v.y, pvels[ia2].v.y, pvels[ia3].v.y};
    float vaz[4] = {pvels[ia0].v.z, pvels[ia1].v.z, pvels[ia2].v.z, pvels[ia3].v.z};

    float djns[4];
    for (uint32_t l = 0u; l < 4u; l++) {
        const float pvn = -(vax[l] * blk->nx[l] + vay[l] * blk->ny[l] + vaz[l] * blk->nz[l]);
        const float djn = fmaxf((meta->pos_bias[l] - pvn) * blk->nm[l], 0.0f);
        djns[l]         = djn;
        const float pa  = djn * blk->ima[l];
        vax[l] -= blk->nx[l] * pa;
        vay[l] -= blk->ny[l] * pa;
        vaz[l] -= blk->nz[l] * pa;
    }
    if (djns[0] > 1e-6f || djns[1] > 1e-6f || djns[2] > 1e-6f || djns[3] > 1e-6f) {
        pvels[ia0].v = summa_spitball__v3(vax[0], vay[0], vaz[0]);
        pvels[ia1].v = summa_spitball__v3(vax[1], vay[1], vaz[1]);
        pvels[ia2].v = summa_spitball__v3(vax[2], vay[2], vaz[2]);
        pvels[ia3].v = summa_spitball__v3(vax[3], vay[3], vaz[3]);
        return true;
    }
    return false;
}

static SUMMA_SPITBALL__NOINLINE bool
summa_spitball__solve_simd4_pos_sphere_static(SummaSpitballSolverVel* restrict const pvels,
                                              const SummaSpitballSimd4SphereStaticBlk* restrict const blks,
                                              const SummaSpitballSimd4Meta* restrict const metas,
                                              const size_t count,
                                              const bool   reverse) {
    bool any_applied = false;
    if (!reverse) {
        for (size_t b = 0u; b < count; b++) {
            if (summa_spitball__solve_simd4_pos_sphere_static_blk(pvels, &blks[b], &metas[b])) {
                any_applied = true;
            }
        }
    } else {
        for (size_t b = count; b-- > 0u;) {
            if (summa_spitball__solve_simd4_pos_sphere_static_blk(pvels, &blks[b], &metas[b])) {
                any_applied = true;
            }
        }
    }
    return any_applied;
}

static SUMMA_SPITBALL__ALWAYS_INLINE bool
summa_spitball__solve_simd4_pos_gen1_blk(SummaSpitballSolverVel* restrict const pvels,
                                         const SummaSpitballSimd4Gen1Blk* restrict const blk,
                                         const SummaSpitballSimd4Meta* restrict const meta) {
    if (!meta->has_pos) {
        return false;
    }
    const uint32_t ia0 = blk->ia[0], ia1 = blk->ia[1], ia2 = blk->ia[2], ia3 = blk->ia[3];
    const uint32_t ib0 = blk->ib[0], ib1 = blk->ib[1], ib2 = blk->ib[2], ib3 = blk->ib[3];

    float vax[4] = {pvels[ia0].v.x, pvels[ia1].v.x, pvels[ia2].v.x, pvels[ia3].v.x};
    float vay[4] = {pvels[ia0].v.y, pvels[ia1].v.y, pvels[ia2].v.y, pvels[ia3].v.y};
    float vaz[4] = {pvels[ia0].v.z, pvels[ia1].v.z, pvels[ia2].v.z, pvels[ia3].v.z};
    float wax[4] = {pvels[ia0].w.x, pvels[ia1].w.x, pvels[ia2].w.x, pvels[ia3].w.x};
    float way[4] = {pvels[ia0].w.y, pvels[ia1].w.y, pvels[ia2].w.y, pvels[ia3].w.y};
    float waz[4] = {pvels[ia0].w.z, pvels[ia1].w.z, pvels[ia2].w.z, pvels[ia3].w.z};

    float vbx[4] = {pvels[ib0].v.x, pvels[ib1].v.x, pvels[ib2].v.x, pvels[ib3].v.x};
    float vby[4] = {pvels[ib0].v.y, pvels[ib1].v.y, pvels[ib2].v.y, pvels[ib3].v.y};
    float vbz[4] = {pvels[ib0].v.z, pvels[ib1].v.z, pvels[ib2].v.z, pvels[ib3].v.z};
    float wbx[4] = {pvels[ib0].w.x, pvels[ib1].w.x, pvels[ib2].w.x, pvels[ib3].w.x};
    float wby[4] = {pvels[ib0].w.y, pvels[ib1].w.y, pvels[ib2].w.y, pvels[ib3].w.y};
    float wbz[4] = {pvels[ib0].w.z, pvels[ib1].w.z, pvels[ib2].w.z, pvels[ib3].w.z};

    float djns[4];
    for (uint32_t l = 0u; l < 4u; l++) {
        const float pvn_l =
            ((vbx[l] - vax[l]) * blk->nx[l] + (vby[l] - vay[l]) * blk->ny[l]) + (vbz[l] - vaz[l]) * blk->nz[l];
        const float wa_j = (wax[l] * blk->j_ax[l] + way[l] * blk->j_ay[l]) + waz[l] * blk->j_az[l];
        const float wb_j = (wbx[l] * blk->j_bx[l] + wby[l] * blk->j_by[l]) + wbz[l] * blk->j_bz[l];
        const float pvn  = pvn_l + (wb_j - wa_j);
        const float djn  = fmaxf((meta->pos_bias[l] - pvn) * blk->nm[l], 0.0f);
        djns[l]          = djn;
        const float pa   = djn * blk->ima[l];
        const float pb   = djn * blk->imb[l];
        vax[l] -= blk->nx[l] * pa;
        vay[l] -= blk->ny[l] * pa;
        vaz[l] -= blk->nz[l] * pa;
        vbx[l] += blk->nx[l] * pb;
        vby[l] += blk->ny[l] * pb;
        vbz[l] += blk->nz[l] * pb;
        wax[l] -= blk->i_ax[l] * djn;
        way[l] -= blk->i_ay[l] * djn;
        waz[l] -= blk->i_az[l] * djn;
        wbx[l] += blk->i_bx[l] * djn;
        wby[l] += blk->i_by[l] * djn;
        wbz[l] += blk->i_bz[l] * djn;
    }

    if (djns[0] > 1e-6f || djns[1] > 1e-6f || djns[2] > 1e-6f || djns[3] > 1e-6f) {
        pvels[ia0].v = summa_spitball__v3(vax[0], vay[0], vaz[0]);
        pvels[ia0].w = summa_spitball__v3(wax[0], way[0], waz[0]);
        pvels[ia1].v = summa_spitball__v3(vax[1], vay[1], vaz[1]);
        pvels[ia1].w = summa_spitball__v3(wax[1], way[1], waz[1]);
        pvels[ia2].v = summa_spitball__v3(vax[2], vay[2], vaz[2]);
        pvels[ia2].w = summa_spitball__v3(wax[2], way[2], waz[2]);
        pvels[ia3].v = summa_spitball__v3(vax[3], vay[3], vaz[3]);
        pvels[ia3].w = summa_spitball__v3(wax[3], way[3], waz[3]);
        pvels[ib0].v = summa_spitball__v3(vbx[0], vby[0], vbz[0]);
        pvels[ib0].w = summa_spitball__v3(wbx[0], wby[0], wbz[0]);
        pvels[ib1].v = summa_spitball__v3(vbx[1], vby[1], vbz[1]);
        pvels[ib1].w = summa_spitball__v3(wbx[1], wby[1], wbz[1]);
        pvels[ib2].v = summa_spitball__v3(vbx[2], vby[2], vbz[2]);
        pvels[ib2].w = summa_spitball__v3(wbx[2], wby[2], wbz[2]);
        pvels[ib3].v = summa_spitball__v3(vbx[3], vby[3], vbz[3]);
        pvels[ib3].w = summa_spitball__v3(wbx[3], wby[3], wbz[3]);
        return true;
    }
    return false;
}

static SUMMA_SPITBALL__NOINLINE bool
summa_spitball__solve_simd4_pos_gen1(SummaSpitballSolverVel* restrict const pvels,
                                     const SummaSpitballSimd4Gen1Blk* restrict const blks,
                                     const SummaSpitballSimd4Meta* restrict const metas,
                                     const size_t count,
                                     const bool   reverse) {
    bool any_applied = false;
    if (!reverse) {
        for (size_t b = 0u; b < count; b++) {
            if (summa_spitball__solve_simd4_pos_gen1_blk(pvels, &blks[b], &metas[b])) {
                any_applied = true;
            }
        }
    } else {
        for (size_t b = count; b-- > 0u;) {
            if (summa_spitball__solve_simd4_pos_gen1_blk(pvels, &blks[b], &metas[b])) {
                any_applied = true;
            }
        }
    }
    return any_applied;
}

static SUMMA_SPITBALL__ALWAYS_INLINE void
summa_spitball__solve_simd4_pos_gen_pt(const SummaSpitballSimd4NormPt* restrict const pt,
                                       const SummaSpitballSimd4Float4* restrict const pb,
                                       const float k_lin[4],
                                       float       pvn_l[4],
                                       float       sum_djn[4],
                                       float       wax[4],
                                       float       way[4],
                                       float       waz[4],
                                       float       wbx[4],
                                       float       wby[4],
                                       float       wbz[4]) {
    for (uint32_t l = 0u; l < 4u; l++) {
        const float wa_j = (wax[l] * pt->j_ax[l] + way[l] * pt->j_ay[l]) + waz[l] * pt->j_az[l];
        const float wb_j = (wbx[l] * pt->j_bx[l] + wby[l] * pt->j_by[l]) + wbz[l] * pt->j_bz[l];
        const float djn  = fmaxf((pb->v[l] - (pvn_l[l] + (wb_j - wa_j))) * pt->nm[l], 0.0f);
        pvn_l[l] += djn * k_lin[l];
        sum_djn[l] += djn;
        wax[l] -= pt->i_ax[l] * djn;
        way[l] -= pt->i_ay[l] * djn;
        waz[l] -= pt->i_az[l] * djn;
        wbx[l] += pt->i_bx[l] * djn;
        wby[l] += pt->i_by[l] * djn;
        wbz[l] += pt->i_bz[l] * djn;
    }
}
static SUMMA_SPITBALL__ALWAYS_INLINE bool
summa_spitball__solve_simd4_pos_gen_n_blk(SummaSpitballSolverVel* restrict const pvels,
                                          const SummaSpitballSimd4GenBlk* restrict const blk,
                                          const SummaSpitballSimd4NormPt* restrict const mpts,
                                          const SummaSpitballSimd4Float4* restrict const mpb,
                                          const uint32_t pc,
                                          const bool     reverse_pts) {
    if (!blk->has_pos)
        return false;
    const uint32_t ia0 = blk->ia[0], ia1 = blk->ia[1], ia2 = blk->ia[2], ia3 = blk->ia[3], ib0 = blk->ib[0],
                   ib1 = blk->ib[1], ib2 = blk->ib[2], ib3 = blk->ib[3];
    float          pvn_l[4], k_lin[4], sum_djn[4]          = {0.0f, 0.0f, 0.0f, 0.0f};
    {
        const float dvx[4] = {pvels[ib0].v.x - pvels[ia0].v.x,
                              pvels[ib1].v.x - pvels[ia1].v.x,
                              pvels[ib2].v.x - pvels[ia2].v.x,
                              pvels[ib3].v.x - pvels[ia3].v.x};
        const float dvy[4] = {pvels[ib0].v.y - pvels[ia0].v.y,
                              pvels[ib1].v.y - pvels[ia1].v.y,
                              pvels[ib2].v.y - pvels[ia2].v.y,
                              pvels[ib3].v.y - pvels[ia3].v.y};
        const float dvz[4] = {pvels[ib0].v.z - pvels[ia0].v.z,
                              pvels[ib1].v.z - pvels[ia1].v.z,
                              pvels[ib2].v.z - pvels[ia2].v.z,
                              pvels[ib3].v.z - pvels[ia3].v.z};
        for (uint32_t l = 0u; l < 4u; l++) {
            pvn_l[l] = (dvx[l] * blk->nx[l] + dvy[l] * blk->ny[l]) + dvz[l] * blk->nz[l];
            k_lin[l] = blk->ima[l] + blk->imb[l];
        }
    }
    float wax[4] = {pvels[ia0].w.x, pvels[ia1].w.x, pvels[ia2].w.x, pvels[ia3].w.x},
          way[4] = {pvels[ia0].w.y, pvels[ia1].w.y, pvels[ia2].w.y, pvels[ia3].w.y},
          waz[4] = {pvels[ia0].w.z, pvels[ia1].w.z, pvels[ia2].w.z, pvels[ia3].w.z};
    float wbx[4] = {pvels[ib0].w.x, pvels[ib1].w.x, pvels[ib2].w.x, pvels[ib3].w.x},
          wby[4] = {pvels[ib0].w.y, pvels[ib1].w.y, pvels[ib2].w.y, pvels[ib3].w.y},
          wbz[4] = {pvels[ib0].w.z, pvels[ib1].w.z, pvels[ib2].w.z, pvels[ib3].w.z};
    if (!reverse_pts) {
        summa_spitball__solve_simd4_pos_gen_pt(&mpts[0], &mpb[0], k_lin, pvn_l, sum_djn, wax, way, waz, wbx, wby, wbz);
        summa_spitball__solve_simd4_pos_gen_pt(&mpts[1], &mpb[1], k_lin, pvn_l, sum_djn, wax, way, waz, wbx, wby, wbz);
        if (pc >= 3u)
            summa_spitball__solve_simd4_pos_gen_pt(
                &mpts[2], &mpb[2], k_lin, pvn_l, sum_djn, wax, way, waz, wbx, wby, wbz);
        if (pc >= 4u)
            summa_spitball__solve_simd4_pos_gen_pt(
                &mpts[3], &mpb[3], k_lin, pvn_l, sum_djn, wax, way, waz, wbx, wby, wbz);
    } else {
        if (pc >= 4u)
            summa_spitball__solve_simd4_pos_gen_pt(
                &mpts[3], &mpb[3], k_lin, pvn_l, sum_djn, wax, way, waz, wbx, wby, wbz);
        if (pc >= 3u)
            summa_spitball__solve_simd4_pos_gen_pt(
                &mpts[2], &mpb[2], k_lin, pvn_l, sum_djn, wax, way, waz, wbx, wby, wbz);
        summa_spitball__solve_simd4_pos_gen_pt(&mpts[1], &mpb[1], k_lin, pvn_l, sum_djn, wax, way, waz, wbx, wby, wbz);
        summa_spitball__solve_simd4_pos_gen_pt(&mpts[0], &mpb[0], k_lin, pvn_l, sum_djn, wax, way, waz, wbx, wby, wbz);
    }
    if ((sum_djn[0] + sum_djn[1] + sum_djn[2] + sum_djn[3]) <= 0.0f)
        return false;
    float vax[4] = {pvels[ia0].v.x, pvels[ia1].v.x, pvels[ia2].v.x, pvels[ia3].v.x},
          vay[4] = {pvels[ia0].v.y, pvels[ia1].v.y, pvels[ia2].v.y, pvels[ia3].v.y},
          vaz[4] = {pvels[ia0].v.z, pvels[ia1].v.z, pvels[ia2].v.z, pvels[ia3].v.z};
    float vbx[4] = {pvels[ib0].v.x, pvels[ib1].v.x, pvels[ib2].v.x, pvels[ib3].v.x},
          vby[4] = {pvels[ib0].v.y, pvels[ib1].v.y, pvels[ib2].v.y, pvels[ib3].v.y},
          vbz[4] = {pvels[ib0].v.z, pvels[ib1].v.z, pvels[ib2].v.z, pvels[ib3].v.z};
    for (uint32_t l = 0u; l < 4u; l++) {
        const float pa = sum_djn[l] * blk->ima[l], pb_v = sum_djn[l] * blk->imb[l];
        vax[l] -= blk->nx[l] * pa;
        vay[l] -= blk->ny[l] * pa;
        vaz[l] -= blk->nz[l] * pa;
        vbx[l] += blk->nx[l] * pb_v;
        vby[l] += blk->ny[l] * pb_v;
        vbz[l] += blk->nz[l] * pb_v;
    }
    pvels[ia0].v = summa_spitball__v3(vax[0], vay[0], vaz[0]);
    pvels[ia0].w = summa_spitball__v3(wax[0], way[0], waz[0]);
    pvels[ia1].v = summa_spitball__v3(vax[1], vay[1], vaz[1]);
    pvels[ia1].w = summa_spitball__v3(wax[1], way[1], waz[1]);
    pvels[ia2].v = summa_spitball__v3(vax[2], vay[2], vaz[2]);
    pvels[ia2].w = summa_spitball__v3(wax[2], way[2], waz[2]);
    pvels[ia3].v = summa_spitball__v3(vax[3], vay[3], vaz[3]);
    pvels[ia3].w = summa_spitball__v3(wax[3], way[3], waz[3]);
    pvels[ib0].v = summa_spitball__v3(vbx[0], vby[0], vbz[0]);
    pvels[ib0].w = summa_spitball__v3(wbx[0], wby[0], wbz[0]);
    pvels[ib1].v = summa_spitball__v3(vbx[1], vby[1], vbz[1]);
    pvels[ib1].w = summa_spitball__v3(wbx[1], wby[1], wbz[1]);
    pvels[ib2].v = summa_spitball__v3(vbx[2], vby[2], vbz[2]);
    pvels[ib2].w = summa_spitball__v3(wbx[2], wby[2], wbz[2]);
    pvels[ib3].v = summa_spitball__v3(vbx[3], vby[3], vbz[3]);
    pvels[ib3].w = summa_spitball__v3(wbx[3], wby[3], wbz[3]);
    return true;
}
static SUMMA_SPITBALL__NOINLINE bool
summa_spitball__solve_simd4_pos_gen2(SummaSpitballSolverVel* restrict const pvels,
                                     const SummaSpitballSimd4GenBlk* restrict const blks,
                                     const SummaSpitballSimd4NormPt* restrict const pts,
                                     const SummaSpitballSimd4Float4* restrict const pos_bias,
                                     const size_t count,
                                     const bool   reverse) {
    bool any = false;
    if (!reverse) {
        for (size_t b = 0u; b < count; b++)
            if (summa_spitball__solve_simd4_pos_gen_n_blk(
                    pvels, &blks[b], &pts[blks[b].pt_off], &pos_bias[blks[b].pt_off], 2u, false))
                any = true;
    } else {
        for (size_t b = count; b-- > 0u;)
            if (summa_spitball__solve_simd4_pos_gen_n_blk(
                    pvels, &blks[b], &pts[blks[b].pt_off], &pos_bias[blks[b].pt_off], 2u, true))
                any = true;
    }
    return any;
}
static SUMMA_SPITBALL__NOINLINE bool
summa_spitball__solve_simd4_pos_gen3(SummaSpitballSolverVel* restrict const pvels,
                                     const SummaSpitballSimd4GenBlk* restrict const blks,
                                     const SummaSpitballSimd4NormPt* restrict const pts,
                                     const SummaSpitballSimd4Float4* restrict const pos_bias,
                                     const size_t count,
                                     const bool   reverse) {
    bool any = false;
    if (!reverse) {
        for (size_t b = 0u; b < count; b++)
            if (summa_spitball__solve_simd4_pos_gen_n_blk(
                    pvels, &blks[b], &pts[blks[b].pt_off], &pos_bias[blks[b].pt_off], 3u, false))
                any = true;
    } else {
        for (size_t b = count; b-- > 0u;)
            if (summa_spitball__solve_simd4_pos_gen_n_blk(
                    pvels, &blks[b], &pts[blks[b].pt_off], &pos_bias[blks[b].pt_off], 3u, true))
                any = true;
    }
    return any;
}
static SUMMA_SPITBALL__NOINLINE bool
summa_spitball__solve_simd4_pos_gen4(SummaSpitballSolverVel* restrict const pvels,
                                     const SummaSpitballSimd4GenBlk* restrict const blks,
                                     const SummaSpitballSimd4NormPt* restrict const pts,
                                     const SummaSpitballSimd4Float4* restrict const pos_bias,
                                     const size_t count,
                                     const bool   reverse) {
    bool any = false;
    if (!reverse) {
        for (size_t b = 0u; b < count; b++)
            if (summa_spitball__solve_simd4_pos_gen_n_blk(
                    pvels, &blks[b], &pts[blks[b].pt_off], &pos_bias[blks[b].pt_off], 4u, false))
                any = true;
    } else {
        for (size_t b = count; b-- > 0u;)
            if (summa_spitball__solve_simd4_pos_gen_n_blk(
                    pvels, &blks[b], &pts[blks[b].pt_off], &pos_bias[blks[b].pt_off], 4u, true))
                any = true;
    }
    return any;
}
static SUMMA_SPITBALL__NOINLINE bool
summa_spitball__solve_simd4_pos_gen_static(SummaSpitballSolverVel* restrict const pvels,
                                           const SummaSpitballSimd4GenStaticBlk* restrict const blks,
                                           const SummaSpitballSimd4NormPtStatic* restrict const pts,
                                           const SummaSpitballSimd4Float4* restrict const pos_bias,
                                           const size_t count,
                                           const bool   reverse) {
    bool any = false;
    for (size_t step = 0u; step < count; step++) {
        const size_t b                                           = reverse ? (count - 1u - step) : step;
        const SummaSpitballSimd4GenStaticBlk* restrict const blk = &blks[b];
        if (!blk->has_pos)
            continue;
        const uint32_t ia0 = blk->ia[0], ia1 = blk->ia[1], ia2 = blk->ia[2], ia3 = blk->ia[3];
        float          vax[4] = {pvels[ia0].v.x, pvels[ia1].v.x, pvels[ia2].v.x, pvels[ia3].v.x},
                       vay[4] = {pvels[ia0].v.y, pvels[ia1].v.y, pvels[ia2].v.y, pvels[ia3].v.y},
                       vaz[4] = {pvels[ia0].v.z, pvels[ia1].v.z, pvels[ia2].v.z, pvels[ia3].v.z};
        float          wax[4] = {pvels[ia0].w.x, pvels[ia1].w.x, pvels[ia2].w.x, pvels[ia3].w.x},
                       way[4] = {pvels[ia0].w.y, pvels[ia1].w.y, pvels[ia2].w.y, pvels[ia3].w.y},
                       waz[4] = {pvels[ia0].w.z, pvels[ia1].w.z, pvels[ia2].w.z, pvels[ia3].w.z};
        float          pvn_l[4], sum_djn[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        for (uint32_t l = 0u; l < 4u; l++)
            pvn_l[l] = -((vax[l] * blk->nx[l] + vay[l] * blk->ny[l]) + vaz[l] * blk->nz[l]);
        const uint32_t pc                                   = blk->pt_cnt;
        const SummaSpitballSimd4NormPtStatic* restrict mpts = &pts[blk->pt_off];
        const SummaSpitballSimd4Float4* restrict mpb        = &pos_bias[blk->pt_off];
        for (uint32_t p_step = 0u; p_step < pc; p_step++) {
            const uint32_t p                                  = reverse ? (pc - 1u - p_step) : p_step;
            const SummaSpitballSimd4NormPtStatic* restrict pt = &mpts[p];
            const SummaSpitballSimd4Float4* restrict pb       = &mpb[p];
            for (uint32_t l = 0u; l < 4u; l++) {
                const float wa_j = (wax[l] * pt->j_ax[l] + way[l] * pt->j_ay[l]) + waz[l] * pt->j_az[l];
                const float djn  = fmaxf((pb->v[l] - (pvn_l[l] - wa_j)) * pt->nm[l], 0.0f);
                pvn_l[l] += djn * blk->ima[l];
                sum_djn[l] += djn;
                wax[l] -= pt->i_ax[l] * djn;
                way[l] -= pt->i_ay[l] * djn;
                waz[l] -= pt->i_az[l] * djn;
            }
        }
        if ((sum_djn[0] + sum_djn[1] + sum_djn[2] + sum_djn[3]) <= 0.0f)
            continue;
        any = true;
        for (uint32_t l = 0u; l < 4u; l++) {
            const float pa = sum_djn[l] * blk->ima[l];
            vax[l] -= blk->nx[l] * pa;
            vay[l] -= blk->ny[l] * pa;
            vaz[l] -= blk->nz[l] * pa;
        }
        pvels[ia0].v = summa_spitball__v3(vax[0], vay[0], vaz[0]);
        pvels[ia0].w = summa_spitball__v3(wax[0], way[0], waz[0]);
        pvels[ia1].v = summa_spitball__v3(vax[1], vay[1], vaz[1]);
        pvels[ia1].w = summa_spitball__v3(wax[1], way[1], waz[1]);
        pvels[ia2].v = summa_spitball__v3(vax[2], vay[2], vaz[2]);
        pvels[ia2].w = summa_spitball__v3(wax[2], way[2], waz[2]);
        pvels[ia3].v = summa_spitball__v3(vax[3], vay[3], vaz[3]);
        pvels[ia3].w = summa_spitball__v3(wax[3], way[3], waz[3]);
    }
    return any;
}
static SUMMA_SPITBALL__NOINLINE void summa_spitball__solve_contacts_velocity(SummaSpitballWorld* const world,
                                                                             const bool                reverse) {
    if (world->simd_sphere_blk_count > 0u) {
        summa_spitball__solve_simd4_sphere(
            world->solver_vels, world->simd_sphere_blks, world->simd_sphere_blk_count, reverse);
    }
    if (world->simd_sphere_st_blk_count > 0u) {
        summa_spitball__solve_simd4_sphere_static(
            world->solver_vels, world->simd_sphere_st_blks, world->simd_sphere_st_blk_count, reverse);
    }
    if (world->simd_gen1_blk_count > 0u) {
        summa_spitball__solve_simd4_gen1(
            world->solver_vels, world->simd_gen1_blks, world->simd_gen1_blk_count, reverse);
    }
    if (!reverse) {
        if (world->simd_gen_pc_cnt[2] > 0u)
            summa_spitball__solve_simd4_gen2(world->solver_vels,
                                             &world->simd_gen_blks[world->simd_gen_pc_off[2]],
                                             world->simd_gen_pts,
                                             world->simd_gen_pc_cnt[2],
                                             false);
        if (world->simd_gen_pc_cnt[3] > 0u)
            summa_spitball__solve_simd4_gen3(world->solver_vels,
                                             &world->simd_gen_blks[world->simd_gen_pc_off[3]],
                                             world->simd_gen_pts,
                                             world->simd_gen_pc_cnt[3],
                                             false);
        if (world->simd_gen_pc_cnt[4] > 0u)
            summa_spitball__solve_simd4_gen4(world->solver_vels,
                                             &world->simd_gen_blks[world->simd_gen_pc_off[4]],
                                             world->simd_gen_pts,
                                             world->simd_gen_pc_cnt[4],
                                             false);
        if (world->simd_gen_st_blk_count > 0u)
            summa_spitball__solve_simd4_gen_static(world->solver_vels,
                                                   world->simd_gen_st_blks,
                                                   world->simd_gen_st_pts,
                                                   world->simd_gen_st_blk_count,
                                                   false);
    } else {
        if (world->simd_gen_st_blk_count > 0u)
            summa_spitball__solve_simd4_gen_static(world->solver_vels,
                                                   world->simd_gen_st_blks,
                                                   world->simd_gen_st_pts,
                                                   world->simd_gen_st_blk_count,
                                                   true);
        if (world->simd_gen_pc_cnt[4] > 0u)
            summa_spitball__solve_simd4_gen4(world->solver_vels,
                                             &world->simd_gen_blks[world->simd_gen_pc_off[4]],
                                             world->simd_gen_pts,
                                             world->simd_gen_pc_cnt[4],
                                             true);
        if (world->simd_gen_pc_cnt[3] > 0u)
            summa_spitball__solve_simd4_gen3(world->solver_vels,
                                             &world->simd_gen_blks[world->simd_gen_pc_off[3]],
                                             world->simd_gen_pts,
                                             world->simd_gen_pc_cnt[3],
                                             true);
        if (world->simd_gen_pc_cnt[2] > 0u)
            summa_spitball__solve_simd4_gen2(world->solver_vels,
                                             &world->simd_gen_blks[world->simd_gen_pc_off[2]],
                                             world->simd_gen_pts,
                                             world->simd_gen_pc_cnt[2],
                                             true);
    }

    const size_t sm_n = world->solver_manifold_count;
    if (sm_n == 0u) {
        return;
    }

    SummaSpitballSolverVel* const            vels = world->solver_vels;
    const SummaSpitballSolverManifold* const sms  = world->solver_manifolds;
    SummaSpitballSolverContactPt* const      pts  = world->solver_pts;

    for (size_t step = 0u; step < sm_n; step++) {
        const size_t                             m    = reverse ? (sm_n - 1u - step) : step;
        const SummaSpitballSolverManifold* const sm   = &sms[m];
        SummaSpitballSolverVel* const            sv_a = &vels[sm->idx_a];
        SummaSpitballSolverVel* const            sv_b = &vels[sm->idx_b];

        SummaSpitballVec3 va = sv_a->v;
        SummaSpitballVec3 wa = sv_a->w;
        SummaSpitballVec3 vb = sv_b->v;
        SummaSpitballVec3 wb = sv_b->w;

        const SummaSpitballVec3 n     = sm->n;
        const SummaSpitballVec3 t0    = sm->t0;
        const SummaSpitballVec3 t1    = sm->t1;
        const SummaSpitballVec3 ima_n = sm->inv_m_a_n;
        const SummaSpitballVec3 imb_n = sm->inv_m_b_n;
        const SummaSpitballVec3 ima_0 = sm->inv_m_a_t0;
        const SummaSpitballVec3 imb_0 = sm->inv_m_b_t0;
        const SummaSpitballVec3 ima_1 = sm->inv_m_a_t1;
        const SummaSpitballVec3 imb_1 = sm->inv_m_b_t1;
        const float             mu    = sm->friction;

        SummaSpitballSolverContactPt* const mpts = &pts[sm->pt_offset];
        const uint32_t                      pc   = sm->point_count;

        for (uint32_t p_step = 0u; p_step < pc; p_step++) {
            const uint32_t                      i  = reverse ? (pc - 1u - p_step) : p_step;
            SummaSpitballSolverContactPt* const pt = &mpts[i];
            const SummaSpitballVec3             ra = pt->ra;
            const SummaSpitballVec3             rb = pt->rb;

            /* 1. Normal impulse. */
            const SummaSpitballVec3 dv =
                summa_spitball__v3_sub(summa_spitball__v3_add(vb, summa_spitball__v3_cross(wb, rb)),
                                       summa_spitball__v3_add(va, summa_spitball__v3_cross(wa, ra)));
            const float vn       = summa_spitball__v3_dot(dv, n);
            const float djn      = -(vn + pt->restitution_bias) * pt->normal_mass;
            const float old_jn   = pt->jn;
            const float new_jn   = fmaxf(old_jn + djn, 0.0f);
            const float apply_jn = new_jn - old_jn;
            pt->jn               = new_jn;

            if (apply_jn != 0.0f) {
                va = summa_spitball__v3_sub(va, summa_spitball__v3_scale(ima_n, apply_jn));
                wa = summa_spitball__v3_sub(wa, summa_spitball__v3_scale(pt->i_ra_x_n, apply_jn));
                vb = summa_spitball__v3_add(vb, summa_spitball__v3_scale(imb_n, apply_jn));
                wb = summa_spitball__v3_add(wb, summa_spitball__v3_scale(pt->i_rb_x_n, apply_jn));
            }

            /* 2. 2-tangent isotropic Coulomb friction cone. */
            const SummaSpitballVec3 dv2 =
                summa_spitball__v3_sub(summa_spitball__v3_add(vb, summa_spitball__v3_cross(wb, rb)),
                                       summa_spitball__v3_add(va, summa_spitball__v3_cross(wa, ra)));
            const float djt0   = -summa_spitball__v3_dot(dv2, t0) * pt->tangent_mass0;
            const float djt1   = -summa_spitball__v3_dot(dv2, t1) * pt->tangent_mass1;
            float       new_t0 = pt->jt0 + djt0;
            float       new_t1 = pt->jt1 + djt1;
            const float max_f  = mu * new_jn;
            const float t_sq   = new_t0 * new_t0 + new_t1 * new_t1;
            if (t_sq > max_f * max_f) {
                const float t_len = sqrtf(t_sq);
                const float scale = (t_len > 1e-12f) ? (max_f / t_len) : 0.0f;
                new_t0 *= scale;
                new_t1 *= scale;
            }
            const float apply_t0 = new_t0 - pt->jt0;
            const float apply_t1 = new_t1 - pt->jt1;
            pt->jt0              = new_t0;
            pt->jt1              = new_t1;

            if (apply_t0 != 0.0f || apply_t1 != 0.0f) {
                va = summa_spitball__v3_sub(va,
                                            summa_spitball__v3_add(summa_spitball__v3_scale(ima_0, apply_t0),
                                                                   summa_spitball__v3_scale(ima_1, apply_t1)));
                wa = summa_spitball__v3_sub(wa,
                                            summa_spitball__v3_add(summa_spitball__v3_scale(pt->i_ra_x_t0, apply_t0),
                                                                   summa_spitball__v3_scale(pt->i_ra_x_t1, apply_t1)));
                vb = summa_spitball__v3_add(vb,
                                            summa_spitball__v3_add(summa_spitball__v3_scale(imb_0, apply_t0),
                                                                   summa_spitball__v3_scale(imb_1, apply_t1)));
                wb = summa_spitball__v3_add(wb,
                                            summa_spitball__v3_add(summa_spitball__v3_scale(pt->i_rb_x_t0, apply_t0),
                                                                   summa_spitball__v3_scale(pt->i_rb_x_t1, apply_t1)));
            }
        }

        sv_a->v = va;
        sv_a->w = wa;
        sv_b->v = vb;
        sv_b->w = wb;
    }
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__writeback_contacts_impulses(SummaSpitballWorld* const world) {
    for (size_t b = 0u; b < world->simd_sphere_blk_count; b++) {
        const SummaSpitballSimd4SphereBlk* const blk  = &world->simd_sphere_blks[b];
        const SummaSpitballSimd4Meta* const      meta = &world->simd_sphere_meta[b];
        for (uint32_t l = 0u; l < 4u; l++) {
            const uint32_t mi = meta->man_idx[l];
            if (mi == UINT32_MAX) {
                break;
            }
            SummaSpitballManifoldEntry* const me  = &world->manifolds[mi];
            me->manifold.points[0].normal_impulse = blk->jn[l];
            me->sphere_jt                         = summa_spitball__v3(blk->jtx[l], blk->jty[l], blk->jtz[l]);
            me->has_sphere_jt                     = true;
        }
    }

    for (size_t b = 0u; b < world->simd_sphere_st_blk_count; b++) {
        const SummaSpitballSimd4SphereStaticBlk* const blk  = &world->simd_sphere_st_blks[b];
        const SummaSpitballSimd4Meta* const            meta = &world->simd_sphere_st_meta[b];
        for (uint32_t l = 0u; l < 4u; l++) {
            const uint32_t mi = meta->man_idx[l];
            if (mi == UINT32_MAX) {
                break;
            }
            SummaSpitballManifoldEntry* const me  = &world->manifolds[mi];
            const float                       s   = (meta->pt_cnt[l] != 0u) ? -1.0f : 1.0f;
            me->manifold.points[0].normal_impulse = blk->jn[l];
            me->sphere_jt     = summa_spitball__v3(s * blk->jtx[l], s * blk->jty[l], s * blk->jtz[l]);
            me->has_sphere_jt = true;
        }
    }

    for (size_t b = 0u; b < world->simd_gen1_blk_count; b++) {
        const SummaSpitballSimd4Gen1Blk* const blk  = &world->simd_gen1_blks[b];
        const SummaSpitballSimd4Meta* const    meta = &world->simd_gen1_meta[b];
        for (uint32_t l = 0u; l < 4u; l++) {
            const uint32_t mi = meta->man_idx[l];
            if (mi == UINT32_MAX) {
                break;
            }
            SummaSpitballManifoldEntry* const me = &world->manifolds[mi];
            SummaSpitballContactPoint* const  cp = &me->manifold.points[0];
            cp->normal_impulse                   = blk->jn[l];
            cp->tangent_impulse0                 = blk->jt0[l];
            cp->tangent_impulse1                 = blk->jt1[l];
            me->has_sphere_jt                    = false;
        }
    }

    for (size_t b = 0u; b < world->simd_gen_blk_count; b++) {
        const SummaSpitballSimd4GenBlk* const blk    = &world->simd_gen_blks[b];
        const SummaSpitballSimd4Meta* const   meta   = &world->simd_gen_meta[b];
        const SummaSpitballSimd4NormPt* const pts    = &world->simd_gen_pts[blk->pt_off];
        const uint32_t                        pc     = blk->pt_cnt;
        const float                           inv_pc = (pc > 0u) ? (1.0f / (float)pc) : 0.0f;
        for (uint32_t l = 0u; l < 4u; l++) {
            const uint32_t mi = meta->man_idx[l];
            if (mi == UINT32_MAX) {
                break;
            }
            SummaSpitballManifoldEntry* const   me  = &world->manifolds[mi];
            SummaSpitballContactManifold* const man = &me->manifold;
            const float                         jt0 = blk->jt0[l] * inv_pc;
            const float                         jt1 = blk->jt1[l] * inv_pc;
            for (uint32_t p = 0u; p < pc; p++) {
                man->points[p].normal_impulse   = pts[p].jn[l];
                man->points[p].tangent_impulse0 = jt0;
                man->points[p].tangent_impulse1 = jt1;
            }
            me->twist_impulse = blk->j_twist[l];
            me->has_sphere_jt = false;
        }
    }
    for (size_t b = 0u; b < world->simd_gen_st_blk_count; b++) {
        const SummaSpitballSimd4GenStaticBlk* const blk  = &world->simd_gen_st_blks[b];
        const SummaSpitballSimd4Meta* const         meta = &world->simd_gen_st_meta[b];
        const SummaSpitballSimd4NormPtStatic* const pts  = &world->simd_gen_st_pts[blk->pt_off];
        for (uint32_t l = 0u; l < 4u; l++) {
            const uint32_t mi = meta->man_idx[l];
            if (mi == UINT32_MAX)
                break;
            SummaSpitballManifoldEntry* const   me      = &world->manifolds[mi];
            SummaSpitballContactManifold* const man     = &me->manifold;
            const uint32_t                      lpc     = (uint32_t)(meta->pt_cnt[l] & 0x0Fu);
            const bool                          flipped = (meta->pt_cnt[l] & 0x80u) != 0u;
            const float inv_pc = (lpc > 0u) ? (1.0f / (float)lpc) : 0.0f, jt0 = blk->jt0[l] * inv_pc,
                        jt1 = blk->jt1[l] * inv_pc;
            for (uint32_t p = 0u; p < lpc; p++) {
                man->points[p].normal_impulse   = pts[p].jn[l];
                man->points[p].tangent_impulse0 = jt0;
                man->points[p].tangent_impulse1 = jt1;
            }
            me->twist_impulse = flipped ? -blk->j_twist[l] : blk->j_twist[l];
            me->has_sphere_jt = false;
        }
    }
    const SummaSpitballSolverManifold* const  sms = world->solver_manifolds;
    const SummaSpitballSolverContactPt* const pts = world->solver_pts;
    const size_t                              smn = world->solver_manifold_count;
    for (size_t m = 0u; m < smn; m++) {
        const SummaSpitballSolverManifold* const  sm   = &sms[m];
        SummaSpitballContactManifold* const       man  = &world->manifolds[sm->manifold_idx].manifold;
        const SummaSpitballSolverContactPt* const mpts = &pts[sm->pt_offset];
        for (uint32_t i = 0u; i < sm->point_count; i++) {
            man->points[i].normal_impulse   = mpts[i].jn;
            man->points[i].tangent_impulse0 = mpts[i].jt0;
            man->points[i].tangent_impulse1 = mpts[i].jt1;
        }
    }
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__solve_contacts_position(SummaSpitballWorld* const world,
                                                                             const float               sub_dt) {
    if (sub_dt <= 0.0f || !world->solver_has_pos_error) {
        return;
    }

    SummaSpitballSolverVel* const             pvels = world->solver_pseudo_vels;
    const SummaSpitballSolverManifold* const  sms   = world->solver_manifolds;
    const SummaSpitballSolverContactPt* const pts   = world->solver_pts;
    const size_t                              sm_n  = world->solver_manifold_count;

    for (uint32_t iter = 0u; iter < world->config.position_iterations; iter++) {
        const bool reverse   = (iter & 1u) != 0u;
        bool       any_moved = false;

        if (world->simd_sphere_blk_count > 0u) {
            if (summa_spitball__solve_simd4_pos_sphere(
                    pvels, world->simd_sphere_blks, world->simd_sphere_meta, world->simd_sphere_blk_count, reverse)) {
                any_moved = true;
            }
        }
        if (world->simd_sphere_st_blk_count > 0u) {
            if (summa_spitball__solve_simd4_pos_sphere_static(pvels,
                                                              world->simd_sphere_st_blks,
                                                              world->simd_sphere_st_meta,
                                                              world->simd_sphere_st_blk_count,
                                                              reverse)) {
                any_moved = true;
            }
        }
        if (world->simd_gen1_blk_count > 0u) {
            if (summa_spitball__solve_simd4_pos_gen1(
                    pvels, world->simd_gen1_blks, world->simd_gen1_meta, world->simd_gen1_blk_count, reverse)) {
                any_moved = true;
            }
        }
        if (!reverse) {
            if (world->simd_gen_pc_cnt[2] > 0u &&
                summa_spitball__solve_simd4_pos_gen2(pvels,
                                                     &world->simd_gen_blks[world->simd_gen_pc_off[2]],
                                                     world->simd_gen_pts,
                                                     world->simd_gen_pos_bias,
                                                     world->simd_gen_pc_cnt[2],
                                                     false))
                any_moved = true;
            if (world->simd_gen_pc_cnt[3] > 0u &&
                summa_spitball__solve_simd4_pos_gen3(pvels,
                                                     &world->simd_gen_blks[world->simd_gen_pc_off[3]],
                                                     world->simd_gen_pts,
                                                     world->simd_gen_pos_bias,
                                                     world->simd_gen_pc_cnt[3],
                                                     false))
                any_moved = true;
            if (world->simd_gen_pc_cnt[4] > 0u &&
                summa_spitball__solve_simd4_pos_gen4(pvels,
                                                     &world->simd_gen_blks[world->simd_gen_pc_off[4]],
                                                     world->simd_gen_pts,
                                                     world->simd_gen_pos_bias,
                                                     world->simd_gen_pc_cnt[4],
                                                     false))
                any_moved = true;
            if (world->simd_gen_st_blk_count > 0u &&
                summa_spitball__solve_simd4_pos_gen_static(pvels,
                                                           world->simd_gen_st_blks,
                                                           world->simd_gen_st_pts,
                                                           world->simd_gen_st_pos_bias,
                                                           world->simd_gen_st_blk_count,
                                                           false))
                any_moved = true;
        } else {
            if (world->simd_gen_st_blk_count > 0u &&
                summa_spitball__solve_simd4_pos_gen_static(pvels,
                                                           world->simd_gen_st_blks,
                                                           world->simd_gen_st_pts,
                                                           world->simd_gen_st_pos_bias,
                                                           world->simd_gen_st_blk_count,
                                                           true))
                any_moved = true;
            if (world->simd_gen_pc_cnt[4] > 0u &&
                summa_spitball__solve_simd4_pos_gen4(pvels,
                                                     &world->simd_gen_blks[world->simd_gen_pc_off[4]],
                                                     world->simd_gen_pts,
                                                     world->simd_gen_pos_bias,
                                                     world->simd_gen_pc_cnt[4],
                                                     true))
                any_moved = true;
            if (world->simd_gen_pc_cnt[3] > 0u &&
                summa_spitball__solve_simd4_pos_gen3(pvels,
                                                     &world->simd_gen_blks[world->simd_gen_pc_off[3]],
                                                     world->simd_gen_pts,
                                                     world->simd_gen_pos_bias,
                                                     world->simd_gen_pc_cnt[3],
                                                     true))
                any_moved = true;
            if (world->simd_gen_pc_cnt[2] > 0u &&
                summa_spitball__solve_simd4_pos_gen2(pvels,
                                                     &world->simd_gen_blks[world->simd_gen_pc_off[2]],
                                                     world->simd_gen_pts,
                                                     world->simd_gen_pos_bias,
                                                     world->simd_gen_pc_cnt[2],
                                                     true))
                any_moved = true;
        }

        for (size_t step = 0u; step < sm_n; step++) {
            const size_t                             m    = reverse ? (sm_n - 1u - step) : step;
            const SummaSpitballSolverManifold* const sm   = &sms[m];
            SummaSpitballSolverVel* const            pv_a = &pvels[sm->idx_a];
            SummaSpitballSolverVel* const            pv_b = &pvels[sm->idx_b];

            SummaSpitballVec3 pva = pv_a->v;
            SummaSpitballVec3 pwa = pv_a->w;
            SummaSpitballVec3 pvb = pv_b->v;
            SummaSpitballVec3 pwb = pv_b->w;

            const SummaSpitballVec3                   n     = sm->n;
            const SummaSpitballVec3                   ima_n = sm->inv_m_a_n;
            const SummaSpitballVec3                   imb_n = sm->inv_m_b_n;
            const SummaSpitballSolverContactPt* const mpts  = &pts[sm->pt_offset];
            const uint32_t                            pc    = sm->point_count;

            for (uint32_t p_step = 0u; p_step < pc; p_step++) {
                const uint32_t                            i  = reverse ? (pc - 1u - p_step) : p_step;
                const SummaSpitballSolverContactPt* const pt = &mpts[i];
                const SummaSpitballVec3                   ra = pt->ra;
                const SummaSpitballVec3                   rb = pt->rb;

                const SummaSpitballVec3 dv =
                    summa_spitball__v3_sub(summa_spitball__v3_add(pvb, summa_spitball__v3_cross(pwb, rb)),
                                           summa_spitball__v3_add(pva, summa_spitball__v3_cross(pwa, ra)));
                const float pvn = summa_spitball__v3_dot(dv, n);
                const float djn = (pt->pos_bias - pvn) * pt->normal_mass;
                if (djn <= 0.0f) {
                    continue;
                }
                if (djn > 1e-6f) {
                    any_moved = true;
                }
                pva = summa_spitball__v3_sub(pva, summa_spitball__v3_scale(ima_n, djn));
                pwa = summa_spitball__v3_sub(pwa, summa_spitball__v3_scale(pt->i_ra_x_n, djn));
                pvb = summa_spitball__v3_add(pvb, summa_spitball__v3_scale(imb_n, djn));
                pwb = summa_spitball__v3_add(pwb, summa_spitball__v3_scale(pt->i_rb_x_n, djn));
            }

            pv_a->v = pva;
            pv_a->w = pwa;
            pv_b->v = pvb;
            pv_b->w = pwb;
        }

        if (!any_moved) {
            break;
        }
    }
}

/* ── Joints Prepare & Solve ──────────────────────────────────────────────── */

static float summa_spitball__compute_hinge_angle_bodies(const SummaSpitballJoint* const   j,
                                                        const SummaSpitballSimBody* const a,
                                                        const SummaSpitballSimBody* const b) {
    const SummaSpitballVec3 ax =
        summa_spitball_vec3_normalize(summa_spitball_transform_dir(a->transform, j->local_axis_a));
    const SummaSpitballVec3 ua =
        summa_spitball_vec3_normalize(summa_spitball_transform_dir(a->transform, j->local_u_a));
    const SummaSpitballVec3 va = summa_spitball__v3_cross(ax, ua);
    const SummaSpitballVec3 ub =
        summa_spitball_vec3_normalize(summa_spitball_transform_dir(b->transform, j->local_u_b));
    const float raw = atan2f(summa_spitball__v3_dot(ub, va), summa_spitball__v3_dot(ub, ua));
    if (!j->has_prev_hinge_angle) {
        return raw;
    }
    /* Unwrap continuous angle relative to previous tracked angle to avoid +/-pi wrap snaps. */
    float       delta = raw - j->prev_hinge_angle;
    const float two_p = 2.0f * SUMMA_SPITBALL_PI;
    while (delta > SUMMA_SPITBALL_PI) {
        delta -= two_p;
    }
    while (delta < -SUMMA_SPITBALL_PI) {
        delta += two_p;
    }
    return j->prev_hinge_angle + delta;
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__prepare_joints(SummaSpitballWorld* const world,
                                                                    const float               sub_dt) {
    world->active_joint_count = 0u;
    if (world->joint_count == 0u) {
        return;
    }

    const float warm       = world->config.warm_start_scale;
    const float beta       = world->config.baumgarte_beta;
    const float inv_dt     = (sub_dt > 0.0f) ? (1.0f / sub_dt) : 0.0f;
    const float limit_slop = 0.002f;

    for (size_t ji = 0u; ji < world->joint_cap; ji++) {
        SummaSpitballJoint* const j = &world->joints[ji];
        if (!j->alive) {
            continue;
        }
        SummaSpitballSimBody* const a = summa_spitball__get_sim_body_mut(world, j->body_a);
        SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, j->body_b);
        if (a == nullptr || b == nullptr) {
            continue;
        }
        if ((a->type != SUMMA_SPITBALL_BODY_DYNAMIC || a->is_sleeping) &&
            (b->type != SUMMA_SPITBALL_BODY_DYNAMIC || b->is_sleeping)) {
            continue;
        }

        j->idx_a = j->body_a.index;
        j->idx_b = j->body_b.index;

        if (world->active_joint_count == world->active_joint_cap) {
            const size_t next_cap = (world->active_joint_cap == 0u) ? 32u : world->active_joint_cap * 2u;
            uint32_t*    next = (uint32_t*)summa_spitball__realloc(world->active_joints, next_cap, sizeof(uint32_t));
            if (next != nullptr) {
                world->active_joints    = next;
                world->active_joint_cap = next_cap;
            }
        }
        if (world->active_joint_count < world->active_joint_cap) {
            world->active_joints[world->active_joint_count++] = (uint32_t)ji;
        }

        SummaSpitballSolverVel* const sv_a = &world->solver_vels[j->idx_a];
        SummaSpitballSolverVel* const sv_b = &world->solver_vels[j->idx_b];

        j->r_a                     = summa_spitball_transform_dir(a->transform, j->local_anchor_a);
        j->r_b                     = summa_spitball_transform_dir(b->transform, j->local_anchor_b);
        const SummaSpitballVec3 pa = summa_spitball__v3_add(a->transform.position, j->r_a);
        const SummaSpitballVec3 pb = summa_spitball__v3_add(b->transform.position, j->r_b);

        switch (j->type) {
        case SUMMA_SPITBALL_JOINT_POINT: {
            const SummaSpitballMat3 k = summa_spitball__point_k_matrix(a, b, j->r_a, j->r_b);
            if (!summa_spitball_mat3_inverse(k, &j->k_inv)) {
                j->k_inv = summa_spitball_mat3_zero();
            }
            const SummaSpitballVec3 c_err = summa_spitball__v3_sub(pb, pa);
            j->bias_vec                   = summa_spitball__v3_scale(c_err, beta * inv_dt);
            if (warm > 0.0f) {
                j->impulse3 = summa_spitball__v3_scale(j->impulse3, warm);
                summa_spitball__apply_impulse_pair_sv(a, b, sv_a, sv_b, j->r_a, j->r_b, j->impulse3);
            } else {
                j->impulse3 = summa_spitball_vec3_zero();
            }
            break;
        }
        case SUMMA_SPITBALL_JOINT_DISTANCE: {
            const SummaSpitballVec3 d    = summa_spitball__v3_sub(pb, pa);
            const float             dist = summa_spitball_vec3_length(d);
            j->world_axis =
                (dist > 1e-6f) ? summa_spitball__v3_scale(d, 1.0f / dist) : summa_spitball__v3(0.0f, 1.0f, 0.0f);
            j->eff_scalar         = summa_spitball__effective_mass_dir(a, b, j->r_a, j->r_b, j->world_axis);
            const int8_t prev_dir = j->limit_dir;
            j->limit_dir          = 0;
            if (j->enable_limits) {
                const float lo = fminf(j->lower_limit, j->upper_limit);
                const float hi = fmaxf(j->lower_limit, j->upper_limit);
                if (hi - lo < 1e-4f) {
                    j->limit_dir   = 2;
                    j->bias_scalar = beta * inv_dt * (dist - lo);
                } else if (dist < lo) {
                    j->limit_dir   = 1;
                    j->bias_scalar = beta * inv_dt * fminf((dist - lo) + limit_slop, 0.0f);
                } else if (dist > hi) {
                    j->limit_dir   = -1;
                    j->bias_scalar = beta * inv_dt * fmaxf((dist - hi) - limit_slop, 0.0f);
                } else {
                    j->bias_scalar  = 0.0f;
                    j->impulse_s[0] = 0.0f;
                }
                if (j->limit_dir != prev_dir) {
                    j->impulse_s[0] = 0.0f;
                }
                j->prev_limit_dir = j->limit_dir;
            } else {
                j->limit_dir   = 2;
                j->bias_scalar = beta * inv_dt * (dist - j->rest_length);
            }
            if (warm > 0.0f && j->limit_dir != 0) {
                j->impulse_s[0] *= warm;
                summa_spitball__apply_impulse_pair_sv(
                    a, b, sv_a, sv_b, j->r_a, j->r_b, summa_spitball__v3_scale(j->world_axis, j->impulse_s[0]));
            } else {
                j->impulse_s[0] = 0.0f;
            }
            break;
        }
        case SUMMA_SPITBALL_JOINT_SPRING: {
            const SummaSpitballVec3 d    = summa_spitball__v3_sub(pb, pa);
            const float             dist = summa_spitball_vec3_length(d);
            j->world_axis =
                (dist > 1e-6f) ? summa_spitball__v3_scale(d, 1.0f / dist) : summa_spitball__v3(0.0f, 1.0f, 0.0f);
            float inv_m =
                summa_spitball__v3_dot(j->world_axis, summa_spitball__v3_mul(a->inv_mass_vec, j->world_axis)) +
                summa_spitball__v3_dot(j->world_axis, summa_spitball__v3_mul(b->inv_mass_vec, j->world_axis));
            const SummaSpitballVec3 ra_x = summa_spitball__v3_cross(j->r_a, j->world_axis);
            const SummaSpitballVec3 rb_x = summa_spitball__v3_cross(j->r_b, j->world_axis);
            inv_m += summa_spitball__v3_dot(ra_x, summa_spitball__mat3_mul_v3(a->world_inv_inertia, ra_x));
            inv_m += summa_spitball__v3_dot(rb_x, summa_spitball__mat3_mul_v3(b->world_inv_inertia, rb_x));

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
                summa_spitball__apply_impulse_pair_sv(
                    a, b, sv_a, sv_b, j->r_a, j->r_b, summa_spitball__v3_scale(j->world_axis, j->impulse_s[0]));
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
            j->bias_vec = summa_spitball__v3_scale(summa_spitball__v3_sub(pb, pa), beta * inv_dt);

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

            const SummaSpitballVec3 e_ang = summa_spitball__v3_cross(ax_a, ax_b);
            j->hinge_eff_u                = summa_spitball__effective_ang_mass(a, b, u);
            j->hinge_eff_v                = summa_spitball__effective_ang_mass(a, b, v);
            j->hinge_eff_ax               = summa_spitball__effective_ang_mass(a, b, ax_a);
            j->hinge_bias_u               = beta * inv_dt * summa_spitball__v3_dot(e_ang, u);
            j->hinge_bias_v               = beta * inv_dt * summa_spitball__v3_dot(e_ang, v);

            /* Implicit CFM motor damping along hinge axis. */
            const float inv_ax = (j->hinge_eff_ax > 1e-12f) ? (1.0f / j->hinge_eff_ax) : 0.0f;
            if (j->motor_damping > 1e-9f && sub_dt > 0.0f && inv_ax > 0.0f) {
                j->motor_gamma = 1.0f / (sub_dt * j->motor_damping);
                j->motor_eff   = 1.0f / (inv_ax + j->motor_gamma);
            } else {
                j->motor_gamma = 0.0f;
                j->motor_eff   = j->hinge_eff_ax;
            }

            const float angle       = summa_spitball__compute_hinge_angle_bodies(j, a, b);
            j->prev_hinge_angle     = angle;
            j->has_prev_hinge_angle = true;

            const int8_t prev_dir = j->limit_dir;
            j->limit_dir          = 0;
            j->limit_bias         = 0.0f;
            if (j->enable_limits) {
                const float lo = fminf(j->lower_limit, j->upper_limit);
                const float hi = fmaxf(j->lower_limit, j->upper_limit);
                if (hi - lo < 1e-4f) {
                    j->limit_dir  = 2;
                    j->limit_bias = beta * inv_dt * (angle - lo);
                } else if (angle < lo) {
                    j->limit_dir  = 1;
                    j->limit_bias = beta * inv_dt * fminf((angle - lo) + limit_slop, 0.0f);
                } else if (angle > hi) {
                    j->limit_dir  = -1;
                    j->limit_bias = beta * inv_dt * fmaxf((angle - hi) - limit_slop, 0.0f);
                } else {
                    j->impulse_s[3] = 0.0f;
                }
                if (j->limit_dir != prev_dir) {
                    j->impulse_s[3] = 0.0f;
                }
            } else {
                j->impulse_s[3] = 0.0f;
            }
            j->prev_limit_dir = j->limit_dir;

            if (!j->enable_motor && j->motor_damping <= 1e-9f) {
                j->impulse_s[2] = 0.0f;
            }

            if (warm > 0.0f) {
                j->impulse3 = summa_spitball__v3_scale(j->impulse3, warm);
                j->impulse_s[0] *= warm;
                j->impulse_s[1] *= warm;
                j->impulse_s[2] *= warm;
                j->impulse_s[3] *= warm;
                summa_spitball__apply_impulse_pair_sv(a, b, sv_a, sv_b, j->r_a, j->r_b, j->impulse3);
                const SummaSpitballVec3 ang_p =
                    summa_spitball__v3_add(summa_spitball__v3_add(summa_spitball__v3_scale(u, j->impulse_s[0]),
                                                                  summa_spitball__v3_scale(v, j->impulse_s[1])),
                                           summa_spitball__v3_scale(ax_a, j->impulse_s[2] + j->impulse_s[3]));
                summa_spitball__apply_ang_impulse_pair_sv(a, b, sv_a, sv_b, ang_p);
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
            j->r_a_eff    = summa_spitball__v3_sub(pb, a->transform.position);

            const SummaSpitballVec3 diff = summa_spitball__v3_sub(pb, pa);
            j->slider_eff_u              = summa_spitball__effective_mass_dir(a, b, j->r_a_eff, j->r_b, u);
            j->slider_eff_v              = summa_spitball__effective_mass_dir(a, b, j->r_a_eff, j->r_b, v);
            j->eff_scalar                = summa_spitball__effective_mass_dir(a, b, j->r_a_eff, j->r_b, ax);
            j->slider_bias_u             = beta * inv_dt * summa_spitball__v3_dot(diff, u);
            j->slider_bias_v             = beta * inv_dt * summa_spitball__v3_dot(diff, v);

            /* Implicit CFM motor damping along slide axis. */
            const float inv_ax = (j->eff_scalar > 1e-12f) ? (1.0f / j->eff_scalar) : 0.0f;
            if (j->motor_damping > 1e-9f && sub_dt > 0.0f && inv_ax > 0.0f) {
                j->motor_gamma = 1.0f / (sub_dt * j->motor_damping);
                j->motor_eff   = 1.0f / (inv_ax + j->motor_gamma);
            } else {
                j->motor_gamma = 0.0f;
                j->motor_eff   = j->eff_scalar;
            }

            /* 3-DOF rotation lock. */
            SummaSpitballMat3 k_rot = {};
            for (uint32_t c = 0u; c < 3u; c++) {
                k_rot.cols[c] = summa_spitball__v3_add(a->world_inv_inertia.cols[c], b->world_inv_inertia.cols[c]);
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
            const SummaSpitballVec3 e_rot = summa_spitball__v3(2.0f * q_err.x, 2.0f * q_err.y, 2.0f * q_err.z);
            j->ang_bias_vec               = summa_spitball__v3_scale(e_rot, beta * inv_dt);

            const int8_t prev_dir = j->limit_dir;
            j->limit_dir          = 0;
            j->limit_bias         = 0.0f;
            if (j->enable_limits) {
                const float lo        = fminf(j->lower_limit, j->upper_limit);
                const float hi        = fmaxf(j->lower_limit, j->upper_limit);
                const float slide_pos = summa_spitball__v3_dot(diff, ax);
                if (hi - lo < 1e-4f) {
                    j->limit_dir  = 2;
                    j->limit_bias = beta * inv_dt * (slide_pos - lo);
                } else if (slide_pos < lo) {
                    j->limit_dir  = 1;
                    j->limit_bias = beta * inv_dt * fminf((slide_pos - lo) + limit_slop, 0.0f);
                } else if (slide_pos > hi) {
                    j->limit_dir  = -1;
                    j->limit_bias = beta * inv_dt * fmaxf((slide_pos - hi) - limit_slop, 0.0f);
                } else {
                    j->impulse_s[3] = 0.0f;
                }
                if (j->limit_dir != prev_dir) {
                    j->impulse_s[3] = 0.0f;
                }
            } else {
                j->impulse_s[3] = 0.0f;
            }
            j->prev_limit_dir = j->limit_dir;

            if (!j->enable_motor && j->motor_damping <= 1e-9f) {
                j->impulse_s[2] = 0.0f;
            }

            if (warm > 0.0f) {
                j->ang_impulse3 = summa_spitball__v3_scale(j->ang_impulse3, warm);
                j->impulse_s[0] *= warm;
                j->impulse_s[1] *= warm;
                j->impulse_s[2] *= warm;
                j->impulse_s[3] *= warm;
                const SummaSpitballVec3 lin_p =
                    summa_spitball__v3_add(summa_spitball__v3_add(summa_spitball__v3_scale(u, j->impulse_s[0]),
                                                                  summa_spitball__v3_scale(v, j->impulse_s[1])),
                                           summa_spitball__v3_scale(ax, j->impulse_s[2] + j->impulse_s[3]));
                summa_spitball__apply_impulse_pair_sv(a, b, sv_a, sv_b, j->r_a_eff, j->r_b, lin_p);
                summa_spitball__apply_ang_impulse_pair_sv(a, b, sv_a, sv_b, j->ang_impulse3);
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

static SUMMA_SPITBALL__NOINLINE void summa_spitball__solve_joints_velocity(SummaSpitballWorld* const world,
                                                                           const float               sub_dt) {
    if (world->active_joint_count == 0u) {
        return;
    }

    for (size_t aj = 0u; aj < world->active_joint_count; aj++) {
        SummaSpitballJoint* const         j    = &world->joints[world->active_joints[aj]];
        const SummaSpitballSimBody* const a    = &world->sim_bodies[j->idx_a];
        const SummaSpitballSimBody* const b    = &world->sim_bodies[j->idx_b];
        SummaSpitballSolverVel* const     sv_a = &world->solver_vels[j->idx_a];
        SummaSpitballSolverVel* const     sv_b = &world->solver_vels[j->idx_b];

        switch (j->type) {
        case SUMMA_SPITBALL_JOINT_POINT: {
            const SummaSpitballVec3 v_rel = summa_spitball__rel_vel_at_sv(sv_a, sv_b, j->r_a, j->r_b);
            const SummaSpitballVec3 rhs   = summa_spitball__v3_neg(summa_spitball__v3_add(v_rel, j->bias_vec));
            const SummaSpitballVec3 dp    = summa_spitball__mat3_mul_v3(j->k_inv, rhs);
            j->impulse3                   = summa_spitball__v3_add(j->impulse3, dp);
            summa_spitball__apply_impulse_pair_sv(a, b, sv_a, sv_b, j->r_a, j->r_b, dp);
            break;
        }
        case SUMMA_SPITBALL_JOINT_DISTANCE: {
            if (j->limit_dir == 0) {
                break;
            }
            const float vn =
                summa_spitball__v3_dot(summa_spitball__rel_vel_at_sv(sv_a, sv_b, j->r_a, j->r_b), j->world_axis);
            const float dp    = -(vn + j->bias_scalar) * j->eff_scalar;
            const float old_i = j->impulse_s[0];
            if (j->limit_dir == 2) {
                j->impulse_s[0] = old_i + dp;
            } else if (j->limit_dir > 0) {
                j->impulse_s[0] = fmaxf(old_i + dp, 0.0f);
            } else {
                j->impulse_s[0] = fminf(old_i + dp, 0.0f);
            }
            const float app = j->impulse_s[0] - old_i;
            if (app != 0.0f) {
                summa_spitball__apply_impulse_pair_sv(
                    a, b, sv_a, sv_b, j->r_a, j->r_b, summa_spitball__v3_scale(j->world_axis, app));
            }
            break;
        }
        case SUMMA_SPITBALL_JOINT_SPRING: {
            const float vn =
                summa_spitball__v3_dot(summa_spitball__rel_vel_at_sv(sv_a, sv_b, j->r_a, j->r_b), j->world_axis);
            const float dp = -(vn + j->bias_scalar + j->soft_gamma * j->impulse_s[0]) * j->eff_scalar;
            j->impulse_s[0] += dp;
            summa_spitball__apply_impulse_pair_sv(
                a, b, sv_a, sv_b, j->r_a, j->r_b, summa_spitball__v3_scale(j->world_axis, dp));
            break;
        }
        case SUMMA_SPITBALL_JOINT_HINGE: {
            /* 3-DOF position. */
            const SummaSpitballVec3 v_rel = summa_spitball__rel_vel_at_sv(sv_a, sv_b, j->r_a, j->r_b);
            const SummaSpitballVec3 rhs   = summa_spitball__v3_neg(summa_spitball__v3_add(v_rel, j->bias_vec));
            const SummaSpitballVec3 dp    = summa_spitball__mat3_mul_v3(j->k_inv, rhs);
            j->impulse3                   = summa_spitball__v3_add(j->impulse3, dp);
            summa_spitball__apply_impulse_pair_sv(a, b, sv_a, sv_b, j->r_a, j->r_b, dp);

            /* 2-DOF axis alignment. */
            SummaSpitballVec3 w_rel = summa_spitball__v3_sub(sv_b->w, sv_a->w);
            const float       du    = -(summa_spitball__v3_dot(w_rel, j->perp_u) + j->hinge_bias_u) * j->hinge_eff_u;
            j->impulse_s[0] += du;
            summa_spitball__apply_ang_impulse_pair_sv(a, b, sv_a, sv_b, summa_spitball__v3_scale(j->perp_u, du));

            w_rel          = summa_spitball__v3_sub(sv_b->w, sv_a->w);
            const float dv = -(summa_spitball__v3_dot(w_rel, j->perp_v) + j->hinge_bias_v) * j->hinge_eff_v;
            j->impulse_s[1] += dv;
            summa_spitball__apply_ang_impulse_pair_sv(a, b, sv_a, sv_b, summa_spitball__v3_scale(j->perp_v, dv));

            /* Motor / viscous damper along hinge axis (skipped when locked). */
            if ((j->enable_motor || j->motor_damping > 1e-9f) && j->limit_dir != 2) {
                w_rel                  = summa_spitball__v3_sub(sv_b->w, sv_a->w);
                const float wax        = summa_spitball__v3_dot(w_rel, j->world_axis);
                const float target_spd = j->enable_motor ? j->motor_speed : 0.0f;
                const float old_m      = j->impulse_s[2];
                const float dm         = -((wax - target_spd) + j->motor_gamma * old_m) * j->motor_eff;
                float       new_m      = old_m + dm;
                if (j->enable_motor || j->max_motor_force > 0.0f) {
                    const float max_i = fmaxf(j->max_motor_force, 0.0f) * sub_dt;
                    new_m             = summa_spitball__clampf(new_m, -max_i, max_i);
                }
                j->impulse_s[2]   = new_m;
                const float app_m = new_m - old_m;
                if (app_m != 0.0f) {
                    summa_spitball__apply_ang_impulse_pair_sv(
                        a, b, sv_a, sv_b, summa_spitball__v3_scale(j->world_axis, app_m));
                }
            }

            /* Angular limits. */
            if (j->limit_dir != 0) {
                w_rel             = summa_spitball__v3_sub(sv_b->w, sv_a->w);
                const float wax   = summa_spitball__v3_dot(w_rel, j->world_axis);
                const float dl    = -(wax + j->limit_bias) * j->hinge_eff_ax;
                const float old_l = j->impulse_s[3];
                if (j->limit_dir == 2) {
                    j->impulse_s[3] = old_l + dl;
                } else if (j->limit_dir > 0) {
                    j->impulse_s[3] = fmaxf(old_l + dl, 0.0f);
                } else {
                    j->impulse_s[3] = fminf(old_l + dl, 0.0f);
                }
                const float app_l = j->impulse_s[3] - old_l;
                if (app_l != 0.0f) {
                    summa_spitball__apply_ang_impulse_pair_sv(
                        a, b, sv_a, sv_b, summa_spitball__v3_scale(j->world_axis, app_l));
                }
            }
            break;
        }
        case SUMMA_SPITBALL_JOINT_SLIDER: {
            /* 2-DOF perpendicular position. */
            SummaSpitballVec3 v_rel = summa_spitball__rel_vel_at_sv(sv_a, sv_b, j->r_a_eff, j->r_b);
            const float       du    = -(summa_spitball__v3_dot(v_rel, j->perp_u) + j->slider_bias_u) * j->slider_eff_u;
            j->impulse_s[0] += du;
            summa_spitball__apply_impulse_pair_sv(
                a, b, sv_a, sv_b, j->r_a_eff, j->r_b, summa_spitball__v3_scale(j->perp_u, du));

            v_rel          = summa_spitball__rel_vel_at_sv(sv_a, sv_b, j->r_a_eff, j->r_b);
            const float dv = -(summa_spitball__v3_dot(v_rel, j->perp_v) + j->slider_bias_v) * j->slider_eff_v;
            j->impulse_s[1] += dv;
            summa_spitball__apply_impulse_pair_sv(
                a, b, sv_a, sv_b, j->r_a_eff, j->r_b, summa_spitball__v3_scale(j->perp_v, dv));

            /* 3-DOF rotation lock. */
            const SummaSpitballVec3 w_rel = summa_spitball__v3_sub(sv_b->w, sv_a->w);
            const SummaSpitballVec3 rhs   = summa_spitball__v3_neg(summa_spitball__v3_add(w_rel, j->ang_bias_vec));
            const SummaSpitballVec3 dang  = summa_spitball__mat3_mul_v3(j->k_rot_inv, rhs);
            j->ang_impulse3               = summa_spitball__v3_add(j->ang_impulse3, dang);
            summa_spitball__apply_ang_impulse_pair_sv(a, b, sv_a, sv_b, dang);

            /* Motor / viscous damper along slide axis (skipped when locked). */
            if ((j->enable_motor || j->motor_damping > 1e-9f) && j->limit_dir != 2) {
                v_rel                  = summa_spitball__rel_vel_at_sv(sv_a, sv_b, j->r_a_eff, j->r_b);
                const float vax        = summa_spitball__v3_dot(v_rel, j->world_axis);
                const float target_spd = j->enable_motor ? j->motor_speed : 0.0f;
                const float old_m      = j->impulse_s[2];
                const float dm         = -((vax - target_spd) + j->motor_gamma * old_m) * j->motor_eff;
                float       new_m      = old_m + dm;
                if (j->enable_motor || j->max_motor_force > 0.0f) {
                    const float max_i = fmaxf(j->max_motor_force, 0.0f) * sub_dt;
                    new_m             = summa_spitball__clampf(new_m, -max_i, max_i);
                }
                j->impulse_s[2]   = new_m;
                const float app_m = new_m - old_m;
                if (app_m != 0.0f) {
                    summa_spitball__apply_impulse_pair_sv(
                        a, b, sv_a, sv_b, j->r_a_eff, j->r_b, summa_spitball__v3_scale(j->world_axis, app_m));
                }
            }

            /* Linear limits along slide axis. */
            if (j->limit_dir != 0) {
                v_rel             = summa_spitball__rel_vel_at_sv(sv_a, sv_b, j->r_a_eff, j->r_b);
                const float vax   = summa_spitball__v3_dot(v_rel, j->world_axis);
                const float dl    = -(vax + j->limit_bias) * j->eff_scalar;
                const float old_l = j->impulse_s[3];
                if (j->limit_dir == 2) {
                    j->impulse_s[3] = old_l + dl;
                } else if (j->limit_dir > 0) {
                    j->impulse_s[3] = fmaxf(old_l + dl, 0.0f);
                } else {
                    j->impulse_s[3] = fminf(old_l + dl, 0.0f);
                }
                const float app_l = j->impulse_s[3] - old_l;
                if (app_l != 0.0f) {
                    summa_spitball__apply_impulse_pair_sv(
                        a, b, sv_a, sv_b, j->r_a_eff, j->r_b, summa_spitball__v3_scale(j->world_axis, app_l));
                }
            }
            break;
        }
        default:
            break;
        }
    }
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__check_breakable_joints(SummaSpitballWorld* const world) {
    if (world->active_joint_count == 0u) {
        return;
    }
    for (size_t aj = 0u; aj < world->active_joint_count; aj++) {
        const uint32_t            ji = world->active_joints[aj];
        SummaSpitballJoint* const j  = &world->joints[ji];
        if (!j->alive) {
            continue;
        }
        float mag = 0.0f;
        switch (j->type) {
        case SUMMA_SPITBALL_JOINT_POINT:
            mag = summa_spitball_vec3_length(j->impulse3);
            break;
        case SUMMA_SPITBALL_JOINT_DISTANCE:
        case SUMMA_SPITBALL_JOINT_SPRING:
            mag = fabsf(j->impulse_s[0]);
            break;
        case SUMMA_SPITBALL_JOINT_HINGE:
            mag = sqrtf(summa_spitball__v3_len_sq(j->impulse3) + j->impulse_s[0] * j->impulse_s[0] +
                        j->impulse_s[1] * j->impulse_s[1] + j->impulse_s[3] * j->impulse_s[3]);
            break;
        case SUMMA_SPITBALL_JOINT_SLIDER:
            mag = sqrtf(j->impulse_s[0] * j->impulse_s[0] + j->impulse_s[1] * j->impulse_s[1] +
                        j->impulse_s[3] * j->impulse_s[3] + summa_spitball__v3_len_sq(j->ang_impulse3));
            break;
        default:
            break;
        }
        j->substep_impulse = mag;
        j->reaction_impulse += mag;
        if (j->break_impulse > 0.0f && (mag > j->break_impulse || j->reaction_impulse > j->break_impulse)) {
            const SummaSpitballJointId jid = {.index = ji, .generation = j->generation};
            summa_spitball_world_destroy_joint(world, jid);
        }
    }
}

/* ── Island Sleeping & Contact Events ────────────────────────────────────── */

inline static bool summa_spitball__is_moving_kinematic(const SummaSpitballSimBody* const b) {
    return b->type == SUMMA_SPITBALL_BODY_KINEMATIC && (summa_spitball__v3_len_sq(b->linear_velocity) > 1e-8f ||
                                                        summa_spitball__v3_len_sq(b->angular_velocity) > 1e-8f);
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__update_sleeping(SummaSpitballWorld* const world,
                                                                     const float               sub_dt) {
    if (!world->config.allow_sleeping || world->body_cap == 0u) {
        return;
    }

    if (world->island_cap < world->body_cap) {
        const size_t   cap = world->body_cap;
        uint8_t* const vis = (uint8_t*)summa_spitball__realloc(world->island_visited, cap, sizeof(uint8_t));
        if (vis != nullptr) {
            world->island_visited = vis;
        }
        uint8_t* const kin = (uint8_t*)summa_spitball__realloc(world->island_kin_wake, cap, sizeof(uint8_t));
        if (kin != nullptr) {
            world->island_kin_wake = kin;
        }
        uint32_t* const que = (uint32_t*)summa_spitball__realloc(world->island_queue, cap, sizeof(uint32_t));
        if (que != nullptr) {
            world->island_queue = que;
        }
        uint32_t* const bds = (uint32_t*)summa_spitball__realloc(world->island_bodies, cap, sizeof(uint32_t));
        if (bds != nullptr) {
            world->island_bodies = bds;
        }
        uint32_t* const hd = (uint32_t*)summa_spitball__realloc(world->island_head, cap + 1u, sizeof(uint32_t));
        if (hd != nullptr) {
            world->island_head = hd;
        }
        uint32_t* const cur = (uint32_t*)summa_spitball__realloc(world->island_cursor, cap + 1u, sizeof(uint32_t));
        if (cur != nullptr) {
            world->island_cursor = cur;
        }
        if (vis == nullptr || kin == nullptr || que == nullptr || bds == nullptr || hd == nullptr || cur == nullptr) {
            return;
        }
        world->island_cap = cap;
    }

    const float v_thresh2 = world->config.sleep_linear_threshold * world->config.sleep_linear_threshold;
    const float w_thresh2 = world->config.sleep_angular_threshold * world->config.sleep_angular_threshold;
    const float t_thresh  = world->config.sleep_time_threshold;

    /* Pass 1: Update sleep timers and detect whether any sleep or wake transition is possible. */
    size_t awake_dyn       = 0u;
    size_t sleeping_dyn    = 0u;
    bool   any_ready_sleep = false;
    bool   any_moving_kin  = false;

    for (size_t i = 0u; i < world->body_cap; i++) {
        SummaSpitballSimBody* const b = &world->sim_bodies[i];
        if (!b->alive) {
            continue;
        }
        if (b->type == SUMMA_SPITBALL_BODY_DYNAMIC) {
            if (b->is_sleeping) {
                sleeping_dyn++;
            } else {
                awake_dyn++;
                const float v2 = summa_spitball__v3_len_sq(b->linear_velocity);
                const float w2 = summa_spitball__v3_len_sq(b->angular_velocity);
                if (b->can_sleep && v2 <= v_thresh2 && w2 <= w_thresh2) {
                    b->sleep_timer += sub_dt;
                    if (b->sleep_timer >= t_thresh) {
                        any_ready_sleep = true;
                    }
                } else {
                    b->sleep_timer = 0.0f;
                }
            }
        } else if (summa_spitball__is_moving_kinematic(b)) {
            any_moving_kin = true;
        }
    }

    if (!any_ready_sleep && (sleeping_dyn == 0u || (awake_dyn == 0u && !any_moving_kin))) {
        return;
    }

    /* Pass 2: Count dynamic-dynamic graph degrees and detect awake/sleeping/kinematic boundary edges. */
    memset(world->island_head, 0, (world->body_cap + 1u) * sizeof(uint32_t));
    memset(world->island_kin_wake, 0, world->body_cap * sizeof(uint8_t));
    bool any_cross_edge = false;

    for (size_t m = 0u; m < world->manifold_count; m++) {
        const SummaSpitballManifoldEntry* const me = &world->manifolds[m];
        if (!me->touching || me->manifold.is_sensor) {
            continue;
        }
        const SummaSpitballSimBody* const a = &world->sim_bodies[me->idx_a];
        const SummaSpitballSimBody* const b = &world->sim_bodies[me->idx_b];
        if (!a->alive || !b->alive) {
            continue;
        }
        if (a->type == SUMMA_SPITBALL_BODY_DYNAMIC && b->type == SUMMA_SPITBALL_BODY_DYNAMIC) {
            world->island_head[me->idx_a + 1u]++;
            world->island_head[me->idx_b + 1u]++;
            if (a->is_sleeping != b->is_sleeping) {
                any_cross_edge = true;
            }
        } else if (a->type == SUMMA_SPITBALL_BODY_DYNAMIC && summa_spitball__is_moving_kinematic(b)) {
            world->island_kin_wake[me->idx_a] = 1u;
            if (a->is_sleeping) {
                any_cross_edge = true;
            }
        } else if (b->type == SUMMA_SPITBALL_BODY_DYNAMIC && summa_spitball__is_moving_kinematic(a)) {
            world->island_kin_wake[me->idx_b] = 1u;
            if (b->is_sleeping) {
                any_cross_edge = true;
            }
        }
    }

    if (world->joint_count > 0u) {
        for (size_t ji = 0u; ji < world->joint_cap; ji++) {
            const SummaSpitballJoint* const j = &world->joints[ji];
            if (!j->alive) {
                continue;
            }
            const SummaSpitballSimBody* const a = &world->sim_bodies[j->idx_a];
            const SummaSpitballSimBody* const b = &world->sim_bodies[j->idx_b];
            if (!a->alive || !b->alive) {
                continue;
            }
            if (a->type == SUMMA_SPITBALL_BODY_DYNAMIC && b->type == SUMMA_SPITBALL_BODY_DYNAMIC) {
                world->island_head[j->idx_a + 1u]++;
                world->island_head[j->idx_b + 1u]++;
                if (a->is_sleeping != b->is_sleeping) {
                    any_cross_edge = true;
                }
            } else if (a->type == SUMMA_SPITBALL_BODY_DYNAMIC && summa_spitball__is_moving_kinematic(b)) {
                world->island_kin_wake[j->idx_a] = 1u;
                if (a->is_sleeping) {
                    any_cross_edge = true;
                }
            } else if (b->type == SUMMA_SPITBALL_BODY_DYNAMIC && summa_spitball__is_moving_kinematic(a)) {
                world->island_kin_wake[j->idx_b] = 1u;
                if (b->is_sleeping) {
                    any_cross_edge = true;
                }
            }
        }
    }

    if (!any_ready_sleep && !any_cross_edge) {
        return;
    }

    /* Pass 3: Build O(N + M + J) CSR adjacency list and run BFS on non-pure-sleeping islands. */
    for (size_t i = 1u; i <= world->body_cap; i++) {
        world->island_head[i] += world->island_head[i - 1u];
    }
    const size_t total_adj = (size_t)world->island_head[world->body_cap];
    if (total_adj > world->island_adj_cap) {
        size_t next_cap = (world->island_adj_cap == 0u) ? 256u : world->island_adj_cap;
        while (next_cap < total_adj) {
            next_cap *= 2u;
        }
        uint32_t* const adj = (uint32_t*)summa_spitball__realloc(world->island_adj, next_cap, sizeof(uint32_t));
        if (adj == nullptr) {
            return;
        }
        world->island_adj     = adj;
        world->island_adj_cap = next_cap;
    }

    memcpy(world->island_cursor, world->island_head, (world->body_cap + 1u) * sizeof(uint32_t));

    for (size_t m = 0u; m < world->manifold_count; m++) {
        const SummaSpitballManifoldEntry* const me = &world->manifolds[m];
        if (!me->touching || me->manifold.is_sensor) {
            continue;
        }
        const SummaSpitballSimBody* const a = &world->sim_bodies[me->idx_a];
        const SummaSpitballSimBody* const b = &world->sim_bodies[me->idx_b];
        if (!a->alive || !b->alive || a->type != SUMMA_SPITBALL_BODY_DYNAMIC ||
            b->type != SUMMA_SPITBALL_BODY_DYNAMIC) {
            continue;
        }
        world->island_adj[world->island_cursor[me->idx_a]++] = me->idx_b;
        world->island_adj[world->island_cursor[me->idx_b]++] = me->idx_a;
    }

    if (world->joint_count > 0u) {
        for (size_t ji = 0u; ji < world->joint_cap; ji++) {
            const SummaSpitballJoint* const j = &world->joints[ji];
            if (!j->alive) {
                continue;
            }
            const SummaSpitballSimBody* const a = &world->sim_bodies[j->idx_a];
            const SummaSpitballSimBody* const b = &world->sim_bodies[j->idx_b];
            if (!a->alive || !b->alive || a->type != SUMMA_SPITBALL_BODY_DYNAMIC ||
                b->type != SUMMA_SPITBALL_BODY_DYNAMIC) {
                continue;
            }
            world->island_adj[world->island_cursor[j->idx_a]++] = j->idx_b;
            world->island_adj[world->island_cursor[j->idx_b]++] = j->idx_a;
        }
    }

    memset(world->island_visited, 0, world->body_cap * sizeof(uint8_t));

    for (size_t seed = 0u; seed < world->body_cap; seed++) {
        if (world->island_visited[seed]) {
            continue;
        }
        const SummaSpitballSimBody* const sb = &world->sim_bodies[seed];
        if (!sb->alive || sb->type != SUMMA_SPITBALL_BODY_DYNAMIC) {
            continue;
        }
        if (sb->is_sleeping && !world->island_kin_wake[seed]) {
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
            const uint32_t                    cur_idx = world->island_queue[q_head++];
            const SummaSpitballSimBody* const b       = &world->sim_bodies[cur_idx];
            world->island_bodies[island_count++]      = cur_idx;

            if (!b->can_sleep || (!b->is_sleeping && b->sleep_timer < t_thresh)) {
                can_all_sleep = false;
            }
            if (!b->is_sleeping && (!b->can_sleep || b->sleep_timer == 0.0f)) {
                any_awake_fast = true;
            }
            if (world->island_kin_wake[cur_idx]) {
                can_all_sleep  = false;
                any_awake_fast = true;
            }

            const uint32_t edge_start = world->island_head[cur_idx];
            const uint32_t edge_end   = world->island_head[cur_idx + 1u];
            for (uint32_t e = edge_start; e < edge_end; e++) {
                const uint32_t other_idx = world->island_adj[e];
                if (!world->island_visited[other_idx]) {
                    world->island_visited[other_idx] = 1u;
                    world->island_queue[q_tail++]    = other_idx;
                }
            }
        }

        if (can_all_sleep) {
            for (size_t k = 0u; k < island_count; k++) {
                SummaSpitballSimBody* const b = &world->sim_bodies[world->island_bodies[k]];
                b->is_sleeping                = 1u;
                b->linear_velocity            = summa_spitball_vec3_zero();
                b->angular_velocity           = summa_spitball_vec3_zero();
                b->force                      = summa_spitball_vec3_zero();
                b->torque                     = summa_spitball_vec3_zero();
            }
        } else if (any_awake_fast) {
            for (size_t k = 0u; k < island_count; k++) {
                SummaSpitballSimBody* const b = &world->sim_bodies[world->island_bodies[k]];
                if (b->is_sleeping) {
                    b->is_sleeping = 0u;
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
        .enable_ccd              = true,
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
    free(world->sim_bodies);
    free(world->free_bodies);
    free(world->hull_pool);
    free(world->free_hulls);
    free(world->plane_body_indices);
    free(world->joints);
    free(world->free_joints);
    free(world->bvh.nodes);
    free(world->manifolds);
    free(world->public_manifolds);
    free(world->pair_map);
    free(world->broadphase_pairs);
    free(world->sap_entries);
    free(world->sap_soa_f);
    free(world->sap_soa_u);
    free(world->events);
    free(world->bvh_stack);
    free(world->island_visited);
    free(world->island_kin_wake);
    free(world->island_queue);
    free(world->island_bodies);
    free(world->island_head);
    free(world->island_cursor);
    free(world->island_adj);
    free(world->solver_vels);
    free(world->solver_pseudo_vels);
    free(world->solver_color_masks);
    free(world->solver_bucket_heads);
    free(world->solver_man_next);
    free(world->simd_sphere_blks);
    free(world->simd_sphere_meta);
    free(world->simd_sphere_st_blks);
    free(world->simd_sphere_st_meta);
    free(world->simd_gen1_blks);
    free(world->simd_gen1_meta);
    free(world->simd_gen_blks);
    free(world->simd_gen_pts);
    free(world->simd_gen_pos_bias);
    free(world->simd_gen_meta);
    free(world->simd_gen_st_blks);
    free(world->simd_gen_st_pts);
    free(world->simd_gen_st_pos_bias);
    free(world->simd_gen_st_meta);
    free(world->solver_manifolds);
    free(world->solver_pts);
    free(world->active_joints);
    free(world);
}

void summa_spitball_world_set_gravity(SummaSpitballWorld* const world, const SummaSpitballVec3 gravity) {
    if (world == nullptr) {
        return;
    }
    world->config.gravity = gravity;
    for (size_t i = 0u; i < world->body_cap; i++) {
        SummaSpitballSimBody* const b = &world->sim_bodies[i];
        if (b->alive && b->type == SUMMA_SPITBALL_BODY_DYNAMIC && b->gravity_scale != 0.0f) {
            b->is_sleeping = 0u;
            b->sleep_timer = 0.0f;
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
            world->public_manifold_count  = 0u;
            world->public_manifolds_dirty = false;
            return;
        }
        world->public_manifolds    = np;
        world->public_manifold_cap = nc;
    }
    size_t active = 0u;
    for (size_t i = 0u; i < world->manifold_count; i++) {
        SummaSpitballManifoldEntry* const me = &world->manifolds[i];
        if (!me->touching) {
            continue;
        }
        if (me->has_sphere_jt) {
            SummaSpitballVec3 t0 = {};
            SummaSpitballVec3 t1 = {};
            summa_spitball__orthonormal_basis(me->manifold.normal, &t0, &t1);
            me->manifold.t0 = t0;
            me->manifold.t1 = t1;
            if (me->manifold.point_count > 0u) {
                me->manifold.points[0].tangent_impulse0 = summa_spitball__v3_dot(me->sphere_jt, t0);
                me->manifold.points[0].tangent_impulse1 = summa_spitball__v3_dot(me->sphere_jt, t1);
            }
        }
        SummaSpitballContactManifold      pub = me->manifold;
        const SummaSpitballSimBody* const sa  = &world->sim_bodies[me->idx_a];
        const SummaSpitballSimBody* const sb  = &world->sim_bodies[me->idx_b];
        for (uint32_t pi = 0u; pi < pub.point_count; pi++) {
            const SummaSpitballVec3 rel_a =
                summa_spitball__v3_sub(pub.points[pi].world_point_a, sa->transform.position);
            const SummaSpitballVec3 rel_b =
                summa_spitball__v3_sub(pub.points[pi].world_point_b, sb->transform.position);
            pub.points[pi].local_anchor_a = summa_spitball__mat3_tmul_v3(sa->rot, rel_a);
            pub.points[pi].local_anchor_b = summa_spitball__mat3_tmul_v3(sb->rot, rel_b);
        }
        world->public_manifolds[active++] = pub;
    }
    world->public_manifold_count  = active;
    world->public_manifolds_dirty = false;
}

inline static SummaSpitballQuat
summa_spitball__quat_integrate_fast(const SummaSpitballQuat q, const SummaSpitballVec3 angular_vel, const float dt) {
    const SummaSpitballVec3 theta    = summa_spitball__v3_scale(angular_vel, dt);
    const float             theta_sq = summa_spitball__v3_len_sq(theta);
    SummaSpitballQuat       dq       = {};
    if (theta_sq < 0.01f) {
        /* 2nd-order Taylor approximation for small angles avoids sqrtf/sinf/cosf. */
        const float s = 0.5f - theta_sq * (1.0f / 48.0f);
        const float c = 1.0f - theta_sq * 0.125f;
        dq            = summa_spitball_quat(theta.x * s, theta.y * s, theta.z * s, c);
    } else {
        const float theta_len = sqrtf(theta_sq);
        const float half      = 0.5f * theta_len;
        const float s         = sinf(half) / theta_len;
        dq                    = summa_spitball_quat(theta.x * s, theta.y * s, theta.z * s, cosf(half));
    }
    return summa_spitball_quat_normalize(summa_spitball_quat_mul(dq, q));
}

static void summa_spitball__classify_body_inertia(SummaSpitballSimBody* const b) {
    const SummaSpitballMat3 m   = b->local_inv_inertia;
    const float             off = m.cols[0].y * m.cols[0].y + m.cols[0].z * m.cols[0].z + m.cols[1].x * m.cols[1].x +
                                  m.cols[1].z * m.cols[1].z + m.cols[2].x * m.cols[2].x + m.cols[2].y * m.cols[2].y;
    if (off <= 1e-12f) {
        b->is_diag_inertia      = 1u;
        const float dx          = m.cols[0].x;
        const float dy          = m.cols[1].y;
        const float dz          = m.cols[2].z;
        const float scale       = fmaxf(1.0f, fmaxf(fabsf(dx), fmaxf(fabsf(dy), fabsf(dz))));
        const float tol         = 1e-5f * scale;
        b->is_isotropic_inertia = (fabsf(dx - dy) <= tol && fabsf(dy - dz) <= tol && fabsf(dx - dz) <= tol) ? 1u : 0u;
    } else {
        b->is_diag_inertia      = 0u;
        b->is_isotropic_inertia = 0u;
    }
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__integrate_forces(SummaSpitballWorld* const world,
                                                                      const float               sub_dt) {
    memset(world->solver_pseudo_vels, 0, (world->body_cap + 4u) * sizeof(SummaSpitballSolverVel));
    memset(&world->solver_vels[world->body_cap], 0, 4u * sizeof(SummaSpitballSolverVel));

    const SummaSpitballVec3 grav = world->config.gravity;
    for (size_t i = 0u; i < world->body_cap; i++) {
        const SummaSpitballSimBody* const b = &world->sim_bodies[i];
        if (!b->alive || b->type == SUMMA_SPITBALL_BODY_STATIC ||
            (b->type == SUMMA_SPITBALL_BODY_DYNAMIC && b->is_sleeping)) {
            world->solver_vels[i] = (SummaSpitballSolverVel){};
            continue;
        }
        if (b->type == SUMMA_SPITBALL_BODY_KINEMATIC) {
            world->solver_vels[i] = (SummaSpitballSolverVel){.v = b->linear_velocity, .w = b->angular_velocity};
            continue;
        }

        SummaSpitballVec3       lv      = b->linear_velocity;
        SummaSpitballVec3       wv      = b->angular_velocity;
        const SummaSpitballVec3 g_accel = summa_spitball__v3_scale(grav, b->gravity_scale);
        const SummaSpitballVec3 accel =
            (summa_spitball__v3_len_sq(b->force) > 0.0f)
                ? summa_spitball__v3_add(g_accel, summa_spitball__v3_mul(b->inv_mass_vec, b->force))
                : g_accel;
        lv = summa_spitball__v3_add(lv, summa_spitball__v3_scale(accel, sub_dt));

        if (summa_spitball__v3_len_sq(b->torque) > 0.0f) {
            const SummaSpitballVec3 w_accel = summa_spitball__mat3_mul_v3(b->world_inv_inertia, b->torque);
            wv                              = summa_spitball__v3_add(wv, summa_spitball__v3_scale(w_accel, sub_dt));
        }

        const float ld = 1.0f / (1.0f + fmaxf(b->linear_damping, 0.0f) * sub_dt);
        const float ad = 1.0f / (1.0f + fmaxf(b->angular_damping, 0.0f) * sub_dt);
        lv             = summa_spitball__v3_scale(lv, ld);
        wv             = summa_spitball__v3_scale(wv, ad);

        if (b->linear_lock_mask != 0u) {
            if (b->linear_lock_mask & SUMMA_SPITBALL_LOCK_X) {
                lv.x = 0.0f;
            }
            if (b->linear_lock_mask & SUMMA_SPITBALL_LOCK_Y) {
                lv.y = 0.0f;
            }
            if (b->linear_lock_mask & SUMMA_SPITBALL_LOCK_Z) {
                lv.z = 0.0f;
            }
        }
        if (b->angular_lock_mask != 0u) {
            if (b->angular_lock_mask & SUMMA_SPITBALL_LOCK_X) {
                wv.x = 0.0f;
            }
            if (b->angular_lock_mask & SUMMA_SPITBALL_LOCK_Y) {
                wv.y = 0.0f;
            }
            if (b->angular_lock_mask & SUMMA_SPITBALL_LOCK_Z) {
                wv.z = 0.0f;
            }
        }
        world->solver_vels[i] = (SummaSpitballSolverVel){.v = lv, .w = wv};
    }
}

/* ── Swept Continuous Collision Detection (TOI / CCD) ────────────────────── */

typedef struct {
    SummaSpitballMinkPt pts[4];
    float               w[4];
    uint32_t            count;
} SummaSpitballDistSimplex;

static void summa_spitball__dist_simplex_tri(const SummaSpitballMinkPt a,
                                             const SummaSpitballMinkPt b,
                                             const SummaSpitballMinkPt c,
                                             SummaSpitballDistSimplex* out) {
    const SummaSpitballVec3 ab = summa_spitball__v3_sub(b.v, a.v);
    const SummaSpitballVec3 ac = summa_spitball__v3_sub(c.v, a.v);
    const SummaSpitballVec3 ap = summa_spitball__v3_neg(a.v);
    const float             d1 = summa_spitball__v3_dot(ab, ap);
    const float             d2 = summa_spitball__v3_dot(ac, ap);
    if (d1 <= 0.0f && d2 <= 0.0f) {
        out->pts[0] = a;
        out->w[0]   = 1.0f;
        out->count  = 1u;
        return;
    }

    const SummaSpitballVec3 bp = summa_spitball__v3_neg(b.v);
    const float             d3 = summa_spitball__v3_dot(ab, bp);
    const float             d4 = summa_spitball__v3_dot(ac, bp);
    if (d3 >= 0.0f && d4 <= d3) {
        out->pts[0] = b;
        out->w[0]   = 1.0f;
        out->count  = 1u;
        return;
    }

    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) {
        const float denom = d1 - d3;
        const float t     = (fabsf(denom) > 1e-12f) ? (d1 / denom) : 0.0f;
        out->pts[0]       = a;
        out->pts[1]       = b;
        out->w[0]         = 1.0f - t;
        out->w[1]         = t;
        out->count        = 2u;
        return;
    }

    const SummaSpitballVec3 cp = summa_spitball__v3_neg(c.v);
    const float             d5 = summa_spitball__v3_dot(ab, cp);
    const float             d6 = summa_spitball__v3_dot(ac, cp);
    if (d6 >= 0.0f && d5 <= d6) {
        out->pts[0] = c;
        out->w[0]   = 1.0f;
        out->count  = 1u;
        return;
    }

    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) {
        const float denom = d2 - d6;
        const float t     = (fabsf(denom) > 1e-12f) ? (d2 / denom) : 0.0f;
        out->pts[0]       = a;
        out->pts[1]       = c;
        out->w[0]         = 1.0f - t;
        out->w[1]         = t;
        out->count        = 2u;
        return;
    }

    const float va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f) {
        const float denom = (d4 - d3) + (d5 - d6);
        const float t     = (fabsf(denom) > 1e-12f) ? ((d4 - d3) / denom) : 0.0f;
        out->pts[0]       = b;
        out->pts[1]       = c;
        out->w[0]         = 1.0f - t;
        out->w[1]         = t;
        out->count        = 2u;
        return;
    }

    const float sum = va + vb + vc;
    if (fabsf(sum) <= 1e-12f) {
        const SummaSpitballMinkPt edges[3][2] = {{a, b}, {a, c}, {b, c}};
        float                     best_d2     = FLT_MAX;
        for (uint32_t e = 0u; e < 3u; e++) {
            const SummaSpitballVec3 p0 = edges[e][0].v;
            const SummaSpitballVec3 d  = summa_spitball__v3_sub(edges[e][1].v, p0);
            const float             l2 = summa_spitball__v3_len_sq(d);
            float                   t  = 0.0f;
            if (l2 > 1e-12f) {
                t = -summa_spitball__v3_dot(p0, d) / l2;
                t = fmaxf(0.0f, fminf(1.0f, t));
            }
            const SummaSpitballVec3 q  = summa_spitball__v3_add(p0, summa_spitball__v3_scale(d, t));
            const float             d2 = summa_spitball__v3_len_sq(q);
            if (d2 < best_d2) {
                best_d2 = d2;
                if (t <= 0.0f) {
                    out->pts[0] = edges[e][0];
                    out->w[0]   = 1.0f;
                    out->count  = 1u;
                } else if (t >= 1.0f) {
                    out->pts[0] = edges[e][1];
                    out->w[0]   = 1.0f;
                    out->count  = 1u;
                } else {
                    out->pts[0] = edges[e][0];
                    out->pts[1] = edges[e][1];
                    out->w[0]   = 1.0f - t;
                    out->w[1]   = t;
                    out->count  = 2u;
                }
            }
        }
        return;
    }
    const float inv = 1.0f / sum;
    const float wb  = vb * inv;
    const float wc  = vc * inv;
    out->pts[0]     = a;
    out->pts[1]     = b;
    out->pts[2]     = c;
    out->w[0]       = 1.0f - wb - wc;
    out->w[1]       = wb;
    out->w[2]       = wc;
    out->count      = 3u;
}

static SummaSpitballVec3 summa_spitball__dist_simplex_eval(const SummaSpitballDistSimplex* const s,
                                                           SummaSpitballVec3* const              out_pa,
                                                           SummaSpitballVec3* const              out_pb) {
    SummaSpitballVec3 v  = summa_spitball_vec3_zero();
    SummaSpitballVec3 pa = summa_spitball_vec3_zero();
    SummaSpitballVec3 pb = summa_spitball_vec3_zero();
    for (uint32_t i = 0u; i < s->count; i++) {
        v  = summa_spitball__v3_add(v, summa_spitball__v3_scale(s->pts[i].v, s->w[i]));
        pa = summa_spitball__v3_add(pa, summa_spitball__v3_scale(s->pts[i].a, s->w[i]));
        pb = summa_spitball__v3_add(pb, summa_spitball__v3_scale(s->pts[i].b, s->w[i]));
    }
    if (out_pa != nullptr) {
        *out_pa = pa;
    }
    if (out_pb != nullptr) {
        *out_pb = pb;
    }
    return v;
}

/* Returns true if shapes are separated (dist > 0), with normal pointing A -> B. */
static bool summa_spitball__gjk_distance(const SummaSpitballShapeView* const a,
                                         const SummaSpitballTransform        xf_a,
                                         const SummaSpitballMat3             rot_a,
                                         const SummaSpitballShapeView* const b,
                                         const SummaSpitballTransform        xf_b,
                                         const SummaSpitballMat3             rot_b,
                                         float* const                        out_dist,
                                         SummaSpitballVec3* const            out_normal,
                                         SummaSpitballVec3* const            out_pa,
                                         SummaSpitballVec3* const            out_pb) {
    /* Fast analytical sphere-sphere distance. */
    if (a->type == SUMMA_SPITBALL_SHAPE_SPHERE && b->type == SUMMA_SPITBALL_SHAPE_SPHERE) {
        const SummaSpitballVec3 d     = summa_spitball__v3_sub(xf_b.position, xf_a.position);
        const float             r_sum = a->as.sphere.radius + b->as.sphere.radius;
        const float             d2    = summa_spitball__v3_len_sq(d);
        if (d2 <= r_sum * r_sum) {
            *out_dist = 0.0f;
            return false;
        }
        const float             len = sqrtf(d2);
        const SummaSpitballVec3 n   = summa_spitball__v3_scale(d, 1.0f / len);
        *out_dist                   = len - r_sum;
        *out_normal                 = n;
        *out_pa = summa_spitball__v3_add(xf_a.position, summa_spitball__v3_scale(n, a->as.sphere.radius));
        *out_pb = summa_spitball__v3_sub(xf_b.position, summa_spitball__v3_scale(n, b->as.sphere.radius));
        return true;
    }

    SummaSpitballVec3 dir = summa_spitball__v3_sub(xf_a.position, xf_b.position);
    if (summa_spitball__v3_len_sq(dir) <= 1e-12f) {
        dir = summa_spitball__v3(1.0f, 0.0f, 0.0f);
    }

    SummaSpitballDistSimplex s = {};
    s.pts[0] = summa_spitball__support_mink(a, xf_a, rot_a, b, xf_b, rot_b, summa_spitball__v3_neg(dir));
    s.w[0]   = 1.0f;
    s.count  = 1u;

    for (uint32_t iter = 0u; iter < 24u; iter++) {
        SummaSpitballVec3 pa = {};
        SummaSpitballVec3 pb = {};
        SummaSpitballVec3 v  = summa_spitball__dist_simplex_eval(&s, &pa, &pb);
        const float       v2 = summa_spitball__v3_len_sq(v);
        if (v2 <= 1e-10f) {
            *out_dist = 0.0f;
            return false;
        }

        const SummaSpitballMinkPt sup =
            summa_spitball__support_mink(a, xf_a, rot_a, b, xf_b, rot_b, summa_spitball__v3_neg(v));

        bool dup = false;
        for (uint32_t k = 0u; k < s.count; k++) {
            if (summa_spitball__v3_len_sq(summa_spitball__v3_sub(sup.v, s.pts[k].v)) <= 1e-10f) {
                dup = true;
                break;
            }
        }
        const float sv = summa_spitball__v3_dot(v, sup.v);
        if (dup || (v2 - sv) <= 1e-6f * fmaxf(1.0f, v2)) {
            const float dist = sqrtf(v2);
            *out_dist        = dist;
            *out_normal      = summa_spitball__v3_scale(v, -1.0f / dist);
            *out_pa          = pa;
            *out_pb          = pb;
            return true;
        }

        s.pts[s.count++] = sup;

        if (s.count == 2u) {
            const SummaSpitballVec3 ab = summa_spitball__v3_sub(s.pts[1].v, s.pts[0].v);
            const float             d2 = summa_spitball__v3_len_sq(ab);
            if (d2 <= 1e-12f) {
                s.count = 1u;
                s.w[0]  = 1.0f;
            } else {
                const float t = -summa_spitball__v3_dot(s.pts[0].v, ab) / d2;
                if (t <= 0.0f) {
                    s.count = 1u;
                    s.w[0]  = 1.0f;
                } else if (t >= 1.0f) {
                    s.pts[0] = s.pts[1];
                    s.count  = 1u;
                    s.w[0]   = 1.0f;
                } else {
                    s.w[0] = 1.0f - t;
                    s.w[1] = t;
                }
            }
        } else if (s.count == 3u) {
            SummaSpitballDistSimplex next = {};
            summa_spitball__dist_simplex_tri(s.pts[0], s.pts[1], s.pts[2], &next);
            s = next;
        } else if (s.count == 4u) {
            const SummaSpitballVec3 ab0         = summa_spitball__v3_sub(s.pts[1].v, s.pts[0].v);
            const SummaSpitballVec3 ac0         = summa_spitball__v3_sub(s.pts[2].v, s.pts[0].v);
            const SummaSpitballVec3 ad0         = summa_spitball__v3_sub(s.pts[3].v, s.pts[0].v);
            const float             vol6        = summa_spitball__v3_dot(summa_spitball__v3_cross(ab0, ac0), ad0);
            const bool              degenerate  = (fabsf(vol6) <= 1e-10f);
            static const uint32_t   faces[4][4] = {
                {0u, 1u, 2u, 3u},
                {0u, 2u, 3u, 1u},
                {0u, 3u, 1u, 2u},
                {1u, 3u, 2u, 0u},
            };
            bool                     any_outside = false;
            float                    best_d2     = FLT_MAX;
            SummaSpitballDistSimplex best_s      = {};
            for (uint32_t fi = 0u; fi < 4u; fi++) {
                const SummaSpitballMinkPt p0        = s.pts[faces[fi][0]];
                const SummaSpitballMinkPt p1        = s.pts[faces[fi][1]];
                const SummaSpitballMinkPt p2        = s.pts[faces[fi][2]];
                const SummaSpitballMinkPt op        = s.pts[faces[fi][3]];
                bool                      test_face = degenerate;
                if (!test_face) {
                    const SummaSpitballVec3 fn    = summa_spitball__v3_cross(summa_spitball__v3_sub(p1.v, p0.v),
                                                                             summa_spitball__v3_sub(p2.v, p0.v));
                    const float             s_op  = summa_spitball__v3_dot(fn, summa_spitball__v3_sub(op.v, p0.v));
                    const float             s_org = summa_spitball__v3_dot(fn, summa_spitball__v3_neg(p0.v));
                    test_face                     = (s_op * s_org < 0.0f);
                }
                if (test_face) {
                    any_outside                  = true;
                    SummaSpitballDistSimplex tri = {};
                    summa_spitball__dist_simplex_tri(p0, p1, p2, &tri);
                    const SummaSpitballVec3 tv = summa_spitball__dist_simplex_eval(&tri, nullptr, nullptr);
                    const float             td = summa_spitball__v3_len_sq(tv);
                    if (td < best_d2) {
                        best_d2 = td;
                        best_s  = tri;
                    }
                }
            }
            if (!any_outside || (degenerate && best_d2 <= 1e-10f)) {
                *out_dist = 0.0f;
                return false;
            }
            s = best_s;
        }
    }

    SummaSpitballVec3 pa = {};
    SummaSpitballVec3 pb = {};
    SummaSpitballVec3 v  = summa_spitball__dist_simplex_eval(&s, &pa, &pb);
    const float       v2 = summa_spitball__v3_len_sq(v);
    if (v2 <= 1e-10f) {
        *out_dist = 0.0f;
        return false;
    }
    const float dist = sqrtf(v2);
    *out_dist        = dist;
    *out_normal      = summa_spitball__v3_scale(v, -1.0f / dist);
    *out_pa          = pa;
    *out_pb          = pb;
    return true;
}

/* Conservative Advancement TOI sweep between moving body A and obstacle B over t in [0, 1]. */
static bool summa_spitball__sweep_toi_pair(const SummaSpitballWorld* const   world,
                                           const SummaSpitballSimBody* const a,
                                           const SummaSpitballTransform      xf_a0,
                                           const SummaSpitballVec3           disp_a,
                                           const SummaSpitballVec3           ang_a,
                                           const SummaSpitballSimBody* const b,
                                           const SummaSpitballTransform      xf_b0,
                                           const SummaSpitballVec3           disp_b,
                                           const SummaSpitballVec3           ang_b,
                                           float* const                      out_toi,
                                           SummaSpitballVec3* const          out_normal,
                                           SummaSpitballVec3* const          out_pa,
                                           SummaSpitballVec3* const          out_pb) {
    const SummaSpitballShapeView view_a = summa_spitball__body_shape_view(world, &a->shape);
    const float                  ang_ma = sqrtf(summa_spitball__v3_len_sq(ang_a));

    if (b->shape.type == SUMMA_SPITBALL_SHAPE_PLANE) {
        const SummaSpitballVec3 pn      = b->shape.as.plane.normal;
        const float             pd      = b->shape.as.plane.distance;
        const SummaSpitballVec3 neg_pn  = summa_spitball__v3_neg(pn);
        const float             v_lin   = -summa_spitball__v3_dot(disp_a, pn);
        const float             v_close = v_lin + ang_ma * a->bounding_radius;
        if (v_close <= 1e-6f) {
            return false;
        }
        const SummaSpitballMat3 r0 = summa_spitball__quat_to_mat3(xf_a0.rotation);
        const SummaSpitballVec3 s0 = summa_spitball__support_mat(&view_a, xf_a0, r0, neg_pn);
        const float             d0 = summa_spitball__v3_dot(s0, pn) - pd;
        if (d0 <= 0.0f) {
            return false;
        }
        const float target = fmaxf(1e-4f, fminf(0.002f, 0.1f * a->inner_radius));
        float       t      = 0.0f;
        for (uint32_t iter = 0u; iter < 24u; iter++) {
            const SummaSpitballTransform xft = {
                .position = summa_spitball__v3_add(xf_a0.position, summa_spitball__v3_scale(disp_a, t)),
                .rotation =
                    (ang_ma > 1e-6f) ? summa_spitball__quat_integrate_fast(xf_a0.rotation, ang_a, t) : xf_a0.rotation,
            };
            const SummaSpitballMat3 rt = summa_spitball__quat_to_mat3(xft.rotation);
            const SummaSpitballVec3 sp = summa_spitball__support_mat(&view_a, xft, rt, neg_pn);
            const float             sd = summa_spitball__v3_dot(sp, pn) - pd;
            if (sd <= target) {
                *out_toi    = t;
                *out_normal = neg_pn; /* A -> B */
                *out_pa     = sp;
                *out_pb     = summa_spitball__v3_sub(sp, summa_spitball__v3_scale(pn, sd));
                return true;
            }
            const float step = fmaxf((sd - 0.5f * target) / v_close, 1e-4f);
            t += step;
            if (t > 1.0f) {
                return false;
            }
        }
        return false;
    }

    const SummaSpitballShapeView view_b  = summa_spitball__body_shape_view(world, &b->shape);
    const SummaSpitballVec3      rel_d   = summa_spitball__v3_sub(disp_a, disp_b);
    const float                  ang_mb  = sqrtf(summa_spitball__v3_len_sq(ang_b));
    const float                  ang_bnd = ang_ma * a->bounding_radius + ang_mb * b->bounding_radius;
    const float min_ir = (b->inner_radius > 1e-6f) ? fminf(a->inner_radius, b->inner_radius) : a->inner_radius;
    const float target = fmaxf(1e-4f, fminf(0.002f, 0.1f * min_ir));

    float             t       = 0.0f;
    float             t_prev  = 0.0f;
    SummaSpitballVec3 last_n  = summa_spitball__v3(0.0f, 1.0f, 0.0f);
    SummaSpitballVec3 last_pa = xf_a0.position;
    SummaSpitballVec3 last_pb = xf_b0.position;

    for (uint32_t iter = 0u; iter < 24u; iter++) {
        const SummaSpitballTransform xfa = {
            .position = summa_spitball__v3_add(xf_a0.position, summa_spitball__v3_scale(disp_a, t)),
            .rotation =
                (ang_ma > 1e-6f) ? summa_spitball__quat_integrate_fast(xf_a0.rotation, ang_a, t) : xf_a0.rotation,
        };
        const SummaSpitballTransform xfb = {
            .position = summa_spitball__v3_add(xf_b0.position, summa_spitball__v3_scale(disp_b, t)),
            .rotation =
                (ang_mb > 1e-6f) ? summa_spitball__quat_integrate_fast(xf_b0.rotation, ang_b, t) : xf_b0.rotation,
        };
        const SummaSpitballMat3 ra = summa_spitball__quat_to_mat3(xfa.rotation);
        const SummaSpitballMat3 rb = summa_spitball__quat_to_mat3(xfb.rotation);

        float             dist = 0.0f;
        SummaSpitballVec3 n    = {};
        SummaSpitballVec3 pa   = {};
        SummaSpitballVec3 pb   = {};
        const bool        sep  = summa_spitball__gjk_distance(&view_a, xfa, ra, &view_b, xfb, rb, &dist, &n, &pa, &pb);

        if (!sep) {
            if (iter == 0u) {
                /* Already penetrating at t = 0: handled by discrete solver. */
                return false;
            }
            /* Bisect [t_prev, t] to recover non-penetrating impact surface. */
            float lo = t_prev;
            float hi = t;
            for (uint32_t bi = 0u; bi < 8u; bi++) {
                const float                  mid = 0.5f * (lo + hi);
                const SummaSpitballTransform ma  = {
                    .position = summa_spitball__v3_add(xf_a0.position, summa_spitball__v3_scale(disp_a, mid)),
                    .rotation = (ang_ma > 1e-6f) ? summa_spitball__quat_integrate_fast(xf_a0.rotation, ang_a, mid)
                                                 : xf_a0.rotation,
                };
                const SummaSpitballTransform mb = {
                    .position = summa_spitball__v3_add(xf_b0.position, summa_spitball__v3_scale(disp_b, mid)),
                    .rotation = (ang_mb > 1e-6f) ? summa_spitball__quat_integrate_fast(xf_b0.rotation, ang_b, mid)
                                                 : xf_b0.rotation,
                };
                float             md  = 0.0f;
                SummaSpitballVec3 mn  = {};
                SummaSpitballVec3 mpa = {};
                SummaSpitballVec3 mpb = {};
                if (summa_spitball__gjk_distance(&view_a,
                                                 ma,
                                                 summa_spitball__quat_to_mat3(ma.rotation),
                                                 &view_b,
                                                 mb,
                                                 summa_spitball__quat_to_mat3(mb.rotation),
                                                 &md,
                                                 &mn,
                                                 &mpa,
                                                 &mpb)) {
                    lo      = mid;
                    last_n  = mn;
                    last_pa = mpa;
                    last_pb = mpb;
                } else {
                    hi = mid;
                }
            }
            *out_toi    = lo;
            *out_normal = last_n;
            *out_pa     = last_pa;
            *out_pb     = last_pb;
            return true;
        }

        last_n  = n;
        last_pa = pa;
        last_pb = pb;

        if (dist <= target) {
            if (iter == 0u && summa_spitball__v3_dot(rel_d, n) + ang_bnd <= 1e-6f) {
                return false;
            }
            *out_toi    = t;
            *out_normal = n;
            *out_pa     = pa;
            *out_pb     = pb;
            return true;
        }

        const float v_close = summa_spitball__v3_dot(rel_d, n) + ang_bnd;
        if (v_close <= 1e-6f) {
            return false;
        }
        t_prev           = t;
        const float step = fmaxf((dist - 0.5f * target) / v_close, 1e-4f);
        t += step;
        if (t > 1.0f) {
            return false;
        }
    }
    return false;
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__ccd_advance_body(SummaSpitballWorld* const   world,
                                                                      const uint32_t              idx_a,
                                                                      SummaSpitballSimBody* const a,
                                                                      const float                 sub_dt,
                                                                      const SummaSpitballVec3     init_pv,
                                                                      const SummaSpitballVec3     init_pw) {
    float             rem_dt = sub_dt;
    SummaSpitballVec3 pv     = init_pv;
    SummaSpitballVec3 pw     = init_pw;

    for (uint32_t bounce = 0u; bounce < 3u && rem_dt > 1e-6f; bounce++) {
        const SummaSpitballVec3 total_v = summa_spitball__v3_add(a->linear_velocity, pv);
        const SummaSpitballVec3 total_w = summa_spitball__v3_add(a->angular_velocity, pw);
        const SummaSpitballVec3 disp_a  = summa_spitball__v3_scale(total_v, rem_dt);
        const SummaSpitballVec3 ang_a   = summa_spitball__v3_scale(total_w, rem_dt);
        const float             disp_l2 = summa_spitball__v3_len_sq(disp_a);
        if (disp_l2 <= 1e-12f) {
            if (summa_spitball__v3_len_sq(ang_a) > 1e-16f) {
                a->transform.rotation = summa_spitball__quat_integrate_fast(a->transform.rotation, total_w, rem_dt);
                a->rot                = summa_spitball__quat_to_mat3(a->transform.rotation);
                if (!a->is_isotropic_inertia) {
                    summa_spitball__recompute_body_inertia_and_locks(a);
                }
            }
            break;
        }

        const SummaSpitballTransform xf_a0 = a->transform;
        const SummaSpitballTransform xf_a1 = {
            .position = summa_spitball__v3_add(xf_a0.position, disp_a),
            .rotation = xf_a0.rotation,
        };
        const SummaSpitballShapeView view_a = summa_spitball__body_shape_view(world, &a->shape);
        const float pad = (summa_spitball__v3_len_sq(ang_a) > 1e-10f) ? (a->bounding_radius + 0.02f) : 0.02f;
        const SummaSpitballAabb swept_aabb = summa_spitball_aabb_expand(
            summa_spitball_aabb_union(summa_spitball__shape_view_compute_aabb(&view_a, xf_a0),
                                      summa_spitball__shape_view_compute_aabb(&view_a, xf_a1)),
            pad);

        float             best_toi = 2.0f;
        uint32_t          best_idx = UINT32_MAX;
        SummaSpitballVec3 best_n   = {};
        SummaSpitballVec3 best_pa  = {};
        SummaSpitballVec3 best_pb  = {};

        /* 1. Test infinite planes. */
        for (size_t pi = 0u; pi < world->plane_body_count; pi++) {
            const uint32_t                    p_idx = world->plane_body_indices[pi];
            const SummaSpitballSimBody* const pb    = &world->sim_bodies[p_idx];
            if (!pb->alive || pb->is_sensor != 0u || !summa_spitball__can_bodies_collide(world, idx_a, p_idx)) {
                continue;
            }
            float             toi = 0.0f;
            SummaSpitballVec3 n = {}, pa = {}, pbh = {};
            if (summa_spitball__sweep_toi_pair(world,
                                               a,
                                               xf_a0,
                                               disp_a,
                                               ang_a,
                                               pb,
                                               pb->transform,
                                               summa_spitball_vec3_zero(),
                                               summa_spitball_vec3_zero(),
                                               &toi,
                                               &n,
                                               &pa,
                                               &pbh) &&
                toi < best_toi) {
                best_toi = toi;
                best_idx = p_idx;
                best_n   = n;
                best_pa  = pa;
                best_pb  = pbh;
            }
        }

        /* 2. Test bounded bodies overlapping the swept AABB. */
        for (size_t bi = 0u; bi < world->body_cap; bi++) {
            const uint32_t other_idx = (uint32_t)bi;
            if (other_idx == idx_a) {
                continue;
            }
            const SummaSpitballSimBody* const ob = &world->sim_bodies[other_idx];
            if (!ob->alive || ob->is_sensor != 0u || ob->shape.type == SUMMA_SPITBALL_SHAPE_PLANE) {
                continue;
            }
            if (!summa_spitball__can_bodies_collide(world, idx_a, other_idx)) {
                continue;
            }
            SummaSpitballVec3 disp_b = summa_spitball_vec3_zero();
            SummaSpitballVec3 ang_b  = summa_spitball_vec3_zero();
            if (ob->type == SUMMA_SPITBALL_BODY_DYNAMIC && !ob->is_sleeping && !ob->ccd_handled) {
                disp_b = summa_spitball__v3_scale(world->solver_vels[other_idx].v, rem_dt);
                ang_b  = summa_spitball__v3_scale(world->solver_vels[other_idx].w, rem_dt);
            } else if (ob->type == SUMMA_SPITBALL_BODY_KINEMATIC) {
                disp_b = summa_spitball__v3_scale(ob->linear_velocity, rem_dt);
                ang_b  = summa_spitball__v3_scale(ob->angular_velocity, rem_dt);
            }
            SummaSpitballAabb ob_aabb = ob->world_aabb;
            if (summa_spitball__v3_len_sq(disp_b) > 1e-12f) {
                const SummaSpitballAabb ob_end = {
                    .min = summa_spitball__v3_add(ob_aabb.min, disp_b),
                    .max = summa_spitball__v3_add(ob_aabb.max, disp_b),
                };
                ob_aabb = summa_spitball_aabb_union(ob_aabb, ob_end);
            }
            if (!summa_spitball__aabb_overlap(swept_aabb, ob_aabb)) {
                continue;
            }
            float             toi = 0.0f;
            SummaSpitballVec3 n = {}, pa = {}, pbh = {};
            if (summa_spitball__sweep_toi_pair(
                    world, a, xf_a0, disp_a, ang_a, ob, ob->transform, disp_b, ang_b, &toi, &n, &pa, &pbh) &&
                toi < best_toi) {
                best_toi = toi;
                best_idx = other_idx;
                best_n   = n;
                best_pa  = pa;
                best_pb  = pbh;
            }
        }

        if (best_idx == UINT32_MAX || best_toi > 1.0f) {
            a->transform.position = summa_spitball__v3_add(a->transform.position, disp_a);
            if (summa_spitball__v3_len_sq(ang_a) > 1e-16f) {
                a->transform.rotation = summa_spitball__quat_integrate_fast(a->transform.rotation, total_w, rem_dt);
                a->rot                = summa_spitball__quat_to_mat3(a->transform.rotation);
                if (!a->is_isotropic_inertia) {
                    summa_spitball__recompute_body_inertia_and_locks(a);
                }
            }
            break;
        }

        /* Advance A to exact TOI impact pose. */
        const float dt_hit = best_toi * rem_dt;
        a->transform.position =
            summa_spitball__v3_add(a->transform.position, summa_spitball__v3_scale(total_v, dt_hit));
        if (summa_spitball__v3_len_sq(total_w) > 1e-16f && dt_hit > 0.0f) {
            a->transform.rotation = summa_spitball__quat_integrate_fast(a->transform.rotation, total_w, dt_hit);
            a->rot                = summa_spitball__quat_to_mat3(a->transform.rotation);
            if (!a->is_isotropic_inertia) {
                summa_spitball__recompute_body_inertia_and_locks(a);
            }
        }

        /* Resolve swept impact impulse (restitution + Coulomb friction) at witness point. */
        SummaSpitballSimBody* const ob    = &world->sim_bodies[best_idx];
        const bool                  b_dyn = (ob->type == SUMMA_SPITBALL_BODY_DYNAMIC);
        if (b_dyn && ob->is_sleeping) {
            ob->is_sleeping = 0u;
            ob->sleep_timer = 0.0f;
            world->solver_vels[best_idx] =
                (SummaSpitballSolverVel){.v = ob->linear_velocity, .w = ob->angular_velocity};
        }

        /* Resolve swept impact impulse using a multi-point contact manifold when available so flat faces do not
         * receive an asymmetric single-corner spin impulse from GJK closest-feature ambiguity. */
        const SummaSpitballShapeView view_b   = summa_spitball__body_shape_view(world, &ob->shape);
        const SummaSpitballTransform xf_probe = {
            .position = summa_spitball__v3_add(a->transform.position, summa_spitball__v3_scale(best_n, 0.004f)),
            .rotation = a->transform.rotation,
        };
        SummaSpitballManifoldResult mf       = {};
        SummaSpitballVec3           imp_n    = best_n;
        SummaSpitballVec3           pts[4]   = {};
        uint32_t                    pt_count = 0u;
        if (summa_spitball__collide_shapes(&view_a, xf_probe, a->rot, &view_b, ob->transform, ob->rot, &mf) &&
            mf.count > 0u && summa_spitball__v3_dot(mf.normal, best_n) > 0.5f) {
            imp_n    = mf.normal;
            pt_count = (mf.count <= 4u) ? mf.count : 4u;
            for (uint32_t k = 0u; k < pt_count; k++) {
                pts[k] =
                    summa_spitball__v3_scale(summa_spitball__v3_add(mf.points[k].point_a, mf.points[k].point_b), 0.5f);
            }
        } else {
            pt_count = 1u;
            pts[0]   = summa_spitball__v3_scale(summa_spitball__v3_add(best_pa, best_pb), 0.5f);
        }

        SummaSpitballVec3       ra[4]       = {};
        SummaSpitballVec3       rb[4]       = {};
        float                   eff_n[4]    = {};
        float                   bounce_v[4] = {};
        float                   jn_acc[4]   = {};
        const float             rest        = fmaxf(a->restitution, ob->restitution);
        const SummaSpitballVec3 vb0         = b_dyn ? world->solver_vels[best_idx].v : ob->linear_velocity;
        const SummaSpitballVec3 wb0         = b_dyn ? world->solver_vels[best_idx].w : ob->angular_velocity;
        for (uint32_t k = 0u; k < pt_count; k++) {
            ra[k]    = summa_spitball__v3_sub(pts[k], a->transform.position);
            rb[k]    = summa_spitball__v3_sub(pts[k], ob->transform.position);
            eff_n[k] = summa_spitball__effective_mass_dir(a, ob, ra[k], rb[k], imp_n);
            const SummaSpitballVec3 va =
                summa_spitball__v3_add(a->linear_velocity, summa_spitball__v3_cross(a->angular_velocity, ra[k]));
            const SummaSpitballVec3 vb  = summa_spitball__v3_add(vb0, summa_spitball__v3_cross(wb0, rb[k]));
            const float             vn0 = summa_spitball__v3_dot(summa_spitball__v3_sub(vb, va), imp_n);
            bounce_v[k]                 = (vn0 < -world->config.restitution_threshold) ? (-rest * vn0) : 0.0f;
        }

        const uint32_t iters = (pt_count > 1u) ? 4u : 1u;
        for (uint32_t si = 0u; si < iters; si++) {
            for (uint32_t k = 0u; k < pt_count; k++) {
                if (eff_n[k] <= 0.0f) {
                    continue;
                }
                const SummaSpitballVec3 vb = b_dyn ? world->solver_vels[best_idx].v : ob->linear_velocity;
                const SummaSpitballVec3 wb = b_dyn ? world->solver_vels[best_idx].w : ob->angular_velocity;
                const SummaSpitballVec3 vpa =
                    summa_spitball__v3_add(a->linear_velocity, summa_spitball__v3_cross(a->angular_velocity, ra[k]));
                const SummaSpitballVec3 vpb = summa_spitball__v3_add(vb, summa_spitball__v3_cross(wb, rb[k]));
                const float             vn  = summa_spitball__v3_dot(summa_spitball__v3_sub(vpb, vpa), imp_n);
                const float             djn = (bounce_v[k] - vn) * eff_n[k];
                const float             old = jn_acc[k];
                const float             njn = fmaxf(old + djn, 0.0f);
                const float             imp = njn - old;
                jn_acc[k]                   = njn;
                if (imp != 0.0f) {
                    const SummaSpitballVec3 p_n = summa_spitball__v3_scale(imp_n, imp);
                    a->linear_velocity =
                        summa_spitball__v3_sub(a->linear_velocity, summa_spitball__v3_mul(a->inv_mass_vec, p_n));
                    a->angular_velocity = summa_spitball__v3_sub(
                        a->angular_velocity,
                        summa_spitball__apply_world_inv_inertia(a, summa_spitball__v3_cross(ra[k], p_n)));
                    if (b_dyn) {
                        world->solver_vels[best_idx].v = summa_spitball__v3_add(
                            world->solver_vels[best_idx].v, summa_spitball__v3_mul(ob->inv_mass_vec, p_n));
                        world->solver_vels[best_idx].w = summa_spitball__v3_add(
                            world->solver_vels[best_idx].w,
                            summa_spitball__apply_world_inv_inertia(ob, summa_spitball__v3_cross(rb[k], p_n)));
                        ob->linear_velocity  = world->solver_vels[best_idx].v;
                        ob->angular_velocity = world->solver_vels[best_idx].w;
                    }
                }
            }
        }

        float       total_jn = 0.0f;
        const float mu       = summa_spitball__safe_sqrtf(fmaxf(a->friction, 0.0f) * fmaxf(ob->friction, 0.0f));
        for (uint32_t k = 0u; k < pt_count; k++) {
            total_jn += jn_acc[k];
            if (jn_acc[k] <= 0.0f || mu <= 0.0f) {
                continue;
            }
            const SummaSpitballVec3 vb = b_dyn ? world->solver_vels[best_idx].v : ob->linear_velocity;
            const SummaSpitballVec3 wb = b_dyn ? world->solver_vels[best_idx].w : ob->angular_velocity;
            const SummaSpitballVec3 vpa =
                summa_spitball__v3_add(a->linear_velocity, summa_spitball__v3_cross(a->angular_velocity, ra[k]));
            const SummaSpitballVec3 vpb = summa_spitball__v3_add(vb, summa_spitball__v3_cross(wb, rb[k]));
            const SummaSpitballVec3 dv  = summa_spitball__v3_sub(vpb, vpa);
            const SummaSpitballVec3 vt =
                summa_spitball__v3_sub(dv, summa_spitball__v3_scale(imp_n, summa_spitball__v3_dot(dv, imp_n)));
            const float vt_l = sqrtf(summa_spitball__v3_len_sq(vt));
            if (vt_l > 1e-6f) {
                const SummaSpitballVec3 t_dir = summa_spitball__v3_scale(vt, 1.0f / vt_l);
                const float             eff_t = summa_spitball__effective_mass_dir(a, ob, ra[k], rb[k], t_dir);
                const float             jt    = summa_spitball__clampf(-vt_l * eff_t, -mu * jn_acc[k], mu * jn_acc[k]);
                if (jt != 0.0f) {
                    const SummaSpitballVec3 p_t = summa_spitball__v3_scale(t_dir, jt);
                    a->linear_velocity =
                        summa_spitball__v3_sub(a->linear_velocity, summa_spitball__v3_mul(a->inv_mass_vec, p_t));
                    a->angular_velocity = summa_spitball__v3_sub(
                        a->angular_velocity,
                        summa_spitball__apply_world_inv_inertia(a, summa_spitball__v3_cross(ra[k], p_t)));
                    if (b_dyn) {
                        world->solver_vels[best_idx].v = summa_spitball__v3_add(
                            world->solver_vels[best_idx].v, summa_spitball__v3_mul(ob->inv_mass_vec, p_t));
                        world->solver_vels[best_idx].w = summa_spitball__v3_add(
                            world->solver_vels[best_idx].w,
                            summa_spitball__apply_world_inv_inertia(ob, summa_spitball__v3_cross(rb[k], p_t)));
                        ob->linear_velocity  = world->solver_vels[best_idx].v;
                        ob->angular_velocity = world->solver_vels[best_idx].w;
                    }
                }
            }
        }

        summa_spitball__enforce_velocity_locks(a);
        world->solver_vels[idx_a].v = a->linear_velocity;
        world->solver_vels[idx_a].w = a->angular_velocity;
        pv                          = summa_spitball_vec3_zero();
        pw                          = summa_spitball_vec3_zero();
        rem_dt *= (1.0f - best_toi);
        if (best_toi < 1e-4f && total_jn <= 0.0f) {
            break;
        }
    }
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__integrate_positions(SummaSpitballWorld* const world,
                                                                         const float               sub_dt) {
    const bool has_pos    = world->solver_has_pos_error;
    const bool enable_ccd = world->config.enable_ccd;
    bool       any_ccd    = false;

    /* Pass 1: Sync dynamic solver velocities and run swept TOI/CCD for fast or bullet bodies before moving others. */
    for (size_t i = 0u; i < world->body_cap; i++) {
        SummaSpitballSimBody* const b = &world->sim_bodies[i];
        b->ccd_handled                = 0u;
        if (!b->alive || b->type != SUMMA_SPITBALL_BODY_DYNAMIC || b->is_sleeping) {
            continue;
        }
        SummaSpitballVec3 lv = world->solver_vels[i].v;
        SummaSpitballVec3 wv = world->solver_vels[i].w;
        SummaSpitballVec3 pv = has_pos ? world->solver_pseudo_vels[i].v : summa_spitball_vec3_zero();
        SummaSpitballVec3 pw = has_pos ? world->solver_pseudo_vels[i].w : summa_spitball_vec3_zero();
        if (b->linear_lock_mask != 0u) {
            if (b->linear_lock_mask & SUMMA_SPITBALL_LOCK_X) {
                lv.x = 0.0f;
                pv.x = 0.0f;
            }
            if (b->linear_lock_mask & SUMMA_SPITBALL_LOCK_Y) {
                lv.y = 0.0f;
                pv.y = 0.0f;
            }
            if (b->linear_lock_mask & SUMMA_SPITBALL_LOCK_Z) {
                lv.z = 0.0f;
                pv.z = 0.0f;
            }
        }
        if (b->angular_lock_mask != 0u) {
            if (b->angular_lock_mask & SUMMA_SPITBALL_LOCK_X) {
                wv.x = 0.0f;
                pw.x = 0.0f;
            }
            if (b->angular_lock_mask & SUMMA_SPITBALL_LOCK_Y) {
                wv.y = 0.0f;
                pw.y = 0.0f;
            }
            if (b->angular_lock_mask & SUMMA_SPITBALL_LOCK_Z) {
                wv.z = 0.0f;
                pw.z = 0.0f;
            }
        }
        b->linear_velocity  = lv;
        b->angular_velocity = wv;

        if (b->is_sensor == 0u && b->inner_radius > 1e-6f && (b->is_bullet != 0u || enable_ccd)) {
            const SummaSpitballVec3 total_v = summa_spitball__v3_add(lv, pv);
            const SummaSpitballVec3 disp    = summa_spitball__v3_scale(total_v, sub_dt);
            const float thresh = (b->is_bullet != 0u) ? (0.1f * b->inner_radius) : (0.5f * b->inner_radius);
            if (summa_spitball__v3_len_sq(disp) > thresh * thresh) {
                summa_spitball__ccd_advance_body(world, (uint32_t)i, b, sub_dt, pv, pw);
                summa_spitball__sync_body_proxy(world, b);
                b->force       = summa_spitball_vec3_zero();
                b->torque      = summa_spitball_vec3_zero();
                b->ccd_handled = 1u;
                any_ccd        = true;
            }
        }
    }

    /* Pass 2: Standard discrete position integration for remaining active bodies. */
    for (size_t i = 0u; i < world->body_cap; i++) {
        SummaSpitballSimBody* const b = &world->sim_bodies[i];
        if (!b->alive || b->type == SUMMA_SPITBALL_BODY_STATIC) {
            continue;
        }
        if (b->type == SUMMA_SPITBALL_BODY_DYNAMIC && (b->is_sleeping || b->ccd_handled)) {
            continue;
        }

        SummaSpitballVec3 lv = {};
        SummaSpitballVec3 wv = {};
        SummaSpitballVec3 pv = {};
        SummaSpitballVec3 pw = {};
        if (b->type == SUMMA_SPITBALL_BODY_DYNAMIC) {
            lv = b->linear_velocity;
            wv = b->angular_velocity;
            if (has_pos) {
                pv = world->solver_pseudo_vels[i].v;
                pw = world->solver_pseudo_vels[i].w;
                if (b->linear_lock_mask != 0u) {
                    if (b->linear_lock_mask & SUMMA_SPITBALL_LOCK_X) {
                        pv.x = 0.0f;
                    }
                    if (b->linear_lock_mask & SUMMA_SPITBALL_LOCK_Y) {
                        pv.y = 0.0f;
                    }
                    if (b->linear_lock_mask & SUMMA_SPITBALL_LOCK_Z) {
                        pv.z = 0.0f;
                    }
                }
                if (b->angular_lock_mask != 0u) {
                    if (b->angular_lock_mask & SUMMA_SPITBALL_LOCK_X) {
                        pw.x = 0.0f;
                    }
                    if (b->angular_lock_mask & SUMMA_SPITBALL_LOCK_Y) {
                        pw.y = 0.0f;
                    }
                    if (b->angular_lock_mask & SUMMA_SPITBALL_LOCK_Z) {
                        pw.z = 0.0f;
                    }
                }
            }
        } else {
            summa_spitball__enforce_velocity_locks(b);
            lv = b->linear_velocity;
            wv = b->angular_velocity;
        }

        const SummaSpitballVec3 total_v = summa_spitball__v3_add(lv, pv);
        const SummaSpitballVec3 total_w = summa_spitball__v3_add(wv, pw);
        const SummaSpitballVec3 disp    = summa_spitball__v3_scale(total_v, sub_dt);
        const bool              moved   = (summa_spitball__v3_len_sq(disp) > 0.0f);
        const bool              rotated = (summa_spitball__v3_len_sq(total_w) > 1e-16f);

        if (moved) {
            b->transform.position = summa_spitball__v3_add(b->transform.position, disp);
        }
        if (rotated) {
            b->transform.rotation = summa_spitball__quat_integrate_fast(b->transform.rotation, total_w, sub_dt);
            b->rot                = summa_spitball__quat_to_mat3(b->transform.rotation);
            if (b->type == SUMMA_SPITBALL_BODY_DYNAMIC && !b->is_isotropic_inertia) {
                summa_spitball__recompute_body_inertia_and_locks(b);
            }
        }
        if (moved || (rotated && b->shape.type != SUMMA_SPITBALL_SHAPE_SPHERE)) {
            summa_spitball__sync_body_proxy(world, b);
        }

        b->force  = summa_spitball_vec3_zero();
        b->torque = summa_spitball_vec3_zero();
    }

    if (any_ccd) {
        for (size_t i = 0u; i < world->body_cap; i++) {
            world->sim_bodies[i].ccd_handled = 0u;
        }
    }
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__emit_step_events(SummaSpitballWorld* const world) {
    world->event_count = 0u;
    size_t m           = 0u;
    while (m < world->manifold_count) {
        SummaSpitballManifoldEntry* const me = &world->manifolds[m];
        if (me->touching) {
            me->prev_touching = true;
            m++;
        } else {
            if (me->step_start_touching) {
                const SummaSpitballVec3 rep_pt = (me->manifold.point_count > 0u) ? me->manifold.points[0].world_point_a
                                                                                 : summa_spitball_vec3_zero();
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
            }
            summa_spitball__remove_manifold_at(world, m);
        }
    }
    world->public_manifolds_dirty = true;
    world->events_dirty           = true;
}

static SUMMA_SPITBALL__NOINLINE void summa_spitball__sync_events(SummaSpitballWorld* const world) {
    if (world == nullptr || !world->events_dirty)
        return;
    const size_t need = world->event_count + world->manifold_count;
    if (need > world->event_cap) {
        void* const ep =
            summa_spitball__grow_array(world->events, &world->event_cap, need, 64u, sizeof(SummaSpitballContactEvent));
        if (ep != nullptr)
            world->events = (SummaSpitballContactEvent*)ep;
    }
    if (world->events != nullptr) {
        for (size_t m = 0u; m < world->manifold_count; m++) {
            const SummaSpitballManifoldEntry* const me = &world->manifolds[m];
            if (!me->touching)
                continue;
            if (world->event_count >= world->event_cap)
                break;
            const SummaSpitballVec3 rep_pt =
                (me->manifold.point_count > 0u) ? me->manifold.points[0].world_point_a : summa_spitball_vec3_zero();
            const float rep_depth = (me->manifold.point_count > 0u) ? me->manifold.points[0].depth : 0.0f;
            world->events[world->event_count++] = (SummaSpitballContactEvent){
                .type      = me->step_start_touching ? SUMMA_SPITBALL_EVENT_STAY : SUMMA_SPITBALL_EVENT_BEGIN,
                .body_a    = me->manifold.body_a,
                .body_b    = me->manifold.body_b,
                .is_sensor = me->manifold.is_sensor,
                .normal    = me->manifold.normal,
                .point     = rep_pt,
                .depth     = rep_depth,
            };
        }
    }
    world->events_dirty = false;
}

void summa_spitball_world_step(SummaSpitballWorld* const world, const float dt) {
    if (world == nullptr || dt <= 0.0f) {
        return;
    }

    const uint32_t substeps = (world->config.substeps > 0u) ? world->config.substeps : 1u;
    const float    sub_dt   = dt / (float)substeps;

    if (world->body_cap + 4u > world->solver_vel_cap) {
        const size_t                  cap = world->body_cap + 4u;
        SummaSpitballSolverVel* const sv =
            (SummaSpitballSolverVel*)summa_spitball__realloc(world->solver_vels, cap, sizeof(SummaSpitballSolverVel));
        if (sv != nullptr) {
            world->solver_vels = sv;
        }
        SummaSpitballSolverVel* const pv = (SummaSpitballSolverVel*)summa_spitball__realloc(
            world->solver_pseudo_vels, cap, sizeof(SummaSpitballSolverVel));
        if (pv != nullptr) {
            world->solver_pseudo_vels = pv;
        }
        if (sv == nullptr || pv == nullptr) {
            return;
        }
        world->solver_vel_cap = cap;
    }

    /* Preserve pre-step touching flags across substeps in-place without heap allocation. */
    for (size_t m = 0u; m < world->manifold_count; m++) {
        world->manifolds[m].step_start_touching = world->manifolds[m].prev_touching;
    }
    for (size_t ji = 0u; ji < world->joint_cap; ji++) {
        if (world->joints[ji].alive) {
            world->joints[ji].reaction_impulse = 0.0f;
            world->joints[ji].substep_impulse  = 0.0f;
        }
    }

    for (uint32_t sub = 0u; sub < substeps; sub++) {
        summa_spitball__update_manifolds(world);
        summa_spitball__integrate_forces(world, sub_dt);
        summa_spitball__prepare_joints(world, sub_dt);
        summa_spitball__prepare_contacts(world, sub_dt);

        for (uint32_t iter = 0u; iter < world->config.solver_iterations; iter++) {
            const bool reverse = (iter & 1u) != 0u;
            summa_spitball__solve_joints_velocity(world, sub_dt);
            summa_spitball__solve_contacts_velocity(world, reverse);
        }
        summa_spitball__check_breakable_joints(world);
        summa_spitball__writeback_contacts_impulses(world);

        summa_spitball__solve_contacts_position(world, sub_dt);
        summa_spitball__integrate_positions(world, sub_dt);
        summa_spitball__update_sleeping(world, sub_dt);
    }

    summa_spitball__emit_step_events(world);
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
        .is_bullet          = false,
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
        if (next != nullptr) {
            world->bodies = next;
        }
        SummaSpitballSimBody* const sim_next =
            (SummaSpitballSimBody*)summa_spitball__realloc(world->sim_bodies, new_cap, sizeof(SummaSpitballSimBody));
        if (sim_next != nullptr) {
            world->sim_bodies = sim_next;
        }
        if (next == nullptr || sim_next == nullptr) {
            return SUMMA_SPITBALL_INVALID_BODY_ID;
        }
        for (size_t i = world->body_cap; i < new_cap; i++) {
            world->bodies[i]                = (SummaSpitballBody){};
            world->bodies[i].generation     = 1u;
            world->sim_bodies[i]            = (SummaSpitballSimBody){};
            world->sim_bodies[i].generation = 1u;
            world->sim_bodies[i].bvh_proxy  = SUMMA_SPITBALL_BVH_NULL_NODE;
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

    SummaSpitballBodyShape bs = {.type = desc->shape.type};
    switch (desc->shape.type) {
    case SUMMA_SPITBALL_SHAPE_SPHERE:
        bs.as.sphere.radius = desc->shape.as.sphere.radius;
        break;
    case SUMMA_SPITBALL_SHAPE_BOX:
        bs.as.box.half_extents = desc->shape.as.box.half_extents;
        break;
    case SUMMA_SPITBALL_SHAPE_CAPSULE:
        bs.as.capsule.radius      = desc->shape.as.capsule.radius;
        bs.as.capsule.half_height = desc->shape.as.capsule.half_height;
        break;
    case SUMMA_SPITBALL_SHAPE_PLANE:
        bs.as.plane.normal   = desc->shape.as.plane.normal;
        bs.as.plane.distance = desc->shape.as.plane.distance;
        break;
    case SUMMA_SPITBALL_SHAPE_CONVEX_HULL: {
        const uint32_t hi = summa_spitball__hull_alloc(world, &desc->shape);
        if (hi == UINT32_MAX) {
            if (world->free_body_count == world->free_body_cap) {
                const size_t    fc = (world->free_body_cap == 0u) ? 64u : world->free_body_cap * 2u;
                uint32_t* const fn = (uint32_t*)summa_spitball__realloc(world->free_bodies, fc, sizeof(uint32_t));
                if (fn != nullptr) {
                    world->free_bodies   = fn;
                    world->free_body_cap = fc;
                }
            }
            if (world->free_body_count < world->free_body_cap) {
                world->free_bodies[world->free_body_count++] = slot_idx;
            }
            return SUMMA_SPITBALL_INVALID_BODY_ID;
        }
        bs.as.hull.hull_index = hi;
        break;
    }
    default:
        break;
    }

    SummaSpitballSimBody* const b = &world->sim_bodies[slot_idx];
    const uint32_t              g = (b->generation == 0u) ? 1u : b->generation;
    *b                            = (SummaSpitballSimBody){};
    b->alive                      = 1u;
    b->generation                 = g;
    b->type  = (uint8_t)((desc->shape.type == SUMMA_SPITBALL_SHAPE_PLANE) ? SUMMA_SPITBALL_BODY_STATIC : desc->type);
    b->shape = bs;
    b->transform.position = desc->position;
    b->transform.rotation = summa_spitball_quat_normalize(desc->rotation);
    b->rot                = summa_spitball__quat_to_mat3(b->transform.rotation);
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
    if (desc->collision_category != 1u || desc->collision_mask != 0xFFFFFFFFu) {
        world->has_custom_filters = true;
    }
    b->is_sensor = desc->is_sensor ? 1u : 0u;
    b->can_sleep = desc->can_sleep ? 1u : 0u;
    b->is_bullet = desc->is_bullet ? 1u : 0u;
    b->user_data = desc->user_data;
    b->bvh_proxy = SUMMA_SPITBALL_BVH_NULL_NODE;

    SummaSpitballBody* const cb = &world->bodies[slot_idx];
    cb->generation              = g;
    cb->alive                   = 1u;
    cb->type                    = b->type;
    cb->transform               = b->transform;
    cb->shape.type              = desc->shape.type;
    switch (desc->shape.type) {
    case SUMMA_SPITBALL_SHAPE_SPHERE:
        cb->shape.as.sphere = desc->shape.as.sphere;
        break;
    case SUMMA_SPITBALL_SHAPE_BOX:
        cb->shape.as.box = desc->shape.as.box;
        break;
    case SUMMA_SPITBALL_SHAPE_CAPSULE:
        cb->shape.as.capsule = desc->shape.as.capsule;
        break;
    case SUMMA_SPITBALL_SHAPE_PLANE:
        cb->shape.as.plane = desc->shape.as.plane;
        break;
    case SUMMA_SPITBALL_SHAPE_CONVEX_HULL: {
        const uint32_t vc                 = desc->shape.as.hull.vertex_count;
        const uint32_t fc                 = desc->shape.as.hull.face_count;
        cb->shape.as.hull.vertex_count    = vc;
        cb->shape.as.hull.face_count      = fc;
        cb->shape.as.hull.bounding_radius = desc->shape.as.hull.bounding_radius;
        cb->shape.as.hull.volume          = desc->shape.as.hull.volume;
        cb->shape.as.hull.centroid        = desc->shape.as.hull.centroid;
        if (vc > 0u) {
            memcpy(cb->shape.as.hull.vertices, desc->shape.as.hull.vertices, vc * sizeof(SummaSpitballVec3));
        }
        if (fc > 0u) {
            memcpy(cb->shape.as.hull.faces, desc->shape.as.hull.faces, fc * sizeof(SummaSpitballHullFace));
        }
        break;
    }
    default:
        break;
    }

    const SummaSpitballShapeView view = summa_spitball__body_shape_view(world, &b->shape);
    if (b->type == SUMMA_SPITBALL_BODY_DYNAMIC) {
        const SummaSpitballMassProps mp =
            (desc->mass > 0.0f)
                ? summa_spitball__shape_view_compute_mass_explicit(&view, desc->mass)
                : summa_spitball__shape_view_compute_mass(&view, desc->density > 0.0f ? desc->density : 1.0f);
        b->mass              = mp.mass;
        b->inv_mass          = mp.inv_mass;
        b->local_inv_inertia = mp.local_inv_inertia;
        summa_spitball__classify_body_inertia(b);
    }

    summa_spitball__compute_body_bsphere(b, world);
    summa_spitball__recompute_body_inertia_and_locks(b);
    summa_spitball__enforce_velocity_locks(b);
    b->world_aabb = summa_spitball__shape_view_compute_aabb_rot(&view, b->transform.position, b->rot);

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

    world->sap_dirty = true;
    world->body_count++;
    return (SummaSpitballBodyId){.index = slot_idx, .generation = g};
}

bool summa_spitball_world_destroy_body(SummaSpitballWorld* const world, const SummaSpitballBodyId id) {
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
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

    if (world->events_dirty) {
        summa_spitball__sync_events(world);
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
    world->public_manifolds_dirty = true;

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
    if (b->shape.type == SUMMA_SPITBALL_SHAPE_CONVEX_HULL) {
        summa_spitball__hull_free(world, b->shape.as.hull.hull_index);
    }

    summa_spitball__wake_overlapping_aabb(world, old_aabb, id.index);

    uint32_t next_gen = b->generation + 1u;
    if (next_gen == 0u) {
        next_gen = 1u;
    }
    *b                                 = (SummaSpitballSimBody){};
    b->alive                           = 0u;
    b->generation                      = next_gen;
    b->bvh_proxy                       = SUMMA_SPITBALL_BVH_NULL_NODE;
    world->bodies[id.index].alive      = 0u;
    world->bodies[id.index].generation = next_gen;
    world->sap_dirty                   = true;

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
    return summa_spitball__get_sim_body(world, id) != nullptr;
}

SummaSpitballTransform summa_spitball_body_get_transform(const SummaSpitballWorld* const world,
                                                         const SummaSpitballBodyId       id) {
    const SummaSpitballSimBody* const b = summa_spitball__get_sim_body(world, id);
    return (b != nullptr) ? b->transform : summa_spitball_transform_identity();
}

void summa_spitball_body_set_transform(SummaSpitballWorld* const    world,
                                       const SummaSpitballBodyId    id,
                                       const SummaSpitballTransform xf) {
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
    if (b == nullptr) {
        return;
    }
    const SummaSpitballAabb old_aabb = summa_spitball_aabb_expand(b->world_aabb, 0.05f);
    b->transform.position            = xf.position;
    b->transform.rotation            = summa_spitball_quat_normalize(xf.rotation);
    b->rot                           = summa_spitball__quat_to_mat3(b->transform.rotation);
    summa_spitball__recompute_body_inertia_and_locks(b);
    summa_spitball__sync_body_proxy(world, b);
    summa_spitball_body_wake(world, id);
    summa_spitball__wake_overlapping_aabb(world, old_aabb, id.index);
    summa_spitball__wake_overlapping_aabb(world, summa_spitball_aabb_expand(b->world_aabb, 0.05f), id.index);
}

SummaSpitballVec3 summa_spitball_body_get_position(const SummaSpitballWorld* const world,
                                                   const SummaSpitballBodyId       id) {
    const SummaSpitballSimBody* const b = summa_spitball__get_sim_body(world, id);
    return (b != nullptr) ? b->transform.position : summa_spitball_vec3_zero();
}

void summa_spitball_body_set_position(SummaSpitballWorld* const world,
                                      const SummaSpitballBodyId id,
                                      const SummaSpitballVec3   pos) {
    const SummaSpitballSimBody* const b = summa_spitball__get_sim_body(world, id);
    if (b == nullptr) {
        return;
    }
    summa_spitball_body_set_transform(
        world, id, (SummaSpitballTransform){.position = pos, .rotation = b->transform.rotation});
}

SummaSpitballQuat summa_spitball_body_get_rotation(const SummaSpitballWorld* const world,
                                                   const SummaSpitballBodyId       id) {
    const SummaSpitballSimBody* const b = summa_spitball__get_sim_body(world, id);
    return (b != nullptr) ? b->transform.rotation : summa_spitball_quat_identity();
}

void summa_spitball_body_set_rotation(SummaSpitballWorld* const world,
                                      const SummaSpitballBodyId id,
                                      const SummaSpitballQuat   rot) {
    const SummaSpitballSimBody* const b = summa_spitball__get_sim_body(world, id);
    if (b == nullptr) {
        return;
    }
    summa_spitball_body_set_transform(
        world, id, (SummaSpitballTransform){.position = b->transform.position, .rotation = rot});
}

SummaSpitballVec3 summa_spitball_body_get_linear_velocity(const SummaSpitballWorld* const world,
                                                          const SummaSpitballBodyId       id) {
    const SummaSpitballSimBody* const b = summa_spitball__get_sim_body(world, id);
    return (b != nullptr) ? b->linear_velocity : summa_spitball_vec3_zero();
}

void summa_spitball_body_set_linear_velocity(SummaSpitballWorld* const world,
                                             const SummaSpitballBodyId id,
                                             const SummaSpitballVec3   vel) {
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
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
    const SummaSpitballSimBody* const b = summa_spitball__get_sim_body(world, id);
    return (b != nullptr) ? b->angular_velocity : summa_spitball_vec3_zero();
}

void summa_spitball_body_set_angular_velocity(SummaSpitballWorld* const world,
                                              const SummaSpitballBodyId id,
                                              const SummaSpitballVec3   ang_vel) {
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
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
    const SummaSpitballSimBody* const b = summa_spitball__get_sim_body(world, id);
    return (b != nullptr) ? b->mass : 0.0f;
}

float summa_spitball_body_get_inv_mass(const SummaSpitballWorld* const world, const SummaSpitballBodyId id) {
    const SummaSpitballSimBody* const b = summa_spitball__get_sim_body(world, id);
    return (b != nullptr) ? b->inv_mass : 0.0f;
}

SummaSpitballBodyType summa_spitball_body_get_type(const SummaSpitballWorld* const world,
                                                   const SummaSpitballBodyId       id) {
    const SummaSpitballSimBody* const b = summa_spitball__get_sim_body(world, id);
    return (b != nullptr) ? (SummaSpitballBodyType)b->type : SUMMA_SPITBALL_BODY_STATIC;
}

void summa_spitball_body_set_type(SummaSpitballWorld* const   world,
                                  const SummaSpitballBodyId   id,
                                  const SummaSpitballBodyType type) {
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
    if (b == nullptr || b->shape.type == SUMMA_SPITBALL_SHAPE_PLANE) {
        return;
    }
    b->type = (uint8_t)type;
    if (type == SUMMA_SPITBALL_BODY_STATIC) {
        b->mass                 = 0.0f;
        b->inv_mass             = 0.0f;
        b->local_inv_inertia    = summa_spitball_mat3_zero();
        b->is_diag_inertia      = 0u;
        b->is_isotropic_inertia = 0u;
        b->linear_velocity      = summa_spitball_vec3_zero();
        b->angular_velocity     = summa_spitball_vec3_zero();
        b->force                = summa_spitball_vec3_zero();
        b->torque               = summa_spitball_vec3_zero();
        b->is_sleeping          = 0u;
    } else if (type == SUMMA_SPITBALL_BODY_KINEMATIC) {
        b->mass                 = 0.0f;
        b->inv_mass             = 0.0f;
        b->local_inv_inertia    = summa_spitball_mat3_zero();
        b->is_diag_inertia      = 0u;
        b->is_isotropic_inertia = 0u;
        b->force                = summa_spitball_vec3_zero();
        b->torque               = summa_spitball_vec3_zero();
        b->is_sleeping          = 0u;
    } else {
        const SummaSpitballShapeView view = summa_spitball__body_shape_view(world, &b->shape);
        const SummaSpitballMassProps mp   = summa_spitball__shape_view_compute_mass(&view, 1.0f);
        b->mass                           = mp.mass;
        b->inv_mass                       = mp.inv_mass;
        b->local_inv_inertia              = mp.local_inv_inertia;
        summa_spitball__classify_body_inertia(b);
        b->is_sleeping = 0u;
        b->sleep_timer = 0.0f;
    }
    summa_spitball__recompute_body_inertia_and_locks(b);
    summa_spitball__wake_overlapping_aabb(world, summa_spitball_aabb_expand(b->world_aabb, 0.05f), id.index);
}

SummaSpitballMat4 summa_spitball_body_get_render_matrix(const SummaSpitballWorld* const world,
                                                        const SummaSpitballBodyId       id) {
    const SummaSpitballSimBody* const b = summa_spitball__get_sim_body(world, id);
    return (b != nullptr) ? summa_spitball_transform_to_mat4(b->transform) : summa_spitball_mat4_identity();
}

SummaSpitballAabb summa_spitball_body_get_aabb(const SummaSpitballWorld* const world, const SummaSpitballBodyId id) {
    const SummaSpitballSimBody* const b = summa_spitball__get_sim_body(world, id);
    return (b != nullptr) ? b->world_aabb : (SummaSpitballAabb){};
}

bool summa_spitball_body_is_sleeping(const SummaSpitballWorld* const world, const SummaSpitballBodyId id) {
    const SummaSpitballSimBody* const b = summa_spitball__get_sim_body(world, id);
    return (b != nullptr) && b->is_sleeping;
}

void summa_spitball_body_wake(SummaSpitballWorld* const world, const SummaSpitballBodyId id) {
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
    if (b == nullptr || b->type != SUMMA_SPITBALL_BODY_DYNAMIC) {
        return;
    }
    b->is_sleeping = 0u;
    b->sleep_timer = 0.0f;
}

void summa_spitball_body_set_sleeping(SummaSpitballWorld* const world,
                                      const SummaSpitballBodyId id,
                                      const bool                sleeping) {
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
    if (b == nullptr || b->type != SUMMA_SPITBALL_BODY_DYNAMIC) {
        return;
    }
    b->is_sleeping = sleeping ? 1u : 0u;
    b->sleep_timer = 0.0f;
    if (sleeping) {
        b->linear_velocity  = summa_spitball_vec3_zero();
        b->angular_velocity = summa_spitball_vec3_zero();
        b->force            = summa_spitball_vec3_zero();
        b->torque           = summa_spitball_vec3_zero();
    }
}

void* summa_spitball_body_get_user_data(const SummaSpitballWorld* const world, const SummaSpitballBodyId id) {
    const SummaSpitballSimBody* const b = summa_spitball__get_sim_body(world, id);
    return (b != nullptr) ? b->user_data : nullptr;
}

void summa_spitball_body_set_user_data(SummaSpitballWorld* const world,
                                       const SummaSpitballBodyId id,
                                       void* const               user_data) {
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
    if (b != nullptr) {
        b->user_data = user_data;
    }
}

void summa_spitball_body_set_linear_lock_mask(SummaSpitballWorld* const world,
                                              const SummaSpitballBodyId id,
                                              const uint8_t             mask) {
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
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
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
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
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
    if (b == nullptr) {
        return;
    }
    b->collision_category = category;
    b->collision_mask     = mask;
    if (category != 1u || mask != 0xFFFFFFFFu) {
        world->has_custom_filters = true;
    }
    summa_spitball_body_wake(world, id);
    summa_spitball__wake_overlapping_aabb(world, summa_spitball_aabb_expand(b->world_aabb, 0.05f), id.index);
}

void summa_spitball_body_set_sensor(SummaSpitballWorld* const world,
                                    const SummaSpitballBodyId id,
                                    const bool                is_sensor) {
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
    if (b != nullptr) {
        b->is_sensor = is_sensor ? 1u : 0u;
        summa_spitball_body_wake(world, id);
        summa_spitball__wake_overlapping_aabb(world, summa_spitball_aabb_expand(b->world_aabb, 0.05f), id.index);
    }
}

bool summa_spitball_body_is_bullet(const SummaSpitballWorld* const world, const SummaSpitballBodyId id) {
    const SummaSpitballSimBody* const b = summa_spitball__get_sim_body(world, id);
    return (b != nullptr) ? (b->is_bullet != 0u) : false;
}

void summa_spitball_body_set_bullet(SummaSpitballWorld* const world,
                                    const SummaSpitballBodyId id,
                                    const bool                is_bullet) {
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
    if (b != nullptr) {
        b->is_bullet = is_bullet ? 1u : 0u;
    }
}

void summa_spitball_body_set_friction(SummaSpitballWorld* const world,
                                      const SummaSpitballBodyId id,
                                      const float               friction) {
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
    if (b != nullptr) {
        b->friction = fmaxf(friction, 0.0f);
    }
}

void summa_spitball_body_set_restitution(SummaSpitballWorld* const world,
                                         const SummaSpitballBodyId id,
                                         const float               restitution) {
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
    if (b != nullptr) {
        b->restitution = summa_spitball__clampf(restitution, 0.0f, 1.0f);
    }
}

void summa_spitball_body_set_damping(SummaSpitballWorld* const world,
                                     const SummaSpitballBodyId id,
                                     const float               linear_damping,
                                     const float               angular_damping) {
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
    if (b != nullptr) {
        b->linear_damping  = fmaxf(linear_damping, 0.0f);
        b->angular_damping = fmaxf(angular_damping, 0.0f);
    }
}

void summa_spitball_body_set_gravity_scale(SummaSpitballWorld* const world,
                                           const SummaSpitballBodyId id,
                                           const float               gravity_scale) {
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
    if (b != nullptr) {
        b->gravity_scale = gravity_scale;
        summa_spitball_body_wake(world, id);
    }
}

void summa_spitball_body_apply_force(SummaSpitballWorld* const world,
                                     const SummaSpitballBodyId id,
                                     const SummaSpitballVec3   force) {
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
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
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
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
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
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
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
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
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, id);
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
        .motor_damping     = 0.0f,
        .break_impulse     = 0.0f,
    };
}

SummaSpitballJointId summa_spitball_world_create_joint(SummaSpitballWorld* const           world,
                                                       const SummaSpitballJointDesc* const desc) {
    if (world == nullptr || desc == nullptr) {
        return SUMMA_SPITBALL_INVALID_JOINT_ID;
    }
    SummaSpitballSimBody* const a = summa_spitball__get_sim_body_mut(world, desc->body_a);
    SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, desc->body_b);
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
    j->idx_a                    = desc->body_a.index;
    j->idx_b                    = desc->body_b.index;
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
    j->lower_limit     = fminf(desc->lower_limit, desc->upper_limit);
    j->upper_limit     = fmaxf(desc->lower_limit, desc->upper_limit);
    j->enable_motor    = desc->enable_motor;
    j->motor_speed     = desc->motor_speed;
    j->max_motor_force = desc->max_motor_force;
    j->motor_damping   = fmaxf(desc->motor_damping, 0.0f);
    j->break_impulse   = fmaxf(desc->break_impulse, 0.0f);

    if (!j->collide_connected) {
        a->non_colliding_joint_count++;
        b->non_colliding_joint_count++;
        world->non_colliding_joint_total++;
    }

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
    if (!j->collide_connected) {
        SummaSpitballSimBody* const a = summa_spitball__get_sim_body_mut(world, j->body_a);
        SummaSpitballSimBody* const b = summa_spitball__get_sim_body_mut(world, j->body_b);
        if (a != nullptr && a->non_colliding_joint_count > 0u) {
            a->non_colliding_joint_count--;
        }
        if (b != nullptr && b->non_colliding_joint_count > 0u) {
            b->non_colliding_joint_count--;
        }
        if (world->non_colliding_joint_total > 0u) {
            world->non_colliding_joint_total--;
        }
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
    const SummaSpitballSimBody* const a = summa_spitball__get_sim_body(world, j->body_a);
    const SummaSpitballSimBody* const b = summa_spitball__get_sim_body(world, j->body_b);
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
    const SummaSpitballSimBody* const a = summa_spitball__get_sim_body(world, j->body_a);
    const SummaSpitballSimBody* const b = summa_spitball__get_sim_body(world, j->body_b);
    if (a == nullptr || b == nullptr) {
        return 0.0f;
    }
    const SummaSpitballVec3 pa = summa_spitball_transform_point(a->transform, j->local_anchor_a);
    const SummaSpitballVec3 pb = summa_spitball_transform_point(b->transform, j->local_anchor_b);
    const SummaSpitballVec3 ax =
        summa_spitball_vec3_normalize(summa_spitball_transform_dir(a->transform, j->local_axis_a));
    return summa_spitball_vec3_dot(summa_spitball_vec3_sub(pb, pa), ax);
}

void summa_spitball_joint_set_limits(SummaSpitballWorld* const  world,
                                     const SummaSpitballJointId id,
                                     const bool                 enable_limits,
                                     const float                lower_limit,
                                     const float                upper_limit) {
    SummaSpitballJoint* const j = summa_spitball__get_joint_mut(world, id);
    if (j == nullptr) {
        return;
    }
    j->enable_limits = enable_limits;
    j->lower_limit   = fminf(lower_limit, upper_limit);
    j->upper_limit   = fmaxf(lower_limit, upper_limit);
    summa_spitball_body_wake(world, j->body_a);
    summa_spitball_body_wake(world, j->body_b);
}

void summa_spitball_joint_set_motor(SummaSpitballWorld* const  world,
                                    const SummaSpitballJointId id,
                                    const bool                 enable_motor,
                                    const float                motor_speed,
                                    const float                max_motor_force) {
    SummaSpitballJoint* const j = summa_spitball__get_joint_mut(world, id);
    if (j == nullptr) {
        return;
    }
    j->enable_motor    = enable_motor;
    j->motor_speed     = motor_speed;
    j->max_motor_force = fmaxf(max_motor_force, 0.0f);
    summa_spitball_body_wake(world, j->body_a);
    summa_spitball_body_wake(world, j->body_b);
}

void summa_spitball_joint_set_motor_damping(SummaSpitballWorld* const  world,
                                            const SummaSpitballJointId id,
                                            const float                motor_damping) {
    SummaSpitballJoint* const j = summa_spitball__get_joint_mut(world, id);
    if (j == nullptr) {
        return;
    }
    j->motor_damping = fmaxf(motor_damping, 0.0f);
    summa_spitball_body_wake(world, j->body_a);
    summa_spitball_body_wake(world, j->body_b);
}

void summa_spitball_joint_set_break_impulse(SummaSpitballWorld* const  world,
                                            const SummaSpitballJointId id,
                                            const float                break_impulse) {
    SummaSpitballJoint* const j = summa_spitball__get_joint_mut(world, id);
    if (j == nullptr) {
        return;
    }
    j->break_impulse = fmaxf(break_impulse, 0.0f);
    summa_spitball_body_wake(world, j->body_a);
    summa_spitball_body_wake(world, j->body_b);
}

float summa_spitball_joint_get_reaction_impulse(const SummaSpitballWorld* const world, const SummaSpitballJointId id) {
    const SummaSpitballJoint* const j = summa_spitball__get_joint(world, id);
    return (j != nullptr) ? j->reaction_impulse : 0.0f;
}

/* ── Spatial Queries & Events Implementation ─────────────────────────────── */

SummaSpitballQueryFilter summa_spitball_query_filter_default(void) {
    return (SummaSpitballQueryFilter){
        .category_mask   = 0xFFFFFFFFu,
        .include_sensors = false,
        .ignore_body     = SUMMA_SPITBALL_INVALID_BODY_ID,
    };
}

static bool summa_spitball__filter_allows(const SummaSpitballSimBody* const b,
                                          const uint32_t                    idx,
                                          const SummaSpitballQueryFilter    filter) {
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

static bool summa_spitball__gjk_raycast_shape(const SummaSpitballShapeView* const shape,
                                              const SummaSpitballTransform        xf,
                                              const SummaSpitballVec3             origin,
                                              const SummaSpitballVec3             dir_unit,
                                              const float                         max_distance,
                                              const float                         dilate_radius,
                                              float* const                        out_distance,
                                              SummaSpitballVec3* const            out_normal) {
    const SummaSpitballMat3 rot     = summa_spitball__quat_to_mat3(xf.rotation);
    const SummaSpitballVec3 r       = summa_spitball__v3_scale(dir_unit, max_distance);
    float                   lambda  = 0.0f;
    SummaSpitballVec3       x       = origin;
    SummaSpitballVec3       nrm     = summa_spitball_vec3_zero();
    SummaSpitballVec3       simp[4] = {};
    uint32_t                scount  = 0u;

    /* Initial support vector v from shape center toward ray origin. */
    SummaSpitballVec3 v = summa_spitball__v3_sub(x, xf.position);
    if (summa_spitball__v3_len_sq(v) <= 1e-12f) {
        v = summa_spitball__v3_neg(dir_unit);
    }

    for (uint32_t iter = 0u; iter < 64u; iter++) {
        const float v_len2 = summa_spitball__v3_len_sq(v);
        if (v_len2 <= 1e-10f) {
            *out_distance = lambda * max_distance;
            *out_normal   = (summa_spitball__v3_len_sq(nrm) > 1e-12f) ? nrm : summa_spitball__v3_neg(dir_unit);
            return true;
        }

        const SummaSpitballVec3 v_unit = summa_spitball__v3_scale(v, 1.0f / sqrtf(v_len2));
        SummaSpitballVec3       p      = summa_spitball__support_mat(shape, xf, rot, v_unit);
        if (dilate_radius > 0.0f) {
            p = summa_spitball__v3_add(p, summa_spitball__v3_scale(v_unit, dilate_radius));
        }
        const SummaSpitballVec3 w = summa_spitball__v3_sub(x, p);

        if (summa_spitball__v3_dot(w, v_unit) > 1e-6f) {
            const float r_dot_v = summa_spitball__v3_dot(r, v_unit);
            if (r_dot_v >= 0.0f) {
                return false;
            }
            const float delta = -summa_spitball__v3_dot(w, v_unit) / r_dot_v;
            lambda += delta;
            if (lambda > 1.0f) {
                return false;
            }
            x      = summa_spitball__v3_add(origin, summa_spitball__v3_scale(r, lambda));
            nrm    = v_unit;
            scount = 0u;
        }

        /* Add (p - x) relative to current x into simplex and compute closest point to origin. */
        if (scount < 4u) {
            const SummaSpitballVec3 rel_p = summa_spitball__v3_sub(p, x);
            bool                    dup   = false;
            for (uint32_t i = 0u; i < scount; i++) {
                if (summa_spitball__v3_len_sq(summa_spitball__v3_sub(rel_p, simp[i])) <= 1e-12f) {
                    dup = true;
                    break;
                }
            }
            if (!dup) {
                simp[scount++] = rel_p;
            } else if (summa_spitball__v3_dot(w, v_unit) <= 1e-6f) {
                *out_distance = lambda * max_distance;
                *out_normal   = (summa_spitball__v3_len_sq(nrm) > 1e-12f) ? nrm : summa_spitball__v3_neg(dir_unit);
                return true;
            }
        }

        SummaSpitballVec3       work[4] = {};
        const SummaSpitballVec3 c       = summa_spitball__gjk_closest_on_simplex(simp, &scount, work);
        for (uint32_t i = 0u; i < scount; i++) {
            simp[i] = work[i];
        }
        /* Closest point on shape to x is q = x + c, so vector from q toward x is -c. */
        v = summa_spitball__v3_neg(c);
    }

    if (summa_spitball__v3_len_sq(v) <= 1e-6f) {
        *out_distance = lambda * max_distance;
        *out_normal   = (summa_spitball__v3_len_sq(nrm) > 1e-12f) ? nrm : summa_spitball__v3_neg(dir_unit);
        return true;
    }
    return false;
}

static bool summa_spitball__raycast_body(const SummaSpitballWorld* const   world,
                                         const SummaSpitballSimBody* const b,
                                         const uint32_t                    idx,
                                         const SummaSpitballVec3           origin,
                                         const SummaSpitballVec3           dir_unit,
                                         const float                       max_distance,
                                         SummaSpitballRaycastHit* const    out_hit) {
    float             t   = 0.0f;
    SummaSpitballVec3 nrm = summa_spitball_vec3_zero();
    bool              hit = false;

    switch (b->shape.type) {
    case SUMMA_SPITBALL_SHAPE_PLANE: {
        const SummaSpitballVec3 pn    = b->shape.as.plane.normal;
        const float             sdist = summa_spitball__v3_dot(origin, pn) - b->shape.as.plane.distance;
        const float             denom = summa_spitball__v3_dot(dir_unit, pn);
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
        const SummaSpitballVec3 oc = summa_spitball__v3_sub(origin, b->transform.position);
        const float             r  = b->shape.as.sphere.radius;
        const float             hb = summa_spitball__v3_dot(oc, dir_unit);
        const float             c  = summa_spitball__v3_dot(oc, oc) - r * r;
        if (c <= 0.0f) {
            t   = 0.0f;
            nrm = (summa_spitball__v3_len_sq(oc) > 1e-12f) ? summa_spitball__v3_normalize(oc)
                                                           : summa_spitball__v3_neg(dir_unit);
            hit = true;
        } else {
            const float disc = hb * hb - c;
            if (disc >= 0.0f) {
                const float d = -hb - sqrtf(disc);
                if (d >= 0.0f && d <= max_distance) {
                    t                          = d;
                    const SummaSpitballVec3 hp = summa_spitball__v3_add(origin, summa_spitball__v3_scale(dir_unit, d));
                    nrm = summa_spitball__v3_normalize(summa_spitball__v3_sub(hp, b->transform.position));
                    hit = true;
                }
            }
        }
        break;
    }
    case SUMMA_SPITBALL_SHAPE_BOX: {
        const SummaSpitballMat3 rot = b->rot;
        const SummaSpitballVec3 lo =
            summa_spitball__mat3_tmul_v3(rot, summa_spitball__v3_sub(origin, b->transform.position));
        const SummaSpitballVec3 ld     = summa_spitball__mat3_tmul_v3(rot, dir_unit);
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
                nrm = summa_spitball__v3_scale(rot.cols[hit_ax], hit_sg);
            } else {
                nrm = summa_spitball__v3_neg(dir_unit);
            }
            hit = true;
        }
        break;
    }
    case SUMMA_SPITBALL_SHAPE_CAPSULE: {
        const SummaSpitballMat3 rot = b->rot;
        const SummaSpitballVec3 lo =
            summa_spitball__mat3_tmul_v3(rot, summa_spitball__v3_sub(origin, b->transform.position));
        const SummaSpitballVec3 ld = summa_spitball__mat3_tmul_v3(rot, dir_unit);
        const float             r  = b->shape.as.capsule.radius;
        const float             hh = b->shape.as.capsule.half_height;

        const float             cy     = summa_spitball__clampf(lo.y, -hh, hh);
        const SummaSpitballVec3 oc_seg = summa_spitball__v3(lo.x, lo.y - cy, lo.z);
        const float             oc2    = summa_spitball__v3_len_sq(oc_seg);
        if (oc2 <= r * r) {
            t = 0.0f;
            const SummaSpitballVec3 l =
                (oc2 > 1e-12f) ? summa_spitball__v3_scale(oc_seg, 1.0f / sqrtf(oc2)) : summa_spitball__v3_neg(ld);
            nrm = summa_spitball__v3_normalize(summa_spitball__mat3_mul_v3(rot, l));
            hit = true;
            break;
        }

        float             best_t = max_distance + 1.0f;
        SummaSpitballVec3 best_n = summa_spitball_vec3_zero();

        /* 1. Infinite cylinder wall clipped to y in [-hh, hh]. */
        const float a_xz = ld.x * ld.x + ld.z * ld.z;
        if (a_xz > 1e-12f) {
            const float hb_xz = lo.x * ld.x + lo.z * ld.z;
            const float c_xz  = lo.x * lo.x + lo.z * lo.z - r * r;
            const float disc  = hb_xz * hb_xz - a_xz * c_xz;
            if (disc >= 0.0f) {
                const float tc = (-hb_xz - sqrtf(disc)) / a_xz;
                if (tc >= 0.0f && tc <= max_distance && tc < best_t) {
                    const float hy = lo.y + ld.y * tc;
                    if (hy >= -hh && hy <= hh) {
                        best_t = tc;
                        best_n =
                            summa_spitball__v3_normalize(summa_spitball__v3(lo.x + ld.x * tc, 0.0f, lo.z + ld.z * tc));
                    }
                }
            }
        }

        /* 2. Top (+hh) and bottom (-hh) hemispherical caps. */
        const float signs[2] = {hh, -hh};
        for (uint32_t s = 0u; s < 2u; s++) {
            const float             sy     = signs[s];
            const SummaSpitballVec3 oc_sph = summa_spitball__v3(lo.x, lo.y - sy, lo.z);
            const float             hb_sph = summa_spitball__v3_dot(oc_sph, ld);
            const float             c_sph  = summa_spitball__v3_len_sq(oc_sph) - r * r;
            const float             disc   = hb_sph * hb_sph - c_sph;
            if (disc >= 0.0f) {
                const float ts = -hb_sph - sqrtf(disc);
                if (ts >= 0.0f && ts <= max_distance && ts < best_t) {
                    best_t = ts;
                    best_n = summa_spitball__v3_normalize(
                        summa_spitball__v3(oc_sph.x + ld.x * ts, oc_sph.y + ld.y * ts, oc_sph.z + ld.z * ts));
                }
            }
        }

        if (best_t <= max_distance) {
            t   = best_t;
            nrm = summa_spitball__v3_normalize(summa_spitball__mat3_mul_v3(rot, best_n));
            hit = true;
        }
        break;
    }
    case SUMMA_SPITBALL_SHAPE_CONVEX_HULL: {
        const SummaSpitballShapeView view = summa_spitball__body_shape_view(world, &b->shape);
        if (view.as.hull != nullptr && view.as.hull->as.hull.face_count >= 4u) {
            const SummaSpitballShape* const hull = view.as.hull;
            const SummaSpitballMat3         rot  = b->rot;
            const SummaSpitballVec3         lo =
                summa_spitball__mat3_tmul_v3(rot, summa_spitball__v3_sub(origin, b->transform.position));
            const SummaSpitballVec3 ld = summa_spitball__mat3_tmul_v3(rot, dir_unit);

            float   t_enter  = 0.0f;
            float   t_exit   = max_distance;
            int32_t hit_face = -1;
            bool    ok       = true;

            for (uint32_t f = 0u; f < hull->as.hull.face_count; f++) {
                const SummaSpitballHullFace* const hf = &hull->as.hull.faces[f];
                const float                        num =
                    summa_spitball__v3_dot(summa_spitball__v3_sub(lo, hull->as.hull.vertices[hf->v0]), hf->normal);
                const float den = summa_spitball__v3_dot(ld, hf->normal);
                if (fabsf(den) <= 1e-8f) {
                    if (num > 1e-6f) {
                        ok = false;
                        break;
                    }
                } else {
                    const float tp = -num / den;
                    if (den < 0.0f) {
                        if (tp > t_enter) {
                            t_enter  = tp;
                            hit_face = (int32_t)f;
                        }
                    } else {
                        if (tp < t_exit) {
                            t_exit = tp;
                        }
                    }
                    if (t_enter > t_exit) {
                        ok = false;
                        break;
                    }
                }
            }

            if (ok) {
                t   = t_enter;
                nrm = (hit_face >= 0) ? summa_spitball__v3_normalize(
                                            summa_spitball__mat3_mul_v3(rot, hull->as.hull.faces[hit_face].normal))
                                      : summa_spitball__v3_neg(dir_unit);
                hit = true;
            }
        } else {
            hit =
                summa_spitball__gjk_raycast_shape(&view, b->transform, origin, dir_unit, max_distance, 0.0f, &t, &nrm);
        }
        break;
    }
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
        .point    = summa_spitball__v3_add(origin, summa_spitball__v3_scale(dir_unit, t)),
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
    const SummaSpitballVec3 dir_u = summa_spitball__v3_normalize(direction);
    if (summa_spitball__v3_len_sq(dir_u) <= 1e-12f) {
        return false;
    }

    SummaSpitballRaycastHit best       = {.fraction = 2.0f, .distance = max_distance + 1.0f};
    bool                    found      = false;
    float                   best_t     = max_distance;
    const SummaSpitballVec3 inv_dir    = summa_spitball__v3((fabsf(dir_u.x) > 1e-12f) ? (1.0f / dir_u.x) : INFINITY,
                                                            (fabsf(dir_u.y) > 1e-12f) ? (1.0f / dir_u.y) : INFINITY,
                                                            (fabsf(dir_u.z) > 1e-12f) ? (1.0f / dir_u.z) : INFINITY);
    const bool              inv_finite = isfinite(inv_dir.x) && isfinite(inv_dir.y) && isfinite(inv_dir.z);
    const SummaSpitballVec3 neg_orig_inv =
        inv_finite ? summa_spitball__v3(-origin.x * inv_dir.x, -origin.y * inv_dir.y, -origin.z * inv_dir.z)
                   : summa_spitball_vec3_zero();

    for (size_t pi = 0u; pi < world->plane_body_count; pi++) {
        const uint32_t                    idx = world->plane_body_indices[pi];
        const SummaSpitballSimBody* const b   = &world->sim_bodies[idx];
        if (!summa_spitball__filter_allows(b, idx, filter)) {
            continue;
        }
        SummaSpitballRaycastHit h = {};
        if (summa_spitball__raycast_body(world, b, idx, origin, dir_u, best_t, &h)) {
            best   = h;
            best_t = h.distance;
            found  = true;
        }
    }

    summa_spitball__ensure_bvh_synced(world);
    if (world->bvh.root != SUMMA_SPITBALL_BVH_NULL_NODE) {
        float      root_tmin = 0.0f;
        const bool root_hit =
            inv_finite ? summa_spitball__aabb_raycast_fast(
                             world->bvh.nodes[world->bvh.root].aabb, inv_dir, neg_orig_inv, best_t, &root_tmin)
                       : summa_spitball__aabb_raycast(
                             world->bvh.nodes[world->bvh.root].aabb, origin, inv_dir, best_t, &root_tmin);
        if (root_hit) {
            int32_t node_stack[256];
            float   tmin_stack[256];
            size_t  sp     = 0u;
            node_stack[sp] = world->bvh.root;
            tmin_stack[sp] = root_tmin;
            sp++;
            while (sp > 0u) {
                sp--;
                const int32_t nid       = node_stack[sp];
                const float   node_tmin = tmin_stack[sp];
                if (node_tmin > best_t) {
                    continue;
                }
                const SummaSpitballBvhNode* const n = &world->bvh.nodes[nid];
                if (summa_spitball__bvh_is_leaf(n)) {
                    const uint32_t                    b_idx = n->body_index;
                    const SummaSpitballSimBody* const b     = &world->sim_bodies[b_idx];
                    if (!summa_spitball__filter_allows(b, b_idx, filter)) {
                        continue;
                    }
                    float      leaf_t = 0.0f;
                    const bool lhit =
                        inv_finite
                            ? summa_spitball__aabb_raycast_fast(b->world_aabb, inv_dir, neg_orig_inv, best_t, &leaf_t)
                            : summa_spitball__aabb_raycast(b->world_aabb, origin, inv_dir, best_t, &leaf_t);
                    if (!lhit) {
                        continue;
                    }
                    SummaSpitballRaycastHit h = {};
                    if (summa_spitball__raycast_body(world, b, b_idx, origin, dir_u, best_t, &h)) {
                        best   = h;
                        best_t = h.distance;
                        found  = true;
                    }
                } else {
                    float      tl = 0.0f;
                    float      tr = 0.0f;
                    const bool hl = inv_finite
                                        ? summa_spitball__aabb_raycast_fast(
                                              world->bvh.nodes[n->left].aabb, inv_dir, neg_orig_inv, best_t, &tl)
                                        : summa_spitball__aabb_raycast(
                                              world->bvh.nodes[n->left].aabb, origin, inv_dir, best_t, &tl);
                    const bool hr = inv_finite
                                        ? summa_spitball__aabb_raycast_fast(
                                              world->bvh.nodes[n->right].aabb, inv_dir, neg_orig_inv, best_t, &tr)
                                        : summa_spitball__aabb_raycast(
                                              world->bvh.nodes[n->right].aabb, origin, inv_dir, best_t, &tr);
                    if (hl && hr) {
                        /* Push farther child first so nearer child is popped next to tighten best_t early. */
                        if (tl <= tr) {
                            if (sp < 256u) {
                                node_stack[sp] = n->right;
                                tmin_stack[sp] = tr;
                                sp++;
                            }
                            if (sp < 256u) {
                                node_stack[sp] = n->left;
                                tmin_stack[sp] = tl;
                                sp++;
                            }
                        } else {
                            if (sp < 256u) {
                                node_stack[sp] = n->left;
                                tmin_stack[sp] = tl;
                                sp++;
                            }
                            if (sp < 256u) {
                                node_stack[sp] = n->right;
                                tmin_stack[sp] = tr;
                                sp++;
                            }
                        }
                    } else if (hl && sp < 256u) {
                        node_stack[sp] = n->left;
                        tmin_stack[sp] = tl;
                        sp++;
                    } else if (hr && sp < 256u) {
                        node_stack[sp] = n->right;
                        tmin_stack[sp] = tr;
                        sp++;
                    }
                }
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
    const SummaSpitballVec3 dir_u = summa_spitball__v3_normalize(direction);
    if (summa_spitball__v3_len_sq(dir_u) <= 1e-12f) {
        return 0u;
    }

    size_t                  hit_count  = 0u;
    const SummaSpitballVec3 inv_dir    = summa_spitball__v3((fabsf(dir_u.x) > 1e-12f) ? (1.0f / dir_u.x) : INFINITY,
                                                            (fabsf(dir_u.y) > 1e-12f) ? (1.0f / dir_u.y) : INFINITY,
                                                            (fabsf(dir_u.z) > 1e-12f) ? (1.0f / dir_u.z) : INFINITY);
    const bool              inv_finite = isfinite(inv_dir.x) && isfinite(inv_dir.y) && isfinite(inv_dir.z);
    const SummaSpitballVec3 neg_orig_inv =
        inv_finite ? summa_spitball__v3(-origin.x * inv_dir.x, -origin.y * inv_dir.y, -origin.z * inv_dir.z)
                   : summa_spitball_vec3_zero();

    for (size_t pi = 0u; pi < world->plane_body_count; pi++) {
        const uint32_t                    idx = world->plane_body_indices[pi];
        const SummaSpitballSimBody* const b   = &world->sim_bodies[idx];
        if (!summa_spitball__filter_allows(b, idx, filter)) {
            continue;
        }
        SummaSpitballRaycastHit h = {};
        if (summa_spitball__raycast_body(world, b, idx, origin, dir_u, max_distance, &h)) {
            summa_spitball__insert_sorted_hit(out_hits, &hit_count, max_hits, h);
        }
    }

    summa_spitball__ensure_bvh_synced(world);
    if (world->bvh.root != SUMMA_SPITBALL_BVH_NULL_NODE) {
        int32_t local_stack[256];
        size_t  sp        = 0u;
        local_stack[sp++] = world->bvh.root;
        while (sp > 0u) {
            const int32_t                     nid  = local_stack[--sp];
            const SummaSpitballBvhNode* const n    = &world->bvh.nodes[nid];
            float                             tmin = 0.0f;
            const bool                        nhit =
                inv_finite ? summa_spitball__aabb_raycast_fast(n->aabb, inv_dir, neg_orig_inv, max_distance, &tmin)
                           : summa_spitball__aabb_raycast(n->aabb, origin, inv_dir, max_distance, &tmin);
            if (!nhit) {
                continue;
            }
            if (summa_spitball__bvh_is_leaf(n)) {
                const SummaSpitballSimBody* const b = &world->sim_bodies[n->body_index];
                if (!summa_spitball__filter_allows(b, n->body_index, filter)) {
                    continue;
                }
                float      leaf_t = 0.0f;
                const bool lhit =
                    inv_finite ? summa_spitball__aabb_raycast_fast(
                                     b->world_aabb, inv_dir, neg_orig_inv, max_distance, &leaf_t)
                               : summa_spitball__aabb_raycast(b->world_aabb, origin, inv_dir, max_distance, &leaf_t);
                if (!lhit) {
                    continue;
                }
                SummaSpitballRaycastHit h = {};
                if (summa_spitball__raycast_body(world, b, n->body_index, origin, dir_u, max_distance, &h)) {
                    summa_spitball__insert_sorted_hit(out_hits, &hit_count, max_hits, h);
                }
            } else if (sp + 2u <= 256u) {
                local_stack[sp++] = n->left;
                local_stack[sp++] = n->right;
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
    const SummaSpitballVec3 dir_u = summa_spitball__v3_normalize(direction);
    if (summa_spitball__v3_len_sq(dir_u) <= 1e-12f) {
        return false;
    }

    SummaSpitballRaycastHit best    = {.fraction = 2.0f, .distance = max_distance + 1.0f};
    bool                    found   = false;
    float                   best_t  = max_distance;
    const SummaSpitballVec3 inv_dir = summa_spitball__v3((fabsf(dir_u.x) > 1e-12f) ? (1.0f / dir_u.x) : INFINITY,
                                                         (fabsf(dir_u.y) > 1e-12f) ? (1.0f / dir_u.y) : INFINITY,
                                                         (fabsf(dir_u.z) > 1e-12f) ? (1.0f / dir_u.z) : INFINITY);

    for (size_t pi = 0u; pi < world->plane_body_count; pi++) {
        const uint32_t                    idx = world->plane_body_indices[pi];
        const SummaSpitballSimBody* const b   = &world->sim_bodies[idx];
        if (!summa_spitball__filter_allows(b, idx, filter)) {
            continue;
        }
        const SummaSpitballVec3 pn    = b->shape.as.plane.normal;
        const float             sdist = summa_spitball__v3_dot(origin, pn) - b->shape.as.plane.distance;
        const float             denom = summa_spitball__v3_dot(dir_u, pn);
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
            const SummaSpitballVec3 center_hit = summa_spitball__v3_add(origin, summa_spitball__v3_scale(dir_u, d));
            best_t                             = d;
            found                              = true;
            best                               = (SummaSpitballRaycastHit){
                .body_id  = (SummaSpitballBodyId){.index = idx, .generation = b->generation},
                .fraction = (max_distance > 0.0f) ? (d / max_distance) : 0.0f,
                .distance = d,
                .point    = summa_spitball__v3_sub(center_hit, summa_spitball__v3_scale(pn, radius)),
                .normal   = pn,
            };
        }
    }

    summa_spitball__ensure_bvh_synced(world);
    if (world->bvh.root != SUMMA_SPITBALL_BVH_NULL_NODE) {
        float root_tmin = 0.0f;
        if (summa_spitball__aabb_raycast(summa_spitball_aabb_expand(world->bvh.nodes[world->bvh.root].aabb, radius),
                                         origin,
                                         inv_dir,
                                         best_t,
                                         &root_tmin)) {
            int32_t node_stack[256];
            float   tmin_stack[256];
            size_t  sp     = 0u;
            node_stack[sp] = world->bvh.root;
            tmin_stack[sp] = root_tmin;
            sp++;
            while (sp > 0u) {
                sp--;
                const int32_t nid       = node_stack[sp];
                const float   node_tmin = tmin_stack[sp];
                if (node_tmin > best_t) {
                    continue;
                }
                const SummaSpitballBvhNode* const n = &world->bvh.nodes[nid];
                if (summa_spitball__bvh_is_leaf(n)) {
                    const uint32_t                    b_idx = n->body_index;
                    const SummaSpitballSimBody* const b     = &world->sim_bodies[b_idx];
                    if (!summa_spitball__filter_allows(b, b_idx, filter)) {
                        continue;
                    }
                    float leaf_t = 0.0f;
                    if (!summa_spitball__aabb_raycast(
                            summa_spitball_aabb_expand(b->world_aabb, radius), origin, inv_dir, best_t, &leaf_t)) {
                        continue;
                    }
                    const SummaSpitballShapeView view = summa_spitball__body_shape_view(world, &b->shape);
                    float                        d    = 0.0f;
                    SummaSpitballVec3            nrm  = {};
                    if (summa_spitball__gjk_raycast_shape(
                            &view, b->transform, origin, dir_u, best_t, radius, &d, &nrm)) {
                        const SummaSpitballVec3 center_hit =
                            summa_spitball__v3_add(origin, summa_spitball__v3_scale(dir_u, d));
                        best_t = d;
                        found  = true;
                        best   = (SummaSpitballRaycastHit){
                            .body_id  = (SummaSpitballBodyId){.index = b_idx, .generation = b->generation},
                            .fraction = (max_distance > 0.0f) ? (d / max_distance) : 0.0f,
                            .distance = d,
                            .point    = summa_spitball__v3_sub(center_hit, summa_spitball__v3_scale(nrm, radius)),
                            .normal   = nrm,
                        };
                    }
                } else {
                    float      tl = 0.0f;
                    float      tr = 0.0f;
                    const bool hl = summa_spitball__aabb_raycast(
                        summa_spitball_aabb_expand(world->bvh.nodes[n->left].aabb, radius),
                        origin,
                        inv_dir,
                        best_t,
                        &tl);
                    const bool hr = summa_spitball__aabb_raycast(
                        summa_spitball_aabb_expand(world->bvh.nodes[n->right].aabb, radius),
                        origin,
                        inv_dir,
                        best_t,
                        &tr);
                    if (hl && hr) {
                        if (tl <= tr) {
                            if (sp < 256u) {
                                node_stack[sp] = n->right;
                                tmin_stack[sp] = tr;
                                sp++;
                            }
                            if (sp < 256u) {
                                node_stack[sp] = n->left;
                                tmin_stack[sp] = tl;
                                sp++;
                            }
                        } else {
                            if (sp < 256u) {
                                node_stack[sp] = n->left;
                                tmin_stack[sp] = tl;
                                sp++;
                            }
                            if (sp < 256u) {
                                node_stack[sp] = n->right;
                                tmin_stack[sp] = tr;
                                sp++;
                            }
                        }
                    } else if (hl && sp < 256u) {
                        node_stack[sp] = n->left;
                        tmin_stack[sp] = tl;
                        sp++;
                    } else if (hr && sp < 256u) {
                        node_stack[sp] = n->right;
                        tmin_stack[sp] = tr;
                        sp++;
                    }
                }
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
        const uint32_t                    idx = world->plane_body_indices[pi];
        const SummaSpitballSimBody* const b   = &world->sim_bodies[idx];
        if (!summa_spitball__filter_allows(b, idx, filter)) {
            continue;
        }
        const SummaSpitballVec3 pn         = b->shape.as.plane.normal;
        const SummaSpitballVec3 min_corner = summa_spitball__v3((pn.x >= 0.0f) ? aabb.min.x : aabb.max.x,
                                                                (pn.y >= 0.0f) ? aabb.min.y : aabb.max.y,
                                                                (pn.z >= 0.0f) ? aabb.min.z : aabb.max.z);
        if (summa_spitball__v3_dot(min_corner, pn) <= b->shape.as.plane.distance) {
            out_bodies[count++] = (SummaSpitballBodyId){.index = idx, .generation = b->generation};
        }
    }

    summa_spitball__ensure_bvh_synced(world);
    if (world->bvh.root != SUMMA_SPITBALL_BVH_NULL_NODE) {
        int32_t local_stack[256];
        size_t  sp        = 0u;
        local_stack[sp++] = world->bvh.root;
        while (sp > 0u && count < max_bodies) {
            const int32_t                     nid = local_stack[--sp];
            const SummaSpitballBvhNode* const n   = &world->bvh.nodes[nid];
            if (!summa_spitball__aabb_overlap(n->aabb, aabb)) {
                continue;
            }
            if (summa_spitball__bvh_is_leaf(n)) {
                const SummaSpitballSimBody* const b = &world->sim_bodies[n->body_index];
                if (summa_spitball__filter_allows(b, n->body_index, filter) &&
                    summa_spitball__aabb_overlap(b->world_aabb, aabb)) {
                    out_bodies[count++] = (SummaSpitballBodyId){.index = n->body_index, .generation = b->generation};
                }
            } else if (sp + 2u <= 256u) {
                local_stack[sp++] = n->left;
                local_stack[sp++] = n->right;
            }
        }
    }
    return count;
}

static bool summa_spitball__point_in_shape(const SummaSpitballShapeView* const shape,
                                           const SummaSpitballTransform        xf,
                                           const SummaSpitballVec3             point) {
    switch (shape->type) {
    case SUMMA_SPITBALL_SHAPE_PLANE:
        return summa_spitball__v3_dot(point, shape->as.plane.normal) <= shape->as.plane.distance;
    case SUMMA_SPITBALL_SHAPE_SPHERE:
        return summa_spitball__v3_len_sq(summa_spitball__v3_sub(point, xf.position)) <=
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
        const SummaSpitballVec3 d  = summa_spitball__v3(lp.x, lp.y - cy, lp.z);
        return summa_spitball__v3_len_sq(d) <= shape->as.capsule.radius * shape->as.capsule.radius;
    }
    case SUMMA_SPITBALL_SHAPE_CONVEX_HULL: {
        const SummaSpitballShape* const hull = shape->as.hull;
        if (hull == nullptr) {
            return false;
        }
        const SummaSpitballVec3 lp = summa_spitball_transform_inv_point(xf, point);
        if (hull->as.hull.face_count > 0u) {
            for (uint32_t f = 0u; f < hull->as.hull.face_count; f++) {
                const SummaSpitballHullFace hf = hull->as.hull.faces[f];
                const float                 d =
                    summa_spitball__v3_dot(summa_spitball__v3_sub(lp, hull->as.hull.vertices[hf.v0]), hf.normal);
                if (d > 1e-5f) {
                    return false;
                }
            }
            return true;
        }
        const SummaSpitballShapeView pt    = {.type = SUMMA_SPITBALL_SHAPE_SPHERE, .as.sphere.radius = 1e-5f};
        const SummaSpitballMat3      rot_a = summa_spitball__quat_to_mat3(xf.rotation);
        const SummaSpitballMat3      rot_b = summa_spitball_mat3_identity();
        SummaSpitballSimplex         s     = {};
        return summa_spitball__gjk_intersect(
            shape,
            xf,
            rot_a,
            &pt,
            (SummaSpitballTransform){.position = point, .rotation = summa_spitball_quat_identity()},
            rot_b,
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
        const uint32_t                    idx = world->plane_body_indices[pi];
        const SummaSpitballSimBody* const b   = &world->sim_bodies[idx];
        if (!summa_spitball__filter_allows(b, idx, filter)) {
            continue;
        }
        const SummaSpitballShapeView view = summa_spitball__body_shape_view(world, &b->shape);
        if (summa_spitball__point_in_shape(&view, b->transform, point)) {
            out_bodies[count++] = (SummaSpitballBodyId){.index = idx, .generation = b->generation};
        }
    }

    summa_spitball__ensure_bvh_synced(world);
    if (world->bvh.root != SUMMA_SPITBALL_BVH_NULL_NODE) {
        const SummaSpitballAabb pt_aabb = {.min = point, .max = point};
        int32_t                 local_stack[256];
        size_t                  sp = 0u;
        local_stack[sp++]          = world->bvh.root;
        while (sp > 0u && count < max_bodies) {
            const int32_t                     nid = local_stack[--sp];
            const SummaSpitballBvhNode* const n   = &world->bvh.nodes[nid];
            if (!summa_spitball__aabb_overlap(n->aabb, pt_aabb)) {
                continue;
            }
            if (summa_spitball__bvh_is_leaf(n)) {
                const SummaSpitballSimBody* const b = &world->sim_bodies[n->body_index];
                if (summa_spitball__filter_allows(b, n->body_index, filter) &&
                    summa_spitball_aabb_contains_point(b->world_aabb, point)) {
                    const SummaSpitballShapeView view = summa_spitball__body_shape_view(world, &b->shape);
                    if (summa_spitball__point_in_shape(&view, b->transform, point)) {
                        out_bodies[count++] =
                            (SummaSpitballBodyId){.index = n->body_index, .generation = b->generation};
                    }
                }
            } else if (sp + 2u <= 256u) {
                local_stack[sp++] = n->left;
                local_stack[sp++] = n->right;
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
    if (world->events_dirty) {
        summa_spitball__sync_events((SummaSpitballWorld*)(uintptr_t)world);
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
    if (world->public_manifolds_dirty) {
        summa_spitball__sync_public_manifolds((SummaSpitballWorld*)(uintptr_t)world);
    }
    if (out_count != nullptr) {
        *out_count = world->public_manifold_count;
    }
    return world->public_manifolds;
}

#endif /* SUMMA_SPITBALL_IMPLEMENTATION_ONCE */
#endif /* SUMMA_SPITBALL_IMPLEMENTATION */
