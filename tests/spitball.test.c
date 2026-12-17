#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#define SUMMA_SPITBALL_IMPLEMENTATION
#include <summa/spitball/spitball.h>
#include <summa/spitball/spitball.h> /* verify include guard */

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef SummaSpitballWorld* SummaSpitballWorldPtr;

#define SCOPED_WORLD(var, init) SUMMA_TEST_SCOPED_VALUE(SummaSpitballWorldPtr, var, init, summa_spitball_world_destroy)

static bool approx_f(const float a, const float b, const float eps) {
    return fabsf(a - b) <= eps;
}

static SummaSpitballBodyId add_ground_plane(SummaSpitballWorld* const world, const float friction) {
    SummaSpitballBodyDesc d = summa_spitball_body_desc_default();
    d.type                  = SUMMA_SPITBALL_BODY_STATIC;
    d.shape                 = summa_spitball_shape_plane(summa_spitball_vec3(0.0f, 1.0f, 0.0f), 0.0f);
    d.friction              = friction;
    d.restitution           = 0.0f;
    return summa_spitball_world_create_body(world, &d);
}

void test_math_primitives(void) {
    const SummaSpitballVec3 a = summa_spitball_vec3(1.0f, 2.0f, 3.0f);
    const SummaSpitballVec3 b = summa_spitball_vec3(4.0f, -5.0f, 6.0f);
    const SummaSpitballVec3 s = summa_spitball_vec3_add(a, b);
    SUMMA_TEST_ASSERT(approx_f(s.x, 5.0f, 1e-6f));
    SUMMA_TEST_ASSERT(approx_f(s.y, -3.0f, 1e-6f));
    SUMMA_TEST_ASSERT(approx_f(s.z, 9.0f, 1e-6f));
    SUMMA_TEST_ASSERT(approx_f(summa_spitball_vec3_dot(a, b), 12.0f, 1e-6f));

    const SummaSpitballVec3 cr =
        summa_spitball_vec3_cross(summa_spitball_vec3(1.0f, 0.0f, 0.0f), summa_spitball_vec3(0.0f, 1.0f, 0.0f));
    SUMMA_TEST_ASSERT(approx_f(cr.x, 0.0f, 1e-6f));
    SUMMA_TEST_ASSERT(approx_f(cr.y, 0.0f, 1e-6f));
    SUMMA_TEST_ASSERT(approx_f(cr.z, 1.0f, 1e-6f));

    SummaSpitballVec3 t0 = {};
    SummaSpitballVec3 t1 = {};
    summa_spitball_vec3_orthonormal_basis(summa_spitball_vec3(0.0f, 1.0f, 0.0f), &t0, &t1);
    SUMMA_TEST_ASSERT(approx_f(summa_spitball_vec3_length(t0), 1.0f, 1e-5f));
    SUMMA_TEST_ASSERT(approx_f(summa_spitball_vec3_length(t1), 1.0f, 1e-5f));
    SUMMA_TEST_ASSERT(approx_f(summa_spitball_vec3_dot(t0, t1), 0.0f, 1e-5f));

    const SummaSpitballQuat qy =
        summa_spitball_quat_from_axis_angle(summa_spitball_vec3(0.0f, 1.0f, 0.0f), SUMMA_SPITBALL_PI * 0.5f);
    const SummaSpitballVec3 rot_x = summa_spitball_quat_rotate_vec3(qy, summa_spitball_vec3(1.0f, 0.0f, 0.0f));
    SUMMA_TEST_ASSERT(approx_f(rot_x.x, 0.0f, 1e-5f));
    SUMMA_TEST_ASSERT(approx_f(rot_x.y, 0.0f, 1e-5f));
    SUMMA_TEST_ASSERT(approx_f(rot_x.z, -1.0f, 1e-5f));

    const SummaSpitballQuat qe   = summa_spitball_quat_from_euler(0.0f, SUMMA_SPITBALL_PI * 0.5f, 0.0f);
    const SummaSpitballVec3 rot2 = summa_spitball_quat_rotate_vec3(qe, summa_spitball_vec3(1.0f, 0.0f, 0.0f));
    SUMMA_TEST_ASSERT(approx_f(rot2.z, -1.0f, 1e-5f));

    SummaSpitballQuat q_int = summa_spitball_quat_identity();
    for (int i = 0; i < 60; i++) {
        q_int = summa_spitball_quat_integrate(q_int, summa_spitball_vec3(0.0f, SUMMA_SPITBALL_PI, 0.0f), 1.0f / 60.0f);
    }
    const SummaSpitballVec3 flipped = summa_spitball_quat_rotate_vec3(q_int, summa_spitball_vec3(1.0f, 0.0f, 0.0f));
    SUMMA_TEST_ASSERT(approx_f(flipped.x, -1.0f, 1e-4f));

    const SummaSpitballMat3 m = {
        .cols =
            {
                summa_spitball_vec3(2.0f, 0.0f, 0.0f),
                summa_spitball_vec3(0.0f, 4.0f, 0.0f),
                summa_spitball_vec3(0.0f, 0.0f, 5.0f),
            },
    };
    SummaSpitballMat3 inv_m = {};
    SUMMA_TEST_ASSERT(summa_spitball_mat3_inverse(m, &inv_m));
    const SummaSpitballMat3 id = summa_spitball_mat3_mul(m, inv_m);
    SUMMA_TEST_ASSERT(approx_f(id.cols[0].x, 1.0f, 1e-5f));
    SUMMA_TEST_ASSERT(approx_f(id.cols[1].y, 1.0f, 1e-5f));
    SUMMA_TEST_ASSERT(approx_f(id.cols[2].z, 1.0f, 1e-5f));

    const SummaSpitballTransform xf = {
        .position = summa_spitball_vec3(3.0f, -2.0f, 7.0f),
        .rotation = qy,
    };
    const SummaSpitballMat4 mat4 = summa_spitball_transform_to_mat4(xf);
    SUMMA_TEST_ASSERT(approx_f(mat4.m[12], 3.0f, 1e-6f));
    SUMMA_TEST_ASSERT(approx_f(mat4.m[13], -2.0f, 1e-6f));
    SUMMA_TEST_ASSERT(approx_f(mat4.m[14], 7.0f, 1e-6f));
    SUMMA_TEST_ASSERT(approx_f(mat4.m[15], 1.0f, 1e-6f));
    const SummaSpitballVec3 p4 = summa_spitball_mat4_transform_point(mat4, summa_spitball_vec3(1.0f, 0.0f, 0.0f));
    SUMMA_TEST_ASSERT(approx_f(p4.x, 3.0f, 1e-5f));
    SUMMA_TEST_ASSERT(approx_f(p4.y, -2.0f, 1e-5f));
    SUMMA_TEST_ASSERT(approx_f(p4.z, 6.0f, 1e-5f));

    const SummaSpitballAabb ab1 = {.min = summa_spitball_vec3(-1.0f, -1.0f, -1.0f),
                                   .max = summa_spitball_vec3(1.0f, 1.0f, 1.0f)};
    const SummaSpitballAabb ab2 = {.min = summa_spitball_vec3(0.5f, 0.5f, 0.5f),
                                   .max = summa_spitball_vec3(2.0f, 2.0f, 2.0f)};
    SUMMA_TEST_ASSERT(summa_spitball_aabb_overlap(ab1, ab2));
    const SummaSpitballAabb uni = summa_spitball_aabb_union(ab1, ab2);
    SUMMA_TEST_ASSERT(approx_f(uni.max.x, 2.0f, 1e-6f));
}

void test_shapes_mass_and_handles(void) {
    const SummaSpitballShape     sph  = summa_spitball_shape_sphere(2.0f);
    const SummaSpitballMassProps mp_s = summa_spitball_shape_compute_mass_explicit(&sph, 5.0f);
    SUMMA_TEST_ASSERT(approx_f(mp_s.mass, 5.0f, 1e-5f));
    SUMMA_TEST_ASSERT(approx_f(mp_s.local_inertia.cols[0].x, 0.4f * 5.0f * 4.0f, 1e-4f));

    const SummaSpitballShape     box  = summa_spitball_shape_box(summa_spitball_vec3(0.5f, 1.0f, 1.5f));
    const SummaSpitballMassProps mp_b = summa_spitball_shape_compute_mass_explicit(&box, 3.0f);
    SUMMA_TEST_ASSERT(approx_f(mp_b.local_inertia.cols[0].x, 1.0f + 2.25f, 1e-4f));
    SUMMA_TEST_ASSERT(approx_f(mp_b.local_inertia.cols[1].y, 0.25f + 2.25f, 1e-4f));
    SUMMA_TEST_ASSERT(approx_f(mp_b.local_inertia.cols[2].z, 0.25f + 1.0f, 1e-4f));

    const SummaSpitballShape     cap  = summa_spitball_shape_capsule(0.5f, 1.0f);
    const SummaSpitballMassProps mp_c = summa_spitball_shape_compute_mass(&cap, 2.0f);
    SUMMA_TEST_ASSERT(mp_c.mass > 0.0f && mp_c.local_inv_inertia.cols[1].y > 0.0f);

    const SummaSpitballShape     pln  = summa_spitball_shape_plane(summa_spitball_vec3(0.0f, 1.0f, 0.0f), 0.0f);
    const SummaSpitballMassProps mp_p = summa_spitball_shape_compute_mass(&pln, 1.0f);
    SUMMA_TEST_ASSERT(approx_f(mp_p.inv_mass, 0.0f, 1e-6f));

    /* Octahedron convex hull: exact volume = (4/3)*r^3 for vertices (+/-1,0,0), (0,+/-1,0), (0,0,+/-1). */
    const SummaSpitballVec3 oct_verts[6] = {
        summa_spitball_vec3(1.0f, 0.0f, 0.0f),
        summa_spitball_vec3(-1.0f, 0.0f, 0.0f),
        summa_spitball_vec3(0.0f, 1.0f, 0.0f),
        summa_spitball_vec3(0.0f, -1.0f, 0.0f),
        summa_spitball_vec3(0.0f, 0.0f, 1.0f),
        summa_spitball_vec3(0.0f, 0.0f, -1.0f),
    };
    const SummaSpitballShape     oct  = summa_spitball_shape_convex_hull(oct_verts, 6u);
    const SummaSpitballMassProps mp_o = summa_spitball_shape_compute_mass(&oct, 1.0f);
    SUMMA_TEST_ASSERT(approx_f(oct.as.hull.volume, 4.0f / 3.0f, 1e-3f));
    SUMMA_TEST_ASSERT(approx_f(mp_o.mass, 4.0f / 3.0f, 1e-3f));
    SUMMA_TEST_ASSERT(approx_f(oct.as.hull.centroid.x, 0.0f, 1e-4f));

    const SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        SummaSpitballBodyDesc     d   = summa_spitball_body_desc_default();
        const SummaSpitballBodyId id1 = summa_spitball_world_create_body(world, &d);
        SUMMA_TEST_ASSERT(summa_spitball_body_is_valid(world, id1));
        SUMMA_TEST_ASSERT_EQ((size_t)1u, summa_spitball_world_body_count(world));

        SUMMA_TEST_ASSERT(summa_spitball_world_destroy_body(world, id1));
        SUMMA_TEST_ASSERT(!summa_spitball_body_is_valid(world, id1));
        SUMMA_TEST_ASSERT_EQ((size_t)0u, summa_spitball_world_body_count(world));

        const SummaSpitballBodyId id2 = summa_spitball_world_create_body(world, &d);
        SUMMA_TEST_ASSERT(summa_spitball_body_is_valid(world, id2));
        SUMMA_TEST_ASSERT(!summa_spitball_body_is_valid(world, id1));
        SUMMA_TEST_ASSERT(!summa_spitball_body_id_eq(id1, id2));
    }
}

