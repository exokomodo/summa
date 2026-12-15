#ifndef SUMMA_SPITFLAT_H
#define SUMMA_SPITFLAT_H

/*
 * summa/spitflat/spitflat.h — Zero-dependency C23 2D Box2D-inspired rigid-body physics engine.
 * Single-file STB-style header. Define SUMMA_SPITFLAT_IMPLEMENTATION in exactly
 * one translation unit before including this header. No external dependencies. C23.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Constants ───────────────────────────────────────────────────────────── */

#define SUMMA_SPITFLAT_PI 3.14159265358979323846
#define SUMMA_SPITFLAT_TWO_PI 6.28318530717958647692

#define SUMMA_SPITFLAT_MAX_POLYGON_VERTICES 16u
#define SUMMA_SPITFLAT_MAX_MANIFOLD_POINTS 2u

#define SUMMA_SPITFLAT_DEFAULT_CATEGORY 0x00000001u
#define SUMMA_SPITFLAT_DEFAULT_MASK 0xFFFFFFFFu

/* ── Generational Handles ────────────────────────────────────────────────── */

typedef struct {
    uint32_t index;
    uint32_t generation;
} SummaSpitflatBodyId;

typedef struct {
    uint32_t index;
    uint32_t generation;
} SummaSpitflatJointId;

/* ── 2D Math Types ───────────────────────────────────────────────────────── */

typedef struct {
    double x;
    double y;
} SummaSpitflatVec2;

typedef struct {
    double c;
    double s;
} SummaSpitflatRot;

typedef struct {
    SummaSpitflatVec2 p;
    SummaSpitflatRot  q;
} SummaSpitflatTransform;

typedef struct {
    SummaSpitflatVec2 min;
    SummaSpitflatVec2 max;
} SummaSpitflatAabb;

/* ── Shapes & Mass Data ──────────────────────────────────────────────────── */

typedef enum {
    SUMMA_SPITFLAT_SHAPE_CIRCLE = 0,
    SUMMA_SPITFLAT_SHAPE_BOX,
    SUMMA_SPITFLAT_SHAPE_CAPSULE,
    SUMMA_SPITFLAT_SHAPE_SEGMENT,
    SUMMA_SPITFLAT_SHAPE_POLYGON,
} SummaSpitflatShapeType;

typedef struct {
    SummaSpitflatVec2 center;
    double            radius;
} SummaSpitflatCircle;

typedef struct {
    SummaSpitflatVec2 p1;
    SummaSpitflatVec2 p2;
    double            radius;
} SummaSpitflatCapsule;

typedef struct {
    SummaSpitflatVec2 p1;
    SummaSpitflatVec2 p2;
} SummaSpitflatSegment;

typedef struct {
    SummaSpitflatVec2 vertices[SUMMA_SPITFLAT_MAX_POLYGON_VERTICES];
    SummaSpitflatVec2 normals[SUMMA_SPITFLAT_MAX_POLYGON_VERTICES];
    SummaSpitflatVec2 centroid;
    double            area;
    uint32_t          count;
    double            hx;
    double            hy;
} SummaSpitflatPolygon;

typedef struct {
    SummaSpitflatShapeType type;
    union {
        SummaSpitflatCircle  circle;
        SummaSpitflatCapsule capsule;
        SummaSpitflatSegment segment;
        SummaSpitflatPolygon polygon;
    } data;
} SummaSpitflatShape;

typedef struct {
    double            mass;
    double            inertia;
    SummaSpitflatVec2 centroid;
    double            area;
} SummaSpitflatMassData;

/* ── Rigid Body Types & Definitions ──────────────────────────────────────── */

typedef enum {
    SUMMA_SPITFLAT_BODY_STATIC = 0,
    SUMMA_SPITFLAT_BODY_KINEMATIC,
    SUMMA_SPITFLAT_BODY_DYNAMIC,
} SummaSpitflatBodyType;

typedef struct {
    SummaSpitflatBodyType type;
    SummaSpitflatShape    shape;
    SummaSpitflatVec2     position;
    double                angle;
    SummaSpitflatVec2     linear_velocity;
    double                angular_velocity;
    double                density;
    double                mass;
    double                inertia;
    double                linear_damping;
    double                angular_damping;
    double                friction;
    double                restitution;
    double                gravity_scale;
    uint32_t              category_bits;
    uint32_t              mask_bits;
    bool                  fixed_rotation;
    bool                  is_sensor;
    bool                  can_sleep;
    bool                  start_sleeping;
    void*                 user_data;
} SummaSpitflatBodyDef;

/* ── Joints ──────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_SPITFLAT_JOINT_REVOLUTE = 0,
    SUMMA_SPITFLAT_JOINT_DISTANCE,
    SUMMA_SPITFLAT_JOINT_SPRING,
    SUMMA_SPITFLAT_JOINT_WELD,
    SUMMA_SPITFLAT_JOINT_MOUSE,
} SummaSpitflatJointType;

typedef struct {
    SummaSpitflatVec2 local_anchor_a;
    SummaSpitflatVec2 local_anchor_b;
    double            reference_angle;
    bool              enable_limit;
    double            lower_angle;
    double            upper_angle;
    bool              enable_motor;
    double            motor_speed;
    double            max_motor_torque;
} SummaSpitflatRevoluteJointDef;

typedef struct {
    SummaSpitflatVec2 local_anchor_a;
    SummaSpitflatVec2 local_anchor_b;
    double            length;
} SummaSpitflatDistanceJointDef;

typedef struct {
    SummaSpitflatVec2 local_anchor_a;
    SummaSpitflatVec2 local_anchor_b;
    double            rest_length;
    double            frequency_hz;
    double            damping_ratio;
    double            stiffness;
    double            damping;
} SummaSpitflatSpringJointDef;

typedef struct {
    SummaSpitflatVec2 local_anchor_a;
    SummaSpitflatVec2 local_anchor_b;
    double            reference_angle;
    double            frequency_hz;
    double            damping_ratio;
} SummaSpitflatWeldJointDef;

typedef struct {
    SummaSpitflatVec2 target;
    SummaSpitflatVec2 local_anchor;
    double            max_force;
    double            frequency_hz;
    double            damping_ratio;
} SummaSpitflatMouseJointDef;

typedef struct {
    SummaSpitflatJointType type;
    SummaSpitflatBodyId    body_a;
    SummaSpitflatBodyId    body_b;
    bool                   collide_connected;
    union {
        SummaSpitflatRevoluteJointDef revolute;
        SummaSpitflatDistanceJointDef distance;
        SummaSpitflatSpringJointDef   spring;
        SummaSpitflatWeldJointDef     weld;
        SummaSpitflatMouseJointDef    mouse;
    } as;
} SummaSpitflatJointDef;

/* ── Contacts, Queries & Events ──────────────────────────────────────────── */

typedef struct {
    SummaSpitflatVec2 point;
    double            depth;
    double            normal_impulse;
    double            tangent_impulse;
    uint32_t          feature_id;
} SummaSpitflatContactPoint;

typedef struct {
    SummaSpitflatBodyId       body_a;
    SummaSpitflatBodyId       body_b;
    SummaSpitflatVec2         normal;
    SummaSpitflatContactPoint points[SUMMA_SPITFLAT_MAX_MANIFOLD_POINTS];
    uint32_t                  point_count;
    bool                      is_sensor;
} SummaSpitflatManifold;

typedef enum {
    SUMMA_SPITFLAT_EVENT_BEGIN = 0,
    SUMMA_SPITFLAT_EVENT_STAY,
    SUMMA_SPITFLAT_EVENT_END,
} SummaSpitflatContactEventType;

typedef struct {
    SummaSpitflatContactEventType type;
    SummaSpitflatBodyId           body_a;
    SummaSpitflatBodyId           body_b;
    SummaSpitflatVec2             normal;
    SummaSpitflatVec2             point;
    double                        depth;
    bool                          is_sensor;
} SummaSpitflatContactEvent;

typedef struct {
    bool                hit;
    SummaSpitflatBodyId body;
    SummaSpitflatVec2   point;
    SummaSpitflatVec2   normal;
    double              distance;
    double              fraction;
} SummaSpitflatRaycastHit;

/* ── World Configuration & Opaque World ────────────────────────────────── */

typedef struct {
    SummaSpitflatVec2 gravity;
    uint32_t          solver_iterations;
    uint32_t          substeps;
    bool              allow_sleeping;
    double            sleep_linear_tol;
    double            sleep_angular_tol;
    double            sleep_time;
    double            baumgarte_beta;
    double            penetration_slop;
    double            restitution_thresh;
    double            bvh_fat_margin;
} SummaSpitflatWorldConfig;

typedef struct SummaSpitflatWorld_t SummaSpitflatWorld;

/* ── ID Helpers ──────────────────────────────────────────────────────────── */

SummaSpitflatBodyId  summa_spitflat_body_id_null(void);
bool                 summa_spitflat_body_id_is_null(SummaSpitflatBodyId id);
bool                 summa_spitflat_body_id_eq(SummaSpitflatBodyId a, SummaSpitflatBodyId b);
SummaSpitflatJointId summa_spitflat_joint_id_null(void);
bool                 summa_spitflat_joint_id_is_null(SummaSpitflatJointId id);
bool                 summa_spitflat_joint_id_eq(SummaSpitflatJointId a, SummaSpitflatJointId b);

/* ── 2D Math API ─────────────────────────────────────────────────────────── */

SummaSpitflatVec2 summa_spitflat_vec2(double x, double y);
SummaSpitflatVec2 summa_spitflat_vec2_zero(void);
SummaSpitflatVec2 summa_spitflat_vec2_add(SummaSpitflatVec2 a, SummaSpitflatVec2 b);
SummaSpitflatVec2 summa_spitflat_vec2_sub(SummaSpitflatVec2 a, SummaSpitflatVec2 b);
SummaSpitflatVec2 summa_spitflat_vec2_neg(SummaSpitflatVec2 v);
SummaSpitflatVec2 summa_spitflat_vec2_scale(SummaSpitflatVec2 v, double s);
SummaSpitflatVec2 summa_spitflat_vec2_mul_add(SummaSpitflatVec2 a, double s, SummaSpitflatVec2 b);
double            summa_spitflat_vec2_dot(SummaSpitflatVec2 a, SummaSpitflatVec2 b);
double            summa_spitflat_vec2_cross(SummaSpitflatVec2 a, SummaSpitflatVec2 b);
SummaSpitflatVec2 summa_spitflat_vec2_cross_sv(double s, SummaSpitflatVec2 v);
SummaSpitflatVec2 summa_spitflat_vec2_cross_vs(SummaSpitflatVec2 v, double s);
SummaSpitflatVec2 summa_spitflat_vec2_perp_left(SummaSpitflatVec2 v);
SummaSpitflatVec2 summa_spitflat_vec2_perp_right(SummaSpitflatVec2 v);
double            summa_spitflat_vec2_len_sq(SummaSpitflatVec2 v);
double            summa_spitflat_vec2_len(SummaSpitflatVec2 v);
double            summa_spitflat_vec2_dist_sq(SummaSpitflatVec2 a, SummaSpitflatVec2 b);
double            summa_spitflat_vec2_dist(SummaSpitflatVec2 a, SummaSpitflatVec2 b);
SummaSpitflatVec2 summa_spitflat_vec2_normalize(SummaSpitflatVec2 v);
SummaSpitflatVec2 summa_spitflat_vec2_lerp(SummaSpitflatVec2 a, SummaSpitflatVec2 b, double t);
SummaSpitflatVec2 summa_spitflat_vec2_min(SummaSpitflatVec2 a, SummaSpitflatVec2 b);
SummaSpitflatVec2 summa_spitflat_vec2_max(SummaSpitflatVec2 a, SummaSpitflatVec2 b);

SummaSpitflatRot  summa_spitflat_rot_identity(void);
SummaSpitflatRot  summa_spitflat_rot_from_angle(double angle);
double            summa_spitflat_rot_angle(SummaSpitflatRot q);
SummaSpitflatRot  summa_spitflat_rot_normalize(SummaSpitflatRot q);
SummaSpitflatRot  summa_spitflat_rot_mul(SummaSpitflatRot a, SummaSpitflatRot b);
SummaSpitflatRot  summa_spitflat_rot_inv_mul(SummaSpitflatRot a, SummaSpitflatRot b);
SummaSpitflatVec2 summa_spitflat_rot_vec(SummaSpitflatRot q, SummaSpitflatVec2 v);
SummaSpitflatVec2 summa_spitflat_rot_inv_vec(SummaSpitflatRot q, SummaSpitflatVec2 v);

SummaSpitflatTransform summa_spitflat_transform_identity(void);
SummaSpitflatTransform summa_spitflat_transform_make(SummaSpitflatVec2 p, double angle);
SummaSpitflatVec2      summa_spitflat_transform_point(SummaSpitflatTransform xf, SummaSpitflatVec2 v);
SummaSpitflatVec2      summa_spitflat_transform_inv_point(SummaSpitflatTransform xf, SummaSpitflatVec2 v);
SummaSpitflatTransform summa_spitflat_transform_mul(SummaSpitflatTransform a, SummaSpitflatTransform b);

SummaSpitflatAabb summa_spitflat_aabb_make(SummaSpitflatVec2 min, SummaSpitflatVec2 max);
bool              summa_spitflat_aabb_overlaps(SummaSpitflatAabb a, SummaSpitflatAabb b);
bool              summa_spitflat_aabb_contains(SummaSpitflatAabb outer, SummaSpitflatAabb inner);
bool              summa_spitflat_aabb_contains_point(SummaSpitflatAabb aabb, SummaSpitflatVec2 p);
SummaSpitflatAabb summa_spitflat_aabb_union(SummaSpitflatAabb a, SummaSpitflatAabb b);
SummaSpitflatAabb summa_spitflat_aabb_expand(SummaSpitflatAabb aabb, double margin);
double            summa_spitflat_aabb_perimeter(SummaSpitflatAabb aabb);
SummaSpitflatVec2 summa_spitflat_aabb_center(SummaSpitflatAabb aabb);
SummaSpitflatVec2 summa_spitflat_aabb_extents(SummaSpitflatAabb aabb);

/* ── Shapes & Mass Properties API ────────────────────────────────────────── */

SummaSpitflatShape    summa_spitflat_shape_circle(double radius, SummaSpitflatVec2 center);
SummaSpitflatShape    summa_spitflat_shape_box(double hx, double hy);
SummaSpitflatShape    summa_spitflat_shape_box_oriented(double hx, double hy, SummaSpitflatVec2 center, double angle);
SummaSpitflatShape    summa_spitflat_shape_capsule(SummaSpitflatVec2 p1, SummaSpitflatVec2 p2, double radius);
SummaSpitflatShape    summa_spitflat_shape_segment(SummaSpitflatVec2 p1, SummaSpitflatVec2 p2);
SummaSpitflatShape    summa_spitflat_shape_polygon(const SummaSpitflatVec2* vertices, uint32_t count);
SummaSpitflatMassData summa_spitflat_shape_compute_mass(const SummaSpitflatShape* shape, double density);
SummaSpitflatAabb     summa_spitflat_shape_compute_aabb(const SummaSpitflatShape* shape, SummaSpitflatTransform xf);

/* ── World API ───────────────────────────────────────────────────────────── */

SummaSpitflatWorldConfig summa_spitflat_world_config_default(void);
SummaSpitflatWorld*      summa_spitflat_world_create(const SummaSpitflatWorldConfig* config);
void                     summa_spitflat_world_destroy(SummaSpitflatWorld* world);
void                     summa_spitflat_world_step(SummaSpitflatWorld* world, double dt);
void                     summa_spitflat_world_set_gravity(SummaSpitflatWorld* world, SummaSpitflatVec2 gravity);
SummaSpitflatVec2        summa_spitflat_world_get_gravity(const SummaSpitflatWorld* world);
uint32_t                 summa_spitflat_world_get_body_count(const SummaSpitflatWorld* world);
uint32_t                 summa_spitflat_world_get_joint_count(const SummaSpitflatWorld* world);

/* ── Rigid Body API ──────────────────────────────────────────────────────── */

SummaSpitflatBodyDef summa_spitflat_body_def_default(void);
SummaSpitflatBodyId  summa_spitflat_body_create(SummaSpitflatWorld* world, const SummaSpitflatBodyDef* def);
void                 summa_spitflat_body_destroy(SummaSpitflatWorld* world, SummaSpitflatBodyId id);
bool                 summa_spitflat_body_is_valid(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);

SummaSpitflatBodyType summa_spitflat_body_get_type(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);
void summa_spitflat_body_set_type(SummaSpitflatWorld* world, SummaSpitflatBodyId id, SummaSpitflatBodyType type);
SummaSpitflatTransform summa_spitflat_body_get_transform(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);
void                   summa_spitflat_body_set_transform(SummaSpitflatWorld* world,
                                                         SummaSpitflatBodyId id,
                                                         SummaSpitflatVec2   position,
                                                         double              angle);
SummaSpitflatVec2      summa_spitflat_body_get_position(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);
SummaSpitflatVec2      summa_spitflat_body_get_world_center(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);
double                 summa_spitflat_body_get_angle(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);

SummaSpitflatVec2 summa_spitflat_body_get_linear_velocity(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);
void summa_spitflat_body_set_linear_velocity(SummaSpitflatWorld* world, SummaSpitflatBodyId id, SummaSpitflatVec2 vel);
double summa_spitflat_body_get_angular_velocity(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);
void   summa_spitflat_body_set_angular_velocity(SummaSpitflatWorld* world, SummaSpitflatBodyId id, double omega);

double summa_spitflat_body_get_mass(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);
double summa_spitflat_body_get_inv_mass(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);
double summa_spitflat_body_get_inertia(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);
double summa_spitflat_body_get_inv_inertia(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);

double summa_spitflat_body_get_friction(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);
void   summa_spitflat_body_set_friction(SummaSpitflatWorld* world, SummaSpitflatBodyId id, double friction);
double summa_spitflat_body_get_restitution(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);
void   summa_spitflat_body_set_restitution(SummaSpitflatWorld* world, SummaSpitflatBodyId id, double restitution);
double summa_spitflat_body_get_gravity_scale(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);
void   summa_spitflat_body_set_gravity_scale(SummaSpitflatWorld* world, SummaSpitflatBodyId id, double scale);

bool summa_spitflat_body_is_fixed_rotation(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);
void summa_spitflat_body_set_fixed_rotation(SummaSpitflatWorld* world, SummaSpitflatBodyId id, bool fixed);
bool summa_spitflat_body_is_sensor(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);
void summa_spitflat_body_set_sensor(SummaSpitflatWorld* world, SummaSpitflatBodyId id, bool is_sensor);
bool summa_spitflat_body_is_sleeping(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);
void summa_spitflat_body_set_awake(SummaSpitflatWorld* world, SummaSpitflatBodyId id, bool awake);
void summa_spitflat_body_set_filter(SummaSpitflatWorld* world,
                                    SummaSpitflatBodyId id,
                                    uint32_t            category_bits,
                                    uint32_t            mask_bits);

void* summa_spitflat_body_get_user_data(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);
void  summa_spitflat_body_set_user_data(SummaSpitflatWorld* world, SummaSpitflatBodyId id, void* user_data);
const SummaSpitflatShape* summa_spitflat_body_get_shape(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);

void summa_spitflat_body_apply_force(SummaSpitflatWorld* world, SummaSpitflatBodyId id, SummaSpitflatVec2 force);
void summa_spitflat_body_apply_force_at_point(SummaSpitflatWorld* world,
                                              SummaSpitflatBodyId id,
                                              SummaSpitflatVec2   force,
                                              SummaSpitflatVec2   world_point);
void summa_spitflat_body_apply_torque(SummaSpitflatWorld* world, SummaSpitflatBodyId id, double torque);
void summa_spitflat_body_apply_linear_impulse(SummaSpitflatWorld* world,
                                              SummaSpitflatBodyId id,
                                              SummaSpitflatVec2   impulse);
void summa_spitflat_body_apply_angular_impulse(SummaSpitflatWorld* world, SummaSpitflatBodyId id, double impulse);
void summa_spitflat_body_apply_impulse_at_point(SummaSpitflatWorld* world,
                                                SummaSpitflatBodyId id,
                                                SummaSpitflatVec2   impulse,
                                                SummaSpitflatVec2   world_point);

uint32_t          summa_spitflat_body_get_world_vertices(const SummaSpitflatWorld* world,
                                                         SummaSpitflatBodyId       id,
                                                         SummaSpitflatVec2*        out_verts,
                                                         uint32_t                  max_verts);
SummaSpitflatAabb summa_spitflat_body_get_aabb(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);

/* ── Joints API ──────────────────────────────────────────────────────────── */

SummaSpitflatJointDef summa_spitflat_joint_def_revolute(SummaSpitflatBodyId body_a,
                                                        SummaSpitflatBodyId body_b,
                                                        SummaSpitflatVec2   world_anchor);
SummaSpitflatJointDef summa_spitflat_joint_def_distance(SummaSpitflatBodyId body_a,
                                                        SummaSpitflatBodyId body_b,
                                                        SummaSpitflatVec2   world_anchor_a,
                                                        SummaSpitflatVec2   world_anchor_b);
SummaSpitflatJointDef summa_spitflat_joint_def_spring(SummaSpitflatBodyId body_a,
                                                      SummaSpitflatBodyId body_b,
                                                      SummaSpitflatVec2   world_anchor_a,
                                                      SummaSpitflatVec2   world_anchor_b,
                                                      double              frequency_hz,
                                                      double              damping_ratio);
SummaSpitflatJointDef
summa_spitflat_joint_def_weld(SummaSpitflatBodyId body_a, SummaSpitflatBodyId body_b, SummaSpitflatVec2 world_anchor);
SummaSpitflatJointDef summa_spitflat_joint_def_mouse(SummaSpitflatBodyId body,
                                                     SummaSpitflatVec2   world_target,
                                                     double              max_force,
                                                     double              frequency_hz,
                                                     double              damping_ratio);

SummaSpitflatJointId summa_spitflat_joint_create(SummaSpitflatWorld* world, const SummaSpitflatJointDef* def);
void                 summa_spitflat_joint_destroy(SummaSpitflatWorld* world, SummaSpitflatJointId id);
bool                 summa_spitflat_joint_is_valid(const SummaSpitflatWorld* world, SummaSpitflatJointId id);

void summa_spitflat_joint_set_target(SummaSpitflatWorld* world, SummaSpitflatJointId id, SummaSpitflatVec2 target);
SummaSpitflatVec2 summa_spitflat_joint_get_target(const SummaSpitflatWorld* world, SummaSpitflatJointId id);
void              summa_spitflat_joint_set_motor(SummaSpitflatWorld*  world,
                                                 SummaSpitflatJointId id,
                                                 bool                 enable_motor,
                                                 double               motor_speed,
                                                 double               max_motor_torque);
void              summa_spitflat_joint_set_limits(
    SummaSpitflatWorld* world, SummaSpitflatJointId id, bool enable_limit, double lower_angle, double upper_angle);
double summa_spitflat_joint_get_revolute_angle(const SummaSpitflatWorld* world, SummaSpitflatJointId id);

/* ── Spatial Queries & Contact Events API ────────────────────────────────── */

bool     summa_spitflat_raycast_closest(const SummaSpitflatWorld* world,
                                        SummaSpitflatVec2         origin,
                                        SummaSpitflatVec2         direction,
                                        double                    max_distance,
                                        uint32_t                  filter_mask,
                                        SummaSpitflatRaycastHit*  out_hit);
uint32_t summa_spitflat_raycast_all(const SummaSpitflatWorld* world,
                                    SummaSpitflatVec2         origin,
                                    SummaSpitflatVec2         direction,
                                    double                    max_distance,
                                    uint32_t                  filter_mask,
                                    SummaSpitflatRaycastHit*  out_hits,
                                    uint32_t                  max_hits);
uint32_t summa_spitflat_query_aabb(const SummaSpitflatWorld* world,
                                   SummaSpitflatAabb         aabb,
                                   uint32_t                  filter_mask,
                                   SummaSpitflatBodyId*      out_bodies,
                                   uint32_t                  max_bodies);
uint32_t summa_spitflat_query_point(const SummaSpitflatWorld* world,
                                    SummaSpitflatVec2         point,
                                    uint32_t                  filter_mask,
                                    SummaSpitflatBodyId*      out_bodies,
                                    uint32_t                  max_bodies);

uint32_t                         summa_spitflat_world_get_contact_count(const SummaSpitflatWorld* world);
const SummaSpitflatManifold*     summa_spitflat_world_get_contact(const SummaSpitflatWorld* world, uint32_t index);
uint32_t                         summa_spitflat_world_get_event_count(const SummaSpitflatWorld* world);
const SummaSpitflatContactEvent* summa_spitflat_world_get_events(const SummaSpitflatWorld* world, uint32_t* out_count);

#endif /* SUMMA_SPITFLAT_H */

/* ── Implementation ──────────────────────────────────────────────────────── */

#ifdef SUMMA_SPITFLAT_IMPLEMENTATION
#ifndef SUMMA_SPITFLAT_IMPLEMENTATION_ONCE
#define SUMMA_SPITFLAT_IMPLEMENTATION_ONCE

#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SUMMA_SPITFLAT__NULL_IDX UINT32_MAX
#define SUMMA_SPITFLAT__EPS 1e-12
#define SUMMA_SPITFLAT__STACK_CAP 256u

/* ── Internal Allocation & Memory Helpers ────────────────────────────────── */

static void* summa_spitflat__realloc_array(void* ptr, size_t count, size_t elem_size) {
    if (elem_size == 0u || count > ((size_t)PTRDIFF_MAX / elem_size)) {
        return nullptr;
    }
    if (count == 0u) {
        free(ptr);
        return nullptr;
    }
    return realloc(ptr, count * elem_size);
}

static bool summa_spitflat__copy_bytes(void* dst, const void* src, size_t count, size_t elem_size) {
    if (count == 0u) {
        return true;
    }
    if (!dst || !src || elem_size == 0u || count > ((size_t)PTRDIFF_MAX / elem_size)) {
        return false;
    }
    memcpy(dst, src, count * elem_size);
    return true;
}

