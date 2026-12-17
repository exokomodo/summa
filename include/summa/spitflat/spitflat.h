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
    bool                  is_bullet;
} SummaSpitflatBodyDef;

/* ── Joints ──────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_SPITFLAT_JOINT_REVOLUTE = 0,
    SUMMA_SPITFLAT_JOINT_DISTANCE,
    SUMMA_SPITFLAT_JOINT_SPRING,
    SUMMA_SPITFLAT_JOINT_WELD,
    SUMMA_SPITFLAT_JOINT_MOUSE,
    SUMMA_SPITFLAT_JOINT_PRISMATIC,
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
    double            motor_damping;
} SummaSpitflatRevoluteJointDef;

typedef struct {
    SummaSpitflatVec2 local_anchor_a;
    SummaSpitflatVec2 local_anchor_b;
    double            length;
    bool              enable_limit;
    double            min_length;
    double            max_length;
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
    SummaSpitflatVec2 local_anchor_a;
    SummaSpitflatVec2 local_anchor_b;
    SummaSpitflatVec2 local_axis_a;
    double            reference_angle;
    bool              enable_limit;
    double            lower_translation;
    double            upper_translation;
    bool              enable_motor;
    double            motor_speed;
    double            max_motor_force;
    double            motor_damping;
} SummaSpitflatPrismaticJointDef;

typedef struct {
    SummaSpitflatJointType type;
    SummaSpitflatBodyId    body_a;
    SummaSpitflatBodyId    body_b;
    bool                   collide_connected;
    double                 break_impulse; /* > 0 breaks and destroys joint when reaction impulse exceeds threshold */
    union {
        SummaSpitflatRevoluteJointDef  revolute;
        SummaSpitflatDistanceJointDef  distance;
        SummaSpitflatSpringJointDef    spring;
        SummaSpitflatWeldJointDef      weld;
        SummaSpitflatMouseJointDef     mouse;
        SummaSpitflatPrismaticJointDef prismatic;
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
    double            warm_start_scale;
    bool              enable_ccd;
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
bool summa_spitflat_body_is_bullet(const SummaSpitflatWorld* world, SummaSpitflatBodyId id);
void summa_spitflat_body_set_bullet(SummaSpitflatWorld* world, SummaSpitflatBodyId id, bool is_bullet);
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
SummaSpitflatJointDef summa_spitflat_joint_def_prismatic(SummaSpitflatBodyId body_a,
                                                         SummaSpitflatBodyId body_b,
                                                         SummaSpitflatVec2   world_anchor,
                                                         SummaSpitflatVec2   world_axis);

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
void summa_spitflat_joint_set_motor_damping(SummaSpitflatWorld* world, SummaSpitflatJointId id, double motor_damping);
void summa_spitflat_joint_set_limits(
    SummaSpitflatWorld* world, SummaSpitflatJointId id, bool enable_limit, double lower_angle, double upper_angle);
void summa_spitflat_joint_set_break_impulse(SummaSpitflatWorld* world, SummaSpitflatJointId id, double break_impulse);
double summa_spitflat_joint_get_reaction_impulse(const SummaSpitflatWorld* world, SummaSpitflatJointId id);
double summa_spitflat_joint_get_revolute_angle(const SummaSpitflatWorld* world, SummaSpitflatJointId id);
double summa_spitflat_joint_get_prismatic_translation(const SummaSpitflatWorld* world, SummaSpitflatJointId id);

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

inline static double summa_spitflat__clamp(double v, double lo, double hi) {
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

inline static double summa_spitflat__max(double a, double b) {
    return a > b ? a : b;
}

inline static double summa_spitflat__min(double a, double b) {
    return a < b ? a : b;
}

inline static double summa_spitflat__dot(SummaSpitflatVec2 a, SummaSpitflatVec2 b) {
    return a.x * b.x + a.y * b.y;
}

inline static double summa_spitflat__cross(SummaSpitflatVec2 a, SummaSpitflatVec2 b) {
    return a.x * b.y - a.y * b.x;
}

inline static SummaSpitflatVec2 summa_spitflat__rot_vec(SummaSpitflatRot q, SummaSpitflatVec2 v) {
    return (SummaSpitflatVec2){.x = q.c * v.x - q.s * v.y, .y = q.s * v.x + q.c * v.y};
}

inline static SummaSpitflatVec2 summa_spitflat__rot_inv_vec(SummaSpitflatRot q, SummaSpitflatVec2 v) {
    return (SummaSpitflatVec2){.x = q.c * v.x + q.s * v.y, .y = -q.s * v.x + q.c * v.y};
}

inline static SummaSpitflatVec2 summa_spitflat__xf_point(SummaSpitflatTransform xf, SummaSpitflatVec2 v) {
    return (SummaSpitflatVec2){
        .x = xf.p.x + (xf.q.c * v.x - xf.q.s * v.y),
        .y = xf.p.y + (xf.q.s * v.x + xf.q.c * v.y),
    };
}

inline static SummaSpitflatVec2 summa_spitflat__xf_inv_point(SummaSpitflatTransform xf, SummaSpitflatVec2 v) {
    double dx = v.x - xf.p.x;
    double dy = v.y - xf.p.y;
    return (SummaSpitflatVec2){
        .x = xf.q.c * dx + xf.q.s * dy,
        .y = -xf.q.s * dx + xf.q.c * dy,
    };
}

inline static bool summa_spitflat__aabb_overlaps(SummaSpitflatAabb a, SummaSpitflatAabb b) {
    return !(a.max.x < b.min.x || b.max.x < a.min.x || a.max.y < b.min.y || b.max.y < a.min.y);
}

inline static bool summa_spitflat__aabb_contains(SummaSpitflatAabb outer, SummaSpitflatAabb inner) {
    return outer.min.x <= inner.min.x && outer.min.y <= inner.min.y && inner.max.x <= outer.max.x &&
           inner.max.y <= outer.max.y;
}

inline static SummaSpitflatAabb summa_spitflat__aabb_union(SummaSpitflatAabb a, SummaSpitflatAabb b) {
    return (SummaSpitflatAabb){
        .min = {.x = a.min.x < b.min.x ? a.min.x : b.min.x, .y = a.min.y < b.min.y ? a.min.y : b.min.y},
        .max = {.x = a.max.x > b.max.x ? a.max.x : b.max.x, .y = a.max.y > b.max.y ? a.max.y : b.max.y},
    };
}

inline static double summa_spitflat__aabb_perimeter(SummaSpitflatAabb aabb) {
    return 2.0 * ((aabb.max.x - aabb.min.x) + (aabb.max.y - aabb.min.y));
}

inline static uint64_t summa_spitflat__pair_key(uint32_t idx_a, uint32_t idx_b) {
    return ((uint64_t)idx_a << 32u) | (uint64_t)idx_b;
}

inline static uint64_t summa_spitflat__hash_pair(uint64_t key) {
    key ^= key >> 30u;
    key *= UINT64_C(0xbf58476d1ce4e5b9);
    key ^= key >> 27u;
    key *= UINT64_C(0x94d049bb133111eb);
    key ^= key >> 31u;
    return key;
}

inline static uint32_t summa_spitflat__ctz32(uint32_t x) {
    static const uint8_t debruijn[32] = {0u,  1u,  28u, 2u,  29u, 14u, 24u, 3u, 30u, 22u, 20u, 15u, 25u, 17u, 4u,  8u,
                                         31u, 27u, 13u, 23u, 21u, 19u, 16u, 7u, 26u, 12u, 18u, 6u,  11u, 5u,  10u, 9u};
    uint32_t             lsb          = x & (0u - x);
    return (uint32_t)debruijn[(uint32_t)(lsb * UINT32_C(0x077CB531)) >> 27u];
}

/* ── Internal World Structures ───────────────────────────────────────────── */

typedef struct {
    float vx;
    float vy;
    float w;
    float pad;
} SummaSpitflat__SolverVel;

typedef struct {
    uint32_t          generation;
    uint32_t          category_bits;
    uint32_t          mask_bits;
    uint32_t          non_colliding_joint_count;
    uint32_t          mouse_joint_count;
    uint8_t           alive;
    uint8_t           type;
    uint8_t           is_sensor;
    uint8_t           is_sleeping;
    uint8_t           is_active;
    uint8_t           is_axis_box;
    uint8_t           shape_type;
    uint8_t           circle_at_origin;
    uint8_t           fixed_rotation;
    uint8_t           can_sleep;
    uint8_t           is_bullet;
    uint8_t           ccd_handled;
    SummaSpitflatAabb tight_aabb;

    SummaSpitflatTransform xf;
    double                 geom_x;
    double                 geom_y;
    double                 geom_r;
    double                 inner_radius;
    double                 bounding_radius;
    SummaSpitflatVec2      local_center;
    SummaSpitflatVec2      world_center;
    SummaSpitflatVec2      linear_velocity;
    double                 angular_velocity;
    double                 angle;
    double                 inv_mass;
    double                 inv_inertia;
    double                 friction;
    double                 restitution;
    double                 gravity_scale;
    double                 linear_damping;
    double                 angular_damping;
    SummaSpitflatVec2      force;
    double                 torque;
    double                 sleep_timer;
    double                 mass;
    double                 inertia;
    double                 density;
    double                 custom_mass;
    double                 custom_inertia;
    void*                  user_data;
} SummaSpitflat__Body;

typedef struct {
    SummaSpitflatVec2 local_anchor_a;
    SummaSpitflatVec2 local_anchor_b;
    double            reference_angle;
    SummaSpitflatVec2 r_a;
    SummaSpitflatVec2 r_b;
    double            k_inv[2][2];
    double            bias_x;
    double            bias_y;
    double            motor_mass;
    double            motor_eff;
    double            motor_gamma;
    double            impulse_x;
    double            impulse_y;
    double            motor_impulse;
    double            lower_impulse;
    double            upper_impulse;
    double            angle;
    int               limit_state;
    bool              has_k_inv;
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
    int               limit_state; /* 0 = inactive, 1 = lower, 2 = upper, 3 = locked/exact */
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
    double            k_inv_2x2[2][2];
    double            k_inv_3x3[3][3];
    double            gamma;
    double            bias_x;
    double            bias_y;
    double            bias_w;
    double            impulse_x;
    double            impulse_y;
    double            impulse_w;
    bool              use_2x2;
    bool              has_inv;
} SummaSpitflat__WeldSolver;

typedef struct {
    SummaSpitflatVec2 r_b;
    double            k_inv[2][2];
    double            gamma;
    SummaSpitflatVec2 bias;
    SummaSpitflatVec2 impulse;
    double            max_impulse;
    bool              has_k_inv;
} SummaSpitflat__MouseSolver;

typedef struct {
    SummaSpitflatVec2 r_a;
    SummaSpitflatVec2 r_b;
    SummaSpitflatVec2 axis;
    SummaSpitflatVec2 perp;
    double            s1;
    double            s2;
    double            a1;
    double            a2;
    double            k_inv[2][2];
    double            bias_perp;
    double            bias_ang;
    double            axial_mass;
    double            motor_eff;
    double            motor_gamma;
    double            translation;
    double            impulse_perp;
    double            impulse_ang;
    double            motor_impulse;
    double            lower_impulse;
    double            upper_impulse;
    int               limit_state; /* 0 = inactive, 1 = lower, 2 = upper, 3 = locked */
    bool              has_k_inv;
} SummaSpitflat__PrismaticSolver;

typedef struct {
    bool                  alive;
    uint32_t              generation;
    SummaSpitflatJointDef def;
    uint32_t              idx_a;
    uint32_t              idx_b;
    bool                  active_solver;
    double                reaction_impulse;
    double                substep_impulse;
    union {
        SummaSpitflat__RevoluteSolver  revolute;
        SummaSpitflat__DistanceSolver  distance;
        SummaSpitflat__SpringSolver    spring;
        SummaSpitflat__WeldSolver      weld;
        SummaSpitflat__MouseSolver     mouse;
        SummaSpitflat__PrismaticSolver prismatic;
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
    uint32_t*               body_proxy;
    uint32_t*               build_indices;
    uint32_t                root;
    uint32_t                node_count;
    uint32_t                node_cap;
    uint32_t                free_list;
    uint32_t                body_proxy_cap;
    uint32_t                build_cap;
    bool                    dirty;
} SummaSpitflat__Bvh;

typedef struct {
    double   min_x;
    double   max_x;
    double   min_y;
    double   max_y;
    uint32_t body_idx;
    uint32_t is_active;
} SummaSpitflat__SapEntry;

typedef struct {
    float    min_x;
    float    max_x;
    float    min_y;
    float    max_y;
    uint32_t body_idx;
    uint32_t cell_id; /* bit 31 = is_active, bits 0..30 = row-major cell index */
} SummaSpitflat__GridItem;

typedef struct {
    uint64_t key;
    uint32_t idx;
} SummaSpitflat__PairSlot;

typedef struct {
    uint64_t              pair_key;
    uint32_t              idx_a;
    uint32_t              idx_b;
    uint32_t              touched_stamp;
    uint32_t              created_step_stamp;
    uint8_t               touching;
    SummaSpitflatVec2     local_points_a[SUMMA_SPITFLAT_MAX_MANIFOLD_POINTS];
    SummaSpitflatVec2     local_points_b[SUMMA_SPITFLAT_MAX_MANIFOLD_POINTS];
    SummaSpitflatManifold manifold;
} SummaSpitflat__ManifoldEntry;

typedef struct {
    uint32_t manifold_idx;
    uint32_t idx_a;
    uint32_t idx_b;
    uint32_t pad;
    double   nx;
    double   ny;
    double   friction;
    double   mA;
    double   iA;
    double   mB;
    double   iB;
    double   rn_a;
    double   rn_b;
    double   rt_a;
    double   rt_b;
    double   normal_mass;
    double   tangent_mass;
    double   vel_bias;
    double   normal_imp;
    double   tangent_imp;
} SummaSpitflat__SolverContact1;

typedef struct {
    uint32_t manifold_idx;
    uint32_t idx_a;
    uint32_t idx_b;
    uint32_t use_block;
    double   nx;
    double   ny;
    double   friction;
    double   mA;
    double   iA;
    double   mB;
    double   iB;
    double   rn_a0;
    double   rn_b0;
    double   rt_a0;
    double   rt_b0;
    double   normal_mass0;
    double   tangent_mass0;
    double   vel_bias0;
    double   normal_imp0;
    double   tangent_imp0;
    double   rn_a1;
    double   rn_b1;
    double   rt_a1;
    double   rt_b1;
    double   normal_mass1;
    double   tangent_mass1;
    double   vel_bias1;
    double   normal_imp1;
    double   tangent_imp1;
    double   k00;
    double   k01;
    double   k11;
    double   kinv00;
    double   kinv01;
    double   kinv11;
} SummaSpitflat__SolverContact2;

#define SUMMA_SPITFLAT__SOLVER_COLORS 16u

typedef struct {
    uint32_t manifold_idx[4];
    uint32_t idx_a[4];
    uint32_t idx_b[4];
    float    nx[4];
    float    ny[4];
    float    friction[4];
    float    mA[4];
    float    mB[4];
    float    rn_a[4];
    float    rn_b[4];
    float    rt_a[4];
    float    rt_b[4];
    float    cross_nt[4];
    float    iA_rn_a[4];
    float    iB_rn_b[4];
    float    iA_rt_a[4];
    float    iB_rt_b[4];
    float    normal_mass[4];
    float    tangent_mass[4];
    float    vel_bias[4];
    float    normal_imp[4];
    float    tangent_imp[4];
} SummaSpitflat__SolverC1x4;

typedef struct {
    uint32_t manifold_idx[4];
    uint32_t idx_a[4];
    uint32_t idx_b[4];
    float    nx[4];
    float    ny[4];
    float    friction[4];
    float    mA[4];
    float    mB[4];
    float    mAB[4];
    float    rn_a0[4];
    float    rn_b0[4];
    float    rt_a0[4];
    float    rt_b0[4];
    float    iA_rn_a0[4];
    float    iB_rn_b0[4];
    float    iA_rt_a0[4];
    float    iB_rt_b0[4];
    float    normal_mass0[4];
    float    tangent_mass0[4];
    float    vel_bias0[4];
    float    normal_imp0[4];
    float    tangent_imp0[4];
    float    rn_a1[4];
    float    rn_b1[4];
    float    rt_a1[4];
    float    rt_b1[4];
    float    iA_rn_a1[4];
    float    iB_rn_b1[4];
    float    iA_rt_a1[4];
    float    iB_rt_b1[4];
    float    normal_mass1[4];
    float    tangent_mass1[4];
    float    vel_bias1[4];
    float    normal_imp1[4];
    float    tangent_imp1[4];
    float    k00[4];
    float    k01[4];
    float    k11[4];
    float    kinv00[4];
    float    kinv01[4];
    float    kinv11[4];
} SummaSpitflat__SolverC2x4;

typedef struct {
    SummaSpitflatContactEvent* events;
    uint32_t                   event_count;
    uint32_t                   event_cap;
    bool                       dirty;
} SummaSpitflat__EventCache;

struct SummaSpitflatWorld_t {
    SummaSpitflatWorldConfig config;

    SummaSpitflat__Body*      bodies;
    SummaSpitflatShape*       body_shapes;
    SummaSpitflat__SolverVel* solver_vels;
    uint32_t*                 body_color_mask;
    uint32_t                  body_color_cap;
    uint32_t                  body_cap;
    uint32_t                  body_used;
    uint32_t                  body_count;
    uint32_t                  sleeping_body_count;
    uint32_t*                 free_bodies;
    uint32_t                  free_body_count;
    uint32_t                  free_body_cap;

    uint32_t* active_bodies;
    uint32_t  active_body_count;
    uint32_t  awake_dyn_count;
    uint32_t  active_body_cap;
    bool      active_bodies_dirty;

    SummaSpitflat__Joint* joints;
    uint32_t              joint_cap;
    uint32_t              joint_used;
    uint32_t              joint_count;
    uint32_t              mouse_joint_count;
    uint32_t*             free_joints;
    uint32_t              free_joint_count;
    uint32_t              free_joint_cap;

    uint32_t* active_joints;
    uint32_t  active_joint_count;
    uint32_t  active_joint_cap;

    uint64_t* blocked_joint_pairs;
    uint32_t  blocked_joint_pair_count;
    uint32_t  blocked_joint_pair_cap;

    SummaSpitflat__Bvh*      bvh;
    uint32_t*                bvh_stack;
    uint32_t                 bvh_stack_cap;
    SummaSpitflat__SapEntry* sap_entries;
    uint32_t                 sap_count;
    uint32_t                 sap_cap;
    bool                     sap_dirty;

    SummaSpitflat__GridItem* grid_raw;
    SummaSpitflat__GridItem* grid_sorted;
    uint32_t*                grid_large;
    uint32_t                 grid_body_cap;
    uint32_t*                grid_head;
    uint32_t*                grid_off;
    uint32_t                 grid_cell_cap;

    SummaSpitflat__ManifoldEntry* manifolds;
    uint32_t                      manifold_count;
    uint32_t                      active_manifold_count;
    uint32_t                      manifold_cap;

    SummaSpitflat__PairSlot* pair_map;
    uint32_t                 pair_map_cap;

    uint32_t substep_stamp;
    uint32_t step_stamp;
    bool     partition_dirty;
    bool     wake_dirty;

    SummaSpitflat__SolverContact1* solver_contacts1;
    uint32_t                       solver_contact1_count;
    uint32_t                       solver_contact1_cap;

    SummaSpitflat__SolverContact2* solver_contacts2;
    uint32_t                       solver_contact2_count;
    uint32_t                       solver_contact2_cap;

    SummaSpitflat__SolverC1x4* solver_c1x4;
    uint32_t                   solver_c1x4_count;
    uint32_t                   solver_c1x4_cap;

    SummaSpitflat__SolverC2x4* solver_c2x4;
    uint32_t                   solver_c2x4_count;
    uint32_t                   solver_c2x4_cap;

    SummaSpitflatContactEvent* ended_events;
    uint32_t                   ended_event_count;
    uint32_t                   ended_event_cap;

    SummaSpitflat__EventCache* event_cache;

    /* Scratch buffers for wake BFS and Union-Find sleeping to avoid per-step mallocs */
    uint8_t*  visited;
    uint32_t* queue;
    uint32_t* island;
    uint32_t* body_adj_head;
    uint32_t* body_adj_next;
    uint32_t* body_adj_to;
    uint32_t* uf_parent;
    uint8_t*  uf_can_sleep;
    double*   uf_min_sleep;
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
        return (SummaSpitflatAabb){.min = xf.p, .max = xf.p};
    }
    SummaSpitflatVec2 vmin = summa_spitflat__xf_point(xf, poly->vertices[0]);
    SummaSpitflatVec2 vmax = vmin;
    for (uint32_t i = 1u; i < poly->count; i++) {
        SummaSpitflatVec2 v = summa_spitflat__xf_point(xf, poly->vertices[i]);
        if (v.x < vmin.x) {
            vmin.x = v.x;
        } else if (v.x > vmax.x) {
            vmax.x = v.x;
        }
        if (v.y < vmin.y) {
            vmin.y = v.y;
        } else if (v.y > vmax.y) {
            vmax.y = v.y;
        }
    }
    return (SummaSpitflatAabb){.min = vmin, .max = vmax};
}

inline static SummaSpitflatAabb summa_spitflat__shape_compute_aabb_fast(const SummaSpitflatShape* shape,
                                                                        uint8_t                   is_axis_box,
                                                                        SummaSpitflatTransform    xf) {
    if (is_axis_box != 0u) {
        double ex = fabs(xf.q.c) * shape->data.polygon.hx + fabs(xf.q.s) * shape->data.polygon.hy;
        double ey = fabs(xf.q.s) * shape->data.polygon.hx + fabs(xf.q.c) * shape->data.polygon.hy;
        return (SummaSpitflatAabb){
            .min = {.x = xf.p.x - ex, .y = xf.p.y - ey},
            .max = {.x = xf.p.x + ex, .y = xf.p.y + ey},
        };
    }
    if (shape->type == SUMMA_SPITFLAT_SHAPE_CIRCLE) {
        SummaSpitflatVec2 c = summa_spitflat__xf_point(xf, shape->data.circle.center);
        double            r = shape->data.circle.radius;
        return (SummaSpitflatAabb){
            .min = {.x = c.x - r, .y = c.y - r},
            .max = {.x = c.x + r, .y = c.y + r},
        };
    }
    if (shape->type == SUMMA_SPITFLAT_SHAPE_BOX || shape->type == SUMMA_SPITFLAT_SHAPE_POLYGON) {
        return summa_spitflat__polygon_aabb(&shape->data.polygon, xf);
    }
    if (shape->type == SUMMA_SPITFLAT_SHAPE_CAPSULE) {
        SummaSpitflatVec2 p1 = summa_spitflat__xf_point(xf, shape->data.capsule.p1);
        SummaSpitflatVec2 p2 = summa_spitflat__xf_point(xf, shape->data.capsule.p2);
        double            r  = shape->data.capsule.radius;
        return (SummaSpitflatAabb){
            .min = {.x = summa_spitflat__min(p1.x, p2.x) - r, .y = summa_spitflat__min(p1.y, p2.y) - r},
            .max = {.x = summa_spitflat__max(p1.x, p2.x) + r, .y = summa_spitflat__max(p1.y, p2.y) + r},
        };
    }
    SummaSpitflatVec2 p1 = summa_spitflat__xf_point(xf, shape->data.segment.p1);
    SummaSpitflatVec2 p2 = summa_spitflat__xf_point(xf, shape->data.segment.p2);
    return (SummaSpitflatAabb){
        .min = {.x = summa_spitflat__min(p1.x, p2.x), .y = summa_spitflat__min(p1.y, p2.y)},
        .max = {.x = summa_spitflat__max(p1.x, p2.x), .y = summa_spitflat__max(p1.y, p2.y)},
    };
}

inline static SummaSpitflatAabb
summa_spitflat__shape_compute_aabb_body(const SummaSpitflat__Body* b, const SummaSpitflatShape* shapes, uint32_t bi) {
    SummaSpitflatTransform xf = b->xf;
    if (b->is_axis_box != 0u) {
        double ex = fabs(xf.q.c) * b->geom_x + fabs(xf.q.s) * b->geom_y;
        double ey = fabs(xf.q.s) * b->geom_x + fabs(xf.q.c) * b->geom_y;
        return (SummaSpitflatAabb){
            .min = {.x = xf.p.x - ex, .y = xf.p.y - ey},
            .max = {.x = xf.p.x + ex, .y = xf.p.y + ey},
        };
    }
    if (b->shape_type == SUMMA_SPITFLAT_SHAPE_CIRCLE) {
        double cx = b->circle_at_origin != 0u ? xf.p.x : (xf.p.x + (xf.q.c * b->geom_x - xf.q.s * b->geom_y));
        double cy = b->circle_at_origin != 0u ? xf.p.y : (xf.p.y + (xf.q.s * b->geom_x + xf.q.c * b->geom_y));
        double r  = b->geom_r;
        return (SummaSpitflatAabb){
            .min = {.x = cx - r, .y = cy - r},
            .max = {.x = cx + r, .y = cy + r},
        };
    }
    return summa_spitflat__shape_compute_aabb_fast(&shapes[bi], b->is_axis_box, xf);
}

SummaSpitflatAabb summa_spitflat_shape_compute_aabb(const SummaSpitflatShape* shape, SummaSpitflatTransform xf) {
    if (!shape) {
        return (SummaSpitflatAabb){};
    }
    return summa_spitflat__shape_compute_aabb_fast(shape, 0u, xf);
}

/* ── 2D Dynamic AABB Tree (BVH) ──────────────────────────────────────────── */

static void summa_spitflat__bvh_init(SummaSpitflat__Bvh* bvh) {
    bvh->nodes          = nullptr;
    bvh->body_proxy     = nullptr;
    bvh->build_indices  = nullptr;
    bvh->root           = SUMMA_SPITFLAT__NULL_IDX;
    bvh->node_count     = 0u;
    bvh->node_cap       = 0u;
    bvh->free_list      = SUMMA_SPITFLAT__NULL_IDX;
    bvh->body_proxy_cap = 0u;
    bvh->build_cap      = 0u;
    bvh->dirty          = false;
}

static void summa_spitflat__bvh_free(SummaSpitflat__Bvh* bvh) {
    free(bvh->nodes);
    free(bvh->body_proxy);
    free(bvh->build_indices);
    bvh->nodes          = nullptr;
    bvh->body_proxy     = nullptr;
    bvh->build_indices  = nullptr;
    bvh->root           = SUMMA_SPITFLAT__NULL_IDX;
    bvh->node_count     = 0u;
    bvh->node_cap       = 0u;
    bvh->free_list      = SUMMA_SPITFLAT__NULL_IDX;
    bvh->body_proxy_cap = 0u;
    bvh->build_cap      = 0u;
    bvh->dirty          = false;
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
            a->aabb           = summa_spitflat__aabb_union(b->aabb, g->aabb);
            c->aabb           = summa_spitflat__aabb_union(a->aabb, f->aabb);
            a->height         = 1 + (b->height > g->height ? b->height : g->height);
            c->height         = 1 + (a->height > f->height ? a->height : f->height);
        } else {
            c->child2         = i_g;
            a->child2         = i_f;
            f->parent_or_next = i_a;
            a->aabb           = summa_spitflat__aabb_union(b->aabb, f->aabb);
            c->aabb           = summa_spitflat__aabb_union(a->aabb, g->aabb);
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
            a->aabb           = summa_spitflat__aabb_union(c->aabb, e->aabb);
            b->aabb           = summa_spitflat__aabb_union(a->aabb, d->aabb);
            a->height         = 1 + (c->height > e->height ? c->height : e->height);
            b->height         = 1 + (a->height > d->height ? a->height : d->height);
        } else {
            b->child2         = i_e;
            a->child1         = i_d;
            d->parent_or_next = i_a;
            a->aabb           = summa_spitflat__aabb_union(c->aabb, d->aabb);
            b->aabb           = summa_spitflat__aabb_union(a->aabb, e->aabb);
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

    SummaSpitflat__BvhNode* nodes     = bvh->nodes;
    SummaSpitflatAabb       leaf_aabb = nodes[leaf].aabb;
    uint32_t                index     = bvh->root;
    while (nodes[index].child1 != SUMMA_SPITFLAT__NULL_IDX) {
        uint32_t c1 = nodes[index].child1;
        uint32_t c2 = nodes[index].child2;

        double            area          = summa_spitflat__aabb_perimeter(nodes[index].aabb);
        SummaSpitflatAabb combined      = summa_spitflat__aabb_union(nodes[index].aabb, leaf_aabb);
        double            combined_area = summa_spitflat__aabb_perimeter(combined);
        double            cost          = 2.0 * combined_area;
        double            inherit_cost  = 2.0 * (combined_area - area);

        SummaSpitflatAabb u1    = summa_spitflat__aabb_union(leaf_aabb, nodes[c1].aabb);
        double            cost1 = summa_spitflat__aabb_perimeter(u1) + inherit_cost;
        if (nodes[c1].child1 != SUMMA_SPITFLAT__NULL_IDX) {
            cost1 -= summa_spitflat__aabb_perimeter(nodes[c1].aabb);
        }

        SummaSpitflatAabb u2    = summa_spitflat__aabb_union(leaf_aabb, nodes[c2].aabb);
        double            cost2 = summa_spitflat__aabb_perimeter(u2) + inherit_cost;
        if (nodes[c2].child1 != SUMMA_SPITFLAT__NULL_IDX) {
            cost2 -= summa_spitflat__aabb_perimeter(nodes[c2].aabb);
        }

        if (cost < cost1 && cost < cost2) {
            break;
        }
        index = (cost1 < cost2) ? c1 : c2;
    }

    uint32_t sibling    = index;
    uint32_t old_parent = nodes[sibling].parent_or_next;
    uint32_t new_parent = summa_spitflat__bvh_alloc_node(bvh);
    if (new_parent == SUMMA_SPITFLAT__NULL_IDX) {
        return;
    }
    nodes = bvh->nodes;

    nodes[new_parent].parent_or_next = old_parent;
    nodes[new_parent].aabb           = summa_spitflat__aabb_union(leaf_aabb, nodes[sibling].aabb);
    nodes[new_parent].height         = nodes[sibling].height + 1;
    nodes[new_parent].child1         = sibling;
    nodes[new_parent].child2         = leaf;
    nodes[sibling].parent_or_next    = new_parent;
    nodes[leaf].parent_or_next       = new_parent;

    if (old_parent != SUMMA_SPITFLAT__NULL_IDX) {
        if (nodes[old_parent].child1 == sibling) {
            nodes[old_parent].child1 = new_parent;
        } else {
            nodes[old_parent].child2 = new_parent;
        }
    } else {
        bvh->root = new_parent;
    }

    index = nodes[leaf].parent_or_next;
    while (index != SUMMA_SPITFLAT__NULL_IDX) {
        index               = summa_spitflat__bvh_balance(bvh, index);
        uint32_t c1         = nodes[index].child1;
        uint32_t c2         = nodes[index].child2;
        int32_t  h1         = nodes[c1].height;
        int32_t  h2         = nodes[c2].height;
        nodes[index].height = 1 + (h1 > h2 ? h1 : h2);
        nodes[index].aabb   = summa_spitflat__aabb_union(nodes[c1].aabb, nodes[c2].aabb);
        index               = nodes[index].parent_or_next;
    }
}

static void summa_spitflat__bvh_remove_leaf(SummaSpitflat__Bvh* bvh, uint32_t leaf) {
    if (leaf == bvh->root) {
        bvh->root = SUMMA_SPITFLAT__NULL_IDX;
        return;
    }

    SummaSpitflat__BvhNode* nodes       = bvh->nodes;
    uint32_t                parent      = nodes[leaf].parent_or_next;
    uint32_t                grandparent = nodes[parent].parent_or_next;
    uint32_t                sibling     = (nodes[parent].child1 == leaf) ? nodes[parent].child2 : nodes[parent].child1;

    if (grandparent != SUMMA_SPITFLAT__NULL_IDX) {
        if (nodes[grandparent].child1 == parent) {
            nodes[grandparent].child1 = sibling;
        } else {
            nodes[grandparent].child2 = sibling;
        }
        nodes[sibling].parent_or_next = grandparent;
        summa_spitflat__bvh_free_node(bvh, parent);

        uint32_t index = grandparent;
        while (index != SUMMA_SPITFLAT__NULL_IDX) {
            index               = summa_spitflat__bvh_balance(bvh, index);
            uint32_t c1         = nodes[index].child1;
            uint32_t c2         = nodes[index].child2;
            int32_t  h1         = nodes[c1].height;
            int32_t  h2         = nodes[c2].height;
            nodes[index].height = 1 + (h1 > h2 ? h1 : h2);
            nodes[index].aabb   = summa_spitflat__aabb_union(nodes[c1].aabb, nodes[c2].aabb);
            index               = nodes[index].parent_or_next;
        }
    } else {
        bvh->root                     = sibling;
        nodes[sibling].parent_or_next = SUMMA_SPITFLAT__NULL_IDX;
        summa_spitflat__bvh_free_node(bvh, parent);
    }
}

static uint32_t summa_spitflat__bvh_build_range(SummaSpitflat__Bvh*       bvh,
                                                const SummaSpitflatWorld* world,
                                                uint32_t                  start,
                                                uint32_t                  end) {
    uint32_t id = bvh->node_count++;
    uint32_t n  = end - start;

    if (n == 1u) {
        uint32_t                   bi   = bvh->build_indices[start];
        const SummaSpitflat__Body* b    = &world->bodies[bi];
        SummaSpitflatAabb          aabb = b->tight_aabb;
        double margin                   = (b->type == SUMMA_SPITFLAT_BODY_STATIC) ? 0.0 : world->config.bvh_fat_margin;
        if (margin > 0.0) {
            aabb.min.x -= margin;
            aabb.min.y -= margin;
            aabb.max.x += margin;
            aabb.max.y += margin;
        }
        bvh->nodes[id] = (SummaSpitflat__BvhNode){
            .aabb           = aabb,
            .parent_or_next = SUMMA_SPITFLAT__NULL_IDX,
            .child1         = SUMMA_SPITFLAT__NULL_IDX,
            .child2         = SUMMA_SPITFLAT__NULL_IDX,
            .height         = 0,
            .body_index     = bi,
        };
        bvh->body_proxy[bi] = id;
        return id;
    }

    const SummaSpitflat__Body* bodies = world->bodies;
    uint32_t*                  ind    = bvh->build_indices;
    double                     cmin_x = DBL_MAX;
    double                     cmin_y = DBL_MAX;
    double                     cmax_x = -DBL_MAX;
    double                     cmax_y = -DBL_MAX;

    for (uint32_t i = start; i < end; i++) {
        SummaSpitflatAabb ab = bodies[ind[i]].tight_aabb;
        double            cx = 0.5 * (ab.min.x + ab.max.x);
        double            cy = 0.5 * (ab.min.y + ab.max.y);
        if (cx < cmin_x) {
            cmin_x = cx;
        }
        if (cx > cmax_x) {
            cmax_x = cx;
        }
        if (cy < cmin_y) {
            cmin_y = cy;
        }
        if (cy > cmax_y) {
            cmax_y = cy;
        }
    }

    int      axis   = ((cmax_x - cmin_x) >= (cmax_y - cmin_y)) ? 0 : 1;
    double   c_lo   = axis == 0 ? cmin_x : cmin_y;
    double   c_hi   = axis == 0 ? cmax_x : cmax_y;
    double   extent = c_hi - c_lo;
    uint32_t mid    = start + n / 2u;

    if (extent > 1e-12) {
        if (n <= 8u) {
            double   split_val = 0.5 * (c_lo + c_hi);
            uint32_t lo        = start;
            uint32_t hi        = end;
            while (lo < hi) {
                SummaSpitflatAabb ab = bodies[ind[lo]].tight_aabb;
                double            c  = axis == 0 ? 0.5 * (ab.min.x + ab.max.x) : 0.5 * (ab.min.y + ab.max.y);
                if (c < split_val) {
                    lo++;
                } else {
                    hi--;
                    uint32_t tmp = ind[lo];
                    ind[lo]      = ind[hi];
                    ind[hi]      = tmp;
                }
            }
            if (lo > start && lo < end) {
                mid = lo;
            }
        } else {
            uint32_t          bin_count[8] = {};
            SummaSpitflatAabb bin_aabb[8]  = {};
            double            scale        = 8.0 / extent;

            for (uint32_t i = start; i < end; i++) {
                SummaSpitflatAabb ab = bodies[ind[i]].tight_aabb;
                double            c  = axis == 0 ? 0.5 * (ab.min.x + ab.max.x) : 0.5 * (ab.min.y + ab.max.y);
                int               bi = (int)((c - c_lo) * scale);
                if (bi < 0) {
                    bi = 0;
                } else if (bi > 7) {
                    bi = 7;
                }
                if (bin_count[bi] == 0u) {
                    bin_aabb[bi] = ab;
                } else {
                    bin_aabb[bi] = summa_spitflat__aabb_union(bin_aabb[bi], ab);
                }
                bin_count[bi]++;
            }

            uint32_t          right_count[8] = {};
            SummaSpitflatAabb right_aabb[8]  = {};
            uint32_t          rcnt           = 0u;
            SummaSpitflatAabb rbox           = {};
            for (int b = 7; b >= 1; b--) {
                if (bin_count[b] > 0u) {
                    rbox = (rcnt == 0u) ? bin_aabb[b] : summa_spitflat__aabb_union(rbox, bin_aabb[b]);
                    rcnt += bin_count[b];
                }
                right_count[b] = rcnt;
                right_aabb[b]  = rbox;
            }

            double            best_cost = DBL_MAX;
            int               best_bin  = -1;
            uint32_t          lcnt      = 0u;
            SummaSpitflatAabb lbox      = {};
            for (int b = 0; b < 7; b++) {
                if (bin_count[b] > 0u) {
                    lbox = (lcnt == 0u) ? bin_aabb[b] : summa_spitflat__aabb_union(lbox, bin_aabb[b]);
                    lcnt += bin_count[b];
                }
                uint32_t rc = right_count[b + 1];
                if (lcnt > 0u && rc > 0u) {
                    double cost = (double)lcnt * summa_spitflat__aabb_perimeter(lbox) +
                                  (double)rc * summa_spitflat__aabb_perimeter(right_aabb[b + 1]);
                    if (cost < best_cost) {
                        best_cost = cost;
                        best_bin  = b;
                    }
                }
            }

            if (best_bin >= 0) {
                uint32_t lo = start;
                uint32_t hi = end;
                while (lo < hi) {
                    SummaSpitflatAabb ab = bodies[ind[lo]].tight_aabb;
                    double            c  = axis == 0 ? 0.5 * (ab.min.x + ab.max.x) : 0.5 * (ab.min.y + ab.max.y);
                    int               bi = (int)((c - c_lo) * scale);
                    if (bi < 0) {
                        bi = 0;
                    } else if (bi > 7) {
                        bi = 7;
                    }
                    if (bi <= best_bin) {
                        lo++;
                    } else {
                        hi--;
                        uint32_t tmp = ind[lo];
                        ind[lo]      = ind[hi];
                        ind[hi]      = tmp;
                    }
                }
                if (lo > start && lo < end) {
                    mid = lo;
                }
            }
        }
    }

    uint32_t c1                   = summa_spitflat__bvh_build_range(bvh, world, start, mid);
    uint32_t c2                   = summa_spitflat__bvh_build_range(bvh, world, mid, end);
    bvh->nodes[c1].parent_or_next = id;
    bvh->nodes[c2].parent_or_next = id;
    int32_t h1                    = bvh->nodes[c1].height;
    int32_t h2                    = bvh->nodes[c2].height;
    bvh->nodes[id].parent_or_next = SUMMA_SPITFLAT__NULL_IDX;
    bvh->nodes[id].child1         = c1;
    bvh->nodes[id].child2         = c2;
    bvh->nodes[id].height         = 1 + (h1 > h2 ? h1 : h2);
    bvh->nodes[id].aabb           = summa_spitflat__aabb_union(bvh->nodes[c1].aabb, bvh->nodes[c2].aabb);
    bvh->nodes[id].body_index     = SUMMA_SPITFLAT__NULL_IDX;
    return id;
}

static void summa_spitflat__bvh_rebuild(SummaSpitflat__Bvh* bvh, const SummaSpitflatWorld* world) {
    if (world->body_used > bvh->body_proxy_cap) {
        uint32_t  new_cap = world->body_cap > 0u ? world->body_cap : world->body_used;
        uint32_t* next    = (uint32_t*)summa_spitflat__realloc_array(bvh->body_proxy, new_cap, sizeof(*next));
        if (!next) {
            return;
        }
        bvh->body_proxy     = next;
        bvh->body_proxy_cap = new_cap;
    }
    for (uint32_t i = 0u; i < world->body_used; i++) {
        bvh->body_proxy[i] = SUMMA_SPITFLAT__NULL_IDX;
    }

    if (world->body_count == 0u) {
        bvh->root       = SUMMA_SPITFLAT__NULL_IDX;
        bvh->node_count = 0u;
        bvh->free_list  = bvh->node_cap > 0u ? 0u : SUMMA_SPITFLAT__NULL_IDX;
        for (uint32_t i = 0u; i < bvh->node_cap; i++) {
            bvh->nodes[i].height         = -1;
            bvh->nodes[i].parent_or_next = (i + 1u < bvh->node_cap) ? (i + 1u) : SUMMA_SPITFLAT__NULL_IDX;
            bvh->nodes[i].child1         = SUMMA_SPITFLAT__NULL_IDX;
            bvh->nodes[i].child2         = SUMMA_SPITFLAT__NULL_IDX;
            bvh->nodes[i].body_index     = SUMMA_SPITFLAT__NULL_IDX;
        }
        bvh->dirty = false;
        return;
    }

    if (world->body_count > bvh->build_cap) {
        uint32_t  new_cap = world->body_cap > 0u ? world->body_cap : world->body_count;
        uint32_t* next    = (uint32_t*)summa_spitflat__realloc_array(bvh->build_indices, new_cap, sizeof(*next));
        if (!next) {
            return;
        }
        bvh->build_indices = next;
        bvh->build_cap     = new_cap;
    }

    uint32_t count = 0u;
    for (uint32_t i = 0u; i < world->body_used; i++) {
        if (world->bodies[i].alive != 0u) {
            bvh->build_indices[count++] = i;
        }
    }
    if (count == 0u) {
        bvh->root       = SUMMA_SPITFLAT__NULL_IDX;
        bvh->node_count = 0u;
        bvh->dirty      = false;
        return;
    }

    uint32_t need_nodes = count * 2u;
    if (need_nodes > bvh->node_cap) {
        uint32_t new_cap = bvh->node_cap > 0u ? bvh->node_cap : 64u;
        while (new_cap < need_nodes) {
            new_cap *= 2u;
        }
        SummaSpitflat__BvhNode* next =
            (SummaSpitflat__BvhNode*)summa_spitflat__realloc_array(bvh->nodes, new_cap, sizeof(*next));
        if (!next) {
            return;
        }
        bvh->nodes    = next;
        bvh->node_cap = new_cap;
    }

    bvh->node_count = 0u;
    bvh->root       = summa_spitflat__bvh_build_range(bvh, world, 0u, count);

    if (bvh->node_count < bvh->node_cap) {
        bvh->free_list = bvh->node_count;
        for (uint32_t i = bvh->node_count; i < bvh->node_cap; i++) {
            bvh->nodes[i].height         = -1;
            bvh->nodes[i].parent_or_next = (i + 1u < bvh->node_cap) ? (i + 1u) : SUMMA_SPITFLAT__NULL_IDX;
            bvh->nodes[i].child1         = SUMMA_SPITFLAT__NULL_IDX;
            bvh->nodes[i].child2         = SUMMA_SPITFLAT__NULL_IDX;
            bvh->nodes[i].body_index     = SUMMA_SPITFLAT__NULL_IDX;
        }
    } else {
        bvh->free_list = SUMMA_SPITFLAT__NULL_IDX;
    }
    bvh->dirty = false;
}

static void summa_spitflat__bvh_move_proxy(
    SummaSpitflat__Bvh* bvh, uint32_t proxy, SummaSpitflatAabb tight_aabb, SummaSpitflatVec2 disp, double fat_margin) {
    if (proxy == SUMMA_SPITFLAT__NULL_IDX) {
        return;
    }
    if (summa_spitflat__aabb_contains(bvh->nodes[proxy].aabb, tight_aabb)) {
        return;
    }
    summa_spitflat__bvh_remove_leaf(bvh, proxy);
    SummaSpitflatAabb fat = {
        .min = {.x = tight_aabb.min.x - fat_margin, .y = tight_aabb.min.y - fat_margin},
        .max = {.x = tight_aabb.max.x + fat_margin, .y = tight_aabb.max.y + fat_margin},
    };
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

inline static bool summa_spitflat__ray_aabb_t(SummaSpitflatVec2 origin,
                                              SummaSpitflatVec2 inv_dir,
                                              SummaSpitflatVec2 neg_orig_inv,
                                              SummaSpitflatAabb aabb,
                                              double            max_dist,
                                              double*           out_tmin) {
    double tmin = 0.0;
    double tmax = max_dist;

    if (fabs(inv_dir.x) > 1e30) {
        if (origin.x < aabb.min.x || origin.x > aabb.max.x) {
            return false;
        }
    } else {
        double tx1 = aabb.min.x * inv_dir.x + neg_orig_inv.x;
        double tx2 = aabb.max.x * inv_dir.x + neg_orig_inv.x;
        double lo  = tx1 < tx2 ? tx1 : tx2;
        double hi  = tx1 > tx2 ? tx1 : tx2;
        tmin       = tmin > lo ? tmin : lo;
        tmax       = tmax < hi ? tmax : hi;
        if (tmax < tmin) {
            return false;
        }
    }

    if (fabs(inv_dir.y) > 1e30) {
        if (origin.y < aabb.min.y || origin.y > aabb.max.y) {
            return false;
        }
    } else {
        double ty1 = aabb.min.y * inv_dir.y + neg_orig_inv.y;
        double ty2 = aabb.max.y * inv_dir.y + neg_orig_inv.y;
        double lo  = ty1 < ty2 ? ty1 : ty2;
        double hi  = ty1 > ty2 ? ty1 : ty2;
        tmin       = tmin > lo ? tmin : lo;
        tmax       = tmax < hi ? tmax : hi;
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
    double dx     = b.x - a.x;
    double dy     = b.y - a.y;
    double len_sq = dx * dx + dy * dy;
    if (len_sq <= 1e-18) {
        if (out_t) {
            *out_t = 0.0;
        }
        return a;
    }
    double t = summa_spitflat__clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / len_sq, 0.0, 1.0);
    if (out_t) {
        *out_t = t;
    }
    return (SummaSpitflatVec2){.x = a.x + t * dx, .y = a.y + t * dy};
}

static double summa_spitflat__closest_points_segments(SummaSpitflatVec2  p1,
                                                      SummaSpitflatVec2  q1,
                                                      SummaSpitflatVec2  p2,
                                                      SummaSpitflatVec2  q2,
                                                      double*            out_s,
                                                      double*            out_t,
                                                      SummaSpitflatVec2* out_c1,
                                                      SummaSpitflatVec2* out_c2) {
    SummaSpitflatVec2 d1 = {.x = q1.x - p1.x, .y = q1.y - p1.y};
    SummaSpitflatVec2 d2 = {.x = q2.x - p2.x, .y = q2.y - p2.y};
    SummaSpitflatVec2 r  = {.x = p1.x - p2.x, .y = p1.y - p2.y};
    double            a  = summa_spitflat__dot(d1, d1);
    double            e  = summa_spitflat__dot(d2, d2);
    double            f  = summa_spitflat__dot(d2, r);
    double            s  = 0.0;
    double            t  = 0.0;

    if (a <= 1e-18 && e <= 1e-18) {
        *out_s    = 0.0;
        *out_t    = 0.0;
        *out_c1   = p1;
        *out_c2   = p2;
        double dx = p1.x - p2.x;
        double dy = p1.y - p2.y;
        return dx * dx + dy * dy;
    }
    if (a <= 1e-18) {
        s = 0.0;
        t = summa_spitflat__clamp(f / e, 0.0, 1.0);
    } else {
        double c = summa_spitflat__dot(d1, r);
        if (e <= 1e-18) {
            t = 0.0;
            s = summa_spitflat__clamp(-c / a, 0.0, 1.0);
        } else {
            double b     = summa_spitflat__dot(d1, d2);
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

    SummaSpitflatVec2 c1 = {.x = p1.x + s * d1.x, .y = p1.y + s * d1.y};
    SummaSpitflatVec2 c2 = {.x = p2.x + t * d2.x, .y = p2.y + t * d2.y};
    *out_s               = s;
    *out_t               = t;
    *out_c1              = c1;
    *out_c2              = c2;
    double dx            = c1.x - c2.x;
    double dy            = c1.y - c2.y;
    return dx * dx + dy * dy;
}

typedef struct {
    SummaSpitflatVec2 v;
    uint32_t          id;
} SummaSpitflat__ClipVertex;

inline static uint32_t summa_spitflat__clip_segment_to_line(const SummaSpitflat__ClipVertex v_in[2],
                                                            SummaSpitflatVec2               normal,
                                                            double                          offset,
                                                            uint32_t                        clip_edge,
                                                            SummaSpitflat__ClipVertex       v_out[2]) {
    uint32_t num_out = 0u;
    double   d0      = (normal.x * v_in[0].v.x + normal.y * v_in[0].v.y) - offset;
    double   d1      = (normal.x * v_in[1].v.x + normal.y * v_in[1].v.y) - offset;

    if (d0 >= 0.0) {
        v_out[num_out++] = v_in[0];
    }
    if (d1 >= 0.0) {
        v_out[num_out++] = v_in[1];
    }
    if ((d0 < 0.0 && d1 > 0.0) || (d0 > 0.0 && d1 < 0.0)) {
        if (num_out < 2u) {
            double interp    = d0 / (d0 - d1);
            v_out[num_out].v = (SummaSpitflatVec2){
                .x = v_in[0].v.x + interp * (v_in[1].v.x - v_in[0].v.x),
                .y = v_in[0].v.y + interp * (v_in[1].v.y - v_in[0].v.y),
            };
            v_out[num_out].id = (clip_edge << 8u) | (d0 > 0.0 ? 1u : 0u);
            num_out++;
        }
    }
    return num_out;
}

inline static bool summa_spitflat__collide_circle_circle(SummaSpitflatVec2      c_a,
                                                         double                 r_a,
                                                         SummaSpitflatVec2      c_b,
                                                         double                 r_b,
                                                         SummaSpitflatVec2      fallback_n,
                                                         uint32_t               feat_id,
                                                         SummaSpitflatManifold* out) {
    double dx      = c_b.x - c_a.x;
    double dy      = c_b.y - c_a.y;
    double dist_sq = dx * dx + dy * dy;
    double r_sum   = r_a + r_b;
    if (dist_sq > r_sum * r_sum) {
        return false;
    }

    double nx    = 0.0;
    double ny    = 0.0;
    double depth = 0.0;
    if (dist_sq > 1e-18) {
        double dist = sqrt(dist_sq);
        double inv  = 1.0 / dist;
        nx          = dx * inv;
        ny          = dy * inv;
        depth       = r_sum - dist;
    } else {
        nx    = fallback_n.x;
        ny    = fallback_n.y;
        depth = r_sum;
    }

    double pax                = c_a.x + r_a * nx;
    double pay                = c_a.y + r_a * ny;
    double pbx                = c_b.x - r_b * nx;
    double pby                = c_b.y - r_b * ny;
    out->normal.x             = nx;
    out->normal.y             = ny;
    out->point_count          = 1u;
    out->points[0].point.x    = pax + 0.5 * (pbx - pax);
    out->points[0].point.y    = pay + 0.5 * (pby - pay);
    out->points[0].depth      = depth;
    out->points[0].feature_id = feat_id;
    return true;
}

static bool summa_spitflat__collide_circle_capsule(SummaSpitflatTransform xf_a,
                                                   SummaSpitflatCircle    circ_a,
                                                   SummaSpitflatTransform xf_b,
                                                   SummaSpitflatCapsule   cap_b,
                                                   SummaSpitflatManifold* out) {
    SummaSpitflatVec2 c_a = summa_spitflat__xf_point(xf_a, circ_a.center);
    SummaSpitflatVec2 b1  = summa_spitflat__xf_point(xf_b, cap_b.p1);
    SummaSpitflatVec2 b2  = summa_spitflat__xf_point(xf_b, cap_b.p2);
    double            t   = 0.0;
    SummaSpitflatVec2 q   = summa_spitflat__closest_point_on_segment(b1, b2, c_a, &t);
    SummaSpitflatVec2 seg = {.x = b2.x - b1.x, .y = b2.y - b1.y};
    double            lsq = seg.x * seg.x + seg.y * seg.y;
    SummaSpitflatVec2 fb  = {.x = 0.0, .y = 1.0};
    if (lsq > 1e-18) {
        double inv = 1.0 / sqrt(lsq);
        fb.x       = -seg.y * inv;
        fb.y       = seg.x * inv;
    }
    return summa_spitflat__collide_circle_circle(c_a, circ_a.radius, q, cap_b.radius, fb, 0x02000001u, out);
}

static bool summa_spitflat__collide_circle_segment(SummaSpitflatTransform xf_a,
                                                   SummaSpitflatCircle    circ_a,
                                                   SummaSpitflatTransform xf_b,
                                                   SummaSpitflatSegment   seg_b,
                                                   SummaSpitflatManifold* out) {
    SummaSpitflatVec2 c_a = summa_spitflat__xf_point(xf_a, circ_a.center);
    SummaSpitflatVec2 b1  = summa_spitflat__xf_point(xf_b, seg_b.p1);
    SummaSpitflatVec2 b2  = summa_spitflat__xf_point(xf_b, seg_b.p2);
    double            t   = 0.0;
    SummaSpitflatVec2 q   = summa_spitflat__closest_point_on_segment(b1, b2, c_a, &t);
    SummaSpitflatVec2 seg = {.x = b2.x - b1.x, .y = b2.y - b1.y};
    double            lsq = seg.x * seg.x + seg.y * seg.y;
    SummaSpitflatVec2 fb  = {.x = 0.0, .y = -1.0};
    if (lsq > 1e-18) {
        double inv = 1.0 / sqrt(lsq);
        fb.x       = seg.y * inv;
        fb.y       = -seg.x * inv;
    }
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

    SummaSpitflatVec2 c_world      = summa_spitflat__xf_point(xf_a, circ_a.center);
    SummaSpitflatVec2 c            = summa_spitflat__xf_inv_point(xf_b, c_world);
    double            r            = circ_a.radius;
    uint32_t          normal_index = 0u;
    double            max_sep      = -DBL_MAX;

    for (uint32_t i = 0u; i < poly_b->count; i++) {
        double sep = poly_b->normals[i].x * (c.x - poly_b->vertices[i].x) +
                     poly_b->normals[i].y * (c.y - poly_b->vertices[i].y);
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
        SummaSpitflatVec2 n_poly  = poly_b->normals[i1];
        SummaSpitflatVec2 nw      = summa_spitflat__rot_vec(xf_b.q, n_poly);
        out->normal               = (SummaSpitflatVec2){.x = -nw.x, .y = -nw.y};
        out->point_count          = 1u;
        double            off     = -0.5 * (r + max_sep);
        SummaSpitflatVec2 lp      = {.x = c.x + off * n_poly.x, .y = c.y + off * n_poly.y};
        out->points[0].point      = summa_spitflat__xf_point(xf_b, lp);
        out->points[0].depth      = r - max_sep;
        out->points[0].feature_id = 0x04000000u | (i1 << 8u);
        return true;
    }

    double u1 = (c.x - v1.x) * (v2.x - v1.x) + (c.y - v1.y) * (v2.y - v1.y);
    double u2 = (c.x - v2.x) * (v1.x - v2.x) + (c.y - v2.y) * (v1.y - v2.y);

    if (u1 <= 0.0) {
        double dx      = c.x - v1.x;
        double dy      = c.y - v1.y;
        double dist_sq = dx * dx + dy * dy;
        if (dist_sq > r * r) {
            return false;
        }
        double            dist   = sqrt(dist_sq);
        SummaSpitflatVec2 n_poly = poly_b->normals[i1];
        if (dist > 1e-18) {
            double inv = 1.0 / dist;
            n_poly.x   = dx * inv;
            n_poly.y   = dy * inv;
        }
        SummaSpitflatVec2 nw      = summa_spitflat__rot_vec(xf_b.q, n_poly);
        out->normal               = (SummaSpitflatVec2){.x = -nw.x, .y = -nw.y};
        out->point_count          = 1u;
        double            off     = 0.5 * (dist - r);
        SummaSpitflatVec2 lp      = {.x = v1.x + off * n_poly.x, .y = v1.y + off * n_poly.y};
        out->points[0].point      = summa_spitflat__xf_point(xf_b, lp);
        out->points[0].depth      = r - dist;
        out->points[0].feature_id = 0x04010000u | i1;
        return true;
    }

    if (u2 <= 0.0) {
        double dx      = c.x - v2.x;
        double dy      = c.y - v2.y;
        double dist_sq = dx * dx + dy * dy;
        if (dist_sq > r * r) {
            return false;
        }
        double            dist   = sqrt(dist_sq);
        SummaSpitflatVec2 n_poly = poly_b->normals[i1];
        if (dist > 1e-18) {
            double inv = 1.0 / dist;
            n_poly.x   = dx * inv;
            n_poly.y   = dy * inv;
        }
        SummaSpitflatVec2 nw      = summa_spitflat__rot_vec(xf_b.q, n_poly);
        out->normal               = (SummaSpitflatVec2){.x = -nw.x, .y = -nw.y};
        out->point_count          = 1u;
        double            off     = 0.5 * (dist - r);
        SummaSpitflatVec2 lp      = {.x = v2.x + off * n_poly.x, .y = v2.y + off * n_poly.y};
        out->points[0].point      = summa_spitflat__xf_point(xf_b, lp);
        out->points[0].depth      = r - dist;
        out->points[0].feature_id = 0x04010000u | i2;
        return true;
    }

    SummaSpitflatVec2 n_poly  = poly_b->normals[i1];
    SummaSpitflatVec2 nw      = summa_spitflat__rot_vec(xf_b.q, n_poly);
    out->normal               = (SummaSpitflatVec2){.x = -nw.x, .y = -nw.y};
    out->point_count          = 1u;
    double            off     = -0.5 * (r + max_sep);
    SummaSpitflatVec2 lp      = {.x = c.x + off * n_poly.x, .y = c.y + off * n_poly.y};
    out->points[0].point      = summa_spitflat__xf_point(xf_b, lp);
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

    SummaSpitflatVec2 da    = {.x = a2.x - a1.x, .y = a2.y - a1.y};
    SummaSpitflatVec2 db    = {.x = b2.x - b1.x, .y = b2.y - b1.y};
    double            la    = sqrt(da.x * da.x + da.y * da.y);
    double            lb    = sqrt(db.x * db.x + db.y * db.y);
    SummaSpitflatVec2 n     = {};
    double            depth = 0.0;

    if (dist_sq > 1e-18) {
        double dist = sqrt(dist_sq);
        double inv  = 1.0 / dist;
        n.x         = (c2.x - c1.x) * inv;
        n.y         = (c2.y - c1.y) * inv;
        depth       = r_sum - dist;
    } else {
        SummaSpitflatVec2 dir = {.x = 1.0, .y = 0.0};
        if (lb > 1e-9) {
            double inv = 1.0 / lb;
            dir.x      = db.x * inv;
            dir.y      = db.y * inv;
        } else if (la > 1e-9) {
            double inv = 1.0 / la;
            dir.x      = da.x * inv;
            dir.y      = da.y * inv;
        }
        n.x       = -dir.y;
        n.y       = dir.x;
        double mx = 0.5 * (b1.x + b2.x) - 0.5 * (a1.x + a2.x);
        double my = 0.5 * (b1.y + b2.y) - 0.5 * (a1.y + a2.y);
        if (n.x * mx + n.y * my < 0.0) {
            n.x = -n.x;
            n.y = -n.y;
        }
        depth = r_sum;
    }

    /* Emit 2 contact points when segments are nearly parallel and share tangential overlap. */
    if (la > 1e-9 && lb > 1e-9) {
        SummaSpitflatVec2 ua = {.x = da.x / la, .y = da.y / la};
        SummaSpitflatVec2 ub = {.x = db.x / lb, .y = db.y / lb};
        if (fabs(summa_spitflat__dot(ua, n)) < 0.05 && fabs(summa_spitflat__dot(ub, n)) < 0.05) {
            SummaSpitflatVec2 tang  = {.x = n.y, .y = -n.x};
            double            a_t1  = summa_spitflat__dot(tang, a1);
            double            a_t2  = summa_spitflat__dot(tang, a2);
            double            b_t1  = summa_spitflat__dot(tang, b1);
            double            b_t2  = summa_spitflat__dot(tang, b2);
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
                    SummaSpitflatVec2 pa  = {.x = a1.x + ta * da.x, .y = a1.y + ta * da.y};
                    SummaSpitflatVec2 pb  = {.x = b1.x + tb * db.x, .y = b1.y + tb * db.y};
                    double            sep = ((pb.x - pa.x) * n.x + (pb.y - pa.y) * n.y) - r_sum;
                    if (sep <= 1e-5) {
                        double sax                               = pa.x + r_a * n.x;
                        double say                               = pa.y + r_a * n.y;
                        double sbx                               = pb.x - r_b * n.x;
                        double sby                               = pb.y - r_b * n.y;
                        out->points[out->point_count].point.x    = 0.5 * (sax + sbx);
                        out->points[out->point_count].point.y    = 0.5 * (say + sby);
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

    double sax                = c1.x + r_a * n.x;
    double say                = c1.y + r_a * n.y;
    double sbx                = c2.x - r_b * n.x;
    double sby                = c2.y - r_b * n.y;
    out->normal               = n;
    out->point_count          = 1u;
    out->points[0].point.x    = 0.5 * (sax + sbx);
    out->points[0].point.y    = 0.5 * (say + sby);
    out->points[0].depth      = depth;
    out->points[0].feature_id = tag | 0x10u;
    return true;
}

inline static double summa_spitflat__polygon_max_separation_rel(SummaSpitflatRot            q_ab,
                                                                SummaSpitflatVec2           p_ab,
                                                                const SummaSpitflatPolygon* poly_a,
                                                                const SummaSpitflatPolygon* poly_b,
                                                                uint32_t*                   out_edge_idx) {
    double   best_sep  = -DBL_MAX;
    uint32_t best_edge = 0u;
    uint32_t count_a   = poly_a->count;
    uint32_t count_b   = poly_b->count;

    for (uint32_t i = 0u; i < count_a; i++) {
        SummaSpitflatVec2 n_a       = poly_a->normals[i];
        SummaSpitflatVec2 n_neg     = {.x = -n_a.x, .y = -n_a.y};
        SummaSpitflatVec2 n_in_b    = summa_spitflat__rot_inv_vec(q_ab, n_neg);
        double            best_proj = summa_spitflat__dot(poly_b->vertices[0], n_in_b);
        for (uint32_t k = 1u; k < count_b; k++) {
            double p = summa_spitflat__dot(poly_b->vertices[k], n_in_b);
            if (p > best_proj) {
                best_proj = p;
            }
        }
        SummaSpitflatVec2 v_a = poly_a->vertices[i];
        double            sep = (n_a.x * (p_ab.x - v_a.x) + n_a.y * (p_ab.y - v_a.y)) - best_proj;
        if (sep > 0.0) {
            *out_edge_idx = i;
            return sep;
        }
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
    SummaSpitflatVec2 n_local  = summa_spitflat__rot_inv_vec(xf_inc.q, ref_normal_world);
    uint32_t          best_idx = 0u;
    double            min_dot  = DBL_MAX;

    for (uint32_t i = 0u; i < poly_inc->count; i++) {
        double d = summa_spitflat__dot(poly_inc->normals[i], n_local);
        if (d < min_dot) {
            min_dot  = d;
            best_idx = i;
        }
    }

    uint32_t i0    = best_idx;
    uint32_t i1    = (best_idx + 1u) % poly_inc->count;
    out_edge[0].v  = summa_spitflat__xf_point(xf_inc, poly_inc->vertices[i0]);
    out_edge[0].id = i0;
    out_edge[1].v  = summa_spitflat__xf_point(xf_inc, poly_inc->vertices[i1]);
    out_edge[1].id = i1;
    *out_edge_idx  = best_idx;
}

inline static bool summa_spitflat__clip_edge_against_ref(SummaSpitflatVec2               ref_v1,
                                                         SummaSpitflatVec2               ref_v2,
                                                         SummaSpitflatVec2               ref_normal,
                                                         uint32_t                        ref_edge,
                                                         const SummaSpitflat__ClipVertex inc[2],
                                                         uint32_t                        inc_edge,
                                                         uint32_t                        flip,
                                                         double                          radius_offset,
                                                         SummaSpitflatManifold*          out) {
    double tx = ref_v2.x - ref_v1.x;
    double ty = ref_v2.y - ref_v1.y;
    if (tx * tx + ty * ty <= 1e-18) {
        return false;
    }
    double            sign  = (tx * (-ref_normal.y) + ty * ref_normal.x) >= 0.0 ? 1.0 : -1.0;
    SummaSpitflatVec2 tang  = {.x = -ref_normal.y * sign, .y = ref_normal.x * sign};
    SummaSpitflatVec2 ntang = {.x = -tang.x, .y = -tang.y};

    SummaSpitflat__ClipVertex clip1[2] = {};
    SummaSpitflat__ClipVertex clip2[2] = {};

    double side1 = summa_spitflat__dot(tang, ref_v1);
    if (summa_spitflat__clip_segment_to_line(inc, tang, side1, 1u, clip1) < 2u) {
        return false;
    }
    double side2 = summa_spitflat__dot(ntang, ref_v2);
    if (summa_spitflat__clip_segment_to_line(clip1, ntang, side2, 2u, clip2) < 2u) {
        return false;
    }

    double ref_offset = summa_spitflat__dot(ref_normal, ref_v1);
    out->normal.x     = flip ? -ref_normal.x : ref_normal.x;
    out->normal.y     = flip ? -ref_normal.y : ref_normal.y;
    out->point_count  = 0u;

    for (uint32_t i = 0u; i < 2u; i++) {
        double sep = summa_spitflat__dot(ref_normal, clip2[i].v) - ref_offset - radius_offset;
        if (sep <= 1e-6) {
            double depth                        = sep < 0.0 ? -sep : 0.0;
            double mid_off                      = flip ? (radius_offset + 0.5 * sep) : (0.5 * sep);
            out->points[out->point_count].point = (SummaSpitflatVec2){
                .x = clip2[i].v.x - mid_off * ref_normal.x,
                .y = clip2[i].v.y - mid_off * ref_normal.y,
            };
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
                                                    uint8_t                     a_is_box,
                                                    SummaSpitflatTransform      xf_b,
                                                    const SummaSpitflatPolygon* poly_b,
                                                    uint8_t                     b_is_box,
                                                    SummaSpitflatManifold*      out) {
    if (poly_a->count < 3u || poly_b->count < 3u) {
        return false;
    }

    uint32_t edge_a = 0u;
    uint32_t edge_b = 0u;
    double   sep_a  = 0.0;
    double   sep_b  = 0.0;

    double           rc   = xf_a.q.c * xf_b.q.c + xf_a.q.s * xf_b.q.s;
    double           rs   = xf_a.q.c * xf_b.q.s - xf_a.q.s * xf_b.q.c;
    SummaSpitflatRot q_ab = {.c = rc, .s = rs};
    double           dx   = xf_b.p.x - xf_a.p.x;
    double           dy   = xf_b.p.y - xf_a.p.y;
    double           px   = xf_a.q.c * dx + xf_a.q.s * dy;
    double           py   = -xf_a.q.s * dx + xf_a.q.c * dy;

    if (a_is_box != 0u && b_is_box != 0u) {
        double ac      = fabs(rc);
        double as      = fabs(rs);
        double bx_in_a = ac * poly_b->hx + as * poly_b->hy;
        double by_in_a = as * poly_b->hx + ac * poly_b->hy;
        if (fabs(px) > poly_a->hx + bx_in_a || fabs(py) > poly_a->hy + by_in_a) {
            return false;
        }
        double qx      = rc * px + rs * py;
        double qy      = -rs * px + rc * py;
        double ax_in_b = ac * poly_a->hx + as * poly_a->hy;
        double ay_in_b = as * poly_a->hx + ac * poly_a->hy;
        if (fabs(qx) > poly_b->hx + ax_in_b || fabs(qy) > poly_b->hy + ay_in_b) {
            return false;
        }

        double a0 = -py - by_in_a - poly_a->hy;
        double a1 = px - bx_in_a - poly_a->hx;
        double a2 = py - by_in_a - poly_a->hy;
        double a3 = -px - bx_in_a - poly_a->hx;
        sep_a     = a0;
        edge_a    = 0u;
        if (a1 > sep_a) {
            sep_a  = a1;
            edge_a = 1u;
        }
        if (a2 > sep_a) {
            sep_a  = a2;
            edge_a = 2u;
        }
        if (a3 > sep_a) {
            sep_a  = a3;
            edge_a = 3u;
        }
        if (sep_a > 0.0) {
            return false;
        }

        double b0 = qy - ay_in_b - poly_b->hy;
        double b1 = -qx - ax_in_b - poly_b->hx;
        double b2 = -qy - ay_in_b - poly_b->hy;
        double b3 = qx - ax_in_b - poly_b->hx;
        sep_b     = b0;
        edge_b    = 0u;
        if (b1 > sep_b) {
            sep_b  = b1;
            edge_b = 1u;
        }
        if (b2 > sep_b) {
            sep_b  = b2;
            edge_b = 2u;
        }
        if (b3 > sep_b) {
            sep_b  = b3;
            edge_b = 3u;
        }
        if (sep_b > 0.0) {
            return false;
        }
    } else {
        SummaSpitflatVec2 p_ab = {.x = px, .y = py};
        sep_a                  = summa_spitflat__polygon_max_separation_rel(q_ab, p_ab, poly_a, poly_b, &edge_a);
        if (sep_a > 0.0) {
            return false;
        }

        SummaSpitflatRot  q_ba = {.c = rc, .s = -rs};
        SummaSpitflatVec2 p_ba = {.x = -(rc * px + rs * py), .y = -(-rs * px + rc * py)};
        sep_b                  = summa_spitflat__polygon_max_separation_rel(q_ba, p_ba, poly_b, poly_a, &edge_b);
        if (sep_b > 0.0) {
            return false;
        }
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

    SummaSpitflatVec2 ref_v1 = summa_spitflat__xf_point(xf_ref, poly_ref->vertices[ref_edge]);
    SummaSpitflatVec2 ref_v2 = summa_spitflat__xf_point(xf_ref, poly_ref->vertices[(ref_edge + 1u) % poly_ref->count]);
    SummaSpitflatVec2 ref_normal          = summa_spitflat__rot_vec(xf_ref.q, poly_ref->normals[ref_edge]);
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

    SummaSpitflatVec2 seg_dir = {.x = a2.x - a1.x, .y = a2.y - a1.y};
    double            seg_len = sqrt(seg_dir.x * seg_dir.x + seg_dir.y * seg_dir.y);
    if (seg_len <= 1e-9) {
        SummaSpitflatCircle c = {.center = a1, .radius = radius_a};
        return summa_spitflat__collide_circle_polygon(summa_spitflat_transform_identity(), c, xf_b, poly_b, out);
    }

    double            inv_len = 1.0 / seg_len;
    SummaSpitflatVec2 seg_t   = {.x = seg_dir.x * inv_len, .y = seg_dir.y * inv_len};
    SummaSpitflatVec2 u       = {.x = -seg_t.y, .y = seg_t.x};

    /* Polygon face axes. */
    uint32_t best_poly_edge = 0u;
    double   best_poly_sep  = -DBL_MAX;
    for (uint32_t i = 0u; i < poly_b->count; i++) {
        SummaSpitflatVec2 v_w = summa_spitflat__xf_point(xf_b, poly_b->vertices[i]);
        SummaSpitflatVec2 n_w = summa_spitflat__rot_vec(xf_b.q, poly_b->normals[i]);
        double            d1  = n_w.x * (a1.x - v_w.x) + n_w.y * (a1.y - v_w.y);
        double            d2  = n_w.x * (a2.x - v_w.x) + n_w.y * (a2.y - v_w.y);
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
    double p_seg = summa_spitflat__dot(u, a1);
    double min_b = DBL_MAX;
    double max_b = -DBL_MAX;
    for (uint32_t k = 0u; k < poly_b->count; k++) {
        double p = summa_spitflat__dot(u, summa_spitflat__xf_point(xf_b, poly_b->vertices[k]));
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
    SummaSpitflatVec2 seg_normal = sep_pos >= sep_neg ? u : (SummaSpitflatVec2){.x = -u.x, .y = -u.y};

    if (best_poly_sep > 0.98 * sep_seg + 0.001) {
        SummaSpitflatVec2 ref_v1 = summa_spitflat__xf_point(xf_b, poly_b->vertices[best_poly_edge]);
        SummaSpitflatVec2 ref_v2 =
            summa_spitflat__xf_point(xf_b, poly_b->vertices[(best_poly_edge + 1u) % poly_b->count]);
        SummaSpitflatVec2         ref_n  = summa_spitflat__rot_vec(xf_b.q, poly_b->normals[best_poly_edge]);
        SummaSpitflat__ClipVertex inc[2] = {{.v = a1, .id = 0u}, {.v = a2, .id = 1u}};
        return summa_spitflat__clip_edge_against_ref(
            ref_v1, ref_v2, ref_n, best_poly_edge, inc, 0u, 1u, radius_a, out);
    }

    bool                      fwd    = (seg_normal.y * seg_dir.x - seg_normal.x * seg_dir.y) >= 0.0;
    SummaSpitflatVec2         ref_v1 = fwd ? a1 : a2;
    SummaSpitflatVec2         ref_v2 = fwd ? a2 : a1;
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
    SummaSpitflatVec2 a1 = summa_spitflat__xf_point(xf_a, seg_a.p1);
    SummaSpitflatVec2 a2 = summa_spitflat__xf_point(xf_a, seg_a.p2);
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

    SummaSpitflatVec2 a1 = summa_spitflat__xf_point(xf_a, cap_a.p1);
    SummaSpitflatVec2 a2 = summa_spitflat__xf_point(xf_a, cap_a.p2);
    SummaSpitflatVec2 q1 = summa_spitflat__xf_inv_point(xf_b, a1);
    SummaSpitflatVec2 q2 = summa_spitflat__xf_inv_point(xf_b, a2);
    double            r  = cap_a.radius;

    /* Check if capsule centerline is outside polygon (external closest-edge regime). */
    double max_sep = -DBL_MAX;
    for (uint32_t i = 0u; i < poly_b->count; i++) {
        double d1  = poly_b->normals[i].x * (q1.x - poly_b->vertices[i].x) +
                     poly_b->normals[i].y * (q1.y - poly_b->vertices[i].y);
        double d2  = poly_b->normals[i].x * (q2.x - poly_b->vertices[i].x) +
                     poly_b->normals[i].y * (q2.y - poly_b->vertices[i].y);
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
            double inv = 1.0 / dist;
            n_local.x  = (best_c_edge.x - best_c_seg.x) * inv;
            n_local.y  = (best_c_edge.y - best_c_seg.y) * inv;
        } else {
            n_local.x = -poly_b->normals[best_edge].x;
            n_local.y = -poly_b->normals[best_edge].y;
        }

        SummaSpitflatVec2 seg_dir = {.x = q2.x - q1.x, .y = q2.y - q1.y};
        double            seg_len = sqrt(seg_dir.x * seg_dir.x + seg_dir.y * seg_dir.y);
        if (seg_len > 1e-9) {
            SummaSpitflatVec2 v1       = poly_b->vertices[best_edge];
            SummaSpitflatVec2 v2       = poly_b->vertices[(best_edge + 1u) % poly_b->count];
            SummaSpitflatVec2 edge_dir = summa_spitflat_vec2_normalize((SummaSpitflatVec2){v2.x - v1.x, v2.y - v1.y});
            SummaSpitflatVec2 seg_u    = {.x = seg_dir.x / seg_len, .y = seg_dir.y / seg_len};
            if (fabs(summa_spitflat__dot(seg_u, edge_dir)) > 0.96 &&
                -(n_local.x * poly_b->normals[best_edge].x + n_local.y * poly_b->normals[best_edge].y) > 0.96) {
                SummaSpitflatVec2         ref_n  = summa_spitflat__rot_vec(xf_b.q, poly_b->normals[best_edge]);
                SummaSpitflatVec2         ref_v1 = summa_spitflat__xf_point(xf_b, v1);
                SummaSpitflatVec2         ref_v2 = summa_spitflat__xf_point(xf_b, v2);
                SummaSpitflat__ClipVertex inc[2] = {{.v = a1, .id = 0u}, {.v = a2, .id = 1u}};
                if (summa_spitflat__clip_edge_against_ref(ref_v1, ref_v2, ref_n, best_edge, inc, 0u, 1u, r, out)) {
                    return true;
                }
            }
        }

        SummaSpitflatVec2 n_world  = summa_spitflat__rot_vec(xf_b.q, n_local);
        SummaSpitflatVec2 p_seg_w  = summa_spitflat__xf_point(xf_b, best_c_seg);
        SummaSpitflatVec2 p_edge_w = summa_spitflat__xf_point(xf_b, best_c_edge);
        double            pax      = p_seg_w.x + r * n_world.x;
        double            pay      = p_seg_w.y + r * n_world.y;
        out->normal                = n_world;
        out->point_count           = 1u;
        out->points[0].point.x     = 0.5 * (pax + p_edge_w.x);
        out->points[0].point.y     = 0.5 * (pay + p_edge_w.y);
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
    SummaSpitflatVec2 a1 = summa_spitflat__xf_point(xf_a, seg_a.p1);
    SummaSpitflatVec2 a2 = summa_spitflat__xf_point(xf_a, seg_a.p2);
    SummaSpitflatVec2 b1 = summa_spitflat__xf_point(xf_b, seg_b.p1);
    SummaSpitflatVec2 b2 = summa_spitflat__xf_point(xf_b, seg_b.p2);
    return summa_spitflat__collide_capsule_capsule_or_segment(a1, a2, 0.0, b1, b2, 0.0, 0x06000000u, out);
}

inline static const SummaSpitflatPolygon* summa_spitflat__as_polygon(const SummaSpitflatShape* s) {
    return (s->type == SUMMA_SPITFLAT_SHAPE_BOX || s->type == SUMMA_SPITFLAT_SHAPE_POLYGON) ? &s->data.polygon
                                                                                            : nullptr;
}

static bool summa_spitflat__collide_shapes_ordered(const SummaSpitflatShape* sa,
                                                   uint8_t                   a_is_box,
                                                   SummaSpitflatTransform    xfa,
                                                   const SummaSpitflatShape* sb,
                                                   uint8_t                   b_is_box,
                                                   SummaSpitflatTransform    xfb,
                                                   SummaSpitflatManifold*    out) {
    const SummaSpitflatPolygon* pa = summa_spitflat__as_polygon(sa);
    const SummaSpitflatPolygon* pb = summa_spitflat__as_polygon(sb);

    if (pa && pb) {
        return summa_spitflat__collide_polygon_polygon(xfa, pa, a_is_box, xfb, pb, b_is_box, out);
    }
    if (sa->type == SUMMA_SPITFLAT_SHAPE_CIRCLE && sb->type == SUMMA_SPITFLAT_SHAPE_CIRCLE) {
        return summa_spitflat__collide_circle_circle(summa_spitflat__xf_point(xfa, sa->data.circle.center),
                                                     sa->data.circle.radius,
                                                     summa_spitflat__xf_point(xfb, sb->data.circle.center),
                                                     sb->data.circle.radius,
                                                     (SummaSpitflatVec2){0.0, 1.0},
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
        SummaSpitflatVec2 a1 = summa_spitflat__xf_point(xfa, sa->data.capsule.p1);
        SummaSpitflatVec2 a2 = summa_spitflat__xf_point(xfa, sa->data.capsule.p2);
        SummaSpitflatVec2 b1 = summa_spitflat__xf_point(xfb, sb->data.capsule.p1);
        SummaSpitflatVec2 b2 = summa_spitflat__xf_point(xfb, sb->data.capsule.p2);
        return summa_spitflat__collide_capsule_capsule_or_segment(
            a1, a2, sa->data.capsule.radius, b1, b2, sb->data.capsule.radius, 0x07000000u, out);
    }
    if (sa->type == SUMMA_SPITFLAT_SHAPE_CAPSULE && sb->type == SUMMA_SPITFLAT_SHAPE_SEGMENT) {
        SummaSpitflatVec2 a1 = summa_spitflat__xf_point(xfa, sa->data.capsule.p1);
        SummaSpitflatVec2 a2 = summa_spitflat__xf_point(xfa, sa->data.capsule.p2);
        SummaSpitflatVec2 b1 = summa_spitflat__xf_point(xfb, sb->data.segment.p1);
        SummaSpitflatVec2 b2 = summa_spitflat__xf_point(xfb, sb->data.segment.p2);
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

inline static int summa_spitflat__shape_rank(SummaSpitflatShapeType t) {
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

inline static bool summa_spitflat__collide_circle_circle_body(const SummaSpitflat__Body* a,
                                                              const SummaSpitflat__Body* b,
                                                              SummaSpitflatBodyId        id_a,
                                                              SummaSpitflatBodyId        id_b,
                                                              SummaSpitflatManifold*     out) {
    double ax  = a->circle_at_origin != 0u ? a->xf.p.x : (a->xf.p.x + (a->xf.q.c * a->geom_x - a->xf.q.s * a->geom_y));
    double ay  = a->circle_at_origin != 0u ? a->xf.p.y : (a->xf.p.y + (a->xf.q.s * a->geom_x + a->xf.q.c * a->geom_y));
    double bx  = b->circle_at_origin != 0u ? b->xf.p.x : (b->xf.p.x + (b->xf.q.c * b->geom_x - b->xf.q.s * b->geom_y));
    double by  = b->circle_at_origin != 0u ? b->xf.p.y : (b->xf.p.y + (b->xf.q.s * b->geom_x + b->xf.q.c * b->geom_y));
    double dx  = bx - ax;
    double dy  = by - ay;
    double r_a = a->geom_r;
    double r_b = b->geom_r;
    double rsum = r_a + r_b;
    double d2   = dx * dx + dy * dy;
    if (d2 > rsum * rsum) {
        return false;
    }
    double dist = sqrt(d2);
    double nx   = 0.0;
    double ny   = 1.0;
    if (dist > 1e-12) {
        double inv = 1.0 / dist;
        nx         = dx * inv;
        ny         = dy * inv;
    }
    double pa_x                    = ax + r_a * nx;
    double pa_y                    = ay + r_a * ny;
    double pb_x                    = bx - r_b * nx;
    double pb_y                    = by - r_b * ny;
    out->body_a                    = id_a;
    out->body_b                    = id_b;
    out->normal.x                  = nx;
    out->normal.y                  = ny;
    out->point_count               = 1u;
    out->is_sensor                 = (a->is_sensor != 0u) || (b->is_sensor != 0u);
    out->points[0].point.x         = 0.5 * (pa_x + pb_x);
    out->points[0].point.y         = 0.5 * (pa_y + pb_y);
    out->points[0].depth           = rsum - dist;
    out->points[0].feature_id      = 0x01000001u;
    out->points[0].normal_impulse  = 0.0;
    out->points[0].tangent_impulse = 0.0;
    out->points[1]                 = (SummaSpitflatContactPoint){};
    return true;
}

inline static bool summa_spitflat__collide_axis_box_box(const SummaSpitflat__Body* a,
                                                        const SummaSpitflat__Body* b,
                                                        SummaSpitflatBodyId        id_a,
                                                        SummaSpitflatBodyId        id_b,
                                                        SummaSpitflatManifold*     out) {
    static const double bx_nx[4] = {0.0, 1.0, 0.0, -1.0};
    static const double bx_ny[4] = {-1.0, 0.0, 1.0, 0.0};
    static const double vx_s[4]  = {-1.0, 1.0, 1.0, -1.0};
    static const double vy_s[4]  = {-1.0, -1.0, 1.0, 1.0};

    SummaSpitflatTransform xf_a    = a->xf;
    SummaSpitflatTransform xf_b    = b->xf;
    double                 ahx     = a->geom_x;
    double                 ahy     = a->geom_y;
    double                 bhx     = b->geom_x;
    double                 bhy     = b->geom_y;
    double                 rc      = xf_a.q.c * xf_b.q.c + xf_a.q.s * xf_b.q.s;
    double                 rs      = xf_a.q.c * xf_b.q.s - xf_a.q.s * xf_b.q.c;
    double                 dx      = xf_b.p.x - xf_a.p.x;
    double                 dy      = xf_b.p.y - xf_a.p.y;
    double                 px      = xf_a.q.c * dx + xf_a.q.s * dy;
    double                 py      = -xf_a.q.s * dx + xf_a.q.c * dy;
    double                 ac      = fabs(rc);
    double                 as      = fabs(rs);
    double                 bx_in_a = ac * bhx + as * bhy;
    double                 by_in_a = as * bhx + ac * bhy;
    double                 sep_ax  = fabs(px) - (ahx + bx_in_a);
    double                 sep_ay  = fabs(py) - (ahy + by_in_a);
    if (sep_ax > 0.0 || sep_ay > 0.0) {
        return false;
    }

    double qx      = rc * px + rs * py;
    double qy      = -rs * px + rc * py;
    double ax_in_b = ac * ahx + as * ahy;
    double ay_in_b = as * ahx + ac * ahy;
    double sep_bx  = fabs(qx) - (bhx + ax_in_b);
    double sep_by  = fabs(qy) - (bhy + ay_in_b);
    if (sep_bx > 0.0 || sep_by > 0.0) {
        return false;
    }

    uint32_t edge_a = (sep_ax > sep_ay) ? (px >= 0.0 ? 1u : 3u) : (py >= 0.0 ? 2u : 0u);
    double   sep_a  = sep_ax > sep_ay ? sep_ax : sep_ay;
    uint32_t edge_b = (sep_bx > sep_by) ? (qx <= 0.0 ? 1u : 3u) : (qy >= 0.0 ? 0u : 2u);
    double   sep_b  = sep_bx > sep_by ? sep_bx : sep_by;

    SummaSpitflatTransform xf_ref   = xf_a;
    SummaSpitflatTransform xf_inc   = xf_b;
    double                 rhx      = ahx;
    double                 rhy      = ahy;
    double                 ihx      = bhx;
    double                 ihy      = bhy;
    uint32_t               ref_edge = edge_a;
    uint32_t               flip     = 0u;
    if (sep_b > 0.98 * sep_a + 0.001) {
        xf_ref   = xf_b;
        xf_inc   = xf_a;
        rhx      = bhx;
        rhy      = bhy;
        ihx      = ahx;
        ihy      = ahy;
        ref_edge = edge_b;
        flip     = 1u;
    }

    uint32_t          re_next    = (ref_edge + 1u) & 3u;
    SummaSpitflatVec2 v1_l       = {.x = vx_s[ref_edge] * rhx, .y = vy_s[ref_edge] * rhy};
    SummaSpitflatVec2 v2_l       = {.x = vx_s[re_next] * rhx, .y = vy_s[re_next] * rhy};
    SummaSpitflatVec2 n_l        = {.x = bx_nx[ref_edge], .y = bx_ny[ref_edge]};
    SummaSpitflatVec2 ref_v1     = summa_spitflat__xf_point(xf_ref, v1_l);
    SummaSpitflatVec2 ref_v2     = summa_spitflat__xf_point(xf_ref, v2_l);
    SummaSpitflatVec2 ref_normal = summa_spitflat__rot_vec(xf_ref.q, n_l);

    SummaSpitflatVec2 n_loc = summa_spitflat__rot_inv_vec(xf_inc.q, ref_normal);
    uint32_t          inc_idx;
    if (fabs(n_loc.x) > fabs(n_loc.y)) {
        inc_idx = (n_loc.x < 0.0) ? 1u : 3u;
    } else {
        inc_idx = (n_loc.y >= 0.0) ? 0u : 2u;
    }

    uint32_t                  inc_next    = (inc_idx + 1u) & 3u;
    SummaSpitflatVec2         iv1_l       = {.x = vx_s[inc_idx] * ihx, .y = vy_s[inc_idx] * ihy};
    SummaSpitflatVec2         iv2_l       = {.x = vx_s[inc_next] * ihx, .y = vy_s[inc_next] * ihy};
    SummaSpitflat__ClipVertex inc_edge[2] = {
        {.v = summa_spitflat__xf_point(xf_inc, iv1_l), .id = inc_idx},
        {.v = summa_spitflat__xf_point(xf_inc, iv2_l), .id = inc_next},
    };

    if (!summa_spitflat__clip_edge_against_ref(
            ref_v1, ref_v2, ref_normal, ref_edge, inc_edge, inc_idx, flip, 0.0, out)) {
        return false;
    }
    out->body_a    = id_a;
    out->body_b    = id_b;
    out->is_sensor = (a->is_sensor != 0u) || (b->is_sensor != 0u);
    for (uint32_t i = 0u; i < out->point_count; i++) {
        out->points[i].normal_impulse  = 0.0;
        out->points[i].tangent_impulse = 0.0;
    }
    if (out->point_count < SUMMA_SPITFLAT_MAX_MANIFOLD_POINTS) {
        out->points[1] = (SummaSpitflatContactPoint){};
    }
    return true;
}

inline static bool summa_spitflat__collide_bodies(const SummaSpitflat__Body* a,
                                                  const SummaSpitflatShape*  sa,
                                                  SummaSpitflatBodyId        id_a,
                                                  const SummaSpitflat__Body* b,
                                                  const SummaSpitflatShape*  sb,
                                                  SummaSpitflatBodyId        id_b,
                                                  SummaSpitflatManifold*     out) {
    if (a->shape_type == SUMMA_SPITFLAT_SHAPE_CIRCLE && b->shape_type == SUMMA_SPITFLAT_SHAPE_CIRCLE) {
        return summa_spitflat__collide_circle_circle_body(a, b, id_a, id_b, out);
    }
    if (a->is_axis_box != 0u && b->is_axis_box != 0u) {
        return summa_spitflat__collide_axis_box_box(a, b, id_a, id_b, out);
    }
    bool hit = false;
    if (summa_spitflat__shape_rank(sa->type) <= summa_spitflat__shape_rank(sb->type)) {
        hit = summa_spitflat__collide_shapes_ordered(sa, a->is_axis_box, a->xf, sb, b->is_axis_box, b->xf, out);
    } else {
        hit = summa_spitflat__collide_shapes_ordered(sb, b->is_axis_box, b->xf, sa, a->is_axis_box, a->xf, out);
        if (hit) {
            out->normal.x = -out->normal.x;
            out->normal.y = -out->normal.y;
            for (uint32_t i = 0u; i < out->point_count; i++) {
                out->points[i].feature_id ^= 0x80000000u;
            }
        }
    }
    if (!hit) {
        return false;
    }
    out->body_a    = id_a;
    out->body_b    = id_b;
    out->is_sensor = (a->is_sensor != 0u) || (b->is_sensor != 0u);
    for (uint32_t i = 0u; i < out->point_count; i++) {
        out->points[i].normal_impulse  = 0.0;
        out->points[i].tangent_impulse = 0.0;
    }
    if (out->point_count < SUMMA_SPITFLAT_MAX_MANIFOLD_POINTS) {
        out->points[1] = (SummaSpitflatContactPoint){};
    }
    return true;
}

/* ── Body & World Helpers ────────────────────────────────────────────────── */

inline static SummaSpitflatBodyId summa_spitflat__body_id(const SummaSpitflatWorld* world, uint32_t idx) {
    return (SummaSpitflatBodyId){.index = idx, .generation = world->bodies[idx].generation};
}

inline static const SummaSpitflat__Body*
summa_spitflat__get_body_const(const SummaSpitflatWorld* world, SummaSpitflatBodyId id, uint32_t* out_idx) {
    if (!world || id.generation == 0u || id.index >= world->body_used) {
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

inline static SummaSpitflat__Body*
summa_spitflat__get_body(SummaSpitflatWorld* world, SummaSpitflatBodyId id, uint32_t* out_idx) {
    if (!world || id.generation == 0u || id.index >= world->body_used) {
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

inline static const SummaSpitflat__Joint*
summa_spitflat__get_joint_const(const SummaSpitflatWorld* world, SummaSpitflatJointId id, uint32_t* out_idx) {
    if (!world || id.generation == 0u || id.index >= world->joint_used) {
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

inline static SummaSpitflat__Joint*
summa_spitflat__get_joint(SummaSpitflatWorld* world, SummaSpitflatJointId id, uint32_t* out_idx) {
    if (!world || id.generation == 0u || id.index >= world->joint_used) {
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

static uint8_t summa_spitflat__check_axis_box(const SummaSpitflatShape* shape) {
    if (shape->type != SUMMA_SPITFLAT_SHAPE_BOX) {
        return 0u;
    }
    const SummaSpitflatPolygon* poly = &shape->data.polygon;
    if (poly->count != 4u) {
        return 0u;
    }
    if (fabs(poly->centroid.x) <= 1e-12 && fabs(poly->centroid.y) <= 1e-12 &&
        fabs(poly->normals[1].x - 1.0) <= 1e-12 && fabs(poly->normals[1].y) <= 1e-12 && poly->hx > 0.0 &&
        poly->hy > 0.0) {
        return 1u;
    }
    return 0u;
}

static void summa_spitflat__body_sync_shape_cache(SummaSpitflat__Body* b, const SummaSpitflatShape* shape) {
    b->shape_type       = (uint8_t)shape->type;
    b->is_axis_box      = summa_spitflat__check_axis_box(shape);
    b->circle_at_origin = 0u;
    b->inner_radius     = 0.0;
    b->bounding_radius  = 0.0;
    if (b->is_axis_box != 0u) {
        b->geom_x          = shape->data.polygon.hx;
        b->geom_y          = shape->data.polygon.hy;
        b->geom_r          = 0.0;
        b->inner_radius    = b->geom_x < b->geom_y ? b->geom_x : b->geom_y;
        b->bounding_radius = sqrt(b->geom_x * b->geom_x + b->geom_y * b->geom_y);
    } else if (shape->type == SUMMA_SPITFLAT_SHAPE_CIRCLE) {
        b->geom_x           = shape->data.circle.center.x;
        b->geom_y           = shape->data.circle.center.y;
        b->geom_r           = shape->data.circle.radius;
        b->circle_at_origin = (b->geom_x == 0.0 && b->geom_y == 0.0) ? 1u : 0u;
        b->inner_radius     = shape->data.circle.radius;
        b->bounding_radius  = sqrt(b->geom_x * b->geom_x + b->geom_y * b->geom_y) + shape->data.circle.radius;
    } else {
        b->geom_x = 0.0;
        b->geom_y = 0.0;
        b->geom_r = 0.0;
        if (shape->type == SUMMA_SPITFLAT_SHAPE_CAPSULE) {
            SummaSpitflatVec2 c = {.x = 0.5 * (shape->data.capsule.p1.x + shape->data.capsule.p2.x),
                                   .y = 0.5 * (shape->data.capsule.p1.y + shape->data.capsule.p2.y)};
            double            h = summa_spitflat_vec2_dist(shape->data.capsule.p1, c);
            b->inner_radius     = shape->data.capsule.radius;
            b->bounding_radius  = h + shape->data.capsule.radius;
        } else if (shape->type == SUMMA_SPITFLAT_SHAPE_SEGMENT) {
            SummaSpitflatVec2 c = {.x = 0.5 * (shape->data.segment.p1.x + shape->data.segment.p2.x),
                                   .y = 0.5 * (shape->data.segment.p1.y + shape->data.segment.p2.y)};
            b->inner_radius     = 0.0;
            b->bounding_radius  = summa_spitflat_vec2_dist(shape->data.segment.p1, c);
        } else if (shape->type == SUMMA_SPITFLAT_SHAPE_BOX || shape->type == SUMMA_SPITFLAT_SHAPE_POLYGON) {
            const SummaSpitflatPolygon* poly  = &shape->data.polygon;
            double                      min_d = DBL_MAX;
            double                      max_r = 0.0;
            for (uint32_t i = 0u; i < poly->count; i++) {
                double dx = poly->vertices[i].x - poly->centroid.x;
                double dy = poly->vertices[i].y - poly->centroid.y;
                double r  = sqrt(dx * dx + dy * dy);
                if (r > max_r) {
                    max_r = r;
                }
                double d = dx * poly->normals[i].x + dy * poly->normals[i].y;
                if (d > 0.0 && d < min_d) {
                    min_d = d;
                }
            }
            b->bounding_radius = max_r;
            b->inner_radius    = (min_d < DBL_MAX) ? min_d : (0.5 * max_r);
        }
    }
}

inline static uint8_t summa_spitflat__compute_is_active(const SummaSpitflat__Body* b) {
    if (b->alive == 0u) {
        return 0u;
    }
    if (b->type == SUMMA_SPITFLAT_BODY_DYNAMIC) {
        return b->is_sleeping == 0u ? 1u : 0u;
    }
    if (b->type == SUMMA_SPITFLAT_BODY_KINEMATIC) {
        return (b->linear_velocity.x != 0.0 || b->linear_velocity.y != 0.0 || b->angular_velocity != 0.0) ? 1u : 0u;
    }
    return 0u;
}

inline static void summa_spitflat__body_wake_idx(SummaSpitflatWorld* world, uint32_t idx) {
    SummaSpitflat__Body* b = &world->bodies[idx];
    if (b->alive != 0u && b->type == SUMMA_SPITFLAT_BODY_DYNAMIC) {
        if (b->is_sleeping != 0u) {
            b->is_sleeping = 0u;
            b->is_active   = 1u;
            if (world->sleeping_body_count > 0u) {
                world->sleeping_body_count--;
            }
            world->active_bodies_dirty = true;
            world->partition_dirty     = true;
            world->wake_dirty          = true;
        }
        b->sleep_timer = 0.0;
    }
}

static bool summa_spitflat__ensure_bvh_stack(SummaSpitflatWorld* world, uint32_t needed) {
    if (needed <= world->bvh_stack_cap) {
        return true;
    }
    uint32_t new_cap = world->bvh_stack_cap > 0u ? world->bvh_stack_cap * 2u : SUMMA_SPITFLAT__STACK_CAP;
    while (new_cap < needed) {
        new_cap *= 2u;
    }
    uint32_t* next = (uint32_t*)summa_spitflat__realloc_array(world->bvh_stack, new_cap, sizeof(*next));
    if (!next) {
        return false;
    }
    world->bvh_stack     = next;
    world->bvh_stack_cap = new_cap;
    return true;
}

static void summa_spitflat__propagate_wake(SummaSpitflatWorld* world);

static void summa_spitflat__wake_aabb_neighbors(SummaSpitflatWorld* world, SummaSpitflatAabb aabb, uint32_t skip_idx) {
    if (world->sleeping_body_count == 0u) {
        return;
    }
    double            margin   = world->config.bvh_fat_margin + 0.02;
    SummaSpitflatAabb expanded = {
        .min = {.x = aabb.min.x - margin, .y = aabb.min.y - margin},
        .max = {.x = aabb.max.x + margin, .y = aabb.max.y + margin},
    };
    if (world->bvh->dirty || world->bvh->root == SUMMA_SPITFLAT__NULL_IDX) {
        for (uint32_t i = 0u; i < world->body_used; i++) {
            const SummaSpitflat__Body* b = &world->bodies[i];
            if (i != skip_idx && b->alive != 0u && b->is_sleeping != 0u &&
                summa_spitflat__aabb_overlaps(b->tight_aabb, expanded)) {
                summa_spitflat__body_wake_idx(world, i);
            }
        }
        summa_spitflat__propagate_wake(world);
        return;
    }
    if (!summa_spitflat__ensure_bvh_stack(world, 64u)) {
        return;
    }
    const SummaSpitflat__BvhNode* nodes = world->bvh->nodes;
    uint32_t                      sp    = 0u;
    world->bvh_stack[sp++]              = world->bvh->root;
    while (sp > 0u) {
        uint32_t                      nid  = world->bvh_stack[--sp];
        const SummaSpitflat__BvhNode* node = &nodes[nid];
        if (!summa_spitflat__aabb_overlaps(node->aabb, expanded)) {
            continue;
        }
        if (node->child1 == SUMMA_SPITFLAT__NULL_IDX) {
            uint32_t bi = node->body_index;
            if (bi != skip_idx && bi < world->body_used) {
                summa_spitflat__body_wake_idx(world, bi);
            }
        } else {
            if (sp + 2u > world->bvh_stack_cap) {
                if (!summa_spitflat__ensure_bvh_stack(world, sp + 2u)) {
                    break;
                }
            }
            world->bvh_stack[sp++] = node->child1;
            world->bvh_stack[sp++] = node->child2;
        }
    }
    summa_spitflat__propagate_wake(world);
}

static void summa_spitflat__body_update_mass(SummaSpitflat__Body* b, const SummaSpitflatShape* shape) {
    SummaSpitflatMassData md = summa_spitflat_shape_compute_mass(shape, b->density);
    b->local_center          = md.centroid;

    if (b->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
        b->mass        = 0.0;
        b->inv_mass    = 0.0;
        b->inertia     = 0.0;
        b->inv_inertia = 0.0;
        b->force       = (SummaSpitflatVec2){0.0, 0.0};
        b->torque      = 0.0;
        b->is_sleeping = 0u;
        b->sleep_timer = 0.0;
        if (b->type == SUMMA_SPITFLAT_BODY_STATIC) {
            b->linear_velocity  = (SummaSpitflatVec2){0.0, 0.0};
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

    if (b->fixed_rotation != 0u || inertia <= SUMMA_SPITFLAT__EPS) {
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
        .warm_start_scale   = 1.0,
        .enable_ccd         = true,
    };
}

SummaSpitflatWorld* summa_spitflat_world_create(const SummaSpitflatWorldConfig* config) {
    SummaSpitflatWorld* w = (SummaSpitflatWorld*)calloc(1u, sizeof(SummaSpitflatWorld));
    if (!w) {
        return nullptr;
    }
    w->event_cache = (SummaSpitflat__EventCache*)calloc(1u, sizeof(SummaSpitflat__EventCache));
    w->bvh         = (SummaSpitflat__Bvh*)calloc(1u, sizeof(SummaSpitflat__Bvh));
    if (!w->event_cache || !w->bvh) {
        free(w->event_cache);
        free(w->bvh);
        free(w);
        return nullptr;
    }
    w->config = config ? *config : summa_spitflat_world_config_default();
    if (w->config.solver_iterations == 0u) {
        w->config.solver_iterations = 1u;
    }
    if (w->config.substeps == 0u) {
        w->config.substeps = 1u;
    }
    summa_spitflat__bvh_init(w->bvh);
    w->sap_dirty = true;
    return w;
}

void summa_spitflat_world_destroy(SummaSpitflatWorld* world) {
    if (!world) {
        return;
    }
    free(world->bodies);
    free(world->body_shapes);
    free(world->solver_vels);
    free(world->body_color_mask);
    free(world->free_bodies);
    free(world->active_bodies);
    free(world->joints);
    free(world->free_joints);
    free(world->active_joints);
    free(world->blocked_joint_pairs);
    if (world->bvh) {
        summa_spitflat__bvh_free(world->bvh);
        free(world->bvh);
    }
    free(world->bvh_stack);
    free(world->sap_entries);
    free(world->grid_raw);
    free(world->grid_sorted);
    free(world->grid_large);
    free(world->grid_head);
    free(world->grid_off);
    free(world->manifolds);
    free(world->pair_map);
    free(world->solver_contacts1);
    free(world->solver_contacts2);
    free(world->solver_c1x4);
    free(world->solver_c2x4);
    free(world->ended_events);
    if (world->event_cache) {
        free(world->event_cache->events);
        free(world->event_cache);
    }
    free(world->visited);
    free(world->queue);
    free(world->island);
    free(world->body_adj_head);
    free(world->body_adj_next);
    free(world->body_adj_to);
    free(world->uf_parent);
    free(world->uf_can_sleep);
    free(world->uf_min_sleep);
    free(world);
}

void summa_spitflat_world_set_gravity(SummaSpitflatWorld* world, SummaSpitflatVec2 gravity) {
    if (!world) {
        return;
    }
    world->config.gravity = gravity;
    if (world->sleeping_body_count > 0u) {
        for (uint32_t i = 0u; i < world->body_used; i++) {
            if (world->bodies[i].alive != 0u) {
                summa_spitflat__body_wake_idx(world, i);
            }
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
        .is_bullet        = false,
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
        if (world->body_used >= world->body_cap) {
            uint32_t             new_cap = world->body_cap > 0u ? world->body_cap * 2u : 32u;
            SummaSpitflat__Body* nb =
                (SummaSpitflat__Body*)summa_spitflat__realloc_array(world->bodies, new_cap, sizeof(*nb));
            SummaSpitflatShape* ns =
                (SummaSpitflatShape*)summa_spitflat__realloc_array(world->body_shapes, new_cap, sizeof(*ns));
            SummaSpitflat__SolverVel* nv = (SummaSpitflat__SolverVel*)summa_spitflat__realloc_array(
                world->solver_vels, new_cap + 1u, sizeof(*nv));
            if (nb) {
                world->bodies = nb;
            }
            if (ns) {
                world->body_shapes = ns;
            }
            if (nv) {
                world->solver_vels = nv;
            }
            if (!nb || !ns || !nv) {
                return summa_spitflat_body_id_null();
            }
            for (uint32_t i = world->body_cap; i < new_cap; i++) {
                world->bodies[i]            = (SummaSpitflat__Body){};
                world->bodies[i].generation = 1u;
                world->body_shapes[i]       = (SummaSpitflatShape){};
                world->solver_vels[i]       = (SummaSpitflat__SolverVel){};
            }
            world->solver_vels[new_cap] = (SummaSpitflat__SolverVel){};
            world->body_cap             = new_cap;
        }
        idx = world->body_used++;
    }

    uint32_t gen = world->bodies[idx].generation;
    if (gen == 0u) {
        gen = 1u;
    }

    world->body_shapes[idx] = cfg.shape;
    world->solver_vels[idx] = (SummaSpitflat__SolverVel){};

    SummaSpitflat__Body* b = &world->bodies[idx];
    *b                     = (SummaSpitflat__Body){};
    b->alive               = 1u;
    b->generation          = gen;
    b->type                = (uint8_t)cfg.type;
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
    b->fixed_rotation      = cfg.fixed_rotation ? 1u : 0u;
    b->is_sensor           = cfg.is_sensor ? 1u : 0u;
    b->can_sleep           = cfg.can_sleep ? 1u : 0u;
    b->is_bullet           = cfg.is_bullet ? 1u : 0u;
    b->is_sleeping = (cfg.type == SUMMA_SPITFLAT_BODY_DYNAMIC && cfg.can_sleep && cfg.start_sleeping) ? 1u : 0u;
    b->user_data   = cfg.user_data;
    summa_spitflat__body_sync_shape_cache(b, &world->body_shapes[idx]);

    summa_spitflat__body_update_mass(b, &world->body_shapes[idx]);
    b->world_center   = summa_spitflat__xf_point(b->xf, b->local_center);
    b->is_active      = summa_spitflat__compute_is_active(b);
    b->tight_aabb     = summa_spitflat__shape_compute_aabb_body(b, world->body_shapes, idx);
    world->bvh->dirty = true;
    world->sap_dirty  = true;

    world->body_count++;
    if (b->is_sleeping != 0u) {
        world->sleeping_body_count++;
    }
    world->active_bodies_dirty = true;
    world->partition_dirty     = true;

    if (b->is_sleeping == 0u) {
        summa_spitflat__wake_aabb_neighbors(world, b->tight_aabb, idx);
    }

    return (SummaSpitflatBodyId){.index = idx, .generation = gen};
}

static void summa_spitflat__materialize_events(const SummaSpitflatWorld* world);
static void summa_spitflat__manifold_remove_at(SummaSpitflatWorld* world, uint32_t midx);

static void summa_spitflat__scrub_body_from_caches(SummaSpitflatWorld* world, uint32_t body_idx) {
    uint32_t i = 0u;
    while (i < world->manifold_count) {
        if (world->manifolds[i].idx_a == body_idx || world->manifolds[i].idx_b == body_idx) {
            summa_spitflat__manifold_remove_at(world, i);
        } else {
            i++;
        }
    }
}

void summa_spitflat_body_destroy(SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    uint32_t             idx = 0u;
    SummaSpitflat__Body* b   = summa_spitflat__get_body(world, id, &idx);
    if (!b) {
        return;
    }

    /* Preserve pending lazy contact events from the last completed step before scrubbing manifolds. */
    summa_spitflat__materialize_events(world);

    /* Wake all joints' partner bodies and destroy attached joints. */
    for (uint32_t j = 0u; j < world->joint_used; j++) {
        if (world->joints[j].alive && (world->joints[j].idx_a == idx || world->joints[j].idx_b == idx)) {
            SummaSpitflatJointId jid = {.index = j, .generation = world->joints[j].generation};
            summa_spitflat_joint_destroy(world, jid);
        }
    }

    SummaSpitflatAabb tight = b->tight_aabb;
    summa_spitflat__wake_aabb_neighbors(world, tight, idx);
    summa_spitflat__scrub_body_from_caches(world, idx);

    if (b->is_sleeping != 0u && world->sleeping_body_count > 0u) {
        world->sleeping_body_count--;
    }
    uint32_t next_gen = b->generation + 1u;
    if (next_gen == 0u) {
        next_gen = 1u;
    }
    *b                      = (SummaSpitflat__Body){};
    b->alive                = 0u;
    b->generation           = next_gen;
    world->solver_vels[idx] = (SummaSpitflat__SolverVel){};
    world->body_count--;
    world->active_bodies_dirty = true;
    world->partition_dirty     = true;
    world->bvh->dirty          = true;
    world->sap_dirty           = true;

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
    return b ? (SummaSpitflatBodyType)b->type : SUMMA_SPITFLAT_BODY_STATIC;
}

void summa_spitflat_body_set_type(SummaSpitflatWorld* world, SummaSpitflatBodyId id, SummaSpitflatBodyType type) {
    uint32_t             idx = 0u;
    SummaSpitflat__Body* b   = summa_spitflat__get_body(world, id, &idx);
    if (!b || (SummaSpitflatBodyType)b->type == type) {
        return;
    }
    if (b->is_sleeping != 0u && world->sleeping_body_count > 0u) {
        world->sleeping_body_count--;
    }
    b->type = (uint8_t)type;
    summa_spitflat__body_update_mass(b, &world->body_shapes[idx]);
    b->world_center            = summa_spitflat__xf_point(b->xf, b->local_center);
    b->is_active               = summa_spitflat__compute_is_active(b);
    world->active_bodies_dirty = true;
    world->partition_dirty     = true;
    if (b->is_active == 0u) {
        world->solver_vels[idx] = (SummaSpitflat__SolverVel){};
    }
    if (type == SUMMA_SPITFLAT_BODY_DYNAMIC) {
        summa_spitflat__body_wake_idx(world, idx);
    }
    summa_spitflat__wake_aabb_neighbors(world, b->tight_aabb, idx);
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
    SummaSpitflatAabb old_aabb = b->tight_aabb;
    summa_spitflat__wake_aabb_neighbors(world, old_aabb, idx);

    SummaSpitflatVec2 disp = {.x = position.x - b->xf.p.x, .y = position.y - b->xf.p.y};
    b->xf                  = summa_spitflat_transform_make(position, angle);
    b->angle               = angle;
    b->world_center        = summa_spitflat__xf_point(b->xf, b->local_center);
    summa_spitflat__body_wake_idx(world, idx);

    SummaSpitflatAabb new_aabb = summa_spitflat__shape_compute_aabb_body(b, world->body_shapes, idx);
    b->tight_aabb              = new_aabb;
    if (!world->bvh->dirty) {
        uint32_t pid = (idx < world->bvh->body_proxy_cap) ? world->bvh->body_proxy[idx] : SUMMA_SPITFLAT__NULL_IDX;
        if (pid != SUMMA_SPITFLAT__NULL_IDX) {
            if (!summa_spitflat__aabb_contains(world->bvh->nodes[pid].aabb, new_aabb)) {
                summa_spitflat__bvh_move_proxy(world->bvh, pid, new_aabb, disp, world->config.bvh_fat_margin);
            }
        } else {
            world->bvh->dirty = true;
        }
    }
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
    uint32_t             idx = 0u;
    SummaSpitflat__Body* b   = summa_spitflat__get_body(world, id, &idx);
    if (!b || b->type == SUMMA_SPITFLAT_BODY_STATIC) {
        return;
    }
    b->linear_velocity = vel;
    if (b->type == SUMMA_SPITFLAT_BODY_DYNAMIC) {
        if ((vel.x * vel.x + vel.y * vel.y) > 0.0) {
            summa_spitflat__body_wake_idx(world, idx);
        }
    } else {
        uint8_t act = summa_spitflat__compute_is_active(b);
        if (act != b->is_active) {
            b->is_active               = act;
            world->active_bodies_dirty = true;
            world->partition_dirty     = true;
            if (act == 0u) {
                world->solver_vels[idx] = (SummaSpitflat__SolverVel){};
            }
        }
    }
}

double summa_spitflat_body_get_angular_velocity(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? b->angular_velocity : 0.0;
}

void summa_spitflat_body_set_angular_velocity(SummaSpitflatWorld* world, SummaSpitflatBodyId id, double omega) {
    uint32_t             idx = 0u;
    SummaSpitflat__Body* b   = summa_spitflat__get_body(world, id, &idx);
    if (!b || b->type == SUMMA_SPITFLAT_BODY_STATIC) {
        return;
    }
    b->angular_velocity = omega;
    if (b->type == SUMMA_SPITFLAT_BODY_DYNAMIC) {
        if (fabs(omega) > 0.0) {
            summa_spitflat__body_wake_idx(world, idx);
        }
    } else {
        uint8_t act = summa_spitflat__compute_is_active(b);
        if (act != b->is_active) {
            b->is_active               = act;
            world->active_bodies_dirty = true;
            world->partition_dirty     = true;
            if (act == 0u) {
                world->solver_vels[idx] = (SummaSpitflat__SolverVel){};
            }
        }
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
    uint32_t             idx = 0u;
    SummaSpitflat__Body* b   = summa_spitflat__get_body(world, id, &idx);
    if (b) {
        b->gravity_scale = scale;
        summa_spitflat__body_wake_idx(world, idx);
    }
}

bool summa_spitflat_body_is_fixed_rotation(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? (b->fixed_rotation != 0u) : false;
}

void summa_spitflat_body_set_fixed_rotation(SummaSpitflatWorld* world, SummaSpitflatBodyId id, bool fixed) {
    uint32_t             idx = 0u;
    SummaSpitflat__Body* b   = summa_spitflat__get_body(world, id, &idx);
    uint8_t              f8  = fixed ? 1u : 0u;
    if (!b || b->fixed_rotation == f8) {
        return;
    }
    b->fixed_rotation = f8;
    if (fixed) {
        b->angular_velocity = 0.0;
    }
    summa_spitflat__body_update_mass(b, &world->body_shapes[idx]);
    summa_spitflat__body_wake_idx(world, idx);
}

bool summa_spitflat_body_is_sensor(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? (b->is_sensor != 0u) : false;
}

void summa_spitflat_body_set_sensor(SummaSpitflatWorld* world, SummaSpitflatBodyId id, bool is_sensor) {
    uint32_t             idx = 0u;
    SummaSpitflat__Body* b   = summa_spitflat__get_body(world, id, &idx);
    if (b) {
        b->is_sensor = is_sensor ? 1u : 0u;
        summa_spitflat__body_wake_idx(world, idx);
    }
}

bool summa_spitflat_body_is_bullet(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? (b->is_bullet != 0u) : false;
}

void summa_spitflat_body_set_bullet(SummaSpitflatWorld* world, SummaSpitflatBodyId id, bool is_bullet) {
    SummaSpitflat__Body* b = summa_spitflat__get_body(world, id, nullptr);
    if (b) {
        b->is_bullet = is_bullet ? 1u : 0u;
    }
}

bool summa_spitflat_body_is_sleeping(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? (b->is_sleeping != 0u) : false;
}

void summa_spitflat_body_set_awake(SummaSpitflatWorld* world, SummaSpitflatBodyId id, bool awake) {
    uint32_t             idx = 0u;
    SummaSpitflat__Body* b   = summa_spitflat__get_body(world, id, &idx);
    if (!b || b->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
        return;
    }
    if (awake) {
        summa_spitflat__body_wake_idx(world, idx);
    } else if (b->can_sleep != 0u) {
        if (b->is_sleeping == 0u) {
            b->is_sleeping = 1u;
            world->sleeping_body_count++;
            world->active_bodies_dirty = true;
            world->partition_dirty     = true;
        }
        b->is_active            = 0u;
        b->sleep_timer          = world->config.sleep_time;
        b->linear_velocity      = (SummaSpitflatVec2){0.0, 0.0};
        b->angular_velocity     = 0.0;
        b->force                = (SummaSpitflatVec2){0.0, 0.0};
        b->torque               = 0.0;
        world->solver_vels[idx] = (SummaSpitflat__SolverVel){};
    }
}

void summa_spitflat_body_set_filter(SummaSpitflatWorld* world,
                                    SummaSpitflatBodyId id,
                                    uint32_t            category_bits,
                                    uint32_t            mask_bits) {
    uint32_t             idx = 0u;
    SummaSpitflat__Body* b   = summa_spitflat__get_body(world, id, &idx);
    if (!b) {
        return;
    }
    b->category_bits = category_bits;
    b->mask_bits     = mask_bits;
    summa_spitflat__body_wake_idx(world, idx);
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
    uint32_t                   idx = 0u;
    const SummaSpitflat__Body* b   = summa_spitflat__get_body_const(world, id, &idx);
    return b ? &world->body_shapes[idx] : nullptr;
}

void summa_spitflat_body_apply_force(SummaSpitflatWorld* world, SummaSpitflatBodyId id, SummaSpitflatVec2 force) {
    uint32_t             idx = 0u;
    SummaSpitflat__Body* b   = summa_spitflat__get_body(world, id, &idx);
    if (!b || b->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
        return;
    }
    if ((force.x * force.x + force.y * force.y) > 0.0) {
        summa_spitflat__body_wake_idx(world, idx);
        b->force.x += force.x;
        b->force.y += force.y;
    }
}

void summa_spitflat_body_apply_force_at_point(SummaSpitflatWorld* world,
                                              SummaSpitflatBodyId id,
                                              SummaSpitflatVec2   force,
                                              SummaSpitflatVec2   world_point) {
    uint32_t             idx = 0u;
    SummaSpitflat__Body* b   = summa_spitflat__get_body(world, id, &idx);
    if (!b || b->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
        return;
    }
    if ((force.x * force.x + force.y * force.y) > 0.0) {
        summa_spitflat__body_wake_idx(world, idx);
        b->force.x += force.x;
        b->force.y += force.y;
        b->torque += (world_point.x - b->world_center.x) * force.y - (world_point.y - b->world_center.y) * force.x;
    }
}

void summa_spitflat_body_apply_torque(SummaSpitflatWorld* world, SummaSpitflatBodyId id, double torque) {
    uint32_t             idx = 0u;
    SummaSpitflat__Body* b   = summa_spitflat__get_body(world, id, &idx);
    if (!b || b->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
        return;
    }
    if (fabs(torque) > 0.0) {
        summa_spitflat__body_wake_idx(world, idx);
        b->torque += torque;
    }
}

void summa_spitflat_body_apply_linear_impulse(SummaSpitflatWorld* world,
                                              SummaSpitflatBodyId id,
                                              SummaSpitflatVec2   impulse) {
    uint32_t             idx = 0u;
    SummaSpitflat__Body* b   = summa_spitflat__get_body(world, id, &idx);
    if (!b || b->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
        return;
    }
    if ((impulse.x * impulse.x + impulse.y * impulse.y) > 0.0) {
        summa_spitflat__body_wake_idx(world, idx);
        b->linear_velocity.x += b->inv_mass * impulse.x;
        b->linear_velocity.y += b->inv_mass * impulse.y;
    }
}

void summa_spitflat_body_apply_angular_impulse(SummaSpitflatWorld* world, SummaSpitflatBodyId id, double impulse) {
    uint32_t             idx = 0u;
    SummaSpitflat__Body* b   = summa_spitflat__get_body(world, id, &idx);
    if (!b || b->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
        return;
    }
    if (fabs(impulse) > 0.0) {
        summa_spitflat__body_wake_idx(world, idx);
        b->angular_velocity += b->inv_inertia * impulse;
    }
}

void summa_spitflat_body_apply_impulse_at_point(SummaSpitflatWorld* world,
                                                SummaSpitflatBodyId id,
                                                SummaSpitflatVec2   impulse,
                                                SummaSpitflatVec2   world_point) {
    uint32_t             idx = 0u;
    SummaSpitflat__Body* b   = summa_spitflat__get_body(world, id, &idx);
    if (!b || b->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
        return;
    }
    if ((impulse.x * impulse.x + impulse.y * impulse.y) > 0.0) {
        summa_spitflat__body_wake_idx(world, idx);
        b->linear_velocity.x += b->inv_mass * impulse.x;
        b->linear_velocity.y += b->inv_mass * impulse.y;
        b->angular_velocity += b->inv_inertia * ((world_point.x - b->world_center.x) * impulse.y -
                                                 (world_point.y - b->world_center.y) * impulse.x);
    }
}

uint32_t summa_spitflat_body_get_world_vertices(const SummaSpitflatWorld* world,
                                                SummaSpitflatBodyId       id,
                                                SummaSpitflatVec2*        out_verts,
                                                uint32_t                  max_verts) {
    uint32_t                   idx = 0u;
    const SummaSpitflat__Body* b   = summa_spitflat__get_body_const(world, id, &idx);
    if (!b || !out_verts || max_verts == 0u) {
        return 0u;
    }
    const SummaSpitflatShape* shape   = &world->body_shapes[idx];
    uint32_t                  written = 0u;
    switch (shape->type) {
    case SUMMA_SPITFLAT_SHAPE_BOX:
    case SUMMA_SPITFLAT_SHAPE_POLYGON:
        written = shape->data.polygon.count < max_verts ? shape->data.polygon.count : max_verts;
        for (uint32_t i = 0u; i < written; i++) {
            out_verts[i] = summa_spitflat__xf_point(b->xf, shape->data.polygon.vertices[i]);
        }
        break;
    case SUMMA_SPITFLAT_SHAPE_CAPSULE:
        if (max_verts >= 1u) {
            out_verts[written++] = summa_spitflat__xf_point(b->xf, shape->data.capsule.p1);
        }
        if (max_verts >= 2u) {
            out_verts[written++] = summa_spitflat__xf_point(b->xf, shape->data.capsule.p2);
        }
        break;
    case SUMMA_SPITFLAT_SHAPE_SEGMENT:
        if (max_verts >= 1u) {
            out_verts[written++] = summa_spitflat__xf_point(b->xf, shape->data.segment.p1);
        }
        if (max_verts >= 2u) {
            out_verts[written++] = summa_spitflat__xf_point(b->xf, shape->data.segment.p2);
        }
        break;
    case SUMMA_SPITFLAT_SHAPE_CIRCLE:
        out_verts[0] = summa_spitflat__xf_point(b->xf, shape->data.circle.center);
        written      = 1u;
        break;
    }
    return written;
}

SummaSpitflatAabb summa_spitflat_body_get_aabb(const SummaSpitflatWorld* world, SummaSpitflatBodyId id) {
    const SummaSpitflat__Body* b = summa_spitflat__get_body_const(world, id, nullptr);
    return b ? b->tight_aabb : (SummaSpitflatAabb){};
}

/* ── Joints API & Solver Implementation ──────────────────────────────────── */

static bool summa_spitflat__invert_2x2(const double k[2][2], double inv[2][2]) {
    double det = k[0][0] * k[1][1] - k[0][1] * k[1][0];
    if (fabs(det) <= 1e-18) {
        return false;
    }
    double inv_det = 1.0 / det;
    inv[0][0]      = k[1][1] * inv_det;
    inv[0][1]      = -k[0][1] * inv_det;
    inv[1][0]      = -k[1][0] * inv_det;
    inv[1][1]      = k[0][0] * inv_det;
    return true;
}

static bool summa_spitflat__invert_3x3_sym(const double k[3][3], double inv[3][3]) {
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

    inv[0][0] = c00 * inv_det;
    inv[0][1] = c01 * inv_det;
    inv[0][2] = c02 * inv_det;
    inv[1][0] = inv[0][1];
    inv[1][1] = c11 * inv_det;
    inv[1][2] = c12 * inv_det;
    inv[2][0] = inv[0][2];
    inv[2][1] = inv[1][2];
    inv[2][2] = c22 * inv_det;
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

SummaSpitflatJointDef summa_spitflat_joint_def_prismatic(SummaSpitflatBodyId body_a,
                                                         SummaSpitflatBodyId body_b,
                                                         SummaSpitflatVec2   world_anchor,
                                                         SummaSpitflatVec2   world_axis) {
    SummaSpitflatJointDef def        = {};
    def.type                         = SUMMA_SPITFLAT_JOINT_PRISMATIC;
    def.body_a                       = body_a;
    def.body_b                       = body_b;
    def.collide_connected            = false;
    def.as.prismatic.local_anchor_a  = world_anchor;
    def.as.prismatic.local_anchor_b  = world_anchor;
    def.as.prismatic.local_axis_a    = world_axis;
    def.as.prismatic.reference_angle = NAN;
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
        if (world->joint_used >= world->joint_cap) {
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
        jidx = world->joint_used++;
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
        j->def.as.revolute.local_anchor_a = summa_spitflat__xf_inv_point(ba->xf, def->as.revolute.local_anchor_a);
        j->def.as.revolute.local_anchor_b = summa_spitflat__xf_inv_point(bb->xf, def->as.revolute.local_anchor_b);
        if (isnan(def->as.revolute.reference_angle)) {
            j->def.as.revolute.reference_angle = bb->angle - ba->angle;
        }
        if (j->def.as.revolute.lower_angle > j->def.as.revolute.upper_angle) {
            double tmp                     = j->def.as.revolute.lower_angle;
            j->def.as.revolute.lower_angle = j->def.as.revolute.upper_angle;
            j->def.as.revolute.upper_angle = tmp;
        }
        if (j->def.as.revolute.motor_damping < 0.0) {
            j->def.as.revolute.motor_damping = 0.0;
        }
        break;
    case SUMMA_SPITFLAT_JOINT_DISTANCE:
        j->def.as.distance.local_anchor_a = summa_spitflat__xf_inv_point(ba->xf, def->as.distance.local_anchor_a);
        j->def.as.distance.local_anchor_b = summa_spitflat__xf_inv_point(bb->xf, def->as.distance.local_anchor_b);
        if (def->as.distance.length < 0.0) {
            j->def.as.distance.length =
                summa_spitflat_vec2_dist(def->as.distance.local_anchor_a, def->as.distance.local_anchor_b);
        }
        if (j->def.as.distance.min_length > j->def.as.distance.max_length) {
            double tmp                    = j->def.as.distance.min_length;
            j->def.as.distance.min_length = j->def.as.distance.max_length;
            j->def.as.distance.max_length = tmp;
        }
        break;
    case SUMMA_SPITFLAT_JOINT_SPRING:
        j->def.as.spring.local_anchor_a = summa_spitflat__xf_inv_point(ba->xf, def->as.spring.local_anchor_a);
        j->def.as.spring.local_anchor_b = summa_spitflat__xf_inv_point(bb->xf, def->as.spring.local_anchor_b);
        if (def->as.spring.rest_length < 0.0) {
            j->def.as.spring.rest_length =
                summa_spitflat_vec2_dist(def->as.spring.local_anchor_a, def->as.spring.local_anchor_b);
        }
        break;
    case SUMMA_SPITFLAT_JOINT_WELD:
        j->def.as.weld.local_anchor_a = summa_spitflat__xf_inv_point(ba->xf, def->as.weld.local_anchor_a);
        j->def.as.weld.local_anchor_b = summa_spitflat__xf_inv_point(bb->xf, def->as.weld.local_anchor_b);
        if (isnan(def->as.weld.reference_angle)) {
            j->def.as.weld.reference_angle = bb->angle - ba->angle;
        }
        break;
    case SUMMA_SPITFLAT_JOINT_MOUSE:
        j->def.as.mouse.local_anchor = isnan(def->as.mouse.local_anchor.x)
                                           ? bb->local_center
                                           : summa_spitflat__xf_inv_point(bb->xf, def->as.mouse.local_anchor);
        bb->mouse_joint_count++;
        world->mouse_joint_count++;
        break;
    case SUMMA_SPITFLAT_JOINT_PRISMATIC: {
        j->def.as.prismatic.local_anchor_a = summa_spitflat__xf_inv_point(ba->xf, def->as.prismatic.local_anchor_a);
        j->def.as.prismatic.local_anchor_b = summa_spitflat__xf_inv_point(bb->xf, def->as.prismatic.local_anchor_b);
        SummaSpitflatVec2 ax               = summa_spitflat_vec2_normalize(def->as.prismatic.local_axis_a);
        if (summa_spitflat_vec2_len_sq(ax) <= 1e-12) {
            ax = summa_spitflat_vec2(1.0, 0.0);
        }
        j->def.as.prismatic.local_axis_a = summa_spitflat__rot_inv_vec(ba->xf.q, ax);
        if (isnan(def->as.prismatic.reference_angle)) {
            j->def.as.prismatic.reference_angle = bb->angle - ba->angle;
        }
        if (j->def.as.prismatic.lower_translation > j->def.as.prismatic.upper_translation) {
            double tmp                            = j->def.as.prismatic.lower_translation;
            j->def.as.prismatic.lower_translation = j->def.as.prismatic.upper_translation;
            j->def.as.prismatic.upper_translation = tmp;
        }
        if (j->def.as.prismatic.motor_damping < 0.0) {
            j->def.as.prismatic.motor_damping = 0.0;
        }
        break;
    }
    }
    if (j->def.break_impulse < 0.0) {
        j->def.break_impulse = 0.0;
    }

    if (!def->collide_connected && idx_a != idx_b) {
        if (world->blocked_joint_pair_count >= world->blocked_joint_pair_cap) {
            uint32_t  new_cap = world->blocked_joint_pair_cap > 0u ? world->blocked_joint_pair_cap * 2u : 16u;
            uint64_t* next =
                (uint64_t*)summa_spitflat__realloc_array(world->blocked_joint_pairs, new_cap, sizeof(*next));
            if (next) {
                world->blocked_joint_pairs    = next;
                world->blocked_joint_pair_cap = new_cap;
            }
        }
        if (world->blocked_joint_pair_count < world->blocked_joint_pair_cap) {
            uint32_t lo                                                   = idx_a < idx_b ? idx_a : idx_b;
            uint32_t hi                                                   = idx_a < idx_b ? idx_b : idx_a;
            world->blocked_joint_pairs[world->blocked_joint_pair_count++] = summa_spitflat__pair_key(lo, hi);
            ba->non_colliding_joint_count++;
            bb->non_colliding_joint_count++;
        }
    }

    summa_spitflat__body_wake_idx(world, idx_a);
    summa_spitflat__body_wake_idx(world, idx_b);
    world->joint_count++;
    return (SummaSpitflatJointId){.index = jidx, .generation = gen};
}

void summa_spitflat_joint_destroy(SummaSpitflatWorld* world, SummaSpitflatJointId id) {
    uint32_t              jidx = 0u;
    SummaSpitflat__Joint* j    = summa_spitflat__get_joint(world, id, &jidx);
    if (!j) {
        return;
    }

    if (j->def.type == SUMMA_SPITFLAT_JOINT_MOUSE) {
        if (j->idx_b < world->body_used && world->bodies[j->idx_b].mouse_joint_count > 0u) {
            world->bodies[j->idx_b].mouse_joint_count--;
        }
        if (world->mouse_joint_count > 0u) {
            world->mouse_joint_count--;
        }
    }

    if (!j->def.collide_connected && j->idx_a != j->idx_b) {
        uint32_t lo  = j->idx_a < j->idx_b ? j->idx_a : j->idx_b;
        uint32_t hi  = j->idx_a < j->idx_b ? j->idx_b : j->idx_a;
        uint64_t key = summa_spitflat__pair_key(lo, hi);
        for (uint32_t k = 0u; k < world->blocked_joint_pair_count; k++) {
            if (world->blocked_joint_pairs[k] == key) {
                world->blocked_joint_pairs[k] = world->blocked_joint_pairs[--world->blocked_joint_pair_count];
                break;
            }
        }
        if (j->idx_a < world->body_used && world->bodies[j->idx_a].non_colliding_joint_count > 0u) {
            world->bodies[j->idx_a].non_colliding_joint_count--;
        }
        if (j->idx_b < world->body_used && world->bodies[j->idx_b].non_colliding_joint_count > 0u) {
            world->bodies[j->idx_b].non_colliding_joint_count--;
        }
    }

    if (j->idx_a < world->body_used) {
        summa_spitflat__body_wake_idx(world, j->idx_a);
    }
    if (j->idx_b < world->body_used) {
        summa_spitflat__body_wake_idx(world, j->idx_b);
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
    if (j->idx_b < world->body_used) {
        summa_spitflat__body_wake_idx(world, j->idx_b);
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
    if (!j) {
        return;
    }
    if (j->def.type == SUMMA_SPITFLAT_JOINT_REVOLUTE) {
        j->def.as.revolute.enable_motor     = enable_motor;
        j->def.as.revolute.motor_speed      = motor_speed;
        j->def.as.revolute.max_motor_torque = max_motor_torque >= 0.0 ? max_motor_torque : 0.0;
    } else if (j->def.type == SUMMA_SPITFLAT_JOINT_PRISMATIC) {
        j->def.as.prismatic.enable_motor    = enable_motor;
        j->def.as.prismatic.motor_speed     = motor_speed;
        j->def.as.prismatic.max_motor_force = max_motor_torque >= 0.0 ? max_motor_torque : 0.0;
    } else {
        return;
    }
    if (j->idx_a < world->body_used) {
        summa_spitflat__body_wake_idx(world, j->idx_a);
    }
    if (j->idx_b < world->body_used) {
        summa_spitflat__body_wake_idx(world, j->idx_b);
    }
}

void summa_spitflat_joint_set_motor_damping(SummaSpitflatWorld* world, SummaSpitflatJointId id, double motor_damping) {
    SummaSpitflat__Joint* j = summa_spitflat__get_joint(world, id, nullptr);
    if (!j) {
        return;
    }
    double d = motor_damping >= 0.0 ? motor_damping : 0.0;
    if (j->def.type == SUMMA_SPITFLAT_JOINT_REVOLUTE) {
        j->def.as.revolute.motor_damping = d;
    } else if (j->def.type == SUMMA_SPITFLAT_JOINT_PRISMATIC) {
        j->def.as.prismatic.motor_damping = d;
    } else {
        return;
    }
    if (j->idx_a < world->body_used) {
        summa_spitflat__body_wake_idx(world, j->idx_a);
    }
    if (j->idx_b < world->body_used) {
        summa_spitflat__body_wake_idx(world, j->idx_b);
    }
}

void summa_spitflat_joint_set_limits(
    SummaSpitflatWorld* world, SummaSpitflatJointId id, bool enable_limit, double lower_angle, double upper_angle) {
    SummaSpitflat__Joint* j = summa_spitflat__get_joint(world, id, nullptr);
    if (!j) {
        return;
    }
    double lo = lower_angle <= upper_angle ? lower_angle : upper_angle;
    double hi = lower_angle <= upper_angle ? upper_angle : lower_angle;
    if (j->def.type == SUMMA_SPITFLAT_JOINT_REVOLUTE) {
        j->def.as.revolute.enable_limit = enable_limit;
        j->def.as.revolute.lower_angle  = lo;
        j->def.as.revolute.upper_angle  = hi;
    } else if (j->def.type == SUMMA_SPITFLAT_JOINT_PRISMATIC) {
        j->def.as.prismatic.enable_limit      = enable_limit;
        j->def.as.prismatic.lower_translation = lo;
        j->def.as.prismatic.upper_translation = hi;
    } else if (j->def.type == SUMMA_SPITFLAT_JOINT_DISTANCE) {
        j->def.as.distance.enable_limit = enable_limit;
        j->def.as.distance.min_length   = lo >= 0.0 ? lo : 0.0;
        j->def.as.distance.max_length   = hi >= 0.0 ? hi : 0.0;
    } else {
        return;
    }
    if (j->idx_a < world->body_used) {
        summa_spitflat__body_wake_idx(world, j->idx_a);
    }
    if (j->idx_b < world->body_used) {
        summa_spitflat__body_wake_idx(world, j->idx_b);
    }
}

void summa_spitflat_joint_set_break_impulse(SummaSpitflatWorld* world, SummaSpitflatJointId id, double break_impulse) {
    SummaSpitflat__Joint* j = summa_spitflat__get_joint(world, id, nullptr);
    if (!j) {
        return;
    }
    j->def.break_impulse = break_impulse >= 0.0 ? break_impulse : 0.0;
}

double summa_spitflat_joint_get_reaction_impulse(const SummaSpitflatWorld* world, SummaSpitflatJointId id) {
    const SummaSpitflat__Joint* j = summa_spitflat__get_joint_const(world, id, nullptr);
    return j ? j->reaction_impulse : 0.0;
}

double summa_spitflat_joint_get_revolute_angle(const SummaSpitflatWorld* world, SummaSpitflatJointId id) {
    const SummaSpitflat__Joint* j = summa_spitflat__get_joint_const(world, id, nullptr);
    if (!j || j->def.type != SUMMA_SPITFLAT_JOINT_REVOLUTE) {
        return 0.0;
    }
    return world->bodies[j->idx_b].angle - world->bodies[j->idx_a].angle - j->def.as.revolute.reference_angle;
}

double summa_spitflat_joint_get_prismatic_translation(const SummaSpitflatWorld* world, SummaSpitflatJointId id) {
    const SummaSpitflat__Joint* j = summa_spitflat__get_joint_const(world, id, nullptr);
    if (!j || j->def.type != SUMMA_SPITFLAT_JOINT_PRISMATIC) {
        return 0.0;
    }
    const SummaSpitflat__Body* a  = &world->bodies[j->idx_a];
    const SummaSpitflat__Body* b  = &world->bodies[j->idx_b];
    SummaSpitflatVec2          pa = summa_spitflat__xf_point(a->xf, j->def.as.prismatic.local_anchor_a);
    SummaSpitflatVec2          pb = summa_spitflat__xf_point(b->xf, j->def.as.prismatic.local_anchor_b);
    SummaSpitflatVec2          ax = summa_spitflat__rot_vec(a->xf.q, j->def.as.prismatic.local_axis_a);
    return (pb.x - pa.x) * ax.x + (pb.y - pa.y) * ax.y;
}

static void summa_spitflat__joint_prestep_revolute(SummaSpitflatWorld*        world,
                                                   SummaSpitflat__Joint*      j,
                                                   const SummaSpitflat__Body* a,
                                                   const SummaSpitflat__Body* b,
                                                   SummaSpitflat__SolverVel*  va,
                                                   SummaSpitflat__SolverVel*  vb,
                                                   double                     dt) {
    SummaSpitflat__RevoluteSolver* s  = &j->solver.revolute;
    double                         mA = a->inv_mass;
    double                         iA = a->inv_inertia;
    double                         mB = b->inv_mass;
    double                         iB = b->inv_inertia;

    s->r_a = summa_spitflat__rot_vec(a->xf.q,
                                     (SummaSpitflatVec2){j->def.as.revolute.local_anchor_a.x - a->local_center.x,
                                                         j->def.as.revolute.local_anchor_a.y - a->local_center.y});
    s->r_b = summa_spitflat__rot_vec(b->xf.q,
                                     (SummaSpitflatVec2){j->def.as.revolute.local_anchor_b.x - b->local_center.x,
                                                         j->def.as.revolute.local_anchor_b.y - b->local_center.y});

    double k[2][2] = {
        {mA + mB + s->r_a.y * s->r_a.y * iA + s->r_b.y * s->r_b.y * iB,
         -s->r_a.x * s->r_a.y * iA - s->r_b.x * s->r_b.y * iB},
        {-s->r_a.x * s->r_a.y * iA - s->r_b.x * s->r_b.y * iB,
         mA + mB + s->r_a.x * s->r_a.x * iA + s->r_b.x * s->r_b.x * iB},
    };
    s->has_k_inv = summa_spitflat__invert_2x2(k, s->k_inv);

    double err_x = (b->world_center.x + s->r_b.x) - (a->world_center.x + s->r_a.x);
    double err_y = (b->world_center.y + s->r_b.y) - (a->world_center.y + s->r_a.y);
    double b_dt  = world->config.baumgarte_beta / dt;
    s->bias_x    = b_dt * err_x;
    s->bias_y    = b_dt * err_y;

    double axial_inv = iA + iB;
    s->motor_mass    = axial_inv > 1e-18 ? 1.0 / axial_inv : 0.0;
    if (j->def.as.revolute.motor_damping > 1e-12 && dt > 0.0 && axial_inv > 1e-18) {
        s->motor_gamma = 1.0 / (dt * j->def.as.revolute.motor_damping);
        s->motor_eff   = 1.0 / (axial_inv + s->motor_gamma);
    } else {
        s->motor_gamma = 0.0;
        s->motor_eff   = s->motor_mass;
    }
    s->angle = b->angle - a->angle - j->def.as.revolute.reference_angle;

    int prev_state = s->limit_state;
    s->limit_state = 0;
    if (j->def.as.revolute.enable_limit && axial_inv > 1e-18) {
        if (fabs(j->def.as.revolute.upper_angle - j->def.as.revolute.lower_angle) < 1e-4) {
            if (prev_state != 3) {
                s->lower_impulse = 0.0;
                s->upper_impulse = 0.0;
            }
            s->limit_state = 3;
        } else if (s->angle <= j->def.as.revolute.lower_angle) {
            if (prev_state != 1) {
                s->lower_impulse = 0.0;
            }
            s->upper_impulse = 0.0;
            s->limit_state   = 1;
        } else if (s->angle >= j->def.as.revolute.upper_angle) {
            if (prev_state != 2) {
                s->upper_impulse = 0.0;
            }
            s->lower_impulse = 0.0;
            s->limit_state   = 2;
        } else {
            s->lower_impulse = 0.0;
            s->upper_impulse = 0.0;
        }
    } else {
        s->lower_impulse = 0.0;
        s->upper_impulse = 0.0;
    }
    if (!j->def.as.revolute.enable_motor && j->def.as.revolute.motor_damping <= 1e-12) {
        s->motor_impulse = 0.0;
    }

    double warm = world->config.warm_start_scale >= 0.0 ? world->config.warm_start_scale : 1.0;
    s->impulse_x *= warm;
    s->impulse_y *= warm;
    s->motor_impulse *= warm;
    s->lower_impulse *= warm;
    s->upper_impulse *= warm;

    double px    = s->impulse_x;
    double py    = s->impulse_y;
    double axial = s->motor_impulse + s->lower_impulse - s->upper_impulse;
    va->vx -= mA * px;
    va->vy -= mA * py;
    va->w -= iA * (s->r_a.x * py - s->r_a.y * px + axial);
    vb->vx += mB * px;
    vb->vy += mB * py;
    vb->w += iB * (s->r_b.x * py - s->r_b.y * px + axial);
}

static void summa_spitflat__joint_prestep_distance(SummaSpitflatWorld*        world,
                                                   SummaSpitflat__Joint*      j,
                                                   const SummaSpitflat__Body* a,
                                                   const SummaSpitflat__Body* b,
                                                   SummaSpitflat__SolverVel*  va,
                                                   SummaSpitflat__SolverVel*  vb,
                                                   double                     dt) {
    SummaSpitflat__DistanceSolver* s  = &j->solver.distance;
    double                         mA = a->inv_mass;
    double                         iA = a->inv_inertia;
    double                         mB = b->inv_mass;
    double                         iB = b->inv_inertia;

    s->r_a     = summa_spitflat__rot_vec(a->xf.q,
                                         (SummaSpitflatVec2){j->def.as.distance.local_anchor_a.x - a->local_center.x,
                                                             j->def.as.distance.local_anchor_a.y - a->local_center.y});
    s->r_b     = summa_spitflat__rot_vec(b->xf.q,
                                         (SummaSpitflatVec2){j->def.as.distance.local_anchor_b.x - b->local_center.x,
                                                             j->def.as.distance.local_anchor_b.y - b->local_center.y});
    double dx  = (b->world_center.x + s->r_b.x) - (a->world_center.x + s->r_a.x);
    double dy  = (b->world_center.y + s->r_b.y) - (a->world_center.y + s->r_a.y);
    double len = sqrt(dx * dx + dy * dy);
    s->u       = len > 1e-9 ? (SummaSpitflatVec2){dx / len, dy / len} : (SummaSpitflatVec2){1.0, 0.0};
    double cr_a    = summa_spitflat__cross(s->r_a, s->u);
    double cr_b    = summa_spitflat__cross(s->r_b, s->u);
    double inv_eff = mA + mB + iA * cr_a * cr_a + iB * cr_b * cr_b;
    s->mass        = inv_eff > 1e-18 ? 1.0 / inv_eff : 0.0;

    int prev_state = s->limit_state;
    if (j->def.as.distance.enable_limit) {
        double lo   = j->def.as.distance.min_length;
        double hi   = j->def.as.distance.max_length;
        double slop = 0.002;
        if (fabs(hi - lo) < 1e-4) {
            s->limit_state = 3;
            s->bias        = (world->config.baumgarte_beta / dt) * (len - lo);
        } else if (len < lo) {
            s->limit_state = 1;
            double err     = (len - lo) + slop;
            s->bias        = (world->config.baumgarte_beta / dt) * (err < 0.0 ? err : 0.0);
        } else if (len > hi) {
            s->limit_state = 2;
            double err     = (len - hi) - slop;
            s->bias        = (world->config.baumgarte_beta / dt) * (err > 0.0 ? err : 0.0);
        } else {
            s->limit_state = 0;
            s->bias        = 0.0;
            s->impulse     = 0.0;
        }
        if (s->limit_state != prev_state) {
            s->impulse = 0.0;
        }
    } else {
        s->limit_state = 3;
        s->bias        = (world->config.baumgarte_beta / dt) * (len - j->def.as.distance.length);
    }

    double warm = world->config.warm_start_scale >= 0.0 ? world->config.warm_start_scale : 1.0;
    s->impulse *= warm;
    if (s->limit_state != 0) {
        double px = s->u.x * s->impulse;
        double py = s->u.y * s->impulse;
        va->vx -= mA * px;
        va->vy -= mA * py;
        va->w -= iA * (s->r_a.x * py - s->r_a.y * px);
        vb->vx += mB * px;
        vb->vy += mB * py;
        vb->w += iB * (s->r_b.x * py - s->r_b.y * px);
    }
}

static void summa_spitflat__joint_prestep_spring(SummaSpitflat__Joint*      j,
                                                 const SummaSpitflat__Body* a,
                                                 const SummaSpitflat__Body* b,
                                                 SummaSpitflat__SolverVel*  va,
                                                 SummaSpitflat__SolverVel*  vb,
                                                 double                     dt) {
    SummaSpitflat__SpringSolver* s  = &j->solver.spring;
    double                       mA = a->inv_mass;
    double                       iA = a->inv_inertia;
    double                       mB = b->inv_mass;
    double                       iB = b->inv_inertia;

    s->r_a      = summa_spitflat__rot_vec(a->xf.q,
                                          (SummaSpitflatVec2){j->def.as.spring.local_anchor_a.x - a->local_center.x,
                                                              j->def.as.spring.local_anchor_a.y - a->local_center.y});
    s->r_b      = summa_spitflat__rot_vec(b->xf.q,
                                          (SummaSpitflatVec2){j->def.as.spring.local_anchor_b.x - b->local_center.x,
                                                              j->def.as.spring.local_anchor_b.y - b->local_center.y});
    double dx   = (b->world_center.x + s->r_b.x) - (a->world_center.x + s->r_a.x);
    double dy   = (b->world_center.y + s->r_b.y) - (a->world_center.y + s->r_a.y);
    double len  = sqrt(dx * dx + dy * dy);
    s->u        = len > 1e-9 ? (SummaSpitflatVec2){dx / len, dy / len} : (SummaSpitflatVec2){0.0, 1.0};
    double cr_a = summa_spitflat__cross(s->r_a, s->u);
    double cr_b = summa_spitflat__cross(s->r_b, s->u);
    double inv_eff  = mA + mB + iA * cr_a * cr_a + iB * cr_b * cr_b;
    double eff_mass = inv_eff > 1e-18 ? 1.0 / inv_eff : 0.0;
    double k_stiff  = j->def.as.spring.stiffness;
    double c_damp   = j->def.as.spring.damping;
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
    double px = s->u.x * s->impulse;
    double py = s->u.y * s->impulse;
    va->vx -= mA * px;
    va->vy -= mA * py;
    va->w -= iA * (s->r_a.x * py - s->r_a.y * px);
    vb->vx += mB * px;
    vb->vy += mB * py;
    vb->w += iB * (s->r_b.x * py - s->r_b.y * px);
}

static void summa_spitflat__joint_prestep_weld(SummaSpitflatWorld*        world,
                                               SummaSpitflat__Joint*      j,
                                               const SummaSpitflat__Body* a,
                                               const SummaSpitflat__Body* b,
                                               SummaSpitflat__SolverVel*  va,
                                               SummaSpitflat__SolverVel*  vb,
                                               double                     dt) {
    SummaSpitflat__WeldSolver* s  = &j->solver.weld;
    double                     mA = a->inv_mass;
    double                     iA = a->inv_inertia;
    double                     mB = b->inv_mass;
    double                     iB = b->inv_inertia;

    s->r_a = summa_spitflat__rot_vec(a->xf.q,
                                     (SummaSpitflatVec2){j->def.as.weld.local_anchor_a.x - a->local_center.x,
                                                         j->def.as.weld.local_anchor_a.y - a->local_center.y});
    s->r_b = summa_spitflat__rot_vec(b->xf.q,
                                     (SummaSpitflatVec2){j->def.as.weld.local_anchor_b.x - b->local_center.x,
                                                         j->def.as.weld.local_anchor_b.y - b->local_center.y});

    double k[3][3];
    k[0][0] = mA + mB + s->r_a.y * s->r_a.y * iA + s->r_b.y * s->r_b.y * iB;
    k[0][1] = -s->r_a.x * s->r_a.y * iA - s->r_b.x * s->r_b.y * iB;
    k[0][2] = -s->r_a.y * iA - s->r_b.y * iB;
    k[1][0] = k[0][1];
    k[1][1] = mA + mB + s->r_a.x * s->r_a.x * iA + s->r_b.x * s->r_b.x * iB;
    k[1][2] = s->r_a.x * iA + s->r_b.x * iB;
    k[2][0] = k[0][2];
    k[2][1] = k[1][2];
    k[2][2] = iA + iB;

    double err_vx = (b->world_center.x + s->r_b.x) - (a->world_center.x + s->r_a.x);
    double err_vy = (b->world_center.y + s->r_b.y) - (a->world_center.y + s->r_a.y);
    double err_w  = b->angle - a->angle - j->def.as.weld.reference_angle;
    s->bias_x     = (world->config.baumgarte_beta / dt) * err_vx;
    s->bias_y     = (world->config.baumgarte_beta / dt) * err_vy;
    s->gamma      = 0.0;
    s->bias_w     = (world->config.baumgarte_beta / dt) * err_w;

    if (j->def.as.weld.frequency_hz > 0.0 && (iA + iB) > 1e-18) {
        double m_ang = 1.0 / (iA + iB);
        double omega = SUMMA_SPITFLAT_TWO_PI * j->def.as.weld.frequency_hz;
        double k_ang = m_ang * omega * omega;
        double c_ang = 2.0 * m_ang * j->def.as.weld.damping_ratio * omega;
        double denom = dt * (c_ang + dt * k_ang);
        s->gamma     = denom > 1e-18 ? 1.0 / denom : 0.0;
        s->bias_w    = dt * k_ang * s->gamma * err_w;
        k[2][2] += s->gamma;
    }

    s->use_2x2 = ((iA + iB) <= 1e-18 && s->gamma <= 1e-18);
    if (s->use_2x2) {
        double k2[2][2] = {{k[0][0], k[0][1]}, {k[1][0], k[1][1]}};
        s->has_inv      = summa_spitflat__invert_2x2(k2, s->k_inv_2x2);
    } else {
        s->has_inv = summa_spitflat__invert_3x3_sym(k, s->k_inv_3x3);
    }

    double px = s->impulse_x;
    double py = s->impulse_y;
    va->vx -= mA * px;
    va->vy -= mA * py;
    va->w -= iA * (s->r_a.x * py - s->r_a.y * px + s->impulse_w);
    vb->vx += mB * px;
    vb->vy += mB * py;
    vb->w += iB * (s->r_b.x * py - s->r_b.y * px + s->impulse_w);
}

static bool summa_spitflat__joint_prestep_mouse(SummaSpitflat__Joint*      j,
                                                const SummaSpitflat__Body* b,
                                                SummaSpitflat__SolverVel*  vb,
                                                double                     dt) {
    SummaSpitflat__MouseSolver* s = &j->solver.mouse;
    if (b->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
        j->active_solver = false;
        return false;
    }
    double mB      = b->inv_mass;
    double iB      = b->inv_inertia;
    s->r_b         = summa_spitflat__rot_vec(b->xf.q,
                                             (SummaSpitflatVec2){j->def.as.mouse.local_anchor.x - b->local_center.x,
                                                                 j->def.as.mouse.local_anchor.y - b->local_center.y});
    double omega   = SUMMA_SPITFLAT_TWO_PI * j->def.as.mouse.frequency_hz;
    double k_st    = b->mass * omega * omega;
    double c_damp  = 2.0 * b->mass * j->def.as.mouse.damping_ratio * omega;
    double denom   = dt * (c_damp + dt * k_st);
    s->gamma       = denom > 1e-18 ? 1.0 / denom : 0.0;
    double sc      = dt * k_st * s->gamma;
    s->bias.x      = sc * ((b->world_center.x + s->r_b.x) - j->def.as.mouse.target.x);
    s->bias.y      = sc * ((b->world_center.y + s->r_b.y) - j->def.as.mouse.target.y);
    s->max_impulse = j->def.as.mouse.max_force * dt;

    double k[2][2] = {
        {mB + s->r_b.y * s->r_b.y * iB + s->gamma, -s->r_b.x * s->r_b.y * iB},
        {-s->r_b.x * s->r_b.y * iB, mB + s->r_b.x * s->r_b.x * iB + s->gamma},
    };
    s->has_k_inv = summa_spitflat__invert_2x2(k, s->k_inv);

    vb->vx += mB * s->impulse.x;
    vb->vy += mB * s->impulse.y;
    vb->w += iB * (s->r_b.x * s->impulse.y - s->r_b.y * s->impulse.x);
    return true;
}

static void summa_spitflat__joint_prestep_prismatic(SummaSpitflatWorld*        world,
                                                    SummaSpitflat__Joint*      j,
                                                    const SummaSpitflat__Body* a,
                                                    const SummaSpitflat__Body* b,
                                                    SummaSpitflat__SolverVel*  va,
                                                    SummaSpitflat__SolverVel*  vb,
                                                    double                     dt) {
    SummaSpitflat__PrismaticSolver* s  = &j->solver.prismatic;
    double                          mA = a->inv_mass;
    double                          iA = a->inv_inertia;
    double                          mB = b->inv_mass;
    double                          iB = b->inv_inertia;

    s->r_a = summa_spitflat__rot_vec(a->xf.q,
                                     (SummaSpitflatVec2){j->def.as.prismatic.local_anchor_a.x - a->local_center.x,
                                                         j->def.as.prismatic.local_anchor_a.y - a->local_center.y});
    s->r_b = summa_spitflat__rot_vec(b->xf.q,
                                     (SummaSpitflatVec2){j->def.as.prismatic.local_anchor_b.x - b->local_center.x,
                                                         j->def.as.prismatic.local_anchor_b.y - b->local_center.y});
    SummaSpitflatVec2 d = {
        .x = (b->world_center.x + s->r_b.x) - (a->world_center.x + s->r_a.x),
        .y = (b->world_center.y + s->r_b.y) - (a->world_center.y + s->r_a.y),
    };

    s->axis = summa_spitflat__rot_vec(a->xf.q, j->def.as.prismatic.local_axis_a);
    s->perp = (SummaSpitflatVec2){.x = -s->axis.y, .y = s->axis.x};

    SummaSpitflatVec2 d_plus_ra = {.x = d.x + s->r_a.x, .y = d.y + s->r_a.y};
    s->s1                       = summa_spitflat__cross(d_plus_ra, s->perp);
    s->s2                       = summa_spitflat__cross(s->r_b, s->perp);
    s->a1                       = summa_spitflat__cross(d_plus_ra, s->axis);
    s->a2                       = summa_spitflat__cross(s->r_b, s->axis);

    double k[2][2];
    k[0][0] = mA + mB + iA * s->s1 * s->s1 + iB * s->s2 * s->s2;
    k[0][1] = iA * s->s1 + iB * s->s2;
    k[1][0] = k[0][1];
    k[1][1] = iA + iB;
    if (k[1][1] <= 1e-18) {
        k[1][1] = 1.0;
    }
    s->has_k_inv = summa_spitflat__invert_2x2(k, s->k_inv);

    double b_dt  = world->config.baumgarte_beta / dt;
    s->bias_perp = b_dt * (d.x * s->perp.x + d.y * s->perp.y);
    s->bias_ang  = b_dt * (b->angle - a->angle - j->def.as.prismatic.reference_angle);

    double axial_inv = mA + mB + iA * s->a1 * s->a1 + iB * s->a2 * s->a2;
    s->axial_mass    = axial_inv > 1e-18 ? 1.0 / axial_inv : 0.0;
    if (j->def.as.prismatic.motor_damping > 1e-12 && dt > 0.0 && axial_inv > 1e-18) {
        s->motor_gamma = 1.0 / (dt * j->def.as.prismatic.motor_damping);
        s->motor_eff   = 1.0 / (axial_inv + s->motor_gamma);
    } else {
        s->motor_gamma = 0.0;
        s->motor_eff   = s->axial_mass;
    }

    s->translation = d.x * s->axis.x + d.y * s->axis.y;
    int prev_state = s->limit_state;
    s->limit_state = 0;
    if (j->def.as.prismatic.enable_limit && axial_inv > 1e-18) {
        double lo = j->def.as.prismatic.lower_translation;
        double hi = j->def.as.prismatic.upper_translation;
        if (fabs(hi - lo) < 1e-4) {
            if (prev_state != 3) {
                s->lower_impulse = 0.0;
                s->upper_impulse = 0.0;
            }
            s->limit_state = 3;
        } else if (s->translation <= lo) {
            if (prev_state != 1) {
                s->lower_impulse = 0.0;
            }
            s->upper_impulse = 0.0;
            s->limit_state   = 1;
        } else if (s->translation >= hi) {
            if (prev_state != 2) {
                s->upper_impulse = 0.0;
            }
            s->lower_impulse = 0.0;
            s->limit_state   = 2;
        } else {
            s->lower_impulse = 0.0;
            s->upper_impulse = 0.0;
        }
    } else {
        s->lower_impulse = 0.0;
        s->upper_impulse = 0.0;
    }
    if (!j->def.as.prismatic.enable_motor && j->def.as.prismatic.motor_damping <= 1e-12) {
        s->motor_impulse = 0.0;
    }

    double warm = world->config.warm_start_scale >= 0.0 ? world->config.warm_start_scale : 1.0;
    s->impulse_perp *= warm;
    s->impulse_ang *= warm;
    s->motor_impulse *= warm;
    s->lower_impulse *= warm;
    s->upper_impulse *= warm;

    double axial = s->motor_impulse + s->lower_impulse - s->upper_impulse;
    double px    = s->perp.x * s->impulse_perp + s->axis.x * axial;
    double py    = s->perp.y * s->impulse_perp + s->axis.y * axial;
    double la    = s->s1 * s->impulse_perp + s->impulse_ang + s->a1 * axial;
    double lb    = s->s2 * s->impulse_perp + s->impulse_ang + s->a2 * axial;
    va->vx -= mA * px;
    va->vy -= mA * py;
    va->w -= iA * la;
    vb->vx += mB * px;
    vb->vy += mB * py;
    vb->w += iB * lb;
}

static void summa_spitflat__joints_prestep(SummaSpitflatWorld* world, double dt) {
    world->active_joint_count = 0u;
    if (world->joint_count == 0u) {
        return;
    }
    if (world->joint_used > world->active_joint_cap) {
        uint32_t  new_cap = world->joint_cap > 0u ? world->joint_cap : world->joint_used;
        uint32_t* next    = (uint32_t*)summa_spitflat__realloc_array(world->active_joints, new_cap, sizeof(*next));
        if (!next) {
            return;
        }
        world->active_joints    = next;
        world->active_joint_cap = new_cap;
    }

    for (uint32_t jidx = 0u; jidx < world->joint_used; jidx++) {
        SummaSpitflat__Joint* j = &world->joints[jidx];
        if (!j->alive) {
            continue;
        }
        const SummaSpitflat__Body* a      = &world->bodies[j->idx_a];
        const SummaSpitflat__Body* b      = &world->bodies[j->idx_b];
        bool                       active = (b->type == SUMMA_SPITFLAT_BODY_DYNAMIC && b->is_sleeping == 0u) ||
                                            (a->type == SUMMA_SPITFLAT_BODY_DYNAMIC && a->is_sleeping == 0u);
        j->active_solver                  = active;
        if (!active) {
            continue;
        }
        SummaSpitflat__SolverVel* va = &world->solver_vels[j->idx_a];
        SummaSpitflat__SolverVel* vb = &world->solver_vels[j->idx_b];

        switch (j->def.type) {
        case SUMMA_SPITFLAT_JOINT_REVOLUTE:
            summa_spitflat__joint_prestep_revolute(world, j, a, b, va, vb, dt);
            break;
        case SUMMA_SPITFLAT_JOINT_DISTANCE:
            summa_spitflat__joint_prestep_distance(world, j, a, b, va, vb, dt);
            break;
        case SUMMA_SPITFLAT_JOINT_SPRING:
            summa_spitflat__joint_prestep_spring(j, a, b, va, vb, dt);
            break;
        case SUMMA_SPITFLAT_JOINT_WELD:
            summa_spitflat__joint_prestep_weld(world, j, a, b, va, vb, dt);
            break;
        case SUMMA_SPITFLAT_JOINT_MOUSE:
            if (!summa_spitflat__joint_prestep_mouse(j, b, vb, dt)) {
                continue;
            }
            break;
        case SUMMA_SPITFLAT_JOINT_PRISMATIC:
            summa_spitflat__joint_prestep_prismatic(world, j, a, b, va, vb, dt);
            break;
        }
        world->active_joints[world->active_joint_count++] = jidx;
    }
}

static void summa_spitflat__joint_solve_revolute(SummaSpitflatWorld*        world,
                                                 SummaSpitflat__Joint*      j,
                                                 const SummaSpitflat__Body* a,
                                                 const SummaSpitflat__Body* b,
                                                 SummaSpitflat__SolverVel*  va,
                                                 SummaSpitflat__SolverVel*  vb,
                                                 double                     dt) {
    SummaSpitflat__RevoluteSolver* s  = &j->solver.revolute;
    double                         mA = a->inv_mass;
    double                         iA = a->inv_inertia;
    double                         mB = b->inv_mass;
    double                         iB = b->inv_inertia;

    if ((j->def.as.revolute.enable_motor || j->def.as.revolute.motor_damping > 1e-12) && s->limit_state != 3 &&
        s->motor_eff > 0.0) {
        double target_spd = j->def.as.revolute.enable_motor ? j->def.as.revolute.motor_speed : 0.0;
        double old_imp    = s->motor_impulse;
        double cdot       = (vb->w - va->w - target_spd) + s->motor_gamma * old_imp;
        double imp        = -s->motor_eff * cdot;
        double new_imp    = old_imp + imp;
        if (j->def.as.revolute.enable_motor || j->def.as.revolute.max_motor_torque > 0.0) {
            double max_imp =
                (j->def.as.revolute.max_motor_torque > 0.0 ? j->def.as.revolute.max_motor_torque : 0.0) * dt;
            new_imp = summa_spitflat__clamp(new_imp, -max_imp, max_imp);
        }
        s->motor_impulse = new_imp;
        double d_imp     = new_imp - old_imp;
        va->w -= iA * d_imp;
        vb->w += iB * d_imp;
    }
    if (j->def.as.revolute.enable_limit && s->limit_state != 0 && s->motor_mass > 0.0) {
        double beta_lim = world->config.baumgarte_beta / dt;
        double slop     = 0.002;
        if (s->limit_state == 3) {
            double err  = s->angle - j->def.as.revolute.lower_angle;
            double cdot = vb->w - va->w + beta_lim * err;
            double imp  = -s->motor_mass * cdot;
            s->lower_impulse += imp;
            va->w -= iA * imp;
            vb->w += iB * imp;
        } else if (s->limit_state == 1) {
            double err       = (s->angle - j->def.as.revolute.lower_angle) + slop;
            double cdot      = vb->w - va->w + beta_lim * (err < 0.0 ? err : 0.0);
            double imp       = -s->motor_mass * cdot;
            double old_imp   = s->lower_impulse;
            s->lower_impulse = summa_spitflat__max(s->lower_impulse + imp, 0.0);
            double d_imp     = s->lower_impulse - old_imp;
            va->w -= iA * d_imp;
            vb->w += iB * d_imp;
        } else if (s->limit_state == 2) {
            double err       = (j->def.as.revolute.upper_angle - s->angle) + slop;
            double cdot      = (va->w - vb->w) + beta_lim * (err < 0.0 ? err : 0.0);
            double imp       = -s->motor_mass * cdot;
            double old_imp   = s->upper_impulse;
            s->upper_impulse = summa_spitflat__max(s->upper_impulse + imp, 0.0);
            double d_imp     = s->upper_impulse - old_imp;
            va->w += iA * d_imp;
            vb->w -= iB * d_imp;
        }
    }

    if (s->has_k_inv) {
        double vax   = va->vx - va->w * s->r_a.y;
        double vay   = va->vy + va->w * s->r_a.x;
        double vbx   = vb->vx - vb->w * s->r_b.y;
        double vby   = vb->vy + vb->w * s->r_b.x;
        double rhs_x = -(vbx - vax + s->bias_x);
        double rhs_y = -(vby - vay + s->bias_y);
        double dx    = s->k_inv[0][0] * rhs_x + s->k_inv[0][1] * rhs_y;
        double dy    = s->k_inv[1][0] * rhs_x + s->k_inv[1][1] * rhs_y;
        s->impulse_x += dx;
        s->impulse_y += dy;
        va->vx -= mA * dx;
        va->vy -= mA * dy;
        va->w -= iA * (s->r_a.x * dy - s->r_a.y * dx);
        vb->vx += mB * dx;
        vb->vy += mB * dy;
        vb->w += iB * (s->r_b.x * dy - s->r_b.y * dx);
    }
}

inline static void summa_spitflat__joint_solve_distance(SummaSpitflat__Joint*      j,
                                                        const SummaSpitflat__Body* a,
                                                        const SummaSpitflat__Body* b,
                                                        SummaSpitflat__SolverVel*  va,
                                                        SummaSpitflat__SolverVel*  vb) {
    SummaSpitflat__DistanceSolver* s = &j->solver.distance;
    if (s->limit_state == 0) {
        return;
    }
    double vax  = va->vx - va->w * s->r_a.y;
    double vay  = va->vy + va->w * s->r_a.x;
    double vbx  = vb->vx - vb->w * s->r_b.y;
    double vby  = vb->vy + vb->w * s->r_b.x;
    double cdot = (vbx - vax) * s->u.x + (vby - vay) * s->u.y + s->bias;
    double imp  = -s->mass * cdot;
    double old  = s->impulse;
    if (s->limit_state == 3) {
        s->impulse = old + imp;
    } else if (s->limit_state == 1) {
        s->impulse = summa_spitflat__max(old + imp, 0.0);
    } else {
        s->impulse = summa_spitflat__min(old + imp, 0.0);
    }
    double d_imp = s->impulse - old;
    if (d_imp == 0.0) {
        return;
    }
    double px = s->u.x * d_imp;
    double py = s->u.y * d_imp;
    va->vx -= a->inv_mass * px;
    va->vy -= a->inv_mass * py;
    va->w -= a->inv_inertia * (s->r_a.x * py - s->r_a.y * px);
    vb->vx += b->inv_mass * px;
    vb->vy += b->inv_mass * py;
    vb->w += b->inv_inertia * (s->r_b.x * py - s->r_b.y * px);
}

inline static void summa_spitflat__joint_solve_spring(SummaSpitflat__Joint*      j,
                                                      const SummaSpitflat__Body* a,
                                                      const SummaSpitflat__Body* b,
                                                      SummaSpitflat__SolverVel*  va,
                                                      SummaSpitflat__SolverVel*  vb) {
    SummaSpitflat__SpringSolver* s    = &j->solver.spring;
    double                       vax  = va->vx - va->w * s->r_a.y;
    double                       vay  = va->vy + va->w * s->r_a.x;
    double                       vbx  = vb->vx - vb->w * s->r_b.y;
    double                       vby  = vb->vy + vb->w * s->r_b.x;
    double                       cdot = (vbx - vax) * s->u.x + (vby - vay) * s->u.y;
    double                       imp  = -s->mass * (cdot + s->bias + s->gamma * s->impulse);
    s->impulse += imp;
    double px = s->u.x * imp;
    double py = s->u.y * imp;
    va->vx -= a->inv_mass * px;
    va->vy -= a->inv_mass * py;
    va->w -= a->inv_inertia * (s->r_a.x * py - s->r_a.y * px);
    vb->vx += b->inv_mass * px;
    vb->vy += b->inv_mass * py;
    vb->w += b->inv_inertia * (s->r_b.x * py - s->r_b.y * px);
}

inline static void summa_spitflat__joint_solve_weld(SummaSpitflat__Joint*      j,
                                                    const SummaSpitflat__Body* a,
                                                    const SummaSpitflat__Body* b,
                                                    SummaSpitflat__SolverVel*  va,
                                                    SummaSpitflat__SolverVel*  vb) {
    SummaSpitflat__WeldSolver* s = &j->solver.weld;
    if (!s->has_inv) {
        return;
    }
    double mA   = a->inv_mass;
    double iA   = a->inv_inertia;
    double mB   = b->inv_mass;
    double iB   = b->inv_inertia;
    double vax  = va->vx - va->w * s->r_a.y;
    double vay  = va->vy + va->w * s->r_a.x;
    double vbx  = vb->vx - vb->w * s->r_b.y;
    double vby  = vb->vy + vb->w * s->r_b.x;
    double rhs0 = -((vbx - vax) + s->bias_x);
    double rhs1 = -((vby - vay) + s->bias_y);

    if (s->use_2x2) {
        double dx = s->k_inv_2x2[0][0] * rhs0 + s->k_inv_2x2[0][1] * rhs1;
        double dy = s->k_inv_2x2[1][0] * rhs0 + s->k_inv_2x2[1][1] * rhs1;
        s->impulse_x += dx;
        s->impulse_y += dy;
        va->vx -= mA * dx;
        va->vy -= mA * dy;
        vb->vx += mB * dx;
        vb->vy += mB * dy;
    } else {
        double rhs2 = -((vb->w - va->w) + s->bias_w + s->gamma * s->impulse_w);
        double dx   = s->k_inv_3x3[0][0] * rhs0 + s->k_inv_3x3[0][1] * rhs1 + s->k_inv_3x3[0][2] * rhs2;
        double dy   = s->k_inv_3x3[1][0] * rhs0 + s->k_inv_3x3[1][1] * rhs1 + s->k_inv_3x3[1][2] * rhs2;
        double dw   = s->k_inv_3x3[2][0] * rhs0 + s->k_inv_3x3[2][1] * rhs1 + s->k_inv_3x3[2][2] * rhs2;
        s->impulse_x += dx;
        s->impulse_y += dy;
        s->impulse_w += dw;
        va->vx -= mA * dx;
        va->vy -= mA * dy;
        va->w -= iA * (s->r_a.x * dy - s->r_a.y * dx + dw);
        vb->vx += mB * dx;
        vb->vy += mB * dy;
        vb->w += iB * (s->r_b.x * dy - s->r_b.y * dx + dw);
    }
}

inline static void summa_spitflat__joint_solve_mouse(SummaSpitflat__Joint*      j,
                                                     const SummaSpitflat__Body* b,
                                                     SummaSpitflat__SolverVel*  vb) {
    SummaSpitflat__MouseSolver* s = &j->solver.mouse;
    if (!s->has_k_inv) {
        return;
    }
    double mB    = b->inv_mass;
    double iB    = b->inv_inertia;
    double vbx   = vb->vx - vb->w * s->r_b.y;
    double vby   = vb->vy + vb->w * s->r_b.x;
    double rhs_x = -(vbx + s->bias.x + s->gamma * s->impulse.x);
    double rhs_y = -(vby + s->bias.y + s->gamma * s->impulse.y);
    double dx    = s->k_inv[0][0] * rhs_x + s->k_inv[0][1] * rhs_y;
    double dy    = s->k_inv[1][0] * rhs_x + s->k_inv[1][1] * rhs_y;

    double old_x = s->impulse.x;
    double old_y = s->impulse.y;
    s->impulse.x = old_x + dx;
    s->impulse.y = old_y + dy;
    double lsq   = s->impulse.x * s->impulse.x + s->impulse.y * s->impulse.y;
    if (s->max_impulse > 0.0 && lsq > s->max_impulse * s->max_impulse) {
        double sc = s->max_impulse / sqrt(lsq);
        s->impulse.x *= sc;
        s->impulse.y *= sc;
    }
    double dix = s->impulse.x - old_x;
    double diy = s->impulse.y - old_y;
    vb->vx += mB * dix;
    vb->vy += mB * diy;
    vb->w += iB * (s->r_b.x * diy - s->r_b.y * dix);
}

static void summa_spitflat__joint_solve_prismatic(SummaSpitflatWorld*        world,
                                                  SummaSpitflat__Joint*      j,
                                                  const SummaSpitflat__Body* a,
                                                  const SummaSpitflat__Body* b,
                                                  SummaSpitflat__SolverVel*  va,
                                                  SummaSpitflat__SolverVel*  vb,
                                                  double                     dt) {
    SummaSpitflat__PrismaticSolver* s  = &j->solver.prismatic;
    double                          mA = a->inv_mass;
    double                          iA = a->inv_inertia;
    double                          mB = b->inv_mass;
    double                          iB = b->inv_inertia;

    /* Motor / viscous damper along slide axis. */
    if ((j->def.as.prismatic.enable_motor || j->def.as.prismatic.motor_damping > 1e-12) && s->limit_state != 3 &&
        s->motor_eff > 0.0) {
        double target_spd = j->def.as.prismatic.enable_motor ? j->def.as.prismatic.motor_speed : 0.0;
        double vax     = (vb->vx - va->vx) * s->axis.x + (vb->vy - va->vy) * s->axis.y + s->a2 * vb->w - s->a1 * va->w;
        double old_imp = s->motor_impulse;
        double cdot    = (vax - target_spd) + s->motor_gamma * old_imp;
        double imp     = -s->motor_eff * cdot;
        double new_imp = old_imp + imp;
        if (j->def.as.prismatic.enable_motor || j->def.as.prismatic.max_motor_force > 0.0) {
            double max_imp =
                (j->def.as.prismatic.max_motor_force > 0.0 ? j->def.as.prismatic.max_motor_force : 0.0) * dt;
            new_imp = summa_spitflat__clamp(new_imp, -max_imp, max_imp);
        }
        s->motor_impulse = new_imp;
        double d_imp     = new_imp - old_imp;
        double px        = s->axis.x * d_imp;
        double py        = s->axis.y * d_imp;
        va->vx -= mA * px;
        va->vy -= mA * py;
        va->w -= iA * s->a1 * d_imp;
        vb->vx += mB * px;
        vb->vy += mB * py;
        vb->w += iB * s->a2 * d_imp;
    }

    /* Linear limits along slide axis. */
    if (j->def.as.prismatic.enable_limit && s->limit_state != 0 && s->axial_mass > 0.0) {
        double beta_lim = world->config.baumgarte_beta / dt;
        double slop     = 0.002;
        double vax = (vb->vx - va->vx) * s->axis.x + (vb->vy - va->vy) * s->axis.y + s->a2 * vb->w - s->a1 * va->w;
        if (s->limit_state == 3) {
            double err  = s->translation - j->def.as.prismatic.lower_translation;
            double cdot = vax + beta_lim * err;
            double imp  = -s->axial_mass * cdot;
            s->lower_impulse += imp;
            double px = s->axis.x * imp;
            double py = s->axis.y * imp;
            va->vx -= mA * px;
            va->vy -= mA * py;
            va->w -= iA * s->a1 * imp;
            vb->vx += mB * px;
            vb->vy += mB * py;
            vb->w += iB * s->a2 * imp;
        } else if (s->limit_state == 1) {
            double err       = (s->translation - j->def.as.prismatic.lower_translation) + slop;
            double cdot      = vax + beta_lim * (err < 0.0 ? err : 0.0);
            double imp       = -s->axial_mass * cdot;
            double old_imp   = s->lower_impulse;
            s->lower_impulse = summa_spitflat__max(old_imp + imp, 0.0);
            double d_imp     = s->lower_impulse - old_imp;
            double px        = s->axis.x * d_imp;
            double py        = s->axis.y * d_imp;
            va->vx -= mA * px;
            va->vy -= mA * py;
            va->w -= iA * s->a1 * d_imp;
            vb->vx += mB * px;
            vb->vy += mB * py;
            vb->w += iB * s->a2 * d_imp;
        } else if (s->limit_state == 2) {
            double err       = (j->def.as.prismatic.upper_translation - s->translation) + slop;
            double cdot      = -vax + beta_lim * (err < 0.0 ? err : 0.0);
            double imp       = -s->axial_mass * cdot;
            double old_imp   = s->upper_impulse;
            s->upper_impulse = summa_spitflat__max(old_imp + imp, 0.0);
            double d_imp     = s->upper_impulse - old_imp;
            double px        = s->axis.x * d_imp;
            double py        = s->axis.y * d_imp;
            va->vx += mA * px;
            va->vy += mA * py;
            va->w += iA * s->a1 * d_imp;
            vb->vx -= mB * px;
            vb->vy -= mB * py;
            vb->w -= iB * s->a2 * d_imp;
        }
    }

    /* 2-DOF perpendicular + angular lock. */
    if (s->has_k_inv) {
        double c_perp = (vb->vx - va->vx) * s->perp.x + (vb->vy - va->vy) * s->perp.y + s->s2 * vb->w - s->s1 * va->w +
                        s->bias_perp;
        double c_ang  = (vb->w - va->w) + s->bias_ang;
        double rhs0   = -c_perp;
        double rhs1   = ((iA + iB) > 1e-18) ? -c_ang : 0.0;
        double dp     = s->k_inv[0][0] * rhs0 + s->k_inv[0][1] * rhs1;
        double da     = ((iA + iB) > 1e-18) ? (s->k_inv[1][0] * rhs0 + s->k_inv[1][1] * rhs1) : 0.0;
        s->impulse_perp += dp;
        s->impulse_ang += da;
        double px = s->perp.x * dp;
        double py = s->perp.y * dp;
        va->vx -= mA * px;
        va->vy -= mA * py;
        va->w -= iA * (s->s1 * dp + da);
        vb->vx += mB * px;
        vb->vy += mB * py;
        vb->w += iB * (s->s2 * dp + da);
    }
}

static void summa_spitflat__joints_solve_velocity(SummaSpitflatWorld* world, double dt) {
    for (uint32_t k = 0u; k < world->active_joint_count; k++) {
        SummaSpitflat__Joint*      j  = &world->joints[world->active_joints[k]];
        const SummaSpitflat__Body* a  = &world->bodies[j->idx_a];
        const SummaSpitflat__Body* b  = &world->bodies[j->idx_b];
        SummaSpitflat__SolverVel*  va = &world->solver_vels[j->idx_a];
        SummaSpitflat__SolverVel*  vb = &world->solver_vels[j->idx_b];

        switch (j->def.type) {
        case SUMMA_SPITFLAT_JOINT_REVOLUTE:
            summa_spitflat__joint_solve_revolute(world, j, a, b, va, vb, dt);
            break;
        case SUMMA_SPITFLAT_JOINT_DISTANCE:
            summa_spitflat__joint_solve_distance(j, a, b, va, vb);
            break;
        case SUMMA_SPITFLAT_JOINT_SPRING:
            summa_spitflat__joint_solve_spring(j, a, b, va, vb);
            break;
        case SUMMA_SPITFLAT_JOINT_WELD:
            summa_spitflat__joint_solve_weld(j, a, b, va, vb);
            break;
        case SUMMA_SPITFLAT_JOINT_MOUSE:
            summa_spitflat__joint_solve_mouse(j, b, vb);
            break;
        case SUMMA_SPITFLAT_JOINT_PRISMATIC:
            summa_spitflat__joint_solve_prismatic(world, j, a, b, va, vb, dt);
            break;
        }
    }
}

static void summa_spitflat__joints_check_breakable(SummaSpitflatWorld* world) {
    for (uint32_t k = 0u; k < world->active_joint_count; k++) {
        uint32_t              jidx = world->active_joints[k];
        SummaSpitflat__Joint* j    = &world->joints[jidx];
        if (!j->alive) {
            continue;
        }
        double mag = 0.0;
        switch (j->def.type) {
        case SUMMA_SPITFLAT_JOINT_REVOLUTE: {
            const SummaSpitflat__RevoluteSolver* s   = &j->solver.revolute;
            double                               lim = s->lower_impulse - s->upper_impulse;
            mag = sqrt(s->impulse_x * s->impulse_x + s->impulse_y * s->impulse_y + lim * lim);
            break;
        }
        case SUMMA_SPITFLAT_JOINT_DISTANCE:
            mag = fabs(j->solver.distance.impulse);
            break;
        case SUMMA_SPITFLAT_JOINT_SPRING:
            mag = fabs(j->solver.spring.impulse);
            break;
        case SUMMA_SPITFLAT_JOINT_WELD: {
            const SummaSpitflat__WeldSolver* s = &j->solver.weld;
            mag = sqrt(s->impulse_x * s->impulse_x + s->impulse_y * s->impulse_y + s->impulse_w * s->impulse_w);
            break;
        }
        case SUMMA_SPITFLAT_JOINT_MOUSE: {
            const SummaSpitflat__MouseSolver* s = &j->solver.mouse;
            mag                                 = sqrt(s->impulse.x * s->impulse.x + s->impulse.y * s->impulse.y);
            break;
        }
        case SUMMA_SPITFLAT_JOINT_PRISMATIC: {
            const SummaSpitflat__PrismaticSolver* s   = &j->solver.prismatic;
            double                                lim = s->lower_impulse - s->upper_impulse;
            mag = sqrt(s->impulse_perp * s->impulse_perp + s->impulse_ang * s->impulse_ang + lim * lim);
            break;
        }
        }
        j->substep_impulse = mag;
        j->reaction_impulse += mag;
        if (j->def.break_impulse > 0.0 && (mag > j->def.break_impulse || j->reaction_impulse > j->def.break_impulse)) {
            SummaSpitflatJointId jid = {.index = jidx, .generation = j->generation};
            summa_spitflat_joint_destroy(world, jid);
        }
    }
}

/* ── Broadphase, Persistent Pair Hash Map & Solver Pipeline ──────────────── */

inline static uint32_t summa_spitflat__pair_map_find(const SummaSpitflatWorld* world, uint64_t key) {
    if (world->pair_map_cap == 0u) {
        return SUMMA_SPITFLAT__NULL_IDX;
    }
    uint32_t mask = world->pair_map_cap - 1u;
    uint32_t pos  = (uint32_t)summa_spitflat__hash_pair(key) & mask;
    for (;;) {
        const SummaSpitflat__PairSlot* slot = &world->pair_map[pos];
        if (slot->idx == SUMMA_SPITFLAT__NULL_IDX) {
            return SUMMA_SPITFLAT__NULL_IDX;
        }
        if (slot->key == key) {
            return slot->idx;
        }
        pos = (pos + 1u) & mask;
    }
}

static void summa_spitflat__pair_map_insert(SummaSpitflatWorld* world, uint64_t key, uint32_t idx) {
    uint32_t mask = world->pair_map_cap - 1u;
    uint32_t pos  = (uint32_t)summa_spitflat__hash_pair(key) & mask;
    while (world->pair_map[pos].idx != SUMMA_SPITFLAT__NULL_IDX) {
        pos = (pos + 1u) & mask;
    }
    world->pair_map[pos].key = key;
    world->pair_map[pos].idx = idx;
}

static void summa_spitflat__pair_map_update_idx(SummaSpitflatWorld* world, uint64_t key, uint32_t new_idx) {
    uint32_t mask = world->pair_map_cap - 1u;
    uint32_t pos  = (uint32_t)summa_spitflat__hash_pair(key) & mask;
    for (;;) {
        if (world->pair_map[pos].key == key) {
            world->pair_map[pos].idx = new_idx;
            return;
        }
        pos = (pos + 1u) & mask;
    }
}

static void summa_spitflat__pair_map_remove(SummaSpitflatWorld* world, uint64_t key) {
    if (world->pair_map_cap == 0u) {
        return;
    }
    uint32_t mask = world->pair_map_cap - 1u;
    uint32_t pos  = (uint32_t)summa_spitflat__hash_pair(key) & mask;
    for (;;) {
        const SummaSpitflat__PairSlot* slot = &world->pair_map[pos];
        if (slot->idx == SUMMA_SPITFLAT__NULL_IDX) {
            return;
        }
        if (slot->key == key) {
            break;
        }
        pos = (pos + 1u) & mask;
    }

    uint32_t hole = pos;
    uint32_t cur  = (hole + 1u) & mask;
    for (;;) {
        SummaSpitflat__PairSlot cslot = world->pair_map[cur];
        if (cslot.idx == SUMMA_SPITFLAT__NULL_IDX) {
            break;
        }
        uint32_t home = (uint32_t)summa_spitflat__hash_pair(cslot.key) & mask;
        if (((hole - home) & mask) < ((cur - home) & mask)) {
            world->pair_map[hole] = cslot;
            hole                  = cur;
        }
        cur = (cur + 1u) & mask;
    }
    world->pair_map[hole].idx = SUMMA_SPITFLAT__NULL_IDX;
    world->pair_map[hole].key = 0u;
}

static bool summa_spitflat__pair_map_ensure(SummaSpitflatWorld* world) {
    if ((world->manifold_count + 1u) * 2u <= world->pair_map_cap) {
        return true;
    }
    uint32_t                 new_cap = world->pair_map_cap > 0u ? world->pair_map_cap * 2u : 128u;
    SummaSpitflat__PairSlot* next =
        (SummaSpitflat__PairSlot*)summa_spitflat__realloc_array(nullptr, new_cap, sizeof(*next));
    if (!next) {
        return false;
    }
    for (uint32_t i = 0u; i < new_cap; i++) {
        next[i].key = 0u;
        next[i].idx = SUMMA_SPITFLAT__NULL_IDX;
    }
    free(world->pair_map);
    world->pair_map     = next;
    world->pair_map_cap = new_cap;
    for (uint32_t i = 0u; i < world->manifold_count; i++) {
        summa_spitflat__pair_map_insert(world, world->manifolds[i].pair_key, i);
    }
    return true;
}

inline static void summa_spitflat__manifold_swap(SummaSpitflatWorld* world, uint32_t i, uint32_t j) {
    if (i == j) {
        return;
    }
    SummaSpitflat__ManifoldEntry tmp = world->manifolds[i];
    world->manifolds[i]              = world->manifolds[j];
    world->manifolds[j]              = tmp;
    summa_spitflat__pair_map_update_idx(world, world->manifolds[i].pair_key, i);
    summa_spitflat__pair_map_update_idx(world, world->manifolds[j].pair_key, j);
}

static uint32_t summa_spitflat__manifold_promote_to_active(SummaSpitflatWorld* world, uint32_t midx) {
    if (midx < world->active_manifold_count) {
        return midx;
    }
    uint32_t a = world->active_manifold_count;
    summa_spitflat__manifold_swap(world, midx, a);
    world->active_manifold_count = a + 1u;
    return a;
}

static bool summa_spitflat__manifold_insert_active(SummaSpitflatWorld*                 world,
                                                   const SummaSpitflat__ManifoldEntry* entry) {
    if (world->manifold_count >= world->manifold_cap) {
        uint32_t                      new_cap = world->manifold_cap > 0u ? world->manifold_cap * 2u : 64u;
        SummaSpitflat__ManifoldEntry* next =
            (SummaSpitflat__ManifoldEntry*)summa_spitflat__realloc_array(world->manifolds, new_cap, sizeof(*next));
        if (!next) {
            return false;
        }
        world->manifolds    = next;
        world->manifold_cap = new_cap;
    }
    if (!summa_spitflat__pair_map_ensure(world)) {
        return false;
    }
    uint32_t n = world->manifold_count;
    uint32_t a = world->active_manifold_count;
    if (a < n) {
        world->manifolds[n] = world->manifolds[a];
        summa_spitflat__pair_map_update_idx(world, world->manifolds[n].pair_key, n);
    }
    world->manifolds[a] = *entry;
    summa_spitflat__pair_map_insert(world, entry->pair_key, a);
    world->active_manifold_count = a + 1u;
    world->manifold_count        = n + 1u;
    return true;
}

static void summa_spitflat__manifold_remove_at(SummaSpitflatWorld* world, uint32_t midx) {
    summa_spitflat__pair_map_remove(world, world->manifolds[midx].pair_key);
    uint32_t n = world->manifold_count - 1u;
    uint32_t a = world->active_manifold_count;
    if (midx < a) {
        a--;
        world->active_manifold_count = a;
        if (midx != a) {
            world->manifolds[midx] = world->manifolds[a];
            summa_spitflat__pair_map_update_idx(world, world->manifolds[midx].pair_key, midx);
        }
        if (a != n) {
            world->manifolds[a] = world->manifolds[n];
            summa_spitflat__pair_map_update_idx(world, world->manifolds[a].pair_key, a);
        }
    } else if (midx != n) {
        world->manifolds[midx] = world->manifolds[n];
        summa_spitflat__pair_map_update_idx(world, world->manifolds[midx].pair_key, midx);
    }
    world->manifold_count = n;
}

static void summa_spitflat__manifold_repartition(SummaSpitflatWorld* world) {
    uint32_t lo = 0u;
    uint32_t hi = world->manifold_count;
    while (lo < hi) {
        const SummaSpitflat__ManifoldEntry* m = &world->manifolds[lo];
        bool active                           = (m->touching == 0u) || (world->bodies[m->idx_a].is_active != 0u) ||
                                                (world->bodies[m->idx_b].is_active != 0u);
        if (active) {
            lo++;
        } else {
            hi--;
            if (lo != hi) {
                summa_spitflat__manifold_swap(world, lo, hi);
            }
        }
    }
    world->active_manifold_count = lo;
    world->partition_dirty       = false;
}

static void summa_spitflat__refresh_active_bodies(SummaSpitflatWorld* world) {
    if (world->body_used > world->active_body_cap) {
        uint32_t  new_cap = world->body_cap > 0u ? world->body_cap : world->body_used;
        uint32_t* next    = (uint32_t*)summa_spitflat__realloc_array(world->active_bodies, new_cap, sizeof(*next));
        if (!next) {
            return;
        }
        world->active_bodies   = next;
        world->active_body_cap = new_cap;
    }
    uint32_t dyn_count = 0u;
    bool     any_kin   = false;
    for (uint32_t i = 0u; i < world->body_used; i++) {
        SummaSpitflat__Body* b = &world->bodies[i];
        if (b->alive == 0u) {
            continue;
        }
        uint8_t act  = summa_spitflat__compute_is_active(b);
        b->is_active = act;
        if (act != 0u) {
            if (b->type == SUMMA_SPITFLAT_BODY_DYNAMIC) {
                world->active_bodies[dyn_count++] = i;
            } else {
                any_kin = true;
            }
        } else {
            world->solver_vels[i] = (SummaSpitflat__SolverVel){};
        }
    }
    uint32_t total = dyn_count;
    if (any_kin) {
        for (uint32_t i = 0u; i < world->body_used; i++) {
            const SummaSpitflat__Body* b = &world->bodies[i];
            if (b->is_active != 0u && b->type == SUMMA_SPITFLAT_BODY_KINEMATIC) {
                world->active_bodies[total++] = i;
            }
        }
    }
    world->awake_dyn_count     = dyn_count;
    world->active_body_count   = total;
    world->active_bodies_dirty = false;
}

static bool summa_spitflat__joints_block_pair(const SummaSpitflatWorld* world, uint32_t idx_a, uint32_t idx_b) {
    uint64_t key = summa_spitflat__pair_key(idx_a, idx_b);
    for (uint32_t i = 0u; i < world->blocked_joint_pair_count; i++) {
        if (world->blocked_joint_pairs[i] == key) {
            return true;
        }
    }
    return false;
}

inline static bool summa_spitflat__pair_should_collide(const SummaSpitflatWorld*  world,
                                                       const SummaSpitflat__Body* a,
                                                       const SummaSpitflat__Body* b,
                                                       uint32_t                   ia,
                                                       uint32_t                   ib) {
    if ((a->category_bits & b->mask_bits) == 0u || (b->category_bits & a->mask_bits) == 0u) {
        return false;
    }
    if (a->type != SUMMA_SPITFLAT_BODY_DYNAMIC && b->type != SUMMA_SPITFLAT_BODY_DYNAMIC) {
        bool either_sensor  = (a->is_sensor != 0u) || (b->is_sensor != 0u);
        bool either_nonstat = (a->type != SUMMA_SPITFLAT_BODY_STATIC) || (b->type != SUMMA_SPITFLAT_BODY_STATIC);
        if (!either_sensor || !either_nonstat) {
            return false;
        }
    }
    if (a->non_colliding_joint_count > 0u && b->non_colliding_joint_count > 0u) {
        if (summa_spitflat__joints_block_pair(world, ia, ib)) {
            return false;
        }
    }
    return true;
}

static bool summa_spitflat__ensure_scratch(SummaSpitflatWorld* world, uint32_t body_limit, uint32_t edge_count) {
    uint32_t bcap = body_limit > 0u ? body_limit : 1u;
    if (bcap > world->scratch_body_cap) {
        uint8_t*  vis  = (uint8_t*)summa_spitflat__realloc_array(world->visited, bcap, sizeof(*vis));
        uint32_t* q    = (uint32_t*)summa_spitflat__realloc_array(world->queue, bcap, sizeof(*q));
        uint32_t* isl  = (uint32_t*)summa_spitflat__realloc_array(world->island, bcap, sizeof(*isl));
        uint32_t* head = (uint32_t*)summa_spitflat__realloc_array(world->body_adj_head, bcap, sizeof(*head));
        uint32_t* ufp  = (uint32_t*)summa_spitflat__realloc_array(world->uf_parent, bcap, sizeof(*ufp));
        uint8_t*  ufc  = (uint8_t*)summa_spitflat__realloc_array(world->uf_can_sleep, bcap, sizeof(*ufc));
        double*   ufm  = (double*)summa_spitflat__realloc_array(world->uf_min_sleep, bcap, sizeof(*ufm));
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
        if (ufp) {
            world->uf_parent = ufp;
        }
        if (ufc) {
            world->uf_can_sleep = ufc;
        }
        if (ufm) {
            world->uf_min_sleep = ufm;
        }
        if (!vis || !q || !isl || !head || !ufp || !ufc || !ufm) {
            return false;
        }
        world->scratch_body_cap = bcap;
    }

    uint32_t ecap = edge_count * 2u + 8u;
    if (ecap > world->scratch_edge_cap) {
        uint32_t* next = (uint32_t*)summa_spitflat__realloc_array(world->body_adj_next, ecap, sizeof(*next));
        uint32_t* to   = (uint32_t*)summa_spitflat__realloc_array(world->body_adj_to, ecap, sizeof(*to));
        if (next) {
            world->body_adj_next = next;
        }
        if (to) {
            world->body_adj_to = to;
        }
        if (!next || !to) {
            return false;
        }
        world->scratch_edge_cap = ecap;
    }

    return true;
}

static void summa_spitflat__propagate_wake(SummaSpitflatWorld* world) {
    if (world->sleeping_body_count == 0u || world->body_used == 0u) {
        world->wake_dirty = false;
        return;
    }

    uint32_t edge_total = world->manifold_count + (world->joint_count > 0u ? world->joint_used : 0u);
    if (!summa_spitflat__ensure_scratch(world, world->body_used, edge_total)) {
        return;
    }
    for (uint32_t i = 0u; i < world->body_used; i++) {
        world->body_adj_head[i] = SUMMA_SPITFLAT__NULL_IDX;
        world->visited[i]       = 0u;
    }
    uint32_t e = 0u;
    for (uint32_t i = 0u; i < world->manifold_count; i++) {
        const SummaSpitflat__ManifoldEntry* m = &world->manifolds[i];
        if (m->touching == 0u || m->manifold.is_sensor) {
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
    if (world->joint_count > 0u) {
        for (uint32_t j = 0u; j < world->joint_used; j++) {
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

    uint32_t qh = 0u;
    uint32_t qt = 0u;

    for (uint32_t i = 0u; i < world->body_used; i++) {
        const SummaSpitflat__Body* b = &world->bodies[i];
        if (b->alive != 0u && b->type == SUMMA_SPITFLAT_BODY_DYNAMIC && b->is_sleeping == 0u) {
            world->visited[i]  = 1u;
            world->queue[qt++] = i;
        }
    }

    /* Any sleeping dynamic body touching a moving kinematic body also wakes. */
    for (uint32_t i = 0u; i < world->active_manifold_count; i++) {
        const SummaSpitflat__ManifoldEntry* m = &world->manifolds[i];
        if (m->touching == 0u || m->manifold.is_sensor) {
            continue;
        }
        const SummaSpitflat__Body* ba = &world->bodies[m->idx_a];
        const SummaSpitflat__Body* bb = &world->bodies[m->idx_b];
        if (ba->type == SUMMA_SPITFLAT_BODY_KINEMATIC && bb->type == SUMMA_SPITFLAT_BODY_DYNAMIC &&
            bb->is_sleeping != 0u && ba->is_active != 0u) {
            summa_spitflat__body_wake_idx(world, m->idx_b);
            if (!world->visited[m->idx_b]) {
                world->visited[m->idx_b] = 1u;
                world->queue[qt++]       = m->idx_b;
            }
        } else if (bb->type == SUMMA_SPITFLAT_BODY_KINEMATIC && ba->type == SUMMA_SPITFLAT_BODY_DYNAMIC &&
                   ba->is_sleeping != 0u && bb->is_active != 0u) {
            summa_spitflat__body_wake_idx(world, m->idx_a);
            if (!world->visited[m->idx_a]) {
                world->visited[m->idx_a] = 1u;
                world->queue[qt++]       = m->idx_a;
            }
        }
    }

    while (qh < qt) {
        uint32_t u = world->queue[qh++];
        for (uint32_t ed = world->body_adj_head[u]; ed != SUMMA_SPITFLAT__NULL_IDX; ed = world->body_adj_next[ed]) {
            uint32_t v = world->body_adj_to[ed];
            if (!world->visited[v]) {
                world->visited[v] = 1u;
                summa_spitflat__body_wake_idx(world, v);
                world->queue[qt++] = v;
            }
        }
    }
    world->wake_dirty = false;
}

static bool summa_spitflat__ensure_solver_contacts(SummaSpitflatWorld* world, uint32_t max_contacts) {
    if (world->body_used > world->body_color_cap) {
        uint32_t  new_cap = world->body_cap > 0u ? world->body_cap : world->body_used;
        uint32_t* next    = (uint32_t*)summa_spitflat__realloc_array(world->body_color_mask, new_cap, sizeof(*next));
        if (!next) {
            return false;
        }
        world->body_color_mask = next;
        world->body_color_cap  = new_cap;
    }
    if (max_contacts > world->solver_contact1_cap) {
        uint32_t                       new_cap = max_contacts > 64u ? max_contacts : 64u;
        SummaSpitflat__SolverContact1* next    = (SummaSpitflat__SolverContact1*)summa_spitflat__realloc_array(
            world->solver_contacts1, new_cap, sizeof(*next));
        if (!next) {
            return false;
        }
        world->solver_contacts1    = next;
        world->solver_contact1_cap = new_cap;
    }
    if (max_contacts > world->solver_contact2_cap) {
        uint32_t                       new_cap = max_contacts > 64u ? max_contacts : 64u;
        SummaSpitflat__SolverContact2* next    = (SummaSpitflat__SolverContact2*)summa_spitflat__realloc_array(
            world->solver_contacts2, new_cap, sizeof(*next));
        if (!next) {
            return false;
        }
        world->solver_contacts2    = next;
        world->solver_contact2_cap = new_cap;
    }
    if (max_contacts > world->solver_c1x4_cap) {
        uint32_t                   new_cap = max_contacts > 64u ? max_contacts : 64u;
        SummaSpitflat__SolverC1x4* next =
            (SummaSpitflat__SolverC1x4*)summa_spitflat__realloc_array(world->solver_c1x4, new_cap, sizeof(*next));
        if (!next) {
            return false;
        }
        world->solver_c1x4     = next;
        world->solver_c1x4_cap = new_cap;
    }
    if (max_contacts > world->solver_c2x4_cap) {
        uint32_t                   new_cap = max_contacts > 64u ? max_contacts : 64u;
        SummaSpitflat__SolverC2x4* next =
            (SummaSpitflat__SolverC2x4*)summa_spitflat__realloc_array(world->solver_c2x4, new_cap, sizeof(*next));
        if (!next) {
            return false;
        }
        world->solver_c2x4     = next;
        world->solver_c2x4_cap = new_cap;
    }
    return true;
}

static void summa_spitflat__pad_c1x4_tail(SummaSpitflat__SolverC1x4* blk, uint32_t start_lane, uint32_t dummy_idx) {
    for (uint32_t k = start_lane; k < 4u; k++) {
        blk->manifold_idx[k] = SUMMA_SPITFLAT__NULL_IDX;
        blk->idx_a[k]        = dummy_idx;
        blk->idx_b[k]        = dummy_idx;
        blk->nx[k]           = 0.0f;
        blk->ny[k]           = 1.0f;
        blk->friction[k]     = 0.0f;
        blk->mA[k]           = 0.0f;
        blk->mB[k]           = 0.0f;
        blk->rn_a[k]         = 0.0f;
        blk->rn_b[k]         = 0.0f;
        blk->rt_a[k]         = 0.0f;
        blk->rt_b[k]         = 0.0f;
        blk->cross_nt[k]     = 0.0f;
        blk->iA_rn_a[k]      = 0.0f;
        blk->iB_rn_b[k]      = 0.0f;
        blk->iA_rt_a[k]      = 0.0f;
        blk->iB_rt_b[k]      = 0.0f;
        blk->normal_mass[k]  = 0.0f;
        blk->tangent_mass[k] = 0.0f;
        blk->vel_bias[k]     = 0.0f;
        blk->normal_imp[k]   = 0.0f;
        blk->tangent_imp[k]  = 0.0f;
    }
}

static void summa_spitflat__pad_c2x4_tail(SummaSpitflat__SolverC2x4* blk, uint32_t start_lane, uint32_t dummy_idx) {
    for (uint32_t k = start_lane; k < 4u; k++) {
        blk->manifold_idx[k]  = SUMMA_SPITFLAT__NULL_IDX;
        blk->idx_a[k]         = dummy_idx;
        blk->idx_b[k]         = dummy_idx;
        blk->nx[k]            = 0.0f;
        blk->ny[k]            = 1.0f;
        blk->friction[k]      = 0.0f;
        blk->mA[k]            = 0.0f;
        blk->mB[k]            = 0.0f;
        blk->mAB[k]           = 0.0f;
        blk->rn_a0[k]         = 0.0f;
        blk->rn_b0[k]         = 0.0f;
        blk->rt_a0[k]         = 0.0f;
        blk->rt_b0[k]         = 0.0f;
        blk->iA_rn_a0[k]      = 0.0f;
        blk->iB_rn_b0[k]      = 0.0f;
        blk->iA_rt_a0[k]      = 0.0f;
        blk->iB_rt_b0[k]      = 0.0f;
        blk->normal_mass0[k]  = 0.0f;
        blk->tangent_mass0[k] = 0.0f;
        blk->vel_bias0[k]     = 0.0f;
        blk->normal_imp0[k]   = 0.0f;
        blk->tangent_imp0[k]  = 0.0f;
        blk->rn_a1[k]         = 0.0f;
        blk->rn_b1[k]         = 0.0f;
        blk->rt_a1[k]         = 0.0f;
        blk->rt_b1[k]         = 0.0f;
        blk->iA_rn_a1[k]      = 0.0f;
        blk->iB_rn_b1[k]      = 0.0f;
        blk->iA_rt_a1[k]      = 0.0f;
        blk->iB_rt_b1[k]      = 0.0f;
        blk->normal_mass1[k]  = 0.0f;
        blk->tangent_mass1[k] = 0.0f;
        blk->vel_bias1[k]     = 0.0f;
        blk->normal_imp1[k]   = 0.0f;
        blk->tangent_imp1[k]  = 0.0f;
        blk->k00[k]           = 1.0f;
        blk->k01[k]           = 0.0f;
        blk->k11[k]           = 1.0f;
        blk->kinv00[k]        = 0.0f;
        blk->kinv01[k]        = 0.0f;
        blk->kinv11[k]        = 0.0f;
    }
}

static void summa_spitflat__contacts_prestep(SummaSpitflatWorld* world, double dt) {
    world->solver_contact1_count = 0u;
    world->solver_contact2_count = 0u;
    world->solver_c1x4_count     = 0u;
    world->solver_c2x4_count     = 0u;
    if (world->active_manifold_count == 0u) {
        return;
    }
    if (!summa_spitflat__ensure_solver_contacts(world, world->active_manifold_count)) {
        return;
    }

    uint32_t dummy_idx            = world->body_used;
    world->solver_vels[dummy_idx] = (SummaSpitflat__SolverVel){};
    uint32_t* color_mask          = world->body_color_mask;
    for (uint32_t k = 0u; k < world->awake_dyn_count; k++) {
        color_mask[world->active_bodies[k]] = 0u;
    }

    uint32_t open_blk_c1[SUMMA_SPITFLAT__SOLVER_COLORS];
    uint32_t open_lane_c1[SUMMA_SPITFLAT__SOLVER_COLORS];
    uint32_t open_blk_c2[SUMMA_SPITFLAT__SOLVER_COLORS];
    uint32_t open_lane_c2[SUMMA_SPITFLAT__SOLVER_COLORS];
    for (uint32_t col = 0u; col < SUMMA_SPITFLAT__SOLVER_COLORS; col++) {
        open_blk_c1[col]  = SUMMA_SPITFLAT__NULL_IDX;
        open_lane_c1[col] = 0u;
        open_blk_c2[col]  = SUMMA_SPITFLAT__NULL_IDX;
        open_lane_c2[col] = 0u;
    }

    double beta_dt    = world->config.baumgarte_beta / dt;
    double slop       = world->config.penetration_slop;
    double rest_thres = world->config.restitution_thresh;
    double warm       = world->config.warm_start_scale >= 0.0 ? world->config.warm_start_scale : 1.0;
    double max_pb     = 8.0;

    for (uint32_t i = 0u; i < world->active_manifold_count; i++) {
        const SummaSpitflat__ManifoldEntry* m = &world->manifolds[i];
        if (m->touching == 0u || m->manifold.is_sensor || m->manifold.point_count == 0u) {
            continue;
        }
        const SummaSpitflat__Body* a           = &world->bodies[m->idx_a];
        const SummaSpitflat__Body* b           = &world->bodies[m->idx_b];
        bool                       a_awake_dyn = (a->type == SUMMA_SPITFLAT_BODY_DYNAMIC && a->is_sleeping == 0u);
        bool                       b_awake_dyn = (b->type == SUMMA_SPITFLAT_BODY_DYNAMIC && b->is_sleeping == 0u);
        if (!a_awake_dyn && !b_awake_dyn) {
            continue;
        }

        double                    mA   = a->inv_mass;
        double                    iA   = a->inv_inertia;
        double                    mB   = b->inv_mass;
        double                    iB   = b->inv_inertia;
        double                    fric = (a->friction == b->friction) ? a->friction : sqrt(a->friction * b->friction);
        double                    rest = a->restitution > b->restitution ? a->restitution : b->restitution;
        double                    nx   = m->manifold.normal.x;
        double                    ny   = m->manifold.normal.y;
        double                    tx   = ny;
        double                    ty   = -nx;
        SummaSpitflat__SolverVel* sva  = &world->solver_vels[m->idx_a];
        SummaSpitflat__SolverVel* svb  = &world->solver_vels[m->idx_b];

        if (m->manifold.point_count == 1u) {
            const SummaSpitflatContactPoint* cp  = &m->manifold.points[0];
            double                           rax = cp->point.x - a->world_center.x;
            double                           ray = cp->point.y - a->world_center.y;
            double                           rbx = cp->point.x - b->world_center.x;
            double                           rby = cp->point.y - b->world_center.y;
            double                           rna = rax * ny - ray * nx;
            double                           rnb = rbx * ny - rby * nx;
            double                           kn  = mA + mB + iA * rna * rna + iB * rnb * rnb;
            double                           nm  = kn > 1e-18 ? 1.0 / kn : 0.0;
            double                           rta = rax * ty - ray * tx;
            double                           rtb = rbx * ty - rby * tx;
            double                           kt  = mA + mB + iA * rta * rta + iB * rtb * rtb;
            double                           tm  = kt > 1e-18 ? 1.0 / kt : 0.0;

            double vn_init = ((double)svb->vx - (double)sva->vx) * nx + ((double)svb->vy - (double)sva->vy) * ny +
                             (double)svb->w * rnb - (double)sva->w * rna;
            double pen     = cp->depth - slop;
            double pb      = pen > 0.0 ? summa_spitflat__min(beta_dt * pen, max_pb) : 0.0;
            double rb      = vn_init < -rest_thres ? (-rest * vn_init) : 0.0;
            double vbias   = pb > rb ? pb : rb;

            double n_imp = cp->normal_impulse * warm;
            double t_imp = cp->tangent_impulse * warm;

            uint32_t used =
                ((a_awake_dyn ? color_mask[m->idx_a] : 0u) | (b_awake_dyn ? color_mask[m->idx_b] : 0u)) >> 16u;
            uint32_t avail = (~used) & 0xFFFFu;
            if (avail != 0u) {
                uint32_t col = summa_spitflat__ctz32(avail);
                uint32_t bit = 1u << (col + 16u);
                if (a_awake_dyn) {
                    color_mask[m->idx_a] |= bit;
                }
                if (b_awake_dyn) {
                    color_mask[m->idx_b] |= bit;
                }
                uint32_t bi = open_blk_c1[col];
                if (bi == SUMMA_SPITFLAT__NULL_IDX) {
                    bi                = world->solver_c1x4_count++;
                    open_blk_c1[col]  = bi;
                    open_lane_c1[col] = 0u;
                }
                uint32_t                   lane = open_lane_c1[col]++;
                SummaSpitflat__SolverC1x4* blk  = &world->solver_c1x4[bi];
                blk->manifold_idx[lane]         = i;
                blk->idx_a[lane]                = m->idx_a;
                blk->idx_b[lane]                = m->idx_b;
                blk->nx[lane]                   = (float)nx;
                blk->ny[lane]                   = (float)ny;
                blk->friction[lane]             = (float)fric;
                blk->mA[lane]                   = (float)mA;
                blk->mB[lane]                   = (float)mB;
                blk->rn_a[lane]                 = (float)rna;
                blk->rn_b[lane]                 = (float)rnb;
                blk->rt_a[lane]                 = (float)rta;
                blk->rt_b[lane]                 = (float)rtb;
                blk->cross_nt[lane]             = (float)(iA * rna * rta + iB * rnb * rtb);
                blk->iA_rn_a[lane]              = (float)(iA * rna);
                blk->iB_rn_b[lane]              = (float)(iB * rnb);
                blk->iA_rt_a[lane]              = (float)(iA * rta);
                blk->iB_rt_b[lane]              = (float)(iB * rtb);
                blk->normal_mass[lane]          = (float)nm;
                blk->tangent_mass[lane]         = (float)tm;
                blk->vel_bias[lane]             = (float)vbias;
                blk->normal_imp[lane]           = (float)n_imp;
                blk->tangent_imp[lane]          = (float)t_imp;
                if (open_lane_c1[col] == 4u) {
                    open_blk_c1[col]  = SUMMA_SPITFLAT__NULL_IDX;
                    open_lane_c1[col] = 0u;
                }
            } else {
                SummaSpitflat__SolverContact1* c = &world->solver_contacts1[world->solver_contact1_count++];
                c->manifold_idx                  = i;
                c->idx_a                         = m->idx_a;
                c->idx_b                         = m->idx_b;
                c->pad                           = 0u;
                c->nx                            = nx;
                c->ny                            = ny;
                c->friction                      = fric;
                c->mA                            = mA;
                c->iA                            = iA;
                c->mB                            = mB;
                c->iB                            = iB;
                c->rn_a                          = rna;
                c->rn_b                          = rnb;
                c->rt_a                          = rta;
                c->rt_b                          = rtb;
                c->normal_mass                   = nm;
                c->tangent_mass                  = tm;
                c->vel_bias                      = vbias;
                c->normal_imp                    = n_imp;
                c->tangent_imp                   = t_imp;
            }

            double px = nx * n_imp + tx * t_imp;
            double py = ny * n_imp + ty * t_imp;
            sva->vx -= (float)(mA * px);
            sva->vy -= (float)(mA * py);
            sva->w -= (float)(iA * (rna * n_imp + rta * t_imp));
            svb->vx += (float)(mB * px);
            svb->vy += (float)(mB * py);
            svb->w += (float)(iB * (rnb * n_imp + rtb * t_imp));
        } else {
            const SummaSpitflatContactPoint* cp0 = &m->manifold.points[0];
            const SummaSpitflatContactPoint* cp1 = &m->manifold.points[1];

            double rax0 = cp0->point.x - a->world_center.x;
            double ray0 = cp0->point.y - a->world_center.y;
            double rbx0 = cp0->point.x - b->world_center.x;
            double rby0 = cp0->point.y - b->world_center.y;
            double rna0 = rax0 * ny - ray0 * nx;
            double rnb0 = rbx0 * ny - rby0 * nx;
            double kn0  = mA + mB + iA * rna0 * rna0 + iB * rnb0 * rnb0;
            double nm0  = kn0 > 1e-18 ? 1.0 / kn0 : 0.0;
            double rta0 = rax0 * ty - ray0 * tx;
            double rtb0 = rbx0 * ty - rby0 * tx;
            double kt0  = mA + mB + iA * rta0 * rta0 + iB * rtb0 * rtb0;
            double tm0  = kt0 > 1e-18 ? 1.0 / kt0 : 0.0;
            double vn0  = ((double)svb->vx - (double)sva->vx) * nx + ((double)svb->vy - (double)sva->vy) * ny +
                          (double)svb->w * rnb0 - (double)sva->w * rna0;
            double pen0 = cp0->depth - slop;
            double pb0  = pen0 > 0.0 ? summa_spitflat__min(beta_dt * pen0, max_pb) : 0.0;
            double rb0  = vn0 < -rest_thres ? (-rest * vn0) : 0.0;

            double rax1 = cp1->point.x - a->world_center.x;
            double ray1 = cp1->point.y - a->world_center.y;
            double rbx1 = cp1->point.x - b->world_center.x;
            double rby1 = cp1->point.y - b->world_center.y;
            double rna1 = rax1 * ny - ray1 * nx;
            double rnb1 = rbx1 * ny - rby1 * nx;
            double kn1  = mA + mB + iA * rna1 * rna1 + iB * rnb1 * rnb1;
            double nm1  = kn1 > 1e-18 ? 1.0 / kn1 : 0.0;
            double rta1 = rax1 * ty - ray1 * tx;
            double rtb1 = rbx1 * ty - rby1 * tx;
            double kt1  = mA + mB + iA * rta1 * rta1 + iB * rtb1 * rtb1;
            double tm1  = kt1 > 1e-18 ? 1.0 / kt1 : 0.0;
            double vn1  = ((double)svb->vx - (double)sva->vx) * nx + ((double)svb->vy - (double)sva->vy) * ny +
                          (double)svb->w * rnb1 - (double)sva->w * rna1;
            double pen1 = cp1->depth - slop;
            double pb1  = pen1 > 0.0 ? summa_spitflat__min(beta_dt * pen1, max_pb) : 0.0;
            double rb1  = vn1 < -rest_thres ? (-rest * vn1) : 0.0;

            double n0 = cp0->normal_impulse * warm;
            double t0 = cp0->tangent_impulse * warm;
            double n1 = cp1->normal_impulse * warm;
            double t1 = cp1->tangent_impulse * warm;

            double k11       = kn0;
            double k22       = kn1;
            double k12       = mA + mB + iA * rna0 * rna1 + iB * rnb0 * rnb1;
            double det       = k11 * k22 - k12 * k12;
            bool   use_block = (det > 0.0 && k11 * k11 < 1000.0 * det);
            double inv_det   = use_block ? (1.0 / det) : 0.0;

            uint32_t used  = (a_awake_dyn ? color_mask[m->idx_a] : 0u) | (b_awake_dyn ? color_mask[m->idx_b] : 0u);
            uint32_t avail = (~used) & 0xFFFFu;
            if (use_block && avail != 0u) {
                uint32_t col = summa_spitflat__ctz32(avail);
                uint32_t bit = 1u << col;
                if (a_awake_dyn) {
                    color_mask[m->idx_a] |= bit;
                }
                if (b_awake_dyn) {
                    color_mask[m->idx_b] |= bit;
                }
                uint32_t bi = open_blk_c2[col];
                if (bi == SUMMA_SPITFLAT__NULL_IDX) {
                    bi                = world->solver_c2x4_count++;
                    open_blk_c2[col]  = bi;
                    open_lane_c2[col] = 0u;
                }
                uint32_t                   lane = open_lane_c2[col]++;
                SummaSpitflat__SolverC2x4* blk  = &world->solver_c2x4[bi];
                blk->manifold_idx[lane]         = i;
                blk->idx_a[lane]                = m->idx_a;
                blk->idx_b[lane]                = m->idx_b;
                blk->nx[lane]                   = (float)nx;
                blk->ny[lane]                   = (float)ny;
                blk->friction[lane]             = (float)fric;
                blk->mA[lane]                   = (float)mA;
                blk->mB[lane]                   = (float)mB;
                blk->mAB[lane]                  = (float)(mA + mB);

                blk->rn_a0[lane]         = (float)rna0;
                blk->rn_b0[lane]         = (float)rnb0;
                blk->rt_a0[lane]         = (float)rta0;
                blk->rt_b0[lane]         = (float)rtb0;
                blk->iA_rn_a0[lane]      = (float)(iA * rna0);
                blk->iB_rn_b0[lane]      = (float)(iB * rnb0);
                blk->iA_rt_a0[lane]      = (float)(iA * rta0);
                blk->iB_rt_b0[lane]      = (float)(iB * rtb0);
                blk->normal_mass0[lane]  = (float)nm0;
                blk->tangent_mass0[lane] = (float)tm0;
                blk->vel_bias0[lane]     = (float)(pb0 > rb0 ? pb0 : rb0);
                blk->normal_imp0[lane]   = (float)n0;
                blk->tangent_imp0[lane]  = (float)t0;

                blk->rn_a1[lane]         = (float)rna1;
                blk->rn_b1[lane]         = (float)rnb1;
                blk->rt_a1[lane]         = (float)rta1;
                blk->rt_b1[lane]         = (float)rtb1;
                blk->iA_rn_a1[lane]      = (float)(iA * rna1);
                blk->iB_rn_b1[lane]      = (float)(iB * rnb1);
                blk->iA_rt_a1[lane]      = (float)(iA * rta1);
                blk->iB_rt_b1[lane]      = (float)(iB * rtb1);
                blk->normal_mass1[lane]  = (float)nm1;
                blk->tangent_mass1[lane] = (float)tm1;
                blk->vel_bias1[lane]     = (float)(pb1 > rb1 ? pb1 : rb1);
                blk->normal_imp1[lane]   = (float)n1;
                blk->tangent_imp1[lane]  = (float)t1;

                blk->k00[lane]    = (float)k11;
                blk->k01[lane]    = (float)k12;
                blk->k11[lane]    = (float)k22;
                blk->kinv00[lane] = (float)(k22 * inv_det);
                blk->kinv01[lane] = (float)(-k12 * inv_det);
                blk->kinv11[lane] = (float)(k11 * inv_det);

                if (open_lane_c2[col] == 4u) {
                    open_blk_c2[col]  = SUMMA_SPITFLAT__NULL_IDX;
                    open_lane_c2[col] = 0u;
                }
            } else {
                SummaSpitflat__SolverContact2* c = &world->solver_contacts2[world->solver_contact2_count++];
                c->manifold_idx                  = i;
                c->idx_a                         = m->idx_a;
                c->idx_b                         = m->idx_b;
                c->nx                            = nx;
                c->ny                            = ny;
                c->friction                      = fric;
                c->mA                            = mA;
                c->iA                            = iA;
                c->mB                            = mB;
                c->iB                            = iB;

                c->rn_a0         = rna0;
                c->rn_b0         = rnb0;
                c->rt_a0         = rta0;
                c->rt_b0         = rtb0;
                c->normal_mass0  = nm0;
                c->tangent_mass0 = tm0;
                c->vel_bias0     = pb0 > rb0 ? pb0 : rb0;
                c->normal_imp0   = n0;
                c->tangent_imp0  = t0;

                c->rn_a1         = rna1;
                c->rn_b1         = rnb1;
                c->rt_a1         = rta1;
                c->rt_b1         = rtb1;
                c->normal_mass1  = nm1;
                c->tangent_mass1 = tm1;
                c->vel_bias1     = pb1 > rb1 ? pb1 : rb1;
                c->normal_imp1   = n1;
                c->tangent_imp1  = t1;

                c->use_block = 0u;
                if (use_block) {
                    c->k00       = k11;
                    c->k01       = k12;
                    c->k11       = k22;
                    c->kinv00    = k22 * inv_det;
                    c->kinv01    = -k12 * inv_det;
                    c->kinv11    = k11 * inv_det;
                    c->use_block = 1u;
                }
            }

            double px0 = nx * n0 + tx * t0;
            double py0 = ny * n0 + ty * t0;
            double px1 = nx * n1 + tx * t1;
            double py1 = ny * n1 + ty * t1;
            double pxs = px0 + px1;
            double pys = py0 + py1;
            sva->vx -= (float)(mA * pxs);
            sva->vy -= (float)(mA * pys);
            sva->w -= (float)(iA * (rna0 * n0 + rta0 * t0 + rna1 * n1 + rta1 * t1));
            svb->vx += (float)(mB * pxs);
            svb->vy += (float)(mB * pys);
            svb->w += (float)(iB * (rnb0 * n0 + rtb0 * t0 + rnb1 * n1 + rtb1 * t1));
        }
    }

    for (uint32_t col = 0u; col < SUMMA_SPITFLAT__SOLVER_COLORS; col++) {
        if (open_blk_c1[col] != SUMMA_SPITFLAT__NULL_IDX) {
            summa_spitflat__pad_c1x4_tail(&world->solver_c1x4[open_blk_c1[col]], open_lane_c1[col], dummy_idx);
        }
        if (open_blk_c2[col] != SUMMA_SPITFLAT__NULL_IDX) {
            summa_spitflat__pad_c2x4_tail(&world->solver_c2x4[open_blk_c2[col]], open_lane_c2[col], dummy_idx);
        }
    }
}

static void summa_spitflat__solve_c2x4_kernel(SummaSpitflat__SolverVel* restrict vels,
                                              SummaSpitflat__SolverC2x4* restrict blk,
                                              uint32_t nb,
                                              bool     reverse) {
    for (uint32_t step = 0u; step < nb; step++) {
        uint32_t b                            = reverse ? (nb - 1u - step) : step;
        SummaSpitflat__SolverC2x4* restrict c = &blk[b];
        float vax[4], vay[4], wa[4], vbx[4], vby[4], wb[4];
        for (int k = 0; k < 4; k++) {
            uint32_t ia = c->idx_a[k];
            uint32_t ib = c->idx_b[k];
            vax[k]      = vels[ia].vx;
            vay[k]      = vels[ia].vy;
            wa[k]       = vels[ia].w;
            vbx[k]      = vels[ib].vx;
            vby[k]      = vels[ib].vy;
            wb[k]       = vels[ib].w;
        }
        for (int k = 0; k < 4; k++) {
            float nx   = c->nx[k];
            float ny   = c->ny[k];
            float fric = c->friction[k];
            float mA   = c->mA[k];
            float mB   = c->mB[k];
            float mAB  = c->mAB[k];
            float dvx  = vbx[k] - vax[k];
            float dvy  = vby[k] - vay[k];

            float a0    = c->normal_imp0[k];
            float a1    = c->normal_imp1[k];
            float vdotn = dvx * nx + dvy * ny;
            float vn0   = vdotn + wb[k] * c->rn_b0[k] - wa[k] * c->rn_a0[k] - c->vel_bias0[k];
            float vn1   = vdotn + wb[k] * c->rn_b1[k] - wa[k] * c->rn_a1[k] - c->vel_bias1[k];
            float b0    = c->k00[k] * a0 + c->k01[k] * a1 - vn0;
            float b1    = c->k01[k] * a0 + c->k11[k] * a1 - vn1;

            float x0_11 = c->kinv00[k] * b0 + c->kinv01[k] * b1;
            float x1_11 = c->kinv01[k] * b0 + c->kinv11[k] * b1;
            float x0_10 = b0 * c->normal_mass0[k];
            float x1_01 = b1 * c->normal_mass1[k];

            int   m11 = (x0_11 >= 0.0f) & (x1_11 >= 0.0f);
            int   m10 = (!m11) & (x0_10 >= 0.0f) & (c->k01[k] * x0_10 >= b1 - 1e-6f);
            int   m01 = (!m11) & (!m10) & (x1_01 >= 0.0f) & (c->k01[k] * x1_01 >= b0 - 1e-6f);
            float x0  = m11 ? x0_11 : (m10 ? x0_10 : 0.0f);
            float x1  = m11 ? x1_11 : (m01 ? x1_01 : 0.0f);

            float d0          = x0 - a0;
            float d1          = x1 - a1;
            float dsum        = d0 + d1;
            c->normal_imp0[k] = x0;
            c->normal_imp1[k] = x1;
            wa[k] -= c->iA_rn_a0[k] * d0 + c->iA_rn_a1[k] * d1;
            wb[k] += c->iB_rn_b0[k] * d0 + c->iB_rn_b1[k] * d1;

            /* Tangent direction t = (ny, -nx) is orthogonal to normal n = (nx, ny). */
            float vdott = dvx * ny - dvy * nx;

            float vt0          = vdott + wb[k] * c->rt_b0[k] - wa[k] * c->rt_a0[k];
            float max_f0       = fric * x0;
            float old_t0       = c->tangent_imp0[k];
            float ti0          = old_t0 - c->tangent_mass0[k] * vt0;
            ti0                = ti0 < -max_f0 ? -max_f0 : (ti0 > max_f0 ? max_f0 : ti0);
            float dt0          = ti0 - old_t0;
            c->tangent_imp0[k] = ti0;
            vdott += mAB * dt0;
            wa[k] -= c->iA_rt_a0[k] * dt0;
            wb[k] += c->iB_rt_b0[k] * dt0;

            float vt1          = vdott + wb[k] * c->rt_b1[k] - wa[k] * c->rt_a1[k];
            float max_f1       = fric * x1;
            float old_t1       = c->tangent_imp1[k];
            float ti1          = old_t1 - c->tangent_mass1[k] * vt1;
            ti1                = ti1 < -max_f1 ? -max_f1 : (ti1 > max_f1 ? max_f1 : ti1);
            float dt1          = ti1 - old_t1;
            c->tangent_imp1[k] = ti1;
            wa[k] -= c->iA_rt_a1[k] * dt1;
            wb[k] += c->iB_rt_b1[k] * dt1;

            float dtsum = dt0 + dt1;
            float px    = nx * dsum + ny * dtsum;
            float py    = ny * dsum - nx * dtsum;
            vax[k] -= mA * px;
            vay[k] -= mA * py;
            vbx[k] += mB * px;
            vby[k] += mB * py;
        }
        for (int k = 0; k < 4; k++) {
            uint32_t ia = c->idx_a[k];
            uint32_t ib = c->idx_b[k];
            vels[ia].vx = vax[k];
            vels[ia].vy = vay[k];
            vels[ia].w  = wa[k];
            vels[ib].vx = vbx[k];
            vels[ib].vy = vby[k];
            vels[ib].w  = wb[k];
        }
    }
}

static void summa_spitflat__solve_c1x4_kernel(SummaSpitflat__SolverVel* restrict vels,
                                              SummaSpitflat__SolverC1x4* restrict blk,
                                              uint32_t nb,
                                              bool     reverse) {
    for (uint32_t step = 0u; step < nb; step++) {
        uint32_t b                            = reverse ? (nb - 1u - step) : step;
        SummaSpitflat__SolverC1x4* restrict c = &blk[b];
        float vax[4], vay[4], wa[4], vbx[4], vby[4], wb[4];
        for (int k = 0; k < 4; k++) {
            uint32_t ia = c->idx_a[k];
            uint32_t ib = c->idx_b[k];
            vax[k]      = vels[ia].vx;
            vay[k]      = vels[ia].vy;
            wa[k]       = vels[ia].w;
            vbx[k]      = vels[ib].vx;
            vby[k]      = vels[ib].vy;
            wb[k]       = vels[ib].w;
        }
        for (int k = 0; k < 4; k++) {
            float dvx = vbx[k] - vax[k];
            float dvy = vby[k] - vay[k];
            float nx  = c->nx[k];
            float ny  = c->ny[k];

            float vn  = dvx * nx + dvy * ny + wb[k] * c->rn_b[k] - wa[k] * c->rn_a[k];
            float vt0 = dvx * ny - dvy * nx + wb[k] * c->rt_b[k] - wa[k] * c->rt_a[k];

            float old_n      = c->normal_imp[k];
            float ni         = old_n - c->normal_mass[k] * (vn - c->vel_bias[k]);
            ni               = ni > 0.0f ? ni : 0.0f;
            float dn         = ni - old_n;
            c->normal_imp[k] = ni;

            float vt          = vt0 + c->cross_nt[k] * dn;
            float max_f       = c->friction[k] * ni;
            float old_t       = c->tangent_imp[k];
            float ti          = old_t - c->tangent_mass[k] * vt;
            ti                = ti < -max_f ? -max_f : (ti > max_f ? max_f : ti);
            float dt          = ti - old_t;
            c->tangent_imp[k] = ti;

            float px = nx * dn + ny * dt;
            float py = ny * dn - nx * dt;
            float mA = c->mA[k];
            float mB = c->mB[k];
            vax[k] -= mA * px;
            vay[k] -= mA * py;
            wa[k] -= c->iA_rn_a[k] * dn + c->iA_rt_a[k] * dt;
            vbx[k] += mB * px;
            vby[k] += mB * py;
            wb[k] += c->iB_rn_b[k] * dn + c->iB_rt_b[k] * dt;
        }
        for (int k = 0; k < 4; k++) {
            uint32_t ia = c->idx_a[k];
            uint32_t ib = c->idx_b[k];
            vels[ia].vx = vax[k];
            vels[ia].vy = vay[k];
            vels[ia].w  = wa[k];
            vels[ib].vx = vbx[k];
            vels[ib].vy = vby[k];
            vels[ib].w  = wb[k];
        }
    }
}

static void summa_spitflat__contacts_solve_velocity(SummaSpitflatWorld* world, bool reverse) {
    SummaSpitflat__SolverVel* vels = world->solver_vels;
    if (!reverse) {
        if (world->solver_c2x4_count > 0u) {
            summa_spitflat__solve_c2x4_kernel(vels, world->solver_c2x4, world->solver_c2x4_count, false);
        }
        if (world->solver_c1x4_count > 0u) {
            summa_spitflat__solve_c1x4_kernel(vels, world->solver_c1x4, world->solver_c1x4_count, false);
        }
    } else {
        if (world->solver_c1x4_count > 0u) {
            summa_spitflat__solve_c1x4_kernel(vels, world->solver_c1x4, world->solver_c1x4_count, true);
        }
        if (world->solver_c2x4_count > 0u) {
            summa_spitflat__solve_c2x4_kernel(vels, world->solver_c2x4, world->solver_c2x4_count, true);
        }
    }

    SummaSpitflat__SolverContact2* c2 = world->solver_contacts2;
    uint32_t                       n2 = world->solver_contact2_count;
    for (uint32_t step = 0u; step < n2; step++) {
        uint32_t                       i   = reverse ? (n2 - 1u - step) : step;
        SummaSpitflat__SolverContact2* c   = &c2[i];
        SummaSpitflat__SolverVel       va  = vels[c->idx_a];
        SummaSpitflat__SolverVel       vb  = vels[c->idx_b];
        double                         vax = va.vx;
        double                         vay = va.vy;
        double                         wa  = va.w;
        double                         vbx = vb.vx;
        double                         vby = vb.vy;
        double                         wb  = vb.w;
        double                         nx  = c->nx;
        double                         ny  = c->ny;
        double                         mA  = c->mA;
        double                         iA  = c->iA;
        double                         mB  = c->mB;
        double                         iB  = c->iB;

        if (c->use_block != 0u) {
            double a0  = c->normal_imp0;
            double a1  = c->normal_imp1;
            double dvx = vbx - vax;
            double dvy = vby - vay;
            double vn0 = dvx * nx + dvy * ny + wb * c->rn_b0 - wa * c->rn_a0 - c->vel_bias0;
            double vn1 = dvx * nx + dvy * ny + wb * c->rn_b1 - wa * c->rn_a1 - c->vel_bias1;
            double b0  = c->k00 * a0 + c->k01 * a1 - vn0;
            double b1  = c->k01 * a0 + c->k11 * a1 - vn1;

            double x0     = c->kinv00 * b0 + c->kinv01 * b1;
            double x1     = c->kinv01 * b0 + c->kinv11 * b1;
            bool   solved = (x0 >= 0.0 && x1 >= 0.0);

            if (!solved) {
                x0 = b0 * c->normal_mass0;
                x1 = 0.0;
                if (x0 >= 0.0 && (c->k01 * x0 - b1) >= -1e-12) {
                    solved = true;
                }
            }
            if (!solved) {
                x0 = 0.0;
                x1 = b1 * c->normal_mass1;
                if (x1 >= 0.0 && (c->k01 * x1 - b0) >= -1e-12) {
                    solved = true;
                }
            }
            if (!solved && b0 <= 1e-12 && b1 <= 1e-12) {
                x0     = 0.0;
                x1     = 0.0;
                solved = true;
            }

            if (solved) {
                double d0   = x0 - a0;
                double d1   = x1 - a1;
                double dsum = d0 + d1;
                double px   = nx * dsum;
                double py   = ny * dsum;
                vax -= mA * px;
                vay -= mA * py;
                wa -= iA * (c->rn_a0 * d0 + c->rn_a1 * d1);
                vbx += mB * px;
                vby += mB * py;
                wb += iB * (c->rn_b0 * d0 + c->rn_b1 * d1);
                c->normal_imp0 = x0;
                c->normal_imp1 = x1;
            } else {
                double vn  = (vbx - vax) * nx + (vby - vay) * ny + wb * c->rn_b0 - wa * c->rn_a0;
                double lam = -c->normal_mass0 * (vn - c->vel_bias0);
                double old = c->normal_imp0;
                double ni  = old + lam;
                if (ni < 0.0) {
                    ni = 0.0;
                }
                double di      = ni - old;
                c->normal_imp0 = ni;
                double px      = nx * di;
                double py      = ny * di;
                vax -= mA * px;
                vay -= mA * py;
                wa -= iA * c->rn_a0 * di;
                vbx += mB * px;
                vby += mB * py;
                wb += iB * c->rn_b0 * di;

                vn  = (vbx - vax) * nx + (vby - vay) * ny + wb * c->rn_b1 - wa * c->rn_a1;
                lam = -c->normal_mass1 * (vn - c->vel_bias1);
                old = c->normal_imp1;
                ni  = old + lam;
                if (ni < 0.0) {
                    ni = 0.0;
                }
                di             = ni - old;
                c->normal_imp1 = ni;
                px             = nx * di;
                py             = ny * di;
                vax -= mA * px;
                vay -= mA * py;
                wa -= iA * c->rn_a1 * di;
                vbx += mB * px;
                vby += mB * py;
                wb += iB * c->rn_b1 * di;
            }
        } else {
            double vn  = (vbx - vax) * nx + (vby - vay) * ny + wb * c->rn_b0 - wa * c->rn_a0;
            double lam = -c->normal_mass0 * (vn - c->vel_bias0);
            double old = c->normal_imp0;
            double ni  = old + lam;
            if (ni < 0.0) {
                ni = 0.0;
            }
            double di      = ni - old;
            c->normal_imp0 = ni;
            double px      = nx * di;
            double py      = ny * di;
            vax -= mA * px;
            vay -= mA * py;
            wa -= iA * c->rn_a0 * di;
            vbx += mB * px;
            vby += mB * py;
            wb += iB * c->rn_b0 * di;

            vn  = (vbx - vax) * nx + (vby - vay) * ny + wb * c->rn_b1 - wa * c->rn_a1;
            lam = -c->normal_mass1 * (vn - c->vel_bias1);
            old = c->normal_imp1;
            ni  = old + lam;
            if (ni < 0.0) {
                ni = 0.0;
            }
            di             = ni - old;
            c->normal_imp1 = ni;
            px             = nx * di;
            py             = ny * di;
            vax -= mA * px;
            vay -= mA * py;
            wa -= iA * c->rn_a1 * di;
            vbx += mB * px;
            vby += mB * py;
            wb += iB * c->rn_b1 * di;
        }

        /* Tangent friction for point 0 & point 1 (tangent = (ny, -nx)). */
        {
            double vt       = (vbx - vax) * ny - (vby - vay) * nx + wb * c->rt_b0 - wa * c->rt_a0;
            double lam      = -c->tangent_mass0 * vt;
            double max_f    = c->friction * c->normal_imp0;
            double old      = c->tangent_imp0;
            double ti       = summa_spitflat__clamp(old + lam, -max_f, max_f);
            double di       = ti - old;
            c->tangent_imp0 = ti;
            double px       = ny * di;
            double py       = -nx * di;
            vax -= mA * px;
            vay -= mA * py;
            wa -= iA * c->rt_a0 * di;
            vbx += mB * px;
            vby += mB * py;
            wb += iB * c->rt_b0 * di;
        }
        {
            double vt       = (vbx - vax) * ny - (vby - vay) * nx + wb * c->rt_b1 - wa * c->rt_a1;
            double lam      = -c->tangent_mass1 * vt;
            double max_f    = c->friction * c->normal_imp1;
            double old      = c->tangent_imp1;
            double ti       = summa_spitflat__clamp(old + lam, -max_f, max_f);
            double di       = ti - old;
            c->tangent_imp1 = ti;
            double px       = ny * di;
            double py       = -nx * di;
            vax -= mA * px;
            vay -= mA * py;
            wa -= iA * c->rt_a1 * di;
            vbx += mB * px;
            vby += mB * py;
            wb += iB * c->rt_b1 * di;
        }

        vels[c->idx_a] = (SummaSpitflat__SolverVel){.vx = (float)vax, .vy = (float)vay, .w = (float)wa};
        vels[c->idx_b] = (SummaSpitflat__SolverVel){.vx = (float)vbx, .vy = (float)vby, .w = (float)wb};
    }

    SummaSpitflat__SolverContact1* c1 = world->solver_contacts1;
    uint32_t                       n1 = world->solver_contact1_count;
    for (uint32_t step = 0u; step < n1; step++) {
        uint32_t                       i   = reverse ? (n1 - 1u - step) : step;
        SummaSpitflat__SolverContact1* c   = &c1[i];
        SummaSpitflat__SolverVel       va  = vels[c->idx_a];
        SummaSpitflat__SolverVel       vb  = vels[c->idx_b];
        double                         vax = va.vx;
        double                         vay = va.vy;
        double                         wa  = va.w;
        double                         vbx = vb.vx;
        double                         vby = vb.vy;
        double                         wb  = vb.w;
        double                         nx  = c->nx;
        double                         ny  = c->ny;
        double                         mA  = c->mA;
        double                         iA  = c->iA;
        double                         mB  = c->mB;
        double                         iB  = c->iB;

        double vn  = (vbx - vax) * nx + (vby - vay) * ny + wb * c->rn_b - wa * c->rn_a;
        double lam = -c->normal_mass * (vn - c->vel_bias);
        double old = c->normal_imp;
        double ni  = old + lam;
        if (ni < 0.0) {
            ni = 0.0;
        }
        double di     = ni - old;
        c->normal_imp = ni;
        double px     = nx * di;
        double py     = ny * di;
        vax -= mA * px;
        vay -= mA * py;
        wa -= iA * c->rn_a * di;
        vbx += mB * px;
        vby += mB * py;
        wb += iB * c->rn_b * di;

        double vt      = (vbx - vax) * ny - (vby - vay) * nx + wb * c->rt_b - wa * c->rt_a;
        lam            = -c->tangent_mass * vt;
        double max_f   = c->friction * ni;
        old            = c->tangent_imp;
        double ti      = summa_spitflat__clamp(old + lam, -max_f, max_f);
        di             = ti - old;
        c->tangent_imp = ti;
        px             = ny * di;
        py             = -nx * di;
        vax -= mA * px;
        vay -= mA * py;
        wa -= iA * c->rt_a * di;
        vbx += mB * px;
        vby += mB * py;
        wb += iB * c->rt_b * di;

        vels[c->idx_a] = (SummaSpitflat__SolverVel){.vx = (float)vax, .vy = (float)vay, .w = (float)wa};
        vels[c->idx_b] = (SummaSpitflat__SolverVel){.vx = (float)vbx, .vy = (float)vby, .w = (float)wb};
    }
}

static void summa_spitflat__contacts_store_impulses(SummaSpitflatWorld* world) {
    SummaSpitflat__ManifoldEntry* manifolds = world->manifolds;
    for (uint32_t b = 0u; b < world->solver_c2x4_count; b++) {
        const SummaSpitflat__SolverC2x4* blk = &world->solver_c2x4[b];
        for (uint32_t k = 0u; k < 4u; k++) {
            uint32_t midx = blk->manifold_idx[k];
            if (midx == SUMMA_SPITFLAT__NULL_IDX) {
                continue;
            }
            SummaSpitflatManifold* m     = &manifolds[midx].manifold;
            m->points[0].normal_impulse  = (double)blk->normal_imp0[k];
            m->points[0].tangent_impulse = (double)blk->tangent_imp0[k];
            m->points[1].normal_impulse  = (double)blk->normal_imp1[k];
            m->points[1].tangent_impulse = (double)blk->tangent_imp1[k];
        }
    }
    for (uint32_t b = 0u; b < world->solver_c1x4_count; b++) {
        const SummaSpitflat__SolverC1x4* blk = &world->solver_c1x4[b];
        for (uint32_t k = 0u; k < 4u; k++) {
            uint32_t midx = blk->manifold_idx[k];
            if (midx == SUMMA_SPITFLAT__NULL_IDX) {
                continue;
            }
            SummaSpitflatManifold* m     = &manifolds[midx].manifold;
            m->points[0].normal_impulse  = (double)blk->normal_imp[k];
            m->points[0].tangent_impulse = (double)blk->tangent_imp[k];
        }
    }
    for (uint32_t i = 0u; i < world->solver_contact2_count; i++) {
        const SummaSpitflat__SolverContact2* c = &world->solver_contacts2[i];
        SummaSpitflatManifold*               m = &manifolds[c->manifold_idx].manifold;
        m->points[0].normal_impulse            = c->normal_imp0;
        m->points[0].tangent_impulse           = c->tangent_imp0;
        m->points[1].normal_impulse            = c->normal_imp1;
        m->points[1].tangent_impulse           = c->tangent_imp1;
    }
    for (uint32_t i = 0u; i < world->solver_contact1_count; i++) {
        const SummaSpitflat__SolverContact1* c = &world->solver_contacts1[i];
        SummaSpitflatManifold*               m = &manifolds[c->manifold_idx].manifold;
        m->points[0].normal_impulse            = c->normal_imp;
        m->points[0].tangent_impulse           = c->tangent_imp;
    }
}

inline static uint32_t summa_spitflat__uf_find(uint32_t* parent, uint32_t x) {
    uint32_t root = x;
    while (parent[root] != root) {
        root = parent[root];
    }
    while (parent[x] != root) {
        uint32_t next = parent[x];
        parent[x]     = root;
        x             = next;
    }
    return root;
}

static void summa_spitflat__update_sleeping(SummaSpitflatWorld* world, double dt) {
    if (!world->config.allow_sleeping || world->body_used == 0u) {
        return;
    }

    if (world->mouse_joint_count > 0u && world->sleeping_body_count > 0u) {
        for (uint32_t j = 0u; j < world->joint_used; j++) {
            const SummaSpitflat__Joint* jt = &world->joints[j];
            if (jt->alive && jt->def.type == SUMMA_SPITFLAT_JOINT_MOUSE &&
                world->bodies[jt->idx_b].is_sleeping != 0u) {
                summa_spitflat__body_wake_idx(world, jt->idx_b);
            }
        }
    }

    uint32_t act_dyn = world->awake_dyn_count;
    if (act_dyn == 0u) {
        return;
    }
    if (!summa_spitflat__ensure_scratch(world, world->body_used, 0u)) {
        return;
    }

    double          lin_tol_sq   = world->config.sleep_linear_tol * world->config.sleep_linear_tol;
    double          ang_tol      = world->config.sleep_angular_tol;
    uint32_t*       uf_parent    = world->uf_parent;
    uint8_t*        uf_can_sleep = world->uf_can_sleep;
    double*         uf_min_sleep = world->uf_min_sleep;
    const uint32_t* act_bodies   = world->active_bodies;
    uint32_t        candidates   = 0u;

    for (uint32_t k = 0u; k < act_dyn; k++) {
        uint32_t             bi = act_bodies[k];
        SummaSpitflat__Body* b  = &world->bodies[bi];
        bool slow     = b->can_sleep != 0u && b->mouse_joint_count == 0u &&
                        (b->linear_velocity.x * b->linear_velocity.x + b->linear_velocity.y * b->linear_velocity.y) <=
                            lin_tol_sq &&
                        fabs(b->angular_velocity) <= ang_tol;
        uf_parent[bi] = bi;
        uf_min_sleep[bi] = DBL_MAX;
        if (slow) {
            uf_can_sleep[bi] = 1u;
            candidates++;
        } else {
            uf_can_sleep[bi] = 0u;
            b->sleep_timer   = 0.0;
        }
    }

    if (candidates == 0u) {
        return;
    }

    for (uint32_t i = 0u; i < world->active_manifold_count; i++) {
        const SummaSpitflat__ManifoldEntry* m = &world->manifolds[i];
        if (m->touching == 0u || m->manifold.is_sensor ||
            (uf_can_sleep[m->idx_a] == 0u && uf_can_sleep[m->idx_b] == 0u)) {
            continue;
        }
        const SummaSpitflat__Body* ba = &world->bodies[m->idx_a];
        const SummaSpitflat__Body* bb = &world->bodies[m->idx_b];
        if (ba->type == SUMMA_SPITFLAT_BODY_DYNAMIC && ba->is_active != 0u &&
            bb->type == SUMMA_SPITFLAT_BODY_DYNAMIC && bb->is_active != 0u) {
            uint32_t ra = summa_spitflat__uf_find(uf_parent, m->idx_a);
            uint32_t rb = summa_spitflat__uf_find(uf_parent, m->idx_b);
            if (ra != rb) {
                uf_parent[rb] = ra;
                uf_can_sleep[ra] &= uf_can_sleep[rb];
            }
        }
    }

    if (world->joint_count > 0u) {
        for (uint32_t j = 0u; j < world->joint_used; j++) {
            const SummaSpitflat__Joint* jt = &world->joints[j];
            if (!jt->alive || jt->def.type == SUMMA_SPITFLAT_JOINT_MOUSE ||
                (uf_can_sleep[jt->idx_a] == 0u && uf_can_sleep[jt->idx_b] == 0u)) {
                continue;
            }
            const SummaSpitflat__Body* ba = &world->bodies[jt->idx_a];
            const SummaSpitflat__Body* bb = &world->bodies[jt->idx_b];
            if (ba->type == SUMMA_SPITFLAT_BODY_DYNAMIC && ba->is_active != 0u &&
                bb->type == SUMMA_SPITFLAT_BODY_DYNAMIC && bb->is_active != 0u) {
                uint32_t ra = summa_spitflat__uf_find(uf_parent, jt->idx_a);
                uint32_t rb = summa_spitflat__uf_find(uf_parent, jt->idx_b);
                if (ra != rb) {
                    uf_parent[rb] = ra;
                    uf_can_sleep[ra] &= uf_can_sleep[rb];
                }
            }
        }
    }

    double sleep_time = world->config.sleep_time;
    bool   any_ready  = false;
    for (uint32_t k = 0u; k < act_dyn; k++) {
        uint32_t             bi = act_bodies[k];
        uint32_t             r  = summa_spitflat__uf_find(uf_parent, bi);
        SummaSpitflat__Body* b  = &world->bodies[bi];
        if (uf_can_sleep[r] == 0u) {
            b->sleep_timer = 0.0;
        } else {
            b->sleep_timer += dt;
            if (b->sleep_timer < uf_min_sleep[r]) {
                uf_min_sleep[r] = b->sleep_timer;
            }
            if (b->sleep_timer >= sleep_time) {
                any_ready = true;
            }
        }
    }

    if (!any_ready) {
        return;
    }

    for (uint32_t k = 0u; k < act_dyn; k++) {
        uint32_t bi = act_bodies[k];
        uint32_t r  = summa_spitflat__uf_find(uf_parent, bi);
        if (uf_can_sleep[r] != 0u && uf_min_sleep[r] >= sleep_time) {
            SummaSpitflat__Body* bk = &world->bodies[bi];
            if (bk->is_sleeping == 0u) {
                bk->is_sleeping = 1u;
                world->sleeping_body_count++;
            }
            bk->is_active              = 0u;
            bk->linear_velocity        = (SummaSpitflatVec2){0.0, 0.0};
            bk->angular_velocity       = 0.0;
            bk->force                  = (SummaSpitflatVec2){0.0, 0.0};
            bk->torque                 = 0.0;
            world->solver_vels[bi]     = (SummaSpitflat__SolverVel){};
            world->active_bodies_dirty = true;
            world->partition_dirty     = true;
        }
    }
}

static bool summa_spitflat__push_ended_event(SummaSpitflatWorld* world, const SummaSpitflatContactEvent* ev) {
    if (world->ended_event_count >= world->ended_event_cap) {
        uint32_t                   new_cap = world->ended_event_cap > 0u ? world->ended_event_cap * 2u : 64u;
        SummaSpitflatContactEvent* next =
            (SummaSpitflatContactEvent*)summa_spitflat__realloc_array(world->ended_events, new_cap, sizeof(*next));
        if (!next) {
            return false;
        }
        world->ended_events    = next;
        world->ended_event_cap = new_cap;
    }
    world->ended_events[world->ended_event_count++] = *ev;
    return true;
}

static void summa_spitflat__materialize_events(const SummaSpitflatWorld* world) {
    SummaSpitflat__EventCache* ec = world->event_cache;
    if (!ec || !ec->dirty) {
        return;
    }
    uint32_t total = world->manifold_count + world->ended_event_count;
    if (total > ec->event_cap) {
        uint32_t                   new_cap = total > 64u ? total : 64u;
        SummaSpitflatContactEvent* next =
            (SummaSpitflatContactEvent*)summa_spitflat__realloc_array(ec->events, new_cap, sizeof(*next));
        if (!next) {
            ec->event_count = 0u;
            ec->dirty       = false;
            return;
        }
        ec->events    = next;
        ec->event_cap = new_cap;
    }
    uint32_t w = 0u;
    for (uint32_t i = 0u; i < world->manifold_count; i++) {
        const SummaSpitflat__ManifoldEntry* m = &world->manifolds[i];
        ec->events[w++]                       = (SummaSpitflatContactEvent){
            .type =
                (m->created_step_stamp == world->step_stamp) ? SUMMA_SPITFLAT_EVENT_BEGIN : SUMMA_SPITFLAT_EVENT_STAY,
            .body_a    = m->manifold.body_a,
            .body_b    = m->manifold.body_b,
            .normal    = m->manifold.normal,
            .point     = m->manifold.point_count > 0u ? m->manifold.points[0].point : (SummaSpitflatVec2){0.0, 0.0},
            .depth     = m->manifold.point_count > 0u ? m->manifold.points[0].depth : 0.0,
            .is_sensor = m->manifold.is_sensor,
        };
    }
    if (world->ended_event_count > 0u) {
        (void)summa_spitflat__copy_bytes(
            &ec->events[w], world->ended_events, world->ended_event_count, sizeof(SummaSpitflatContactEvent));
        w += world->ended_event_count;
    }
    ec->event_count = w;
    ec->dirty       = false;
}

inline static void summa_spitflat__process_broadphase_pair(SummaSpitflatWorld* world, uint32_t i1, uint32_t i2) {
    uint32_t                   ia = i1 < i2 ? i1 : i2;
    uint32_t                   ib = i1 < i2 ? i2 : i1;
    const SummaSpitflat__Body* a  = &world->bodies[ia];
    const SummaSpitflat__Body* b  = &world->bodies[ib];
    if (!summa_spitflat__pair_should_collide(world, a, b, ia, ib)) {
        return;
    }

    SummaSpitflatManifold mf;
    if (!summa_spitflat__collide_bodies(a,
                                        &world->body_shapes[ia],
                                        summa_spitflat__body_id(world, ia),
                                        b,
                                        &world->body_shapes[ib],
                                        summa_spitflat__body_id(world, ib),
                                        &mf)) {
        return;
    }

    if (!mf.is_sensor && (a->is_sleeping != 0u || b->is_sleeping != 0u)) {
        world->wake_dirty = true;
    }

    uint32_t cur_sub = world->substep_stamp;
    uint64_t key     = summa_spitflat__pair_key(ia, ib);
    uint32_t midx    = summa_spitflat__pair_map_find(world, key);

    SummaSpitflatVec2 new_la[SUMMA_SPITFLAT_MAX_MANIFOLD_POINTS] = {};
    SummaSpitflatVec2 new_lb[SUMMA_SPITFLAT_MAX_MANIFOLD_POINTS] = {};
    for (uint32_t c = 0u; c < mf.point_count; c++) {
        new_la[c] = summa_spitflat__xf_inv_point(a->xf, mf.points[c].point);
        new_lb[c] = summa_spitflat__xf_inv_point(b->xf, mf.points[c].point);
    }

    if (midx != SUMMA_SPITFLAT__NULL_IDX) {
        SummaSpitflat__ManifoldEntry* m = &world->manifolds[midx];
        if (m->touching != 0u) {
            double ndot = mf.normal.x * m->manifold.normal.x + mf.normal.y * m->manifold.normal.y;
            if (ndot > 0.85) {
                uint32_t pc                                       = mf.point_count;
                uint32_t pp                                       = m->manifold.point_count;
                bool     used[SUMMA_SPITFLAT_MAX_MANIFOLD_POINTS] = {};
                for (uint32_t c = 0u; c < pc; c++) {
                    uint32_t fid   = mf.points[c].feature_id;
                    int32_t  match = -1;
                    double   best  = 0.08;
                    for (uint32_t p = 0u; p < pp; p++) {
                        if (used[p] || fid != m->manifold.points[p].feature_id) {
                            continue;
                        }
                        double da2 = summa_spitflat_vec2_dist_sq(new_la[c], m->local_points_a[p]);
                        double db2 = summa_spitflat_vec2_dist_sq(new_lb[c], m->local_points_b[p]);
                        if (da2 + db2 < best) {
                            best  = da2 + db2;
                            match = (int32_t)p;
                        }
                    }
                    if (match < 0) {
                        double best_sp = 0.01;
                        for (uint32_t p = 0u; p < pp; p++) {
                            if (used[p]) {
                                continue;
                            }
                            double da2 = summa_spitflat_vec2_dist_sq(new_la[c], m->local_points_a[p]);
                            double db2 = summa_spitflat_vec2_dist_sq(new_lb[c], m->local_points_b[p]);
                            if (da2 + db2 < best_sp) {
                                best_sp = da2 + db2;
                                match   = (int32_t)p;
                            }
                        }
                    }
                    if (match >= 0) {
                        used[match]                  = true;
                        mf.points[c].normal_impulse  = m->manifold.points[match].normal_impulse;
                        mf.points[c].tangent_impulse = m->manifold.points[match].tangent_impulse;
                    }
                }
            }
        }
        m->manifold      = mf;
        m->touched_stamp = cur_sub;
        m->touching      = 1u;
        for (uint32_t c = 0u; c < mf.point_count; c++) {
            m->local_points_a[c] = new_la[c];
            m->local_points_b[c] = new_lb[c];
        }
        if (midx >= world->active_manifold_count) {
            (void)summa_spitflat__manifold_promote_to_active(world, midx);
        }
    } else {
        SummaSpitflat__ManifoldEntry entry = {
            .pair_key           = key,
            .idx_a              = ia,
            .idx_b              = ib,
            .touched_stamp      = cur_sub,
            .created_step_stamp = world->step_stamp,
            .touching           = 1u,
            .local_points_a     = {new_la[0], new_la[1]},
            .local_points_b     = {new_lb[0], new_lb[1]},
            .manifold           = mf,
        };
        (void)summa_spitflat__manifold_insert_active(world, &entry);
    }
}

static void summa_spitflat__sap_prepare(SummaSpitflatWorld* world) {
    if (world->sap_dirty) {
        uint32_t need = world->body_count + 1u;
        if (need > world->sap_cap) {
            uint32_t new_cap = world->sap_cap > 0u ? world->sap_cap * 2u : 64u;
            while (new_cap < need) {
                new_cap *= 2u;
            }
            SummaSpitflat__SapEntry* next =
                (SummaSpitflat__SapEntry*)summa_spitflat__realloc_array(world->sap_entries, new_cap, sizeof(*next));
            if (!next) {
                world->sap_count = 0u;
                return;
            }
            world->sap_entries = next;
            world->sap_cap     = new_cap;
        }
        SummaSpitflat__SapEntry* entries = world->sap_entries;
        uint32_t                 n       = 0u;
        for (uint32_t i = 0u; i < world->body_used; i++) {
            const SummaSpitflat__Body* b = &world->bodies[i];
            if (b->alive != 0u) {
                entries[n++] = (SummaSpitflat__SapEntry){
                    .min_x     = b->tight_aabb.min.x,
                    .max_x     = b->tight_aabb.max.x,
                    .min_y     = b->tight_aabb.min.y,
                    .max_y     = b->tight_aabb.max.y,
                    .body_idx  = i,
                    .is_active = b->is_active,
                };
            }
        }
        static const uint32_t gaps[8] = {701u, 301u, 132u, 57u, 23u, 10u, 4u, 1u};
        for (uint32_t g = 0u; g < 8u; g++) {
            uint32_t gap = gaps[g];
            for (uint32_t i = gap; i < n; i++) {
                SummaSpitflat__SapEntry tmp = entries[i];
                uint32_t                j   = i;
                while (j >= gap && entries[j - gap].min_x > tmp.min_x) {
                    entries[j] = entries[j - gap];
                    j -= gap;
                }
                entries[j] = tmp;
            }
        }
        world->sap_count = n;
        world->sap_dirty = false;
    } else {
        SummaSpitflat__SapEntry*   entries = world->sap_entries;
        const SummaSpitflat__Body* bodies  = world->bodies;
        uint32_t                   n       = world->sap_count;
        for (uint32_t i = 0u; i < n; i++) {
            uint32_t                   bi = entries[i].body_idx;
            const SummaSpitflat__Body* b  = &bodies[bi];
            entries[i].min_x              = b->tight_aabb.min.x;
            entries[i].max_x              = b->tight_aabb.max.x;
            entries[i].min_y              = b->tight_aabb.min.y;
            entries[i].max_y              = b->tight_aabb.max.y;
            entries[i].is_active          = b->is_active;
        }
        for (uint32_t i = 1u; i < n; i++) {
            if (entries[i].min_x < entries[i - 1u].min_x) {
                SummaSpitflat__SapEntry key = entries[i];
                uint32_t                j   = i;
                do {
                    entries[j] = entries[j - 1u];
                    j--;
                } while (j > 0u && key.min_x < entries[j - 1u].min_x);
                entries[j] = key;
            }
        }
    }
}

static bool summa_spitflat__broadphase_dense_grid(SummaSpitflatWorld* world) {
    uint32_t bcnt = world->body_count;
    if (bcnt < 16u) {
        return false;
    }
    if (bcnt > world->grid_body_cap) {
        uint32_t new_cap = world->grid_body_cap > 0u ? world->grid_body_cap * 2u : 64u;
        while (new_cap < bcnt) {
            new_cap *= 2u;
        }
        SummaSpitflat__GridItem* nr =
            (SummaSpitflat__GridItem*)summa_spitflat__realloc_array(world->grid_raw, new_cap, sizeof(*nr));
        SummaSpitflat__GridItem* ns =
            (SummaSpitflat__GridItem*)summa_spitflat__realloc_array(world->grid_sorted, new_cap, sizeof(*ns));
        uint32_t* nl = (uint32_t*)summa_spitflat__realloc_array(world->grid_large, new_cap, sizeof(*nl));
        if (nr) {
            world->grid_raw = nr;
        }
        if (ns) {
            world->grid_sorted = ns;
        }
        if (nl) {
            world->grid_large = nl;
        }
        if (!nr || !ns || !nl) {
            return false;
        }
        world->grid_body_cap = new_cap;
    }

    const SummaSpitflat__Body* bodies = world->bodies;
    double                     sum_d  = 0.0;
    uint32_t                   dyn_n  = world->awake_dyn_count;
    for (uint32_t k = 0u; k < dyn_n; k++) {
        SummaSpitflatAabb ab = bodies[world->active_bodies[k]].tight_aabb;
        double            dx = ab.max.x - ab.min.x;
        double            dy = ab.max.y - ab.min.y;
        sum_d += dx > dy ? dx : dy;
    }
    double cell = (dyn_n > 0u ? (sum_d / (double)dyn_n) : 1.0) * 1.35;
    if (cell < 0.05) {
        cell = 0.05;
    }
    double inv_cell = 1.0 / cell;

    SummaSpitflat__GridItem* raw    = world->grid_raw;
    uint32_t*                large  = world->grid_large;
    double                   gmin_x = DBL_MAX;
    double                   gmin_y = DBL_MAX;
    double                   gmax_x = -DBL_MAX;
    double                   gmax_y = -DBL_MAX;
    uint32_t                 nsmall = 0u;
    uint32_t                 nlarge = 0u;

    for (uint32_t i = 0u; i < world->body_used; i++) {
        const SummaSpitflat__Body* b = &bodies[i];
        if (b->alive == 0u) {
            continue;
        }
        SummaSpitflatAabb ab = b->tight_aabb;
        if ((ab.max.x - ab.min.x) > cell || (ab.max.y - ab.min.y) > cell) {
            large[nlarge++] = i;
        } else {
            double cx = 0.5 * (ab.min.x + ab.max.x);
            double cy = 0.5 * (ab.min.y + ab.max.y);
            if (cx < gmin_x) {
                gmin_x = cx;
            }
            if (cx > gmax_x) {
                gmax_x = cx;
            }
            if (cy < gmin_y) {
                gmin_y = cy;
            }
            if (cy > gmax_y) {
                gmax_y = cy;
            }
            float x0      = (float)ab.min.x;
            float x1      = (float)ab.max.x;
            float y0      = (float)ab.min.y;
            float y1      = (float)ab.max.y;
            raw[nsmall++] = (SummaSpitflat__GridItem){
                .min_x    = x0 - fabsf(x0) * 1e-6f - 1e-6f,
                .max_x    = x1 + fabsf(x1) * 1e-6f + 1e-6f,
                .min_y    = y0 - fabsf(y0) * 1e-6f - 1e-6f,
                .max_y    = y1 + fabsf(y1) * 1e-6f + 1e-6f,
                .body_idx = i,
                .cell_id  = b->is_active != 0u ? UINT32_C(0x80000000) : 0u,
            };
        }
    }

    if (nsmall < 16u || nlarge * 4u > nsmall) {
        return false;
    }
    double span_x = (gmax_x - gmin_x) * inv_cell;
    double span_y = (gmax_y - gmin_y) * inv_cell;
    if (!(span_x >= 0.0 && span_x <= 250.0 && span_y >= 0.0 && span_y <= 250.0)) {
        return false;
    }

    uint32_t cols   = (uint32_t)span_x + 3u;
    uint32_t rows   = (uint32_t)span_y + 2u;
    uint32_t ncells = cols * rows;
    if (ncells > 16384u) {
        return false;
    }

    if (ncells > world->grid_cell_cap) {
        uint32_t new_cap = world->grid_cell_cap > 0u ? world->grid_cell_cap * 2u : 256u;
        while (new_cap < ncells) {
            new_cap *= 2u;
        }
        uint32_t* nh = (uint32_t*)summa_spitflat__realloc_array(world->grid_head, new_cap, sizeof(*nh));
        uint32_t* no = (uint32_t*)summa_spitflat__realloc_array(world->grid_off, new_cap, sizeof(*no));
        if (nh) {
            world->grid_head = nh;
        }
        if (no) {
            world->grid_off = no;
        }
        if (!nh || !no) {
            return false;
        }
        world->grid_cell_cap = new_cap;
    }

    uint32_t* head = world->grid_head;
    uint32_t* off  = world->grid_off;
    memset(head, 0, (size_t)ncells * sizeof(uint32_t));

    for (uint32_t i = 0u; i < nsmall; i++) {
        SummaSpitflatAabb ab = bodies[raw[i].body_idx].tight_aabb;
        double            cx = 0.5 * (ab.min.x + ab.max.x);
        double            cy = 0.5 * (ab.min.y + ab.max.y);
        double            tx = (cx - gmin_x) * inv_cell;
        double            ty = (cy - gmin_y) * inv_cell;
        uint32_t          gx = (tx > 0.0 ? (uint32_t)tx : 0u) + 1u;
        uint32_t          gy = ty > 0.0 ? (uint32_t)ty : 0u;
        if (gx > cols - 2u) {
            gx = cols - 2u;
        }
        if (gy > rows - 2u) {
            gy = rows - 2u;
        }
        uint32_t cid = gy * cols + gx;
        raw[i].cell_id |= cid;
        head[cid]++;
    }

    uint32_t acc = 0u;
    for (uint32_t c = 0u; c < ncells; c++) {
        uint32_t cnt = head[c];
        head[c]      = acc;
        off[c]       = acc;
        acc += cnt;
    }

    SummaSpitflat__GridItem* sorted = world->grid_sorted;
    for (uint32_t i = 0u; i < nsmall; i++) {
        uint32_t cid       = raw[i].cell_id & UINT32_C(0x7FFFFFFF);
        sorted[off[cid]++] = raw[i];
    }

    for (uint32_t i = 0u; i < nsmall; i++) {
        const SummaSpitflat__GridItem* restrict a = &sorted[i];
        float    mxi                              = a->min_x;
        float    Mxi                              = a->max_x;
        float    myi                              = a->min_y;
        float    Myi                              = a->max_y;
        uint32_t bi                               = a->body_idx;
        uint32_t cid                              = a->cell_id & UINT32_C(0x7FFFFFFF);
        uint32_t ai                               = a->cell_id & UINT32_C(0x80000000);

        uint32_t end1 = off[cid + 1u];
        for (uint32_t j = i + 1u; j < end1; j++) {
            const SummaSpitflat__GridItem* restrict b = &sorted[j];
            if ((ai | (b->cell_id & UINT32_C(0x80000000))) == 0u) {
                continue;
            }
            if (mxi <= b->max_x && Mxi >= b->min_x && myi <= b->max_y && Myi >= b->min_y) {
                summa_spitflat__process_broadphase_pair(world, bi, b->body_idx);
            }
        }

        uint32_t start2 = head[cid + cols - 1u];
        uint32_t end2   = off[cid + cols + 1u];
        for (uint32_t j = start2; j < end2; j++) {
            const SummaSpitflat__GridItem* restrict b = &sorted[j];
            if ((ai | (b->cell_id & UINT32_C(0x80000000))) == 0u) {
                continue;
            }
            if (mxi <= b->max_x && Mxi >= b->min_x && myi <= b->max_y && Myi >= b->min_y) {
                summa_spitflat__process_broadphase_pair(world, bi, b->body_idx);
            }
        }
    }

    for (uint32_t li = 0u; li < nlarge; li++) {
        uint32_t                   idx_l  = large[li];
        const SummaSpitflat__Body* bl     = &bodies[idx_l];
        SummaSpitflatAabb          al     = bl->tight_aabb;
        uint32_t                   al_act = bl->is_active != 0u ? UINT32_C(0x80000000) : 0u;
        for (uint32_t j = li + 1u; j < nlarge; j++) {
            uint32_t                   idx_l2 = large[j];
            const SummaSpitflat__Body* bl2    = &bodies[idx_l2];
            if (al_act == 0u && bl2->is_active == 0u) {
                continue;
            }
            if (summa_spitflat__aabb_overlaps(al, bl2->tight_aabb)) {
                summa_spitflat__process_broadphase_pair(world, idx_l, idx_l2);
            }
        }
        float x0  = (float)al.min.x;
        float x1  = (float)al.max.x;
        float y0  = (float)al.min.y;
        float y1  = (float)al.max.y;
        float mxl = x0 - fabsf(x0) * 1e-6f - 1e-6f;
        float Mxl = x1 + fabsf(x1) * 1e-6f + 1e-6f;
        float myl = y0 - fabsf(y0) * 1e-6f - 1e-6f;
        float Myl = y1 + fabsf(y1) * 1e-6f + 1e-6f;
        for (uint32_t i = 0u; i < nsmall; i++) {
            const SummaSpitflat__GridItem* restrict s = &sorted[i];
            if ((al_act | (s->cell_id & UINT32_C(0x80000000))) == 0u) {
                continue;
            }
            if (mxl <= s->max_x && Mxl >= s->min_x && myl <= s->max_y && Myl >= s->min_y) {
                summa_spitflat__process_broadphase_pair(world, idx_l, s->body_idx);
            }
        }
    }

    return true;
}

/* ── 2D Swept Continuous Collision Detection (TOI / CCD) ─────────────────── */

typedef struct {
    SummaSpitflatVec2 v;
    SummaSpitflatVec2 a;
    SummaSpitflatVec2 b;
} SummaSpitflat__MinkPt;

static SummaSpitflatVec2 summa_spitflat__shape_support(const SummaSpitflatShape* shape,
                                                       SummaSpitflatTransform    xf,
                                                       SummaSpitflatVec2         world_dir) {
    switch (shape->type) {
    case SUMMA_SPITFLAT_SHAPE_CIRCLE: {
        SummaSpitflatVec2 c = summa_spitflat__xf_point(xf, shape->data.circle.center);
        double            l = sqrt(world_dir.x * world_dir.x + world_dir.y * world_dir.y);
        if (l > 1e-12) {
            double s = shape->data.circle.radius / l;
            return (SummaSpitflatVec2){.x = c.x + world_dir.x * s, .y = c.y + world_dir.y * s};
        }
        return (SummaSpitflatVec2){.x = c.x + shape->data.circle.radius, .y = c.y};
    }
    case SUMMA_SPITFLAT_SHAPE_CAPSULE: {
        SummaSpitflatVec2 p1 = summa_spitflat__xf_point(xf, shape->data.capsule.p1);
        SummaSpitflatVec2 p2 = summa_spitflat__xf_point(xf, shape->data.capsule.p2);
        double            d1 = p1.x * world_dir.x + p1.y * world_dir.y;
        double            d2 = p2.x * world_dir.x + p2.y * world_dir.y;
        SummaSpitflatVec2 ep = d1 >= d2 ? p1 : p2;
        double            l  = sqrt(world_dir.x * world_dir.x + world_dir.y * world_dir.y);
        if (l > 1e-12) {
            double s = shape->data.capsule.radius / l;
            return (SummaSpitflatVec2){.x = ep.x + world_dir.x * s, .y = ep.y + world_dir.y * s};
        }
        return (SummaSpitflatVec2){.x = ep.x + shape->data.capsule.radius, .y = ep.y};
    }
    case SUMMA_SPITFLAT_SHAPE_SEGMENT: {
        SummaSpitflatVec2 p1 = summa_spitflat__xf_point(xf, shape->data.segment.p1);
        SummaSpitflatVec2 p2 = summa_spitflat__xf_point(xf, shape->data.segment.p2);
        double            d1 = p1.x * world_dir.x + p1.y * world_dir.y;
        double            d2 = p2.x * world_dir.x + p2.y * world_dir.y;
        return d1 >= d2 ? p1 : p2;
    }
    case SUMMA_SPITFLAT_SHAPE_BOX:
    case SUMMA_SPITFLAT_SHAPE_POLYGON: {
        const SummaSpitflatPolygon* poly = &shape->data.polygon;
        if (poly->count == 0u) {
            return xf.p;
        }
        SummaSpitflatVec2 ld     = summa_spitflat__rot_inv_vec(xf.q, world_dir);
        uint32_t          best_i = 0u;
        double            best_d = poly->vertices[0].x * ld.x + poly->vertices[0].y * ld.y;
        for (uint32_t i = 1u; i < poly->count; i++) {
            double d = poly->vertices[i].x * ld.x + poly->vertices[i].y * ld.y;
            if (d > best_d) {
                best_d = d;
                best_i = i;
            }
        }
        return summa_spitflat__xf_point(xf, poly->vertices[best_i]);
    }
    }
    return xf.p;
}

static SummaSpitflat__MinkPt summa_spitflat__mink_support(const SummaSpitflatShape* sa,
                                                          SummaSpitflatTransform    xfa,
                                                          const SummaSpitflatShape* sb,
                                                          SummaSpitflatTransform    xfb,
                                                          SummaSpitflatVec2         dir) {
    SummaSpitflatVec2 a = summa_spitflat__shape_support(sa, xfa, dir);
    SummaSpitflatVec2 b = summa_spitflat__shape_support(sb, xfb, (SummaSpitflatVec2){.x = -dir.x, .y = -dir.y});
    return (SummaSpitflat__MinkPt){
        .v = {.x = a.x - b.x, .y = a.y - b.y},
        .a = a,
        .b = b,
    };
}

/* Returns true if shapes are separated (dist > 0), with unit normal pointing A -> B. */
static bool summa_spitflat__gjk_distance(const SummaSpitflatShape* sa,
                                         SummaSpitflatTransform    xfa,
                                         const SummaSpitflatShape* sb,
                                         SummaSpitflatTransform    xfb,
                                         double*                   out_dist,
                                         SummaSpitflatVec2*        out_normal,
                                         SummaSpitflatVec2*        out_pa,
                                         SummaSpitflatVec2*        out_pb) {
    if (sa->type == SUMMA_SPITFLAT_SHAPE_CIRCLE && sb->type == SUMMA_SPITFLAT_SHAPE_CIRCLE) {
        SummaSpitflatVec2 ca   = summa_spitflat__xf_point(xfa, sa->data.circle.center);
        SummaSpitflatVec2 cb   = summa_spitflat__xf_point(xfb, sb->data.circle.center);
        double            dx   = cb.x - ca.x;
        double            dy   = cb.y - ca.y;
        double            rsum = sa->data.circle.radius + sb->data.circle.radius;
        double            d2   = dx * dx + dy * dy;
        if (d2 <= rsum * rsum) {
            *out_dist = 0.0;
            return false;
        }
        double len  = sqrt(d2);
        double nx   = dx / len;
        double ny   = dy / len;
        *out_dist   = len - rsum;
        *out_normal = (SummaSpitflatVec2){.x = nx, .y = ny};
        *out_pa =
            (SummaSpitflatVec2){.x = ca.x + sa->data.circle.radius * nx, .y = ca.y + sa->data.circle.radius * ny};
        *out_pb =
            (SummaSpitflatVec2){.x = cb.x - sb->data.circle.radius * nx, .y = cb.y - sb->data.circle.radius * ny};
        return true;
    }

    SummaSpitflatVec2 dir = {.x = xfa.p.x - xfb.p.x, .y = xfa.p.y - xfb.p.y};
    if (dir.x * dir.x + dir.y * dir.y <= 1e-18) {
        dir = (SummaSpitflatVec2){.x = 1.0, .y = 0.0};
    }

    SummaSpitflat__MinkPt pts[3];
    double                w[3]  = {1.0, 0.0, 0.0};
    uint32_t              count = 1u;
    pts[0] = summa_spitflat__mink_support(sa, xfa, sb, xfb, (SummaSpitflatVec2){.x = -dir.x, .y = -dir.y});

    for (uint32_t iter = 0u; iter < 24u; iter++) {
        SummaSpitflatVec2 v  = {0.0, 0.0};
        SummaSpitflatVec2 pa = {0.0, 0.0};
        SummaSpitflatVec2 pb = {0.0, 0.0};
        for (uint32_t k = 0u; k < count; k++) {
            v.x += pts[k].v.x * w[k];
            v.y += pts[k].v.y * w[k];
            pa.x += pts[k].a.x * w[k];
            pa.y += pts[k].a.y * w[k];
            pb.x += pts[k].b.x * w[k];
            pb.y += pts[k].b.y * w[k];
        }
        double v2 = v.x * v.x + v.y * v.y;
        if (v2 <= 1e-14) {
            *out_dist = 0.0;
            return false;
        }

        SummaSpitflat__MinkPt sup =
            summa_spitflat__mink_support(sa, xfa, sb, xfb, (SummaSpitflatVec2){.x = -v.x, .y = -v.y});
        bool dup = false;
        for (uint32_t k = 0u; k < count; k++) {
            double dx = sup.v.x - pts[k].v.x;
            double dy = sup.v.y - pts[k].v.y;
            if (dx * dx + dy * dy <= 1e-14) {
                dup = true;
                break;
            }
        }
        double sv = v.x * sup.v.x + v.y * sup.v.y;
        if (dup || (v2 - sv) <= 1e-9 * (v2 > 1.0 ? v2 : 1.0)) {
            double dist = sqrt(v2);
            *out_dist   = dist;
            *out_normal = (SummaSpitflatVec2){.x = -v.x / dist, .y = -v.y / dist};
            *out_pa     = pa;
            *out_pb     = pb;
            return true;
        }

        pts[count++] = sup;

        if (count == 2u) {
            double abx = pts[1].v.x - pts[0].v.x;
            double aby = pts[1].v.y - pts[0].v.y;
            double d2  = abx * abx + aby * aby;
            if (d2 <= 1e-18) {
                count = 1u;
                w[0]  = 1.0;
            } else {
                double t = -(pts[0].v.x * abx + pts[0].v.y * aby) / d2;
                if (t <= 0.0) {
                    count = 1u;
                    w[0]  = 1.0;
                } else if (t >= 1.0) {
                    pts[0] = pts[1];
                    count  = 1u;
                    w[0]   = 1.0;
                } else {
                    w[0] = 1.0 - t;
                    w[1] = t;
                }
            }
        } else if (count == 3u) {
            SummaSpitflat__MinkPt a   = pts[0];
            SummaSpitflat__MinkPt b   = pts[1];
            SummaSpitflat__MinkPt c   = pts[2];
            double                abx = b.v.x - a.v.x, aby = b.v.y - a.v.y;
            double                acx = c.v.x - a.v.x, acy = c.v.y - a.v.y;
            double                apx = -a.v.x, apy = -a.v.y;
            double                d1 = abx * apx + aby * apy;
            double                d2 = acx * apx + acy * apy;
            if (d1 <= 0.0 && d2 <= 0.0) {
                pts[0] = a;
                w[0]   = 1.0;
                count  = 1u;
                continue;
            }
            double bpx = -b.v.x, bpy = -b.v.y;
            double d3 = abx * bpx + aby * bpy;
            double d4 = acx * bpx + acy * bpy;
            if (d3 >= 0.0 && d4 <= d3) {
                pts[0] = b;
                w[0]   = 1.0;
                count  = 1u;
                continue;
            }
            double vc = d1 * d4 - d3 * d2;
            if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) {
                double denom = d1 - d3;
                double t     = fabs(denom) > 1e-18 ? d1 / denom : 0.0;
                pts[0]       = a;
                pts[1]       = b;
                w[0]         = 1.0 - t;
                w[1]         = t;
                count        = 2u;
                continue;
            }
            double cpx = -c.v.x, cpy = -c.v.y;
            double d5 = abx * cpx + aby * cpy;
            double d6 = acx * cpx + acy * cpy;
            if (d6 >= 0.0 && d5 <= d6) {
                pts[0] = c;
                w[0]   = 1.0;
                count  = 1u;
                continue;
            }
            double vb = d5 * d2 - d1 * d6;
            if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) {
                double denom = d2 - d6;
                double t     = fabs(denom) > 1e-18 ? d2 / denom : 0.0;
                pts[0]       = a;
                pts[1]       = c;
                w[0]         = 1.0 - t;
                w[1]         = t;
                count        = 2u;
                continue;
            }
            double va = d3 * d6 - d5 * d4;
            if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0) {
                double denom = (d4 - d3) + (d5 - d6);
                double t     = fabs(denom) > 1e-18 ? (d4 - d3) / denom : 0.0;
                pts[0]       = b;
                pts[1]       = c;
                w[0]         = 1.0 - t;
                w[1]         = t;
                count        = 2u;
                continue;
            }
            /* Guard collinear/degenerate 2D triangle against rounding into false overlap. */
            if (fabs(abx * acy - aby * acx) <= 1e-12) {
                SummaSpitflat__MinkPt edges[3][2] = {{a, b}, {a, c}, {b, c}};
                double                best_d2     = DBL_MAX;
                uint32_t              best_cnt    = 1u;
                SummaSpitflat__MinkPt best_p[2]   = {a, a};
                double                best_w[2]   = {1.0, 0.0};
                for (uint32_t e = 0u; e < 3u; e++) {
                    double dx = edges[e][1].v.x - edges[e][0].v.x;
                    double dy = edges[e][1].v.y - edges[e][0].v.y;
                    double l2 = dx * dx + dy * dy;
                    double t  = 0.0;
                    if (l2 > 1e-18) {
                        t = -(edges[e][0].v.x * dx + edges[e][0].v.y * dy) / l2;
                        if (t < 0.0) {
                            t = 0.0;
                        } else if (t > 1.0) {
                            t = 1.0;
                        }
                    }
                    double qx = edges[e][0].v.x + dx * t;
                    double qy = edges[e][0].v.y + dy * t;
                    double d2 = qx * qx + qy * qy;
                    if (d2 < best_d2) {
                        best_d2 = d2;
                        if (t <= 0.0) {
                            best_p[0] = edges[e][0];
                            best_w[0] = 1.0;
                            best_cnt  = 1u;
                        } else if (t >= 1.0) {
                            best_p[0] = edges[e][1];
                            best_w[0] = 1.0;
                            best_cnt  = 1u;
                        } else {
                            best_p[0] = edges[e][0];
                            best_p[1] = edges[e][1];
                            best_w[0] = 1.0 - t;
                            best_w[1] = t;
                            best_cnt  = 2u;
                        }
                    }
                }
                if (best_d2 <= 1e-14) {
                    *out_dist = 0.0;
                    return false;
                }
                pts[0] = best_p[0];
                pts[1] = best_p[1];
                w[0]   = best_w[0];
                w[1]   = best_w[1];
                count  = best_cnt;
                continue;
            }
            /* Origin lies inside 2D triangle -> shapes overlap! */
            *out_dist = 0.0;
            return false;
        }
    }

    SummaSpitflatVec2 v  = {0.0, 0.0};
    SummaSpitflatVec2 pa = {0.0, 0.0};
    SummaSpitflatVec2 pb = {0.0, 0.0};
    for (uint32_t k = 0u; k < count; k++) {
        v.x += pts[k].v.x * w[k];
        v.y += pts[k].v.y * w[k];
        pa.x += pts[k].a.x * w[k];
        pa.y += pts[k].a.y * w[k];
        pb.x += pts[k].b.x * w[k];
        pb.y += pts[k].b.y * w[k];
    }
    double v2 = v.x * v.x + v.y * v.y;
    if (v2 <= 1e-14) {
        *out_dist = 0.0;
        return false;
    }
    double dist = sqrt(v2);
    *out_dist   = dist;
    *out_normal = (SummaSpitflatVec2){.x = -v.x / dist, .y = -v.y / dist};
    *out_pa     = pa;
    *out_pb     = pb;
    return true;
}

static SummaSpitflatTransform summa_spitflat__sweep_eval_xf(
    const SummaSpitflat__Body* b, SummaSpitflatVec2 wc0, double ang0, SummaSpitflatVec2 disp, double dang, double t) {
    double           ang = ang0 + dang * t;
    SummaSpitflatRot q   = summa_spitflat_rot_from_angle(ang);
    double           wcx = wc0.x + disp.x * t;
    double           wcy = wc0.y + disp.y * t;
    return (SummaSpitflatTransform){
        .p =
            {
                .x = wcx - (q.c * b->local_center.x - q.s * b->local_center.y),
                .y = wcy - (q.s * b->local_center.x + q.c * b->local_center.y),
            },
        .q = q,
    };
}

static bool summa_spitflat__sweep_toi_pair(const SummaSpitflat__Body* a,
                                           const SummaSpitflatShape*  sa,
                                           SummaSpitflatVec2          wca0,
                                           double                     anga0,
                                           SummaSpitflatVec2          disp_a,
                                           double                     dang_a,
                                           const SummaSpitflat__Body* b,
                                           const SummaSpitflatShape*  sb,
                                           SummaSpitflatVec2          wcb0,
                                           double                     angb0,
                                           SummaSpitflatVec2          disp_b,
                                           double                     dang_b,
                                           double*                    out_toi,
                                           SummaSpitflatVec2*         out_normal,
                                           SummaSpitflatVec2*         out_pa,
                                           SummaSpitflatVec2*         out_pb) {
    SummaSpitflatVec2 rel_d   = {.x = disp_a.x - disp_b.x, .y = disp_a.y - disp_b.y};
    double            ang_bnd = fabs(dang_a) * a->bounding_radius + fabs(dang_b) * b->bounding_radius;
    double min_ir = (b->inner_radius > 1e-6) ? (a->inner_radius < b->inner_radius ? a->inner_radius : b->inner_radius)
                                             : a->inner_radius;
    double target = 0.1 * min_ir;
    if (target > 0.002) {
        target = 0.002;
    }
    if (target < 1e-4) {
        target = 1e-4;
    }

    double            t       = 0.0;
    double            t_prev  = 0.0;
    SummaSpitflatVec2 last_n  = {0.0, 1.0};
    SummaSpitflatVec2 last_pa = wca0;
    SummaSpitflatVec2 last_pb = wcb0;

    for (uint32_t iter = 0u; iter < 24u; iter++) {
        SummaSpitflatTransform xfa  = summa_spitflat__sweep_eval_xf(a, wca0, anga0, disp_a, dang_a, t);
        SummaSpitflatTransform xfb  = summa_spitflat__sweep_eval_xf(b, wcb0, angb0, disp_b, dang_b, t);
        double                 dist = 0.0;
        SummaSpitflatVec2      n = {}, pa = {}, pb = {};
        bool                   sep = summa_spitflat__gjk_distance(sa, xfa, sb, xfb, &dist, &n, &pa, &pb);
        if (!sep) {
            if (iter == 0u) {
                return false;
            }
            double lo = t_prev;
            double hi = t;
            for (uint32_t bi = 0u; bi < 8u; bi++) {
                double                 mid = 0.5 * (lo + hi);
                SummaSpitflatTransform ma  = summa_spitflat__sweep_eval_xf(a, wca0, anga0, disp_a, dang_a, mid);
                SummaSpitflatTransform mb  = summa_spitflat__sweep_eval_xf(b, wcb0, angb0, disp_b, dang_b, mid);
                double                 md  = 0.0;
                SummaSpitflatVec2      mn = {}, mpa = {}, mpb = {};
                if (summa_spitflat__gjk_distance(sa, ma, sb, mb, &md, &mn, &mpa, &mpb)) {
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
            double v_app = rel_d.x * n.x + rel_d.y * n.y + ang_bnd;
            if (iter == 0u && v_app <= 1e-6) {
                return false;
            }
            *out_toi    = t;
            *out_normal = n;
            *out_pa     = pa;
            *out_pb     = pb;
            return true;
        }
        double v_close = rel_d.x * n.x + rel_d.y * n.y + ang_bnd;
        if (v_close <= 1e-6) {
            return false;
        }
        t_prev      = t;
        double step = (dist - 0.5 * target) / v_close;
        if (step < 1e-4) {
            step = 1e-4;
        }
        t += step;
        if (t > 1.0) {
            return false;
        }
    }
    return false;
}

static void summa_spitflat__ccd_advance_body(SummaSpitflatWorld* world, uint32_t idx_a, double sub_dt) {
    SummaSpitflat__Body*      a      = &world->bodies[idx_a];
    const SummaSpitflatShape* sa     = &world->body_shapes[idx_a];
    double                    rem_dt = sub_dt;

    for (uint32_t bounce = 0u; bounce < 3u && rem_dt > 1e-6; bounce++) {
        SummaSpitflatVec2 disp_a = {.x = a->linear_velocity.x * rem_dt, .y = a->linear_velocity.y * rem_dt};
        double            dang_a = a->angular_velocity * rem_dt;
        double            d2     = disp_a.x * disp_a.x + disp_a.y * disp_a.y;
        if (d2 <= 1e-16) {
            if (fabs(dang_a) > 1e-12) {
                a->angle += dang_a;
                a->xf.q   = summa_spitflat_rot_from_angle(a->angle);
                a->xf.p.x = a->world_center.x - (a->xf.q.c * a->local_center.x - a->xf.q.s * a->local_center.y);
                a->xf.p.y = a->world_center.y - (a->xf.q.s * a->local_center.x + a->xf.q.c * a->local_center.y);
            }
            break;
        }

        SummaSpitflatVec2      wca0  = a->world_center;
        double                 anga0 = a->angle;
        SummaSpitflatTransform xf_a1 = summa_spitflat__sweep_eval_xf(a, wca0, anga0, disp_a, dang_a, 1.0);
        SummaSpitflatAabb      ab0   = summa_spitflat_shape_compute_aabb(sa, a->xf);
        SummaSpitflatAabb      ab1   = summa_spitflat_shape_compute_aabb(sa, xf_a1);
        double                 pad   = fabs(dang_a) > 1e-6 ? (a->bounding_radius + 0.02) : 0.02;
        SummaSpitflatAabb      swept = summa_spitflat_aabb_expand(summa_spitflat_aabb_union(ab0, ab1), pad);

        double            best_toi = 2.0;
        uint32_t          best_idx = SUMMA_SPITFLAT__NULL_IDX;
        SummaSpitflatVec2 best_n = {}, best_pa = {}, best_pb = {};

        for (uint32_t bi = 0u; bi < world->body_used; bi++) {
            if (bi == idx_a) {
                continue;
            }
            const SummaSpitflat__Body* ob = &world->bodies[bi];
            if (ob->alive == 0u || ob->is_sensor != 0u) {
                continue;
            }
            if (!summa_spitflat__pair_should_collide(world, a, ob, idx_a, bi)) {
                continue;
            }
            SummaSpitflatVec2 disp_b = {0.0, 0.0};
            double            dang_b = 0.0;
            if (ob->type == SUMMA_SPITFLAT_BODY_DYNAMIC && ob->is_sleeping == 0u && ob->ccd_handled == 0u) {
                disp_b.x = ob->linear_velocity.x * rem_dt;
                disp_b.y = ob->linear_velocity.y * rem_dt;
                dang_b   = ob->angular_velocity * rem_dt;
            } else if (ob->type == SUMMA_SPITFLAT_BODY_KINEMATIC) {
                disp_b.x = ob->linear_velocity.x * rem_dt;
                disp_b.y = ob->linear_velocity.y * rem_dt;
                dang_b   = ob->angular_velocity * rem_dt;
            }
            SummaSpitflatAabb ob_ab = ob->tight_aabb;
            if (disp_b.x * disp_b.x + disp_b.y * disp_b.y > 1e-14) {
                SummaSpitflatAabb ob_end = {
                    .min = {.x = ob_ab.min.x + disp_b.x, .y = ob_ab.min.y + disp_b.y},
                    .max = {.x = ob_ab.max.x + disp_b.x, .y = ob_ab.max.y + disp_b.y},
                };
                ob_ab = summa_spitflat_aabb_union(ob_ab, ob_end);
            }
            if (!summa_spitflat__aabb_overlaps(swept, ob_ab)) {
                continue;
            }
            double            toi = 0.0;
            SummaSpitflatVec2 n = {}, pa = {}, pb = {};
            if (summa_spitflat__sweep_toi_pair(a,
                                               sa,
                                               wca0,
                                               anga0,
                                               disp_a,
                                               dang_a,
                                               ob,
                                               &world->body_shapes[bi],
                                               ob->world_center,
                                               ob->angle,
                                               disp_b,
                                               dang_b,
                                               &toi,
                                               &n,
                                               &pa,
                                               &pb) &&
                toi < best_toi) {
                best_toi = toi;
                best_idx = bi;
                best_n   = n;
                best_pa  = pa;
                best_pb  = pb;
            }
        }

        if (best_idx == SUMMA_SPITFLAT__NULL_IDX || best_toi > 1.0) {
            a->world_center.x += disp_a.x;
            a->world_center.y += disp_a.y;
            if (dang_a != 0.0) {
                a->angle += dang_a;
                a->xf.q = summa_spitflat_rot_from_angle(a->angle);
            }
            a->xf.p.x = a->world_center.x - (a->xf.q.c * a->local_center.x - a->xf.q.s * a->local_center.y);
            a->xf.p.y = a->world_center.y - (a->xf.q.s * a->local_center.x + a->xf.q.c * a->local_center.y);
            break;
        }

        double dt_hit = best_toi * rem_dt;
        a->world_center.x += a->linear_velocity.x * dt_hit;
        a->world_center.y += a->linear_velocity.y * dt_hit;
        if (a->angular_velocity != 0.0 && dt_hit > 0.0) {
            a->angle += a->angular_velocity * dt_hit;
            a->xf.q = summa_spitflat_rot_from_angle(a->angle);
        }
        a->xf.p.x = a->world_center.x - (a->xf.q.c * a->local_center.x - a->xf.q.s * a->local_center.y);
        a->xf.p.y = a->world_center.y - (a->xf.q.s * a->local_center.x + a->xf.q.c * a->local_center.y);

        /* Resolve 2D impact impulse (restitution + Coulomb friction). */
        SummaSpitflat__Body* ob    = &world->bodies[best_idx];
        bool                 b_dyn = (ob->type == SUMMA_SPITFLAT_BODY_DYNAMIC);
        if (b_dyn && ob->is_sleeping != 0u) {
            summa_spitflat__body_wake_idx(world, best_idx);
        }
        double mid_x = 0.5 * (best_pa.x + best_pb.x);
        double mid_y = 0.5 * (best_pa.y + best_pb.y);
        double rax   = mid_x - a->world_center.x;
        double ray   = mid_y - a->world_center.y;
        double rbx   = mid_x - ob->world_center.x;
        double rby   = mid_y - ob->world_center.y;
        double nx    = best_n.x;
        double ny    = best_n.y;
        double tx    = ny;
        double ty    = -nx;
        double rna   = rax * ny - ray * nx;
        double rnb   = rbx * ny - rby * nx;
        double rta   = rax * ty - ray * tx;
        double rtb   = rbx * ty - rby * tx;

        double mA = a->inv_mass;
        double iA = a->inv_inertia;
        double mB = b_dyn ? ob->inv_mass : 0.0;
        double iB = b_dyn ? ob->inv_inertia : 0.0;

        double vn = (ob->linear_velocity.x - a->linear_velocity.x) * nx +
                    (ob->linear_velocity.y - a->linear_velocity.y) * ny + ob->angular_velocity * rnb -
                    a->angular_velocity * rna;
        if (vn < 0.0) {
            double kn   = mA + mB + iA * rna * rna + iB * rnb * rnb;
            double rest = a->restitution > ob->restitution ? a->restitution : ob->restitution;
            double e    = vn < -world->config.restitution_thresh ? rest : 0.0;
            double jn   = kn > 1e-18 ? (-(1.0 + e) * vn / kn) : 0.0;
            if (jn > 0.0) {
                a->linear_velocity.x -= mA * nx * jn;
                a->linear_velocity.y -= mA * ny * jn;
                a->angular_velocity -= iA * rna * jn;
                if (b_dyn) {
                    ob->linear_velocity.x += mB * nx * jn;
                    ob->linear_velocity.y += mB * ny * jn;
                    ob->angular_velocity += iB * rnb * jn;
                }

                double vt   = (ob->linear_velocity.x - a->linear_velocity.x) * tx +
                              (ob->linear_velocity.y - a->linear_velocity.y) * ty + ob->angular_velocity * rtb -
                              a->angular_velocity * rta;
                double kt   = mA + mB + iA * rta * rta + iB * rtb * rtb;
                double fric = sqrt(a->friction * ob->friction);
                double jt   = kt > 1e-18 ? summa_spitflat__clamp(-vt / kt, -fric * jn, fric * jn) : 0.0;
                a->linear_velocity.x -= mA * tx * jt;
                a->linear_velocity.y -= mA * ty * jt;
                a->angular_velocity -= iA * rta * jt;
                if (b_dyn) {
                    ob->linear_velocity.x += mB * tx * jt;
                    ob->linear_velocity.y += mB * ty * jt;
                    ob->angular_velocity += iB * rtb * jt;
                }
            }
        }
        world->solver_vels[idx_a] = (SummaSpitflat__SolverVel){
            .vx = (float)a->linear_velocity.x, .vy = (float)a->linear_velocity.y, .w = (float)a->angular_velocity};
        if (b_dyn) {
            world->solver_vels[best_idx] = (SummaSpitflat__SolverVel){.vx = (float)ob->linear_velocity.x,
                                                                      .vy = (float)ob->linear_velocity.y,
                                                                      .w  = (float)ob->angular_velocity};
        }

        rem_dt *= (1.0 - best_toi);
        if (best_toi < 1e-4) {
            break;
        }
    }
}

static void summa_spitflat__step_substep(SummaSpitflatWorld* world, double sub_dt, bool is_last_substep) {
    if (world->active_bodies_dirty) {
        summa_spitflat__refresh_active_bodies(world);
    }
    if (world->partition_dirty) {
        summa_spitflat__manifold_repartition(world);
    }

    world->substep_stamp++;
    if (world->substep_stamp == 0u) {
        world->substep_stamp = 1u;
        for (uint32_t i = 0u; i < world->manifold_count; i++) {
            world->manifolds[i].touched_stamp = 0u;
        }
    }

    /* 1 & 2. Hybrid dense 2D grid / 1D SAP (dense/active) or SAH BVH (sparse/sleeping) broadphase + narrowphase. */
    bool use_sap = (world->active_body_count >= 16u && world->active_body_count * 6u >= world->body_count);
    if (world->active_body_count > 0u) {
        if (use_sap) {
            if (summa_spitflat__broadphase_dense_grid(world)) {
                world->sap_dirty = true;
            } else {
                summa_spitflat__sap_prepare(world);
                const SummaSpitflat__SapEntry* entries = world->sap_entries;
                uint32_t                       n       = world->sap_count;
                for (uint32_t i = 0u; i < n; i++) {
                    double   max_xi = entries[i].max_x;
                    double   min_yi = entries[i].min_y;
                    double   max_yi = entries[i].max_y;
                    uint32_t idx_i  = entries[i].body_idx;
                    if (entries[i].is_active != 0u) {
                        for (uint32_t j = i + 1u; j < n && entries[j].min_x <= max_xi; j++) {
                            if (entries[j].min_y > max_yi || entries[j].max_y < min_yi) {
                                continue;
                            }
                            summa_spitflat__process_broadphase_pair(world, idx_i, entries[j].body_idx);
                        }
                    } else {
                        for (uint32_t j = i + 1u; j < n && entries[j].min_x <= max_xi; j++) {
                            if (entries[j].is_active == 0u || entries[j].min_y > max_yi || entries[j].max_y < min_yi) {
                                continue;
                            }
                            summa_spitflat__process_broadphase_pair(world, idx_i, entries[j].body_idx);
                        }
                    }
                }
            }
        } else {
            world->sap_dirty = true;
            if (world->bvh->dirty) {
                summa_spitflat__bvh_rebuild(world->bvh, world);
            }
            uint32_t bvh_root = world->bvh->root;
            if (bvh_root != SUMMA_SPITFLAT__NULL_IDX &&
                summa_spitflat__ensure_bvh_stack(world, SUMMA_SPITFLAT__STACK_CAP)) {
                const SummaSpitflat__BvhNode* nodes      = world->bvh->nodes;
                const uint32_t*               act_bodies = world->active_bodies;
                uint32_t                      act_count  = world->active_body_count;

                for (uint32_t k = 0u; k < act_count; k++) {
                    uint32_t          self_idx   = act_bodies[k];
                    SummaSpitflatAabb self_tight = world->bodies[self_idx].tight_aabb;
                    uint32_t          sp         = 0u;
                    world->bvh_stack[sp++]       = bvh_root;

                    while (sp > 0u) {
                        uint32_t                      nid  = world->bvh_stack[--sp];
                        const SummaSpitflat__BvhNode* node = &nodes[nid];
                        if (!summa_spitflat__aabb_overlaps(node->aabb, self_tight)) {
                            continue;
                        }
                        if (node->child1 == SUMMA_SPITFLAT__NULL_IDX) {
                            uint32_t other_idx = node->body_index;
                            if (other_idx == self_idx) {
                                continue;
                            }
                            const SummaSpitflat__Body* other = &world->bodies[other_idx];
                            if ((other->is_active != 0u && self_idx >= other_idx) || other->alive == 0u) {
                                continue;
                            }
                            if (!summa_spitflat__aabb_overlaps(self_tight, other->tight_aabb)) {
                                continue;
                            }
                            summa_spitflat__process_broadphase_pair(world, self_idx, other_idx);
                        } else {
                            if (sp + 2u > world->bvh_stack_cap) {
                                if (!summa_spitflat__ensure_bvh_stack(world, sp + 2u)) {
                                    break;
                                }
                            }
                            world->bvh_stack[sp++] = node->child1;
                            world->bvh_stack[sp++] = node->child2;
                        }
                    }
                }
            }
        }
    }

    /* 3. Prune untouched active manifolds & record END events on final substep. */
    uint32_t mi = 0u;
    while (mi < world->active_manifold_count) {
        SummaSpitflat__ManifoldEntry* m = &world->manifolds[mi];
        if (m->touched_stamp == world->substep_stamp) {
            mi++;
            continue;
        }
        if (is_last_substep) {
            if (m->created_step_stamp != world->step_stamp) {
                SummaSpitflatContactEvent ev = {
                    .type   = SUMMA_SPITFLAT_EVENT_END,
                    .body_a = m->manifold.body_a,
                    .body_b = m->manifold.body_b,
                    .normal = m->manifold.normal,
                    .point =
                        m->manifold.point_count > 0u ? m->manifold.points[0].point : (SummaSpitflatVec2){0.0, 0.0},
                    .depth     = m->manifold.point_count > 0u ? m->manifold.points[0].depth : 0.0,
                    .is_sensor = m->manifold.is_sensor,
                };
                (void)summa_spitflat__push_ended_event(world, &ev);
            }
            summa_spitflat__manifold_remove_at(world, mi);
        } else {
            if (m->created_step_stamp == world->step_stamp) {
                summa_spitflat__manifold_remove_at(world, mi);
            } else {
                m->touching = 0u;
                mi++;
            }
        }
    }

    /* 4. Propagate waking across contact and joint islands (only when needed). */
    if (world->sleeping_body_count > 0u && world->wake_dirty) {
        summa_spitflat__propagate_wake(world);
        if (world->active_bodies_dirty) {
            summa_spitflat__refresh_active_bodies(world);
        }
        if (world->partition_dirty) {
            summa_spitflat__manifold_repartition(world);
        }
    }

    /* 5. Integrate velocities (symplectic Euler + implicit damping) into compact SolverVel array. */
    double gx = world->config.gravity.x;
    double gy = world->config.gravity.y;
    for (uint32_t k = 0u; k < world->awake_dyn_count; k++) {
        uint32_t             bi = world->active_bodies[k];
        SummaSpitflat__Body* b  = &world->bodies[bi];
        double               ax = gx * b->gravity_scale + b->inv_mass * b->force.x;
        double               ay = gy * b->gravity_scale + b->inv_mass * b->force.y;
        double               vx = b->linear_velocity.x + sub_dt * ax;
        double               vy = b->linear_velocity.y + sub_dt * ay;
        double               w  = b->angular_velocity + sub_dt * (b->inv_inertia * b->torque);
        if (b->linear_damping > 0.0) {
            double ldamp = 1.0 / (1.0 + sub_dt * b->linear_damping);
            vx *= ldamp;
            vy *= ldamp;
        }
        if (b->angular_damping > 0.0) {
            w /= (1.0 + sub_dt * b->angular_damping);
        }
        b->linear_velocity.x   = vx;
        b->linear_velocity.y   = vy;
        b->angular_velocity    = w;
        world->solver_vels[bi] = (SummaSpitflat__SolverVel){.vx = (float)vx, .vy = (float)vy, .w = (float)w};
    }
    for (uint32_t k = world->awake_dyn_count; k < world->active_body_count; k++) {
        uint32_t                   bi = world->active_bodies[k];
        const SummaSpitflat__Body* b  = &world->bodies[bi];
        world->solver_vels[bi]        = (SummaSpitflat__SolverVel){
            .vx = (float)b->linear_velocity.x, .vy = (float)b->linear_velocity.y, .w = (float)b->angular_velocity};
    }

    /* 6. Solver pre-step + warm-starting. */
    summa_spitflat__joints_prestep(world, sub_dt);
    summa_spitflat__contacts_prestep(world, sub_dt);

    /* 7 & 8. Graph-colored SoA PGS velocity iterations + store impulses. */
    uint32_t iters      = world->config.solver_iterations;
    bool     has_joints = world->active_joint_count > 0u;
    bool     ran_solver = has_joints || world->solver_c2x4_count > 0u || world->solver_c1x4_count > 0u ||
                          world->solver_contact2_count > 0u || world->solver_contact1_count > 0u;
    if (ran_solver) {
        for (uint32_t iter = 0u; iter < iters; iter++) {
            bool reverse = (iter & 1u) != 0u;
            if (has_joints) {
                summa_spitflat__joints_solve_velocity(world, sub_dt);
            }
            summa_spitflat__contacts_solve_velocity(world, reverse);
        }
        if (has_joints) {
            summa_spitflat__joints_check_breakable(world);
        }
        summa_spitflat__contacts_store_impulses(world);
    }

    /* 9. Integrate positions (with swept TOI/CCD for fast or bullet bodies) & update BVH proxies. */
    double fat_margin = world->config.bvh_fat_margin;
    bool   enable_ccd = world->config.enable_ccd;
    bool   any_ccd    = false;

    /* Pass 1: Sync solver velocities and advance CCD candidates before moving other bodies. */
    for (uint32_t k = 0u; k < world->active_body_count; k++) {
        uint32_t             bi = world->active_bodies[k];
        SummaSpitflat__Body* b  = &world->bodies[bi];
        b->ccd_handled          = 0u;
        if (ran_solver && b->type == SUMMA_SPITFLAT_BODY_DYNAMIC) {
            SummaSpitflat__SolverVel sv = world->solver_vels[bi];
            b->linear_velocity.x        = (double)sv.vx;
            b->linear_velocity.y        = (double)sv.vy;
            b->angular_velocity         = (double)sv.w;
        }
        if (b->type == SUMMA_SPITFLAT_BODY_DYNAMIC && b->is_sensor == 0u && b->inner_radius > 1e-6 &&
            (b->is_bullet != 0u || enable_ccd)) {
            double dx     = b->linear_velocity.x * sub_dt;
            double dy     = b->linear_velocity.y * sub_dt;
            double thresh = (b->is_bullet != 0u) ? (0.1 * b->inner_radius) : (0.5 * b->inner_radius);
            if (dx * dx + dy * dy > thresh * thresh) {
                SummaSpitflatVec2 old_p = b->xf.p;
                summa_spitflat__ccd_advance_body(world, bi, sub_dt);
                SummaSpitflatAabb tight = summa_spitflat__shape_compute_aabb_body(b, world->body_shapes, bi);
                b->tight_aabb           = tight;
                if (use_sap) {
                    world->bvh->dirty = true;
                } else if (!world->bvh->dirty && bi < world->bvh->body_proxy_cap) {
                    uint32_t pid = world->bvh->body_proxy[bi];
                    if (pid != SUMMA_SPITFLAT__NULL_IDX &&
                        !summa_spitflat__aabb_contains(world->bvh->nodes[pid].aabb, tight)) {
                        SummaSpitflatVec2 disp = {.x = b->xf.p.x - old_p.x, .y = b->xf.p.y - old_p.y};
                        summa_spitflat__bvh_move_proxy(world->bvh, pid, tight, disp, fat_margin);
                    }
                }
                b->ccd_handled = 1u;
                any_ccd        = true;
            }
        }
    }

    /* Pass 2: Standard discrete integration for remaining active bodies. */
    for (uint32_t k = 0u; k < world->active_body_count; k++) {
        uint32_t             bi = world->active_bodies[k];
        SummaSpitflat__Body* b  = &world->bodies[bi];
        if (b->ccd_handled != 0u) {
            continue;
        }
        double vx = b->linear_velocity.x;
        double vy = b->linear_velocity.y;
        double w  = b->angular_velocity;
        if (vx == 0.0 && vy == 0.0 && w == 0.0) {
            continue;
        }

        SummaSpitflatVec2 old_p = b->xf.p;
        b->world_center.x += sub_dt * vx;
        b->world_center.y += sub_dt * vy;
        if (w != 0.0) {
            double dtheta = sub_dt * w;
            b->angle += dtheta;
            if (fabs(dtheta) <= 0.25) {
                double d2  = dtheta * dtheta;
                double dc  = 1.0 - d2 * (0.5 - d2 * ((1.0 / 24.0) - d2 * (1.0 / 720.0)));
                double ds  = dtheta * (1.0 - d2 * ((1.0 / 6.0) - d2 * ((1.0 / 120.0) - d2 * (1.0 / 5040.0))));
                double nc  = b->xf.q.c * dc - b->xf.q.s * ds;
                double ns  = b->xf.q.s * dc + b->xf.q.c * ds;
                double inv = 1.5 - 0.5 * (nc * nc + ns * ns);
                b->xf.q.c  = nc * inv;
                b->xf.q.s  = ns * inv;
            } else {
                b->xf.q.c = cos(b->angle);
                b->xf.q.s = sin(b->angle);
            }
        }
        b->xf.p.x = b->world_center.x - (b->xf.q.c * b->local_center.x - b->xf.q.s * b->local_center.y);
        b->xf.p.y = b->world_center.y - (b->xf.q.s * b->local_center.x + b->xf.q.c * b->local_center.y);

        SummaSpitflatAabb tight = summa_spitflat__shape_compute_aabb_body(b, world->body_shapes, bi);
        b->tight_aabb           = tight;

        if (use_sap) {
            world->bvh->dirty = true;
        } else if (!world->bvh->dirty && bi < world->bvh->body_proxy_cap) {
            uint32_t pid = world->bvh->body_proxy[bi];
            if (pid != SUMMA_SPITFLAT__NULL_IDX &&
                !summa_spitflat__aabb_contains(world->bvh->nodes[pid].aabb, tight)) {
                SummaSpitflatVec2 disp = {.x = b->xf.p.x - old_p.x, .y = b->xf.p.y - old_p.y};
                summa_spitflat__bvh_move_proxy(world->bvh, pid, tight, disp, fat_margin);
            }
        }
    }

    if (any_ccd) {
        for (uint32_t k = 0u; k < world->active_body_count; k++) {
            world->bodies[world->active_bodies[k]].ccd_handled = 0u;
        }
    }
}

void summa_spitflat_world_step(SummaSpitflatWorld* world, double dt) {
    if (!world || dt <= 0.0) {
        return;
    }

    uint32_t substeps = world->config.substeps > 0u ? world->config.substeps : 1u;
    double   sub_dt   = dt / (double)substeps;

    world->step_stamp++;
    if (world->step_stamp == 0u) {
        world->step_stamp = 1u;
        for (uint32_t i = 0u; i < world->manifold_count; i++) {
            world->manifolds[i].created_step_stamp = 0u;
        }
    }
    for (uint32_t j = 0u; j < world->joint_used; j++) {
        if (world->joints[j].alive) {
            world->joints[j].reaction_impulse = 0.0;
            world->joints[j].substep_impulse  = 0.0;
        }
    }
    world->ended_event_count = 0u;
    if (world->event_cache) {
        world->event_cache->dirty = true;
    }

    for (uint32_t s = 0u; s < substeps; s++) {
        summa_spitflat__step_substep(world, sub_dt, (s + 1u) == substeps);
    }

    /* Clear accumulated external forces and torques on awake dynamic bodies. */
    for (uint32_t k = 0u; k < world->awake_dyn_count; k++) {
        SummaSpitflat__Body* b = &world->bodies[world->active_bodies[k]];
        b->force.x             = 0.0;
        b->force.y             = 0.0;
        b->torque              = 0.0;
    }

    /* Update island sleeping and update lazy event count. */
    summa_spitflat__update_sleeping(world, dt);

    if (world->active_bodies_dirty) {
        summa_spitflat__refresh_active_bodies(world);
    }
    if (world->partition_dirty) {
        summa_spitflat__manifold_repartition(world);
    }

    if (world->event_cache) {
        world->event_cache->event_count = world->manifold_count + world->ended_event_count;
        world->event_cache->dirty       = true;
    }
}

/* ── Spatial Queries & Events Implementation ─────────────────────────────── */

static bool summa_spitflat__ray_circle(SummaSpitflatVec2        origin,
                                       SummaSpitflatVec2        dir,
                                       double                   max_dist,
                                       SummaSpitflatVec2        center,
                                       double                   radius,
                                       SummaSpitflatRaycastHit* out) {
    double mx = origin.x - center.x;
    double my = origin.y - center.y;
    double b  = mx * dir.x + my * dir.y;
    double c  = (mx * mx + my * my) - radius * radius;
    if (c <= 0.0 || b > 0.0) {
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
    double px     = origin.x + t * dir.x;
    double py     = origin.y + t * dir.y;
    double nx     = px - center.x;
    double ny     = py - center.y;
    double nlen   = sqrt(nx * nx + ny * ny);
    double inv_n  = nlen > SUMMA_SPITFLAT__EPS ? 1.0 / nlen : 0.0;
    out->hit      = true;
    out->distance = t;
    out->fraction = max_dist > 0.0 ? t / max_dist : 0.0;
    out->point.x  = px;
    out->point.y  = py;
    out->normal.x = nx * inv_n;
    out->normal.y = ny * inv_n;
    return true;
}

static bool summa_spitflat__ray_segment(SummaSpitflatVec2        origin,
                                        SummaSpitflatVec2        dir,
                                        double                   max_dist,
                                        SummaSpitflatVec2        p1,
                                        SummaSpitflatVec2        p2,
                                        SummaSpitflatRaycastHit* out) {
    double v1x   = origin.x - p1.x;
    double v1y   = origin.y - p1.y;
    double v2x   = p2.x - p1.x;
    double v2y   = p2.y - p1.y;
    double v3x   = -dir.y;
    double v3y   = dir.x;
    double denom = v2x * v3x + v2y * v3y;
    if (fabs(denom) <= SUMMA_SPITFLAT__EPS) {
        return false;
    }
    double inv_d = 1.0 / denom;
    double t     = (v2x * v1y - v2y * v1x) * inv_d;
    double u     = (v1x * v3x + v1y * v3y) * inv_d;
    if (t < 0.0 || t > max_dist || u < 0.0 || u > 1.0) {
        return false;
    }
    double nlen = sqrt(v2x * v2x + v2y * v2y);
    double nx   = 0.0;
    double ny   = 0.0;
    if (nlen > SUMMA_SPITFLAT__EPS) {
        double inv_n = 1.0 / nlen;
        nx           = -v2y * inv_n;
        ny           = v2x * inv_n;
        if (nx * dir.x + ny * dir.y > 0.0) {
            nx = -nx;
            ny = -ny;
        }
    }
    out->hit      = true;
    out->distance = t;
    out->fraction = max_dist > 0.0 ? t / max_dist : 0.0;
    out->point.x  = origin.x + t * dir.x;
    out->point.y  = origin.y + t * dir.y;
    out->normal.x = nx;
    out->normal.y = ny;
    return true;
}

inline static bool summa_spitflat__ray_axis_box(SummaSpitflatVec2        origin,
                                                SummaSpitflatVec2        dir,
                                                double                   max_dist,
                                                SummaSpitflatTransform   xf,
                                                double                   hx,
                                                double                   hy,
                                                SummaSpitflatRaycastHit* out) {
    double px_w  = origin.x - xf.p.x;
    double py_w  = origin.y - xf.p.y;
    double px    = xf.q.c * px_w + xf.q.s * py_w;
    double py    = -xf.q.s * px_w + xf.q.c * py_w;
    double dx    = xf.q.c * dir.x + xf.q.s * dir.y;
    double dy    = -xf.q.s * dir.x + xf.q.c * dir.y;
    double lower = 0.0;
    double upper = max_dist;
    double nx_l  = 0.0;
    double ny_l  = 0.0;
    bool   hit_e = false;

    if (fabs(dx) <= 1e-15) {
        if (px < -hx || px > hx) {
            return false;
        }
    } else if (dx > 0.0) {
        double num_enter = px + hx;
        double den_enter = -dx;
        if (num_enter < lower * den_enter) {
            lower = num_enter / den_enter;
            nx_l  = -1.0;
            ny_l  = 0.0;
            hit_e = true;
        }
        double num_exit = hx - px;
        if (num_exit < upper * dx) {
            upper = num_exit / dx;
        }
    } else {
        double num_enter = hx - px;
        if (num_enter < lower * dx) {
            lower = num_enter / dx;
            nx_l  = 1.0;
            ny_l  = 0.0;
            hit_e = true;
        }
        double num_exit = px + hx;
        double den_exit = -dx;
        if (num_exit < upper * den_exit) {
            upper = num_exit / den_exit;
        }
    }
    if (upper < lower) {
        return false;
    }

    if (fabs(dy) <= 1e-15) {
        if (py < -hy || py > hy) {
            return false;
        }
    } else if (dy > 0.0) {
        double num_enter = py + hy;
        double den_enter = -dy;
        if (num_enter < lower * den_enter) {
            lower = num_enter / den_enter;
            nx_l  = 0.0;
            ny_l  = -1.0;
            hit_e = true;
        }
        double num_exit = hy - py;
        if (num_exit < upper * dy) {
            upper = num_exit / dy;
        }
    } else {
        double num_enter = hy - py;
        if (num_enter < lower * dy) {
            lower = num_enter / dy;
            nx_l  = 0.0;
            ny_l  = 1.0;
            hit_e = true;
        }
        double num_exit = py + hy;
        double den_exit = -dy;
        if (num_exit < upper * den_exit) {
            upper = num_exit / den_exit;
        }
    }
    if (upper < lower || !hit_e || lower < 0.0 || lower > max_dist) {
        return false;
    }
    out->hit      = true;
    out->distance = lower;
    out->fraction = max_dist > 0.0 ? lower / max_dist : 0.0;
    out->point.x  = origin.x + lower * dir.x;
    out->point.y  = origin.y + lower * dir.y;
    out->normal.x = xf.q.c * nx_l - xf.q.s * ny_l;
    out->normal.y = xf.q.s * nx_l + xf.q.c * ny_l;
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
    SummaSpitflatVec2 p     = summa_spitflat__xf_inv_point(xf, origin);
    SummaSpitflatVec2 d     = summa_spitflat__rot_inv_vec(xf.q, dir);
    double            lower = 0.0;
    double            upper = max_dist;
    int32_t           index = -1;

    for (uint32_t i = 0u; i < poly->count; i++) {
        double num =
            poly->normals[i].x * (poly->vertices[i].x - p.x) + poly->normals[i].y * (poly->vertices[i].y - p.y);
        double den = poly->normals[i].x * d.x + poly->normals[i].y * d.y;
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
    out->point.x  = origin.x + lower * dir.x;
    out->point.y  = origin.y + lower * dir.y;
    out->normal   = summa_spitflat__rot_vec(xf.q, poly->normals[index]);
    return true;
}

static bool summa_spitflat__ray_capsule(SummaSpitflatVec2        origin,
                                        SummaSpitflatVec2        dir,
                                        double                   max_dist,
                                        SummaSpitflatVec2        p1,
                                        SummaSpitflatVec2        p2,
                                        double                   radius,
                                        SummaSpitflatRaycastHit* out) {
    double seg_x  = p2.x - p1.x;
    double seg_y  = p2.y - p1.y;
    double seg_l2 = seg_x * seg_x + seg_y * seg_y;
    if (seg_l2 <= 1e-18) {
        return summa_spitflat__ray_circle(origin, dir, max_dist, p1, radius, out);
    }

    double            t_tmp   = 0.0;
    SummaSpitflatVec2 closest = summa_spitflat__closest_point_on_segment(p1, p2, origin, &t_tmp);
    double            dx      = origin.x - closest.x;
    double            dy      = origin.y - closest.y;
    if ((dx * dx + dy * dy) <= radius * radius) {
        return false;
    }

    double inv_l = 1.0 / sqrt(seg_l2);
    double off_x = -seg_y * inv_l * radius;
    double off_y = seg_x * inv_l * radius;

    SummaSpitflatRaycastHit cands[4] = {};
    bool                    ok[4]    = {};
    ok[0]                            = summa_spitflat__ray_circle(origin, dir, max_dist, p1, radius, &cands[0]);
    ok[1]                            = summa_spitflat__ray_circle(origin, dir, max_dist, p2, radius, &cands[1]);
    ok[2]                            = summa_spitflat__ray_segment(origin,
                                                                   dir,
                                                                   max_dist,
                                                                   (SummaSpitflatVec2){p1.x + off_x, p1.y + off_y},
                                                                   (SummaSpitflatVec2){p2.x + off_x, p2.y + off_y},
                                                                   &cands[2]);
    ok[3]                            = summa_spitflat__ray_segment(origin,
                                                                   dir,
                                                                   max_dist,
                                                                   (SummaSpitflatVec2){p1.x - off_x, p1.y - off_y},
                                                                   (SummaSpitflatVec2){p2.x - off_x, p2.y - off_y},
                                                                   &cands[3]);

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

inline static bool summa_spitflat__ray_body(const SummaSpitflat__Body* b,
                                            const SummaSpitflatShape*  shape,
                                            SummaSpitflatBodyId        id,
                                            SummaSpitflatVec2          origin,
                                            SummaSpitflatVec2          dir,
                                            double                     max_dist,
                                            SummaSpitflatRaycastHit*   out) {
    bool              hit = false;
    SummaSpitflatVec2 p1  = {};
    SummaSpitflatVec2 p2  = {};

    switch ((SummaSpitflatShapeType)b->shape_type) {
    case SUMMA_SPITFLAT_SHAPE_CIRCLE:
        if (b->circle_at_origin != 0u) {
            p1 = b->xf.p;
        } else {
            p1 = summa_spitflat__xf_point(b->xf, (SummaSpitflatVec2){b->geom_x, b->geom_y});
        }
        hit = summa_spitflat__ray_circle(origin, dir, max_dist, p1, b->geom_r, out);
        break;
    case SUMMA_SPITFLAT_SHAPE_CAPSULE:
        p1  = summa_spitflat__xf_point(b->xf, shape->data.capsule.p1);
        p2  = summa_spitflat__xf_point(b->xf, shape->data.capsule.p2);
        hit = summa_spitflat__ray_capsule(origin, dir, max_dist, p1, p2, shape->data.capsule.radius, out);
        break;
    case SUMMA_SPITFLAT_SHAPE_SEGMENT:
        p1  = summa_spitflat__xf_point(b->xf, shape->data.segment.p1);
        p2  = summa_spitflat__xf_point(b->xf, shape->data.segment.p2);
        hit = summa_spitflat__ray_segment(origin, dir, max_dist, p1, p2, out);
        break;
    case SUMMA_SPITFLAT_SHAPE_BOX:
        if (b->is_axis_box != 0u) {
            hit = summa_spitflat__ray_axis_box(origin, dir, max_dist, b->xf, b->geom_x, b->geom_y, out);
        } else {
            hit = summa_spitflat__ray_polygon(origin, dir, max_dist, b->xf, &shape->data.polygon, out);
        }
        break;
    case SUMMA_SPITFLAT_SHAPE_POLYGON:
        hit = summa_spitflat__ray_polygon(origin, dir, max_dist, b->xf, &shape->data.polygon, out);
        break;
    }
    if (hit) {
        out->body = id;
    }
    return hit;
}

typedef struct {
    uint32_t nid;
    double   tmin;
} SummaSpitflat__RayStackItem;

static void summa_spitflat__raycast_closest_bvh(const SummaSpitflatWorld* world,
                                                SummaSpitflatVec2         origin,
                                                SummaSpitflatVec2         dir,
                                                double                    max_dist,
                                                uint32_t                  filter_mask,
                                                SummaSpitflatRaycastHit*  out_closest) {
    if (world->bvh->dirty) {
        summa_spitflat__bvh_rebuild(world->bvh, world);
    }
    uint32_t bvh_root = world->bvh->root;
    if (bvh_root == SUMMA_SPITFLAT__NULL_IDX) {
        return;
    }

    SummaSpitflatVec2 inv_dir = {
        .x = fabs(dir.x) > 1e-18 ? 1.0 / dir.x : 1e31,
        .y = fabs(dir.y) > 1e-18 ? 1.0 / dir.y : 1e31,
    };
    SummaSpitflatVec2 neg_orig_inv = {
        .x = -origin.x * inv_dir.x,
        .y = -origin.y * inv_dir.y,
    };
    const SummaSpitflat__BvhNode* nodes   = world->bvh->nodes;
    double                        cur_max = max_dist;
    double                        rtmin   = 0.0;
    if (!summa_spitflat__ray_aabb_t(origin, inv_dir, neg_orig_inv, nodes[bvh_root].aabb, cur_max, &rtmin)) {
        return;
    }

    SummaSpitflat__RayStackItem  local_stack[SUMMA_SPITFLAT__STACK_CAP];
    SummaSpitflat__RayStackItem* stack = local_stack;
    uint32_t                     cap   = SUMMA_SPITFLAT__STACK_CAP;
    uint32_t                     sp    = 0u;
    stack[sp++]                        = (SummaSpitflat__RayStackItem){.nid = bvh_root, .tmin = rtmin};

    while (sp > 0u) {
        SummaSpitflat__RayStackItem item = stack[--sp];
        if (item.tmin > cur_max) {
            continue;
        }
        const SummaSpitflat__BvhNode* node = &nodes[item.nid];
        if (node->child1 == SUMMA_SPITFLAT__NULL_IDX) {
            uint32_t                   bi = node->body_index;
            const SummaSpitflat__Body* b  = &world->bodies[bi];
            if (b->alive == 0u || (b->category_bits & filter_mask) == 0u) {
                continue;
            }
            double ltmin = 0.0;
            if (!summa_spitflat__ray_aabb_t(origin, inv_dir, neg_orig_inv, b->tight_aabb, cur_max, &ltmin)) {
                continue;
            }
            SummaSpitflatRaycastHit hit;
            if (summa_spitflat__ray_body(
                    b, &world->body_shapes[bi], summa_spitflat__body_id(world, bi), origin, dir, cur_max, &hit)) {
                if (!out_closest->hit || hit.distance < out_closest->distance) {
                    *out_closest = hit;
                    cur_max      = hit.distance;
                }
            }
        } else {
            if (sp + 2u > cap) {
                uint32_t                     new_cap = cap * 2u;
                SummaSpitflat__RayStackItem* grown   = (SummaSpitflat__RayStackItem*)summa_spitflat__realloc_array(
                    (stack == local_stack) ? nullptr : stack, new_cap, sizeof(*grown));
                if (!grown) {
                    break;
                }
                if (stack == local_stack) {
                    (void)summa_spitflat__copy_bytes(grown, local_stack, sp, sizeof(*grown));
                }
                stack = grown;
                cap   = new_cap;
            }
            double   t1  = 0.0;
            double   t2  = 0.0;
            uint32_t c1  = node->child1;
            uint32_t c2  = node->child2;
            bool     ok1 = summa_spitflat__ray_aabb_t(origin, inv_dir, neg_orig_inv, nodes[c1].aabb, cur_max, &t1);
            bool     ok2 = summa_spitflat__ray_aabb_t(origin, inv_dir, neg_orig_inv, nodes[c2].aabb, cur_max, &t2);
            if (ok1 && ok2) {
                /* Push farther child first so nearer child pops first. */
                if (t1 < t2) {
                    stack[sp++] = (SummaSpitflat__RayStackItem){.nid = c2, .tmin = t2};
                    stack[sp++] = (SummaSpitflat__RayStackItem){.nid = c1, .tmin = t1};
                } else {
                    stack[sp++] = (SummaSpitflat__RayStackItem){.nid = c1, .tmin = t1};
                    stack[sp++] = (SummaSpitflat__RayStackItem){.nid = c2, .tmin = t2};
                }
            } else if (ok1) {
                stack[sp++] = (SummaSpitflat__RayStackItem){.nid = c1, .tmin = t1};
            } else if (ok2) {
                stack[sp++] = (SummaSpitflat__RayStackItem){.nid = c2, .tmin = t2};
            }
        }
    }

    if (stack != local_stack) {
        free(stack);
    }
}

static void summa_spitflat__raycast_all_bvh(const SummaSpitflatWorld* world,
                                            SummaSpitflatVec2         origin,
                                            SummaSpitflatVec2         dir,
                                            double                    max_dist,
                                            uint32_t                  filter_mask,
                                            SummaSpitflatRaycastHit*  out_hits,
                                            uint32_t                  max_hits,
                                            uint32_t*                 out_count) {
    if (world->bvh->dirty) {
        summa_spitflat__bvh_rebuild(world->bvh, world);
    }
    uint32_t bvh_root = world->bvh->root;
    if (bvh_root == SUMMA_SPITFLAT__NULL_IDX) {
        return;
    }

    SummaSpitflatVec2 inv_dir = {
        .x = fabs(dir.x) > 1e-18 ? 1.0 / dir.x : 1e31,
        .y = fabs(dir.y) > 1e-18 ? 1.0 / dir.y : 1e31,
    };
    SummaSpitflatVec2 neg_orig_inv = {
        .x = -origin.x * inv_dir.x,
        .y = -origin.y * inv_dir.y,
    };
    const SummaSpitflat__BvhNode* nodes = world->bvh->nodes;
    double                        rtmin = 0.0;
    if (!summa_spitflat__ray_aabb_t(origin, inv_dir, neg_orig_inv, nodes[bvh_root].aabb, max_dist, &rtmin)) {
        return;
    }

    SummaSpitflat__RayStackItem  local_stack[SUMMA_SPITFLAT__STACK_CAP];
    SummaSpitflat__RayStackItem* stack = local_stack;
    uint32_t                     cap   = SUMMA_SPITFLAT__STACK_CAP;
    uint32_t                     sp    = 0u;
    stack[sp++]                        = (SummaSpitflat__RayStackItem){.nid = bvh_root, .tmin = rtmin};

    while (sp > 0u) {
        SummaSpitflat__RayStackItem item = stack[--sp];
        if (item.tmin > max_dist) {
            continue;
        }
        const SummaSpitflat__BvhNode* node = &nodes[item.nid];
        if (node->child1 == SUMMA_SPITFLAT__NULL_IDX) {
            uint32_t                   bi = node->body_index;
            const SummaSpitflat__Body* b  = &world->bodies[bi];
            if (b->alive == 0u || (b->category_bits & filter_mask) == 0u) {
                continue;
            }
            double ltmin = 0.0;
            if (!summa_spitflat__ray_aabb_t(origin, inv_dir, neg_orig_inv, b->tight_aabb, max_dist, &ltmin)) {
                continue;
            }
            SummaSpitflatRaycastHit hit;
            if (summa_spitflat__ray_body(
                    b, &world->body_shapes[bi], summa_spitflat__body_id(world, bi), origin, dir, max_dist, &hit)) {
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
        } else {
            if (sp + 2u > cap) {
                uint32_t                     new_cap = cap * 2u;
                SummaSpitflat__RayStackItem* grown   = (SummaSpitflat__RayStackItem*)summa_spitflat__realloc_array(
                    (stack == local_stack) ? nullptr : stack, new_cap, sizeof(*grown));
                if (!grown) {
                    break;
                }
                if (stack == local_stack) {
                    (void)summa_spitflat__copy_bytes(grown, local_stack, sp, sizeof(*grown));
                }
                stack = grown;
                cap   = new_cap;
            }
            double   t1  = 0.0;
            double   t2  = 0.0;
            uint32_t c1  = node->child1;
            uint32_t c2  = node->child2;
            bool     ok1 = summa_spitflat__ray_aabb_t(origin, inv_dir, neg_orig_inv, nodes[c1].aabb, max_dist, &t1);
            bool     ok2 = summa_spitflat__ray_aabb_t(origin, inv_dir, neg_orig_inv, nodes[c2].aabb, max_dist, &t2);
            if (ok1 && ok2) {
                if (t1 < t2) {
                    stack[sp++] = (SummaSpitflat__RayStackItem){.nid = c2, .tmin = t2};
                    stack[sp++] = (SummaSpitflat__RayStackItem){.nid = c1, .tmin = t1};
                } else {
                    stack[sp++] = (SummaSpitflat__RayStackItem){.nid = c1, .tmin = t1};
                    stack[sp++] = (SummaSpitflat__RayStackItem){.nid = c2, .tmin = t2};
                }
            } else if (ok1) {
                stack[sp++] = (SummaSpitflat__RayStackItem){.nid = c1, .tmin = t1};
            } else if (ok2) {
                stack[sp++] = (SummaSpitflat__RayStackItem){.nid = c2, .tmin = t2};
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
    double len = sqrt(direction.x * direction.x + direction.y * direction.y);
    if (len <= SUMMA_SPITFLAT__EPS) {
        return false;
    }
    double            inv_l = 1.0 / len;
    SummaSpitflatVec2 dir   = {.x = direction.x * inv_l, .y = direction.y * inv_l};
    summa_spitflat__raycast_closest_bvh(world, origin, dir, max_distance, filter_mask, &res);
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
    double len = sqrt(direction.x * direction.x + direction.y * direction.y);
    if (len <= SUMMA_SPITFLAT__EPS) {
        return 0u;
    }
    double            inv_l = 1.0 / len;
    SummaSpitflatVec2 dir   = {.x = direction.x * inv_l, .y = direction.y * inv_l};
    uint32_t          count = 0u;
    summa_spitflat__raycast_all_bvh(world, origin, dir, max_distance, filter_mask, out_hits, max_hits, &count);
    if (count > 1u) {
        qsort(out_hits, count, sizeof(SummaSpitflatRaycastHit), summa_spitflat__cmp_hit);
    }
    return count;
}

static bool
summa_spitflat__point_in_body(const SummaSpitflat__Body* b, const SummaSpitflatShape* shape, SummaSpitflatVec2 p) {
    SummaSpitflatVec2 p1  = {};
    SummaSpitflatVec2 p2  = {};
    SummaSpitflatVec2 pl  = {};
    double            tmp = 0.0;

    switch (shape->type) {
    case SUMMA_SPITFLAT_SHAPE_CIRCLE:
        p1 = summa_spitflat__xf_point(b->xf, shape->data.circle.center);
        return summa_spitflat_vec2_dist_sq(p, p1) <= shape->data.circle.radius * shape->data.circle.radius;
    case SUMMA_SPITFLAT_SHAPE_CAPSULE:
        p1 = summa_spitflat__xf_point(b->xf, shape->data.capsule.p1);
        p2 = summa_spitflat__xf_point(b->xf, shape->data.capsule.p2);
        p2 = summa_spitflat__closest_point_on_segment(p1, p2, p, &tmp);
        return summa_spitflat_vec2_dist_sq(p, p2) <= shape->data.capsule.radius * shape->data.capsule.radius;
    case SUMMA_SPITFLAT_SHAPE_SEGMENT:
        p1 = summa_spitflat__xf_point(b->xf, shape->data.segment.p1);
        p2 = summa_spitflat__xf_point(b->xf, shape->data.segment.p2);
        p2 = summa_spitflat__closest_point_on_segment(p1, p2, p, &tmp);
        return summa_spitflat_vec2_dist_sq(p, p2) <= 1e-12;
    case SUMMA_SPITFLAT_SHAPE_BOX:
    case SUMMA_SPITFLAT_SHAPE_POLYGON:
        if (shape->data.polygon.count < 3u) {
            return false;
        }
        pl = summa_spitflat__xf_inv_point(b->xf, p);
        for (uint32_t i = 0u; i < shape->data.polygon.count; i++) {
            double d = shape->data.polygon.normals[i].x * (pl.x - shape->data.polygon.vertices[i].x) +
                       shape->data.polygon.normals[i].y * (pl.y - shape->data.polygon.vertices[i].y);
            if (d > 0.0) {
                return false;
            }
        }
        return true;
    }
    return false;
}

uint32_t summa_spitflat_query_aabb(const SummaSpitflatWorld* world,
                                   SummaSpitflatAabb         aabb,
                                   uint32_t                  filter_mask,
                                   SummaSpitflatBodyId*      out_bodies,
                                   uint32_t                  max_bodies) {
    if (!world || !out_bodies || max_bodies == 0u) {
        return 0u;
    }
    if (world->bvh->dirty) {
        summa_spitflat__bvh_rebuild(world->bvh, world);
    }
    uint32_t bvh_root = world->bvh->root;
    if (bvh_root == SUMMA_SPITFLAT__NULL_IDX) {
        return 0u;
    }
    SummaSpitflatAabb             norm  = summa_spitflat_aabb_make(aabb.min, aabb.max);
    const SummaSpitflat__BvhNode* nodes = world->bvh->nodes;
    uint32_t                      local_stack[SUMMA_SPITFLAT__STACK_CAP];
    uint32_t*                     stack = local_stack;
    uint32_t                      cap   = SUMMA_SPITFLAT__STACK_CAP;
    uint32_t                      sp    = 0u;
    uint32_t                      count = 0u;
    stack[sp++]                         = bvh_root;

    while (sp > 0u) {
        uint32_t                      nid  = stack[--sp];
        const SummaSpitflat__BvhNode* node = &nodes[nid];
        if (!summa_spitflat__aabb_overlaps(node->aabb, norm)) {
            continue;
        }
        if (node->child1 == SUMMA_SPITFLAT__NULL_IDX) {
            uint32_t                   bi = node->body_index;
            const SummaSpitflat__Body* b  = &world->bodies[bi];
            if (b->alive == 0u || (b->category_bits & filter_mask) == 0u) {
                continue;
            }
            if (summa_spitflat__aabb_overlaps(b->tight_aabb, norm)) {
                out_bodies[count++] = summa_spitflat__body_id(world, bi);
                if (count >= max_bodies) {
                    break;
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
            stack[sp++] = node->child1;
            stack[sp++] = node->child2;
        }
    }

    if (stack != local_stack) {
        free(stack);
    }
    return count;
}

uint32_t summa_spitflat_query_point(const SummaSpitflatWorld* world,
                                    SummaSpitflatVec2         point,
                                    uint32_t                  filter_mask,
                                    SummaSpitflatBodyId*      out_bodies,
                                    uint32_t                  max_bodies) {
    if (!world || !out_bodies || max_bodies == 0u) {
        return 0u;
    }
    if (world->bvh->dirty) {
        summa_spitflat__bvh_rebuild(world->bvh, world);
    }
    uint32_t bvh_root = world->bvh->root;
    if (bvh_root == SUMMA_SPITFLAT__NULL_IDX) {
        return 0u;
    }
    SummaSpitflatAabb             pt_aabb = {.min = point, .max = point};
    const SummaSpitflat__BvhNode* nodes   = world->bvh->nodes;
    uint32_t                      local_stack[SUMMA_SPITFLAT__STACK_CAP];
    uint32_t*                     stack = local_stack;
    uint32_t                      cap   = SUMMA_SPITFLAT__STACK_CAP;
    uint32_t                      sp    = 0u;
    uint32_t                      count = 0u;
    stack[sp++]                         = bvh_root;

    while (sp > 0u) {
        uint32_t                      nid  = stack[--sp];
        const SummaSpitflat__BvhNode* node = &nodes[nid];
        if (!summa_spitflat__aabb_overlaps(node->aabb, pt_aabb)) {
            continue;
        }
        if (node->child1 == SUMMA_SPITFLAT__NULL_IDX) {
            uint32_t                   bi = node->body_index;
            const SummaSpitflat__Body* b  = &world->bodies[bi];
            if (b->alive == 0u || (b->category_bits & filter_mask) == 0u) {
                continue;
            }
            if (summa_spitflat__aabb_overlaps(b->tight_aabb, pt_aabb) &&
                summa_spitflat__point_in_body(b, &world->body_shapes[bi], point)) {
                out_bodies[count++] = summa_spitflat__body_id(world, bi);
                if (count >= max_bodies) {
                    break;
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
            stack[sp++] = node->child1;
            stack[sp++] = node->child2;
        }
    }

    if (stack != local_stack) {
        free(stack);
    }
    return count;
}

uint32_t summa_spitflat_world_get_contact_count(const SummaSpitflatWorld* world) {
    return world ? world->manifold_count : 0u;
}

const SummaSpitflatManifold* summa_spitflat_world_get_contact(const SummaSpitflatWorld* world, uint32_t index) {
    if (!world || index >= world->manifold_count) {
        return nullptr;
    }
    return &world->manifolds[index].manifold;
}

uint32_t summa_spitflat_world_get_event_count(const SummaSpitflatWorld* world) {
    if (!world || !world->event_cache) {
        return 0u;
    }
    return world->event_cache->event_count;
}

const SummaSpitflatContactEvent* summa_spitflat_world_get_events(const SummaSpitflatWorld* world,
                                                                 uint32_t*                 out_count) {
    if (!world || !world->event_cache) {
        if (out_count) {
            *out_count = 0u;
        }
        return nullptr;
    }
    summa_spitflat__materialize_events(world);
    if (out_count) {
        *out_count = world->event_cache->event_count;
    }
    return world->event_cache->events;
}

#endif /* SUMMA_SPITFLAT_IMPLEMENTATION_ONCE */
#endif /* SUMMA_SPITFLAT_IMPLEMENTATION */