void test_free_fall_analytical(void) {
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    cfg.allow_sleeping           = false;
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        SummaSpitballBodyDesc d        = summa_spitball_body_desc_default();
        d.position                     = summa_spitball_vec3(0.0f, 20.0f, 0.0f);
        d.linear_damping               = 0.0f;
        const SummaSpitballBodyId ball = summa_spitball_world_create_body(world, &d);

        const float dt = 1.0f / 120.0f;
        for (int i = 0; i < 120; i++) {
            summa_spitball_world_step(world, dt);
        }
        const float             t          = 1.0f;
        const float             expected_y = 20.0f - 0.5f * 9.81f * t * t;
        const SummaSpitballVec3 pos        = summa_spitball_body_get_position(world, ball);
        const SummaSpitballVec3 vel        = summa_spitball_body_get_linear_velocity(world, ball);
        SUMMA_TEST_ASSERT(approx_f(vel.y, -9.81f, 1e-3f));
        SUMMA_TEST_ASSERT(approx_f(pos.y, expected_y, 0.06f));
    }
}

void test_restitution_bounce(void) {
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    cfg.substeps                 = 2u;
    cfg.allow_sleeping           = false;
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        add_ground_plane(world, 0.5f);

        SummaSpitballBodyDesc db         = summa_spitball_body_desc_default();
        db.shape                         = summa_spitball_shape_sphere(0.5f);
        db.position                      = summa_spitball_vec3(-2.0f, 4.5f, 0.0f);
        db.linear_damping                = 0.0f;
        db.restitution                   = 1.0f;
        const SummaSpitballBodyId bouncy = summa_spitball_world_create_body(world, &db);

        SummaSpitballBodyDesc dd       = db;
        dd.position                    = summa_spitball_vec3(2.0f, 4.5f, 0.0f);
        dd.restitution                 = 0.0f;
        const SummaSpitballBodyId dead = summa_spitball_world_create_body(world, &dd);

        float max_y_bouncy_after_hit = 0.0f;
        float max_y_dead_after_hit   = 0.0f;
        bool  bouncy_hit             = false;
        bool  dead_hit               = false;

        for (int i = 0; i < 180; i++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
            const SummaSpitballVec3 pb = summa_spitball_body_get_position(world, bouncy);
            const SummaSpitballVec3 vb = summa_spitball_body_get_linear_velocity(world, bouncy);
            if (!bouncy_hit && vb.y > 0.5f) {
                bouncy_hit = true;
            }
            if (bouncy_hit && pb.y > max_y_bouncy_after_hit) {
                max_y_bouncy_after_hit = pb.y;
            }

            const SummaSpitballVec3 pd = summa_spitball_body_get_position(world, dead);
            if (pd.y <= 0.55f) {
                dead_hit = true;
            }
            if (dead_hit && pd.y > max_y_dead_after_hit) {
                max_y_dead_after_hit = pd.y;
            }
        }

        SUMMA_TEST_ASSERT(bouncy_hit);
        SUMMA_TEST_ASSERT(max_y_bouncy_after_hit > 4.0f);
        SUMMA_TEST_ASSERT(max_y_dead_after_hit < 0.60f);
        SUMMA_TEST_ASSERT(approx_f(summa_spitball_body_get_position(world, dead).y, 0.5f, 0.02f));
    }
}

void test_box_stack_stability(void) {
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    cfg.allow_sleeping           = false;
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        add_ground_plane(world, 0.8f);

        SummaSpitballBodyId boxes[4] = {};
        for (uint32_t i = 0u; i < 4u; i++) {
            SummaSpitballBodyDesc d = summa_spitball_body_desc_default();
            d.shape                 = summa_spitball_shape_box(summa_spitball_vec3(0.5f, 0.5f, 0.5f));
            d.position              = summa_spitball_vec3(0.0f, 0.5f + (float)i * 1.0f, 0.0f);
            d.friction              = 0.8f;
            d.restitution           = 0.0f;
            boxes[i]                = summa_spitball_world_create_body(world, &d);
        }

        for (int step = 0; step < 300; step++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }

        for (uint32_t i = 0u; i < 4u; i++) {
            const SummaSpitballVec3 p = summa_spitball_body_get_position(world, boxes[i]);
            const SummaSpitballVec3 v = summa_spitball_body_get_linear_velocity(world, boxes[i]);
            SUMMA_TEST_ASSERT(approx_f(p.y, 0.5f + (float)i * 1.0f, 0.05f));
            SUMMA_TEST_ASSERT(fabsf(p.x) < 0.05f);
            SUMMA_TEST_ASSERT(fabsf(p.z) < 0.05f);
            SUMMA_TEST_ASSERT(summa_spitball_vec3_length(v) < 0.05f);
        }

        size_t                              m_count = 0u;
        const SummaSpitballContactManifold* ms      = summa_spitball_world_get_manifolds(world, &m_count);
        SUMMA_TEST_ASSERT(m_count >= 4u);
        bool saw_multipoint = false;
        for (size_t i = 0u; i < m_count; i++) {
            if (ms[i].point_count >= 4u) {
                saw_multipoint = true;
                break;
            }
        }
        SUMMA_TEST_ASSERT(saw_multipoint);
    }
}

void test_inclined_plane_friction(void) {
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    cfg.allow_sleeping           = false;
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        const float             angle = 30.0f * (SUMMA_SPITBALL_PI / 180.0f);
        const SummaSpitballQuat ramp_rot =
            summa_spitball_quat_from_axis_angle(summa_spitball_vec3(0.0f, 0.0f, 1.0f), -angle);

        SummaSpitballBodyDesc dr = summa_spitball_body_desc_default();
        dr.type                  = SUMMA_SPITBALL_BODY_STATIC;
        dr.shape                 = summa_spitball_shape_box(summa_spitball_vec3(6.0f, 0.25f, 4.0f));
        dr.position              = summa_spitball_vec3(0.0f, 0.0f, 0.0f);
        dr.rotation              = ramp_rot;
        dr.friction              = 1.0f;
        summa_spitball_world_create_body(world, &dr);

        const SummaSpitballVec3 up_n =
            summa_spitball_quat_rotate_vec3(ramp_rot, summa_spitball_vec3(0.0f, 1.0f, 0.0f));
        const SummaSpitballVec3 box_base = summa_spitball_vec3_scale(up_n, 0.5f);

        SummaSpitballBodyDesc ds      = summa_spitball_body_desc_default();
        ds.shape                      = summa_spitball_shape_box(summa_spitball_vec3(0.25f, 0.25f, 0.25f));
        ds.rotation                   = ramp_rot;
        ds.position                   = summa_spitball_vec3_add(box_base, summa_spitball_vec3(0.0f, 0.0f, -1.5f));
        ds.friction                   = 0.04f;
        const SummaSpitballBodyId icy = summa_spitball_world_create_body(world, &ds);

        SummaSpitballBodyDesc dg         = ds;
        dg.position                      = summa_spitball_vec3_add(box_base, summa_spitball_vec3(0.0f, 0.0f, 1.5f));
        dg.friction                      = 0.95f;
        const SummaSpitballBodyId grippy = summa_spitball_world_create_body(world, &dg);

        const SummaSpitballVec3 start_icy    = summa_spitball_body_get_position(world, icy);
        const SummaSpitballVec3 start_grippy = summa_spitball_body_get_position(world, grippy);

        for (int i = 0; i < 120; i++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }

        const float icy_slide = summa_spitball_vec3_distance(start_icy, summa_spitball_body_get_position(world, icy));
        const float grippy_slide =
            summa_spitball_vec3_distance(start_grippy, summa_spitball_body_get_position(world, grippy));
        SUMMA_TEST_ASSERT(icy_slide > 1.5f);
        SUMMA_TEST_ASSERT(grippy_slide < 0.08f);
    }
}

void test_convex_hull_gjk_epa(void) {
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        add_ground_plane(world, 0.7f);

        const SummaSpitballVec3 oct_verts[6] = {
            summa_spitball_vec3(0.6f, 0.0f, 0.0f),
            summa_spitball_vec3(-0.6f, 0.0f, 0.0f),
            summa_spitball_vec3(0.0f, 0.6f, 0.0f),
            summa_spitball_vec3(0.0f, -0.6f, 0.0f),
            summa_spitball_vec3(0.0f, 0.0f, 0.6f),
            summa_spitball_vec3(0.0f, 0.0f, -0.6f),
        };
        const SummaSpitballVec3 tet_verts[4] = {
            summa_spitball_vec3(0.0f, 0.6f, 0.0f),
            summa_spitball_vec3(-0.5f, -0.3f, 0.5f),
            summa_spitball_vec3(0.5f, -0.3f, 0.5f),
            summa_spitball_vec3(0.0f, -0.3f, -0.5f),
        };

        SummaSpitballBodyDesc db           = summa_spitball_body_desc_default();
        db.shape                           = summa_spitball_shape_box(summa_spitball_vec3(0.8f, 0.4f, 0.8f));
        db.position                        = summa_spitball_vec3(0.0f, 0.4f, 0.0f);
        const SummaSpitballBodyId base_box = summa_spitball_world_create_body(world, &db);

        SummaSpitballBodyDesc dh      = summa_spitball_body_desc_default();
        dh.shape                      = summa_spitball_shape_convex_hull(oct_verts, 6u);
        dh.position                   = summa_spitball_vec3(0.0f, 2.0f, 0.0f);
        dh.rotation                   = summa_spitball_quat_from_euler(0.2f, 0.3f, 0.1f);
        const SummaSpitballBodyId oct = summa_spitball_world_create_body(world, &dh);

        SummaSpitballBodyDesc dt      = summa_spitball_body_desc_default();
        dt.shape                      = summa_spitball_shape_convex_hull(tet_verts, 4u);
        dt.position                   = summa_spitball_vec3(0.0f, 3.6f, 0.0f);
        const SummaSpitballBodyId tet = summa_spitball_world_create_body(world, &dt);

        for (int i = 0; i < 180; i++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }

        const SummaSpitballVec3 pb = summa_spitball_body_get_position(world, base_box);
        const SummaSpitballVec3 po = summa_spitball_body_get_position(world, oct);
        const SummaSpitballVec3 pt = summa_spitball_body_get_position(world, tet);
        SUMMA_TEST_ASSERT(pb.y >= 0.35f && pb.y <= 0.45f);
        SUMMA_TEST_ASSERT(po.y >= 0.25f && po.y < 3.0f);
        SUMMA_TEST_ASSERT(pt.y >= 0.20f && pt.y < 4.0f);
    }
}

void test_capsule_collisions(void) {
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        add_ground_plane(world, 0.6f);

        /* Horizontal capsule lying on ground plane. */
        SummaSpitballBodyDesc dc1 = summa_spitball_body_desc_default();
        dc1.shape                 = summa_spitball_shape_capsule(0.3f, 0.6f);
        dc1.position              = summa_spitball_vec3(0.0f, 0.5f, 0.0f);
        dc1.rotation =
            summa_spitball_quat_from_axis_angle(summa_spitball_vec3(0.0f, 0.0f, 1.0f), SUMMA_SPITBALL_PI * 0.5f);
        const SummaSpitballBodyId cap1 = summa_spitball_world_create_body(world, &dc1);

        /* Second horizontal capsule falling onto cap1. */
        SummaSpitballBodyDesc dc2      = dc1;
        dc2.position                   = summa_spitball_vec3(0.0f, 1.6f, 0.0f);
        const SummaSpitballBodyId cap2 = summa_spitball_world_create_body(world, &dc2);

        /* Dynamic sphere resting on a static box, and a dynamic sphere hitting a static capsule. */
        SummaSpitballBodyDesc dbox = summa_spitball_body_desc_default();
        dbox.type                  = SUMMA_SPITBALL_BODY_STATIC;
        dbox.shape                 = summa_spitball_shape_box(summa_spitball_vec3(0.8f, 0.4f, 0.8f));
        dbox.position              = summa_spitball_vec3(5.0f, 0.4f, 0.0f);
        summa_spitball_world_create_body(world, &dbox);

        SummaSpitballBodyDesc dsph           = summa_spitball_body_desc_default();
        dsph.shape                           = summa_spitball_shape_sphere(0.3f);
        dsph.position                        = summa_spitball_vec3(5.0f, 1.5f, 0.0f);
        const SummaSpitballBodyId sph_on_box = summa_spitball_world_create_body(world, &dsph);

        SummaSpitballBodyDesc dscap = summa_spitball_body_desc_default();
        dscap.type                  = SUMMA_SPITBALL_BODY_STATIC;
        dscap.shape                 = summa_spitball_shape_capsule(0.3f, 0.5f);
        dscap.position              = summa_spitball_vec3(-5.0f, 0.8f, 0.0f);
        summa_spitball_world_create_body(world, &dscap);

        SummaSpitballBodyDesc dsph2          = dsph;
        dsph2.position                       = summa_spitball_vec3(-5.0f, 2.2f, 0.0f);
        const SummaSpitballBodyId sph_on_cap = summa_spitball_world_create_body(world, &dsph2);

        for (int i = 0; i < 120; i++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }

        const SummaSpitballVec3 p1 = summa_spitball_body_get_position(world, cap1);
        const SummaSpitballVec3 p2 = summa_spitball_body_get_position(world, cap2);
        SUMMA_TEST_ASSERT(approx_f(p1.y, 0.3f, 0.03f));
        SUMMA_TEST_ASSERT(p2.y >= 0.25f);
        SUMMA_TEST_ASSERT(approx_f(summa_spitball_body_get_position(world, sph_on_box).y, 1.1f, 0.03f));
        SUMMA_TEST_ASSERT(approx_f(summa_spitball_body_get_position(world, sph_on_cap).y, 1.9f, 0.04f));
    }
}