static double summa_spitflat__clamp(double v, double lo, double hi) {
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

static double summa_spitflat__max(double a, double b) {
    return a > b ? a : b;
}

static uint64_t summa_spitflat__pair_key(uint32_t idx_a, uint32_t idx_b) {
    return ((uint64_t)idx_a << 32u) | (uint64_t)idx_b;
}

/* ── Internal World Structures ───────────────────────────────────────────── */

typedef struct {
    bool                   alive;
    uint32_t               generation;
    SummaSpitflatBodyType  type;
    SummaSpitflatShape     shape;
    SummaSpitflatTransform xf;
    double                 angle;
    SummaSpitflatVec2      local_center;
    SummaSpitflatVec2      world_center;
    SummaSpitflatVec2      linear_velocity;
    double                 angular_velocity;
    SummaSpitflatVec2      force;
    double                 torque;
    double                 density;
    double                 custom_mass;
    double                 custom_inertia;
    double                 mass;
    double                 inv_mass;
    double                 inertia;
    double                 inv_inertia;
    double                 linear_damping;
    double                 angular_damping;
    double                 friction;
    double                 restitution;
    double                 gravity_scale;
    uint32_t               category_bits;
    uint32_t               mask_bits;
    bool                   fixed_rotation;
    bool                   is_sensor;
    bool                   can_sleep;
    bool                   is_sleeping;
    double                 sleep_timer;
    uint32_t               proxy_id;
    void*                  user_data;
} SummaSpitflat__Body;

typedef struct {
    SummaSpitflatVec2 local_anchor_a;
    SummaSpitflatVec2 local_anchor_b;
    double            reference_angle;
    SummaSpitflatVec2 r_a;
    SummaSpitflatVec2 r_b;
    double            k[2][2];
    double            motor_mass;
    double            impulse_x;
    double            impulse_y;
    double            motor_impulse;
    double            lower_impulse;
    double            upper_impulse;
    double            angle;
    int               limit_state;
} SummaSpitflat__RevoluteSolver;

typedef struct {
    SummaSpitflatVec2 local_anchor_a;
    SummaSpitflatVec2 local_anchor_b;
    double            length;
    SummaSpitflatVec2 r_a;
    SummaSpitflatVec2 r_b;
    SummaSpitflatVec2 u;
    double            mass;
    double            bias;
    double            impulse;
} SummaSpitflat__DistanceSolver;

typedef struct {
    SummaSpitflatVec2 local_anchor_a;
    SummaSpitflatVec2 local_anchor_b;
    double            rest_length;
    SummaSpitflatVec2 r_a;
    SummaSpitflatVec2 r_b;
    SummaSpitflatVec2 u;
    double            mass;
    double            gamma;
    double            bias;
    double            impulse;
} SummaSpitflat__SpringSolver;

typedef struct {
    SummaSpitflatVec2 local_anchor_a;
    SummaSpitflatVec2 local_anchor_b;
    double            reference_angle;
    SummaSpitflatVec2 r_a;
    SummaSpitflatVec2 r_b;
    double            k[3][3];
    double            gamma;
    double            bias_x;
    double            bias_y;
    double            bias_w;
    double            impulse_x;
    double            impulse_y;
    double            impulse_w;
} SummaSpitflat__WeldSolver;

typedef struct {
    SummaSpitflatVec2 r_b;
    double            k[2][2];
    double            gamma;
    SummaSpitflatVec2 bias;
    SummaSpitflatVec2 impulse;
    double            max_impulse;
} SummaSpitflat__MouseSolver;

typedef struct {
    bool                  alive;
    uint32_t              generation;
    SummaSpitflatJointDef def;
    uint32_t              idx_a;
    uint32_t              idx_b;
    bool                  active_solver;
    union {
        SummaSpitflat__RevoluteSolver revolute;
        SummaSpitflat__DistanceSolver distance;
        SummaSpitflat__SpringSolver   spring;
        SummaSpitflat__WeldSolver     weld;
        SummaSpitflat__MouseSolver    mouse;
    } solver;
} SummaSpitflat__Joint;

typedef struct {
    SummaSpitflatAabb aabb;
    uint32_t          parent_or_next;
    uint32_t          child1;
    uint32_t          child2;
    int32_t           height;
    uint32_t          body_index;
} SummaSpitflat__BvhNode;

typedef struct {
    SummaSpitflat__BvhNode* nodes;
    uint32_t                root;
    uint32_t                node_count;
    uint32_t                node_cap;
    uint32_t                free_list;
} SummaSpitflat__Bvh;

typedef struct {
    SummaSpitflatVec2 r_a;
    SummaSpitflatVec2 r_b;
    double            normal_mass;
    double            tangent_mass;
    double            velocity_bias;
    double            normal_impulse;
    double            tangent_impulse;
} SummaSpitflat__SolverPoint;

typedef struct {
    uint64_t                   pair_key;
    uint32_t                   idx_a;
    uint32_t                   idx_b;
    SummaSpitflatManifold      manifold;
    SummaSpitflat__SolverPoint sp[SUMMA_SPITFLAT_MAX_MANIFOLD_POINTS];
    SummaSpitflatVec2          tangent;
    double                     friction;
    double                     restitution;
    double                     k[2][2];
    double                     k_inv[2][2];
    bool                       use_block;
    bool                       active_solver;
    bool                       from_sleeping;
} SummaSpitflat__ManifoldEntry;

typedef struct {
    uint64_t            pair_key;
    SummaSpitflatBodyId body_a;
    SummaSpitflatBodyId body_b;
    SummaSpitflatVec2   normal;
    SummaSpitflatVec2   point;
    double              depth;
    bool                is_sensor;
} SummaSpitflat__StepPair;

typedef struct {
    uint32_t idx_a;
    uint32_t idx_b;
} SummaSpitflat__Pair;

struct SummaSpitflatWorld_t {
    SummaSpitflatWorldConfig config;

    SummaSpitflat__Body* bodies;
    uint32_t             body_cap;
    uint32_t             body_count;
    uint32_t*            free_bodies;
    uint32_t             free_body_count;
    uint32_t             free_body_cap;

    SummaSpitflat__Joint* joints;
    uint32_t              joint_cap;
    uint32_t              joint_count;
    uint32_t*             free_joints;
    uint32_t              free_joint_count;
    uint32_t              free_joint_cap;

    SummaSpitflat__Bvh bvh;

    SummaSpitflat__Pair* pairs;
    uint32_t             pair_count;
    uint32_t             pair_cap;

    SummaSpitflat__ManifoldEntry* prev_manifolds;
    uint32_t                      prev_manifold_count;
    uint32_t                      prev_manifold_cap;

    SummaSpitflat__ManifoldEntry* curr_manifolds;
    uint32_t                      curr_manifold_count;
    uint32_t                      curr_manifold_cap;

    SummaSpitflat__StepPair* step_prev_pairs;
    uint32_t                 step_prev_count;
    uint32_t                 step_prev_cap;

    SummaSpitflatContactEvent* events;
    uint32_t                   event_count;
    uint32_t                   event_cap;

    /* Scratch buffers for island BFS / wake BFS to avoid per-step mallocs */
    uint8_t*  visited;
    uint32_t* queue;
    uint32_t* island;
    uint32_t* body_adj_head;
    uint32_t* body_adj_next;
    uint32_t* body_adj_to;
    uint32_t  scratch_body_cap;
    uint32_t  scratch_edge_cap;
};

/* ── ID Helpers ──────────────────────────────────────────────────────────── */

SummaSpitflatBodyId summa_spitflat_body_id_null(void) {
    return (SummaSpitflatBodyId){.index = 0u, .generation = 0u};
}

bool summa_spitflat_body_id_is_null(SummaSpitflatBodyId id) {
    return id.generation == 0u;
}

bool summa_spitflat_body_id_eq(SummaSpitflatBodyId a, SummaSpitflatBodyId b) {
    return a.index == b.index && a.generation == b.generation;
}

SummaSpitflatJointId summa_spitflat_joint_id_null(void) {
    return (SummaSpitflatJointId){.index = 0u, .generation = 0u};
}

bool summa_spitflat_joint_id_is_null(SummaSpitflatJointId id) {
    return id.generation == 0u;
}

bool summa_spitflat_joint_id_eq(SummaSpitflatJointId a, SummaSpitflatJointId b) {
    return a.index == b.index && a.generation == b.generation;
}

/* ── 2D Math Implementation ──────────────────────────────────────────────── */

SummaSpitflatVec2 summa_spitflat_vec2(double x, double y) {
    return (SummaSpitflatVec2){.x = x, .y = y};
}

SummaSpitflatVec2 summa_spitflat_vec2_zero(void) {
    return (SummaSpitflatVec2){.x = 0.0, .y = 0.0};
}

SummaSpitflatVec2 summa_spitflat_vec2_add(SummaSpitflatVec2 a, SummaSpitflatVec2 b) {
    return (SummaSpitflatVec2){.x = a.x + b.x, .y = a.y + b.y};
}

SummaSpitflatVec2 summa_spitflat_vec2_sub(SummaSpitflatVec2 a, SummaSpitflatVec2 b) {
    return (SummaSpitflatVec2){.x = a.x - b.x, .y = a.y - b.y};
}

SummaSpitflatVec2 summa_spitflat_vec2_neg(SummaSpitflatVec2 v) {
    return (SummaSpitflatVec2){.x = -v.x, .y = -v.y};
}

SummaSpitflatVec2 summa_spitflat_vec2_scale(SummaSpitflatVec2 v, double s) {
    return (SummaSpitflatVec2){.x = v.x * s, .y = v.y * s};
}

SummaSpitflatVec2 summa_spitflat_vec2_mul_add(SummaSpitflatVec2 a, double s, SummaSpitflatVec2 b) {
    return (SummaSpitflatVec2){.x = a.x + s * b.x, .y = a.y + s * b.y};
}

double summa_spitflat_vec2_dot(SummaSpitflatVec2 a, SummaSpitflatVec2 b) {
    return a.x * b.x + a.y * b.y;
}

double summa_spitflat_vec2_cross(SummaSpitflatVec2 a, SummaSpitflatVec2 b) {
    return a.x * b.y - a.y * b.x;
}

SummaSpitflatVec2 summa_spitflat_vec2_cross_sv(double s, SummaSpitflatVec2 v) {
    return (SummaSpitflatVec2){.x = -s * v.y, .y = s * v.x};
}

SummaSpitflatVec2 summa_spitflat_vec2_cross_vs(SummaSpitflatVec2 v, double s) {
    return (SummaSpitflatVec2){.x = s * v.y, .y = -s * v.x};
}

SummaSpitflatVec2 summa_spitflat_vec2_perp_left(SummaSpitflatVec2 v) {
    return (SummaSpitflatVec2){.x = -v.y, .y = v.x};
}

SummaSpitflatVec2 summa_spitflat_vec2_perp_right(SummaSpitflatVec2 v) {
    return (SummaSpitflatVec2){.x = v.y, .y = -v.x};
}

double summa_spitflat_vec2_len_sq(SummaSpitflatVec2 v) {
    return v.x * v.x + v.y * v.y;
}

double summa_spitflat_vec2_len(SummaSpitflatVec2 v) {
    return sqrt(v.x * v.x + v.y * v.y);
}

double summa_spitflat_vec2_dist_sq(SummaSpitflatVec2 a, SummaSpitflatVec2 b) {
    double dx = a.x - b.x;
    double dy = a.y - b.y;
    return dx * dx + dy * dy;
}

double summa_spitflat_vec2_dist(SummaSpitflatVec2 a, SummaSpitflatVec2 b) {
    return sqrt(summa_spitflat_vec2_dist_sq(a, b));
}

SummaSpitflatVec2 summa_spitflat_vec2_normalize(SummaSpitflatVec2 v) {
    double len = sqrt(v.x * v.x + v.y * v.y);
    if (len <= SUMMA_SPITFLAT__EPS) {
        return (SummaSpitflatVec2){.x = 0.0, .y = 0.0};
    }
    double inv = 1.0 / len;
    return (SummaSpitflatVec2){.x = v.x * inv, .y = v.y * inv};
}

SummaSpitflatVec2 summa_spitflat_vec2_lerp(SummaSpitflatVec2 a, SummaSpitflatVec2 b, double t) {
    return (SummaSpitflatVec2){
        .x = a.x + t * (b.x - a.x),
        .y = a.y + t * (b.y - a.y),
    };
}

SummaSpitflatVec2 summa_spitflat_vec2_min(SummaSpitflatVec2 a, SummaSpitflatVec2 b) {
    return (SummaSpitflatVec2){
        .x = a.x < b.x ? a.x : b.x,
        .y = a.y < b.y ? a.y : b.y,
    };
}

SummaSpitflatVec2 summa_spitflat_vec2_max(SummaSpitflatVec2 a, SummaSpitflatVec2 b) {
    return (SummaSpitflatVec2){
        .x = a.x > b.x ? a.x : b.x,
        .y = a.y > b.y ? a.y : b.y,
    };
}

SummaSpitflatRot summa_spitflat_rot_identity(void) {
    return (SummaSpitflatRot){.c = 1.0, .s = 0.0};
}

SummaSpitflatRot summa_spitflat_rot_from_angle(double angle) {
    return (SummaSpitflatRot){.c = cos(angle), .s = sin(angle)};
}

double summa_spitflat_rot_angle(SummaSpitflatRot q) {
    return atan2(q.s, q.c);
}

SummaSpitflatRot summa_spitflat_rot_normalize(SummaSpitflatRot q) {
    double mag = sqrt(q.c * q.c + q.s * q.s);
    if (mag <= SUMMA_SPITFLAT__EPS) {
        return summa_spitflat_rot_identity();
    }
    double inv = 1.0 / mag;
    return (SummaSpitflatRot){.c = q.c * inv, .s = q.s * inv};
}

SummaSpitflatRot summa_spitflat_rot_mul(SummaSpitflatRot a, SummaSpitflatRot b) {
    return (SummaSpitflatRot){
        .c = a.c * b.c - a.s * b.s,
        .s = a.s * b.c + a.c * b.s,
    };
}

SummaSpitflatRot summa_spitflat_rot_inv_mul(SummaSpitflatRot a, SummaSpitflatRot b) {
    return (SummaSpitflatRot){
        .c = a.c * b.c + a.s * b.s,
        .s = a.c * b.s - a.s * b.c,
    };
}

SummaSpitflatVec2 summa_spitflat_rot_vec(SummaSpitflatRot q, SummaSpitflatVec2 v) {
    return (SummaSpitflatVec2){
        .x = q.c * v.x - q.s * v.y,
        .y = q.s * v.x + q.c * v.y,
    };
}

SummaSpitflatVec2 summa_spitflat_rot_inv_vec(SummaSpitflatRot q, SummaSpitflatVec2 v) {
    return (SummaSpitflatVec2){
        .x = q.c * v.x + q.s * v.y,
        .y = -q.s * v.x + q.c * v.y,
    };
}

SummaSpitflatTransform summa_spitflat_transform_identity(void) {
    return (SummaSpitflatTransform){
        .p = {.x = 0.0, .y = 0.0},
        .q = {.c = 1.0, .s = 0.0},
    };
}

SummaSpitflatTransform summa_spitflat_transform_make(SummaSpitflatVec2 p, double angle) {
    return (SummaSpitflatTransform){
        .p = p,
        .q = summa_spitflat_rot_from_angle(angle),
    };
}

SummaSpitflatVec2 summa_spitflat_transform_point(SummaSpitflatTransform xf, SummaSpitflatVec2 v) {
    return (SummaSpitflatVec2){
        .x = xf.p.x + (xf.q.c * v.x - xf.q.s * v.y),
        .y = xf.p.y + (xf.q.s * v.x + xf.q.c * v.y),
    };
}

SummaSpitflatVec2 summa_spitflat_transform_inv_point(SummaSpitflatTransform xf, SummaSpitflatVec2 v) {
    double dx = v.x - xf.p.x;
    double dy = v.y - xf.p.y;
    return (SummaSpitflatVec2){
        .x = xf.q.c * dx + xf.q.s * dy,
        .y = -xf.q.s * dx + xf.q.c * dy,
    };
}

SummaSpitflatTransform summa_spitflat_transform_mul(SummaSpitflatTransform a, SummaSpitflatTransform b) {
    return (SummaSpitflatTransform){
        .p = summa_spitflat_transform_point(a, b.p),
        .q = summa_spitflat_rot_mul(a.q, b.q),
    };
}

SummaSpitflatAabb summa_spitflat_aabb_make(SummaSpitflatVec2 min, SummaSpitflatVec2 max) {
    return (SummaSpitflatAabb){
        .min = summa_spitflat_vec2_min(min, max),
        .max = summa_spitflat_vec2_max(min, max),
    };
}

bool summa_spitflat_aabb_overlaps(SummaSpitflatAabb a, SummaSpitflatAabb b) {
    if (a.max.x < b.min.x || b.max.x < a.min.x) {
        return false;
    }
    if (a.max.y < b.min.y || b.max.y < a.min.y) {
        return false;
    }
    return true;
}

bool summa_spitflat_aabb_contains(SummaSpitflatAabb outer, SummaSpitflatAabb inner) {
    return outer.min.x <= inner.min.x && outer.min.y <= inner.min.y && inner.max.x <= outer.max.x &&
           inner.max.y <= outer.max.y;
}

bool summa_spitflat_aabb_contains_point(SummaSpitflatAabb aabb, SummaSpitflatVec2 p) {
    return p.x >= aabb.min.x && p.x <= aabb.max.x && p.y >= aabb.min.y && p.y <= aabb.max.y;
}

SummaSpitflatAabb summa_spitflat_aabb_union(SummaSpitflatAabb a, SummaSpitflatAabb b) {
    return (SummaSpitflatAabb){
        .min = summa_spitflat_vec2_min(a.min, b.min),
        .max = summa_spitflat_vec2_max(a.max, b.max),
    };
}

SummaSpitflatAabb summa_spitflat_aabb_expand(SummaSpitflatAabb aabb, double margin) {
    return (SummaSpitflatAabb){
        .min = {.x = aabb.min.x - margin, .y = aabb.min.y - margin},
        .max = {.x = aabb.max.x + margin, .y = aabb.max.y + margin},
    };
}

double summa_spitflat_aabb_perimeter(SummaSpitflatAabb aabb) {
    double wx = aabb.max.x - aabb.min.x;
    double wy = aabb.max.y - aabb.min.y;
    return 2.0 * (wx + wy);
}

SummaSpitflatVec2 summa_spitflat_aabb_center(SummaSpitflatAabb aabb) {
    return (SummaSpitflatVec2){
        .x = 0.5 * (aabb.min.x + aabb.max.x),
        .y = 0.5 * (aabb.min.y + aabb.max.y),
    };
}

SummaSpitflatVec2 summa_spitflat_aabb_extents(SummaSpitflatAabb aabb) {
    return (SummaSpitflatVec2){
        .x = 0.5 * (aabb.max.x - aabb.min.x),
        .y = 0.5 * (aabb.max.y - aabb.min.y),
    };
}

/* ── Shapes & Mass Properties Implementation ─────────────────────────────── */

static void summa_spitflat__polygon_finalize(SummaSpitflatPolygon* poly) {
    if (poly->count < 3u) {
        poly->area     = 0.0;
        poly->centroid = summa_spitflat_vec2_zero();
        return;
    }

    for (uint32_t i = 0u; i < poly->count; i++) {
        uint32_t          j    = (i + 1u) % poly->count;
        SummaSpitflatVec2 edge = summa_spitflat_vec2_sub(poly->vertices[j], poly->vertices[i]);
        poly->normals[i]       = summa_spitflat_vec2_normalize(summa_spitflat_vec2_perp_right(edge));
    }

    SummaSpitflatVec2 ref  = poly->vertices[0];
    SummaSpitflatVec2 cnum = summa_spitflat_vec2_zero();
    double            area = 0.0;

    for (uint32_t i = 0u; i < poly->count; i++) {
        uint32_t          j        = (i + 1u) % poly->count;
        SummaSpitflatVec2 e1       = summa_spitflat_vec2_sub(poly->vertices[i], ref);
        SummaSpitflatVec2 e2       = summa_spitflat_vec2_sub(poly->vertices[j], ref);
        double            tri_area = 0.5 * summa_spitflat_vec2_cross(e1, e2);
        area += tri_area;
        cnum = summa_spitflat_vec2_mul_add(cnum, tri_area / 3.0, summa_spitflat_vec2_add(e1, e2));
    }

    if (area <= SUMMA_SPITFLAT__EPS) {
        poly->area     = 0.0;
        poly->centroid = summa_spitflat_vec2_zero();
        poly->count    = 0u;
        return;
    }

    poly->area     = area;
    poly->centroid = summa_spitflat_vec2_mul_add(ref, 1.0 / area, cnum);
}

SummaSpitflatShape summa_spitflat_shape_circle(double radius, SummaSpitflatVec2 center) {
    SummaSpitflatShape s = {};
    s.type               = SUMMA_SPITFLAT_SHAPE_CIRCLE;
    s.data.circle.center = center;
    s.data.circle.radius = radius > 0.0 ? radius : 0.0;
    return s;
}

SummaSpitflatShape summa_spitflat_shape_box(double hx, double hy) {
    return summa_spitflat_shape_box_oriented(hx, hy, summa_spitflat_vec2_zero(), 0.0);
}

SummaSpitflatShape summa_spitflat_shape_box_oriented(double hx, double hy, SummaSpitflatVec2 center, double angle) {
    double               ax    = fabs(hx);
    double               ay    = fabs(hy);
    SummaSpitflatShape   s     = {};
    SummaSpitflatRot     rot   = summa_spitflat_rot_from_angle(angle);
    SummaSpitflatVec2    local = {};
    SummaSpitflatPolygon poly  = {};

    local.x          = -ax;
    local.y          = -ay;
    poly.vertices[0] = summa_spitflat_vec2_add(center, summa_spitflat_rot_vec(rot, local));
    local.x          = ax;
    local.y          = -ay;
    poly.vertices[1] = summa_spitflat_vec2_add(center, summa_spitflat_rot_vec(rot, local));
    local.x          = ax;
    local.y          = ay;
    poly.vertices[2] = summa_spitflat_vec2_add(center, summa_spitflat_rot_vec(rot, local));
    local.x          = -ax;
    local.y          = ay;
    poly.vertices[3] = summa_spitflat_vec2_add(center, summa_spitflat_rot_vec(rot, local));

    poly.count = 4u;
    poly.hx    = ax;
    poly.hy    = ay;
    summa_spitflat__polygon_finalize(&poly);

    s.type         = SUMMA_SPITFLAT_SHAPE_BOX;
    s.data.polygon = poly;
    return s;
}

SummaSpitflatShape summa_spitflat_shape_capsule(SummaSpitflatVec2 p1, SummaSpitflatVec2 p2, double radius) {
    SummaSpitflatShape s  = {};
    s.type                = SUMMA_SPITFLAT_SHAPE_CAPSULE;
    s.data.capsule.p1     = p1;
    s.data.capsule.p2     = p2;
    s.data.capsule.radius = radius > 0.0 ? radius : 0.0;
    return s;
}

SummaSpitflatShape summa_spitflat_shape_segment(SummaSpitflatVec2 p1, SummaSpitflatVec2 p2) {
    SummaSpitflatShape s = {};
    s.type               = SUMMA_SPITFLAT_SHAPE_SEGMENT;
    s.data.segment.p1    = p1;
    s.data.segment.p2    = p2;
    return s;
}

SummaSpitflatShape summa_spitflat_shape_polygon(const SummaSpitflatVec2* vertices, uint32_t count) {
    SummaSpitflatShape s = {};
    s.type               = SUMMA_SPITFLAT_SHAPE_POLYGON;
    if (!vertices || count < 3u) {
        return s;
    }

    /* Deduplicate input vertices in a bounded local buffer before Jarvis march. */
    enum {
        MAX_INPUT_VERTS = 128u
    };
    SummaSpitflatVec2 unique[MAX_INPUT_VERTS] = {};
    uint32_t          unique_count            = 0u;
    uint32_t          limit                   = count < MAX_INPUT_VERTS ? count : MAX_INPUT_VERTS;

    for (uint32_t i = 0u; i < limit; i++) {
        bool dup = false;
        for (uint32_t j = 0u; j < unique_count; j++) {
            if (summa_spitflat_vec2_dist_sq(vertices[i], unique[j]) <= 1e-12) {
                dup = true;
                break;
            }
        }
        if (!dup) {
            unique[unique_count++] = vertices[i];
        }
    }

    if (unique_count < 3u) {
        return s;
    }

    /* Find leftmost vertex (lowest x, tiebreak lowest y). */
    uint32_t p0 = 0u;
    for (uint32_t i = 1u; i < unique_count; i++) {
        if (unique[i].x < unique[p0].x || (fabs(unique[i].x - unique[p0].x) <= 1e-12 && unique[i].y < unique[p0].y)) {
            p0 = i;
        }
    }

    SummaSpitflatPolygon poly    = {};
    uint32_t             current = p0;
    for (uint32_t step = 0u; step < SUMMA_SPITFLAT_MAX_POLYGON_VERTICES; step++) {
        poly.vertices[poly.count++] = unique[current];
        uint32_t next               = (current == 0u) ? 1u : 0u;
        for (uint32_t k = 0u; k < unique_count; k++) {
            if (k == current || k == next) {
                continue;
            }
            SummaSpitflatVec2 a = summa_spitflat_vec2_sub(unique[next], unique[current]);
            SummaSpitflatVec2 b = summa_spitflat_vec2_sub(unique[k], unique[current]);
            double            c = summa_spitflat_vec2_cross(a, b);
            if (c < -1e-12) {
                next = k;
            } else if (fabs(c) <= 1e-12) {
                double d_next = summa_spitflat_vec2_len_sq(a);
                double d_k    = summa_spitflat_vec2_len_sq(b);
                if (d_k > d_next) {
                    next = k;
                }
            }
        }
        current = next;
        if (current == p0) {
            break;
        }
    }

    if (current != p0 || poly.count < 3u) {
        poly.count = 0u;
        return s;
    }

    summa_spitflat__polygon_finalize(&poly);
    if (poly.count >= 3u) {
        SummaSpitflatVec2 vmin = poly.vertices[0];
        SummaSpitflatVec2 vmax = poly.vertices[0];
        for (uint32_t i = 1u; i < poly.count; i++) {
            vmin = summa_spitflat_vec2_min(vmin, poly.vertices[i]);
            vmax = summa_spitflat_vec2_max(vmax, poly.vertices[i]);
        }
        poly.hx = 0.5 * (vmax.x - vmin.x);
        poly.hy = 0.5 * (vmax.y - vmin.y);
    }

    s.data.polygon = poly;
    return s;
}

static SummaSpitflatMassData summa_spitflat__polygon_compute_mass(const SummaSpitflatPolygon* poly, double density) {
    SummaSpitflatMassData md = {};
    if (poly->count < 3u || poly->area <= SUMMA_SPITFLAT__EPS) {
        return md;
    }
    SummaSpitflatVec2 ref   = poly->vertices[0];
    double            i_ref = 0.0;
    for (uint32_t i = 0u; i < poly->count; i++) {
        uint32_t          j  = (i + 1u) % poly->count;
        SummaSpitflatVec2 e1 = summa_spitflat_vec2_sub(poly->vertices[i], ref);
        SummaSpitflatVec2 e2 = summa_spitflat_vec2_sub(poly->vertices[j], ref);
        double            d  = summa_spitflat_vec2_cross(e1, e2);
        double            ix = e1.x * e1.x + e2.x * e1.x + e2.x * e2.x;
        double            iy = e1.y * e1.y + e2.y * e1.y + e2.y * e2.y;
        i_ref += (0.25 * (1.0 / 3.0) * d) * (ix + iy);
    }
    md.area     = poly->area;
    md.centroid = poly->centroid;
    md.mass     = density * poly->area;
    double i_cm = i_ref - poly->area * summa_spitflat_vec2_dist_sq(poly->centroid, ref);
    if (i_cm < 0.0) {
        i_cm = 0.0;
    }
    md.inertia = density * i_cm;
    return md;
}

static SummaSpitflatMassData summa_spitflat__capsule_compute_mass(const SummaSpitflatCapsule* cap, double density) {
    SummaSpitflatMassData md     = {};
    double                r      = cap->radius;
    double                len    = summa_spitflat_vec2_dist(cap->p1, cap->p2);
    double                a_rect = 2.0 * r * len;
    double                a_circ = SUMMA_SPITFLAT_PI * r * r;
    double                m_rect = density * a_rect;
    double                m_circ = density * a_circ;
    md.area                      = a_rect + a_circ;
    md.centroid                  = summa_spitflat_vec2_lerp(cap->p1, cap->p2, 0.5);
    md.mass                      = m_rect + m_circ;
    double i_rect                = m_rect * (len * len + 4.0 * r * r) / 12.0;
    double i_circ = m_circ * (0.5 * r * r + 0.25 * len * len + (4.0 / (3.0 * SUMMA_SPITFLAT_PI)) * len * r);
    md.inertia    = i_rect + i_circ;
    return md;
}

SummaSpitflatMassData summa_spitflat_shape_compute_mass(const SummaSpitflatShape* shape, double density) {
    SummaSpitflatMassData md = {};
    if (!shape || density <= 0.0) {
        return md;
    }
    switch (shape->type) {
    case SUMMA_SPITFLAT_SHAPE_CIRCLE:
        md.area     = SUMMA_SPITFLAT_PI * shape->data.circle.radius * shape->data.circle.radius;
        md.mass     = density * md.area;
        md.centroid = shape->data.circle.center;
        md.inertia  = 0.5 * md.mass * shape->data.circle.radius * shape->data.circle.radius;
        break;
    case SUMMA_SPITFLAT_SHAPE_BOX:
    case SUMMA_SPITFLAT_SHAPE_POLYGON:
        md = summa_spitflat__polygon_compute_mass(&shape->data.polygon, density);
        break;
    case SUMMA_SPITFLAT_SHAPE_CAPSULE:
        md = summa_spitflat__capsule_compute_mass(&shape->data.capsule, density);
        break;
    case SUMMA_SPITFLAT_SHAPE_SEGMENT:
        md.centroid = summa_spitflat_vec2_lerp(shape->data.segment.p1, shape->data.segment.p2, 0.5);
        break;
    }
    return md;
}

static SummaSpitflatAabb summa_spitflat__polygon_aabb(const SummaSpitflatPolygon* poly, SummaSpitflatTransform xf) {
    if (poly->count == 0u) {
        return summa_spitflat_aabb_make(xf.p, xf.p);
    }
    SummaSpitflatVec2 vmin = summa_spitflat_transform_point(xf, poly->vertices[0]);
    SummaSpitflatVec2 vmax = vmin;
    for (uint32_t i = 1u; i < poly->count; i++) {
        SummaSpitflatVec2 v = summa_spitflat_transform_point(xf, poly->vertices[i]);
        vmin                = summa_spitflat_vec2_min(vmin, v);
        vmax                = summa_spitflat_vec2_max(vmax, v);
    }
    return (SummaSpitflatAabb){.min = vmin, .max = vmax};
}

SummaSpitflatAabb summa_spitflat_shape_compute_aabb(const SummaSpitflatShape* shape, SummaSpitflatTransform xf) {
    SummaSpitflatAabb out = {};
    if (!shape) {
        return out;
    }
    SummaSpitflatVec2 p1 = {};
    SummaSpitflatVec2 p2 = {};
    double            r  = 0.0;

    switch (shape->type) {
    case SUMMA_SPITFLAT_SHAPE_CIRCLE:
        p1  = summa_spitflat_transform_point(xf, shape->data.circle.center);
        r   = shape->data.circle.radius;
        out = (SummaSpitflatAabb){
            .min = {.x = p1.x - r, .y = p1.y - r},
            .max = {.x = p1.x + r, .y = p1.y + r},
        };
        break;
    case SUMMA_SPITFLAT_SHAPE_BOX:
    case SUMMA_SPITFLAT_SHAPE_POLYGON:
        out = summa_spitflat__polygon_aabb(&shape->data.polygon, xf);
        break;
    case SUMMA_SPITFLAT_SHAPE_CAPSULE:
        p1  = summa_spitflat_transform_point(xf, shape->data.capsule.p1);
        p2  = summa_spitflat_transform_point(xf, shape->data.capsule.p2);
        r   = shape->data.capsule.radius;
        out = summa_spitflat_aabb_expand(summa_spitflat_aabb_make(p1, p2), r);
        break;
    case SUMMA_SPITFLAT_SHAPE_SEGMENT:
        p1  = summa_spitflat_transform_point(xf, shape->data.segment.p1);
        p2  = summa_spitflat_transform_point(xf, shape->data.segment.p2);
        out = summa_spitflat_aabb_make(p1, p2);
        break;
    }
    return out;
}

/* ── 2D Dynamic AABB Tree (BVH) ──────────────────────────────────────────── */

static void summa_spitflat__bvh_init(SummaSpitflat__Bvh* bvh) {
    bvh->nodes      = nullptr;
    bvh->root       = SUMMA_SPITFLAT__NULL_IDX;
    bvh->node_count = 0u;
    bvh->node_cap   = 0u;
    bvh->free_list  = SUMMA_SPITFLAT__NULL_IDX;
}

static void summa_spitflat__bvh_free(SummaSpitflat__Bvh* bvh) {
    free(bvh->nodes);
    bvh->nodes      = nullptr;
    bvh->root       = SUMMA_SPITFLAT__NULL_IDX;
    bvh->node_count = 0u;
    bvh->node_cap   = 0u;
    bvh->free_list  = SUMMA_SPITFLAT__NULL_IDX;
}

static uint32_t summa_spitflat__bvh_alloc_node(SummaSpitflat__Bvh* bvh) {
    if (bvh->free_list == SUMMA_SPITFLAT__NULL_IDX) {
        uint32_t                new_cap = bvh->node_cap > 0u ? bvh->node_cap * 2u : 64u;
        SummaSpitflat__BvhNode* next =
            (SummaSpitflat__BvhNode*)summa_spitflat__realloc_array(bvh->nodes, new_cap, sizeof(*next));
        if (!next) {
            return SUMMA_SPITFLAT__NULL_IDX;
        }
        bvh->nodes = next;
        for (uint32_t i = bvh->node_cap; i < new_cap; i++) {
            bvh->nodes[i]                = (SummaSpitflat__BvhNode){};
            bvh->nodes[i].height         = -1;
            bvh->nodes[i].parent_or_next = (i + 1u < new_cap) ? (i + 1u) : SUMMA_SPITFLAT__NULL_IDX;
            bvh->nodes[i].child1         = SUMMA_SPITFLAT__NULL_IDX;
            bvh->nodes[i].child2         = SUMMA_SPITFLAT__NULL_IDX;
            bvh->nodes[i].body_index     = SUMMA_SPITFLAT__NULL_IDX;
        }
        bvh->free_list = bvh->node_cap;
        bvh->node_cap  = new_cap;
    }

    uint32_t id                   = bvh->free_list;
    bvh->free_list                = bvh->nodes[id].parent_or_next;
    bvh->nodes[id].parent_or_next = SUMMA_SPITFLAT__NULL_IDX;
    bvh->nodes[id].child1         = SUMMA_SPITFLAT__NULL_IDX;
    bvh->nodes[id].child2         = SUMMA_SPITFLAT__NULL_IDX;
    bvh->nodes[id].height         = 0;
    bvh->nodes[id].body_index     = SUMMA_SPITFLAT__NULL_IDX;
    bvh->node_count++;
    return id;
}

static void summa_spitflat__bvh_free_node(SummaSpitflat__Bvh* bvh, uint32_t id) {
    bvh->nodes[id].height         = -1;
    bvh->nodes[id].parent_or_next = bvh->free_list;
    bvh->nodes[id].child1         = SUMMA_SPITFLAT__NULL_IDX;
    bvh->nodes[id].child2         = SUMMA_SPITFLAT__NULL_IDX;
    bvh->nodes[id].body_index     = SUMMA_SPITFLAT__NULL_IDX;
    bvh->free_list                = id;
    bvh->node_count--;
}

static uint32_t summa_spitflat__bvh_balance(SummaSpitflat__Bvh* bvh, uint32_t i_a) {
    SummaSpitflat__BvhNode* nodes = bvh->nodes;
    SummaSpitflat__BvhNode* a     = &nodes[i_a];
    if (a->height < 2) {
        return i_a;
    }

    uint32_t                i_b = a->child1;
    uint32_t                i_c = a->child2;
    SummaSpitflat__BvhNode* b   = &nodes[i_b];
    SummaSpitflat__BvhNode* c   = &nodes[i_c];
    int32_t                 bal = c->height - b->height;

    if (bal > 1) {
        uint32_t                i_f = c->child1;
        uint32_t                i_g = c->child2;
        SummaSpitflat__BvhNode* f   = &nodes[i_f];
        SummaSpitflat__BvhNode* g   = &nodes[i_g];

        c->child1         = i_a;
        c->parent_or_next = a->parent_or_next;
        a->parent_or_next = i_c;

        if (c->parent_or_next != SUMMA_SPITFLAT__NULL_IDX) {
            if (nodes[c->parent_or_next].child1 == i_a) {
                nodes[c->parent_or_next].child1 = i_c;
            } else {
                nodes[c->parent_or_next].child2 = i_c;
            }
        } else {
            bvh->root = i_c;
        }

        if (f->height > g->height) {
            c->child2         = i_f;
            a->child2         = i_g;
            g->parent_or_next = i_a;
            a->aabb           = summa_spitflat_aabb_union(b->aabb, g->aabb);
            c->aabb           = summa_spitflat_aabb_union(a->aabb, f->aabb);
            a->height         = 1 + (b->height > g->height ? b->height : g->height);
            c->height         = 1 + (a->height > f->height ? a->height : f->height);
        } else {
            c->child2         = i_g;
            a->child2         = i_f;
            f->parent_or_next = i_a;
            a->aabb           = summa_spitflat_aabb_union(b->aabb, f->aabb);
            c->aabb           = summa_spitflat_aabb_union(a->aabb, g->aabb);
            a->height         = 1 + (b->height > f->height ? b->height : f->height);
            c->height         = 1 + (a->height > g->height ? a->height : g->height);
        }
        return i_c;
    }

    if (bal < -1) {
        uint32_t                i_d = b->child1;
        uint32_t                i_e = b->child2;
        SummaSpitflat__BvhNode* d   = &nodes[i_d];
        SummaSpitflat__BvhNode* e   = &nodes[i_e];

        b->child1         = i_a;
        b->parent_or_next = a->parent_or_next;
        a->parent_or_next = i_b;

        if (b->parent_or_next != SUMMA_SPITFLAT__NULL_IDX) {
            if (nodes[b->parent_or_next].child1 == i_a) {
                nodes[b->parent_or_next].child1 = i_b;
            } else {
                nodes[b->parent_or_next].child2 = i_b;
            }
        } else {
            bvh->root = i_b;
        }

        if (d->height > e->height) {
            b->child2         = i_d;
            a->child1         = i_e;
            e->parent_or_next = i_a;
            a->aabb           = summa_spitflat_aabb_union(c->aabb, e->aabb);
            b->aabb           = summa_spitflat_aabb_union(a->aabb, d->aabb);
            a->height         = 1 + (c->height > e->height ? c->height : e->height);
            b->height         = 1 + (a->height > d->height ? a->height : d->height);
        } else {
            b->child2         = i_e;
            a->child1         = i_d;
            d->parent_or_next = i_a;
            a->aabb           = summa_spitflat_aabb_union(c->aabb, d->aabb);
            b->aabb           = summa_spitflat_aabb_union(a->aabb, e->aabb);
            a->height         = 1 + (c->height > d->height ? c->height : d->height);
            b->height         = 1 + (a->height > e->height ? a->height : e->height);
        }
        return i_b;
    }

    return i_a;
}

static void summa_spitflat__bvh_insert_leaf(SummaSpitflat__Bvh* bvh, uint32_t leaf) {
    if (bvh->root == SUMMA_SPITFLAT__NULL_IDX) {
        bvh->root                       = leaf;
        bvh->nodes[leaf].parent_or_next = SUMMA_SPITFLAT__NULL_IDX;
        return;
    }

    SummaSpitflatAabb leaf_aabb = bvh->nodes[leaf].aabb;
    uint32_t          index     = bvh->root;
    while (bvh->nodes[index].child1 != SUMMA_SPITFLAT__NULL_IDX) {
        uint32_t c1 = bvh->nodes[index].child1;
        uint32_t c2 = bvh->nodes[index].child2;

        double            area          = summa_spitflat_aabb_perimeter(bvh->nodes[index].aabb);
        SummaSpitflatAabb combined      = summa_spitflat_aabb_union(bvh->nodes[index].aabb, leaf_aabb);
        double            combined_area = summa_spitflat_aabb_perimeter(combined);
        double            cost          = 2.0 * combined_area;
        double            inherit_cost  = 2.0 * (combined_area - area);

        SummaSpitflatAabb u1    = summa_spitflat_aabb_union(leaf_aabb, bvh->nodes[c1].aabb);
        double            cost1 = summa_spitflat_aabb_perimeter(u1) + inherit_cost;
        if (bvh->nodes[c1].child1 != SUMMA_SPITFLAT__NULL_IDX) {
            cost1 -= summa_spitflat_aabb_perimeter(bvh->nodes[c1].aabb);
        }

        SummaSpitflatAabb u2    = summa_spitflat_aabb_union(leaf_aabb, bvh->nodes[c2].aabb);
        double            cost2 = summa_spitflat_aabb_perimeter(u2) + inherit_cost;
        if (bvh->nodes[c2].child1 != SUMMA_SPITFLAT__NULL_IDX) {
            cost2 -= summa_spitflat_aabb_perimeter(bvh->nodes[c2].aabb);
        }

        if (cost < cost1 && cost < cost2) {
            break;
        }
        index = (cost1 < cost2) ? c1 : c2;
    }

    uint32_t sibling    = index;
    uint32_t old_parent = bvh->nodes[sibling].parent_or_next;
    uint32_t new_parent = summa_spitflat__bvh_alloc_node(bvh);
    if (new_parent == SUMMA_SPITFLAT__NULL_IDX) {
        return;
    }

    bvh->nodes[new_parent].parent_or_next = old_parent;
    bvh->nodes[new_parent].aabb           = summa_spitflat_aabb_union(leaf_aabb, bvh->nodes[sibling].aabb);
    bvh->nodes[new_parent].height         = bvh->nodes[sibling].height + 1;
    bvh->nodes[new_parent].child1         = sibling;
    bvh->nodes[new_parent].child2         = leaf;
    bvh->nodes[sibling].parent_or_next    = new_parent;
    bvh->nodes[leaf].parent_or_next       = new_parent;

    if (old_parent != SUMMA_SPITFLAT__NULL_IDX) {
        if (bvh->nodes[old_parent].child1 == sibling) {
            bvh->nodes[old_parent].child1 = new_parent;
        } else {
            bvh->nodes[old_parent].child2 = new_parent;
        }
    } else {
        bvh->root = new_parent;
    }

    index = bvh->nodes[leaf].parent_or_next;
    while (index != SUMMA_SPITFLAT__NULL_IDX) {
        index                    = summa_spitflat__bvh_balance(bvh, index);
        uint32_t c1              = bvh->nodes[index].child1;
        uint32_t c2              = bvh->nodes[index].child2;
        int32_t  h1              = bvh->nodes[c1].height;
        int32_t  h2              = bvh->nodes[c2].height;
        bvh->nodes[index].height = 1 + (h1 > h2 ? h1 : h2);
        bvh->nodes[index].aabb   = summa_spitflat_aabb_union(bvh->nodes[c1].aabb, bvh->nodes[c2].aabb);
        index                    = bvh->nodes[index].parent_or_next;
    }
}

static void summa_spitflat__bvh_remove_leaf(SummaSpitflat__Bvh* bvh, uint32_t leaf) {
    if (leaf == bvh->root) {
        bvh->root = SUMMA_SPITFLAT__NULL_IDX;
        return;
    }

    uint32_t parent      = bvh->nodes[leaf].parent_or_next;
    uint32_t grandparent = bvh->nodes[parent].parent_or_next;
    uint32_t sibling     = (bvh->nodes[parent].child1 == leaf) ? bvh->nodes[parent].child2 : bvh->nodes[parent].child1;

    if (grandparent != SUMMA_SPITFLAT__NULL_IDX) {
        if (bvh->nodes[grandparent].child1 == parent) {
            bvh->nodes[grandparent].child1 = sibling;
        } else {
            bvh->nodes[grandparent].child2 = sibling;
        }
        bvh->nodes[sibling].parent_or_next = grandparent;
        summa_spitflat__bvh_free_node(bvh, parent);

        uint32_t index = grandparent;
        while (index != SUMMA_SPITFLAT__NULL_IDX) {
            index                    = summa_spitflat__bvh_balance(bvh, index);
            uint32_t c1              = bvh->nodes[index].child1;
            uint32_t c2              = bvh->nodes[index].child2;
            int32_t  h1              = bvh->nodes[c1].height;
            int32_t  h2              = bvh->nodes[c2].height;
            bvh->nodes[index].height = 1 + (h1 > h2 ? h1 : h2);
            bvh->nodes[index].aabb   = summa_spitflat_aabb_union(bvh->nodes[c1].aabb, bvh->nodes[c2].aabb);
            index                    = bvh->nodes[index].parent_or_next;
        }
    } else {
        bvh->root                          = sibling;
        bvh->nodes[sibling].parent_or_next = SUMMA_SPITFLAT__NULL_IDX;
        summa_spitflat__bvh_free_node(bvh, parent);
    }
}

static uint32_t summa_spitflat__bvh_create_proxy(SummaSpitflat__Bvh* bvh,
                                                 SummaSpitflatAabb   tight_aabb,
                                                 double              fat_margin,
                                                 uint32_t            body_index) {
    uint32_t proxy = summa_spitflat__bvh_alloc_node(bvh);
    if (proxy == SUMMA_SPITFLAT__NULL_IDX) {
        return SUMMA_SPITFLAT__NULL_IDX;
    }
    bvh->nodes[proxy].aabb       = summa_spitflat_aabb_expand(tight_aabb, fat_margin);
    bvh->nodes[proxy].body_index = body_index;
    bvh->nodes[proxy].height     = 0;
    summa_spitflat__bvh_insert_leaf(bvh, proxy);
    return proxy;
}

static void summa_spitflat__bvh_destroy_proxy(SummaSpitflat__Bvh* bvh, uint32_t proxy) {
    if (proxy == SUMMA_SPITFLAT__NULL_IDX) {
        return;
    }
    summa_spitflat__bvh_remove_leaf(bvh, proxy);
    summa_spitflat__bvh_free_node(bvh, proxy);
}

static void summa_spitflat__bvh_move_proxy(
    SummaSpitflat__Bvh* bvh, uint32_t proxy, SummaSpitflatAabb tight_aabb, SummaSpitflatVec2 disp, double fat_margin) {
    if (proxy == SUMMA_SPITFLAT__NULL_IDX) {
        return;
    }
    if (summa_spitflat_aabb_contains(bvh->nodes[proxy].aabb, tight_aabb)) {
        return;
    }
    summa_spitflat__bvh_remove_leaf(bvh, proxy);
    SummaSpitflatAabb fat = summa_spitflat_aabb_expand(tight_aabb, fat_margin);
    if (disp.x < 0.0) {
        fat.min.x += 2.0 * disp.x;
    } else {
        fat.max.x += 2.0 * disp.x;
    }
    if (disp.y < 0.0) {
        fat.min.y += 2.0 * disp.y;
    } else {
        fat.max.y += 2.0 * disp.y;
    }
    bvh->nodes[proxy].aabb = fat;
    summa_spitflat__bvh_insert_leaf(bvh, proxy);
}

typedef bool (*SummaSpitflat__BvhAabbCb)(uint32_t body_index, void* ctx);

static void summa_spitflat__bvh_query_aabb(const SummaSpitflat__Bvh* bvh,
                                           SummaSpitflatAabb         aabb,
                                           SummaSpitflat__BvhAabbCb  cb,
                                           void*                     ctx) {
    if (bvh->root == SUMMA_SPITFLAT__NULL_IDX) {
        return;
    }
    uint32_t  local_stack[SUMMA_SPITFLAT__STACK_CAP] = {};
    uint32_t* stack                                  = local_stack;
    uint32_t  cap                                    = SUMMA_SPITFLAT__STACK_CAP;
    uint32_t  sp                                     = 0u;
    stack[sp++]                                      = bvh->root;

    while (sp > 0u) {
        uint32_t                      nid  = stack[--sp];
        const SummaSpitflat__BvhNode* node = &bvh->nodes[nid];
        if (!summa_spitflat_aabb_overlaps(node->aabb, aabb)) {
            continue;
        }
        if (node->child1 == SUMMA_SPITFLAT__NULL_IDX) {
            if (!cb(node->body_index, ctx)) {
                break;
            }
        } else {
            if (sp + 2u > cap) {
                uint32_t  new_cap = cap * 2u;
                uint32_t* grown   = (uint32_t*)summa_spitflat__realloc_array(
                    (stack == local_stack) ? nullptr : stack, new_cap, sizeof(*grown));
                if (!grown) {
                    break;
                }
                if (stack == local_stack) {
                    (void)summa_spitflat__copy_bytes(grown, local_stack, sp, sizeof(uint32_t));
                }
                stack = grown;
                cap   = new_cap;
            }
            stack[sp++] = node->child1;
            stack[sp++] = node->child2;
        }
    }

    if (stack != local_stack) {
        free(stack);
    }
}

static bool summa_spitflat__ray_aabb_t(
    SummaSpitflatVec2 origin, SummaSpitflatVec2 inv_dir, SummaSpitflatAabb aabb, double max_dist, double* out_tmin) {
    double tmin = 0.0;
    double tmax = max_dist;

    double tx1 = (aabb.min.x - origin.x) * inv_dir.x;
    double tx2 = (aabb.max.x - origin.x) * inv_dir.x;
    if (fabs(inv_dir.x) > 1e30) {
        if (origin.x < aabb.min.x || origin.x > aabb.max.x) {
            return false;
        }
    } else {
        double lo = tx1 < tx2 ? tx1 : tx2;
        double hi = tx1 > tx2 ? tx1 : tx2;
        tmin      = tmin > lo ? tmin : lo;
        tmax      = tmax < hi ? tmax : hi;
        if (tmax < tmin) {
            return false;
        }
    }

    double ty1 = (aabb.min.y - origin.y) * inv_dir.y;
    double ty2 = (aabb.max.y - origin.y) * inv_dir.y;
    if (fabs(inv_dir.y) > 1e30) {
        if (origin.y < aabb.min.y || origin.y > aabb.max.y) {
            return false;
        }
    } else {
        double lo = ty1 < ty2 ? ty1 : ty2;
        double hi = ty1 > ty2 ? ty1 : ty2;
        tmin      = tmin > lo ? tmin : lo;
        tmax      = tmax < hi ? tmax : hi;
        if (tmax < tmin) {
            return false;
        }
    }

    *out_tmin = tmin;
    return true;
}

/* ── Narrowphase Geometry Helpers ────────────────────────────────────────── */

static SummaSpitflatVec2 summa_spitflat__closest_point_on_segment(SummaSpitflatVec2 a,
                                                                  SummaSpitflatVec2 b,
                                                                  SummaSpitflatVec2 p,
                                                                  double*           out_t) {
    SummaSpitflatVec2 d      = summa_spitflat_vec2_sub(b, a);
    double            len_sq = summa_spitflat_vec2_len_sq(d);
    if (len_sq <= 1e-18) {
        if (out_t) {
            *out_t = 0.0;
        }
        return a;
    }
    double t = summa_spitflat__clamp(summa_spitflat_vec2_dot(summa_spitflat_vec2_sub(p, a), d) / len_sq, 0.0, 1.0);
    if (out_t) {
        *out_t = t;
    }
    return summa_spitflat_vec2_mul_add(a, t, d);
}

static double summa_spitflat__closest_points_segments(SummaSpitflatVec2  p1,
                                                      SummaSpitflatVec2  q1,
                                                      SummaSpitflatVec2  p2,
                                                      SummaSpitflatVec2  q2,
                                                      double*            out_s,
                                                      double*            out_t,
                                                      SummaSpitflatVec2* out_c1,
                                                      SummaSpitflatVec2* out_c2) {
    SummaSpitflatVec2 d1 = summa_spitflat_vec2_sub(q1, p1);
    SummaSpitflatVec2 d2 = summa_spitflat_vec2_sub(q2, p2);
    SummaSpitflatVec2 r  = summa_spitflat_vec2_sub(p1, p2);
    double            a  = summa_spitflat_vec2_dot(d1, d1);
    double            e  = summa_spitflat_vec2_dot(d2, d2);
    double            f  = summa_spitflat_vec2_dot(d2, r);
    double            s  = 0.0;
    double            t  = 0.0;

    if (a <= 1e-18 && e <= 1e-18) {
        *out_s  = 0.0;
        *out_t  = 0.0;
        *out_c1 = p1;
        *out_c2 = p2;
        return summa_spitflat_vec2_dist_sq(p1, p2);
    }
    if (a <= 1e-18) {
        s = 0.0;
        t = summa_spitflat__clamp(f / e, 0.0, 1.0);
    } else {
        double c = summa_spitflat_vec2_dot(d1, r);
        if (e <= 1e-18) {
            t = 0.0;
            s = summa_spitflat__clamp(-c / a, 0.0, 1.0);
        } else {
            double b     = summa_spitflat_vec2_dot(d1, d2);
            double denom = a * e - b * b;
            s            = (denom > 1e-18) ? summa_spitflat__clamp((b * f - c * e) / denom, 0.0, 1.0) : 0.0;
            t            = (b * s + f) / e;
            if (t < 0.0) {
                t = 0.0;
                s = summa_spitflat__clamp(-c / a, 0.0, 1.0);
            } else if (t > 1.0) {
                t = 1.0;
                s = summa_spitflat__clamp((b - c) / a, 0.0, 1.0);
            }
        }
    }

    SummaSpitflatVec2 c1 = summa_spitflat_vec2_mul_add(p1, s, d1);
    SummaSpitflatVec2 c2 = summa_spitflat_vec2_mul_add(p2, t, d2);
    *out_s               = s;
    *out_t               = t;
    *out_c1              = c1;
    *out_c2              = c2;
    return summa_spitflat_vec2_dist_sq(c1, c2);
}

typedef struct {
    SummaSpitflatVec2 v;
    uint32_t          id;
} SummaSpitflat__ClipVertex;

static uint32_t summa_spitflat__clip_segment_to_line(const SummaSpitflat__ClipVertex v_in[2],
                                                     SummaSpitflatVec2               normal,
                                                     double                          offset,
                                                     uint32_t                        clip_edge,
                                                     SummaSpitflat__ClipVertex       v_out[2]) {
    uint32_t num_out = 0u;
    double   d0      = summa_spitflat_vec2_dot(normal, v_in[0].v) - offset;
    double   d1      = summa_spitflat_vec2_dot(normal, v_in[1].v) - offset;

    if (d0 >= 0.0) {
        v_out[num_out++] = v_in[0];
    }
    if (d1 >= 0.0) {
        v_out[num_out++] = v_in[1];
    }
    if ((d0 < 0.0 && d1 > 0.0) || (d0 > 0.0 && d1 < 0.0)) {
        if (num_out < 2u) {
            double interp     = d0 / (d0 - d1);
            v_out[num_out].v  = summa_spitflat_vec2_lerp(v_in[0].v, v_in[1].v, interp);
            v_out[num_out].id = (clip_edge << 8u) | (d0 > 0.0 ? 1u : 0u);
            num_out++;
        }
    }
    return num_out;
}

static bool summa_spitflat__collide_circle_circle(SummaSpitflatVec2      c_a,
                                                  double                 r_a,
                                                  SummaSpitflatVec2      c_b,
                                                  double                 r_b,
                                                  SummaSpitflatVec2      fallback_n,
                                                  uint32_t               feat_id,
                                                  SummaSpitflatManifold* out) {
    SummaSpitflatVec2 d       = summa_spitflat_vec2_sub(c_b, c_a);
    double            dist_sq = summa_spitflat_vec2_len_sq(d);
    double            r_sum   = r_a + r_b;
    if (dist_sq > r_sum * r_sum) {
        return false;
    }

    SummaSpitflatVec2 n     = {};
    double            depth = 0.0;
    if (dist_sq > 1e-18) {
        double dist = sqrt(dist_sq);
        n           = summa_spitflat_vec2_scale(d, 1.0 / dist);
        depth       = r_sum - dist;
    } else {
        n     = fallback_n;
        depth = r_sum;
    }

    SummaSpitflatVec2 p_a     = summa_spitflat_vec2_mul_add(c_a, r_a, n);
    SummaSpitflatVec2 p_b     = summa_spitflat_vec2_mul_add(c_b, -r_b, n);
    out->normal               = n;
    out->point_count          = 1u;
    out->points[0].point      = summa_spitflat_vec2_lerp(p_a, p_b, 0.5);
    out->points[0].depth      = depth;
    out->points[0].feature_id = feat_id;
    return true;
}

static bool summa_spitflat__collide_circle_capsule(SummaSpitflatTransform xf_a,
                                                   SummaSpitflatCircle    circ_a,
                                                   SummaSpitflatTransform xf_b,
                                                   SummaSpitflatCapsule   cap_b,
                                                   SummaSpitflatManifold* out) {
    SummaSpitflatVec2 c_a = summa_spitflat_transform_point(xf_a, circ_a.center);
    SummaSpitflatVec2 b1  = summa_spitflat_transform_point(xf_b, cap_b.p1);
    SummaSpitflatVec2 b2  = summa_spitflat_transform_point(xf_b, cap_b.p2);
    double            t   = 0.0;
    SummaSpitflatVec2 q   = summa_spitflat__closest_point_on_segment(b1, b2, c_a, &t);
    SummaSpitflatVec2 seg = summa_spitflat_vec2_sub(b2, b1);
    SummaSpitflatVec2 fb  = summa_spitflat_vec2_len_sq(seg) > 1e-18
                                ? summa_spitflat_vec2_normalize(summa_spitflat_vec2_perp_left(seg))
                                : summa_spitflat_vec2(0.0, 1.0);
    return summa_spitflat__collide_circle_circle(c_a, circ_a.radius, q, cap_b.radius, fb, 0x02000001u, out);
}

static bool summa_spitflat__collide_circle_segment(SummaSpitflatTransform xf_a,
                                                   SummaSpitflatCircle    circ_a,
                                                   SummaSpitflatTransform xf_b,
                                                   SummaSpitflatSegment   seg_b,
                                                   SummaSpitflatManifold* out) {
    SummaSpitflatVec2 c_a = summa_spitflat_transform_point(xf_a, circ_a.center);
    SummaSpitflatVec2 b1  = summa_spitflat_transform_point(xf_b, seg_b.p1);
    SummaSpitflatVec2 b2  = summa_spitflat_transform_point(xf_b, seg_b.p2);
    double            t   = 0.0;
    SummaSpitflatVec2 q   = summa_spitflat__closest_point_on_segment(b1, b2, c_a, &t);
    SummaSpitflatVec2 seg = summa_spitflat_vec2_sub(b2, b1);
    SummaSpitflatVec2 fb  = summa_spitflat_vec2_len_sq(seg) > 1e-18
                                ? summa_spitflat_vec2_normalize(summa_spitflat_vec2_perp_right(seg))
                                : summa_spitflat_vec2(0.0, -1.0);
    return summa_spitflat__collide_circle_circle(c_a, circ_a.radius, q, 0.0, fb, 0x03000001u, out);
}

static bool summa_spitflat__collide_circle_polygon(SummaSpitflatTransform      xf_a,
                                                   SummaSpitflatCircle         circ_a,
                                                   SummaSpitflatTransform      xf_b,
                                                   const SummaSpitflatPolygon* poly_b,
                                                   SummaSpitflatManifold*      out) {
    if (poly_b->count < 3u) {
        return false;
    }

    SummaSpitflatVec2 c_world      = summa_spitflat_transform_point(xf_a, circ_a.center);
    SummaSpitflatVec2 c            = summa_spitflat_transform_inv_point(xf_b, c_world);
    double            r            = circ_a.radius;
    uint32_t          normal_index = 0u;
    double            max_sep      = -DBL_MAX;

    for (uint32_t i = 0u; i < poly_b->count; i++) {
        double sep = summa_spitflat_vec2_dot(poly_b->normals[i], summa_spitflat_vec2_sub(c, poly_b->vertices[i]));
        if (sep > r) {
            return false;
        }
        if (sep > max_sep) {
            max_sep      = sep;
            normal_index = i;
        }
    }

    uint32_t          i1 = normal_index;
    uint32_t          i2 = (normal_index + 1u) % poly_b->count;
    SummaSpitflatVec2 v1 = poly_b->vertices[i1];
    SummaSpitflatVec2 v2 = poly_b->vertices[i2];

    if (max_sep < SUMMA_SPITFLAT__EPS) {
        /* Circle center is inside or on the polygon boundary. */
        SummaSpitflatVec2 n_poly = poly_b->normals[i1];
        out->normal              = summa_spitflat_vec2_neg(summa_spitflat_rot_vec(xf_b.q, n_poly));
        out->point_count         = 1u;
        out->points[0].point =
            summa_spitflat_transform_point(xf_b, summa_spitflat_vec2_mul_add(c, -0.5 * (r + max_sep), n_poly));
        out->points[0].depth      = r - max_sep;
        out->points[0].feature_id = 0x04000000u | (i1 << 8u);
        return true;
    }

    double u1 = summa_spitflat_vec2_dot(summa_spitflat_vec2_sub(c, v1), summa_spitflat_vec2_sub(v2, v1));
    double u2 = summa_spitflat_vec2_dot(summa_spitflat_vec2_sub(c, v2), summa_spitflat_vec2_sub(v1, v2));

    if (u1 <= 0.0) {
        SummaSpitflatVec2 d       = summa_spitflat_vec2_sub(c, v1);
        double            dist_sq = summa_spitflat_vec2_len_sq(d);
        if (dist_sq > r * r) {
            return false;
        }
        double            dist   = sqrt(dist_sq);
        SummaSpitflatVec2 n_poly = dist > 1e-18 ? summa_spitflat_vec2_scale(d, 1.0 / dist) : poly_b->normals[i1];
        out->normal              = summa_spitflat_vec2_neg(summa_spitflat_rot_vec(xf_b.q, n_poly));
        out->point_count         = 1u;
        out->points[0].point =
            summa_spitflat_transform_point(xf_b, summa_spitflat_vec2_mul_add(v1, 0.5 * (dist - r), n_poly));
        out->points[0].depth      = r - dist;
        out->points[0].feature_id = 0x04010000u | i1;
        return true;
    }

    if (u2 <= 0.0) {
        SummaSpitflatVec2 d       = summa_spitflat_vec2_sub(c, v2);
        double            dist_sq = summa_spitflat_vec2_len_sq(d);
        if (dist_sq > r * r) {
            return false;
        }
        double            dist   = sqrt(dist_sq);
        SummaSpitflatVec2 n_poly = dist > 1e-18 ? summa_spitflat_vec2_scale(d, 1.0 / dist) : poly_b->normals[i1];
        out->normal              = summa_spitflat_vec2_neg(summa_spitflat_rot_vec(xf_b.q, n_poly));
        out->point_count         = 1u;
        out->points[0].point =
            summa_spitflat_transform_point(xf_b, summa_spitflat_vec2_mul_add(v2, 0.5 * (dist - r), n_poly));
        out->points[0].depth      = r - dist;
        out->points[0].feature_id = 0x04010000u | i2;
        return true;
    }

    SummaSpitflatVec2 n_poly = poly_b->normals[i1];
    out->normal              = summa_spitflat_vec2_neg(summa_spitflat_rot_vec(xf_b.q, n_poly));
    out->point_count         = 1u;
    out->points[0].point =
        summa_spitflat_transform_point(xf_b, summa_spitflat_vec2_mul_add(c, -0.5 * (r + max_sep), n_poly));
    out->points[0].depth      = r - max_sep;
    out->points[0].feature_id = 0x04020000u | i1;
    return true;
}

static bool summa_spitflat__collide_capsule_capsule_or_segment(SummaSpitflatVec2      a1,
                                                               SummaSpitflatVec2      a2,
                                                               double                 r_a,
                                                               SummaSpitflatVec2      b1,
                                                               SummaSpitflatVec2      b2,
                                                               double                 r_b,
                                                               uint32_t               tag,
                                                               SummaSpitflatManifold* out) {
    double            s       = 0.0;
    double            t       = 0.0;
    SummaSpitflatVec2 c1      = {};
    SummaSpitflatVec2 c2      = {};
    double            dist_sq = summa_spitflat__closest_points_segments(a1, a2, b1, b2, &s, &t, &c1, &c2);
    double            r_sum   = r_a + r_b;
    if (dist_sq > r_sum * r_sum) {
        return false;
    }

    SummaSpitflatVec2 da    = summa_spitflat_vec2_sub(a2, a1);
    SummaSpitflatVec2 db    = summa_spitflat_vec2_sub(b2, b1);
    double            la    = summa_spitflat_vec2_len(da);
    double            lb    = summa_spitflat_vec2_len(db);
    SummaSpitflatVec2 n     = {};
    double            depth = 0.0;

    if (dist_sq > 1e-18) {
        double dist = sqrt(dist_sq);
        n           = summa_spitflat_vec2_scale(summa_spitflat_vec2_sub(c2, c1), 1.0 / dist);
        depth       = r_sum - dist;
    } else {
        SummaSpitflatVec2 dir =
            lb > 1e-9 ? summa_spitflat_vec2_scale(db, 1.0 / lb)
                      : (la > 1e-9 ? summa_spitflat_vec2_scale(da, 1.0 / la) : summa_spitflat_vec2(1.0, 0.0));
        n                       = summa_spitflat_vec2_perp_left(dir);
        SummaSpitflatVec2 mid_a = summa_spitflat_vec2_lerp(a1, a2, 0.5);
        SummaSpitflatVec2 mid_b = summa_spitflat_vec2_lerp(b1, b2, 0.5);
        if (summa_spitflat_vec2_dot(n, summa_spitflat_vec2_sub(mid_b, mid_a)) < 0.0) {
            n = summa_spitflat_vec2_neg(n);
        }
        depth = r_sum;
    }

    /* Emit 2 contact points when segments are nearly parallel and share tangential overlap. */
    if (la > 1e-9 && lb > 1e-9) {
        SummaSpitflatVec2 ua = summa_spitflat_vec2_scale(da, 1.0 / la);
        SummaSpitflatVec2 ub = summa_spitflat_vec2_scale(db, 1.0 / lb);
        if (fabs(summa_spitflat_vec2_dot(ua, n)) < 0.05 && fabs(summa_spitflat_vec2_dot(ub, n)) < 0.05) {
            SummaSpitflatVec2 tang  = summa_spitflat_vec2_perp_right(n);
            double            a_t1  = summa_spitflat_vec2_dot(tang, a1);
            double            a_t2  = summa_spitflat_vec2_dot(tang, a2);
            double            b_t1  = summa_spitflat_vec2_dot(tang, b1);
            double            b_t2  = summa_spitflat_vec2_dot(tang, b2);
            double            min_a = a_t1 < a_t2 ? a_t1 : a_t2;
            double            max_a = a_t1 > a_t2 ? a_t1 : a_t2;
            double            min_b = b_t1 < b_t2 ? b_t1 : b_t2;
            double            max_b = b_t1 > b_t2 ? b_t1 : b_t2;
            double            lo    = min_a > min_b ? min_a : min_b;
            double            hi    = max_a < max_b ? max_a : max_b;
            if (hi - lo > 1e-4) {
                double samples[2] = {lo, hi};
                out->normal       = n;
                out->point_count  = 0u;
                for (uint32_t k = 0u; k < 2u; k++) {
                    double denom_a = a_t2 - a_t1;
                    double denom_b = b_t2 - b_t1;
                    double ta =
                        fabs(denom_a) > 1e-12 ? summa_spitflat__clamp((samples[k] - a_t1) / denom_a, 0.0, 1.0) : 0.5;
                    double tb =
                        fabs(denom_b) > 1e-12 ? summa_spitflat__clamp((samples[k] - b_t1) / denom_b, 0.0, 1.0) : 0.5;
                    SummaSpitflatVec2 pa  = summa_spitflat_vec2_lerp(a1, a2, ta);
                    SummaSpitflatVec2 pb  = summa_spitflat_vec2_lerp(b1, b2, tb);
                    double            sep = summa_spitflat_vec2_dot(summa_spitflat_vec2_sub(pb, pa), n) - r_sum;
                    if (sep <= 1e-5) {
                        SummaSpitflatVec2 sa                     = summa_spitflat_vec2_mul_add(pa, r_a, n);
                        SummaSpitflatVec2 sb                     = summa_spitflat_vec2_mul_add(pb, -r_b, n);
                        out->points[out->point_count].point      = summa_spitflat_vec2_lerp(sa, sb, 0.5);
                        out->points[out->point_count].depth      = sep < 0.0 ? -sep : 0.0;
                        out->points[out->point_count].feature_id = tag | (k + 1u);
                        out->point_count++;
                    }
                }
                if (out->point_count > 0u) {
                    return true;
                }
            }
        }
    }

    SummaSpitflatVec2 sa      = summa_spitflat_vec2_mul_add(c1, r_a, n);
    SummaSpitflatVec2 sb      = summa_spitflat_vec2_mul_add(c2, -r_b, n);
    out->normal               = n;
    out->point_count          = 1u;
    out->points[0].point      = summa_spitflat_vec2_lerp(sa, sb, 0.5);
    out->points[0].depth      = depth;
    out->points[0].feature_id = tag | 0x10u;
    return true;
}

static double summa_spitflat__polygon_max_separation(SummaSpitflatTransform      xf_a,
                                                     const SummaSpitflatPolygon* poly_a,
                                                     SummaSpitflatTransform      xf_b,
                                                     const SummaSpitflatPolygon* poly_b,
                                                     uint32_t*                   out_edge_idx) {
    double   best_sep  = -DBL_MAX;
    uint32_t best_edge = 0u;

    for (uint32_t i = 0u; i < poly_a->count; i++) {
        SummaSpitflatVec2 n_world   = summa_spitflat_rot_vec(xf_a.q, poly_a->normals[i]);
        SummaSpitflatVec2 n_in_b    = summa_spitflat_rot_inv_vec(xf_b.q, summa_spitflat_vec2_neg(n_world));
        uint32_t          best_vert = 0u;
        double            best_proj = summa_spitflat_vec2_dot(poly_b->vertices[0], n_in_b);
        for (uint32_t k = 1u; k < poly_b->count; k++) {
            double p = summa_spitflat_vec2_dot(poly_b->vertices[k], n_in_b);
            if (p > best_proj) {
                best_proj = p;
                best_vert = k;
            }
        }
        SummaSpitflatVec2 v_a = summa_spitflat_transform_point(xf_a, poly_a->vertices[i]);
        SummaSpitflatVec2 v_b = summa_spitflat_transform_point(xf_b, poly_b->vertices[best_vert]);
        double            sep = summa_spitflat_vec2_dot(n_world, summa_spitflat_vec2_sub(v_b, v_a));
        if (sep > best_sep) {
            best_sep  = sep;
            best_edge = i;
        }
    }

    *out_edge_idx = best_edge;
    return best_sep;
}

static void summa_spitflat__find_incident_edge(SummaSpitflatTransform      xf_inc,
                                               const SummaSpitflatPolygon* poly_inc,
                                               SummaSpitflatVec2           ref_normal_world,
                                               uint32_t*                   out_edge_idx,
                                               SummaSpitflat__ClipVertex   out_edge[2]) {
    SummaSpitflatVec2 n_local  = summa_spitflat_rot_inv_vec(xf_inc.q, ref_normal_world);
    uint32_t          best_idx = 0u;
    double            min_dot  = DBL_MAX;

    for (uint32_t i = 0u; i < poly_inc->count; i++) {
        double d = summa_spitflat_vec2_dot(poly_inc->normals[i], n_local);
        if (d < min_dot) {
            min_dot  = d;
            best_idx = i;
        }
    }

    uint32_t i0    = best_idx;
    uint32_t i1    = (best_idx + 1u) % poly_inc->count;
    out_edge[0].v  = summa_spitflat_transform_point(xf_inc, poly_inc->vertices[i0]);
    out_edge[0].id = i0;
    out_edge[1].v  = summa_spitflat_transform_point(xf_inc, poly_inc->vertices[i1]);
    out_edge[1].id = i1;
    *out_edge_idx  = best_idx;
}

static bool summa_spitflat__clip_edge_against_ref(SummaSpitflatVec2               ref_v1,
                                                  SummaSpitflatVec2               ref_v2,
                                                  SummaSpitflatVec2               ref_normal,
                                                  uint32_t                        ref_edge,
                                                  const SummaSpitflat__ClipVertex inc[2],
                                                  uint32_t                        inc_edge,
                                                  uint32_t                        flip,
                                                  double                          radius_offset,
                                                  SummaSpitflatManifold*          out) {
    SummaSpitflatVec2 tang = summa_spitflat_vec2_normalize(summa_spitflat_vec2_sub(ref_v2, ref_v1));
    if (summa_spitflat_vec2_len_sq(tang) <= 1e-18) {
        return false;
    }

    SummaSpitflat__ClipVertex clip1[2] = {};
    SummaSpitflat__ClipVertex clip2[2] = {};

    double side1 = summa_spitflat_vec2_dot(tang, ref_v1);
    if (summa_spitflat__clip_segment_to_line(inc, tang, side1, 1u, clip1) < 2u) {
        return false;
    }
    double side2 = summa_spitflat_vec2_dot(summa_spitflat_vec2_neg(tang), ref_v2);
    if (summa_spitflat__clip_segment_to_line(clip1, summa_spitflat_vec2_neg(tang), side2, 2u, clip2) < 2u) {
        return false;
    }

    double ref_offset = summa_spitflat_vec2_dot(ref_normal, ref_v1);
    out->normal       = flip ? summa_spitflat_vec2_neg(ref_normal) : ref_normal;
    out->point_count  = 0u;

    for (uint32_t i = 0u; i < 2u; i++) {
        double sep = summa_spitflat_vec2_dot(ref_normal, clip2[i].v) - ref_offset - radius_offset;
        if (sep <= 1e-6) {
            double            depth             = sep < 0.0 ? -sep : 0.0;
            double            mid_off           = flip ? (radius_offset + 0.5 * sep) : (0.5 * sep);
            SummaSpitflatVec2 contact           = summa_spitflat_vec2_mul_add(clip2[i].v, -mid_off, ref_normal);
            out->points[out->point_count].point = contact;
            out->points[out->point_count].depth = depth;
            out->points[out->point_count].feature_id =
                (flip << 24u) | ((ref_edge & 0xFFu) << 16u) | ((inc_edge & 0xFFu) << 8u) | (clip2[i].id & 0xFFu);
            out->point_count++;
        }
    }

    return out->point_count > 0u;
}

static bool summa_spitflat__collide_polygon_polygon(SummaSpitflatTransform      xf_a,
                                                    const SummaSpitflatPolygon* poly_a,
                                                    SummaSpitflatTransform      xf_b,
                                                    const SummaSpitflatPolygon* poly_b,
                                                    SummaSpitflatManifold*      out) {
    if (poly_a->count < 3u || poly_b->count < 3u) {
        return false;
    }

    uint32_t edge_a = 0u;
    double   sep_a  = summa_spitflat__polygon_max_separation(xf_a, poly_a, xf_b, poly_b, &edge_a);
    if (sep_a > 0.0) {
        return false;
    }

    uint32_t edge_b = 0u;
    double   sep_b  = summa_spitflat__polygon_max_separation(xf_b, poly_b, xf_a, poly_a, &edge_b);
    if (sep_b > 0.0) {
        return false;
    }

    const SummaSpitflatPolygon* poly_ref = poly_a;
    const SummaSpitflatPolygon* poly_inc = poly_b;
    SummaSpitflatTransform      xf_ref   = xf_a;
    SummaSpitflatTransform      xf_inc   = xf_b;
    uint32_t                    ref_edge = edge_a;
    uint32_t                    flip     = 0u;

    if (sep_b > 0.98 * sep_a + 0.001) {
        poly_ref = poly_b;
        poly_inc = poly_a;
        xf_ref   = xf_b;
        xf_inc   = xf_a;
        ref_edge = edge_b;
        flip     = 1u;
    }

    SummaSpitflatVec2 ref_v1 = summa_spitflat_transform_point(xf_ref, poly_ref->vertices[ref_edge]);
    SummaSpitflatVec2 ref_v2 =
        summa_spitflat_transform_point(xf_ref, poly_ref->vertices[(ref_edge + 1u) % poly_ref->count]);
    SummaSpitflatVec2         ref_normal  = summa_spitflat_rot_vec(xf_ref.q, poly_ref->normals[ref_edge]);
    SummaSpitflat__ClipVertex inc_edge[2] = {};
    uint32_t                  inc_idx     = 0u;
    summa_spitflat__find_incident_edge(xf_inc, poly_inc, ref_normal, &inc_idx, inc_edge);

    return summa_spitflat__clip_edge_against_ref(
        ref_v1, ref_v2, ref_normal, ref_edge, inc_edge, inc_idx, flip, 0.0, out);
}

static bool summa_spitflat__collide_segment_polygon_core(SummaSpitflatVec2           a1,
                                                         SummaSpitflatVec2           a2,
                                                         double                      radius_a,
                                                         SummaSpitflatTransform      xf_b,
                                                         const SummaSpitflatPolygon* poly_b,
                                                         SummaSpitflatManifold*      out) {
    if (poly_b->count < 3u) {
        return false;
    }

    SummaSpitflatVec2 seg_dir = summa_spitflat_vec2_sub(a2, a1);
    double            seg_len = summa_spitflat_vec2_len(seg_dir);
    if (seg_len <= 1e-9) {
        SummaSpitflatCircle c = {.center = a1, .radius = radius_a};
        return summa_spitflat__collide_circle_polygon(summa_spitflat_transform_identity(), c, xf_b, poly_b, out);
    }

    SummaSpitflatVec2 seg_t = summa_spitflat_vec2_scale(seg_dir, 1.0 / seg_len);
    SummaSpitflatVec2 u     = summa_spitflat_vec2_perp_left(seg_t);

    /* Polygon face axes. */
    uint32_t best_poly_edge = 0u;
    double   best_poly_sep  = -DBL_MAX;
    for (uint32_t i = 0u; i < poly_b->count; i++) {
        SummaSpitflatVec2 v_w = summa_spitflat_transform_point(xf_b, poly_b->vertices[i]);
        SummaSpitflatVec2 n_w = summa_spitflat_rot_vec(xf_b.q, poly_b->normals[i]);
        double            d1  = summa_spitflat_vec2_dot(n_w, summa_spitflat_vec2_sub(a1, v_w));
        double            d2  = summa_spitflat_vec2_dot(n_w, summa_spitflat_vec2_sub(a2, v_w));
        double            sep = (d1 < d2 ? d1 : d2) - radius_a;
        if (sep > 0.0) {
            return false;
        }
        if (sep > best_poly_sep) {
            best_poly_sep  = sep;
            best_poly_edge = i;
        }
    }

    /* Segment two-sided normal axes (+u and -u). */
    double p_seg = summa_spitflat_vec2_dot(u, a1);
    double min_b = DBL_MAX;
    double max_b = -DBL_MAX;
    for (uint32_t k = 0u; k < poly_b->count; k++) {
        double p = summa_spitflat_vec2_dot(u, summa_spitflat_transform_point(xf_b, poly_b->vertices[k]));
        if (p < min_b) {
            min_b = p;
        }
        if (p > max_b) {
            max_b = p;
        }
    }

    double sep_pos = min_b - p_seg - radius_a;
    double sep_neg = p_seg - max_b - radius_a;
    if (sep_pos > 0.0 || sep_neg > 0.0) {
        return false;
    }

    double            sep_seg    = sep_pos >= sep_neg ? sep_pos : sep_neg;
    SummaSpitflatVec2 seg_normal = sep_pos >= sep_neg ? u : summa_spitflat_vec2_neg(u);

    if (best_poly_sep > 0.98 * sep_seg + 0.001) {
        SummaSpitflatVec2 ref_v1 = summa_spitflat_transform_point(xf_b, poly_b->vertices[best_poly_edge]);
        SummaSpitflatVec2 ref_v2 =
            summa_spitflat_transform_point(xf_b, poly_b->vertices[(best_poly_edge + 1u) % poly_b->count]);
        SummaSpitflatVec2         ref_n  = summa_spitflat_rot_vec(xf_b.q, poly_b->normals[best_poly_edge]);
        SummaSpitflat__ClipVertex inc[2] = {{.v = a1, .id = 0u}, {.v = a2, .id = 1u}};
        return summa_spitflat__clip_edge_against_ref(
            ref_v1, ref_v2, ref_n, best_poly_edge, inc, 0u, 1u, radius_a, out);
    }

    SummaSpitflatVec2 ref_v1 =
        (summa_spitflat_vec2_dot(summa_spitflat_vec2_perp_right(seg_normal), seg_dir) >= 0.0) ? a1 : a2;
    SummaSpitflatVec2 ref_v2 =
        (summa_spitflat_vec2_dot(summa_spitflat_vec2_perp_right(seg_normal), seg_dir) >= 0.0) ? a2 : a1;
    SummaSpitflat__ClipVertex inc[2] = {};
    uint32_t                  inc_e  = 0u;
    summa_spitflat__find_incident_edge(xf_b, poly_b, seg_normal, &inc_e, inc);
    return summa_spitflat__clip_edge_against_ref(ref_v1, ref_v2, seg_normal, 0u, inc, inc_e, 0u, radius_a, out);
}

static bool summa_spitflat__collide_segment_polygon(SummaSpitflatTransform      xf_a,
                                                    SummaSpitflatSegment        seg_a,
                                                    SummaSpitflatTransform      xf_b,
                                                    const SummaSpitflatPolygon* poly_b,
                                                    SummaSpitflatManifold*      out) {
    SummaSpitflatVec2 a1 = summa_spitflat_transform_point(xf_a, seg_a.p1);
    SummaSpitflatVec2 a2 = summa_spitflat_transform_point(xf_a, seg_a.p2);
    return summa_spitflat__collide_segment_polygon_core(a1, a2, 0.0, xf_b, poly_b, out);
}

static bool summa_spitflat__collide_capsule_polygon(SummaSpitflatTransform      xf_a,
                                                    SummaSpitflatCapsule        cap_a,
                                                    SummaSpitflatTransform      xf_b,
                                                    const SummaSpitflatPolygon* poly_b,
                                                    SummaSpitflatManifold*      out) {
    if (poly_b->count < 3u) {
        return false;
    }

    SummaSpitflatVec2 a1 = summa_spitflat_transform_point(xf_a, cap_a.p1);
    SummaSpitflatVec2 a2 = summa_spitflat_transform_point(xf_a, cap_a.p2);
    SummaSpitflatVec2 q1 = summa_spitflat_transform_inv_point(xf_b, a1);
    SummaSpitflatVec2 q2 = summa_spitflat_transform_inv_point(xf_b, a2);
    double            r  = cap_a.radius;

    /* Check if capsule centerline is outside polygon (external closest-edge regime). */
    double max_sep = -DBL_MAX;
    for (uint32_t i = 0u; i < poly_b->count; i++) {
        double d1  = summa_spitflat_vec2_dot(poly_b->normals[i], summa_spitflat_vec2_sub(q1, poly_b->vertices[i]));
        double d2  = summa_spitflat_vec2_dot(poly_b->normals[i], summa_spitflat_vec2_sub(q2, poly_b->vertices[i]));
        double sep = d1 < d2 ? d1 : d2;
        if (sep > r) {
            return false;
        }
        if (sep > max_sep) {
            max_sep = sep;
        }
    }

    if (max_sep > 0.0) {
        /* External regime: find exact minimum distance across all polygon edges. */
        double            best_dist_sq = DBL_MAX;
        uint32_t          best_edge    = 0u;
        SummaSpitflatVec2 best_c_seg   = {};
        SummaSpitflatVec2 best_c_edge  = {};

        for (uint32_t i = 0u; i < poly_b->count; i++) {
            SummaSpitflatVec2 v1 = poly_b->vertices[i];
            SummaSpitflatVec2 v2 = poly_b->vertices[(i + 1u) % poly_b->count];
            double            s  = 0.0;
            double            t  = 0.0;
            SummaSpitflatVec2 cs = {};
            SummaSpitflatVec2 ce = {};
            double            d2 = summa_spitflat__closest_points_segments(q1, q2, v1, v2, &s, &t, &cs, &ce);
            if (d2 < best_dist_sq) {
                best_dist_sq = d2;
                best_edge    = i;
                best_c_seg   = cs;
                best_c_edge  = ce;
            }
        }

        if (best_dist_sq > r * r) {
            return false;
        }

        SummaSpitflatVec2 n_local = {};
        double            dist    = sqrt(best_dist_sq);
        if (dist > 1e-12) {
            n_local = summa_spitflat_vec2_scale(summa_spitflat_vec2_sub(best_c_edge, best_c_seg), 1.0 / dist);
        } else {
            n_local = summa_spitflat_vec2_neg(poly_b->normals[best_edge]);
        }

        SummaSpitflatVec2 seg_dir = summa_spitflat_vec2_sub(q2, q1);
        double            seg_len = summa_spitflat_vec2_len(seg_dir);
        if (seg_len > 1e-9) {
            SummaSpitflatVec2 v1       = poly_b->vertices[best_edge];
            SummaSpitflatVec2 v2       = poly_b->vertices[(best_edge + 1u) % poly_b->count];
            SummaSpitflatVec2 edge_dir = summa_spitflat_vec2_normalize(summa_spitflat_vec2_sub(v2, v1));
            SummaSpitflatVec2 seg_u    = summa_spitflat_vec2_scale(seg_dir, 1.0 / seg_len);
            if (fabs(summa_spitflat_vec2_dot(seg_u, edge_dir)) > 0.99 &&
                summa_spitflat_vec2_dot(n_local, summa_spitflat_vec2_neg(poly_b->normals[best_edge])) > 0.99) {
                SummaSpitflatVec2         ref_n  = summa_spitflat_rot_vec(xf_b.q, poly_b->normals[best_edge]);
                SummaSpitflatVec2         ref_v1 = summa_spitflat_transform_point(xf_b, v1);
                SummaSpitflatVec2         ref_v2 = summa_spitflat_transform_point(xf_b, v2);
                SummaSpitflat__ClipVertex inc[2] = {{.v = a1, .id = 0u}, {.v = a2, .id = 1u}};
                if (summa_spitflat__clip_edge_against_ref(ref_v1, ref_v2, ref_n, best_edge, inc, 0u, 1u, r, out)) {
                    return true;
                }
            }
        }

        SummaSpitflatVec2 n_world  = summa_spitflat_rot_vec(xf_b.q, n_local);
        SummaSpitflatVec2 p_seg_w  = summa_spitflat_transform_point(xf_b, best_c_seg);
        SummaSpitflatVec2 p_edge_w = summa_spitflat_transform_point(xf_b, best_c_edge);
        SummaSpitflatVec2 p_a      = summa_spitflat_vec2_mul_add(p_seg_w, r, n_world);
        out->normal                = n_world;
        out->point_count           = 1u;
        out->points[0].point       = summa_spitflat_vec2_lerp(p_a, p_edge_w, 0.5);
        out->points[0].depth       = r - dist;
        out->points[0].feature_id  = 0x05000000u | best_edge;
        return true;
    }

    /* Deep regime: centerline intersects polygon -> SAT + radius offset. */
    return summa_spitflat__collide_segment_polygon_core(a1, a2, r, xf_b, poly_b, out);
}

static bool summa_spitflat__collide_segment_segment(SummaSpitflatTransform xf_a,
                                                    SummaSpitflatSegment   seg_a,
                                                    SummaSpitflatTransform xf_b,
                                                    SummaSpitflatSegment   seg_b,
                                                    SummaSpitflatManifold* out) {
    SummaSpitflatVec2 a1 = summa_spitflat_transform_point(xf_a, seg_a.p1);
    SummaSpitflatVec2 a2 = summa_spitflat_transform_point(xf_a, seg_a.p2);
    SummaSpitflatVec2 b1 = summa_spitflat_transform_point(xf_b, seg_b.p1);
    SummaSpitflatVec2 b2 = summa_spitflat_transform_point(xf_b, seg_b.p2);
    return summa_spitflat__collide_capsule_capsule_or_segment(a1, a2, 0.0, b1, b2, 0.0, 0x06000000u, out);
}

static const SummaSpitflatPolygon* summa_spitflat__as_polygon(const SummaSpitflatShape* s) {
    return (s->type == SUMMA_SPITFLAT_SHAPE_BOX || s->type == SUMMA_SPITFLAT_SHAPE_POLYGON) ? &s->data.polygon
                                                                                            : nullptr;
}

static bool summa_spitflat__collide_shapes_ordered(const SummaSpitflatShape* sa,
                                                   SummaSpitflatTransform    xfa,
                                                   const SummaSpitflatShape* sb,
                                                   SummaSpitflatTransform    xfb,
                                                   SummaSpitflatManifold*    out) {
    const SummaSpitflatPolygon* pa = summa_spitflat__as_polygon(sa);
    const SummaSpitflatPolygon* pb = summa_spitflat__as_polygon(sb);

    if (pa && pb) {
        return summa_spitflat__collide_polygon_polygon(xfa, pa, xfb, pb, out);
    }
    if (sa->type == SUMMA_SPITFLAT_SHAPE_CIRCLE && sb->type == SUMMA_SPITFLAT_SHAPE_CIRCLE) {
        return summa_spitflat__collide_circle_circle(summa_spitflat_transform_point(xfa, sa->data.circle.center),
                                                     sa->data.circle.radius,
                                                     summa_spitflat_transform_point(xfb, sb->data.circle.center),
                                                     sb->data.circle.radius,
                                                     summa_spitflat_vec2(0.0, 1.0),
                                                     0x01000001u,
                                                     out);
    }
    if (sa->type == SUMMA_SPITFLAT_SHAPE_CIRCLE && sb->type == SUMMA_SPITFLAT_SHAPE_CAPSULE) {
        return summa_spitflat__collide_circle_capsule(xfa, sa->data.circle, xfb, sb->data.capsule, out);
    }
    if (sa->type == SUMMA_SPITFLAT_SHAPE_CIRCLE && sb->type == SUMMA_SPITFLAT_SHAPE_SEGMENT) {
        return summa_spitflat__collide_circle_segment(xfa, sa->data.circle, xfb, sb->data.segment, out);
    }
    if (sa->type == SUMMA_SPITFLAT_SHAPE_CIRCLE && pb) {
        return summa_spitflat__collide_circle_polygon(xfa, sa->data.circle, xfb, pb, out);
    }
    if (sa->type == SUMMA_SPITFLAT_SHAPE_CAPSULE && sb->type == SUMMA_SPITFLAT_SHAPE_CAPSULE) {
        SummaSpitflatVec2 a1 = summa_spitflat_transform_point(xfa, sa->data.capsule.p1);
        SummaSpitflatVec2 a2 = summa_spitflat_transform_point(xfa, sa->data.capsule.p2);
        SummaSpitflatVec2 b1 = summa_spitflat_transform_point(xfb, sb->data.capsule.p1);
        SummaSpitflatVec2 b2 = summa_spitflat_transform_point(xfb, sb->data.capsule.p2);
        return summa_spitflat__collide_capsule_capsule_or_segment(
            a1, a2, sa->data.capsule.radius, b1, b2, sb->data.capsule.radius, 0x07000000u, out);
    }
    if (sa->type == SUMMA_SPITFLAT_SHAPE_CAPSULE && sb->type == SUMMA_SPITFLAT_SHAPE_SEGMENT) {
        SummaSpitflatVec2 a1 = summa_spitflat_transform_point(xfa, sa->data.capsule.p1);
        SummaSpitflatVec2 a2 = summa_spitflat_transform_point(xfa, sa->data.capsule.p2);
        SummaSpitflatVec2 b1 = summa_spitflat_transform_point(xfb, sb->data.segment.p1);
        SummaSpitflatVec2 b2 = summa_spitflat_transform_point(xfb, sb->data.segment.p2);
        return summa_spitflat__collide_capsule_capsule_or_segment(
            a1, a2, sa->data.capsule.radius, b1, b2, 0.0, 0x08000000u, out);
    }
    if (sa->type == SUMMA_SPITFLAT_SHAPE_CAPSULE && pb) {
        return summa_spitflat__collide_capsule_polygon(xfa, sa->data.capsule, xfb, pb, out);
    }
    if (sa->type == SUMMA_SPITFLAT_SHAPE_SEGMENT && pb) {
        return summa_spitflat__collide_segment_polygon(xfa, sa->data.segment, xfb, pb, out);
    }
    if (sa->type == SUMMA_SPITFLAT_SHAPE_SEGMENT && sb->type == SUMMA_SPITFLAT_SHAPE_SEGMENT) {
        return summa_spitflat__collide_segment_segment(xfa, sa->data.segment, xfb, sb->data.segment, out);
    }
    return false;
}

static int summa_spitflat__shape_rank(SummaSpitflatShapeType t) {
    switch (t) {
    case SUMMA_SPITFLAT_SHAPE_CIRCLE:
        return 0;
    case SUMMA_SPITFLAT_SHAPE_CAPSULE:
        return 1;
    case SUMMA_SPITFLAT_SHAPE_SEGMENT:
        return 2;
    case SUMMA_SPITFLAT_SHAPE_BOX:
    case SUMMA_SPITFLAT_SHAPE_POLYGON:
        return 3;
    }
    return 3;
}

static bool summa_spitflat__collide_bodies(const SummaSpitflat__Body* a,
                                           SummaSpitflatBodyId        id_a,
                                           const SummaSpitflat__Body* b,
                                           SummaSpitflatBodyId        id_b,
                                           SummaSpitflatManifold*     out) {
    *out           = (SummaSpitflatManifold){};
    out->body_a    = id_a;
    out->body_b    = id_b;
    out->is_sensor = a->is_sensor || b->is_sensor;

    if (summa_spitflat__shape_rank(a->shape.type) <= summa_spitflat__shape_rank(b->shape.type)) {
        return summa_spitflat__collide_shapes_ordered(&a->shape, a->xf, &b->shape, b->xf, out);
    }
    if (!summa_spitflat__collide_shapes_ordered(&b->shape, b->xf, &a->shape, a->xf, out)) {
        return false;
    }
    out->normal = summa_spitflat_vec2_neg(out->normal);
    for (uint32_t i = 0u; i < out->point_count; i++) {
        out->points[i].feature_id ^= 0x80000000u;
    }
    return true;
}

/* ── Body & World Helpers ────────────────────────────────────────────────── */

static SummaSpitflatBodyId summa_spitflat__body_id(const SummaSpitflatWorld* world, uint32_t idx) {
    return (SummaSpitflatBodyId){.index = idx, .generation = world->bodies[idx].generation};
}

static const SummaSpitflat__Body*
summa_spitflat__get_body_const(const SummaSpitflatWorld* world, SummaSpitflatBodyId id, uint32_t* out_idx) {
    if (!world || id.generation == 0u || id.index >= world->body_cap) {
        return nullptr;
    }
    const SummaSpitflat__Body* b = &world->bodies[id.index];
    if (!b->alive || b->generation != id.generation) {
        return nullptr;
    }
    if (out_idx) {
        *out_idx = id.index;
    }
    return b;
}

static SummaSpitflat__Body*
summa_spitflat__get_body(SummaSpitflatWorld* world, SummaSpitflatBodyId id, uint32_t* out_idx) {
    if (!world || id.generation == 0u || id.index >= world->body_cap) {
        return nullptr;
    }
    SummaSpitflat__Body* b = &world->bodies[id.index];
    if (!b->alive || b->generation != id.generation) {
        return nullptr;
    }
    if (out_idx) {
        *out_idx = id.index;
    }
    return b;
}

static const SummaSpitflat__Joint*
summa_spitflat__get_joint_const(const SummaSpitflatWorld* world, SummaSpitflatJointId id, uint32_t* out_idx) {
    if (!world || id.generation == 0u || id.index >= world->joint_cap) {
        return nullptr;
    }
    const SummaSpitflat__Joint* j = &world->joints[id.index];
    if (!j->alive || j->generation != id.generation) {
        return nullptr;
    }
    if (out_idx) {
        *out_idx = id.index;
    }
    return j;
}

static SummaSpitflat__Joint*
summa_spitflat__get_joint(SummaSpitflatWorld* world, SummaSpitflatJointId id, uint32_t* out_idx) {
    if (!world || id.generation == 0u || id.index >= world->joint_cap) {
        return nullptr;
    }
    SummaSpitflat__Joint* j = &world->joints[id.index];
    if (!j->alive || j->generation != id.generation) {
        return nullptr;
    }
    if (out_idx) {
        *out_idx = id.index;
    }
    return j;
}

static void summa_spitflat__body_wake(SummaSpitflat__Body* b) {
    if (b && b->alive && b->type == SUMMA_SPITFLAT_BODY_DYNAMIC) {
        b->is_sleeping = false;
        b->sleep_timer = 0.0;
    }
}

typedef struct {
    SummaSpitflatWorld* world;
    uint32_t            skip_idx;
} SummaSpitflat__WakeCtx;

static bool summa_spitflat__wake_neighbor_cb(uint32_t body_index, void* raw) {
    SummaSpitflat__WakeCtx* ctx = (SummaSpitflat__WakeCtx*)raw;
    if (body_index != ctx->skip_idx && body_index < ctx->world->body_cap) {
        summa_spitflat__body_wake(&ctx->world->bodies[body_index]);
    }
    return true;
}

static void summa_spitflat__propagate_wake(SummaSpitflatWorld* world);

static void summa_spitflat__wake_aabb_neighbors(SummaSpitflatWorld* world, SummaSpitflatAabb aabb, uint32_t skip_idx) {
    SummaSpitflat__WakeCtx ctx = {.world = world, .skip_idx = skip_idx};
    summa_spitflat__bvh_query_aabb(&world->bvh,
                                   summa_spitflat_aabb_expand(aabb, world->config.bvh_fat_margin + 0.02),
                                   summa_spitflat__wake_neighbor_cb,
                                   &ctx);
    summa_spitflat__propagate_wake(world);
}

static void summa_spitflat__body_update_mass(SummaSpitflat__Body* b) {
    SummaSpitflatMassData md = summa_spitflat_shape_compute_mass(&b->shape, b->density);
    b->local_center          = md.centroid;

    if (b->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
        b->mass        = 0.0;
        b->inv_mass    = 0.0;
        b->inertia     = 0.0;
        b->inv_inertia = 0.0;
        b->force       = summa_spitflat_vec2_zero();
        b->torque      = 0.0;
        b->is_sleeping = false;
        b->sleep_timer = 0.0;
        if (b->type == SUMMA_SPITFLAT_BODY_STATIC) {
            b->linear_velocity  = summa_spitflat_vec2_zero();
            b->angular_velocity = 0.0;
        }
        return;
    }

    double mass = (b->custom_mass > 0.0) ? b->custom_mass : md.mass;
    if (mass <= SUMMA_SPITFLAT__EPS) {
        mass = 1.0;
    }
    b->mass     = mass;
    b->inv_mass = 1.0 / mass;

    double inertia = 0.0;
    if (b->custom_inertia > 0.0) {
        inertia = b->custom_inertia;
    } else if (md.mass > SUMMA_SPITFLAT__EPS) {
        inertia = md.inertia * (mass / md.mass);
    } else {
        inertia = 0.5 * mass;
    }

    if (b->fixed_rotation || inertia <= SUMMA_SPITFLAT__EPS) {
        b->inertia     = 0.0;
        b->inv_inertia = 0.0;
    } else {
        b->inertia     = inertia;
        b->inv_inertia = 1.0 / inertia;
    }
}

/* ── World Creation / Destruction / Config ───────────────────────────────── */

SummaSpitflatWorldConfig summa_spitflat_world_config_default(void) {
    return (SummaSpitflatWorldConfig){
        .gravity            = {.x = 0.0, .y = -9.81},
        .solver_iterations  = 10u,
        .substeps           = 1u,
        .allow_sleeping     = true,
        .sleep_linear_tol   = 0.05,
        .sleep_angular_tol  = 0.05,
        .sleep_time         = 0.5,
        .baumgarte_beta     = 0.2,
        .penetration_slop   = 0.005,
        .restitution_thresh = 1.0,
        .bvh_fat_margin     = 0.1,
    };
}

SummaSpitflatWorld* summa_spitflat_world_create(const SummaSpitflatWorldConfig* config) {
    SummaSpitflatWorld* w = (SummaSpitflatWorld*)calloc(1u, sizeof(SummaSpitflatWorld));
    if (!w) {
        return nullptr;
    }
    w->config = config ? *config : summa_spitflat_world_config_default();
    if (w->config.solver_iterations == 0u) {
        w->config.solver_iterations = 1u;
    }
    if (w->config.substeps == 0u) {
        w->config.substeps = 1u;
    }
    summa_spitflat__bvh_init(&w->bvh);
    return w;
}

void summa_spitflat_world_destroy(SummaSpitflatWorld* world) {
    if (!world) {
        return;
    }
    free(world->bodies);
    free(world->free_bodies);
    free(world->joints);
    free(world->free_joints);
    summa_spitflat__bvh_free(&world->bvh);
    free(world->pairs);
    free(world->prev_manifolds);
    free(world->curr_manifolds);
    free(world->step_prev_pairs);
    free(world->events);
    free(world->visited);
    free(world->queue);
    free(world->island);
    free(world->body_adj_head);
    free(world->body_adj_next);
    free(world->body_adj_to);
    free(world);
}

void summa_spitflat_world_set_gravity(SummaSpitflatWorld* world, SummaSpitflatVec2 gravity) {
    if (!world) {
        return;
    }
    world->config.gravity = gravity;
    for (uint32_t i = 0u; i < world->body_cap; i++) {
        if (world->bodies[i].alive) {
            summa_spitflat__body_wake(&world->bodies[i]);
        }
    }
}

SummaSpitflatVec2 summa_spitflat_world_get_gravity(const SummaSpitflatWorld* world) {
    return world ? world->config.gravity : summa_spitflat_vec2_zero();
}

uint32_t summa_spitflat_world_get_body_count(const SummaSpitflatWorld* world) {
    return world ? world->body_count : 0u;
}

uint32_t summa_spitflat_world_get_joint_count(const SummaSpitflatWorld* world) {
    return world ? world->joint_count : 0u;
}

/* ── Rigid Body API Implementation ───────────────────────────────────────── */

SummaSpitflatBodyDef summa_spitflat_body_def_default(void) {
    return (SummaSpitflatBodyDef){
        .type             = SUMMA_SPITFLAT_BODY_DYNAMIC,
        .shape            = summa_spitflat_shape_box(0.5, 0.5),
        .position         = {.x = 0.0, .y = 0.0},
        .angle            = 0.0,
        .linear_velocity  = {.x = 0.0, .y = 0.0},
        .angular_velocity = 0.0,
        .density          = 1.0,
        .mass             = 0.0,
        .inertia          = 0.0,
        .linear_damping   = 0.0,
        .angular_damping  = 0.0,
        .friction         = 0.5,
        .restitution      = 0.0,
        .gravity_scale    = 1.0,
        .category_bits    = SUMMA_SPITFLAT_DEFAULT_CATEGORY,
        .mask_bits        = SUMMA_SPITFLAT_DEFAULT_MASK,
        .fixed_rotation   = false,
        .is_sensor        = false,
        .can_sleep        = true,
        .start_sleeping   = false,
        .user_data        = nullptr,
    };
}

SummaSpitflatBodyId summa_spitflat_body_create(SummaSpitflatWorld* world, const SummaSpitflatBodyDef* def) {
    if (!world) {
        return summa_spitflat_body_id_null();
    }
    SummaSpitflatBodyDef cfg = def ? *def : summa_spitflat_body_def_default();

    uint32_t idx = SUMMA_SPITFLAT__NULL_IDX;
    if (world->free_body_count > 0u) {
        idx = world->free_bodies[--world->free_body_count];
    } else {
        if (world->body_cap == 0u || world->body_count >= world->body_cap) {
            uint32_t             new_cap = world->body_cap > 0u ? world->body_cap * 2u : 32u;
            SummaSpitflat__Body* next =
                (SummaSpitflat__Body*)summa_spitflat__realloc_array(world->bodies, new_cap, sizeof(*next));
            if (!next) {
                return summa_spitflat_body_id_null();
            }
            world->bodies = next;
            for (uint32_t i = world->body_cap; i < new_cap; i++) {
                world->bodies[i]            = (SummaSpitflat__Body){};
                world->bodies[i].generation = 1u;
                world->bodies[i].proxy_id   = SUMMA_SPITFLAT__NULL_IDX;
            }
            world->body_cap = new_cap;
        }
        for (uint32_t i = 0u; i < world->body_cap; i++) {
            if (!world->bodies[i].alive) {
                idx = i;
                break;
            }
        }
    }

    if (idx == SUMMA_SPITFLAT__NULL_IDX) {
        return summa_spitflat_body_id_null();
    }

    uint32_t gen = world->bodies[idx].generation;
    if (gen == 0u) {
        gen = 1u;
    }

    SummaSpitflat__Body* b = &world->bodies[idx];
    *b                     = (SummaSpitflat__Body){};
    b->alive               = true;
    b->generation          = gen;
    b->type                = cfg.type;
    b->shape               = cfg.shape;
    b->angle               = cfg.angle;
    b->xf                  = summa_spitflat_transform_make(cfg.position, cfg.angle);
    b->linear_velocity     = cfg.linear_velocity;
    b->angular_velocity    = cfg.angular_velocity;
    b->density             = cfg.density > 0.0 ? cfg.density : 1.0;
    b->custom_mass         = cfg.mass;
    b->custom_inertia      = cfg.inertia;
    b->linear_damping      = cfg.linear_damping > 0.0 ? cfg.linear_damping : 0.0;
    b->angular_damping     = cfg.angular_damping > 0.0 ? cfg.angular_damping : 0.0;
    b->friction            = cfg.friction >= 0.0 ? cfg.friction : 0.0;
    b->restitution         = summa_spitflat__clamp(cfg.restitution, 0.0, 1.0);
    b->gravity_scale       = cfg.gravity_scale;
    b->category_bits       = cfg.category_bits;
    b->mask_bits           = cfg.mask_bits;
    b->fixed_rotation      = cfg.fixed_rotation;
    b->is_sensor           = cfg.is_sensor;
    b->can_sleep           = cfg.can_sleep;
    b->is_sleeping         = (cfg.type == SUMMA_SPITFLAT_BODY_DYNAMIC && cfg.can_sleep && cfg.start_sleeping);
    b->user_data           = cfg.user_data;
    b->proxy_id            = SUMMA_SPITFLAT__NULL_IDX;

    summa_spitflat__body_update_mass(b);
    b->world_center = summa_spitflat_transform_point(b->xf, b->local_center);

    SummaSpitflatAabb tight = summa_spitflat_shape_compute_aabb(&b->shape, b->xf);
    b->proxy_id             = summa_spitflat__bvh_create_proxy(&world->bvh, tight, world->config.bvh_fat_margin, idx);
    world->body_count++;
    if (!b->is_sleeping) {
        summa_spitflat__wake_aabb_neighbors(world, tight, idx);
    }

    return (SummaSpitflatBodyId){.index = idx, .generation = gen};
}

static void summa_spitflat__scrub_body_from_caches(SummaSpitflatWorld* world, uint32_t body_idx) {
    uint32_t w = 0u;
    for (uint32_t i = 0u; i < world->prev_manifold_count; i++) {
        if (world->prev_manifolds[i].idx_a != body_idx && world->prev_manifolds[i].idx_b != body_idx) {
            world->prev_manifolds[w++] = world->prev_manifolds[i];
        }
    }
    world->prev_manifold_count = w;

    w = 0u;
    for (uint32_t i = 0u; i < world->curr_manifold_count; i++) {
        if (world->curr_manifolds[i].idx_a != body_idx && world->curr_manifolds[i].idx_b != body_idx) {
            world->curr_manifolds[w++] = world->curr_manifolds[i];
        }
    }
    world->curr_manifold_count = w;

    w = 0u;
    for (uint32_t i = 0u; i < world->step_prev_count; i++) {
        if (world->step_prev_pairs[i].body_a.index != body_idx && world->step_prev_pairs[i].body_b.index != body_idx) {
            world->step_prev_pairs[w++] = world->step_prev_pairs[i];
        }
    }
    world->step_prev_count = w;
}

void summa_spitflat_body_destroy(SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    uint32_t             idx = 0u;
    SummaSpitflat__Body* b   = summa_spitflat__get_body(world, id, &idx);
    if (!b) {
        return;
    }

    /* Wake all joints' partner bodies and destroy attached joints. */
    for (uint32_t j = 0u; j < world->joint_cap; j++) {
        if (world->joints[j].alive && (world->joints[j].idx_a == idx || world->joints[j].idx_b == idx)) {
            SummaSpitflatJointId jid = {.index = j, .generation = world->joints[j].generation};
            summa_spitflat_joint_destroy(world, jid);
        }
    }

    SummaSpitflatAabb tight = summa_spitflat_shape_compute_aabb(&b->shape, b->xf);
    summa_spitflat__wake_aabb_neighbors(world, tight, idx);
    summa_spitflat__bvh_destroy_proxy(&world->bvh, b->proxy_id);
    summa_spitflat__scrub_body_from_caches(world, idx);

    uint32_t next_gen = b->generation + 1u;
    if (next_gen == 0u) {
        next_gen = 1u;
    }
    *b            = (SummaSpitflat__Body){};
    b->alive      = false;
    b->generation = next_gen;
    b->proxy_id   = SUMMA_SPITFLAT__NULL_IDX;
    world->body_count--;

    if (world->free_body_count >= world->free_body_cap) {
        uint32_t  new_cap = world->free_body_cap > 0u ? world->free_body_cap * 2u : 32u;
        uint32_t* next    = (uint32_t*)summa_spitflat__realloc_array(world->free_bodies, new_cap, sizeof(*next));
        if (next) {
            world->free_bodies   = next;
            world->free_body_cap = new_cap;
        }
    }
    if (world->free_body_count < world->free_body_cap) {
        world->free_bodies[world->free_body_count++] = idx;
    }
}

bool summa_spitflat_body_is_valid(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    return summa_spitflat__get_body_const(world, id, nullptr) != nullptr;
}

SummaSpitflatBodyType summa_spitflat_body_get_type(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? b->type : SUMMA_SPITFLAT_BODY_STATIC;
}

void summa_spitflat_body_set_type(SummaSpitflatWorld* world, SummaSpitflatBodyId id, SummaSpitflatBodyType type) {
    uint32_t             idx = 0u;
    SummaSpitflat__Body* b   = summa_spitflat__get_body(world, id, &idx);
    if (!b || b->type == type) {
        return;
    }
    b->type = type;
    summa_spitflat__body_update_mass(b);
    b->world_center = summa_spitflat_transform_point(b->xf, b->local_center);
    if (type == SUMMA_SPITFLAT_BODY_DYNAMIC) {
        summa_spitflat__body_wake(b);
    }
    summa_spitflat__wake_aabb_neighbors(world, summa_spitflat_shape_compute_aabb(&b->shape, b->xf), idx);
}

SummaSpitflatTransform summa_spitflat_body_get_transform(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? b->xf : summa_spitflat_transform_identity();
}

void summa_spitflat_body_set_transform(SummaSpitflatWorld* world,
                                       SummaSpitflatBodyId id,
                                       SummaSpitflatVec2   position,
                                       double              angle) {
    uint32_t             idx = 0u;
    SummaSpitflat__Body* b   = summa_spitflat__get_body(world, id, &idx);
    if (!b) {
        return;
    }
    SummaSpitflatAabb old_aabb = summa_spitflat_shape_compute_aabb(&b->shape, b->xf);
    summa_spitflat__wake_aabb_neighbors(world, old_aabb, idx);

    SummaSpitflatVec2 disp = summa_spitflat_vec2_sub(position, b->xf.p);
    b->xf                  = summa_spitflat_transform_make(position, angle);
    b->angle               = angle;
    b->world_center        = summa_spitflat_transform_point(b->xf, b->local_center);
    summa_spitflat__body_wake(b);

    SummaSpitflatAabb new_aabb = summa_spitflat_shape_compute_aabb(&b->shape, b->xf);
    summa_spitflat__bvh_move_proxy(&world->bvh, b->proxy_id, new_aabb, disp, world->config.bvh_fat_margin);
    summa_spitflat__wake_aabb_neighbors(world, new_aabb, idx);
}

SummaSpitflatVec2 summa_spitflat_body_get_position(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? b->xf.p : summa_spitflat_vec2_zero();
}

SummaSpitflatVec2 summa_spitflat_body_get_world_center(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? b->world_center : summa_spitflat_vec2_zero();
}

double summa_spitflat_body_get_angle(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? b->angle : 0.0;
}

SummaSpitflatVec2 summa_spitflat_body_get_linear_velocity(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? b->linear_velocity : summa_spitflat_vec2_zero();
}

void summa_spitflat_body_set_linear_velocity(SummaSpitflatWorld* world,
                                             SummaSpitflatBodyId id,
                                             SummaSpitflatVec2   vel) {
    SummaSpitflat__Body* b = summa_spitflat__get_body(world, id, nullptr);
    if (!b || b->type == SUMMA_SPITFLAT_BODY_STATIC) {
        return;
    }
    b->linear_velocity = vel;
    if (summa_spitflat_vec2_len_sq(vel) > 0.0) {
        summa_spitflat__body_wake(b);
    }
}

double summa_spitflat_body_get_angular_velocity(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? b->angular_velocity : 0.0;
}

void summa_spitflat_body_set_angular_velocity(SummaSpitflatWorld* world, SummaSpitflatBodyId id, double omega) {
    SummaSpitflat__Body* b = summa_spitflat__get_body(world, id, nullptr);
    if (!b || b->type == SUMMA_SPITFLAT_BODY_STATIC) {
        return;
    }
    b->angular_velocity = omega;
    if (fabs(omega) > 0.0) {
        summa_spitflat__body_wake(b);
    }
}

double summa_spitflat_body_get_mass(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? b->mass : 0.0;
}

double summa_spitflat_body_get_inv_mass(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? b->inv_mass : 0.0;
}

double summa_spitflat_body_get_inertia(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? b->inertia : 0.0;
}

double summa_spitflat_body_get_inv_inertia(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? b->inv_inertia : 0.0;
}

double summa_spitflat_body_get_friction(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? b->friction : 0.0;
}

void summa_spitflat_body_set_friction(SummaSpitflatWorld* world, SummaSpitflatBodyId id, double friction) {
    SummaSpitflat__Body* b = summa_spitflat__get_body(world, id, nullptr);
    if (b) {
        b->friction = friction >= 0.0 ? friction : 0.0;
    }
}

double summa_spitflat_body_get_restitution(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? b->restitution : 0.0;
}

void summa_spitflat_body_set_restitution(SummaSpitflatWorld* world, SummaSpitflatBodyId id, double restitution) {
    SummaSpitflat__Body* b = summa_spitflat__get_body(world, id, nullptr);
    if (b) {
        b->restitution = summa_spitflat__clamp(restitution, 0.0, 1.0);
    }
}

double summa_spitflat_body_get_gravity_scale(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? b->gravity_scale : 0.0;
}

void summa_spitflat_body_set_gravity_scale(SummaSpitflatWorld* world, SummaSpitflatBodyId id, double scale) {
    SummaSpitflat__Body* b = summa_spitflat__get_body(world, id, nullptr);
    if (b) {
        b->gravity_scale = scale;
        summa_spitflat__body_wake(b);
    }
}

bool summa_spitflat_body_is_fixed_rotation(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? b->fixed_rotation : false;
}

void summa_spitflat_body_set_fixed_rotation(SummaSpitflatWorld* world, SummaSpitflatBodyId id, bool fixed) {
    SummaSpitflat__Body* b = summa_spitflat__get_body(world, id, nullptr);
    if (!b || b->fixed_rotation == fixed) {
        return;
    }
    b->fixed_rotation = fixed;
    if (fixed) {
        b->angular_velocity = 0.0;
    }
    summa_spitflat__body_update_mass(b);
    summa_spitflat__body_wake(b);
}

bool summa_spitflat_body_is_sensor(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? b->is_sensor : false;
}

void summa_spitflat_body_set_sensor(SummaSpitflatWorld* world, SummaSpitflatBodyId id, bool is_sensor) {
    SummaSpitflat__Body* b = summa_spitflat__get_body(world, id, nullptr);
    if (b) {
        b->is_sensor = is_sensor;
        summa_spitflat__body_wake(b);
    }
}

bool summa_spitflat_body_is_sleeping(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? b->is_sleeping : false;
}

void summa_spitflat_body_set_awake(SummaSpitflatWorld* world, SummaSpitflatBodyId id, bool awake) {
    SummaSpitflat__Body* b = summa_spitflat__get_body(world, id, nullptr);
    if (!b || b->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
        return;
    }
    if (awake) {
        b->is_sleeping = false;
        b->sleep_timer = 0.0;
    } else if (b->can_sleep) {
        b->is_sleeping      = true;
        b->sleep_timer      = world->config.sleep_time;
        b->linear_velocity  = summa_spitflat_vec2_zero();
        b->angular_velocity = 0.0;
        b->force            = summa_spitflat_vec2_zero();
        b->torque           = 0.0;
    }
}

void summa_spitflat_body_set_filter(SummaSpitflatWorld* world,
                                    SummaSpitflatBodyId id,
                                    uint32_t            category_bits,
                                    uint32_t            mask_bits) {
    SummaSpitflat__Body* b = summa_spitflat__get_body(world, id, nullptr);
    if (!b) {
        return;
    }
    b->category_bits = category_bits;
    b->mask_bits     = mask_bits;
    summa_spitflat__body_wake(b);
}

void* summa_spitflat_body_get_user_data(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? b->user_data : nullptr;
}

void summa_spitflat_body_set_user_data(SummaSpitflatWorld* world, SummaSpitflatBodyId id, void* user_data) {
    SummaSpitflat__Body* b = summa_spitflat__get_body(world, id, nullptr);
    if (b) {
        b->user_data = user_data;
    }
}

const SummaSpitflatShape* summa_spitflat_body_get_shape(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? &b->shape : nullptr;
}

void summa_spitflat_body_apply_force(SummaSpitflatWorld* world, SummaSpitflatBodyId id, SummaSpitflatVec2 force) {
    SummaSpitflat__Body* b = summa_spitflat__get_body(world, id, nullptr);
    if (!b || b->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
        return;
    }
    if (summa_spitflat_vec2_len_sq(force) > 0.0) {
        summa_spitflat__body_wake(b);
        b->force = summa_spitflat_vec2_add(b->force, force);
    }
}

void summa_spitflat_body_apply_force_at_point(SummaSpitflatWorld* world,
                                              SummaSpitflatBodyId id,
                                              SummaSpitflatVec2   force,
                                              SummaSpitflatVec2   world_point) {
    SummaSpitflat__Body* b = summa_spitflat__get_body(world, id, nullptr);
    if (!b || b->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
        return;
    }
    if (summa_spitflat_vec2_len_sq(force) > 0.0) {
        summa_spitflat__body_wake(b);
        b->force = summa_spitflat_vec2_add(b->force, force);
        b->torque += summa_spitflat_vec2_cross(summa_spitflat_vec2_sub(world_point, b->world_center), force);
    }
}

void summa_spitflat_body_apply_torque(SummaSpitflatWorld* world, SummaSpitflatBodyId id, double torque) {
    SummaSpitflat__Body* b = summa_spitflat__get_body(world, id, nullptr);
    if (!b || b->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
        return;
    }
    if (fabs(torque) > 0.0) {
        summa_spitflat__body_wake(b);
        b->torque += torque;
    }
}

void summa_spitflat_body_apply_linear_impulse(SummaSpitflatWorld* world,
                                              SummaSpitflatBodyId id,
                                              SummaSpitflatVec2   impulse) {
    SummaSpitflat__Body* b = summa_spitflat__get_body(world, id, nullptr);
    if (!b || b->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
        return;
    }
    if (summa_spitflat_vec2_len_sq(impulse) > 0.0) {
        summa_spitflat__body_wake(b);
        b->linear_velocity = summa_spitflat_vec2_mul_add(b->linear_velocity, b->inv_mass, impulse);
    }
}

void summa_spitflat_body_apply_angular_impulse(SummaSpitflatWorld* world, SummaSpitflatBodyId id, double impulse) {
    SummaSpitflat__Body* b = summa_spitflat__get_body(world, id, nullptr);
    if (!b || b->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
        return;
    }
    if (fabs(impulse) > 0.0) {
        summa_spitflat__body_wake(b);
        b->angular_velocity += b->inv_inertia * impulse;
    }
}

void summa_spitflat_body_apply_impulse_at_point(SummaSpitflatWorld* world,
                                                SummaSpitflatBodyId id,
                                                SummaSpitflatVec2   impulse,
                                                SummaSpitflatVec2   world_point) {
    SummaSpitflat__Body* b = summa_spitflat__get_body(world, id, nullptr);
    if (!b || b->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
        return;
    }
    if (summa_spitflat_vec2_len_sq(impulse) > 0.0) {
        summa_spitflat__body_wake(b);
        b->linear_velocity = summa_spitflat_vec2_mul_add(b->linear_velocity, b->inv_mass, impulse);
        b->angular_velocity +=
            b->inv_inertia * summa_spitflat_vec2_cross(summa_spitflat_vec2_sub(world_point, b->world_center), impulse);
    }
}

uint32_t summa_spitflat_body_get_world_vertices(const SummaSpitflatWorld* world,
                                                SummaSpitflatBodyId       id,
                                                SummaSpitflatVec2*        out_verts,
                                                uint32_t                  max_verts) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    if (!b || !out_verts || max_verts == 0u) {
        return 0u;
    }
    uint32_t written = 0u;
    switch (b->shape.type) {
    case SUMMA_SPITFLAT_SHAPE_BOX:
    case SUMMA_SPITFLAT_SHAPE_POLYGON:
        written = b->shape.data.polygon.count < max_verts ? b->shape.data.polygon.count : max_verts;
        for (uint32_t i = 0u; i < written; i++) {
            out_verts[i] = summa_spitflat_transform_point(b->xf, b->shape.data.polygon.vertices[i]);
        }
        break;
    case SUMMA_SPITFLAT_SHAPE_CAPSULE:
        if (max_verts >= 1u) {
            out_verts[written++] = summa_spitflat_transform_point(b->xf, b->shape.data.capsule.p1);
        }
        if (max_verts >= 2u) {
            out_verts[written++] = summa_spitflat_transform_point(b->xf, b->shape.data.capsule.p2);
        }
        break;
    case SUMMA_SPITFLAT_SHAPE_SEGMENT:
        if (max_verts >= 1u) {
            out_verts[written++] = summa_spitflat_transform_point(b->xf, b->shape.data.segment.p1);
        }
        if (max_verts >= 2u) {
            out_verts[written++] = summa_spitflat_transform_point(b->xf, b->shape.data.segment.p2);
        }
        break;
    case SUMMA_SPITFLAT_SHAPE_CIRCLE:
        out_verts[0] = summa_spitflat_transform_point(b->xf, b->shape.data.circle.center);
        written      = 1u;
        break;
    }
    return written;
}

