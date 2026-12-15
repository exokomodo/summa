#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#define SUMMA_SPITFLAT_IMPLEMENTATION
#include <summa/spitflat/spitflat.h>
#include <summa/spitflat/spitflat.h> /* verify include guard */

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

typedef SummaSpitflatWorld* SummaSpitflatWorldPtr;

#define SCOPED_WORLD(var, cfg) \
    SUMMA_TEST_SCOPED_VALUE(SummaSpitflatWorldPtr, var, summa_spitflat_world_create(cfg), summa_spitflat_world_destroy)

#define ASSERT_NEAR(expected, actual, tol)                                                                            \
    do {                                                                                                              \
        double _exp  = (expected);                                                                                    \
        double _act  = (actual);                                                                                      \
        double _diff = fabs(_exp - _act);                                                                             \
        if (_diff > (tol)) {                                                                                          \
            char _buf[192];                                                                                           \
            snprintf(_buf, sizeof(_buf), "expected %.6f, got %.6f (diff %.6f > tol %.6f)", _exp, _act, _diff, (tol)); \
            summa_test_failure_t _f = {__FILE__, __LINE__, #expected " ~= " #actual, _buf};                           \
            summa_test_assert_fail(&_f);                                                                              \
        }                                                                                                             \
    } while (0)

void test_math_and_shapes(void) {
    SummaSpitflatVec2 a = summa_spitflat_vec2(3.0, 4.0);
    SummaSpitflatVec2 b = summa_spitflat_vec2(-1.0, 2.0);
    ASSERT_NEAR(5.0, summa_spitflat_vec2_len(a), 1e-12);
    ASSERT_NEAR(5.0, summa_spitflat_vec2_dot(a, b), 1e-12);
    ASSERT_NEAR(10.0, summa_spitflat_vec2_cross(a, b), 1e-12);

    SummaSpitflatVec2 n = summa_spitflat_vec2_normalize(a);
    ASSERT_NEAR(0.6, n.x, 1e-12);
    ASSERT_NEAR(0.8, n.y, 1e-12);

    SummaSpitflatRot  r1 = summa_spitflat_rot_from_angle(SUMMA_SPITFLAT_PI * 0.5);
    SummaSpitflatVec2 v  = summa_spitflat_rot_vec(r1, summa_spitflat_vec2(1.0, 0.0));
    ASSERT_NEAR(0.0, v.x, 1e-12);
    ASSERT_NEAR(1.0, v.y, 1e-12);

    SummaSpitflatTransform xf =
        summa_spitflat_transform_make(summa_spitflat_vec2(10.0, -5.0), SUMMA_SPITFLAT_PI * 0.5);
    SummaSpitflatVec2 wp   = summa_spitflat_transform_point(xf, summa_spitflat_vec2(2.0, 0.0));
    SummaSpitflatVec2 back = summa_spitflat_transform_inv_point(xf, wp);
    ASSERT_NEAR(10.0, wp.x, 1e-12);
    ASSERT_NEAR(-3.0, wp.y, 1e-12);
    ASSERT_NEAR(2.0, back.x, 1e-12);
    ASSERT_NEAR(0.0, back.y, 1e-12);

    SummaSpitflatAabb ab1 = summa_spitflat_aabb_make(summa_spitflat_vec2(0.0, 0.0), summa_spitflat_vec2(2.0, 2.0));
    SummaSpitflatAabb ab2 = summa_spitflat_aabb_make(summa_spitflat_vec2(1.5, 1.5), summa_spitflat_vec2(3.0, 3.0));
    SUMMA_TEST_ASSERT(summa_spitflat_aabb_overlaps(ab1, ab2));
    SUMMA_TEST_ASSERT(summa_spitflat_aabb_contains_point(ab1, summa_spitflat_vec2(1.0, 1.0)));

    /* Circle mass & inertia: m = pi*r^2*rho, I = 0.5*m*r^2 */
    SummaSpitflatShape    circ    = summa_spitflat_shape_circle(2.0, summa_spitflat_vec2_zero());
    SummaSpitflatMassData md_circ = summa_spitflat_shape_compute_mass(&circ, 3.0);
    ASSERT_NEAR(SUMMA_SPITFLAT_PI * 4.0 * 3.0, md_circ.mass, 1e-9);
    ASSERT_NEAR(0.5 * md_circ.mass * 4.0, md_circ.inertia, 1e-9);

    /* Box mass & inertia: w=2*hx=4, h=2*hy=2 -> A=8, I = m*(w^2+h^2)/12 */
    SummaSpitflatShape    box    = summa_spitflat_shape_box(2.0, 1.0);
    SummaSpitflatMassData md_box = summa_spitflat_shape_compute_mass(&box, 2.5);
    ASSERT_NEAR(20.0, md_box.mass, 1e-9);
    ASSERT_NEAR(20.0 * (16.0 + 4.0) / 12.0, md_box.inertia, 1e-9);

    /* Capsule mass & inertia */
    SummaSpitflatShape cap =
        summa_spitflat_shape_capsule(summa_spitflat_vec2(-1.0, 0.0), summa_spitflat_vec2(1.0, 0.0), 0.5);
    SummaSpitflatMassData md_cap = summa_spitflat_shape_compute_mass(&cap, 1.0);
    double                a_cap  = 2.0 * 0.5 * 2.0 + SUMMA_SPITFLAT_PI * 0.25;
    ASSERT_NEAR(a_cap, md_cap.mass, 1e-9);
    SUMMA_TEST_ASSERT(md_cap.inertia > 0.0);

    /* Polygon gift-wrap normalization: CW order + duplicate + collinear + interior point */
    SummaSpitflatVec2 raw_poly[7] = {
        {0.0, 0.0},
        {0.0, 2.0},
        {1.0, 2.0}, /* collinear on top edge */
        {2.0, 2.0},
        {1.0, 1.0}, /* strictly interior */
        {2.0, 0.0},
        {0.0, 0.0}, /* duplicate */
    };
    SummaSpitflatShape poly = summa_spitflat_shape_polygon(raw_poly, 7u);
    SUMMA_TEST_ASSERT_EQ(4u, poly.data.polygon.count);
    ASSERT_NEAR(4.0, poly.data.polygon.area, 1e-9);
    ASSERT_NEAR(1.0, poly.data.polygon.centroid.x, 1e-9);
    ASSERT_NEAR(1.0, poly.data.polygon.centroid.y, 1e-9);
    for (uint32_t i = 0u; i < poly.data.polygon.count; i++) {
        uint32_t          j    = (i + 1u) % poly.data.polygon.count;
        SummaSpitflatVec2 e    = summa_spitflat_vec2_sub(poly.data.polygon.vertices[j], poly.data.polygon.vertices[i]);
        SummaSpitflatVec2 to_c = summa_spitflat_vec2_sub(poly.data.polygon.centroid, poly.data.polygon.vertices[i]);
        SUMMA_TEST_ASSERT(summa_spitflat_vec2_cross(e, to_c) > 0.0);                          /* CCW */
        SUMMA_TEST_ASSERT(summa_spitflat_vec2_dot(poly.data.polygon.normals[i], to_c) < 0.0); /* outward */
    }
}

void test_gravity_kinematics(void) {
    SummaSpitflatWorldConfig cfg = summa_spitflat_world_config_default();
    cfg.gravity                  = summa_spitflat_vec2(0.0, -10.0);
    SCOPED_WORLD(world, &cfg) {
        SummaSpitflatBodyDef bd = summa_spitflat_body_def_default();
        bd.position             = summa_spitflat_vec2(0.0, 20.0);
        bd.shape                = summa_spitflat_shape_circle(0.5, summa_spitflat_vec2_zero());
        SummaSpitflatBodyId b1  = summa_spitflat_body_create(world, &bd);

        bd.position            = summa_spitflat_vec2(5.0, 20.0);
        bd.gravity_scale       = 0.0;
        SummaSpitflatBodyId b2 = summa_spitflat_body_create(world, &bd);

        double dt = 1.0 / 60.0;
        for (int i = 0; i < 60; i++) {
            summa_spitflat_world_step(world, dt);
        }

        SummaSpitflatVec2 p1 = summa_spitflat_body_get_position(world, b1);
        SummaSpitflatVec2 v1 = summa_spitflat_body_get_linear_velocity(world, b1);
        ASSERT_NEAR(-10.0, v1.y, 1e-6);
        /* Symplectic Euler accumulates 0.5*g*t^2 + 0.5*g*t*dt = -5.0 - 10/120 */
        ASSERT_NEAR(20.0 - 5.0 - (10.0 / 120.0), p1.y, 1e-4);

        SummaSpitflatVec2 p2 = summa_spitflat_body_get_position(world, b2);
        ASSERT_NEAR(20.0, p2.y, 1e-9);

        /* Off-center impulse rotates free body, not fixed_rotation body */
        summa_spitflat_body_apply_impulse_at_point(
            world, b2, summa_spitflat_vec2(0.0, 2.0), summa_spitflat_vec2(5.5, 20.0));
        SUMMA_TEST_ASSERT(summa_spitflat_body_get_angular_velocity(world, b2) > 0.1);
        SUMMA_TEST_ASSERT(summa_spitflat_body_get_linear_velocity(world, b2).y > 0.1);

        SummaSpitflatBodyDef fd = summa_spitflat_body_def_default();
        fd.fixed_rotation       = true;
        fd.gravity_scale        = 0.0;
        fd.position             = summa_spitflat_vec2(10.0, 0.0);
        SummaSpitflatBodyId b3  = summa_spitflat_body_create(world, &fd);
        summa_spitflat_body_apply_impulse_at_point(
            world, b3, summa_spitflat_vec2(0.0, 5.0), summa_spitflat_vec2(10.5, 0.0));
        ASSERT_NEAR(0.0, summa_spitflat_body_get_angular_velocity(world, b3), 1e-12);
    }
}

void test_bounce_restitution(void) {
    SummaSpitflatWorldConfig cfg = summa_spitflat_world_config_default();
    cfg.gravity                  = summa_spitflat_vec2(0.0, -10.0);
    cfg.substeps                 = 2u;
    SCOPED_WORLD(world, &cfg) {
        SummaSpitflatBodyDef floor_def = summa_spitflat_body_def_default();
        floor_def.type                 = SUMMA_SPITFLAT_BODY_STATIC;
        floor_def.shape                = summa_spitflat_shape_box(20.0, 0.5);
        floor_def.position             = summa_spitflat_vec2(0.0, -0.5);
        floor_def.restitution          = 0.0;
        (void)summa_spitflat_body_create(world, &floor_def);

        /* Ball with e = 0.8 dropped from center y = 5.5 (clearance 5.0 above y = 0). */
        SummaSpitflatBodyDef bdef  = summa_spitflat_body_def_default();
        bdef.shape                 = summa_spitflat_shape_circle(0.5, summa_spitflat_vec2_zero());
        bdef.position              = summa_spitflat_vec2(-2.0, 5.5);
        bdef.restitution           = 0.8;
        SummaSpitflatBodyId bouncy = summa_spitflat_body_create(world, &bdef);

        /* Ball with e = 0.0 should stick on contact and not rebound. */
        bdef.position            = summa_spitflat_vec2(2.0, 2.5);
        bdef.restitution         = 0.0;
        SummaSpitflatBodyId dead = summa_spitflat_body_create(world, &bdef);

        bool   hit_floor  = false;
        double peak_after = 0.0;
        double dead_peak  = 0.0;
        bool   dead_hit   = false;

        for (int step = 0; step < 180; step++) {
            summa_spitflat_world_step(world, 1.0 / 60.0);
            SummaSpitflatVec2 pb = summa_spitflat_body_get_position(world, bouncy);
            SummaSpitflatVec2 vb = summa_spitflat_body_get_linear_velocity(world, bouncy);
            if (!hit_floor && vb.y > 0.5) {
                hit_floor = true;
            }
            if (hit_floor && pb.y > peak_after) {
                peak_after = pb.y;
            }

            SummaSpitflatVec2 pd = summa_spitflat_body_get_position(world, dead);
            if (!dead_hit && pd.y <= 0.52) {
                dead_hit = true;
            } else if (dead_hit && pd.y > dead_peak) {
                dead_peak = pd.y;
            }
        }

        SUMMA_TEST_ASSERT(hit_floor);
        /* 0.8^2 * 5.0 = 3.2 clearance -> center y ~ 3.7 (no energy gain above 5.5). */
        SUMMA_TEST_ASSERT(peak_after > 2.8 && peak_after < 3.9);
        SUMMA_TEST_ASSERT(dead_hit);
        SUMMA_TEST_ASSERT(dead_peak < 0.6);
    }
}

static void run_5_box_tower_test(bool use_segment_floor) {
    SummaSpitflatWorldConfig cfg = summa_spitflat_world_config_default();
    cfg.gravity                  = summa_spitflat_vec2(0.0, -9.81);
    cfg.solver_iterations        = 12u;
    SCOPED_WORLD(world, &cfg) {
        SummaSpitflatBodyDef floor_def = summa_spitflat_body_def_default();
        floor_def.type                 = SUMMA_SPITFLAT_BODY_STATIC;
        floor_def.friction             = 0.6;
        if (use_segment_floor) {
            floor_def.shape =
                summa_spitflat_shape_segment(summa_spitflat_vec2(-20.0, 0.0), summa_spitflat_vec2(20.0, 0.0));
            floor_def.position = summa_spitflat_vec2(0.0, 0.0);
        } else {
            floor_def.shape    = summa_spitflat_shape_box(20.0, 0.5);
            floor_def.position = summa_spitflat_vec2(0.0, -0.5);
        }
        (void)summa_spitflat_body_create(world, &floor_def);

        SummaSpitflatBodyId boxes[5] = {};
        for (int i = 0; i < 5; i++) {
            SummaSpitflatBodyDef bd = summa_spitflat_body_def_default();
            bd.shape                = summa_spitflat_shape_box(0.5, 0.5);
            bd.position             = summa_spitflat_vec2(0.0, 0.5 + (double)i * 1.002);
            bd.friction             = 0.6;
            bd.restitution          = 0.0;
            boxes[i]                = summa_spitflat_body_create(world, &bd);
        }

        for (int step = 0; step < 300; step++) {
            summa_spitflat_world_step(world, 1.0 / 60.0);
        }

        for (int i = 0; i < 5; i++) {
            SummaSpitflatVec2 p   = summa_spitflat_body_get_position(world, boxes[i]);
            double            ang = summa_spitflat_body_get_angle(world, boxes[i]);
            SummaSpitflatVec2 v   = summa_spitflat_body_get_linear_velocity(world, boxes[i]);
            ASSERT_NEAR(0.0, p.x, 0.03);
            ASSERT_NEAR(0.5 + (double)i, p.y, 0.05);
            ASSERT_NEAR(0.0, ang, 0.03);
            SUMMA_TEST_ASSERT(summa_spitflat_vec2_len(v) < 0.08);
        }
    }
}

void test_box_tower_stability(void) {
    run_5_box_tower_test(false);
    run_5_box_tower_test(true);
}

void test_slope_friction(void) {
    SummaSpitflatWorldConfig cfg = summa_spitflat_world_config_default();
    cfg.gravity                  = summa_spitflat_vec2(0.0, -10.0);
    cfg.allow_sleeping           = false;
    SCOPED_WORLD(world, &cfg) {
        double angle = -25.0 * SUMMA_SPITFLAT_PI / 180.0;

        /* High-friction ramp + box: tan(25 deg) ~= 0.466 < mu = 0.9 -> stays put. */
        SummaSpitflatBodyDef ramp_hi = summa_spitflat_body_def_default();
        ramp_hi.type                 = SUMMA_SPITFLAT_BODY_STATIC;
        ramp_hi.shape                = summa_spitflat_shape_box(8.0, 0.5);
        ramp_hi.position             = summa_spitflat_vec2(-10.0, 5.0);
        ramp_hi.angle                = angle;
        ramp_hi.friction             = 0.9;
        (void)summa_spitflat_body_create(world, &ramp_hi);

        SummaSpitflatRot     rq       = summa_spitflat_rot_from_angle(angle);
        SummaSpitflatVec2    up_hi    = summa_spitflat_rot_vec(rq, summa_spitflat_vec2(0.0, 1.0));
        SummaSpitflatVec2    start_hi = summa_spitflat_vec2_add(ramp_hi.position, up_hi);
        SummaSpitflatBodyDef box_hi   = summa_spitflat_body_def_default();
        box_hi.shape                  = summa_spitflat_shape_box(0.5, 0.5);
        box_hi.position               = start_hi;
        box_hi.angle                  = angle;
        box_hi.friction               = 0.9;
        SummaSpitflatBodyId bhi       = summa_spitflat_body_create(world, &box_hi);

        /* Low-friction ramp + box: mu = 0.1 < tan(25 deg) -> slides down. */
        SummaSpitflatBodyDef ramp_lo = ramp_hi;
        ramp_lo.position             = summa_spitflat_vec2(10.0, 5.0);
        ramp_lo.friction             = 0.1;
        (void)summa_spitflat_body_create(world, &ramp_lo);

        SummaSpitflatVec2    start_lo = summa_spitflat_vec2_add(ramp_lo.position, up_hi);
        SummaSpitflatBodyDef box_lo   = box_hi;
        box_lo.position               = start_lo;
        box_lo.friction               = 0.1;
        SummaSpitflatBodyId blo       = summa_spitflat_body_create(world, &box_lo);

        for (int i = 0; i < 120; i++) {
            summa_spitflat_world_step(world, 1.0 / 60.0);
        }

        double            disp_hi = summa_spitflat_vec2_dist(summa_spitflat_body_get_position(world, bhi), start_hi);
        SummaSpitflatVec2 p_lo    = summa_spitflat_body_get_position(world, blo);
        double            disp_lo = summa_spitflat_vec2_dist(p_lo, start_lo);

        SUMMA_TEST_ASSERT(disp_hi < 0.08);
        SUMMA_TEST_ASSERT(disp_lo > 2.0);
        SUMMA_TEST_ASSERT(p_lo.x > start_lo.x + 1.5);
        SUMMA_TEST_ASSERT(p_lo.y < start_lo.y - 0.5);
    }
}

static SummaSpitflatShape make_regular_polygon(uint32_t sides, double radius) {
    SummaSpitflatVec2 verts[16] = {};
    for (uint32_t i = 0u; i < sides; i++) {
        double theta = SUMMA_SPITFLAT_TWO_PI * (double)i / (double)sides;
        verts[i]     = summa_spitflat_vec2(radius * cos(theta), radius * sin(theta));
    }
    return summa_spitflat_shape_polygon(verts, sides);
}

void test_convex_polygon_and_capsule_collisions(void) {
    SummaSpitflatWorldConfig cfg = summa_spitflat_world_config_default();
    cfg.gravity                  = summa_spitflat_vec2(0.0, -9.81);
    SCOPED_WORLD(world, &cfg) {
        SummaSpitflatBodyDef floor_def = summa_spitflat_body_def_default();
        floor_def.type                 = SUMMA_SPITFLAT_BODY_STATIC;
        floor_def.shape =
            summa_spitflat_shape_segment(summa_spitflat_vec2(-20.0, 0.0), summa_spitflat_vec2(20.0, 0.0));
        (void)summa_spitflat_body_create(world, &floor_def);

        /* Hexagon + pentagon SAT collision */
        SummaSpitflatBodyDef hex_def = summa_spitflat_body_def_default();
        hex_def.shape                = make_regular_polygon(6u, 0.8);
        hex_def.position             = summa_spitflat_vec2(-3.0, 1.2);
        SummaSpitflatBodyId hex      = summa_spitflat_body_create(world, &hex_def);

        SummaSpitflatBodyDef pent_def = summa_spitflat_body_def_default();
        pent_def.shape                = make_regular_polygon(5u, 0.6);
        pent_def.position             = summa_spitflat_vec2(-2.9, 3.0);
        SummaSpitflatBodyId pent      = summa_spitflat_body_create(world, &pent_def);

        /* Horizontal capsule resting on segment floor, struck by falling circle */
        SummaSpitflatBodyDef cap_def = summa_spitflat_body_def_default();
        cap_def.shape =
            summa_spitflat_shape_capsule(summa_spitflat_vec2(-1.0, 0.0), summa_spitflat_vec2(1.0, 0.0), 0.4);
        cap_def.position        = summa_spitflat_vec2(4.0, 0.8);
        SummaSpitflatBodyId cap = summa_spitflat_body_create(world, &cap_def);

        SummaSpitflatBodyDef ball_def = summa_spitflat_body_def_default();
        ball_def.shape                = summa_spitflat_shape_circle(0.35, summa_spitflat_vec2_zero());
        ball_def.position             = summa_spitflat_vec2(4.0, 2.2);
        SummaSpitflatBodyId ball      = summa_spitflat_body_create(world, &ball_def);

        for (int i = 0; i < 180; i++) {
            summa_spitflat_world_step(world, 1.0 / 60.0);
        }

        SummaSpitflatVec2 p_hex  = summa_spitflat_body_get_position(world, hex);
        SummaSpitflatVec2 p_pent = summa_spitflat_body_get_position(world, pent);
        SUMMA_TEST_ASSERT(p_hex.y > 0.5 && p_hex.y < 1.2);
        SUMMA_TEST_ASSERT(p_pent.y > p_hex.y);

        SummaSpitflatVec2 p_cap  = summa_spitflat_body_get_position(world, cap);
        SummaSpitflatVec2 p_ball = summa_spitflat_body_get_position(world, ball);
        ASSERT_NEAR(0.4, p_cap.y, 0.05);
        ASSERT_NEAR(0.0, summa_spitflat_body_get_angle(world, cap), 0.1);
        SUMMA_TEST_ASSERT(p_ball.y > 0.25);
    }
}

void test_sleeping_and_waking(void) {
    SummaSpitflatWorldConfig cfg = summa_spitflat_world_config_default();
    cfg.gravity                  = summa_spitflat_vec2(0.0, -9.81);
    cfg.allow_sleeping           = true;
    cfg.sleep_time               = 0.3;
    SCOPED_WORLD(world, &cfg) {
        SummaSpitflatBodyDef floor_def = summa_spitflat_body_def_default();
        floor_def.type                 = SUMMA_SPITFLAT_BODY_STATIC;
        floor_def.shape                = summa_spitflat_shape_box(20.0, 0.5);
        floor_def.position             = summa_spitflat_vec2(0.0, -0.5);
        SummaSpitflatBodyId floor_id   = summa_spitflat_body_create(world, &floor_def);

        SummaSpitflatBodyDef bd = summa_spitflat_body_def_default();
        bd.shape                = summa_spitflat_shape_box(0.5, 0.5);
        bd.position             = summa_spitflat_vec2(0.0, 0.5);
        SummaSpitflatBodyId b1  = summa_spitflat_body_create(world, &bd);
        bd.position             = summa_spitflat_vec2(0.0, 1.5);
        SummaSpitflatBodyId b2  = summa_spitflat_body_create(world, &bd);

        for (int i = 0; i < 60; i++) {
            summa_spitflat_world_step(world, 1.0 / 60.0);
        }

        SUMMA_TEST_ASSERT(summa_spitflat_body_is_sleeping(world, b1));
        SUMMA_TEST_ASSERT(summa_spitflat_body_is_sleeping(world, b2));

        /* Fire projectile at b1 -> wakes both stacked boxes. */
        SummaSpitflatBodyDef proj_def = summa_spitflat_body_def_default();
        proj_def.shape                = summa_spitflat_shape_circle(0.3, summa_spitflat_vec2_zero());
        proj_def.position             = summa_spitflat_vec2(-1.5, 0.5);
        proj_def.linear_velocity      = summa_spitflat_vec2(12.0, 0.0);
        SummaSpitflatBodyId proj      = summa_spitflat_body_create(world, &proj_def);

        bool woke = false;
        for (int i = 0; i < 20; i++) {
            summa_spitflat_world_step(world, 1.0 / 60.0);
            if (!summa_spitflat_body_is_sleeping(world, b1) && !summa_spitflat_body_is_sleeping(world, b2)) {
                woke = true;
                break;
            }
        }
        SUMMA_TEST_ASSERT(woke);

        summa_spitflat_body_destroy(world, proj);
        summa_spitflat_body_set_transform(world, b1, summa_spitflat_vec2(0.0, 0.5), 0.0);
        summa_spitflat_body_set_linear_velocity(world, b1, summa_spitflat_vec2_zero());
        summa_spitflat_body_set_angular_velocity(world, b1, 0.0);
        summa_spitflat_body_set_transform(world, b2, summa_spitflat_vec2(0.0, 1.5), 0.0);
        summa_spitflat_body_set_linear_velocity(world, b2, summa_spitflat_vec2_zero());
        summa_spitflat_body_set_angular_velocity(world, b2, 0.0);

        for (int i = 0; i < 60; i++) {
            summa_spitflat_world_step(world, 1.0 / 60.0);
        }
        SUMMA_TEST_ASSERT(summa_spitflat_body_is_sleeping(world, b1));
        SUMMA_TEST_ASSERT(summa_spitflat_body_is_sleeping(world, b2));

        /* Destroying the floor wakes the sleeping stack so they fall. */
        summa_spitflat_body_destroy(world, floor_id);
        SUMMA_TEST_ASSERT(!summa_spitflat_body_is_sleeping(world, b1));
        SUMMA_TEST_ASSERT(!summa_spitflat_body_is_sleeping(world, b2));
        for (int i = 0; i < 20; i++) {
            summa_spitflat_world_step(world, 1.0 / 60.0);
        }
        SUMMA_TEST_ASSERT(summa_spitflat_body_get_position(world, b1).y < 0.0);
    }
}

void test_joints_all_five(void) {
    /* 1. Revolute joint with motor and angle limits */
    SummaSpitflatWorldConfig cfg = summa_spitflat_world_config_default();
    cfg.gravity                  = summa_spitflat_vec2_zero();
    SCOPED_WORLD(w_rev, &cfg) {
        SummaSpitflatBodyDef adef = summa_spitflat_body_def_default();
        adef.type                 = SUMMA_SPITFLAT_BODY_STATIC;
        adef.position             = summa_spitflat_vec2(0.0, 0.0);
        SummaSpitflatBodyId anc   = summa_spitflat_body_create(w_rev, &adef);

        SummaSpitflatBodyDef bdef = summa_spitflat_body_def_default();
        bdef.shape                = summa_spitflat_shape_box(1.0, 0.2);
        bdef.position             = summa_spitflat_vec2(1.0, 0.0);
        SummaSpitflatBodyId arm   = summa_spitflat_body_create(w_rev, &bdef);

        SummaSpitflatJointDef jdef        = summa_spitflat_joint_def_revolute(anc, arm, summa_spitflat_vec2(0.0, 0.0));
        jdef.as.revolute.enable_limit     = true;
        jdef.as.revolute.lower_angle      = -SUMMA_SPITFLAT_PI * 0.25;
        jdef.as.revolute.upper_angle      = SUMMA_SPITFLAT_PI * 0.25;
        jdef.as.revolute.enable_motor     = true;
        jdef.as.revolute.motor_speed      = 2.0;
        jdef.as.revolute.max_motor_torque = 50.0;
        SummaSpitflatJointId rev_id       = summa_spitflat_joint_create(w_rev, &jdef);

        for (int i = 0; i < 120; i++) {
            summa_spitflat_world_step(w_rev, 1.0 / 60.0);
        }

        ASSERT_NEAR(SUMMA_SPITFLAT_PI * 0.25, summa_spitflat_joint_get_revolute_angle(w_rev, rev_id), 0.03);
        SummaSpitflatVec2 arm_pin = summa_spitflat_transform_point(summa_spitflat_body_get_transform(w_rev, arm),
                                                                   summa_spitflat_vec2(-1.0, 0.0));
        ASSERT_NEAR(0.0, summa_spitflat_vec2_len(arm_pin), 0.02);
    }

    /* 2. Distance, 3. Spring, 4. Weld, 5. Mouse under gravity */
    SummaSpitflatWorldConfig gcfg = summa_spitflat_world_config_default();
    gcfg.gravity                  = summa_spitflat_vec2(0.0, -10.0);
    SCOPED_WORLD(w, &gcfg) {
        SummaSpitflatBodyDef sdef = summa_spitflat_body_def_default();
        sdef.type                 = SUMMA_SPITFLAT_BODY_STATIC;
        sdef.position             = summa_spitflat_vec2(0.0, 10.0);
        SummaSpitflatBodyId root  = summa_spitflat_body_create(w, &sdef);

        /* Distance pendulum */
        SummaSpitflatBodyDef ddef  = summa_spitflat_body_def_default();
        ddef.shape                 = summa_spitflat_shape_circle(0.4, summa_spitflat_vec2_zero());
        ddef.position              = summa_spitflat_vec2(3.0, 10.0);
        SummaSpitflatBodyId   pend = summa_spitflat_body_create(w, &ddef);
        SummaSpitflatJointDef dj   = summa_spitflat_joint_def_distance(
            root, pend, summa_spitflat_vec2(0.0, 10.0), summa_spitflat_vec2(3.0, 10.0));
        (void)summa_spitflat_joint_create(w, &dj);

        /* Spring mass */
        SummaSpitflatBodyDef sp_anc = sdef;
        sp_anc.position             = summa_spitflat_vec2(10.0, 10.0);
        SummaSpitflatBodyId  sa     = summa_spitflat_body_create(w, &sp_anc);
        SummaSpitflatBodyDef sbdef  = summa_spitflat_body_def_default();
        sbdef.position              = summa_spitflat_vec2(10.0, 8.0);
        SummaSpitflatBodyId   sb    = summa_spitflat_body_create(w, &sbdef);
        SummaSpitflatJointDef sj    = summa_spitflat_joint_def_spring(
            sa, sb, summa_spitflat_vec2(10.0, 10.0), summa_spitflat_vec2(10.0, 8.0), 3.0, 0.7);
        (void)summa_spitflat_joint_create(w, &sj);

        /* Weld two boxes */
        SummaSpitflatBodyDef wdef1 = summa_spitflat_body_def_default();
        wdef1.position             = summa_spitflat_vec2(-10.0, 5.0);
        wdef1.gravity_scale        = 0.0;
        SummaSpitflatBodyId  wa    = summa_spitflat_body_create(w, &wdef1);
        SummaSpitflatBodyDef wdef2 = wdef1;
        wdef2.position             = summa_spitflat_vec2(-9.0, 5.0);
        SummaSpitflatBodyId   wb   = summa_spitflat_body_create(w, &wdef2);
        SummaSpitflatJointDef wj   = summa_spitflat_joint_def_weld(wa, wb, summa_spitflat_vec2(-9.5, 5.0));
        (void)summa_spitflat_joint_create(w, &wj);
        summa_spitflat_body_apply_impulse_at_point(
            w, wb, summa_spitflat_vec2(0.0, 4.0), summa_spitflat_vec2(-8.5, 5.0));

        /* Mouse joint body */
        SummaSpitflatBodyDef mdef = summa_spitflat_body_def_default();
        mdef.position             = summa_spitflat_vec2(-20.0, 0.0);
        mdef.gravity_scale        = 0.0;
        SummaSpitflatBodyId   mb  = summa_spitflat_body_create(w, &mdef);
        SummaSpitflatJointDef mj =
            summa_spitflat_joint_def_mouse(mb, summa_spitflat_vec2(-17.0, 2.0), 200.0, 4.0, 0.9);
        SummaSpitflatJointId mjid = summa_spitflat_joint_create(w, &mj);

        for (int i = 0; i < 120; i++) {
            summa_spitflat_world_step(w, 1.0 / 60.0);
            double dist = summa_spitflat_vec2_dist(summa_spitflat_body_get_position(w, root),
                                                   summa_spitflat_body_get_position(w, pend));
            ASSERT_NEAR(3.0, dist, 0.04);
        }

        /* Spring equilibrium: sag = g / (2*pi*f)^2 */
        double omega    = SUMMA_SPITFLAT_TWO_PI * 3.0;
        double expected = 8.0 - (10.0 / (omega * omega));
        ASSERT_NEAR(expected, summa_spitflat_body_get_position(w, sb).y, 0.05);

        /* Weld maintains relative angle and separation after off-center impulse */
        double weld_ang_diff = fabs(summa_spitflat_body_get_angle(w, wb) - summa_spitflat_body_get_angle(w, wa));
        double weld_dist =
            summa_spitflat_vec2_dist(summa_spitflat_body_get_position(w, wa), summa_spitflat_body_get_position(w, wb));
        SUMMA_TEST_ASSERT(weld_ang_diff < 0.03);
        ASSERT_NEAR(1.0, weld_dist, 0.03);

        /* Mouse reached target 1, then move target to (-22.0, 4.0) */
        SummaSpitflatVec2 pm1 = summa_spitflat_body_get_position(w, mb);
        ASSERT_NEAR(-17.0, pm1.x, 0.05);
        ASSERT_NEAR(2.0, pm1.y, 0.05);

        summa_spitflat_joint_set_target(w, mjid, summa_spitflat_vec2(-22.0, 4.0));
        for (int i = 0; i < 120; i++) {
            summa_spitflat_world_step(w, 1.0 / 60.0);
        }
        SummaSpitflatVec2 pm2 = summa_spitflat_body_get_position(w, mb);
        ASSERT_NEAR(-22.0, pm2.x, 0.05);
        ASSERT_NEAR(4.0, pm2.y, 0.05);
    }
}

void test_collision_filtering(void) {
    SummaSpitflatWorldConfig cfg = summa_spitflat_world_config_default();
    SCOPED_WORLD(world, &cfg) {
        SummaSpitflatBodyDef floor_def = summa_spitflat_body_def_default();
        floor_def.type                 = SUMMA_SPITFLAT_BODY_STATIC;
        floor_def.shape                = summa_spitflat_shape_box(20.0, 0.5);
        floor_def.position             = summa_spitflat_vec2(0.0, -0.5);
        floor_def.category_bits        = 0x0001u;
        floor_def.mask_bits            = 0xFFFFu;
        (void)summa_spitflat_body_create(world, &floor_def);

        SummaSpitflatBodyDef b1_def = summa_spitflat_body_def_default();
        b1_def.position             = summa_spitflat_vec2(-2.0, 2.0);
        b1_def.category_bits        = 0x0002u;
        b1_def.mask_bits            = 0x0001u; /* collides with floor only */
        SummaSpitflatBodyId b1      = summa_spitflat_body_create(world, &b1_def);

        SummaSpitflatBodyDef b2_def = summa_spitflat_body_def_default();
        b2_def.position             = summa_spitflat_vec2(2.0, 2.0);
        b2_def.category_bits        = 0x0004u;
        b2_def.mask_bits            = 0x0000u; /* collides with nothing */
        SummaSpitflatBodyId b2      = summa_spitflat_body_create(world, &b2_def);

        for (int i = 0; i < 60; i++) {
            summa_spitflat_world_step(world, 1.0 / 60.0);
        }

        SUMMA_TEST_ASSERT(summa_spitflat_body_get_position(world, b1).y > 0.4);
        SUMMA_TEST_ASSERT(summa_spitflat_body_get_position(world, b2).y < -1.0);
    }
}

void test_sensors_and_contact_events(void) {
    SummaSpitflatWorldConfig cfg = summa_spitflat_world_config_default();
    cfg.gravity                  = summa_spitflat_vec2_zero();
    SCOPED_WORLD(world, &cfg) {
        SummaSpitflatBodyDef sens_def = summa_spitflat_body_def_default();
        sens_def.type                 = SUMMA_SPITFLAT_BODY_STATIC;
        sens_def.shape                = summa_spitflat_shape_box(1.0, 1.0);
        sens_def.position             = summa_spitflat_vec2(0.0, 0.0);
        sens_def.is_sensor            = true;
        (void)summa_spitflat_body_create(world, &sens_def);

        SummaSpitflatBodyDef mover_def = summa_spitflat_body_def_default();
        mover_def.shape                = summa_spitflat_shape_circle(0.25, summa_spitflat_vec2_zero());
        mover_def.position             = summa_spitflat_vec2(-2.0, 0.0);
        mover_def.linear_velocity      = summa_spitflat_vec2(6.0, 0.0);
        SummaSpitflatBodyId mover      = summa_spitflat_body_create(world, &mover_def);

        int saw_begin = 0;
        int saw_stay  = 0;
        int saw_end   = 0;

        for (int i = 0; i < 50; i++) {
            summa_spitflat_world_step(world, 1.0 / 60.0);
            uint32_t                         ev_count = 0u;
            const SummaSpitflatContactEvent* evs      = summa_spitflat_world_get_events(world, &ev_count);
            for (uint32_t k = 0u; k < ev_count; k++) {
                SUMMA_TEST_ASSERT(evs[k].is_sensor);
                if (evs[k].type == SUMMA_SPITFLAT_EVENT_BEGIN) {
                    saw_begin++;
                } else if (evs[k].type == SUMMA_SPITFLAT_EVENT_STAY) {
                    saw_stay++;
                } else if (evs[k].type == SUMMA_SPITFLAT_EVENT_END) {
                    saw_end++;
                }
            }
        }

        SUMMA_TEST_ASSERT_EQ(1, saw_begin);
        SUMMA_TEST_ASSERT(saw_stay > 1);
        SUMMA_TEST_ASSERT_EQ(1, saw_end);
        /* Sensor never deflects or slows the moving body. */
        ASSERT_NEAR(6.0, summa_spitflat_body_get_linear_velocity(world, mover).x, 1e-12);
    }
}

void test_spatial_queries(void) {
    SummaSpitflatWorldConfig cfg = summa_spitflat_world_config_default();
    SCOPED_WORLD(world, &cfg) {
        SummaSpitflatBodyDef d = summa_spitflat_body_def_default();
        d.type                 = SUMMA_SPITFLAT_BODY_STATIC;

        d.shape               = summa_spitflat_shape_circle(1.0, summa_spitflat_vec2_zero());
        d.position            = summa_spitflat_vec2(0.0, 0.0);
        d.category_bits       = 0x0001u;
        SummaSpitflatBodyId c = summa_spitflat_body_create(world, &d);

        d.shape               = summa_spitflat_shape_box(1.0, 1.0);
        d.position            = summa_spitflat_vec2(5.0, 0.0);
        d.category_bits       = 0x0002u;
        SummaSpitflatBodyId b = summa_spitflat_body_create(world, &d);

        d.shape    = summa_spitflat_shape_capsule(summa_spitflat_vec2(0.0, -1.0), summa_spitflat_vec2(0.0, 1.0), 0.5);
        d.position = summa_spitflat_vec2(10.0, 0.0);
        d.category_bits         = 0x0001u;
        SummaSpitflatBodyId cap = summa_spitflat_body_create(world, &d);

        d.shape                  = make_regular_polygon(5u, 1.0);
        d.position               = summa_spitflat_vec2(15.0, 0.0);
        d.category_bits          = 0x0001u;
        SummaSpitflatBodyId poly = summa_spitflat_body_create(world, &d);

        SummaSpitflatRaycastHit hit = {};
        SUMMA_TEST_ASSERT(summa_spitflat_raycast_closest(
            world, summa_spitflat_vec2(-5.0, 0.0), summa_spitflat_vec2(1.0, 0.0), 30.0, 0xFFFFu, &hit));
        SUMMA_TEST_ASSERT(summa_spitflat_body_id_eq(c, hit.body));
        ASSERT_NEAR(4.0, hit.distance, 1e-6);
        ASSERT_NEAR(-1.0, hit.normal.x, 1e-6);
        ASSERT_NEAR(0.0, hit.normal.y, 1e-6);

        /* Raycast filtered only to box (cat 0x0002) */
        SUMMA_TEST_ASSERT(summa_spitflat_raycast_closest(
            world, summa_spitflat_vec2(-5.0, 0.0), summa_spitflat_vec2(1.0, 0.0), 30.0, 0x0002u, &hit));
        SUMMA_TEST_ASSERT(summa_spitflat_body_id_eq(b, hit.body));
        ASSERT_NEAR(9.0, hit.distance, 1e-6);

        /* Raycast all returns hits sorted ascending by distance */
        SummaSpitflatRaycastHit all[8] = {};
        uint32_t                nhits  = summa_spitflat_raycast_all(
            world, summa_spitflat_vec2(-5.0, 0.0), summa_spitflat_vec2(1.0, 0.0), 30.0, 0xFFFFu, all, 8u);
        SUMMA_TEST_ASSERT_EQ(4u, nhits);
        SUMMA_TEST_ASSERT(summa_spitflat_body_id_eq(c, all[0].body));
        SUMMA_TEST_ASSERT(summa_spitflat_body_id_eq(b, all[1].body));
        SUMMA_TEST_ASSERT(summa_spitflat_body_id_eq(cap, all[2].body));
        SUMMA_TEST_ASSERT(summa_spitflat_body_id_eq(poly, all[3].body));

        /* Point queries */
        SummaSpitflatBodyId pts[4] = {};
        SUMMA_TEST_ASSERT_EQ(1u, summa_spitflat_query_point(world, summa_spitflat_vec2(10.2, 0.8), 0xFFFFu, pts, 4u));
        SUMMA_TEST_ASSERT(summa_spitflat_body_id_eq(cap, pts[0]));
        SUMMA_TEST_ASSERT_EQ(1u, summa_spitflat_query_point(world, summa_spitflat_vec2(15.0, 0.0), 0xFFFFu, pts, 4u));
        SUMMA_TEST_ASSERT(summa_spitflat_body_id_eq(poly, pts[0]));

        /* AABB query */
        SummaSpitflatAabb qbox =
            summa_spitflat_aabb_make(summa_spitflat_vec2(4.0, -2.0), summa_spitflat_vec2(11.0, 2.0));
        SummaSpitflatBodyId found[8] = {};
        uint32_t            nf       = summa_spitflat_query_aabb(world, qbox, 0x0001u, found, 8u);
        SUMMA_TEST_ASSERT_EQ(1u, nf);
        SUMMA_TEST_ASSERT(summa_spitflat_body_id_eq(cap, found[0]));
    }
}

void test_world_vertices_aabb_and_generational_handles(void) {
    SummaSpitflatWorldConfig cfg = summa_spitflat_world_config_default();
    SCOPED_WORLD(world, &cfg) {
        SummaSpitflatBodyDef bd = summa_spitflat_body_def_default();
        bd.type                 = SUMMA_SPITFLAT_BODY_STATIC;
        bd.shape                = summa_spitflat_shape_box(2.0, 1.0);
        bd.position             = summa_spitflat_vec2(3.0, 4.0);
        bd.angle                = SUMMA_SPITFLAT_PI * 0.5;
        SummaSpitflatBodyId id1 = summa_spitflat_body_create(world, &bd);

        SummaSpitflatVec2 verts[8] = {};
        uint32_t          nv       = summa_spitflat_body_get_world_vertices(world, id1, verts, 8u);
        SUMMA_TEST_ASSERT_EQ(4u, nv);
        /* Local (-2, -1) rotated 90 deg CCW -> (1, -2) + (3, 4) = (4, 2) */
        ASSERT_NEAR(4.0, verts[0].x, 1e-9);
        ASSERT_NEAR(2.0, verts[0].y, 1e-9);

        SummaSpitflatAabb ab = summa_spitflat_body_get_aabb(world, id1);
        ASSERT_NEAR(2.0, ab.min.x, 1e-9);
        ASSERT_NEAR(2.0, ab.min.y, 1e-9);
        ASSERT_NEAR(4.0, ab.max.x, 1e-9);
        ASSERT_NEAR(6.0, ab.max.y, 1e-9);

        SUMMA_TEST_ASSERT(summa_spitflat_body_is_valid(world, id1));
        summa_spitflat_body_destroy(world, id1);
        SUMMA_TEST_ASSERT(!summa_spitflat_body_is_valid(world, id1));

        SummaSpitflatBodyId id2 = summa_spitflat_body_create(world, &bd);
        SUMMA_TEST_ASSERT(summa_spitflat_body_is_valid(world, id2));
        SUMMA_TEST_ASSERT(!summa_spitflat_body_is_valid(world, id1));
        SUMMA_TEST_ASSERT_EQ(id1.index, id2.index);
        SUMMA_TEST_ASSERT(id1.generation != id2.generation);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("spitflat", argc, argv);
    SUMMA_TEST_RUN(test_math_and_shapes);
    SUMMA_TEST_RUN(test_gravity_kinematics);
    SUMMA_TEST_RUN(test_bounce_restitution);
    SUMMA_TEST_RUN(test_box_tower_stability);
    SUMMA_TEST_RUN(test_slope_friction);
    SUMMA_TEST_RUN(test_convex_polygon_and_capsule_collisions);
    SUMMA_TEST_RUN(test_sleeping_and_waking);
    SUMMA_TEST_RUN(test_joints_all_five);
    SUMMA_TEST_RUN(test_collision_filtering);
    SUMMA_TEST_RUN(test_sensors_and_contact_events);
    SUMMA_TEST_RUN(test_spatial_queries);
    SUMMA_TEST_RUN(test_world_vertices_aabb_and_generational_handles);
    return summa_test_end();
}