void test_sleeping_and_waking(void) {
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    cfg.sleep_time_threshold     = 0.25f;
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        add_ground_plane(world, 0.8f);

        SummaSpitballBodyDesc db      = summa_spitball_body_desc_default();
        db.shape                      = summa_spitball_shape_box(summa_spitball_vec3(0.5f, 0.5f, 0.5f));
        db.position                   = summa_spitball_vec3(0.0f, 0.5f, 0.0f);
        const SummaSpitballBodyId box = summa_spitball_world_create_body(world, &db);

        for (int i = 0; i < 60; i++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }
        SUMMA_TEST_ASSERT(summa_spitball_body_is_sleeping(world, box));

        /* Drop projectile sphere onto the sleeping box. */
        SummaSpitballBodyDesc ds = summa_spitball_body_desc_default();
        ds.shape                 = summa_spitball_shape_sphere(0.4f);
        ds.position              = summa_spitball_vec3(0.25f, 2.2f, 0.0f);
        ds.linear_velocity       = summa_spitball_vec3(0.0f, -8.0f, 0.0f);
        summa_spitball_world_create_body(world, &ds);

        bool woke = false;
        for (int i = 0; i < 60; i++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
            if (!summa_spitball_body_is_sleeping(world, box)) {
                woke = true;
                break;
            }
        }
        SUMMA_TEST_ASSERT(woke);
    }
}

void test_joint_point_pendulum(void) {
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    cfg.allow_sleeping           = false;
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        SummaSpitballBodyDesc da         = summa_spitball_body_desc_default();
        da.type                          = SUMMA_SPITBALL_BODY_STATIC;
        da.shape                         = summa_spitball_shape_sphere(0.1f);
        da.position                      = summa_spitball_vec3(0.0f, 5.0f, 0.0f);
        const SummaSpitballBodyId anchor = summa_spitball_world_create_body(world, &da);

        SummaSpitballBodyDesc db      = summa_spitball_body_desc_default();
        db.shape                      = summa_spitball_shape_sphere(0.3f);
        db.position                   = summa_spitball_vec3(2.0f, 5.0f, 0.0f);
        db.linear_damping             = 0.0f;
        const SummaSpitballBodyId bob = summa_spitball_world_create_body(world, &db);

        SummaSpitballJointDesc jd      = summa_spitball_joint_desc_default(SUMMA_SPITBALL_JOINT_POINT);
        jd.body_a                      = anchor;
        jd.body_b                      = bob;
        jd.local_anchor_a              = summa_spitball_vec3_zero();
        jd.local_anchor_b              = summa_spitball_vec3(-2.0f, 0.0f, 0.0f);
        const SummaSpitballJointId jid = summa_spitball_world_create_joint(world, &jd);
        SUMMA_TEST_ASSERT(summa_spitball_joint_is_valid(world, jid));

        float min_y = 100.0f;
        float min_x = 100.0f;
        for (int i = 0; i < 90; i++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
            const SummaSpitballVec3 p      = summa_spitball_body_get_position(world, bob);
            const float             radius = summa_spitball_vec3_distance(p, summa_spitball_vec3(0.0f, 5.0f, 0.0f));
            SUMMA_TEST_ASSERT(approx_f(radius, 2.0f, 0.08f));
            if (p.y < min_y) {
                min_y = p.y;
            }
            if (p.x < min_x) {
                min_x = p.x;
            }
        }

        SUMMA_TEST_ASSERT(min_y < 3.2f);
        SUMMA_TEST_ASSERT(min_x < -1.5f);
        SUMMA_TEST_ASSERT(summa_spitball_world_destroy_joint(world, jid));
        SUMMA_TEST_ASSERT(!summa_spitball_joint_is_valid(world, jid));
    }
}

void test_joint_distance(void) {
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    cfg.allow_sleeping           = false;
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        SummaSpitballBodyDesc da    = summa_spitball_body_desc_default();
        da.position                 = summa_spitball_vec3(-1.5f, 10.0f, 0.0f);
        const SummaSpitballBodyId a = summa_spitball_world_create_body(world, &da);

        SummaSpitballBodyDesc db    = summa_spitball_body_desc_default();
        db.position                 = summa_spitball_vec3(1.5f, 10.0f, 0.0f);
        const SummaSpitballBodyId b = summa_spitball_world_create_body(world, &db);

        SummaSpitballJointDesc jd = summa_spitball_joint_desc_default(SUMMA_SPITBALL_JOINT_DISTANCE);
        jd.body_a                 = a;
        jd.body_b                 = b;
        jd.rest_length            = -1.0f; /* Auto-compute: 3.0m */
        summa_spitball_world_create_joint(world, &jd);

        summa_spitball_body_apply_impulse(world, b, summa_spitball_vec3(5.0f, 2.0f, 1.0f));

        for (int i = 0; i < 60; i++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
            const float dist = summa_spitball_vec3_distance(summa_spitball_body_get_position(world, a),
                                                            summa_spitball_body_get_position(world, b));
            SUMMA_TEST_ASSERT(approx_f(dist, 3.0f, 0.05f));
        }
    }
}

void test_joint_spring(void) {
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    cfg.allow_sleeping           = false;
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        SummaSpitballBodyDesc da         = summa_spitball_body_desc_default();
        da.type                          = SUMMA_SPITBALL_BODY_STATIC;
        da.position                      = summa_spitball_vec3(0.0f, 10.0f, 0.0f);
        const SummaSpitballBodyId anchor = summa_spitball_world_create_body(world, &da);

        SummaSpitballBodyDesc db       = summa_spitball_body_desc_default();
        db.mass                        = 2.0f;
        db.position                    = summa_spitball_vec3(0.0f, 8.0f, 0.0f);
        db.linear_damping              = 0.0f;
        const SummaSpitballBodyId mass = summa_spitball_world_create_body(world, &db);

        const float            k  = 40.0f;
        SummaSpitballJointDesc jd = summa_spitball_joint_desc_default(SUMMA_SPITBALL_JOINT_SPRING);
        jd.body_a                 = anchor;
        jd.body_b                 = mass;
        jd.rest_length            = 2.0f;
        jd.stiffness              = k;
        jd.damping                = 8.0f;
        summa_spitball_world_create_joint(world, &jd);

        for (int i = 0; i < 360; i++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }

        const float             expected_y = 10.0f - 2.0f - (2.0f * 9.81f) / k;
        const SummaSpitballVec3 p          = summa_spitball_body_get_position(world, mass);
        SUMMA_TEST_ASSERT(approx_f(p.y, expected_y, 0.03f));
    }
}

void test_joint_hinge_motor_and_limits(void) {
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    cfg.gravity                  = summa_spitball_vec3_zero();
    cfg.allow_sleeping           = false;
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        SummaSpitballBodyDesc da       = summa_spitball_body_desc_default();
        da.type                        = SUMMA_SPITBALL_BODY_STATIC;
        da.shape                       = summa_spitball_shape_box(summa_spitball_vec3(0.2f, 0.2f, 0.2f));
        const SummaSpitballBodyId base = summa_spitball_world_create_body(world, &da);

        SummaSpitballBodyDesc db      = summa_spitball_body_desc_default();
        db.shape                      = summa_spitball_shape_box(summa_spitball_vec3(1.0f, 0.2f, 0.2f));
        db.position                   = summa_spitball_vec3(1.0f, 0.0f, 0.0f);
        db.angular_damping            = 0.0f;
        const SummaSpitballBodyId arm = summa_spitball_world_create_body(world, &db);

        SummaSpitballJointDesc jd        = summa_spitball_joint_desc_default(SUMMA_SPITBALL_JOINT_HINGE);
        jd.body_a                        = base;
        jd.body_b                        = arm;
        jd.local_anchor_a                = summa_spitball_vec3_zero();
        jd.local_anchor_b                = summa_spitball_vec3(-1.0f, 0.0f, 0.0f);
        jd.local_axis_a                  = summa_spitball_vec3(0.0f, 1.0f, 0.0f);
        jd.local_axis_b                  = summa_spitball_vec3(0.0f, 1.0f, 0.0f);
        jd.enable_limits                 = true;
        jd.lower_limit                   = -0.5f;
        jd.upper_limit                   = 1.2f;
        jd.enable_motor                  = true;
        jd.motor_speed                   = 2.5f;
        jd.max_motor_force               = 50.0f;
        const SummaSpitballJointId hinge = summa_spitball_world_create_joint(world, &jd);

        for (int i = 0; i < 15; i++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }
        const float mid_angle = summa_spitball_joint_get_hinge_angle(world, hinge);
        SUMMA_TEST_ASSERT(mid_angle > 0.3f && mid_angle < 1.2f);

        for (int i = 0; i < 90; i++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }
        const float final_angle = summa_spitball_joint_get_hinge_angle(world, hinge);
        SUMMA_TEST_ASSERT(approx_f(final_angle, 1.2f, 0.05f));
    }
}

void test_joint_slider(void) {
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    cfg.gravity                  = summa_spitball_vec3_zero();
    cfg.allow_sleeping           = false;
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        SummaSpitballBodyDesc da       = summa_spitball_body_desc_default();
        da.type                        = SUMMA_SPITBALL_BODY_STATIC;
        da.shape                       = summa_spitball_shape_box(summa_spitball_vec3(0.2f, 0.2f, 0.2f));
        const SummaSpitballBodyId rail = summa_spitball_world_create_body(world, &da);

        SummaSpitballBodyDesc db           = summa_spitball_body_desc_default();
        db.shape                           = summa_spitball_shape_box(summa_spitball_vec3(0.4f, 0.4f, 0.4f));
        db.position                        = summa_spitball_vec3(0.0f, 0.0f, 0.0f);
        const SummaSpitballBodyId carriage = summa_spitball_world_create_body(world, &db);

        SummaSpitballJointDesc jd         = summa_spitball_joint_desc_default(SUMMA_SPITBALL_JOINT_SLIDER);
        jd.body_a                         = rail;
        jd.body_b                         = carriage;
        jd.local_axis_a                   = summa_spitball_vec3(1.0f, 0.0f, 0.0f);
        jd.enable_limits                  = true;
        jd.lower_limit                    = -1.0f;
        jd.upper_limit                    = 2.0f;
        jd.enable_motor                   = true;
        jd.motor_speed                    = 3.0f;
        jd.max_motor_force                = 40.0f;
        const SummaSpitballJointId slider = summa_spitball_world_create_joint(world, &jd);

        /* Off-axis disturbance must be resisted by the slider rail and rotation lock. */
        summa_spitball_body_apply_impulse_at_point(
            world, carriage, summa_spitball_vec3(0.0f, 4.0f, 2.0f), summa_spitball_vec3(0.3f, 0.2f, 0.1f));

        for (int i = 0; i < 120; i++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }

        const float             slide = summa_spitball_joint_get_slider_position(world, slider);
        const SummaSpitballVec3 pos   = summa_spitball_body_get_position(world, carriage);
        const SummaSpitballQuat rot   = summa_spitball_body_get_rotation(world, carriage);
        SUMMA_TEST_ASSERT(approx_f(slide, 2.0f, 0.05f));
        SUMMA_TEST_ASSERT(fabsf(pos.y) < 0.05f && fabsf(pos.z) < 0.05f);
        SUMMA_TEST_ASSERT(fabsf(rot.w) > 0.99f);
    }
}