SummaSpitflatAabb summa_spitflat_body_get_aabb(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    if (!b) {
        return (SummaSpitflatAabb){};
    }
    return summa_spitflat_shape_compute_aabb(&b->shape, b->xf);
}

/* ── Joints API & Solver Implementation ──────────────────────────────────── */

static bool summa_spitflat__solve_2x2(const double k[2][2], double bx, double by, double* out_x, double* out_y) {
    double det = k[0][0] * k[1][1] - k[0][1] * k[1][0];
    if (fabs(det) <= 1e-18) {
        return false;
    }
    double inv_det = 1.0 / det;
    *out_x         = inv_det * (k[1][1] * bx - k[0][1] * by);
    *out_y         = inv_det * (k[0][0] * by - k[1][0] * bx);
    return true;
}

static bool summa_spitflat__solve_3x3_sym(
    const double k[3][3], double b0, double b1, double b2, double* out0, double* out1, double* out2) {
    double c00 = k[1][1] * k[2][2] - k[1][2] * k[2][1];
    double c01 = -(k[1][0] * k[2][2] - k[1][2] * k[2][0]);
    double c02 = k[1][0] * k[2][1] - k[1][1] * k[2][0];
    double det = k[0][0] * c00 + k[0][1] * c01 + k[0][2] * c02;
    if (fabs(det) <= 1e-18) {
        return false;
    }
    double inv_det = 1.0 / det;
    double c11     = k[0][0] * k[2][2] - k[0][2] * k[2][0];
    double c12     = -(k[0][0] * k[2][1] - k[0][1] * k[2][0]);
    double c22     = k[0][0] * k[1][1] - k[0][1] * k[1][0];

    *out0 = inv_det * (c00 * b0 + c01 * b1 + c02 * b2);
    *out1 = inv_det * (c01 * b0 + c11 * b1 + c12 * b2);
    *out2 = inv_det * (c02 * b0 + c12 * b1 + c22 * b2);
    return true;
}

SummaSpitflatJointDef summa_spitflat_joint_def_revolute(SummaSpitflatBodyId body_a,
                                                        SummaSpitflatBodyId body_b,
                                                        SummaSpitflatVec2   world_anchor) {
    SummaSpitflatJointDef def       = {};
    def.type                        = SUMMA_SPITFLAT_JOINT_REVOLUTE;
    def.body_a                      = body_a;
    def.body_b                      = body_b;
    def.collide_connected           = false;
    def.as.revolute.local_anchor_a  = world_anchor;
    def.as.revolute.local_anchor_b  = world_anchor;
    def.as.revolute.reference_angle = NAN;
    return def;
}

SummaSpitflatJointDef summa_spitflat_joint_def_distance(SummaSpitflatBodyId body_a,
                                                        SummaSpitflatBodyId body_b,
                                                        SummaSpitflatVec2   world_anchor_a,
                                                        SummaSpitflatVec2   world_anchor_b) {
    SummaSpitflatJointDef def      = {};
    def.type                       = SUMMA_SPITFLAT_JOINT_DISTANCE;
    def.body_a                     = body_a;
    def.body_b                     = body_b;
    def.collide_connected          = false;
    def.as.distance.local_anchor_a = world_anchor_a;
    def.as.distance.local_anchor_b = world_anchor_b;
    def.as.distance.length         = -1.0;
    return def;
}