void test_axis_locks_and_filters(void) {
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    cfg.gravity                  = summa_spitball_vec3_zero();
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        SummaSpitballBodyDesc d          = summa_spitball_body_desc_default();
        d.linear_lock_mask               = SUMMA_SPITBALL_LOCK_X | SUMMA_SPITBALL_LOCK_Z;
        d.angular_lock_mask              = SUMMA_SPITBALL_LOCK_ALL;
        const SummaSpitballBodyId locked = summa_spitball_world_create_body(world, &d);

        summa_spitball_body_apply_impulse_at_point(
            world, locked, summa_spitball_vec3(10.0f, 5.0f, -8.0f), summa_spitball_vec3(0.4f, 0.0f, 0.3f));
        for (int i = 0; i < 30; i++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }

        const SummaSpitballVec3 p = summa_spitball_body_get_position(world, locked);
        const SummaSpitballQuat r = summa_spitball_body_get_rotation(world, locked);
        SUMMA_TEST_ASSERT(approx_f(p.x, 0.0f, 1e-5f));
        SUMMA_TEST_ASSERT(p.y > 0.5f);
        SUMMA_TEST_ASSERT(approx_f(p.z, 0.0f, 1e-5f));
        SUMMA_TEST_ASSERT(approx_f(fabsf(r.w), 1.0f, 1e-5f));

        /* Collision filters: category 0x2 and mask 0x2 will NOT collide with category 0x4 mask 0x4. */
        SummaSpitballBodyDesc da    = summa_spitball_body_desc_default();
        da.position                 = summa_spitball_vec3(-2.0f, 5.0f, 0.0f);
        da.linear_velocity          = summa_spitball_vec3(10.0f, 0.0f, 0.0f);
        da.collision_category       = 0x2u;
        da.collision_mask           = 0x2u;
        const SummaSpitballBodyId a = summa_spitball_world_create_body(world, &da);

        SummaSpitballBodyDesc db = summa_spitball_body_desc_default();
        db.type                  = SUMMA_SPITBALL_BODY_STATIC;
        db.position              = summa_spitball_vec3(0.0f, 5.0f, 0.0f);
        db.collision_category    = 0x4u;
        db.collision_mask        = 0x4u;
        summa_spitball_world_create_body(world, &db);

        for (int i = 0; i < 30; i++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }
        SUMMA_TEST_ASSERT(summa_spitball_body_get_position(world, a).x > 2.0f);
    }
}

void test_sensor_contact_events(void) {
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    cfg.gravity                  = summa_spitball_vec3_zero();
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        SummaSpitballBodyDesc ds = summa_spitball_body_desc_default();
        ds.type                  = SUMMA_SPITBALL_BODY_STATIC;
        ds.shape                 = summa_spitball_shape_box(summa_spitball_vec3(0.5f, 0.5f, 0.5f));
        ds.position              = summa_spitball_vec3(0.0f, 0.0f, 0.0f);
        ds.is_sensor             = true;
        summa_spitball_world_create_body(world, &ds);

        SummaSpitballBodyDesc dm        = summa_spitball_body_desc_default();
        dm.shape                        = summa_spitball_shape_sphere(0.4f);
        dm.position                     = summa_spitball_vec3(-1.5f, 0.0f, 0.0f);
        dm.linear_velocity              = summa_spitball_vec3(6.0f, 0.0f, 0.0f);
        dm.linear_damping               = 0.0f;
        const SummaSpitballBodyId mover = summa_spitball_world_create_body(world, &dm);

        bool saw_begin = false;
        bool saw_stay  = false;
        bool saw_end   = false;
        for (int i = 0; i < 45; i++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
            size_t                           ev_count = 0u;
            const SummaSpitballContactEvent* evs      = summa_spitball_world_get_contact_events(world, &ev_count);
            for (size_t e = 0u; e < ev_count; e++) {
                SUMMA_TEST_ASSERT(evs[e].is_sensor);
                if (evs[e].type == SUMMA_SPITBALL_EVENT_BEGIN) {
                    saw_begin = true;
                } else if (evs[e].type == SUMMA_SPITBALL_EVENT_STAY) {
                    saw_stay = true;
                } else if (evs[e].type == SUMMA_SPITBALL_EVENT_END) {
                    saw_end = true;
                }
            }
        }
        SUMMA_TEST_ASSERT(saw_begin);
        SUMMA_TEST_ASSERT(saw_stay);
        SUMMA_TEST_ASSERT(saw_end);
        /* Mover passes unobstructed with full velocity. */
        SUMMA_TEST_ASSERT(approx_f(summa_spitball_body_get_linear_velocity(world, mover).x, 6.0f, 1e-4f));
    }
}

void test_spatial_queries(void) {
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        const SummaSpitballBodyId ground = add_ground_plane(world, 0.5f);

        SummaSpitballBodyDesc d1      = summa_spitball_body_desc_default();
        d1.type                       = SUMMA_SPITBALL_BODY_STATIC;
        d1.shape                      = summa_spitball_shape_sphere(0.5f);
        d1.position                   = summa_spitball_vec3(0.0f, 2.0f, -3.0f);
        d1.collision_category         = 0x1u;
        const SummaSpitballBodyId sph = summa_spitball_world_create_body(world, &d1);

        SummaSpitballBodyDesc d2      = d1;
        d2.shape                      = summa_spitball_shape_box(summa_spitball_vec3(0.5f, 0.5f, 0.5f));
        d2.position                   = summa_spitball_vec3(0.0f, 2.0f, -6.0f);
        d2.collision_category         = 0x2u;
        const SummaSpitballBodyId box = summa_spitball_world_create_body(world, &d2);

        SummaSpitballBodyDesc d3      = d1;
        d3.shape                      = summa_spitball_shape_capsule(0.4f, 0.5f);
        d3.position                   = summa_spitball_vec3(0.0f, 2.0f, -9.0f);
        const SummaSpitballBodyId cap = summa_spitball_world_create_body(world, &d3);

        const SummaSpitballVec3 oct_verts[6] = {
            summa_spitball_vec3(0.5f, 0.0f, 0.0f),
            summa_spitball_vec3(-0.5f, 0.0f, 0.0f),
            summa_spitball_vec3(0.0f, 0.5f, 0.0f),
            summa_spitball_vec3(0.0f, -0.5f, 0.0f),
            summa_spitball_vec3(0.0f, 0.0f, 0.5f),
            summa_spitball_vec3(0.0f, 0.0f, -0.5f),
        };
        SummaSpitballBodyDesc d4       = d1;
        d4.shape                       = summa_spitball_shape_convex_hull(oct_verts, 6u);
        d4.position                    = summa_spitball_vec3(0.0f, 2.0f, -12.0f);
        d4.collision_category          = 0x4u;
        const SummaSpitballBodyId hull = summa_spitball_world_create_body(world, &d4);

        const SummaSpitballQueryFilter f_all = summa_spitball_query_filter_default();
        SummaSpitballRaycastHit        hit   = {};
        SUMMA_TEST_ASSERT(summa_spitball_raycast_closest(
            world, summa_spitball_vec3(0.0f, 2.0f, 0.0f), summa_spitball_vec3(0.0f, 0.0f, -1.0f), 20.0f, f_all, &hit));
        SUMMA_TEST_ASSERT(summa_spitball_body_id_eq(hit.body_id, sph));
        SUMMA_TEST_ASSERT(approx_f(hit.distance, 2.5f, 1e-3f));
        SUMMA_TEST_ASSERT(approx_f(hit.normal.z, 1.0f, 1e-3f));

        SummaSpitballRaycastHit hits[8] = {};
        const size_t            nhits   = summa_spitball_raycast_all(world,
                                                                     summa_spitball_vec3(0.0f, 2.0f, 0.0f),
                                                                     summa_spitball_vec3(0.0f, 0.0f, -1.0f),
                                                                     20.0f,
                                                                     f_all,
                                                                     hits,
                                                                     8u);
        SUMMA_TEST_ASSERT_EQ((size_t)4u, nhits);
        SUMMA_TEST_ASSERT(summa_spitball_body_id_eq(hits[0].body_id, sph));
        SUMMA_TEST_ASSERT(summa_spitball_body_id_eq(hits[1].body_id, box));
        SUMMA_TEST_ASSERT(summa_spitball_body_id_eq(hits[2].body_id, cap));
        SUMMA_TEST_ASSERT(summa_spitball_body_id_eq(hits[3].body_id, hull));

        /* Downward raycast hits ground plane. */
        SUMMA_TEST_ASSERT(summa_spitball_raycast_closest(world,
                                                         summa_spitball_vec3(10.0f, 3.0f, 0.0f),
                                                         summa_spitball_vec3(0.0f, -1.0f, 0.0f),
                                                         10.0f,
                                                         f_all,
                                                         &hit));
        SUMMA_TEST_ASSERT(summa_spitball_body_id_eq(hit.body_id, ground));
        SUMMA_TEST_ASSERT(approx_f(hit.distance, 3.0f, 1e-3f));

        /* Category mask filtering skips sph & cap (0x1), hits box (0x2). */
        SummaSpitballQueryFilter f_box = f_all;
        f_box.category_mask            = 0x2u;
        SUMMA_TEST_ASSERT(summa_spitball_raycast_closest(
            world, summa_spitball_vec3(0.0f, 2.0f, 0.0f), summa_spitball_vec3(0.0f, 0.0f, -1.0f), 20.0f, f_box, &hit));
        SUMMA_TEST_ASSERT(summa_spitball_body_id_eq(hit.body_id, box));
        SUMMA_TEST_ASSERT(approx_f(hit.distance, 5.5f, 1e-3f));

        /* Sphere cast downward onto ground plane from y=3.0 with r=0.5 hits at distance 2.5. */
        SUMMA_TEST_ASSERT(summa_spitball_sphere_cast(world,
                                                     summa_spitball_vec3(5.0f, 3.0f, 0.0f),
                                                     0.5f,
                                                     summa_spitball_vec3(0.0f, -1.0f, 0.0f),
                                                     10.0f,
                                                     f_all,
                                                     &hit));
        SUMMA_TEST_ASSERT(summa_spitball_body_id_eq(hit.body_id, ground));
        SUMMA_TEST_ASSERT(approx_f(hit.distance, 2.5f, 1e-3f));

        /* Sphere cast against box at z=-6 offset horizontally by x=0.7 (only hits because sphere radius=0.5). */
        SUMMA_TEST_ASSERT(summa_spitball_sphere_cast(world,
                                                     summa_spitball_vec3(0.7f, 2.0f, 0.0f),
                                                     0.5f,
                                                     summa_spitball_vec3(0.0f, 0.0f, -1.0f),
                                                     20.0f,
                                                     f_box,
                                                     &hit));
        SUMMA_TEST_ASSERT(summa_spitball_body_id_eq(hit.body_id, box));

        /* AABB query and overlap_point. */
        SummaSpitballBodyId q_ids[8] = {};
        const size_t        qa_n =
            summa_spitball_query_aabb(world,
                                      (SummaSpitballAabb){.min = summa_spitball_vec3(-1.0f, 1.0f, -7.0f),
                                                          .max = summa_spitball_vec3(1.0f, 3.0f, -2.0f)},
                                      f_all,
                                      q_ids,
                                      8u);
        SUMMA_TEST_ASSERT_EQ((size_t)2u, qa_n);

        const size_t op_n =
            summa_spitball_overlap_point(world, summa_spitball_vec3(0.0f, 2.0f, -6.0f), f_all, q_ids, 8u);
        SUMMA_TEST_ASSERT_EQ((size_t)1u, op_n);
        SUMMA_TEST_ASSERT(summa_spitball_body_id_eq(q_ids[0], box));

        const size_t op_h =
            summa_spitball_overlap_point(world, summa_spitball_vec3(0.0f, 2.0f, -12.0f), f_all, q_ids, 8u);
        SUMMA_TEST_ASSERT_EQ((size_t)1u, op_h);
        SUMMA_TEST_ASSERT(summa_spitball_body_id_eq(q_ids[0], hull));

        SummaSpitballQueryFilter f_hull = f_all;
        f_hull.category_mask            = 0x4u;
        SUMMA_TEST_ASSERT(summa_spitball_sphere_cast(world,
                                                     summa_spitball_vec3(0.0f, 2.0f, 0.0f),
                                                     0.25f,
                                                     summa_spitball_vec3(0.0f, 0.0f, -1.0f),
                                                     20.0f,
                                                     f_hull,
                                                     &hit));
        SUMMA_TEST_ASSERT(summa_spitball_body_id_eq(hit.body_id, hull));

        /* Render matrix check. */
        const SummaSpitballMat4 rmat = summa_spitball_body_get_render_matrix(world, box);
        SUMMA_TEST_ASSERT(approx_f(rmat.m[12], 0.0f, 1e-6f));
        SUMMA_TEST_ASSERT(approx_f(rmat.m[13], 2.0f, 1e-6f));
        SUMMA_TEST_ASSERT(approx_f(rmat.m[14], -6.0f, 1e-6f));
    }
}

static bool find_manifold_for_pair(const SummaSpitballContactManifold* const ms,
                                   const size_t                              count,
                                   const SummaSpitballBodyId                 a,
                                   const SummaSpitballBodyId                 b,
                                   SummaSpitballContactManifold* const       out_m) {
    for (size_t i = 0u; i < count; i++) {
        const bool match_fwd =
            summa_spitball_body_id_eq(ms[i].body_a, a) && summa_spitball_body_id_eq(ms[i].body_b, b);
        const bool match_rev =
            summa_spitball_body_id_eq(ms[i].body_a, b) && summa_spitball_body_id_eq(ms[i].body_b, a);
        if (match_fwd || match_rev) {
            if (out_m != nullptr) {
                *out_m = ms[i];
            }
            return true;
        }
    }
    return false;
}

void test_box_box_sat_cases(void) {
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    cfg.gravity                  = summa_spitball_vec3_zero();
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        const SummaSpitballShape box_shape = summa_spitball_shape_box(summa_spitball_vec3(1.0f, 1.0f, 1.0f));
        const SummaSpitballQuat  rot_y45 =
            summa_spitball_quat_from_axis_angle(summa_spitball_vec3(0.0f, 1.0f, 0.0f), 0.78539816f);
        const SummaSpitballQuat rot_z45 =
            summa_spitball_quat_from_axis_angle(summa_spitball_vec3(0.0f, 0.0f, 1.0f), 0.78539816f);
        const SummaSpitballQuat rot_x45 =
            summa_spitball_quat_from_axis_angle(summa_spitball_vec3(1.0f, 0.0f, 0.0f), 0.78539816f);

        /* 1. Aligned face-face. */
        SummaSpitballBodyDesc d      = summa_spitball_body_desc_default();
        d.type                       = SUMMA_SPITBALL_BODY_STATIC;
        d.shape                      = box_shape;
        d.position                   = summa_spitball_vec3(0.0f, 0.0f, 0.0f);
        const SummaSpitballBodyId a0 = summa_spitball_world_create_body(world, &d);
        d.type                       = SUMMA_SPITBALL_BODY_DYNAMIC;
        d.position                   = summa_spitball_vec3(0.0f, 1.95f, 0.0f);
        const SummaSpitballBodyId b0 = summa_spitball_world_create_body(world, &d);

        /* 2. 45-degree yaw rotated face-face. */
        d.type                       = SUMMA_SPITBALL_BODY_STATIC;
        d.rotation                   = summa_spitball_quat_identity();
        d.position                   = summa_spitball_vec3(10.0f, 0.0f, 0.0f);
        const SummaSpitballBodyId a1 = summa_spitball_world_create_body(world, &d);
        d.type                       = SUMMA_SPITBALL_BODY_DYNAMIC;
        d.position                   = summa_spitball_vec3(10.0f, 1.95f, 0.0f);
        d.rotation                   = rot_y45;
        const SummaSpitballBodyId b1 = summa_spitball_world_create_body(world, &d);

        /* 3. 45-degree crossed edge-edge. */
        d.type                       = SUMMA_SPITBALL_BODY_STATIC;
        d.position                   = summa_spitball_vec3(20.0f, 0.0f, 0.0f);
        d.rotation                   = rot_z45;
        const SummaSpitballBodyId a2 = summa_spitball_world_create_body(world, &d);
        d.type                       = SUMMA_SPITBALL_BODY_DYNAMIC;
        d.position                   = summa_spitball_vec3(20.0f, 2.75f, 0.0f);
        d.rotation                   = rot_x45;
        const SummaSpitballBodyId b2 = summa_spitball_world_create_body(world, &d);

        /* 4. Separation / miss. */
        d.type                       = SUMMA_SPITBALL_BODY_STATIC;
        d.position                   = summa_spitball_vec3(30.0f, 0.0f, 0.0f);
        d.rotation                   = summa_spitball_quat_identity();
        const SummaSpitballBodyId a3 = summa_spitball_world_create_body(world, &d);
        d.type                       = SUMMA_SPITBALL_BODY_DYNAMIC;
        d.position                   = summa_spitball_vec3(30.0f, 2.1f, 0.0f);
        const SummaSpitballBodyId b3 = summa_spitball_world_create_body(world, &d);

        summa_spitball_world_step(world, 1.0f / 60.0f);

        size_t                              m_count = 0u;
        const SummaSpitballContactManifold* ms      = summa_spitball_world_get_manifolds(world, &m_count);

        SummaSpitballContactManifold m0 = {};
        SUMMA_TEST_ASSERT(find_manifold_for_pair(ms, m_count, a0, b0, &m0));
        SUMMA_TEST_ASSERT_EQ((uint32_t)4u, m0.point_count);
        SUMMA_TEST_ASSERT(fabsf(m0.normal.y) > 0.999f);
        uint32_t fids_step1[4] = {};
        for (uint32_t i = 0u; i < m0.point_count; i++) {
            SUMMA_TEST_ASSERT(m0.points[i].depth > 0.0f && m0.points[i].depth < 0.1f);
            fids_step1[i] = m0.points[i].feature_id;
        }

        SummaSpitballContactManifold m1 = {};
        SUMMA_TEST_ASSERT(find_manifold_for_pair(ms, m_count, a1, b1, &m1));
        SUMMA_TEST_ASSERT_EQ((uint32_t)4u, m1.point_count);
        SUMMA_TEST_ASSERT(fabsf(m1.normal.y) > 0.99f);

        SummaSpitballContactManifold m2 = {};
        SUMMA_TEST_ASSERT(find_manifold_for_pair(ms, m_count, a2, b2, &m2));
        SUMMA_TEST_ASSERT(m2.point_count >= 1u);
        SUMMA_TEST_ASSERT(fabsf(m2.normal.y) > 0.95f);
        SUMMA_TEST_ASSERT(isfinite(m2.points[0].depth) && m2.points[0].depth > 0.0f);

        SUMMA_TEST_ASSERT(!find_manifold_for_pair(ms, m_count, a3, b3, nullptr));

        /* Reset aligned dynamic box slightly closer and verify persistent feature IDs on second step. */
        summa_spitball_body_set_transform(world,
                                          b0,
                                          (SummaSpitballTransform){.position = summa_spitball_vec3(0.0f, 1.96f, 0.0f),
                                                                   .rotation = summa_spitball_quat_identity()});
        summa_spitball_body_set_linear_velocity(world, b0, summa_spitball_vec3_zero());
        summa_spitball_body_set_angular_velocity(world, b0, summa_spitball_vec3_zero());
        summa_spitball_world_step(world, 1.0f / 60.0f);

        const SummaSpitballVec3 p0 = summa_spitball_body_get_position(world, b0);
        SUMMA_TEST_ASSERT(isfinite(p0.x) && isfinite(p0.y) && isfinite(p0.z));
        ms = summa_spitball_world_get_manifolds(world, &m_count);
        SUMMA_TEST_ASSERT(find_manifold_for_pair(ms, m_count, a0, b0, &m0));
        SUMMA_TEST_ASSERT_EQ((uint32_t)4u, m0.point_count);
        for (uint32_t i = 0u; i < 4u; i++) {
            bool found_fid = false;
            for (uint32_t j = 0u; j < 4u; j++) {
                if (m0.points[i].feature_id == fids_step1[j]) {
                    found_fid = true;
                    break;
                }
            }
            SUMMA_TEST_ASSERT(found_fid);
        }
    }
}

void test_large_box_pile_and_stack(void) {
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        add_ground_plane(world, 0.6f);

        const SummaSpitballShape unit_box = summa_spitball_shape_box(summa_spitball_vec3(0.5f, 0.5f, 0.5f));

        /* 8-box vertical stack at origin. */
        SummaSpitballBodyId stack[8] = {};
        for (uint32_t i = 0u; i < 8u; i++) {
            SummaSpitballBodyDesc d = summa_spitball_body_desc_default();
            d.shape                 = unit_box;
            d.position              = summa_spitball_vec3(0.0f, 0.5f + (float)i * 1.0f, 0.0f);
            d.friction              = 0.6f;
            d.restitution           = 0.0f;
            stack[i]                = summa_spitball_world_create_body(world, &d);
        }

        /* 4 static basin walls around x=10, z=0. */
        const SummaSpitballVec3 wall_he_x = summa_spitball_vec3(0.5f, 4.0f, 5.0f);
        const SummaSpitballVec3 wall_he_z = summa_spitball_vec3(5.0f, 4.0f, 0.5f);
        SummaSpitballBodyDesc   dw        = summa_spitball_body_desc_default();
        dw.type                           = SUMMA_SPITBALL_BODY_STATIC;
        dw.friction                       = 0.6f;
        dw.shape                          = summa_spitball_shape_box(wall_he_x);
        dw.position                       = summa_spitball_vec3(6.0f, 4.0f, 0.0f);
        summa_spitball_world_create_body(world, &dw);
        dw.position = summa_spitball_vec3(14.0f, 4.0f, 0.0f);
        summa_spitball_world_create_body(world, &dw);
        dw.shape    = summa_spitball_shape_box(wall_he_z);
        dw.position = summa_spitball_vec3(10.0f, 4.0f, -4.0f);
        summa_spitball_world_create_body(world, &dw);
        dw.position = summa_spitball_vec3(10.0f, 4.0f, 4.0f);
        summa_spitball_world_create_body(world, &dw);

        /* 64-box pile (4x4x4) centered at x=10, z=0. */
        SummaSpitballBodyId pile[64] = {};
        uint32_t            pidx     = 0u;
        for (uint32_t y = 0u; y < 4u; y++) {
            for (uint32_t x = 0u; x < 4u; x++) {
                for (uint32_t z = 0u; z < 4u; z++) {
                    SummaSpitballBodyDesc dp = summa_spitball_body_desc_default();
                    dp.shape                 = unit_box;
                    dp.position              = summa_spitball_vec3(
                        10.0f + ((float)x - 1.5f) * 1.05f, 0.6f + (float)y * 1.05f, ((float)z - 1.5f) * 1.05f);
                    dp.friction    = 0.6f;
                    dp.restitution = 0.0f;
                    pile[pidx++]   = summa_spitball_world_create_body(world, &dp);
                }
            }
        }

        for (int step = 0; step < 120; step++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }

        const SummaSpitballVec3 top_pos = summa_spitball_body_get_position(world, stack[7]);
        SUMMA_TEST_ASSERT(top_pos.y > 6.5f && top_pos.y < 8.0f);
        SUMMA_TEST_ASSERT(fabsf(top_pos.x) < 0.5f && fabsf(top_pos.z) < 0.5f);

        for (uint32_t i = 0u; i < 64u; i++) {
            const SummaSpitballVec3 p = summa_spitball_body_get_position(world, pile[i]);
            const SummaSpitballVec3 v = summa_spitball_body_get_linear_velocity(world, pile[i]);
            SUMMA_TEST_ASSERT(isfinite(p.x) && isfinite(p.y) && isfinite(p.z));
            SUMMA_TEST_ASSERT(isfinite(v.x) && isfinite(v.y) && isfinite(v.z));
            SUMMA_TEST_ASSERT(p.y >= 0.25f);
            SUMMA_TEST_ASSERT(fabsf(p.x - 10.0f) < 5.0f && fabsf(p.z) < 5.0f);
        }
    }
}