SummaSpitflatJointDef summa_spitflat_joint_def_spring(SummaSpitflatBodyId body_a,
                                                      SummaSpitflatBodyId body_b,
                                                      SummaSpitflatVec2   world_anchor_a,
                                                      SummaSpitflatVec2   world_anchor_b,
                                                      double              frequency_hz,
                                                      double              damping_ratio) {
    SummaSpitflatJointDef def    = {};
    def.type                     = SUMMA_SPITFLAT_JOINT_SPRING;
    def.body_a                   = body_a;
    def.body_b                   = body_b;
    def.collide_connected        = true;
    def.as.spring.local_anchor_a = world_anchor_a;
    def.as.spring.local_anchor_b = world_anchor_b;
    def.as.spring.rest_length    = -1.0;
    def.as.spring.frequency_hz   = frequency_hz;
    def.as.spring.damping_ratio  = damping_ratio;
    return def;
}

SummaSpitflatJointDef
summa_spitflat_joint_def_weld(SummaSpitflatBodyId body_a, SummaSpitflatBodyId body_b, SummaSpitflatVec2 world_anchor) {
    SummaSpitflatJointDef def   = {};
    def.type                    = SUMMA_SPITFLAT_JOINT_WELD;
    def.body_a                  = body_a;
    def.body_b                  = body_b;
    def.collide_connected       = false;
    def.as.weld.local_anchor_a  = world_anchor;
    def.as.weld.local_anchor_b  = world_anchor;
    def.as.weld.reference_angle = NAN;
    return def;
}

SummaSpitflatJointDef summa_spitflat_joint_def_mouse(SummaSpitflatBodyId body,
                                                     SummaSpitflatVec2   world_target,
                                                     double              max_force,
                                                     double              frequency_hz,
                                                     double              damping_ratio) {
    SummaSpitflatJointDef def  = {};
    def.type                   = SUMMA_SPITFLAT_JOINT_MOUSE;
    def.body_a                 = body;
    def.body_b                 = body;
    def.collide_connected      = true;
    def.as.mouse.target        = world_target;
    def.as.mouse.local_anchor  = summa_spitflat_vec2(NAN, NAN);
    def.as.mouse.max_force     = max_force;
    def.as.mouse.frequency_hz  = frequency_hz;
    def.as.mouse.damping_ratio = damping_ratio;
    return def;
}

SummaSpitflatJointId summa_spitflat_joint_create(SummaSpitflatWorld* world, const SummaSpitflatJointDef* def) {
    if (!world || !def) {
        return summa_spitflat_joint_id_null();
    }

    uint32_t             idx_a = 0u;
    uint32_t             idx_b = 0u;
    SummaSpitflat__Body* ba    = summa_spitflat__get_body(world, def->body_a, &idx_a);
    SummaSpitflat__Body* bb    = summa_spitflat__get_body(world, def->body_b, &idx_b);
    if (!ba || !bb) {
        return summa_spitflat_joint_id_null();
    }
    if (def->type != SUMMA_SPITFLAT_JOINT_MOUSE && idx_a == idx_b) {
        return summa_spitflat_joint_id_null();
    }

    uint32_t jidx = SUMMA_SPITFLAT__NULL_IDX;
    if (world->free_joint_count > 0u) {
        jidx = world->free_joints[--world->free_joint_count];
    } else {
        if (world->joint_cap == 0u || world->joint_count >= world->joint_cap) {
            uint32_t              new_cap = world->joint_cap > 0u ? world->joint_cap * 2u : 16u;
            SummaSpitflat__Joint* next =
                (SummaSpitflat__Joint*)summa_spitflat__realloc_array(world->joints, new_cap, sizeof(*next));
            if (!next) {
                return summa_spitflat_joint_id_null();
            }
            world->joints = next;
            for (uint32_t i = world->joint_cap; i < new_cap; i++) {
                world->joints[i]            = (SummaSpitflat__Joint){};
                world->joints[i].generation = 1u;
            }
            world->joint_cap = new_cap;
        }
        for (uint32_t i = 0u; i < world->joint_cap; i++) {
            if (!world->joints[i].alive) {
                jidx = i;
                break;
            }
        }
    }

    if (jidx == SUMMA_SPITFLAT__NULL_IDX) {
        return summa_spitflat_joint_id_null();
    }

    uint32_t gen = world->joints[jidx].generation;
    if (gen == 0u) {
        gen = 1u;
    }

    SummaSpitflat__Joint* j = &world->joints[jidx];
    *j                      = (SummaSpitflat__Joint){};
    j->alive                = true;
    j->generation           = gen;
    j->def                  = *def;
    j->idx_a                = idx_a;
    j->idx_b                = idx_b;

    /* Convert world-space convenience anchors into body-local anchors (from body origin xf). */
    switch (def->type) {
    case SUMMA_SPITFLAT_JOINT_REVOLUTE:
        j->def.as.revolute.local_anchor_a =
            summa_spitflat_transform_inv_point(ba->xf, def->as.revolute.local_anchor_a);
        j->def.as.revolute.local_anchor_b =
            summa_spitflat_transform_inv_point(bb->xf, def->as.revolute.local_anchor_b);
        if (isnan(def->as.revolute.reference_angle)) {
            j->def.as.revolute.reference_angle = bb->angle - ba->angle;
        }
        break;
    case SUMMA_SPITFLAT_JOINT_DISTANCE:
        j->def.as.distance.local_anchor_a =
            summa_spitflat_transform_inv_point(ba->xf, def->as.distance.local_anchor_a);
        j->def.as.distance.local_anchor_b =
            summa_spitflat_transform_inv_point(bb->xf, def->as.distance.local_anchor_b);
        if (def->as.distance.length < 0.0) {
            j->def.as.distance.length =
                summa_spitflat_vec2_dist(def->as.distance.local_anchor_a, def->as.distance.local_anchor_b);
        }
        break;
    case SUMMA_SPITFLAT_JOINT_SPRING:
        j->def.as.spring.local_anchor_a = summa_spitflat_transform_inv_point(ba->xf, def->as.spring.local_anchor_a);
        j->def.as.spring.local_anchor_b = summa_spitflat_transform_inv_point(bb->xf, def->as.spring.local_anchor_b);
        if (def->as.spring.rest_length < 0.0) {
            j->def.as.spring.rest_length =
                summa_spitflat_vec2_dist(def->as.spring.local_anchor_a, def->as.spring.local_anchor_b);
        }
        break;
    case SUMMA_SPITFLAT_JOINT_WELD:
        j->def.as.weld.local_anchor_a = summa_spitflat_transform_inv_point(ba->xf, def->as.weld.local_anchor_a);
        j->def.as.weld.local_anchor_b = summa_spitflat_transform_inv_point(bb->xf, def->as.weld.local_anchor_b);
        if (isnan(def->as.weld.reference_angle)) {
            j->def.as.weld.reference_angle = bb->angle - ba->angle;
        }
        break;
    case SUMMA_SPITFLAT_JOINT_MOUSE:
        j->def.as.mouse.local_anchor = isnan(def->as.mouse.local_anchor.x)
                                           ? bb->local_center
                                           : summa_spitflat_transform_inv_point(bb->xf, def->as.mouse.local_anchor);
        break;
    }

    summa_spitflat__body_wake(ba);
    summa_spitflat__body_wake(bb);
    world->joint_count++;
    return (SummaSpitflatJointId){.index = jidx, .generation = gen};
}

void summa_spitflat_joint_destroy(SummaSpitflatWorld* world, SummaSpitflatJointId id) {
    uint32_t              jidx = 0u;
    SummaSpitflat__Joint* j    = summa_spitflat__get_joint(world, id, &jidx);
    if (!j) {
        return;
    }

    if (j->idx_a < world->body_cap) {
        summa_spitflat__body_wake(&world->bodies[j->idx_a]);
    }
    if (j->idx_b < world->body_cap) {
        summa_spitflat__body_wake(&world->bodies[j->idx_b]);
    }

    uint32_t next_gen = j->generation + 1u;
    if (next_gen == 0u) {
        next_gen = 1u;
    }
    *j            = (SummaSpitflat__Joint){};
    j->alive      = false;
    j->generation = next_gen;
    world->joint_count--;

    if (world->free_joint_count >= world->free_joint_cap) {
        uint32_t  new_cap = world->free_joint_cap > 0u ? world->free_joint_cap * 2u : 16u;
        uint32_t* next    = (uint32_t*)summa_spitflat__realloc_array(world->free_joints, new_cap, sizeof(*next));
        if (next) {
            world->free_joints    = next;
            world->free_joint_cap = new_cap;
        }
    }
    if (world->free_joint_count < world->free_joint_cap) {
        world->free_joints[world->free_joint_count++] = jidx;
    }
}

bool summa_spitflat_joint_is_valid(const SummaSpitflatWorld* world, SummaSpitflatJointId id) {
    return summa_spitflat__get_joint_const(world, id, nullptr) != nullptr;
}