void test_sleeping_pile_localized_wake(void) {
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        add_ground_plane(world, 0.8f);

        const SummaSpitballShape box_shape    = summa_spitball_shape_box(summa_spitball_vec3(0.4f, 0.4f, 0.4f));
        SummaSpitballBodyId      cluster_a[8] = {};
        SummaSpitballBodyId      cluster_b[8] = {};
        uint32_t                 idx          = 0u;
        for (uint32_t y = 0u; y < 2u; y++) {
            for (uint32_t x = 0u; x < 2u; x++) {
                for (uint32_t z = 0u; z < 2u; z++) {
                    SummaSpitballBodyDesc d = summa_spitball_body_desc_default();
                    d.shape                 = box_shape;
                    d.friction              = 0.8f;
                    const float lx          = ((float)x - 0.5f) * 0.84f;
                    const float ly          = 0.4f + (float)y * 0.8f;
                    const float lz          = ((float)z - 0.5f) * 0.84f;
                    d.position              = summa_spitball_vec3(lx, ly, lz);
                    cluster_a[idx]          = summa_spitball_world_create_body(world, &d);
                    d.position              = summa_spitball_vec3(30.0f + lx, ly, lz);
                    cluster_b[idx]          = summa_spitball_world_create_body(world, &d);
                    idx++;
                }
            }
        }

        for (int step = 0; step < 240; step++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }
        for (uint32_t i = 0u; i < 8u; i++) {
            SUMMA_TEST_ASSERT(summa_spitball_body_is_sleeping(world, cluster_a[i]));
            SUMMA_TEST_ASSERT(summa_spitball_body_is_sleeping(world, cluster_b[i]));
        }

        SummaSpitballBodyDesc imp = summa_spitball_body_desc_default();
        imp.shape                 = box_shape;
        imp.position              = summa_spitball_vec3(0.0f, 4.0f, 0.0f);
        imp.linear_velocity       = summa_spitball_vec3(0.0f, -6.0f, 0.0f);
        imp.mass                  = 5.0f;
        summa_spitball_world_create_body(world, &imp);

        for (int step = 0; step < 45; step++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }

        bool any_a_awake = false;
        for (uint32_t i = 0u; i < 8u; i++) {
            if (!summa_spitball_body_is_sleeping(world, cluster_a[i])) {
                any_a_awake = true;
            }
            SUMMA_TEST_ASSERT(summa_spitball_body_is_sleeping(world, cluster_b[i]));
        }
        SUMMA_TEST_ASSERT(any_a_awake);
    }
}

void test_capsule_box_and_lazy_manifolds(void) {
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        const SummaSpitballBodyId ground = add_ground_plane(world, 0.6f);

        SummaSpitballBodyDesc db      = summa_spitball_body_desc_default();
        db.shape                      = summa_spitball_shape_box(summa_spitball_vec3(0.5f, 0.5f, 0.5f));
        db.position                   = summa_spitball_vec3(0.0f, 0.45f, 0.0f);
        const SummaSpitballBodyId box = summa_spitball_world_create_body(world, &db);

        SummaSpitballBodyDesc dc      = summa_spitball_body_desc_default();
        dc.shape                      = summa_spitball_shape_capsule(0.4f, 0.6f);
        dc.position                   = summa_spitball_vec3(3.0f, 0.95f, 0.0f);
        const SummaSpitballBodyId cap = summa_spitball_world_create_body(world, &dc);

        SummaSpitballBodyDesc ds      = summa_spitball_body_desc_default();
        ds.shape                      = summa_spitball_shape_sphere(0.5f);
        ds.position                   = summa_spitball_vec3(6.0f, 0.45f, 0.0f);
        const SummaSpitballBodyId sph = summa_spitball_world_create_body(world, &ds);

        /* Step 1: check lazy BEGIN events and lazy local anchors. */
        summa_spitball_world_step(world, 1.0f / 60.0f);

        size_t                           ev_count  = 0u;
        const SummaSpitballContactEvent* evs       = summa_spitball_world_get_contact_events(world, &ev_count);
        bool                             begin_box = false, begin_cap = false, begin_sph = false;
        for (size_t e = 0u; e < ev_count; e++) {
            if (evs[e].type != SUMMA_SPITBALL_EVENT_BEGIN) {
                continue;
            }
            if (summa_spitball_body_id_eq(evs[e].body_a, box) || summa_spitball_body_id_eq(evs[e].body_b, box)) {
                begin_box = true;
            }
            if (summa_spitball_body_id_eq(evs[e].body_a, cap) || summa_spitball_body_id_eq(evs[e].body_b, cap)) {
                begin_cap = true;
            }
            if (summa_spitball_body_id_eq(evs[e].body_a, sph) || summa_spitball_body_id_eq(evs[e].body_b, sph)) {
                begin_sph = true;
            }
        }
        SUMMA_TEST_ASSERT(begin_box && begin_cap && begin_sph);

        size_t                              m_count = 0u;
        const SummaSpitballContactManifold* ms      = summa_spitball_world_get_manifolds(world, &m_count);
        SUMMA_TEST_ASSERT(m_count >= 3u);
        for (size_t i = 0u; i < m_count; i++) {
            const SummaSpitballTransform xf_a = summa_spitball_body_get_transform(world, ms[i].body_a);
            const SummaSpitballTransform xf_b = summa_spitball_body_get_transform(world, ms[i].body_b);
            for (uint32_t pi = 0u; pi < ms[i].point_count; pi++) {
                const SummaSpitballContactPoint pt = ms[i].points[pi];
                const SummaSpitballVec3         wa = summa_spitball_transform_point(xf_a, pt.local_anchor_a);
                const SummaSpitballVec3         wb = summa_spitball_transform_point(xf_b, pt.local_anchor_b);
                SUMMA_TEST_ASSERT(summa_spitball_vec3_distance(wa, pt.world_point_a) < 1e-4f);
                SUMMA_TEST_ASSERT(summa_spitball_vec3_distance(wb, pt.world_point_b) < 1e-4f);
            }
        }

        /* Step 2: destroy capsule BEFORE querying events to test dirty-event sync guard on destroy_body. */
        summa_spitball_world_step(world, 1.0f / 60.0f);
        SUMMA_TEST_ASSERT(summa_spitball_world_destroy_body(world, cap));
        evs           = summa_spitball_world_get_contact_events(world, &ev_count);
        bool saw_stay = false;
        for (size_t e = 0u; e < ev_count; e++) {
            if (evs[e].type == SUMMA_SPITBALL_EVENT_STAY) {
                saw_stay = true;
                break;
            }
        }
        SUMMA_TEST_ASSERT(saw_stay);

        /* Step 3: lift sphere well above ground and verify END event for sphere-ground pair. */
        summa_spitball_body_set_transform(world,
                                          sph,
                                          (SummaSpitballTransform){.position = summa_spitball_vec3(6.0f, 5.0f, 0.0f),
                                                                   .rotation = summa_spitball_quat_identity()});
        summa_spitball_body_set_linear_velocity(world, sph, summa_spitball_vec3_zero());
        summa_spitball_world_step(world, 1.0f / 60.0f);
        evs              = summa_spitball_world_get_contact_events(world, &ev_count);
        bool saw_sph_end = false;
        for (size_t e = 0u; e < ev_count; e++) {
            if (evs[e].type != SUMMA_SPITBALL_EVENT_END) {
                continue;
            }
            const bool pair_fwd =
                summa_spitball_body_id_eq(evs[e].body_a, sph) && summa_spitball_body_id_eq(evs[e].body_b, ground);
            const bool pair_rev =
                summa_spitball_body_id_eq(evs[e].body_a, ground) && summa_spitball_body_id_eq(evs[e].body_b, sph);
            if (pair_fwd || pair_rev) {
                saw_sph_end = true;
                break;
            }
        }
        SUMMA_TEST_ASSERT(saw_sph_end);
    }
}

void test_hull_pool_lifecycle(void) {
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        add_ground_plane(world, 0.6f);

        const SummaSpitballVec3 oct_verts[6] = {
            summa_spitball_vec3(0.5f, 0.0f, 0.0f),
            summa_spitball_vec3(-0.5f, 0.0f, 0.0f),
            summa_spitball_vec3(0.0f, 0.5f, 0.0f),
            summa_spitball_vec3(0.0f, -0.5f, 0.0f),
            summa_spitball_vec3(0.0f, 0.0f, 0.5f),
            summa_spitball_vec3(0.0f, 0.0f, -0.5f),
        };
        const SummaSpitballShape oct_shape = summa_spitball_shape_convex_hull(oct_verts, 6u);

        for (int round = 0; round < 4; round++) {
            SummaSpitballBodyId hulls[32] = {};
            for (uint32_t i = 0u; i < 32u; i++) {
                SummaSpitballBodyDesc d = summa_spitball_body_desc_default();
                d.shape                 = oct_shape;
                d.position = summa_spitball_vec3((float)(i % 8u) * 2.0f - 7.0f, 1.0f, (float)(i / 8u) * 2.0f - 3.0f);
                hulls[i]   = summa_spitball_world_create_body(world, &d);
            }
            for (int step = 0; step < 10; step++) {
                summa_spitball_world_step(world, 1.0f / 60.0f);
            }
            for (uint32_t i = 0u; i < 32u; i++) {
                const SummaSpitballVec3 p = summa_spitball_body_get_position(world, hulls[i]);
                SUMMA_TEST_ASSERT(isfinite(p.x) && isfinite(p.y) && isfinite(p.z));
            }
            for (uint32_t i = 0u; i < 32u; i += 2u) {
                SUMMA_TEST_ASSERT(summa_spitball_world_destroy_body(world, hulls[i]));
                hulls[i] = SUMMA_SPITBALL_INVALID_BODY_ID;
            }
            for (uint32_t i = 0u; i < 32u; i += 2u) {
                SummaSpitballBodyDesc d = summa_spitball_body_desc_default();
                d.shape                 = oct_shape;
                d.position = summa_spitball_vec3((float)(i % 8u) * 2.0f - 7.0f, 2.0f, (float)(i / 8u) * 2.0f - 3.0f);
                hulls[i]   = summa_spitball_world_create_body(world, &d);
            }
            for (int step = 0; step < 10; step++) {
                summa_spitball_world_step(world, 1.0f / 60.0f);
            }
            for (uint32_t i = 0u; i < 32u; i++) {
                const SummaSpitballVec3 p = summa_spitball_body_get_position(world, hulls[i]);
                SUMMA_TEST_ASSERT(isfinite(p.x) && isfinite(p.y) && isfinite(p.z));
                SUMMA_TEST_ASSERT(summa_spitball_world_destroy_body(world, hulls[i]));
            }
        }
        SUMMA_TEST_ASSERT_EQ((size_t)1u, summa_spitball_world_body_count(world));
    }
}