void summa_spitflat_joint_set_target(SummaSpitflatWorld* world, SummaSpitflatJointId id, SummaSpitflatVec2 target) {
    SummaSpitflat__Joint* j = summa_spitflat__get_joint(world, id, nullptr);
    if (!j || j->def.type != SUMMA_SPITFLAT_JOINT_MOUSE) {
        return;
    }
    j->def.as.mouse.target = target;
    if (j->idx_b < world->body_cap) {
        summa_spitflat__body_wake(&world->bodies[j->idx_b]);
    }
}

SummaSpitflatVec2 summa_spitflat_joint_get_target(const SummaSpitflatWorld* world, SummaSpitflatJointId id) {
    const SummaSpitflat__Joint* j = summa_spitflat__get_joint_const(world, id, nullptr);
    if (!j || j->def.type != SUMMA_SPITFLAT_JOINT_MOUSE) {
        return summa_spitflat_vec2_zero();
    }
    return j->def.as.mouse.target;
}

void summa_spitflat_joint_set_motor(SummaSpitflatWorld*  world,
                                    SummaSpitflatJointId id,
                                    bool                 enable_motor,
                                    double               motor_speed,
                                    double               max_motor_torque) {
    SummaSpitflat__Joint* j = summa_spitflat__get_joint(world, id, nullptr);
    if (!j || j->def.type != SUMMA_SPITFLAT_JOINT_REVOLUTE) {
        return;
    }
    j->def.as.revolute.enable_motor     = enable_motor;
    j->def.as.revolute.motor_speed      = motor_speed;
    j->def.as.revolute.max_motor_torque = max_motor_torque;
    if (j->idx_a < world->body_cap) {
        summa_spitflat__body_wake(&world->bodies[j->idx_a]);
    }
    if (j->idx_b < world->body_cap) {
        summa_spitflat__body_wake(&world->bodies[j->idx_b]);
    }
}

void summa_spitflat_joint_set_limits(
    SummaSpitflatWorld* world, SummaSpitflatJointId id, bool enable_limit, double lower_angle, double upper_angle) {
    SummaSpitflat__Joint* j = summa_spitflat__get_joint(world, id, nullptr);
    if (!j || j->def.type != SUMMA_SPITFLAT_JOINT_REVOLUTE) {
        return;
    }
    j->def.as.revolute.enable_limit = enable_limit;
    j->def.as.revolute.lower_angle  = lower_angle <= upper_angle ? lower_angle : upper_angle;
    j->def.as.revolute.upper_angle  = lower_angle <= upper_angle ? upper_angle : lower_angle;
    if (j->idx_a < world->body_cap) {
        summa_spitflat__body_wake(&world->bodies[j->idx_a]);
    }
    if (j->idx_b < world->body_cap) {
        summa_spitflat__body_wake(&world->bodies[j->idx_b]);
    }
}

double summa_spitflat_joint_get_revolute_angle(const SummaSpitflatWorld* world, SummaSpitflatJointId id) {
    const SummaSpitflat__Joint* j = summa_spitflat__get_joint_const(world, id, nullptr);
    if (!j || j->def.type != SUMMA_SPITFLAT_JOINT_REVOLUTE) {
        return 0.0;
    }
    return world->bodies[j->idx_b].angle - world->bodies[j->idx_a].angle - j->def.as.revolute.reference_angle;
}

static void summa_spitflat__joint_prestep_revolute(SummaSpitflatWorld*   world,
                                                   SummaSpitflat__Joint* j,
                                                   SummaSpitflat__Body*  a,
                                                   SummaSpitflat__Body*  b) {
    SummaSpitflat__RevoluteSolver* s  = &j->solver.revolute;
    double                         mA = a->inv_mass;
    double                         iA = a->inv_inertia;
    double                         mB = b->inv_mass;
    double                         iB = b->inv_inertia;

    s->r_a =
        summa_spitflat_rot_vec(a->xf.q, summa_spitflat_vec2_sub(j->def.as.revolute.local_anchor_a, a->local_center));
    s->r_b =
        summa_spitflat_rot_vec(b->xf.q, summa_spitflat_vec2_sub(j->def.as.revolute.local_anchor_b, b->local_center));
    s->k[0][0]       = mA + mB + s->r_a.y * s->r_a.y * iA + s->r_b.y * s->r_b.y * iB;
    s->k[0][1]       = -s->r_a.x * s->r_a.y * iA - s->r_b.x * s->r_b.y * iB;
    s->k[1][0]       = s->k[0][1];
    s->k[1][1]       = mA + mB + s->r_a.x * s->r_a.x * iA + s->r_b.x * s->r_b.x * iB;
    double axial_inv = iA + iB;
    s->motor_mass    = axial_inv > 1e-18 ? 1.0 / axial_inv : 0.0;
    s->angle         = b->angle - a->angle - j->def.as.revolute.reference_angle;

    int prev_state = s->limit_state;
    s->limit_state = 0;
    if (j->def.as.revolute.enable_limit && axial_inv > 1e-18) {
        if (fabs(j->def.as.revolute.upper_angle - j->def.as.revolute.lower_angle) < 1e-4) {
            if (prev_state != 3) {
                s->lower_impulse = 0.0;
            }
            s->limit_state = 3;
        } else if (s->angle <= j->def.as.revolute.lower_angle) {
            if (prev_state != 1) {
                s->lower_impulse = 0.0;
            }
            s->limit_state = 1;
        } else if (s->angle >= j->def.as.revolute.upper_angle) {
            if (prev_state != 2) {
                s->upper_impulse = 0.0;
            }
            s->limit_state = 2;
        } else {
            s->lower_impulse = 0.0;
            s->upper_impulse = 0.0;
        }
    } else {
        s->lower_impulse = 0.0;
        s->upper_impulse = 0.0;
    }
    if (!j->def.as.revolute.enable_motor) {
        s->motor_impulse = 0.0;
    }

    SummaSpitflatVec2 p     = {s->impulse_x, s->impulse_y};
    double            axial = s->motor_impulse + s->lower_impulse - s->upper_impulse;
    a->linear_velocity      = summa_spitflat_vec2_mul_add(a->linear_velocity, -mA, p);
    a->angular_velocity -= iA * (summa_spitflat_vec2_cross(s->r_a, p) + axial);
    b->linear_velocity = summa_spitflat_vec2_mul_add(b->linear_velocity, mB, p);
    b->angular_velocity += iB * (summa_spitflat_vec2_cross(s->r_b, p) + axial);
    (void)world;
}

static void summa_spitflat__joint_prestep_distance(
    SummaSpitflatWorld* world, SummaSpitflat__Joint* j, SummaSpitflat__Body* a, SummaSpitflat__Body* b, double dt) {
    SummaSpitflat__DistanceSolver* s  = &j->solver.distance;
    double                         mA = a->inv_mass;
    double                         iA = a->inv_inertia;
    double                         mB = b->inv_mass;
    double                         iB = b->inv_inertia;

    s->r_a =
        summa_spitflat_rot_vec(a->xf.q, summa_spitflat_vec2_sub(j->def.as.distance.local_anchor_a, a->local_center));
    s->r_b =
        summa_spitflat_rot_vec(b->xf.q, summa_spitflat_vec2_sub(j->def.as.distance.local_anchor_b, b->local_center));
    SummaSpitflatVec2 d   = summa_spitflat_vec2_sub(summa_spitflat_vec2_add(b->world_center, s->r_b),
                                                    summa_spitflat_vec2_add(a->world_center, s->r_a));
    double            len = summa_spitflat_vec2_len(d);
    s->u                  = len > 1e-9 ? summa_spitflat_vec2_scale(d, 1.0 / len) : summa_spitflat_vec2(1.0, 0.0);
    double cr_a           = summa_spitflat_vec2_cross(s->r_a, s->u);
    double cr_b           = summa_spitflat_vec2_cross(s->r_b, s->u);
    double inv_eff        = mA + mB + iA * cr_a * cr_a + iB * cr_b * cr_b;
    s->mass               = inv_eff > 1e-18 ? 1.0 / inv_eff : 0.0;
    s->bias               = (world->config.baumgarte_beta / dt) * (len - j->def.as.distance.length);
    SummaSpitflatVec2 p   = summa_spitflat_vec2_scale(s->u, s->impulse);
    a->linear_velocity    = summa_spitflat_vec2_mul_add(a->linear_velocity, -mA, p);
    a->angular_velocity -= iA * summa_spitflat_vec2_cross(s->r_a, p);
    b->linear_velocity = summa_spitflat_vec2_mul_add(b->linear_velocity, mB, p);
    b->angular_velocity += iB * summa_spitflat_vec2_cross(s->r_b, p);
}

static void summa_spitflat__joint_prestep_spring(SummaSpitflat__Joint* j,
                                                 SummaSpitflat__Body*  a,
                                                 SummaSpitflat__Body*  b,
                                                 double                dt) {
    SummaSpitflat__SpringSolver* s  = &j->solver.spring;
    double                       mA = a->inv_mass;
    double                       iA = a->inv_inertia;
    double                       mB = b->inv_mass;
    double                       iB = b->inv_inertia;

    s->r_a =
        summa_spitflat_rot_vec(a->xf.q, summa_spitflat_vec2_sub(j->def.as.spring.local_anchor_a, a->local_center));
    s->r_b =
        summa_spitflat_rot_vec(b->xf.q, summa_spitflat_vec2_sub(j->def.as.spring.local_anchor_b, b->local_center));
    SummaSpitflatVec2 d   = summa_spitflat_vec2_sub(summa_spitflat_vec2_add(b->world_center, s->r_b),
                                                    summa_spitflat_vec2_add(a->world_center, s->r_a));
    double            len = summa_spitflat_vec2_len(d);
    s->u                  = len > 1e-9 ? summa_spitflat_vec2_scale(d, 1.0 / len) : summa_spitflat_vec2(0.0, 1.0);
    double cr_a           = summa_spitflat_vec2_cross(s->r_a, s->u);
    double cr_b           = summa_spitflat_vec2_cross(s->r_b, s->u);
    double inv_eff        = mA + mB + iA * cr_a * cr_a + iB * cr_b * cr_b;
    double eff_mass       = inv_eff > 1e-18 ? 1.0 / inv_eff : 0.0;
    double k_stiff        = j->def.as.spring.stiffness;
    double c_damp         = j->def.as.spring.damping;
    if (j->def.as.spring.frequency_hz > 0.0 && eff_mass > 0.0) {
        double omega = SUMMA_SPITFLAT_TWO_PI * j->def.as.spring.frequency_hz;
        k_stiff      = eff_mass * omega * omega;
        c_damp       = 2.0 * eff_mass * j->def.as.spring.damping_ratio * omega;
    }
    double denom = dt * (c_damp + dt * k_stiff);
    if (denom > 1e-18) {
        s->gamma       = 1.0 / denom;
        s->bias        = dt * k_stiff * s->gamma * (len - j->def.as.spring.rest_length);
        double tot_inv = inv_eff + s->gamma;
        s->mass        = tot_inv > 1e-18 ? 1.0 / tot_inv : 0.0;
    } else {
        s->gamma   = 0.0;
        s->bias    = 0.0;
        s->mass    = 0.0;
        s->impulse = 0.0;
    }
    SummaSpitflatVec2 p = summa_spitflat_vec2_scale(s->u, s->impulse);
    a->linear_velocity  = summa_spitflat_vec2_mul_add(a->linear_velocity, -mA, p);
    a->angular_velocity -= iA * summa_spitflat_vec2_cross(s->r_a, p);
    b->linear_velocity = summa_spitflat_vec2_mul_add(b->linear_velocity, mB, p);
    b->angular_velocity += iB * summa_spitflat_vec2_cross(s->r_b, p);
}

static void summa_spitflat__joint_prestep_weld(
    SummaSpitflatWorld* world, SummaSpitflat__Joint* j, SummaSpitflat__Body* a, SummaSpitflat__Body* b, double dt) {
    SummaSpitflat__WeldSolver* s  = &j->solver.weld;
    double                     mA = a->inv_mass;
    double                     iA = a->inv_inertia;
    double                     mB = b->inv_mass;
    double                     iB = b->inv_inertia;

    s->r_a = summa_spitflat_rot_vec(a->xf.q, summa_spitflat_vec2_sub(j->def.as.weld.local_anchor_a, a->local_center));
    s->r_b = summa_spitflat_rot_vec(b->xf.q, summa_spitflat_vec2_sub(j->def.as.weld.local_anchor_b, b->local_center));
    s->k[0][0] = mA + mB + s->r_a.y * s->r_a.y * iA + s->r_b.y * s->r_b.y * iB;
    s->k[0][1] = -s->r_a.x * s->r_a.y * iA - s->r_b.x * s->r_b.y * iB;
    s->k[0][2] = -s->r_a.y * iA - s->r_b.y * iB;
    s->k[1][0] = s->k[0][1];
    s->k[1][1] = mA + mB + s->r_a.x * s->r_a.x * iA + s->r_b.x * s->r_b.x * iB;
    s->k[1][2] = s->r_a.x * iA + s->r_b.x * iB;
    s->k[2][0] = s->k[0][2];
    s->k[2][1] = s->k[1][2];
    s->k[2][2] = iA + iB;

    SummaSpitflatVec2 err_v = summa_spitflat_vec2_sub(summa_spitflat_vec2_add(b->world_center, s->r_b),
                                                      summa_spitflat_vec2_add(a->world_center, s->r_a));
    double            err_w = b->angle - a->angle - j->def.as.weld.reference_angle;
    s->bias_x               = (world->config.baumgarte_beta / dt) * err_v.x;
    s->bias_y               = (world->config.baumgarte_beta / dt) * err_v.y;
    s->gamma                = 0.0;
    s->bias_w               = (world->config.baumgarte_beta / dt) * err_w;

    if (j->def.as.weld.frequency_hz > 0.0 && (iA + iB) > 1e-18) {
        double m_ang = 1.0 / (iA + iB);
        double omega = SUMMA_SPITFLAT_TWO_PI * j->def.as.weld.frequency_hz;
        double k_ang = m_ang * omega * omega;
        double c_ang = 2.0 * m_ang * j->def.as.weld.damping_ratio * omega;
        double denom = dt * (c_ang + dt * k_ang);
        s->gamma     = denom > 1e-18 ? 1.0 / denom : 0.0;
        s->bias_w    = dt * k_ang * s->gamma * err_w;
        s->k[2][2] += s->gamma;
    }

    SummaSpitflatVec2 p = {s->impulse_x, s->impulse_y};
    a->linear_velocity  = summa_spitflat_vec2_mul_add(a->linear_velocity, -mA, p);
    a->angular_velocity -= iA * (summa_spitflat_vec2_cross(s->r_a, p) + s->impulse_w);
    b->linear_velocity = summa_spitflat_vec2_mul_add(b->linear_velocity, mB, p);
    b->angular_velocity += iB * (summa_spitflat_vec2_cross(s->r_b, p) + s->impulse_w);
}

static void summa_spitflat__joint_prestep_mouse(SummaSpitflat__Joint* j, SummaSpitflat__Body* b, double dt) {
    SummaSpitflat__MouseSolver* s = &j->solver.mouse;
    if (b->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
        j->active_solver = false;
        return;
    }
    double mB = b->inv_mass;
    double iB = b->inv_inertia;
    s->r_b = summa_spitflat_rot_vec(b->xf.q, summa_spitflat_vec2_sub(j->def.as.mouse.local_anchor, b->local_center));
    double omega  = SUMMA_SPITFLAT_TWO_PI * j->def.as.mouse.frequency_hz;
    double k_st   = b->mass * omega * omega;
    double c_damp = 2.0 * b->mass * j->def.as.mouse.damping_ratio * omega;
    double denom  = dt * (c_damp + dt * k_st);
    s->gamma      = denom > 1e-18 ? 1.0 / denom : 0.0;
    SummaSpitflatVec2 c_err =
        summa_spitflat_vec2_sub(summa_spitflat_vec2_add(b->world_center, s->r_b), j->def.as.mouse.target);
    s->bias            = summa_spitflat_vec2_scale(c_err, dt * k_st * s->gamma);
    s->max_impulse     = j->def.as.mouse.max_force * dt;
    s->k[0][0]         = mB + s->r_b.y * s->r_b.y * iB + s->gamma;
    s->k[0][1]         = -s->r_b.x * s->r_b.y * iB;
    s->k[1][0]         = s->k[0][1];
    s->k[1][1]         = mB + s->r_b.x * s->r_b.x * iB + s->gamma;
    b->linear_velocity = summa_spitflat_vec2_mul_add(b->linear_velocity, mB, s->impulse);
    b->angular_velocity += iB * summa_spitflat_vec2_cross(s->r_b, s->impulse);
}

static void summa_spitflat__joint_prestep(SummaSpitflatWorld* world, SummaSpitflat__Joint* j, double dt) {
    SummaSpitflat__Body* a = &world->bodies[j->idx_a];
    SummaSpitflat__Body* b = &world->bodies[j->idx_b];

    j->active_solver = (b->type == SUMMA_SPITFLAT_BODY_DYNAMIC && !b->is_sleeping) ||
                       (a->type == SUMMA_SPITFLAT_BODY_DYNAMIC && !a->is_sleeping);
    if (!j->active_solver) {
        return;
    }

    switch (j->def.type) {
    case SUMMA_SPITFLAT_JOINT_REVOLUTE:
        summa_spitflat__joint_prestep_revolute(world, j, a, b);
        break;
    case SUMMA_SPITFLAT_JOINT_DISTANCE:
        summa_spitflat__joint_prestep_distance(world, j, a, b, dt);
        break;
    case SUMMA_SPITFLAT_JOINT_SPRING:
        summa_spitflat__joint_prestep_spring(j, a, b, dt);
        break;
    case SUMMA_SPITFLAT_JOINT_WELD:
        summa_spitflat__joint_prestep_weld(world, j, a, b, dt);
        break;
    case SUMMA_SPITFLAT_JOINT_MOUSE:
        summa_spitflat__joint_prestep_mouse(j, b, dt);
        break;
    }
}

static void summa_spitflat__joint_solve_revolute(
    SummaSpitflatWorld* world, SummaSpitflat__Joint* j, SummaSpitflat__Body* a, SummaSpitflat__Body* b, double dt) {
    SummaSpitflat__RevoluteSolver* s  = &j->solver.revolute;
    double                         mA = a->inv_mass;
    double                         iA = a->inv_inertia;
    double                         mB = b->inv_mass;
    double                         iB = b->inv_inertia;

    if (j->def.as.revolute.enable_motor && s->limit_state != 3 && s->motor_mass > 0.0) {
        double cdot      = b->angular_velocity - a->angular_velocity - j->def.as.revolute.motor_speed;
        double imp       = -s->motor_mass * cdot;
        double old_imp   = s->motor_impulse;
        double max_imp   = j->def.as.revolute.max_motor_torque * dt;
        s->motor_impulse = summa_spitflat__clamp(s->motor_impulse + imp, -max_imp, max_imp);
        double d_imp     = s->motor_impulse - old_imp;
        a->angular_velocity -= iA * d_imp;
        b->angular_velocity += iB * d_imp;
    }
    if (j->def.as.revolute.enable_limit && s->limit_state != 0 && s->motor_mass > 0.0) {
        double beta_lim = world->config.baumgarte_beta / dt;
        if (s->limit_state == 3) {
            double err  = s->angle - j->def.as.revolute.lower_angle;
            double cdot = b->angular_velocity - a->angular_velocity + beta_lim * err;
            double imp  = -s->motor_mass * cdot;
            s->lower_impulse += imp;
            a->angular_velocity -= iA * imp;
            b->angular_velocity += iB * imp;
        } else if (s->limit_state == 1) {
            double err       = s->angle - j->def.as.revolute.lower_angle;
            double cdot      = b->angular_velocity - a->angular_velocity + beta_lim * err;
            double imp       = -s->motor_mass * cdot;
            double old_imp   = s->lower_impulse;
            s->lower_impulse = summa_spitflat__max(s->lower_impulse + imp, 0.0);
            double d_imp     = s->lower_impulse - old_imp;
            a->angular_velocity -= iA * d_imp;
            b->angular_velocity += iB * d_imp;
        } else if (s->limit_state == 2) {
            double err       = j->def.as.revolute.upper_angle - s->angle;
            double cdot      = (a->angular_velocity - b->angular_velocity) + beta_lim * err;
            double imp       = -s->motor_mass * cdot;
            double old_imp   = s->upper_impulse;
            s->upper_impulse = summa_spitflat__max(s->upper_impulse + imp, 0.0);
            double d_imp     = s->upper_impulse - old_imp;
            a->angular_velocity += iA * d_imp;
            b->angular_velocity -= iB * d_imp;
        }
    }

    SummaSpitflatVec2 err_p = summa_spitflat_vec2_sub(summa_spitflat_vec2_add(b->world_center, s->r_b),
                                                      summa_spitflat_vec2_add(a->world_center, s->r_a));
    SummaSpitflatVec2 v_a =
        summa_spitflat_vec2_add(a->linear_velocity, summa_spitflat_vec2_cross_sv(a->angular_velocity, s->r_a));
    SummaSpitflatVec2 v_b =
        summa_spitflat_vec2_add(b->linear_velocity, summa_spitflat_vec2_cross_sv(b->angular_velocity, s->r_b));
    SummaSpitflatVec2 cdot = summa_spitflat_vec2_add(
        summa_spitflat_vec2_sub(v_b, v_a), summa_spitflat_vec2_scale(err_p, world->config.baumgarte_beta / dt));
    double dx = 0.0;
    double dy = 0.0;
    if (summa_spitflat__solve_2x2(s->k, -cdot.x, -cdot.y, &dx, &dy)) {
        s->impulse_x += dx;
        s->impulse_y += dy;
        SummaSpitflatVec2 p = {dx, dy};
        a->linear_velocity  = summa_spitflat_vec2_mul_add(a->linear_velocity, -mA, p);
        a->angular_velocity -= iA * summa_spitflat_vec2_cross(s->r_a, p);
        b->linear_velocity = summa_spitflat_vec2_mul_add(b->linear_velocity, mB, p);
        b->angular_velocity += iB * summa_spitflat_vec2_cross(s->r_b, p);
    }
}

static void
summa_spitflat__joint_solve_distance(SummaSpitflat__Joint* j, SummaSpitflat__Body* a, SummaSpitflat__Body* b) {
    SummaSpitflat__DistanceSolver* s = &j->solver.distance;
    SummaSpitflatVec2              v_a =
        summa_spitflat_vec2_add(a->linear_velocity, summa_spitflat_vec2_cross_sv(a->angular_velocity, s->r_a));
    SummaSpitflatVec2 v_b =
        summa_spitflat_vec2_add(b->linear_velocity, summa_spitflat_vec2_cross_sv(b->angular_velocity, s->r_b));
    double cdot = summa_spitflat_vec2_dot(s->u, summa_spitflat_vec2_sub(v_b, v_a)) + s->bias;
    double imp  = -s->mass * cdot;
    s->impulse += imp;
    SummaSpitflatVec2 p = summa_spitflat_vec2_scale(s->u, imp);
    a->linear_velocity  = summa_spitflat_vec2_mul_add(a->linear_velocity, -a->inv_mass, p);
    a->angular_velocity -= a->inv_inertia * summa_spitflat_vec2_cross(s->r_a, p);
    b->linear_velocity = summa_spitflat_vec2_mul_add(b->linear_velocity, b->inv_mass, p);
    b->angular_velocity += b->inv_inertia * summa_spitflat_vec2_cross(s->r_b, p);
}

static void
summa_spitflat__joint_solve_spring(SummaSpitflat__Joint* j, SummaSpitflat__Body* a, SummaSpitflat__Body* b) {
    SummaSpitflat__SpringSolver* s = &j->solver.spring;
    SummaSpitflatVec2            v_a =
        summa_spitflat_vec2_add(a->linear_velocity, summa_spitflat_vec2_cross_sv(a->angular_velocity, s->r_a));
    SummaSpitflatVec2 v_b =
        summa_spitflat_vec2_add(b->linear_velocity, summa_spitflat_vec2_cross_sv(b->angular_velocity, s->r_b));
    double cdot = summa_spitflat_vec2_dot(s->u, summa_spitflat_vec2_sub(v_b, v_a));
    double imp  = -s->mass * (cdot + s->bias + s->gamma * s->impulse);
    s->impulse += imp;
    SummaSpitflatVec2 p = summa_spitflat_vec2_scale(s->u, imp);
    a->linear_velocity  = summa_spitflat_vec2_mul_add(a->linear_velocity, -a->inv_mass, p);
    a->angular_velocity -= a->inv_inertia * summa_spitflat_vec2_cross(s->r_a, p);
    b->linear_velocity = summa_spitflat_vec2_mul_add(b->linear_velocity, b->inv_mass, p);
    b->angular_velocity += b->inv_inertia * summa_spitflat_vec2_cross(s->r_b, p);
}

static void summa_spitflat__joint_solve_weld(SummaSpitflat__Joint* j, SummaSpitflat__Body* a, SummaSpitflat__Body* b) {
    SummaSpitflat__WeldSolver* s  = &j->solver.weld;
    double                     mA = a->inv_mass;
    double                     iA = a->inv_inertia;
    double                     mB = b->inv_mass;
    double                     iB = b->inv_inertia;
    SummaSpitflatVec2          v_a =
        summa_spitflat_vec2_add(a->linear_velocity, summa_spitflat_vec2_cross_sv(a->angular_velocity, s->r_a));
    SummaSpitflatVec2 v_b =
        summa_spitflat_vec2_add(b->linear_velocity, summa_spitflat_vec2_cross_sv(b->angular_velocity, s->r_b));
    SummaSpitflatVec2 cv   = summa_spitflat_vec2_sub(v_b, v_a);
    double            cw   = b->angular_velocity - a->angular_velocity;
    double            rhs0 = -(cv.x + s->bias_x);
    double            rhs1 = -(cv.y + s->bias_y);
    double            rhs2 = -(cw + s->bias_w + s->gamma * s->impulse_w);
    double            dx   = 0.0;
    double            dy   = 0.0;
    double            dw   = 0.0;

    if ((iA + iB) <= 1e-18 && s->gamma <= 1e-18) {
        double k2[2][2] = {{s->k[0][0], s->k[0][1]}, {s->k[1][0], s->k[1][1]}};
        if (summa_spitflat__solve_2x2(k2, rhs0, rhs1, &dx, &dy)) {
            s->impulse_x += dx;
            s->impulse_y += dy;
            SummaSpitflatVec2 p = {dx, dy};
            a->linear_velocity  = summa_spitflat_vec2_mul_add(a->linear_velocity, -mA, p);
            b->linear_velocity  = summa_spitflat_vec2_mul_add(b->linear_velocity, mB, p);
        }
    } else if (summa_spitflat__solve_3x3_sym(s->k, rhs0, rhs1, rhs2, &dx, &dy, &dw)) {
        s->impulse_x += dx;
        s->impulse_y += dy;
        s->impulse_w += dw;
        SummaSpitflatVec2 p = {dx, dy};
        a->linear_velocity  = summa_spitflat_vec2_mul_add(a->linear_velocity, -mA, p);
        a->angular_velocity -= iA * (summa_spitflat_vec2_cross(s->r_a, p) + dw);
        b->linear_velocity = summa_spitflat_vec2_mul_add(b->linear_velocity, mB, p);
        b->angular_velocity += iB * (summa_spitflat_vec2_cross(s->r_b, p) + dw);
    }
}

static void summa_spitflat__joint_solve_mouse(SummaSpitflat__Joint* j, SummaSpitflat__Body* b) {
    SummaSpitflat__MouseSolver* s  = &j->solver.mouse;
    double                      mB = b->inv_mass;
    double                      iB = b->inv_inertia;
    SummaSpitflatVec2           v_b =
        summa_spitflat_vec2_add(b->linear_velocity, summa_spitflat_vec2_cross_sv(b->angular_velocity, s->r_b));
    SummaSpitflatVec2 rhs = summa_spitflat_vec2_neg(summa_spitflat_vec2_add(
        summa_spitflat_vec2_add(v_b, s->bias), summa_spitflat_vec2_scale(s->impulse, s->gamma)));
    double            dx  = 0.0;
    double            dy  = 0.0;
    if (summa_spitflat__solve_2x2(s->k, rhs.x, rhs.y, &dx, &dy)) {
        SummaSpitflatVec2 old_imp = s->impulse;
        s->impulse                = summa_spitflat_vec2_add(old_imp, summa_spitflat_vec2(dx, dy));
        double len_sq             = summa_spitflat_vec2_len_sq(s->impulse);
        if (s->max_impulse > 0.0 && len_sq > s->max_impulse * s->max_impulse) {
            s->impulse = summa_spitflat_vec2_scale(s->impulse, s->max_impulse / sqrt(len_sq));
        }
        SummaSpitflatVec2 d_imp = summa_spitflat_vec2_sub(s->impulse, old_imp);
        b->linear_velocity      = summa_spitflat_vec2_mul_add(b->linear_velocity, mB, d_imp);
        b->angular_velocity += iB * summa_spitflat_vec2_cross(s->r_b, d_imp);
    }
}

static void summa_spitflat__joint_solve_velocity(SummaSpitflatWorld* world, SummaSpitflat__Joint* j, double dt) {
    if (!j->active_solver) {
        return;
    }
    SummaSpitflat__Body* a = &world->bodies[j->idx_a];
    SummaSpitflat__Body* b = &world->bodies[j->idx_b];

    switch (j->def.type) {
    case SUMMA_SPITFLAT_JOINT_REVOLUTE:
        summa_spitflat__joint_solve_revolute(world, j, a, b, dt);
        break;
    case SUMMA_SPITFLAT_JOINT_DISTANCE:
        summa_spitflat__joint_solve_distance(j, a, b);
        break;
    case SUMMA_SPITFLAT_JOINT_SPRING:
        summa_spitflat__joint_solve_spring(j, a, b);
        break;
    case SUMMA_SPITFLAT_JOINT_WELD:
        summa_spitflat__joint_solve_weld(j, a, b);
        break;
    case SUMMA_SPITFLAT_JOINT_MOUSE:
        summa_spitflat__joint_solve_mouse(j, b);
        break;
    }
}

/* ── Broadphase, Contact Cache & Solver Pipeline ─────────────────────────── */

typedef struct {
    SummaSpitflatWorld* world;
    uint32_t            self_idx;
} SummaSpitflat__PairCtx;

static bool summa_spitflat__broadphase_cb(uint32_t other_idx, void* raw) {
    SummaSpitflat__PairCtx* ctx = (SummaSpitflat__PairCtx*)raw;
    if (ctx->self_idx >= other_idx) {
        return true;
    }
    SummaSpitflatWorld* w = ctx->world;
    if (w->pair_count >= w->pair_cap) {
        uint32_t             new_cap = w->pair_cap > 0u ? w->pair_cap * 2u : 64u;
        SummaSpitflat__Pair* next =
            (SummaSpitflat__Pair*)summa_spitflat__realloc_array(w->pairs, new_cap, sizeof(*next));
        if (!next) {
            return false;
        }
        w->pairs    = next;
        w->pair_cap = new_cap;
    }
    w->pairs[w->pair_count++] = (SummaSpitflat__Pair){.idx_a = ctx->self_idx, .idx_b = other_idx};
    return true;
}

static bool summa_spitflat__joints_block_pair(const SummaSpitflatWorld* world, uint32_t idx_a, uint32_t idx_b) {
    for (uint32_t i = 0u; i < world->joint_cap; i++) {
        const SummaSpitflat__Joint* j = &world->joints[i];
        if (!j->alive || j->def.collide_connected) {
            continue;
        }
        if ((j->idx_a == idx_a && j->idx_b == idx_b) || (j->idx_a == idx_b && j->idx_b == idx_a)) {
            return true;
        }
    }
    return false;
}

static bool summa_spitflat__pair_should_collide(const SummaSpitflatWorld* world, uint32_t idx_a, uint32_t idx_b) {
    const SummaSpitflat__Body* a = &world->bodies[idx_a];
    const SummaSpitflat__Body* b = &world->bodies[idx_b];
    if (!a->alive || !b->alive) {
        return false;
    }
    if ((a->category_bits & b->mask_bits) == 0u || (b->category_bits & a->mask_bits) == 0u) {
        return false;
    }
    if (a->type != SUMMA_SPITFLAT_BODY_DYNAMIC && b->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
        bool either_sensor  = a->is_sensor || b->is_sensor;
        bool either_nonstat = a->type != SUMMA_SPITFLAT_BODY_STATIC || b->type != SUMMA_SPITFLAT_BODY_STATIC;
        if (!either_sensor || !either_nonstat) {
            return false;
        }
    }
    if (summa_spitflat__joints_block_pair(world, idx_a, idx_b)) {
        return false;
    }
    return true;
}