void test_ccd_anti_tunneling_thin_geometry(void) {
    /* 1. Verify CCD prevents fast sphere, box, capsule, and convex hull from tunneling a thin wall. */
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    cfg.gravity                  = summa_spitball_vec3_zero();
    cfg.allow_sleeping           = false;
    cfg.enable_ccd               = true;
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        SummaSpitballBodyDesc wall = summa_spitball_body_desc_default();
        wall.type                  = SUMMA_SPITBALL_BODY_STATIC;
        wall.shape                 = summa_spitball_shape_box(summa_spitball_vec3(0.02f, 6.0f, 12.0f));
        wall.position              = summa_spitball_vec3(0.0f, 0.0f, 0.0f);
        wall.restitution           = 0.8f;
        wall.friction              = 0.2f;
        summa_spitball_world_create_body(world, &wall);

        const SummaSpitballVec3 oct_verts[6] = {
            summa_spitball_vec3(0.25f, 0.0f, 0.0f),
            summa_spitball_vec3(-0.25f, 0.0f, 0.0f),
            summa_spitball_vec3(0.0f, 0.25f, 0.0f),
            summa_spitball_vec3(0.0f, -0.25f, 0.0f),
            summa_spitball_vec3(0.0f, 0.0f, 0.25f),
            summa_spitball_vec3(0.0f, 0.0f, -0.25f),
        };

        SummaSpitballShape shapes[4] = {
            summa_spitball_shape_sphere(0.2f),
            summa_spitball_shape_box(summa_spitball_vec3(0.18f, 0.18f, 0.18f)),
            summa_spitball_shape_capsule(0.16f, 0.25f),
            summa_spitball_shape_convex_hull(oct_verts, 6u),
        };
        SummaSpitballBodyId bullets[4] = {};
        for (uint32_t i = 0u; i < 4u; i++) {
            SummaSpitballBodyDesc d = summa_spitball_body_desc_default();
            d.shape                 = shapes[i];
            d.position              = summa_spitball_vec3(-1.5f, 0.0f, -6.0f + (float)i * 4.0f);
            d.linear_velocity       = summa_spitball_vec3(180.0f, 0.0f, 0.0f);
            d.restitution           = 0.8f;
            d.linear_damping        = 0.0f;
            d.angular_damping       = 0.0f;
            d.is_bullet             = (i % 2u == 0u);
            bullets[i]              = summa_spitball_world_create_body(world, &d);
            SUMMA_TEST_ASSERT_EQ(d.is_bullet, summa_spitball_body_is_bullet(world, bullets[i]));
        }

        for (int step = 0; step < 8; step++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
            for (uint32_t i = 0u; i < 4u; i++) {
                const SummaSpitballVec3 p = summa_spitball_body_get_position(world, bullets[i]);
                SUMMA_TEST_ASSERT(isfinite(p.x) && isfinite(p.y) && isfinite(p.z));
                SUMMA_TEST_ASSERT(p.x < 0.0f);
            }
        }
        for (uint32_t i = 0u; i < 4u; i++) {
            const SummaSpitballVec3 v = summa_spitball_body_get_linear_velocity(world, bullets[i]);
            SUMMA_TEST_ASSERT(v.x < -10.0f);
        }
    }

    /* 2. Control check: disabling CCD allows the same ultra-fast body to tunnel. */
    SummaSpitballWorldConfig noccd = summa_spitball_world_config_default();
    noccd.gravity                  = summa_spitball_vec3_zero();
    noccd.enable_ccd               = false;
    SCOPED_WORLD(world, summa_spitball_world_create(&noccd)) {
        SummaSpitballBodyDesc wall = summa_spitball_body_desc_default();
        wall.type                  = SUMMA_SPITBALL_BODY_STATIC;
        wall.shape                 = summa_spitball_shape_box(summa_spitball_vec3(0.02f, 4.0f, 4.0f));
        wall.position              = summa_spitball_vec3(0.0f, 0.0f, 0.0f);
        summa_spitball_world_create_body(world, &wall);

        SummaSpitballBodyDesc b = summa_spitball_body_desc_default();
        b.shape                 = summa_spitball_shape_sphere(0.2f);
        b.position              = summa_spitball_vec3(-1.5f, 0.0f, 0.0f);
        b.linear_velocity       = summa_spitball_vec3(240.0f, 0.0f, 0.0f);
        b.is_bullet             = false;
        SummaSpitballBodyId id  = summa_spitball_world_create_body(world, &b);

        summa_spitball_world_step(world, 1.0f / 60.0f);
        SUMMA_TEST_ASSERT(summa_spitball_body_get_position(world, id).x > 1.0f);

        /* Enabling is_bullet on a body overrides enable_ccd=false. */
        summa_spitball_body_set_bullet(world, id, true);
        SUMMA_TEST_ASSERT(summa_spitball_body_is_bullet(world, id));
        summa_spitball_body_set_position(world, id, summa_spitball_vec3(-1.5f, 0.0f, 0.0f));
        summa_spitball_body_set_linear_velocity(world, id, summa_spitball_vec3(240.0f, 0.0f, 0.0f));
        summa_spitball_world_step(world, 1.0f / 60.0f);
        SUMMA_TEST_ASSERT(summa_spitball_body_get_position(world, id).x < 0.0f);
    }

    /* 3. Dynamic-dynamic swept CCD wakes a sleeping target and transfers momentum. */
    SummaSpitballWorldConfig ddcfg = summa_spitball_world_config_default();
    ddcfg.gravity                  = summa_spitball_vec3_zero();
    ddcfg.enable_ccd               = true;
    SCOPED_WORLD(world, summa_spitball_world_create(&ddcfg)) {
        SummaSpitballBodyDesc tgt = summa_spitball_body_desc_default();
        tgt.shape                 = summa_spitball_shape_sphere(0.35f);
        tgt.position              = summa_spitball_vec3(0.0f, 0.0f, 0.0f);
        tgt.restitution           = 0.9f;
        SummaSpitballBodyId tid   = summa_spitball_world_create_body(world, &tgt);
        summa_spitball_body_set_sleeping(world, tid, true);
        SUMMA_TEST_ASSERT(summa_spitball_body_is_sleeping(world, tid));

        SummaSpitballBodyDesc bul = summa_spitball_body_desc_default();
        bul.shape                 = summa_spitball_shape_sphere(0.25f);
        bul.position              = summa_spitball_vec3(-2.0f, 0.0f, 0.0f);
        bul.linear_velocity       = summa_spitball_vec3(240.0f, 0.0f, 0.0f);
        bul.restitution           = 0.9f;
        bul.is_bullet             = true;
        summa_spitball_world_create_body(world, &bul);

        summa_spitball_world_step(world, 1.0f / 60.0f);
        SUMMA_TEST_ASSERT(!summa_spitball_body_is_sleeping(world, tid));
        SUMMA_TEST_ASSERT(summa_spitball_body_get_linear_velocity(world, tid).x > 20.0f);
    }
}

void test_joints_limits_breakable_and_motor_damping(void) {
    /* 1. Distance joint linear limits [min, max]. */
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    cfg.gravity                  = summa_spitball_vec3(0.0f, -9.81f, 0.0f);
    cfg.allow_sleeping           = false;
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        SummaSpitballBodyDesc da = summa_spitball_body_desc_default();
        da.type                  = SUMMA_SPITBALL_BODY_STATIC;
        da.position              = summa_spitball_vec3(0.0f, 5.0f, 0.0f);
        SummaSpitballBodyId a    = summa_spitball_world_create_body(world, &da);

        SummaSpitballBodyDesc db = summa_spitball_body_desc_default();
        db.position              = summa_spitball_vec3(0.0f, 3.0f, 0.0f);
        SummaSpitballBodyId b    = summa_spitball_world_create_body(world, &db);

        SummaSpitballJointDesc jd = summa_spitball_joint_desc_default(SUMMA_SPITBALL_JOINT_DISTANCE);
        jd.body_a                 = a;
        jd.body_b                 = b;
        jd.enable_limits          = true;
        jd.lower_limit            = 1.0f;
        jd.upper_limit            = 3.0f;
        SummaSpitballJointId jid  = summa_spitball_world_create_joint(world, &jd);
        SUMMA_TEST_ASSERT(summa_spitball_joint_is_valid(world, jid));

        for (int s = 0; s < 120; s++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }
        const float d_hi = summa_spitball_vec3_distance(summa_spitball_body_get_position(world, a),
                                                        summa_spitball_body_get_position(world, b));
        SUMMA_TEST_ASSERT(d_hi <= 3.15f && d_hi >= 2.85f);

        /* Push upward past lower limit: should clamp around 1.0. */
        summa_spitball_world_set_gravity(world, summa_spitball_vec3(0.0f, 15.0f, 0.0f));
        for (int s = 0; s < 120; s++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }
        const float d_lo = summa_spitball_vec3_distance(summa_spitball_body_get_position(world, a),
                                                        summa_spitball_body_get_position(world, b));
        SUMMA_TEST_ASSERT(d_lo >= 0.85f && d_lo <= 1.15f);
    }

    /* 2. Hinge motor damping (passive braking + smooth damped motor tracking) & locked limits. */
    SummaSpitballWorldConfig hcfg = summa_spitball_world_config_default();
    hcfg.gravity                  = summa_spitball_vec3_zero();
    hcfg.allow_sleeping           = false;
    SCOPED_WORLD(world, summa_spitball_world_create(&hcfg)) {
        SummaSpitballBodyDesc da = summa_spitball_body_desc_default();
        da.type                  = SUMMA_SPITBALL_BODY_STATIC;
        SummaSpitballBodyId a    = summa_spitball_world_create_body(world, &da);

        SummaSpitballBodyDesc db = summa_spitball_body_desc_default();
        db.shape                 = summa_spitball_shape_box(summa_spitball_vec3(0.2f, 1.0f, 0.2f));
        db.angular_damping       = 0.0f;
        db.angular_velocity      = summa_spitball_vec3(0.0f, 0.0f, 10.0f);
        SummaSpitballBodyId b    = summa_spitball_world_create_body(world, &db);

        SummaSpitballJointDesc jd = summa_spitball_joint_desc_default(SUMMA_SPITBALL_JOINT_HINGE);
        jd.body_a                 = a;
        jd.body_b                 = b;
        jd.local_axis_a           = summa_spitball_vec3(0.0f, 0.0f, 1.0f);
        jd.local_axis_b           = summa_spitball_vec3(0.0f, 0.0f, 1.0f);
        jd.enable_motor           = false;
        jd.motor_damping          = 6.0f;
        jd.max_motor_force        = 0.0f; /* Unclamped passive viscous brake */
        SummaSpitballJointId jid  = summa_spitball_world_create_joint(world, &jd);

        for (int s = 0; s < 90; s++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }
        SUMMA_TEST_ASSERT(fabsf(summa_spitball_body_get_angular_velocity(world, b).z) < 0.2f);

        /* Now engage damped motor at 4.0 rad/s with runtime setters. */
        summa_spitball_joint_set_motor(world, jid, true, 4.0f, 50.0f);
        summa_spitball_joint_set_motor_damping(world, jid, 8.0f);
        for (int s = 0; s < 90; s++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }
        SUMMA_TEST_ASSERT(approx_f(summa_spitball_body_get_angular_velocity(world, b).z, 4.0f, 0.15f));

        /* Lock limits at current angle. */
        const float cur_ang = summa_spitball_joint_get_hinge_angle(world, jid);
        summa_spitball_joint_set_limits(world, jid, true, cur_ang, cur_ang);
        for (int s = 0; s < 30; s++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }
        SUMMA_TEST_ASSERT(approx_f(summa_spitball_joint_get_hinge_angle(world, jid), cur_ang, 0.05f));
    }

    /* 3. Breakable impulse threshold: holds light load, snaps cleanly on heavy shock. */
    SummaSpitballWorldConfig bcfg = summa_spitball_world_config_default();
    bcfg.gravity                  = summa_spitball_vec3(0.0f, -9.81f, 0.0f);
    bcfg.allow_sleeping           = false;
    SCOPED_WORLD(world, summa_spitball_world_create(&bcfg)) {
        SummaSpitballBodyDesc da = summa_spitball_body_desc_default();
        da.type                  = SUMMA_SPITBALL_BODY_STATIC;
        da.position              = summa_spitball_vec3(0.0f, 5.0f, 0.0f);
        SummaSpitballBodyId a    = summa_spitball_world_create_body(world, &da);

        SummaSpitballBodyDesc db = summa_spitball_body_desc_default();
        db.mass                  = 1.0f;
        db.position              = summa_spitball_vec3(0.0f, 3.0f, 0.0f);
        SummaSpitballBodyId b    = summa_spitball_world_create_body(world, &db);

        SummaSpitballJointDesc jd = summa_spitball_joint_desc_default(SUMMA_SPITBALL_JOINT_DISTANCE);
        jd.body_a                 = a;
        jd.body_b                 = b;
        jd.break_impulse          = 2.0f;
        SummaSpitballJointId jid  = summa_spitball_world_create_joint(world, &jd);

        /* Under 1 kg * 9.81 m/s^2 * (1/60 s) ~= 0.1635 N*s per step, joint stays intact. */
        for (int s = 0; s < 30; s++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }
        SUMMA_TEST_ASSERT(summa_spitball_joint_is_valid(world, jid));
        SUMMA_TEST_ASSERT(summa_spitball_joint_get_reaction_impulse(world, jid) > 0.05f);
        SUMMA_TEST_ASSERT(summa_spitball_joint_get_reaction_impulse(world, jid) < 2.0f);

        /* Apply a sharp downward shock impulse of 15 N*s -> exceeds break_impulse=2.0 -> joint breaks! */
        summa_spitball_body_apply_impulse(world, b, summa_spitball_vec3(0.0f, -15.0f, 0.0f));
        summa_spitball_world_step(world, 1.0f / 60.0f);
        SUMMA_TEST_ASSERT(!summa_spitball_joint_is_valid(world, jid));
        SUMMA_TEST_ASSERT_EQ((size_t)0u, summa_spitball_world_joint_count(world));

        /* Body now falls freely (~2.76 m drop in 0.75 s from y=3.0). */
        for (int s = 0; s < 45; s++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }
        SUMMA_TEST_ASSERT(summa_spitball_body_get_position(world, b).y < 1.5f);
    }
}

void test_tall_stack_and_rolling_capsule_hull_stability(void) {
    /* 1. Tall 10-box vertical stack stability with warm-starting (sleeping disabled). */
    SummaSpitballWorldConfig cfg = summa_spitball_world_config_default();
    cfg.allow_sleeping           = false;
    SCOPED_WORLD(world, summa_spitball_world_create(&cfg)) {
        add_ground_plane(world, 0.8f);
        const SummaSpitballShape box       = summa_spitball_shape_box(summa_spitball_vec3(0.5f, 0.5f, 0.5f));
        SummaSpitballBodyId      stack[10] = {};
        for (uint32_t i = 0u; i < 10u; i++) {
            SummaSpitballBodyDesc d = summa_spitball_body_desc_default();
            d.shape                 = box;
            d.position              = summa_spitball_vec3(0.0f, 0.5f + (float)i * 1.0f, 0.0f);
            d.friction              = 0.8f;
            d.restitution           = 0.0f;
            stack[i]                = summa_spitball_world_create_body(world, &d);
        }

        for (int step = 0; step < 300; step++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }

        for (uint32_t i = 0u; i < 10u; i++) {
            const SummaSpitballVec3 p = summa_spitball_body_get_position(world, stack[i]);
            const SummaSpitballVec3 v = summa_spitball_body_get_linear_velocity(world, stack[i]);
            SUMMA_TEST_ASSERT(approx_f(p.y, 0.5f + (float)i * 1.0f, 0.12f));
            SUMMA_TEST_ASSERT(fabsf(p.x) < 0.1f && fabsf(p.z) < 0.1f);
            SUMMA_TEST_ASSERT(fabsf(v.y) < 0.02f && summa_spitball_vec3_length(v) < 0.25f);
        }
    }

    /* 2. Rolling capsule on plane + resting horizontal capsule on convex hull (2-point manifold stability). */
    SummaSpitballWorldConfig rcfg = summa_spitball_world_config_default();
    rcfg.allow_sleeping           = false;
    SCOPED_WORLD(world, summa_spitball_world_create(&rcfg)) {
        add_ground_plane(world, 0.6f);

        /* Rolling capsule aligned along Z, pushed along +X. */
        SummaSpitballBodyDesc cap = summa_spitball_body_desc_default();
        cap.shape                 = summa_spitball_shape_capsule(0.35f, 0.6f);
        cap.position              = summa_spitball_vec3(-4.0f, 0.36f, 0.0f);
        cap.rotation =
            summa_spitball_quat_from_axis_angle(summa_spitball_vec3(1.0f, 0.0f, 0.0f), SUMMA_SPITBALL_PI * 0.5f);
        cap.linear_velocity     = summa_spitball_vec3(4.0f, 0.0f, 0.0f);
        cap.friction            = 0.7f;
        cap.restitution         = 0.0f;
        SummaSpitballBodyId cid = summa_spitball_world_create_body(world, &cap);

        /* Static flat-topped convex hull pedestal at x=0, z=5. */
        const SummaSpitballVec3 ped_verts[8] = {
            summa_spitball_vec3(-2.0f, -0.5f, -2.0f),
            summa_spitball_vec3(2.0f, -0.5f, -2.0f),
            summa_spitball_vec3(2.0f, -0.5f, 2.0f),
            summa_spitball_vec3(-2.0f, -0.5f, 2.0f),
            summa_spitball_vec3(-2.0f, 0.5f, -2.0f),
            summa_spitball_vec3(2.0f, 0.5f, -2.0f),
            summa_spitball_vec3(2.0f, 0.5f, 2.0f),
            summa_spitball_vec3(-2.0f, 0.5f, 2.0f),
        };
        SummaSpitballBodyDesc ped = summa_spitball_body_desc_default();
        ped.type                  = SUMMA_SPITBALL_BODY_STATIC;
        ped.shape                 = summa_spitball_shape_convex_hull(ped_verts, 8u);
        ped.position              = summa_spitball_vec3(0.0f, 0.5f, 5.0f);
        ped.friction              = 0.7f;
        SummaSpitballBodyId pid   = summa_spitball_world_create_body(world, &ped);

        /* Horizontal capsule resting on top of the convex hull pedestal (top at y=1.0). */
        SummaSpitballBodyDesc hcap = summa_spitball_body_desc_default();
        hcap.shape                 = summa_spitball_shape_capsule(0.3f, 0.6f);
        hcap.position              = summa_spitball_vec3(0.0f, 1.32f, 5.0f);
        hcap.rotation =
            summa_spitball_quat_from_axis_angle(summa_spitball_vec3(0.0f, 0.0f, 1.0f), SUMMA_SPITBALL_PI * 0.5f);
        hcap.friction           = 0.7f;
        hcap.restitution        = 0.0f;
        SummaSpitballBodyId hid = summa_spitball_world_create_body(world, &hcap);

        /* Rolling octagonal convex hull drum on plane at z=-5. */
        SummaSpitballVec3 drum_verts[16] = {};
        for (uint32_t k = 0u; k < 8u; k++) {
            const float ang    = (float)k * (2.0f * SUMMA_SPITBALL_PI / 8.0f);
            const float vx     = 0.45f * cosf(ang);
            const float vy     = 0.45f * sinf(ang);
            drum_verts[k]      = summa_spitball_vec3(vx, vy, -0.4f);
            drum_verts[k + 8u] = summa_spitball_vec3(vx, vy, 0.4f);
        }
        SummaSpitballBodyDesc rhd = summa_spitball_body_desc_default();
        rhd.shape                 = summa_spitball_shape_convex_hull(drum_verts, 16u);
        rhd.position              = summa_spitball_vec3(-3.0f, 0.46f, -5.0f);
        rhd.linear_velocity       = summa_spitball_vec3(3.5f, 0.0f, 0.0f);
        rhd.angular_velocity      = summa_spitball_vec3(0.0f, 0.0f, -7.5f);
        rhd.friction              = 0.6f;
        SummaSpitballBodyId rhid  = summa_spitball_world_create_body(world, &rhd);

        for (int step = 0; step < 180; step++) {
            summa_spitball_world_step(world, 1.0f / 60.0f);
        }

        /* Rolling capsule advanced smoothly along +X while staying grounded near y=0.35. */
        const SummaSpitballVec3 cp = summa_spitball_body_get_position(world, cid);
        SUMMA_TEST_ASSERT(cp.x > 0.0f);
        SUMMA_TEST_ASSERT(approx_f(cp.y, 0.35f, 0.05f));

        /* Resting horizontal capsule on convex hull stays flat and settled with a 2-point manifold. */
        const SummaSpitballVec3 hp = summa_spitball_body_get_position(world, hid);
        const SummaSpitballVec3 hv = summa_spitball_body_get_linear_velocity(world, hid);
        SUMMA_TEST_ASSERT(approx_f(hp.y, 1.3f, 0.05f));
        SUMMA_TEST_ASSERT(summa_spitball_vec3_length(hv) < 0.1f);

        size_t                              mc     = 0u;
        const SummaSpitballContactManifold* ms     = summa_spitball_world_get_manifolds(world, &mc);
        bool                                saw_2p = false;
        for (size_t i = 0u; i < mc; i++) {
            const bool pair =
                (summa_spitball_body_id_eq(ms[i].body_a, hid) && summa_spitball_body_id_eq(ms[i].body_b, pid)) ||
                (summa_spitball_body_id_eq(ms[i].body_a, pid) && summa_spitball_body_id_eq(ms[i].body_b, hid));
            if (pair && ms[i].point_count >= 2u) {
                saw_2p = true;
                break;
            }
        }
        SUMMA_TEST_ASSERT(saw_2p);

        /* Rolling convex hull stayed finite, grounded, and settled cleanly. */
        const SummaSpitballVec3 rhp = summa_spitball_body_get_position(world, rhid);
        SUMMA_TEST_ASSERT(isfinite(rhp.x) && isfinite(rhp.y) && isfinite(rhp.z));
        SUMMA_TEST_ASSERT(rhp.x > -2.0f && rhp.y > 0.3f && rhp.y < 0.7f);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("spitball", argc, argv);
    SUMMA_TEST_RUN(test_math_primitives);
    SUMMA_TEST_RUN(test_shapes_mass_and_handles);
    SUMMA_TEST_RUN(test_free_fall_analytical);
    SUMMA_TEST_RUN(test_restitution_bounce);
    SUMMA_TEST_RUN(test_box_stack_stability);
    SUMMA_TEST_RUN(test_inclined_plane_friction);
    SUMMA_TEST_RUN(test_convex_hull_gjk_epa);
    SUMMA_TEST_RUN(test_capsule_collisions);
    SUMMA_TEST_RUN(test_sleeping_and_waking);
    SUMMA_TEST_RUN(test_joint_point_pendulum);
    SUMMA_TEST_RUN(test_joint_distance);
    SUMMA_TEST_RUN(test_joint_spring);
    SUMMA_TEST_RUN(test_joint_hinge_motor_and_limits);
    SUMMA_TEST_RUN(test_joint_slider);
    SUMMA_TEST_RUN(test_axis_locks_and_filters);
    SUMMA_TEST_RUN(test_sensor_contact_events);
    SUMMA_TEST_RUN(test_spatial_queries);
    SUMMA_TEST_RUN(test_box_box_sat_cases);
    SUMMA_TEST_RUN(test_large_box_pile_and_stack);
    SUMMA_TEST_RUN(test_sleeping_pile_localized_wake);
    SUMMA_TEST_RUN(test_capsule_box_and_lazy_manifolds);
    SUMMA_TEST_RUN(test_hull_pool_lifecycle);
    SUMMA_TEST_RUN(test_ccd_anti_tunneling_thin_geometry);
    SUMMA_TEST_RUN(test_joints_limits_breakable_and_motor_damping);
    SUMMA_TEST_RUN(test_tall_stack_and_rolling_capsule_hull_stability);
    return summa_test_end();
}