static int summa_spitflat__cmp_manifold(const void* pa, const void* pb) {
    const SummaSpitflat__ManifoldEntry* a = (const SummaSpitflat__ManifoldEntry*)pa;
    const SummaSpitflat__ManifoldEntry* b = (const SummaSpitflat__ManifoldEntry*)pb;
    if (a->pair_key < b->pair_key) {
        return -1;
    }
    if (a->pair_key > b->pair_key) {
        return 1;
    }
    return 0;
}

static const SummaSpitflat__ManifoldEntry* summa_spitflat__find_prev_manifold(const SummaSpitflatWorld* world,
                                                                              uint64_t                  key) {
    uint32_t lo = 0u;
    uint32_t hi = world->prev_manifold_count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        uint64_t mk  = world->prev_manifolds[mid].pair_key;
        if (mk < key) {
            lo = mid + 1u;
        } else if (mk > key) {
            hi = mid;
        } else {
            return &world->prev_manifolds[mid];
        }
    }
    return nullptr;
}

static bool summa_spitflat__push_curr_manifold(SummaSpitflatWorld* world, const SummaSpitflat__ManifoldEntry* entry) {
    if (world->curr_manifold_count >= world->curr_manifold_cap) {
        uint32_t                      new_cap = world->curr_manifold_cap > 0u ? world->curr_manifold_cap * 2u : 64u;
        SummaSpitflat__ManifoldEntry* next    = (SummaSpitflat__ManifoldEntry*)summa_spitflat__realloc_array(
            world->curr_manifolds, new_cap, sizeof(*next));
        if (!next) {
            return false;
        }
        world->curr_manifolds    = next;
        world->curr_manifold_cap = new_cap;
    }
    world->curr_manifolds[world->curr_manifold_count++] = *entry;
    return true;
}

static void summa_spitflat__warm_match_manifolds(SummaSpitflatWorld* world) {
    uint32_t i = 0u;
    uint32_t j = 0u;
    while (i < world->curr_manifold_count && j < world->prev_manifold_count) {
        uint64_t ck = world->curr_manifolds[i].pair_key;
        uint64_t pk = world->prev_manifolds[j].pair_key;
        if (ck < pk) {
            i++;
        } else if (pk < ck) {
            j++;
        } else {
            SummaSpitflat__ManifoldEntry*       cm = &world->curr_manifolds[i];
            const SummaSpitflat__ManifoldEntry* pm = &world->prev_manifolds[j];
            if (!cm->from_sleeping) {
                for (uint32_t c = 0u; c < cm->manifold.point_count; c++) {
                    for (uint32_t p = 0u; p < pm->manifold.point_count; p++) {
                        if (cm->manifold.points[c].feature_id == pm->manifold.points[p].feature_id) {
                            cm->manifold.points[c].normal_impulse  = pm->manifold.points[p].normal_impulse;
                            cm->manifold.points[c].tangent_impulse = pm->manifold.points[p].tangent_impulse;
                            break;
                        }
                    }
                }
            }
            i++;
            j++;
        }
    }
}

static bool summa_spitflat__ensure_scratch(SummaSpitflatWorld* world, uint32_t edge_count) {
    uint32_t bcap = world->body_cap > 0u ? world->body_cap : 1u;
    if (bcap > world->scratch_body_cap) {
        uint8_t*  vis  = (uint8_t*)summa_spitflat__realloc_array(world->visited, bcap, sizeof(*vis));
        uint32_t* q    = (uint32_t*)summa_spitflat__realloc_array(world->queue, bcap, sizeof(*q));
        uint32_t* isl  = (uint32_t*)summa_spitflat__realloc_array(world->island, bcap, sizeof(*isl));
        uint32_t* head = (uint32_t*)summa_spitflat__realloc_array(world->body_adj_head, bcap, sizeof(*head));
        if (!vis || !q || !isl || !head) {
            if (vis) {
                world->visited = vis;
            }
            if (q) {
                world->queue = q;
            }
            if (isl) {
                world->island = isl;
            }
            if (head) {
                world->body_adj_head = head;
            }
            return false;
        }
        world->visited          = vis;
        world->queue            = q;
        world->island           = isl;
        world->body_adj_head    = head;
        world->scratch_body_cap = bcap;
    }

    uint32_t ecap = edge_count * 2u + 8u;
    if (ecap > world->scratch_edge_cap) {
        uint32_t* next = (uint32_t*)summa_spitflat__realloc_array(world->body_adj_next, ecap, sizeof(*next));
        uint32_t* to   = (uint32_t*)summa_spitflat__realloc_array(world->body_adj_to, ecap, sizeof(*to));
        if (!next || !to) {
            if (next) {
                world->body_adj_next = next;
            }
            if (to) {
                world->body_adj_to = to;
            }
            return false;
        }
        world->body_adj_next    = next;
        world->body_adj_to      = to;
        world->scratch_edge_cap = ecap;
    }

    return true;
}

static void summa_spitflat__build_dynamic_graph(SummaSpitflatWorld* world) {
    uint32_t edge_total = world->curr_manifold_count + world->joint_cap;
    if (!summa_spitflat__ensure_scratch(world, edge_total)) {
        return;
    }
    for (uint32_t i = 0u; i < world->body_cap; i++) {
        world->body_adj_head[i] = SUMMA_SPITFLAT__NULL_IDX;
        world->visited[i]       = 0u;
    }
    uint32_t e = 0u;
    for (uint32_t i = 0u; i < world->curr_manifold_count; i++) {
        const SummaSpitflat__ManifoldEntry* m = &world->curr_manifolds[i];
        if (m->manifold.is_sensor) {
            continue;
        }
        const SummaSpitflat__Body* ba = &world->bodies[m->idx_a];
        const SummaSpitflat__Body* bb = &world->bodies[m->idx_b];
        if (ba->type == SUMMA_SPITFLAT_BODY_DYNAMIC && bb->type == SUMMA_SPITFLAT_BODY_DYNAMIC &&
            e + 2u <= world->scratch_edge_cap) {
            world->body_adj_to[e]          = m->idx_b;
            world->body_adj_next[e]        = world->body_adj_head[m->idx_a];
            world->body_adj_head[m->idx_a] = e++;
            world->body_adj_to[e]          = m->idx_a;
            world->body_adj_next[e]        = world->body_adj_head[m->idx_b];
            world->body_adj_head[m->idx_b] = e++;
        }
    }
    for (uint32_t j = 0u; j < world->joint_cap; j++) {
        const SummaSpitflat__Joint* jt = &world->joints[j];
        if (!jt->alive || jt->def.type == SUMMA_SPITFLAT_JOINT_MOUSE) {
            continue;
        }
        const SummaSpitflat__Body* ba = &world->bodies[jt->idx_a];
        const SummaSpitflat__Body* bb = &world->bodies[jt->idx_b];
        if (ba->type == SUMMA_SPITFLAT_BODY_DYNAMIC && bb->type == SUMMA_SPITFLAT_BODY_DYNAMIC &&
            e + 2u <= world->scratch_edge_cap) {
            world->body_adj_to[e]           = jt->idx_b;
            world->body_adj_next[e]         = world->body_adj_head[jt->idx_a];
            world->body_adj_head[jt->idx_a] = e++;
            world->body_adj_to[e]           = jt->idx_a;
            world->body_adj_next[e]         = world->body_adj_head[jt->idx_b];
            world->body_adj_head[jt->idx_b] = e++;
        }
    }
}

static void summa_spitflat__propagate_wake(SummaSpitflatWorld* world) {
    if (world->body_cap == 0u) {
        return;
    }
    summa_spitflat__build_dynamic_graph(world);
    uint32_t qh = 0u;
    uint32_t qt = 0u;

    for (uint32_t i = 0u; i < world->body_cap; i++) {
        if (world->bodies[i].alive && world->bodies[i].type == SUMMA_SPITFLAT_BODY_DYNAMIC &&
            !world->bodies[i].is_sleeping) {
            world->visited[i]  = 1u;
            world->queue[qt++] = i;
        }
    }

    /* Any sleeping dynamic body touching a moving kinematic body also wakes. */
    for (uint32_t i = 0u; i < world->curr_manifold_count; i++) {
        const SummaSpitflat__ManifoldEntry* m = &world->curr_manifolds[i];
        if (m->manifold.is_sensor) {
            continue;
        }
        SummaSpitflat__Body* ba = &world->bodies[m->idx_a];
        SummaSpitflat__Body* bb = &world->bodies[m->idx_b];
        if (ba->type == SUMMA_SPITFLAT_BODY_KINEMATIC && bb->type == SUMMA_SPITFLAT_BODY_DYNAMIC && bb->is_sleeping &&
            (summa_spitflat_vec2_len_sq(ba->linear_velocity) > 0.0 || fabs(ba->angular_velocity) > 0.0)) {
            summa_spitflat__body_wake(bb);
            if (!world->visited[m->idx_b]) {
                world->visited[m->idx_b] = 1u;
                world->queue[qt++]       = m->idx_b;
            }
        } else if (bb->type == SUMMA_SPITFLAT_BODY_KINEMATIC && ba->type == SUMMA_SPITFLAT_BODY_DYNAMIC &&
                   ba->is_sleeping &&
                   (summa_spitflat_vec2_len_sq(bb->linear_velocity) > 0.0 || fabs(bb->angular_velocity) > 0.0)) {
            summa_spitflat__body_wake(ba);
            if (!world->visited[m->idx_a]) {
                world->visited[m->idx_a] = 1u;
                world->queue[qt++]       = m->idx_a;
            }
        }
    }

    while (qh < qt) {
        uint32_t u = world->queue[qh++];
        for (uint32_t e = world->body_adj_head[u]; e != SUMMA_SPITFLAT__NULL_IDX; e = world->body_adj_next[e]) {
            uint32_t v = world->body_adj_to[e];
            if (!world->visited[v]) {
                world->visited[v] = 1u;
                summa_spitflat__body_wake(&world->bodies[v]);
                world->queue[qt++] = v;
            }
        }
    }
}

static void summa_spitflat__contacts_prestep(SummaSpitflatWorld* world, double dt) {
    for (uint32_t i = 0u; i < world->curr_manifold_count; i++) {
        SummaSpitflat__ManifoldEntry* m = &world->curr_manifolds[i];
        if (m->manifold.is_sensor || m->manifold.point_count == 0u) {
            m->active_solver = false;
            continue;
        }
        SummaSpitflat__Body* a           = &world->bodies[m->idx_a];
        SummaSpitflat__Body* b           = &world->bodies[m->idx_b];
        bool                 a_awake_dyn = (a->type == SUMMA_SPITFLAT_BODY_DYNAMIC && !a->is_sleeping);
        bool                 b_awake_dyn = (b->type == SUMMA_SPITFLAT_BODY_DYNAMIC && !b->is_sleeping);
        if (!a_awake_dyn && !b_awake_dyn) {
            m->active_solver = false;
            continue;
        }
        m->active_solver = true;

        double mA      = a->inv_mass;
        double iA      = a->inv_inertia;
        double mB      = b->inv_mass;
        double iB      = b->inv_inertia;
        m->friction    = sqrt(a->friction * b->friction);
        m->restitution = summa_spitflat__max(a->restitution, b->restitution);
        m->tangent     = summa_spitflat_vec2_perp_right(m->manifold.normal);
        m->use_block   = false;

        for (uint32_t k = 0u; k < m->manifold.point_count; k++) {
            SummaSpitflatContactPoint*  cp = &m->manifold.points[k];
            SummaSpitflat__SolverPoint* sp = &m->sp[k];
            sp->r_a                        = summa_spitflat_vec2_sub(cp->point, a->world_center);
            sp->r_b                        = summa_spitflat_vec2_sub(cp->point, b->world_center);

            double rn_a     = summa_spitflat_vec2_cross(sp->r_a, m->manifold.normal);
            double rn_b     = summa_spitflat_vec2_cross(sp->r_b, m->manifold.normal);
            double kn       = mA + mB + iA * rn_a * rn_a + iB * rn_b * rn_b;
            sp->normal_mass = kn > 1e-18 ? 1.0 / kn : 0.0;

            double rt_a      = summa_spitflat_vec2_cross(sp->r_a, m->tangent);
            double rt_b      = summa_spitflat_vec2_cross(sp->r_b, m->tangent);
            double kt        = mA + mB + iA * rt_a * rt_a + iB * rt_b * rt_b;
            sp->tangent_mass = kt > 1e-18 ? 1.0 / kt : 0.0;

            SummaSpitflatVec2 v_a = summa_spitflat_vec2_add(
                a->linear_velocity, summa_spitflat_vec2_cross_sv(a->angular_velocity, sp->r_a));
            SummaSpitflatVec2 v_b = summa_spitflat_vec2_add(
                b->linear_velocity, summa_spitflat_vec2_cross_sv(b->angular_velocity, sp->r_b));
            double vn_init = summa_spitflat_vec2_dot(summa_spitflat_vec2_sub(v_b, v_a), m->manifold.normal);

            double pen          = cp->depth - world->config.penetration_slop;
            double pos_bias     = (pen > 0.0) ? (world->config.baumgarte_beta / dt) * pen : 0.0;
            double rest_bias    = (vn_init < -world->config.restitution_thresh) ? (-m->restitution * vn_init) : 0.0;
            sp->velocity_bias   = summa_spitflat__max(pos_bias, rest_bias);
            sp->normal_impulse  = cp->normal_impulse;
            sp->tangent_impulse = cp->tangent_impulse;
        }

        if (m->manifold.point_count == 2u) {
            SummaSpitflatVec2 n    = m->manifold.normal;
            double            rn1a = summa_spitflat_vec2_cross(m->sp[0].r_a, n);
            double            rn1b = summa_spitflat_vec2_cross(m->sp[0].r_b, n);
            double            rn2a = summa_spitflat_vec2_cross(m->sp[1].r_a, n);
            double            rn2b = summa_spitflat_vec2_cross(m->sp[1].r_b, n);
            double            k11  = mA + mB + iA * rn1a * rn1a + iB * rn1b * rn1b;
            double            k22  = mA + mB + iA * rn2a * rn2a + iB * rn2b * rn2b;
            double            k12  = mA + mB + iA * rn1a * rn2a + iB * rn1b * rn2b;
            double            det  = k11 * k22 - k12 * k12;
            if (det > 0.0 && k11 * k11 < 1000.0 * det) {
                double inv_det = 1.0 / det;
                m->k[0][0]     = k11;
                m->k[0][1]     = k12;
                m->k[1][0]     = k12;
                m->k[1][1]     = k22;
                m->k_inv[0][0] = k22 * inv_det;
                m->k_inv[0][1] = -k12 * inv_det;
                m->k_inv[1][0] = -k12 * inv_det;
                m->k_inv[1][1] = k11 * inv_det;
                m->use_block   = true;
            }
        }

        /* Apply warm start impulses. */
        for (uint32_t k = 0u; k < m->manifold.point_count; k++) {
            SummaSpitflat__SolverPoint* sp = &m->sp[k];
            SummaSpitflatVec2           p =
                summa_spitflat_vec2_add(summa_spitflat_vec2_scale(m->manifold.normal, sp->normal_impulse),
                                        summa_spitflat_vec2_scale(m->tangent, sp->tangent_impulse));
            a->linear_velocity = summa_spitflat_vec2_mul_add(a->linear_velocity, -mA, p);
            a->angular_velocity -= iA * summa_spitflat_vec2_cross(sp->r_a, p);
            b->linear_velocity = summa_spitflat_vec2_mul_add(b->linear_velocity, mB, p);
            b->angular_velocity += iB * summa_spitflat_vec2_cross(sp->r_b, p);
        }
    }
}

static void summa_spitflat__solve_contacts_block_normal(SummaSpitflat__ManifoldEntry* m,
                                                        SummaSpitflat__Body*          a,
                                                        SummaSpitflat__Body*          b) {
    SummaSpitflatVec2           n   = m->manifold.normal;
    SummaSpitflat__SolverPoint* sp0 = &m->sp[0];
    SummaSpitflat__SolverPoint* sp1 = &m->sp[1];
    double                      a0  = sp0->normal_impulse;
    double                      a1  = sp1->normal_impulse;

    SummaSpitflatVec2 va0 =
        summa_spitflat_vec2_add(a->linear_velocity, summa_spitflat_vec2_cross_sv(a->angular_velocity, sp0->r_a));
    SummaSpitflatVec2 vb0 =
        summa_spitflat_vec2_add(b->linear_velocity, summa_spitflat_vec2_cross_sv(b->angular_velocity, sp0->r_b));
    SummaSpitflatVec2 va1 =
        summa_spitflat_vec2_add(a->linear_velocity, summa_spitflat_vec2_cross_sv(a->angular_velocity, sp1->r_a));
    SummaSpitflatVec2 vb1 =
        summa_spitflat_vec2_add(b->linear_velocity, summa_spitflat_vec2_cross_sv(b->angular_velocity, sp1->r_b));

    double vn0 = summa_spitflat_vec2_dot(summa_spitflat_vec2_sub(vb0, va0), n) - sp0->velocity_bias;
    double vn1 = summa_spitflat_vec2_dot(summa_spitflat_vec2_sub(vb1, va1), n) - sp1->velocity_bias;

    double b0 = m->k[0][0] * a0 + m->k[0][1] * a1 - vn0;
    double b1 = m->k[1][0] * a0 + m->k[1][1] * a1 - vn1;

    double x0     = 0.0;
    double x1     = 0.0;
    bool   solved = false;

    /* Case 1: both active (x0 >= 0, x1 >= 0). */
    x0 = m->k_inv[0][0] * b0 + m->k_inv[0][1] * b1;
    x1 = m->k_inv[1][0] * b0 + m->k_inv[1][1] * b1;
    if (x0 >= 0.0 && x1 >= 0.0) {
        solved = true;
    }

    /* Case 2: only point 0 active (x0 >= 0, x1 = 0). */
    if (!solved) {
        x0 = b0 * sp0->normal_mass;
        x1 = 0.0;
        if (x0 >= 0.0 && (m->k[1][0] * x0 - b1) >= -1e-12) {
            solved = true;
        }
    }

    /* Case 3: only point 1 active (x0 = 0, x1 >= 0). */
    if (!solved) {
        x0 = 0.0;
        x1 = b1 * sp1->normal_mass;
        if (x1 >= 0.0 && (m->k[0][1] * x1 - b0) >= -1e-12) {
            solved = true;
        }
    }

    /* Case 4: neither active (x0 = 0, x1 = 0). */
    if (!solved && b0 <= 1e-12 && b1 <= 1e-12) {
        x0     = 0.0;
        x1     = 0.0;
        solved = true;
    }

    if (solved) {
        double            d0 = x0 - a0;
        double            d1 = x1 - a1;
        SummaSpitflatVec2 p0 = summa_spitflat_vec2_scale(n, d0);
        SummaSpitflatVec2 p1 = summa_spitflat_vec2_scale(n, d1);
        double            mA = a->inv_mass;
        double            iA = a->inv_inertia;
        double            mB = b->inv_mass;
        double            iB = b->inv_inertia;
        a->linear_velocity   = summa_spitflat_vec2_mul_add(a->linear_velocity, -mA, summa_spitflat_vec2_add(p0, p1));
        a->angular_velocity -=
            iA * (summa_spitflat_vec2_cross(sp0->r_a, p0) + summa_spitflat_vec2_cross(sp1->r_a, p1));
        b->linear_velocity = summa_spitflat_vec2_mul_add(b->linear_velocity, mB, summa_spitflat_vec2_add(p0, p1));
        b->angular_velocity +=
            iB * (summa_spitflat_vec2_cross(sp0->r_b, p0) + summa_spitflat_vec2_cross(sp1->r_b, p1));
        sp0->normal_impulse = x0;
        sp1->normal_impulse = x1;
        return;
    }

    /* Fallback sequential solve if numerical conditioning hits an edge case. */
    for (uint32_t k = 0u; k < 2u; k++) {
        SummaSpitflat__SolverPoint* sp = &m->sp[k];
        SummaSpitflatVec2           va =
            summa_spitflat_vec2_add(a->linear_velocity, summa_spitflat_vec2_cross_sv(a->angular_velocity, sp->r_a));
        SummaSpitflatVec2 vb =
            summa_spitflat_vec2_add(b->linear_velocity, summa_spitflat_vec2_cross_sv(b->angular_velocity, sp->r_b));
        double vn               = summa_spitflat_vec2_dot(summa_spitflat_vec2_sub(vb, va), n);
        double lambda           = -sp->normal_mass * (vn - sp->velocity_bias);
        double old_imp          = sp->normal_impulse;
        sp->normal_impulse      = summa_spitflat__max(old_imp + lambda, 0.0);
        double            d_imp = sp->normal_impulse - old_imp;
        SummaSpitflatVec2 p     = summa_spitflat_vec2_scale(n, d_imp);
        a->linear_velocity      = summa_spitflat_vec2_mul_add(a->linear_velocity, -a->inv_mass, p);
        a->angular_velocity -= a->inv_inertia * summa_spitflat_vec2_cross(sp->r_a, p);
        b->linear_velocity = summa_spitflat_vec2_mul_add(b->linear_velocity, b->inv_mass, p);
        b->angular_velocity += b->inv_inertia * summa_spitflat_vec2_cross(sp->r_b, p);
    }
}

static void summa_spitflat__contacts_solve_velocity(SummaSpitflatWorld* world) {
    for (uint32_t i = 0u; i < world->curr_manifold_count; i++) {
        SummaSpitflat__ManifoldEntry* m = &world->curr_manifolds[i];
        if (!m->active_solver) {
            continue;
        }
        SummaSpitflat__Body* a  = &world->bodies[m->idx_a];
        SummaSpitflat__Body* b  = &world->bodies[m->idx_b];
        double               mA = a->inv_mass;
        double               iA = a->inv_inertia;
        double               mB = b->inv_mass;
        double               iB = b->inv_inertia;

        /* Normal constraints first (2x2 block when well-conditioned). */
        if (m->use_block && m->manifold.point_count == 2u) {
            summa_spitflat__solve_contacts_block_normal(m, a, b);
        } else {
            for (uint32_t k = 0u; k < m->manifold.point_count; k++) {
                SummaSpitflat__SolverPoint* sp = &m->sp[k];
                SummaSpitflatVec2           va = summa_spitflat_vec2_add(
                    a->linear_velocity, summa_spitflat_vec2_cross_sv(a->angular_velocity, sp->r_a));
                SummaSpitflatVec2 vb = summa_spitflat_vec2_add(
                    b->linear_velocity, summa_spitflat_vec2_cross_sv(b->angular_velocity, sp->r_b));
                double vn               = summa_spitflat_vec2_dot(summa_spitflat_vec2_sub(vb, va), m->manifold.normal);
                double lambda           = -sp->normal_mass * (vn - sp->velocity_bias);
                double old_imp          = sp->normal_impulse;
                sp->normal_impulse      = summa_spitflat__max(old_imp + lambda, 0.0);
                double            d_imp = sp->normal_impulse - old_imp;
                SummaSpitflatVec2 p     = summa_spitflat_vec2_scale(m->manifold.normal, d_imp);
                a->linear_velocity      = summa_spitflat_vec2_mul_add(a->linear_velocity, -mA, p);
                a->angular_velocity -= iA * summa_spitflat_vec2_cross(sp->r_a, p);
                b->linear_velocity = summa_spitflat_vec2_mul_add(b->linear_velocity, mB, p);
                b->angular_velocity += iB * summa_spitflat_vec2_cross(sp->r_b, p);
            }
        }

        /* Tangent Coulomb friction second, clamped by accumulated normal impulse. */
        for (uint32_t k = 0u; k < m->manifold.point_count; k++) {
            SummaSpitflat__SolverPoint* sp = &m->sp[k];
            SummaSpitflatVec2 va = summa_spitflat_vec2_add(a->linear_velocity,
                                                           summa_spitflat_vec2_cross_sv(a->angular_velocity, sp->r_a));
            SummaSpitflatVec2 vb = summa_spitflat_vec2_add(b->linear_velocity,
                                                           summa_spitflat_vec2_cross_sv(b->angular_velocity, sp->r_b));
            double            vt = summa_spitflat_vec2_dot(summa_spitflat_vec2_sub(vb, va), m->tangent);
            double            lambda  = -sp->tangent_mass * vt;
            double            max_f   = m->friction * sp->normal_impulse;
            double            old_imp = sp->tangent_impulse;
            sp->tangent_impulse       = summa_spitflat__clamp(old_imp + lambda, -max_f, max_f);
            double            d_imp   = sp->tangent_impulse - old_imp;
            SummaSpitflatVec2 p       = summa_spitflat_vec2_scale(m->tangent, d_imp);
            a->linear_velocity        = summa_spitflat_vec2_mul_add(a->linear_velocity, -mA, p);
            a->angular_velocity -= iA * summa_spitflat_vec2_cross(sp->r_a, p);
            b->linear_velocity = summa_spitflat_vec2_mul_add(b->linear_velocity, mB, p);
            b->angular_velocity += iB * summa_spitflat_vec2_cross(sp->r_b, p);
        }
    }
}

static void summa_spitflat__contacts_store_impulses(SummaSpitflatWorld* world) {
    for (uint32_t i = 0u; i < world->curr_manifold_count; i++) {
        SummaSpitflat__ManifoldEntry* m = &world->curr_manifolds[i];
        if (!m->active_solver) {
            continue;
        }
        for (uint32_t k = 0u; k < m->manifold.point_count; k++) {
            m->manifold.points[k].normal_impulse  = m->sp[k].normal_impulse;
            m->manifold.points[k].tangent_impulse = m->sp[k].tangent_impulse;
        }
    }
}

static void summa_spitflat__update_sleeping(SummaSpitflatWorld* world, double dt) {
    if (!world->config.allow_sleeping || world->body_cap == 0u) {
        return;
    }

    summa_spitflat__build_dynamic_graph(world);
    double lin_tol_sq = world->config.sleep_linear_tol * world->config.sleep_linear_tol;
    double ang_tol    = world->config.sleep_angular_tol;

    for (uint32_t root = 0u; root < world->body_cap; root++) {
        if (world->visited[root]) {
            continue;
        }
        const SummaSpitflat__Body* rb = &world->bodies[root];
        if (!rb->alive || rb->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
            continue;
        }

        uint32_t qh          = 0u;
        uint32_t qt          = 0u;
        world->visited[root] = 1u;
        world->queue[qt++]   = root;
        uint32_t isl_count   = 0u;
        bool     can_sleep   = true;
        double   min_sleep   = DBL_MAX;

        while (qh < qt) {
            uint32_t             u     = world->queue[qh++];
            SummaSpitflat__Body* bu    = &world->bodies[u];
            world->island[isl_count++] = u;

            if (!bu->can_sleep) {
                can_sleep = false;
            }
            if (summa_spitflat_vec2_len_sq(bu->linear_velocity) > lin_tol_sq || fabs(bu->angular_velocity) > ang_tol) {
                can_sleep = false;
            }

            if (bu->sleep_timer < min_sleep) {
                min_sleep = bu->sleep_timer;
            }

            for (uint32_t e = world->body_adj_head[u]; e != SUMMA_SPITFLAT__NULL_IDX; e = world->body_adj_next[e]) {
                uint32_t v = world->body_adj_to[e];
                if (!world->visited[v]) {
                    world->visited[v]  = 1u;
                    world->queue[qt++] = v;
                }
            }
        }

        /* Never sleep an island attached to an active MOUSE joint. */
        if (can_sleep) {
            for (uint32_t j = 0u; j < world->joint_cap; j++) {
                const SummaSpitflat__Joint* jt = &world->joints[j];
                if (jt->alive && jt->def.type == SUMMA_SPITFLAT_JOINT_MOUSE && world->visited[jt->idx_b]) {
                    /* Only check if jt->idx_b belongs to THIS island. */
                    for (uint32_t k = 0u; k < isl_count; k++) {
                        if (world->island[k] == jt->idx_b) {
                            can_sleep = false;
                            break;
                        }
                    }
                    if (!can_sleep) {
                        break;
                    }
                }
            }
        }

        if (!can_sleep) {
            for (uint32_t k = 0u; k < isl_count; k++) {
                world->bodies[world->island[k]].sleep_timer = 0.0;
                world->bodies[world->island[k]].is_sleeping = false;
            }
        } else {
            min_sleep = DBL_MAX;
            for (uint32_t k = 0u; k < isl_count; k++) {
                SummaSpitflat__Body* bk = &world->bodies[world->island[k]];
                bk->sleep_timer += dt;
                if (bk->sleep_timer < min_sleep) {
                    min_sleep = bk->sleep_timer;
                }
            }
            if (min_sleep >= world->config.sleep_time) {
                for (uint32_t k = 0u; k < isl_count; k++) {
                    SummaSpitflat__Body* bk = &world->bodies[world->island[k]];
                    bk->is_sleeping         = true;
                    bk->linear_velocity     = summa_spitflat_vec2_zero();
                    bk->angular_velocity    = 0.0;
                }
            }
        }
    }
}

static bool summa_spitflat__push_event(SummaSpitflatWorld* world, const SummaSpitflatContactEvent* ev) {
    if (world->event_count >= world->event_cap) {
        uint32_t                   new_cap = world->event_cap > 0u ? world->event_cap * 2u : 64u;
        SummaSpitflatContactEvent* next =
            (SummaSpitflatContactEvent*)summa_spitflat__realloc_array(world->events, new_cap, sizeof(*next));
        if (!next) {
            return false;
        }
        world->events    = next;
        world->event_cap = new_cap;
    }
    world->events[world->event_count++] = *ev;
    return true;
}

static void summa_spitflat__emit_step_events(SummaSpitflatWorld* world) {
    world->event_count = 0u;
    uint32_t i         = 0u;
    uint32_t j         = 0u;

    while (i < world->curr_manifold_count && j < world->step_prev_count) {
        const SummaSpitflat__ManifoldEntry* cm = &world->curr_manifolds[i];
        const SummaSpitflat__StepPair*      pm = &world->step_prev_pairs[j];
        if (cm->pair_key < pm->pair_key) {
            SummaSpitflatContactEvent ev = {
                .type      = SUMMA_SPITFLAT_EVENT_BEGIN,
                .body_a    = cm->manifold.body_a,
                .body_b    = cm->manifold.body_b,
                .normal    = cm->manifold.normal,
                .point     = cm->manifold.point_count > 0u ? cm->manifold.points[0].point : summa_spitflat_vec2_zero(),
                .depth     = cm->manifold.point_count > 0u ? cm->manifold.points[0].depth : 0.0,
                .is_sensor = cm->manifold.is_sensor,
            };
            (void)summa_spitflat__push_event(world, &ev);
            i++;
        } else if (pm->pair_key < cm->pair_key) {
            if (summa_spitflat_body_is_valid(world, pm->body_a) && summa_spitflat_body_is_valid(world, pm->body_b)) {
                SummaSpitflatContactEvent ev = {
                    .type      = SUMMA_SPITFLAT_EVENT_END,
                    .body_a    = pm->body_a,
                    .body_b    = pm->body_b,
                    .normal    = pm->normal,
                    .point     = pm->point,
                    .depth     = pm->depth,
                    .is_sensor = pm->is_sensor,
                };
                (void)summa_spitflat__push_event(world, &ev);
            }
            j++;
        } else {
            SummaSpitflatContactEvent ev = {
                .type      = SUMMA_SPITFLAT_EVENT_STAY,
                .body_a    = cm->manifold.body_a,
                .body_b    = cm->manifold.body_b,
                .normal    = cm->manifold.normal,
                .point     = cm->manifold.point_count > 0u ? cm->manifold.points[0].point : summa_spitflat_vec2_zero(),
                .depth     = cm->manifold.point_count > 0u ? cm->manifold.points[0].depth : 0.0,
                .is_sensor = cm->manifold.is_sensor,
            };
            (void)summa_spitflat__push_event(world, &ev);
            i++;
            j++;
        }
    }

    while (i < world->curr_manifold_count) {
        const SummaSpitflat__ManifoldEntry* cm = &world->curr_manifolds[i++];
        SummaSpitflatContactEvent           ev = {
            .type      = SUMMA_SPITFLAT_EVENT_BEGIN,
            .body_a    = cm->manifold.body_a,
            .body_b    = cm->manifold.body_b,
            .normal    = cm->manifold.normal,
            .point     = cm->manifold.point_count > 0u ? cm->manifold.points[0].point : summa_spitflat_vec2_zero(),
            .depth     = cm->manifold.point_count > 0u ? cm->manifold.points[0].depth : 0.0,
            .is_sensor = cm->manifold.is_sensor,
        };
        (void)summa_spitflat__push_event(world, &ev);
    }

    while (j < world->step_prev_count) {
        const SummaSpitflat__StepPair* pm = &world->step_prev_pairs[j++];
        if (summa_spitflat_body_is_valid(world, pm->body_a) && summa_spitflat_body_is_valid(world, pm->body_b)) {
            SummaSpitflatContactEvent ev = {
                .type      = SUMMA_SPITFLAT_EVENT_END,
                .body_a    = pm->body_a,
                .body_b    = pm->body_b,
                .normal    = pm->normal,
                .point     = pm->point,
                .depth     = pm->depth,
                .is_sensor = pm->is_sensor,
            };
            (void)summa_spitflat__push_event(world, &ev);
        }
    }

    /* Update step_prev_pairs snapshot to current manifolds. */
    if (world->curr_manifold_count > world->step_prev_cap) {
        uint32_t                 new_cap = world->curr_manifold_count;
        SummaSpitflat__StepPair* next =
            (SummaSpitflat__StepPair*)summa_spitflat__realloc_array(world->step_prev_pairs, new_cap, sizeof(*next));
        if (!next) {
            world->step_prev_count = 0u;
            return;
        }
        world->step_prev_pairs = next;
        world->step_prev_cap   = new_cap;
    }
    world->step_prev_count = world->curr_manifold_count;
    for (uint32_t k = 0u; k < world->curr_manifold_count; k++) {
        const SummaSpitflat__ManifoldEntry* cm = &world->curr_manifolds[k];
        world->step_prev_pairs[k]              = (SummaSpitflat__StepPair){
            .pair_key  = cm->pair_key,
            .body_a    = cm->manifold.body_a,
            .body_b    = cm->manifold.body_b,
            .normal    = cm->manifold.normal,
            .point     = cm->manifold.point_count > 0u ? cm->manifold.points[0].point : summa_spitflat_vec2_zero(),
            .depth     = cm->manifold.point_count > 0u ? cm->manifold.points[0].depth : 0.0,
            .is_sensor = cm->manifold.is_sensor,
        };
    }
}

static void summa_spitflat__step_substep(SummaSpitflatWorld* world, double sub_dt) {
    /* 1. Broadphase pair generation from dynamic AABB tree. */
    world->pair_count = 0u;
    for (uint32_t i = 0u; i < world->body_cap; i++) {
        if (!world->bodies[i].alive) {
            continue;
        }
        uint32_t               pid = world->bodies[i].proxy_id;
        SummaSpitflat__PairCtx ctx = {.world = world, .self_idx = i};
        if (pid != SUMMA_SPITFLAT__NULL_IDX) {
            summa_spitflat__bvh_query_aabb(
                &world->bvh, world->bvh.nodes[pid].aabb, summa_spitflat__broadphase_cb, &ctx);
        }
    }

    /* 2. Narrowphase + carry-over of sleeping manifolds. */
    world->curr_manifold_count = 0u;
    for (uint32_t i = 0u; i < world->pair_count; i++) {
        uint32_t ia = world->pairs[i].idx_a;
        uint32_t ib = world->pairs[i].idx_b;
        if (!summa_spitflat__pair_should_collide(world, ia, ib)) {
            continue;
        }
        const SummaSpitflat__Body* a   = &world->bodies[ia];
        const SummaSpitflat__Body* b   = &world->bodies[ib];
        uint64_t                   key = summa_spitflat__pair_key(ia, ib);

        bool a_inactive =
            (a->type == SUMMA_SPITFLAT_BODY_STATIC) ||
            (a->type == SUMMA_SPITFLAT_BODY_KINEMATIC && summa_spitflat_vec2_len_sq(a->linear_velocity) == 0.0 &&
             fabs(a->angular_velocity) == 0.0) ||
            a->is_sleeping;
        bool b_inactive =
            (b->type == SUMMA_SPITFLAT_BODY_STATIC) ||
            (b->type == SUMMA_SPITFLAT_BODY_KINEMATIC && summa_spitflat_vec2_len_sq(b->linear_velocity) == 0.0 &&
             fabs(b->angular_velocity) == 0.0) ||
            b->is_sleeping;

        if (a_inactive && b_inactive) {
            const SummaSpitflat__ManifoldEntry* pm = summa_spitflat__find_prev_manifold(world, key);
            if (pm) {
                SummaSpitflat__ManifoldEntry copy = *pm;
                copy.from_sleeping                = true;
                copy.active_solver                = false;
                (void)summa_spitflat__push_curr_manifold(world, &copy);
            }
            continue;
        }

        SummaSpitflatManifold mf = {};
        if (summa_spitflat__collide_bodies(
                a, summa_spitflat__body_id(world, ia), b, summa_spitflat__body_id(world, ib), &mf)) {
            SummaSpitflat__ManifoldEntry entry = {};
            entry.pair_key                     = key;
            entry.idx_a                        = ia;
            entry.idx_b                        = ib;
            entry.manifold                     = mf;
            entry.from_sleeping                = false;
            (void)summa_spitflat__push_curr_manifold(world, &entry);
        }
    }

    /* 3. Sort current manifolds & warm-match against previous manifolds. */
    if (world->curr_manifold_count > 1u) {
        qsort(world->curr_manifolds,
              world->curr_manifold_count,
              sizeof(SummaSpitflat__ManifoldEntry),
              summa_spitflat__cmp_manifold);
    }
    summa_spitflat__warm_match_manifolds(world);

    /* 4. Propagate waking across contact and joint islands. */
    summa_spitflat__propagate_wake(world);

    /* 5. Integrate velocities (symplectic Euler + implicit damping). */
    for (uint32_t i = 0u; i < world->body_cap; i++) {
        SummaSpitflat__Body* b = &world->bodies[i];
        if (!b->alive || b->type != SUMMA_SPITFLAT_BODY_DYNAMIC || b->is_sleeping) {
            continue;
        }
        SummaSpitflatVec2 acc = summa_spitflat_vec2_mul_add(
            summa_spitflat_vec2_scale(world->config.gravity, b->gravity_scale), b->inv_mass, b->force);
        b->linear_velocity = summa_spitflat_vec2_mul_add(b->linear_velocity, sub_dt, acc);
        b->angular_velocity += sub_dt * (b->inv_inertia * b->torque);

        b->linear_velocity = summa_spitflat_vec2_scale(b->linear_velocity, 1.0 / (1.0 + sub_dt * b->linear_damping));
        b->angular_velocity *= 1.0 / (1.0 + sub_dt * b->angular_damping);
    }

    /* 6. Solver pre-step + warm-starting. */
    for (uint32_t j = 0u; j < world->joint_cap; j++) {
        if (world->joints[j].alive) {
            summa_spitflat__joint_prestep(world, &world->joints[j], sub_dt);
        }
    }
    summa_spitflat__contacts_prestep(world, sub_dt);

    /* 7. PGS velocity iterations. */
    for (uint32_t iter = 0u; iter < world->config.solver_iterations; iter++) {
        for (uint32_t j = 0u; j < world->joint_cap; j++) {
            if (world->joints[j].alive) {
                summa_spitflat__joint_solve_velocity(world, &world->joints[j], sub_dt);
            }
        }
        summa_spitflat__contacts_solve_velocity(world);
    }

    /* 8. Save accumulated impulses back to manifolds. */
    summa_spitflat__contacts_store_impulses(world);

    /* 9. Integrate positions & update BVH proxies. */
    for (uint32_t i = 0u; i < world->body_cap; i++) {
        SummaSpitflat__Body* b = &world->bodies[i];
        if (!b->alive || b->type == SUMMA_SPITFLAT_BODY_STATIC) {
            continue;
        }
        if (b->type == SUMMA_SPITFLAT_BODY_DYNAMIC && b->is_sleeping) {
            continue;
        }
        SummaSpitflatVec2 old_p = b->xf.p;
        b->world_center         = summa_spitflat_vec2_mul_add(b->world_center, sub_dt, b->linear_velocity);
        b->angle += sub_dt * b->angular_velocity;
        b->xf.q = summa_spitflat_rot_from_angle(b->angle);
        b->xf.p = summa_spitflat_vec2_sub(b->world_center, summa_spitflat_rot_vec(b->xf.q, b->local_center));
        SummaSpitflatVec2 disp  = summa_spitflat_vec2_sub(b->xf.p, old_p);
        SummaSpitflatAabb tight = summa_spitflat_shape_compute_aabb(&b->shape, b->xf);
        summa_spitflat__bvh_move_proxy(&world->bvh, b->proxy_id, tight, disp, world->config.bvh_fat_margin);
    }

    /* 10. Swap prev <-> curr manifolds for next substep / next step. */
    SummaSpitflat__ManifoldEntry* tmp_m   = world->prev_manifolds;
    uint32_t                      tmp_c   = world->prev_manifold_count;
    uint32_t                      tmp_cap = world->prev_manifold_cap;
    world->prev_manifolds                 = world->curr_manifolds;
    world->prev_manifold_count            = world->curr_manifold_count;
    world->prev_manifold_cap              = world->curr_manifold_cap;
    world->curr_manifolds                 = tmp_m;
    world->curr_manifold_count            = tmp_c;
    world->curr_manifold_cap              = tmp_cap;
}

void summa_spitflat_world_step(SummaSpitflatWorld* world, double dt) {
    if (!world || dt <= 0.0) {
        return;
    }

    uint32_t substeps = world->config.substeps > 0u ? world->config.substeps : 1u;
    double   sub_dt   = dt / (double)substeps;

    for (uint32_t s = 0u; s < substeps; s++) {
        summa_spitflat__step_substep(world, sub_dt);
    }

    /* Expose final manifolds in curr_manifolds while preserving prev_manifolds for next step warm-start. */
    if (world->prev_manifold_count > world->curr_manifold_cap) {
        SummaSpitflat__ManifoldEntry* next = (SummaSpitflat__ManifoldEntry*)summa_spitflat__realloc_array(
            world->curr_manifolds, world->prev_manifold_count, sizeof(*next));
        if (next) {
            world->curr_manifolds    = next;
            world->curr_manifold_cap = world->prev_manifold_count;
        }
    }
    if (world->prev_manifold_count <= world->curr_manifold_cap) {
        (void)summa_spitflat__copy_bytes(world->curr_manifolds,
                                         world->prev_manifolds,
                                         world->prev_manifold_count,
                                         sizeof(SummaSpitflat__ManifoldEntry));
        world->curr_manifold_count = world->prev_manifold_count;
    }

    /* Clear accumulated external forces and torques. */
    for (uint32_t i = 0u; i < world->body_cap; i++) {
        if (world->bodies[i].alive) {
            world->bodies[i].force  = summa_spitflat_vec2_zero();
            world->bodies[i].torque = 0.0;
        }
    }

    /* Update island sleeping and emit per-step contact/trigger events. */
    summa_spitflat__update_sleeping(world, dt);
    summa_spitflat__emit_step_events(world);
}

/* ── Spatial Queries & Events Implementation ─────────────────────────────── */

static bool summa_spitflat__ray_circle(SummaSpitflatVec2        origin,
                                       SummaSpitflatVec2        dir,
                                       double                   max_dist,
                                       SummaSpitflatVec2        center,
                                       double                   radius,
                                       SummaSpitflatRaycastHit* out) {
    SummaSpitflatVec2 m = summa_spitflat_vec2_sub(origin, center);
    double            b = summa_spitflat_vec2_dot(m, dir);
    double            c = summa_spitflat_vec2_dot(m, m) - radius * radius;
    if (c <= 0.0) {
        return false;
    }
    if (b > 0.0) {
        return false;
    }
    double disc = b * b - c;
    if (disc < 0.0) {
        return false;
    }
    double t = -b - sqrt(disc);
    if (t < 0.0 || t > max_dist) {
        return false;
    }
    out->hit      = true;
    out->distance = t;
    out->fraction = max_dist > 0.0 ? t / max_dist : 0.0;
    out->point    = summa_spitflat_vec2_mul_add(origin, t, dir);
    out->normal   = summa_spitflat_vec2_normalize(summa_spitflat_vec2_sub(out->point, center));
    return true;
}

static bool summa_spitflat__ray_segment(SummaSpitflatVec2        origin,
                                        SummaSpitflatVec2        dir,
                                        double                   max_dist,
                                        SummaSpitflatVec2        p1,
                                        SummaSpitflatVec2        p2,
                                        SummaSpitflatRaycastHit* out) {
    SummaSpitflatVec2 v1    = summa_spitflat_vec2_sub(origin, p1);
    SummaSpitflatVec2 v2    = summa_spitflat_vec2_sub(p2, p1);
    SummaSpitflatVec2 v3    = summa_spitflat_vec2(-dir.y, dir.x);
    double            denom = summa_spitflat_vec2_dot(v2, v3);
    if (fabs(denom) <= SUMMA_SPITFLAT__EPS) {
        return false;
    }
    double t = summa_spitflat_vec2_cross(v2, v1) / denom;
    double u = summa_spitflat_vec2_dot(v1, v3) / denom;
    if (t < 0.0 || t > max_dist || u < 0.0 || u > 1.0) {
        return false;
    }
    SummaSpitflatVec2 n = summa_spitflat_vec2_normalize(summa_spitflat_vec2_perp_left(v2));
    if (summa_spitflat_vec2_dot(n, dir) > 0.0) {
        n = summa_spitflat_vec2_neg(n);
    }
    out->hit      = true;
    out->distance = t;
    out->fraction = max_dist > 0.0 ? t / max_dist : 0.0;
    out->point    = summa_spitflat_vec2_mul_add(origin, t, dir);
    out->normal   = n;
    return true;
}

static bool summa_spitflat__ray_polygon(SummaSpitflatVec2           origin,
                                        SummaSpitflatVec2           dir,
                                        double                      max_dist,
                                        SummaSpitflatTransform      xf,
                                        const SummaSpitflatPolygon* poly,
                                        SummaSpitflatRaycastHit*    out) {
    if (poly->count < 3u) {
        return false;
    }
    SummaSpitflatVec2 p     = summa_spitflat_transform_inv_point(xf, origin);
    SummaSpitflatVec2 d     = summa_spitflat_rot_inv_vec(xf.q, dir);
    double            lower = 0.0;
    double            upper = max_dist;
    int32_t           index = -1;

    for (uint32_t i = 0u; i < poly->count; i++) {
        double num = summa_spitflat_vec2_dot(poly->normals[i], summa_spitflat_vec2_sub(poly->vertices[i], p));
        double den = summa_spitflat_vec2_dot(poly->normals[i], d);
        if (fabs(den) <= 1e-15) {
            if (num < 0.0) {
                return false;
            }
        } else {
            if (den < 0.0 && num < lower * den) {
                lower = num / den;
                index = (int32_t)i;
            } else if (den > 0.0 && num < upper * den) {
                upper = num / den;
            }
        }
        if (upper < lower) {
            return false;
        }
    }

    if (index < 0 || lower < 0.0 || lower > max_dist) {
        return false;
    }
    out->hit      = true;
    out->distance = lower;
    out->fraction = max_dist > 0.0 ? lower / max_dist : 0.0;
    out->point    = summa_spitflat_vec2_mul_add(origin, lower, dir);
    out->normal   = summa_spitflat_rot_vec(xf.q, poly->normals[index]);
    return true;
}

static bool summa_spitflat__ray_capsule(SummaSpitflatVec2        origin,
                                        SummaSpitflatVec2        dir,
                                        double                   max_dist,
                                        SummaSpitflatVec2        p1,
                                        SummaSpitflatVec2        p2,
                                        double                   radius,
                                        SummaSpitflatRaycastHit* out) {
    SummaSpitflatVec2 seg    = summa_spitflat_vec2_sub(p2, p1);
    double            seg_l2 = summa_spitflat_vec2_len_sq(seg);
    if (seg_l2 <= 1e-18) {
        return summa_spitflat__ray_circle(origin, dir, max_dist, p1, radius, out);
    }

    double            t_tmp   = 0.0;
    SummaSpitflatVec2 closest = summa_spitflat__closest_point_on_segment(p1, p2, origin, &t_tmp);
    if (summa_spitflat_vec2_dist_sq(origin, closest) <= radius * radius) {
        return false;
    }

    SummaSpitflatVec2 u      = summa_spitflat_vec2_scale(seg, 1.0 / sqrt(seg_l2));
    SummaSpitflatVec2 n_perp = summa_spitflat_vec2_perp_left(u);
    SummaSpitflatVec2 off    = summa_spitflat_vec2_scale(n_perp, radius);

    SummaSpitflatRaycastHit cands[4] = {};
    bool                    ok[4]    = {};
    ok[0]                            = summa_spitflat__ray_circle(origin, dir, max_dist, p1, radius, &cands[0]);
    ok[1]                            = summa_spitflat__ray_circle(origin, dir, max_dist, p2, radius, &cands[1]);
    ok[2]                            = summa_spitflat__ray_segment(
        origin, dir, max_dist, summa_spitflat_vec2_add(p1, off), summa_spitflat_vec2_add(p2, off), &cands[2]);
    ok[3] = summa_spitflat__ray_segment(
        origin, dir, max_dist, summa_spitflat_vec2_sub(p1, off), summa_spitflat_vec2_sub(p2, off), &cands[3]);

    bool   found = false;
    double best  = max_dist;
    for (uint32_t i = 0u; i < 4u; i++) {
        if (ok[i] && cands[i].distance <= best) {
            best  = cands[i].distance;
            *out  = cands[i];
            found = true;
        }
    }
    return found;
}

static bool summa_spitflat__ray_body(const SummaSpitflat__Body* b,
                                     SummaSpitflatBodyId        id,
                                     SummaSpitflatVec2          origin,
                                     SummaSpitflatVec2          dir,
                                     double                     max_dist,
                                     SummaSpitflatRaycastHit*   out) {
    bool              hit = false;
    SummaSpitflatVec2 p1  = {};
    SummaSpitflatVec2 p2  = {};

    switch (b->shape.type) {
    case SUMMA_SPITFLAT_SHAPE_CIRCLE:
        p1  = summa_spitflat_transform_point(b->xf, b->shape.data.circle.center);
        hit = summa_spitflat__ray_circle(origin, dir, max_dist, p1, b->shape.data.circle.radius, out);
        break;
    case SUMMA_SPITFLAT_SHAPE_CAPSULE:
        p1  = summa_spitflat_transform_point(b->xf, b->shape.data.capsule.p1);
        p2  = summa_spitflat_transform_point(b->xf, b->shape.data.capsule.p2);
        hit = summa_spitflat__ray_capsule(origin, dir, max_dist, p1, p2, b->shape.data.capsule.radius, out);
        break;
    case SUMMA_SPITFLAT_SHAPE_SEGMENT:
        p1  = summa_spitflat_transform_point(b->xf, b->shape.data.segment.p1);
        p2  = summa_spitflat_transform_point(b->xf, b->shape.data.segment.p2);
        hit = summa_spitflat__ray_segment(origin, dir, max_dist, p1, p2, out);
        break;
    case SUMMA_SPITFLAT_SHAPE_BOX:
    case SUMMA_SPITFLAT_SHAPE_POLYGON:
        hit = summa_spitflat__ray_polygon(origin, dir, max_dist, b->xf, &b->shape.data.polygon, out);
        break;
    }
    if (hit) {
        out->body = id;
    }
    return hit;
}

static void summa_spitflat__raycast_bvh(const SummaSpitflatWorld* world,
                                        SummaSpitflatVec2         origin,
                                        SummaSpitflatVec2         dir,
                                        double                    max_dist,
                                        uint32_t                  filter_mask,
                                        bool                      closest_only,
                                        SummaSpitflatRaycastHit*  out_closest,
                                        SummaSpitflatRaycastHit*  out_hits,
                                        uint32_t                  max_hits,
                                        uint32_t*                 out_count) {
    if (world->bvh.root == SUMMA_SPITFLAT__NULL_IDX) {
        return;
    }

    SummaSpitflatVec2 inv_dir = {
        .x = fabs(dir.x) > 1e-18 ? 1.0 / dir.x : 1e31,
        .y = fabs(dir.y) > 1e-18 ? 1.0 / dir.y : 1e31,
    };
    double cur_max = max_dist;

    uint32_t  local_stack[SUMMA_SPITFLAT__STACK_CAP] = {};
    uint32_t* stack                                  = local_stack;
    uint32_t  cap                                    = SUMMA_SPITFLAT__STACK_CAP;
    uint32_t  sp                                     = 0u;
    stack[sp++]                                      = world->bvh.root;

    while (sp > 0u) {
        uint32_t                      nid  = stack[--sp];
        const SummaSpitflat__BvhNode* node = &world->bvh.nodes[nid];
        double                        tmin = 0.0;
        if (!summa_spitflat__ray_aabb_t(origin, inv_dir, node->aabb, cur_max, &tmin)) {
            continue;
        }
        if (node->child1 == SUMMA_SPITFLAT__NULL_IDX) {
            uint32_t                   bi = node->body_index;
            const SummaSpitflat__Body* b  = &world->bodies[bi];
            if (!b->alive || (b->category_bits & filter_mask) == 0u) {
                continue;
            }
            SummaSpitflatRaycastHit hit = {};
            if (summa_spitflat__ray_body(b, summa_spitflat__body_id(world, bi), origin, dir, cur_max, &hit)) {
                if (closest_only) {
                    if (!out_closest->hit || hit.distance < out_closest->distance) {
                        *out_closest = hit;
                        cur_max      = hit.distance;
                    }
                } else {
                    hit.fraction = max_dist > 0.0 ? hit.distance / max_dist : 0.0;
                    if (*out_count < max_hits) {
                        out_hits[(*out_count)++] = hit;
                    } else if (max_hits > 0u) {
                        uint32_t worst = 0u;
                        for (uint32_t k = 1u; k < max_hits; k++) {
                            if (out_hits[k].distance > out_hits[worst].distance) {
                                worst = k;
                            }
                        }
                        if (hit.distance < out_hits[worst].distance) {
                            out_hits[worst] = hit;
                        }
                    }
                }
            }
        } else {
            if (sp + 2u > cap) {
                uint32_t  new_cap = cap * 2u;
                uint32_t* grown   = (uint32_t*)summa_spitflat__realloc_array(
                    (stack == local_stack) ? nullptr : stack, new_cap, sizeof(*grown));
                if (!grown) {
                    break;
                }
                if (stack == local_stack) {
                    (void)summa_spitflat__copy_bytes(grown, local_stack, sp, sizeof(uint32_t));
                }
                stack = grown;
                cap   = new_cap;
            }
            double t1 = 0.0;
            double t2 = 0.0;
            bool ok1  = summa_spitflat__ray_aabb_t(origin, inv_dir, world->bvh.nodes[node->child1].aabb, cur_max, &t1);
            bool ok2  = summa_spitflat__ray_aabb_t(origin, inv_dir, world->bvh.nodes[node->child2].aabb, cur_max, &t2);
            if (ok1 && ok2) {
                /* Push farther child first so nearer child pops first. */
                if (t1 < t2) {
                    stack[sp++] = node->child2;
                    stack[sp++] = node->child1;
                } else {
                    stack[sp++] = node->child1;
                    stack[sp++] = node->child2;
                }
            } else if (ok1) {
                stack[sp++] = node->child1;
            } else if (ok2) {
                stack[sp++] = node->child2;
            }
        }
    }

    if (stack != local_stack) {
        free(stack);
    }
}

bool summa_spitflat_raycast_closest(const SummaSpitflatWorld* world,
                                    SummaSpitflatVec2         origin,
                                    SummaSpitflatVec2         direction,
                                    double                    max_distance,
                                    uint32_t                  filter_mask,
                                    SummaSpitflatRaycastHit*  out_hit) {
    SummaSpitflatRaycastHit res = {};
    if (out_hit) {
        *out_hit = res;
    }
    if (!world || max_distance <= 0.0) {
        return false;
    }
    double len = summa_spitflat_vec2_len(direction);
    if (len <= SUMMA_SPITFLAT__EPS) {
        return false;
    }
    SummaSpitflatVec2 dir = summa_spitflat_vec2_scale(direction, 1.0 / len);
    summa_spitflat__raycast_bvh(world, origin, dir, max_distance, filter_mask, true, &res, nullptr, 0u, nullptr);
    if (res.hit) {
        res.fraction = max_distance > 0.0 ? res.distance / max_distance : 0.0;
    }
    if (out_hit) {
        *out_hit = res;
    }
    return res.hit;
}

static int summa_spitflat__cmp_hit(const void* pa, const void* pb) {
    const SummaSpitflatRaycastHit* a = (const SummaSpitflatRaycastHit*)pa;
    const SummaSpitflatRaycastHit* b = (const SummaSpitflatRaycastHit*)pb;
    if (a->distance < b->distance) {
        return -1;
    }
    if (a->distance > b->distance) {
        return 1;
    }
    return 0;
}

uint32_t summa_spitflat_raycast_all(const SummaSpitflatWorld* world,
                                    SummaSpitflatVec2         origin,
                                    SummaSpitflatVec2         direction,
                                    double                    max_distance,
                                    uint32_t                  filter_mask,
                                    SummaSpitflatRaycastHit*  out_hits,
                                    uint32_t                  max_hits) {
    if (!world || !out_hits || max_hits == 0u || max_distance <= 0.0) {
        return 0u;
    }
    double len = summa_spitflat_vec2_len(direction);
    if (len <= SUMMA_SPITFLAT__EPS) {
        return 0u;
    }
    SummaSpitflatVec2 dir   = summa_spitflat_vec2_scale(direction, 1.0 / len);
    uint32_t          count = 0u;
    summa_spitflat__raycast_bvh(
        world, origin, dir, max_distance, filter_mask, false, nullptr, out_hits, max_hits, &count);
    if (count > 1u) {
        qsort(out_hits, count, sizeof(SummaSpitflatRaycastHit), summa_spitflat__cmp_hit);
    }
    return count;
}

typedef struct {
    const SummaSpitflatWorld* world;
    SummaSpitflatAabb         query_aabb;
    uint32_t                  filter_mask;
    SummaSpitflatBodyId*      out_bodies;
    uint32_t                  max_bodies;
    uint32_t                  count;
    bool                      point_test;
    SummaSpitflatVec2         point;
} SummaSpitflat__QueryCtx;

static bool summa_spitflat__point_in_body(const SummaSpitflat__Body* b, SummaSpitflatVec2 p) {
    SummaSpitflatVec2 p1  = {};
    SummaSpitflatVec2 p2  = {};
    SummaSpitflatVec2 pl  = {};
    double            tmp = 0.0;

    switch (b->shape.type) {
    case SUMMA_SPITFLAT_SHAPE_CIRCLE:
        p1 = summa_spitflat_transform_point(b->xf, b->shape.data.circle.center);
        return summa_spitflat_vec2_dist_sq(p, p1) <= b->shape.data.circle.radius * b->shape.data.circle.radius;
    case SUMMA_SPITFLAT_SHAPE_CAPSULE:
        p1 = summa_spitflat_transform_point(b->xf, b->shape.data.capsule.p1);
        p2 = summa_spitflat_transform_point(b->xf, b->shape.data.capsule.p2);
        p2 = summa_spitflat__closest_point_on_segment(p1, p2, p, &tmp);
        return summa_spitflat_vec2_dist_sq(p, p2) <= b->shape.data.capsule.radius * b->shape.data.capsule.radius;
    case SUMMA_SPITFLAT_SHAPE_SEGMENT:
        p1 = summa_spitflat_transform_point(b->xf, b->shape.data.segment.p1);
        p2 = summa_spitflat_transform_point(b->xf, b->shape.data.segment.p2);
        p2 = summa_spitflat__closest_point_on_segment(p1, p2, p, &tmp);
        return summa_spitflat_vec2_dist_sq(p, p2) <= 1e-12;
    case SUMMA_SPITFLAT_SHAPE_BOX:
    case SUMMA_SPITFLAT_SHAPE_POLYGON:
        if (b->shape.data.polygon.count < 3u) {
            return false;
        }
        pl = summa_spitflat_transform_inv_point(b->xf, p);
        for (uint32_t i = 0u; i < b->shape.data.polygon.count; i++) {
            double d = summa_spitflat_vec2_dot(b->shape.data.polygon.normals[i],
                                               summa_spitflat_vec2_sub(pl, b->shape.data.polygon.vertices[i]));
            if (d > 0.0) {
                return false;
            }
        }
        return true;
    }
    return false;
}

static bool summa_spitflat__query_cb(uint32_t body_index, void* raw) {
    SummaSpitflat__QueryCtx* ctx = (SummaSpitflat__QueryCtx*)raw;
    if (ctx->count >= ctx->max_bodies) {
        return false;
    }
    const SummaSpitflat__Body* b = &ctx->world->bodies[body_index];
    if (!b->alive || (b->category_bits & ctx->filter_mask) == 0u) {
        return true;
    }
    if (ctx->point_test) {
        if (!summa_spitflat__point_in_body(b, ctx->point)) {
            return true;
        }
    } else {
        SummaSpitflatAabb tight = summa_spitflat_shape_compute_aabb(&b->shape, b->xf);
        if (!summa_spitflat_aabb_overlaps(tight, ctx->query_aabb)) {
            return true;
        }
    }
    ctx->out_bodies[ctx->count++] = summa_spitflat__body_id(ctx->world, body_index);
    return ctx->count < ctx->max_bodies;
}

uint32_t summa_spitflat_query_aabb(const SummaSpitflatWorld* world,
                                   SummaSpitflatAabb         aabb,
                                   uint32_t                  filter_mask,
                                   SummaSpitflatBodyId*      out_bodies,
                                   uint32_t                  max_bodies) {
    if (!world || !out_bodies || max_bodies == 0u) {
        return 0u;
    }
    SummaSpitflatAabb       norm = summa_spitflat_aabb_make(aabb.min, aabb.max);
    SummaSpitflat__QueryCtx ctx  = {
        .world       = world,
        .query_aabb  = norm,
        .filter_mask = filter_mask,
        .out_bodies  = out_bodies,
        .max_bodies  = max_bodies,
        .count       = 0u,
        .point_test  = false,
        .point       = summa_spitflat_vec2_zero(),
    };
    summa_spitflat__bvh_query_aabb(&world->bvh, norm, summa_spitflat__query_cb, &ctx);
    return ctx.count;
}

uint32_t summa_spitflat_query_point(const SummaSpitflatWorld* world,
                                    SummaSpitflatVec2         point,
                                    uint32_t                  filter_mask,
                                    SummaSpitflatBodyId*      out_bodies,
                                    uint32_t                  max_bodies) {
    if (!world || !out_bodies || max_bodies == 0u) {
        return 0u;
    }
    SummaSpitflatAabb       pt_aabb = {.min = point, .max = point};
    SummaSpitflat__QueryCtx ctx     = {
        .world       = world,
        .query_aabb  = pt_aabb,
        .filter_mask = filter_mask,
        .out_bodies  = out_bodies,
        .max_bodies  = max_bodies,
        .count       = 0u,
        .point_test  = true,
        .point       = point,
    };
    summa_spitflat__bvh_query_aabb(&world->bvh, pt_aabb, summa_spitflat__query_cb, &ctx);
    return ctx.count;
}

uint32_t summa_spitflat_world_get_contact_count(const SummaSpitflatWorld* world) {
    return world ? world->curr_manifold_count : 0u;
}

const SummaSpitflatManifold* summa_spitflat_world_get_contact(const SummaSpitflatWorld* world, uint32_t index) {
    if (!world || index >= world->curr_manifold_count) {
        return nullptr;
    }
    return &world->curr_manifolds[index].manifold;
}

uint32_t summa_spitflat_world_get_event_count(const SummaSpitflatWorld* world) {
    return world ? world->event_count : 0u;
}

const SummaSpitflatContactEvent* summa_spitflat_world_get_events(const SummaSpitflatWorld* world,
                                                                 uint32_t*                 out_count) {
    if (!world) {
        if (out_count) {
            *out_count = 0u;
        }
        return nullptr;
    }
    if (out_count) {
        *out_count = world->event_count;
    }
    return world->events;
}

#endif /* SUMMA_SPITFLAT_IMPLEMENTATION_ONCE */
#endif /* SUMMA_SPITFLAT_IMPLEMENTATION */
