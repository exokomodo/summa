/* Benchmark for summa/spitball 3D rigid-body physics workloads. */

#define SUMMA_SPITBALL_IMPLEMENTATION
#include <summa/spitball/spitball.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct {
    uint32_t state;
} BenchRng;

static uint32_t rng_next_u32(BenchRng* const rng) {
    uint32_t x = rng->state;
    x ^= x << 13u;
    x ^= x >> 17u;
    x ^= x << 5u;
    rng->state = x;
    return x;
}

static float rng_range(BenchRng* const rng, const float lo, const float hi) {
    const float u = (float)(rng_next_u32(rng) & 0x00FFFFFFu) / (float)0x01000000u;
    return lo + (hi - lo) * u;
}

static double elapsed_ms(const struct timespec start, const struct timespec end) {
    const double s  = (double)(end.tv_sec - start.tv_sec) * 1000.0;
    const double ns = (double)(end.tv_nsec - start.tv_nsec) / 1000000.0;
    return s + ns;
}

static void add_ground_and_walls(SummaSpitballWorld* const world, const float half_span, const float friction) {
    SummaSpitballBodyDesc ground = summa_spitball_body_desc_default();
    ground.type                  = SUMMA_SPITBALL_BODY_STATIC;
    ground.shape                 = summa_spitball_shape_plane(summa_spitball_vec3(0.0f, 1.0f, 0.0f), 0.0f);
    ground.friction              = friction;
    ground.restitution           = 0.0f;
    summa_spitball_world_create_body(world, &ground);

    const float wall_h     = 4.0f;
    const float wall_thick = 0.5f;

    SummaSpitballBodyDesc wx = summa_spitball_body_desc_default();
    wx.type                  = SUMMA_SPITBALL_BODY_STATIC;
    wx.shape                 = summa_spitball_shape_box(summa_spitball_vec3(wall_thick, wall_h, half_span + 1.0f));
    wx.friction              = friction;
    wx.position              = summa_spitball_vec3(-(half_span + wall_thick), wall_h, 0.0f);
    summa_spitball_world_create_body(world, &wx);
    wx.position = summa_spitball_vec3(half_span + wall_thick, wall_h, 0.0f);
    summa_spitball_world_create_body(world, &wx);

    SummaSpitballBodyDesc wz = summa_spitball_body_desc_default();
    wz.type                  = SUMMA_SPITBALL_BODY_STATIC;
    wz.shape                 = summa_spitball_shape_box(summa_spitball_vec3(half_span + 1.0f, wall_h, wall_thick));
    wz.friction              = friction;
    wz.position              = summa_spitball_vec3(0.0f, wall_h, -(half_span + wall_thick));
    summa_spitball_world_create_body(world, &wz);
    wz.position = summa_spitball_vec3(0.0f, wall_h, half_span + wall_thick);
    summa_spitball_world_create_body(world, &wz);
}

static SummaSpitballShape make_octahedron_hull(const float radius) {
    const SummaSpitballVec3 verts[6] = {
        summa_spitball_vec3(radius, 0.0f, 0.0f),
        summa_spitball_vec3(-radius, 0.0f, 0.0f),
        summa_spitball_vec3(0.0f, radius, 0.0f),
        summa_spitball_vec3(0.0f, -radius, 0.0f),
        summa_spitball_vec3(0.0f, 0.0f, radius),
        summa_spitball_vec3(0.0f, 0.0f, -radius),
    };
    return summa_spitball_shape_convex_hull(verts, 6u);
}

static SummaSpitballShape make_tapered_prism_hull(const float base_r, const float top_r, const float half_h) {
    const SummaSpitballVec3 verts[8] = {
        summa_spitball_vec3(-base_r, -half_h, -base_r),
        summa_spitball_vec3(base_r, -half_h, -base_r),
        summa_spitball_vec3(base_r, -half_h, base_r),
        summa_spitball_vec3(-base_r, -half_h, base_r),
        summa_spitball_vec3(-top_r, half_h, -top_r),
        summa_spitball_vec3(top_r, half_h, -top_r),
        summa_spitball_vec3(top_r, half_h, top_r),
        summa_spitball_vec3(-top_r, half_h, top_r),
    };
    return summa_spitball_shape_convex_hull(verts, 8u);
}

static void run_box_pile_250(void) {
    SummaSpitballWorldConfig cfg   = summa_spitball_world_config_default();
    SummaSpitballWorld*      world = summa_spitball_world_create(&cfg);
    add_ground_and_walls(world, 4.5f, 0.6f);

    BenchRng rng = {.state = 0x13572468u};
    for (uint32_t i = 0u; i < 250u; i++) {
        const uint32_t ix = i % 5u;
        const uint32_t iz = (i / 5u) % 5u;
        const uint32_t iy = i / 25u;

        SummaSpitballBodyDesc bd = summa_spitball_body_desc_default();
        const float           hx = rng_range(&rng, 0.38f, 0.44f);
        const float           hy = rng_range(&rng, 0.38f, 0.44f);
        const float           hz = rng_range(&rng, 0.38f, 0.44f);
        bd.shape                 = summa_spitball_shape_box(summa_spitball_vec3(hx, hy, hz));
        bd.position              = summa_spitball_vec3(((float)ix - 2.0f) * 1.45f + rng_range(&rng, -0.15f, 0.15f),
                                                       0.9f + (float)iy * 1.15f,
                                                       ((float)iz - 2.0f) * 1.45f + rng_range(&rng, -0.15f, 0.15f));
        bd.rotation              = summa_spitball_quat_from_euler(
            rng_range(&rng, -0.25f, 0.25f), rng_range(&rng, -0.35f, 0.35f), rng_range(&rng, -0.25f, 0.25f));
        bd.friction    = 0.6f;
        bd.restitution = 0.05f;
        summa_spitball_world_create_body(world, &bd);
    }

    const uint32_t  steps = 180u;
    const float     dt    = 1.0f / 60.0f;
    struct timespec t0    = {};
    struct timespec t1    = {};
    timespec_get(&t0, TIME_UTC);
    for (uint32_t s = 0u; s < steps; s++) {
        summa_spitball_world_step(world, dt);
    }
    timespec_get(&t1, TIME_UTC);

    const double total = elapsed_ms(t0, t1);
    printf("spitball/box_pile_250      bodies=%-4zu steps=%-4u ms/step=%.4f  total_ms=%.2f\n",
           summa_spitball_world_body_count(world),
           steps,
           total / (double)steps,
           total);
    summa_spitball_world_destroy(world);
}

static void run_box_stack_64(void) {
    SummaSpitballWorldConfig cfg   = summa_spitball_world_config_default();
    SummaSpitballWorld*      world = summa_spitball_world_create(&cfg);

    SummaSpitballBodyDesc ground = summa_spitball_body_desc_default();
    ground.type                  = SUMMA_SPITBALL_BODY_STATIC;
    ground.shape                 = summa_spitball_shape_plane(summa_spitball_vec3(0.0f, 1.0f, 0.0f), 0.0f);
    ground.friction              = 0.8f;
    ground.restitution           = 0.0f;
    summa_spitball_world_create_body(world, &ground);

    for (uint32_t gx = 0u; gx < 4u; gx++) {
        for (uint32_t gz = 0u; gz < 2u; gz++) {
            const float bx = ((float)gx - 1.5f) * 2.5f;
            const float bz = ((float)gz - 0.5f) * 2.5f;
            for (uint32_t level = 0u; level < 8u; level++) {
                SummaSpitballBodyDesc bd = summa_spitball_body_desc_default();
                bd.shape                 = summa_spitball_shape_box(summa_spitball_vec3(0.5f, 0.5f, 0.5f));
                bd.position              = summa_spitball_vec3(bx, 0.5f + (float)level * 1.0f, bz);
                bd.friction              = 0.8f;
                bd.restitution           = 0.0f;
                summa_spitball_world_create_body(world, &bd);
            }
        }
    }

    const uint32_t  steps = 240u;
    const float     dt    = 1.0f / 60.0f;
    struct timespec t0    = {};
    struct timespec t1    = {};
    timespec_get(&t0, TIME_UTC);
    for (uint32_t s = 0u; s < steps; s++) {
        summa_spitball_world_step(world, dt);
    }
    timespec_get(&t1, TIME_UTC);

    const double total = elapsed_ms(t0, t1);
    printf("spitball/box_stack_64      bodies=%-4zu steps=%-4u ms/step=%.4f  total_ms=%.2f\n",
           summa_spitball_world_body_count(world),
           steps,
           total / (double)steps,
           total);
    summa_spitball_world_destroy(world);
}

static void run_sphere_pile_400(void) {
    SummaSpitballWorldConfig cfg   = summa_spitball_world_config_default();
    SummaSpitballWorld*      world = summa_spitball_world_create(&cfg);
    add_ground_and_walls(world, 5.0f, 0.4f);

    BenchRng rng = {.state = 0x24681357u};
    for (uint32_t i = 0u; i < 400u; i++) {
        const uint32_t ix = i % 8u;
        const uint32_t iz = (i / 8u) % 5u;
        const uint32_t iy = i / 40u;

        SummaSpitballBodyDesc bd = summa_spitball_body_desc_default();
        bd.shape                 = summa_spitball_shape_sphere(rng_range(&rng, 0.35f, 0.42f));
        bd.position              = summa_spitball_vec3(((float)ix - 3.5f) * 1.1f + rng_range(&rng, -0.1f, 0.1f),
                                                       0.8f + (float)iy * 1.0f,
                                                       ((float)iz - 2.0f) * 1.6f + rng_range(&rng, -0.1f, 0.1f));
        bd.friction              = 0.4f;
        bd.restitution           = 0.15f;
        summa_spitball_world_create_body(world, &bd);
    }

    const uint32_t  steps = 180u;
    const float     dt    = 1.0f / 60.0f;
    struct timespec t0    = {};
    struct timespec t1    = {};
    timespec_get(&t0, TIME_UTC);
    for (uint32_t s = 0u; s < steps; s++) {
        summa_spitball_world_step(world, dt);
    }
    timespec_get(&t1, TIME_UTC);

    const double total = elapsed_ms(t0, t1);
    printf("spitball/sphere_pile_400   bodies=%-4zu steps=%-4u ms/step=%.4f  total_ms=%.2f\n",
           summa_spitball_world_body_count(world),
           steps,
           total / (double)steps,
           total);
    summa_spitball_world_destroy(world);
}

static void run_mixed_hulls_150(void) {
    SummaSpitballWorldConfig cfg   = summa_spitball_world_config_default();
    SummaSpitballWorld*      world = summa_spitball_world_create(&cfg);
    add_ground_and_walls(world, 6.0f, 0.6f);

    const SummaSpitballShape oct_shape   = make_octahedron_hull(0.45f);
    const SummaSpitballShape prism_shape = make_tapered_prism_hull(0.42f, 0.28f, 0.40f);
    const SummaSpitballShape box_shape   = summa_spitball_shape_box(summa_spitball_vec3(0.42f, 0.36f, 0.42f));
    const SummaSpitballShape cap_shape   = summa_spitball_shape_capsule(0.30f, 0.40f);

    BenchRng            rng      = {.state = 0x9E3779B9u};
    SummaSpitballBodyId ids[150] = {};
    for (uint32_t i = 0u; i < 150u; i++) {
        const uint32_t ix = i % 5u;
        const uint32_t iz = (i / 5u) % 5u;
        const uint32_t iy = i / 25u;

        SummaSpitballBodyDesc bd = summa_spitball_body_desc_default();
        const uint32_t        k  = i % 3u;
        if (k == 0u) {
            bd.shape = box_shape;
        } else if (k == 1u) {
            bd.shape = cap_shape;
        } else {
            bd.shape = ((i / 3u) % 2u == 0u) ? oct_shape : prism_shape;
        }
        bd.position = summa_spitball_vec3(((float)ix - 2.0f) * 1.9f + rng_range(&rng, -0.1f, 0.1f),
                                          1.2f + (float)iy * 1.4f,
                                          ((float)iz - 2.0f) * 1.9f + rng_range(&rng, -0.1f, 0.1f));
        bd.rotation = summa_spitball_quat_from_euler(
            rng_range(&rng, -0.4f, 0.4f), rng_range(&rng, -0.4f, 0.4f), rng_range(&rng, -0.4f, 0.4f));
        bd.friction    = 0.6f;
        bd.restitution = 0.05f;
        ids[i]         = summa_spitball_world_create_body(world, &bd);
    }

    for (uint32_t j = 0u; j < 25u; j++) {
        const uint32_t               row      = j;
        const uint32_t               idx_a    = row * 5u;
        const uint32_t               idx_b    = idx_a + 1u;
        const SummaSpitballJointType types[4] = {
            SUMMA_SPITBALL_JOINT_POINT,
            SUMMA_SPITBALL_JOINT_DISTANCE,
            SUMMA_SPITBALL_JOINT_SPRING,
            SUMMA_SPITBALL_JOINT_HINGE,
        };
        const SummaSpitballJointType jt = types[j % 4u];
        SummaSpitballJointDesc       jd = summa_spitball_joint_desc_default(jt);
        jd.body_a                       = ids[idx_a];
        jd.body_b                       = ids[idx_b];
        jd.collide_connected            = false;
        if (jt == SUMMA_SPITBALL_JOINT_POINT || jt == SUMMA_SPITBALL_JOINT_HINGE) {
            jd.local_anchor_a = summa_spitball_vec3(0.95f, 0.0f, 0.0f);
            jd.local_anchor_b = summa_spitball_vec3(-0.95f, 0.0f, 0.0f);
            jd.local_axis_a   = summa_spitball_vec3(0.0f, 0.0f, 1.0f);
            jd.local_axis_b   = summa_spitball_vec3(0.0f, 0.0f, 1.0f);
        } else if (jt == SUMMA_SPITBALL_JOINT_SPRING) {
            jd.rest_length = 1.9f;
            jd.stiffness   = 60.0f;
            jd.damping     = 4.0f;
        }
        summa_spitball_world_create_joint(world, &jd);
    }

    const uint32_t  steps = 180u;
    const float     dt    = 1.0f / 60.0f;
    struct timespec t0    = {};
    struct timespec t1    = {};
    timespec_get(&t0, TIME_UTC);
    for (uint32_t s = 0u; s < steps; s++) {
        summa_spitball_world_step(world, dt);
    }
    timespec_get(&t1, TIME_UTC);

    const double total = elapsed_ms(t0, t1);
    printf("spitball/mixed_hulls_150   bodies=%-4zu steps=%-4u ms/step=%.4f  total_ms=%.2f\n",
           summa_spitball_world_body_count(world),
           steps,
           total / (double)steps,
           total);
    summa_spitball_world_destroy(world);
}

static void run_sleeping_pile_500(void) {
    SummaSpitballWorldConfig cfg   = summa_spitball_world_config_default();
    SummaSpitballWorld*      world = summa_spitball_world_create(&cfg);

    SummaSpitballBodyDesc ground = summa_spitball_body_desc_default();
    ground.type                  = SUMMA_SPITBALL_BODY_STATIC;
    ground.shape                 = summa_spitball_shape_plane(summa_spitball_vec3(0.0f, 1.0f, 0.0f), 0.0f);
    ground.friction              = 0.8f;
    summa_spitball_world_create_body(world, &ground);

    SummaSpitballBodyId ids[500] = {};
    uint32_t            count    = 0u;
    for (uint32_t gx = 0u; gx < 10u; gx++) {
        for (uint32_t gz = 0u; gz < 10u; gz++) {
            const float bx = ((float)gx - 4.5f) * 1.6f;
            const float bz = ((float)gz - 4.5f) * 1.6f;
            for (uint32_t level = 0u; level < 5u; level++) {
                SummaSpitballBodyDesc bd = summa_spitball_body_desc_default();
                bd.shape                 = summa_spitball_shape_box(summa_spitball_vec3(0.4f, 0.4f, 0.4f));
                bd.position              = summa_spitball_vec3(bx, 0.4f + (float)level * 0.8f, bz);
                bd.friction              = 0.8f;
                bd.restitution           = 0.0f;
                ids[count++]             = summa_spitball_world_create_body(world, &bd);
            }
        }
    }

    const float dt = 1.0f / 60.0f;
    /* Two warmup steps build resting contact manifolds before sleeping all 500 boxes. */
    for (uint32_t w = 0u; w < 2u; w++) {
        summa_spitball_world_step(world, dt);
    }
    for (uint32_t i = 0u; i < 500u; i++) {
        summa_spitball_body_set_sleeping(world, ids[i], true);
    }

    /* One falling projectile box drops toward the center cluster. */
    SummaSpitballBodyDesc drop = summa_spitball_body_desc_default();
    drop.shape                 = summa_spitball_shape_box(summa_spitball_vec3(0.6f, 0.5f, 0.6f));
    drop.position              = summa_spitball_vec3(0.0f, 18.0f, 0.0f);
    drop.friction              = 0.8f;
    summa_spitball_world_create_body(world, &drop);

    const uint32_t  steps = 180u;
    struct timespec t0    = {};
    struct timespec t1    = {};
    timespec_get(&t0, TIME_UTC);
    for (uint32_t s = 0u; s < steps; s++) {
        summa_spitball_world_step(world, dt);
    }
    timespec_get(&t1, TIME_UTC);

    const double total = elapsed_ms(t0, t1);
    printf("spitball/sleeping_pile_500 bodies=%-4zu steps=%-4u ms/step=%.4f  total_ms=%.2f\n",
           summa_spitball_world_body_count(world),
           steps,
           total / (double)steps,
           total);
    summa_spitball_world_destroy(world);
}

static void run_raycast_batch_2000(void) {
    SummaSpitballWorldConfig cfg   = summa_spitball_world_config_default();
    SummaSpitballWorld*      world = summa_spitball_world_create(&cfg);

    SummaSpitballBodyDesc ground = summa_spitball_body_desc_default();
    ground.type                  = SUMMA_SPITBALL_BODY_STATIC;
    ground.shape                 = summa_spitball_shape_plane(summa_spitball_vec3(0.0f, 1.0f, 0.0f), 0.0f);
    summa_spitball_world_create_body(world, &ground);

    const SummaSpitballShape sph_shape  = summa_spitball_shape_sphere(0.65f);
    const SummaSpitballShape box_shape  = summa_spitball_shape_box(summa_spitball_vec3(0.6f, 0.55f, 0.6f));
    const SummaSpitballShape cap_shape  = summa_spitball_shape_capsule(0.42f, 0.55f);
    const SummaSpitballShape hull_shape = make_octahedron_hull(0.70f);

    BenchRng rng = {.state = 0xDEADBEEFu};
    for (uint32_t i = 0u; i < 300u; i++) {
        const uint32_t ix = i % 10u;
        const uint32_t iy = (i / 10u) % 5u;
        const uint32_t iz = i / 50u;

        SummaSpitballBodyDesc bd = summa_spitball_body_desc_default();
        bd.type                  = SUMMA_SPITBALL_BODY_STATIC;
        const uint32_t kind      = i % 4u;
        if (kind == 0u) {
            bd.shape = sph_shape;
        } else if (kind == 1u) {
            bd.shape = box_shape;
        } else if (kind == 2u) {
            bd.shape = cap_shape;
        } else {
            bd.shape = hull_shape;
        }
        bd.position = summa_spitball_vec3(-12.0f + (float)ix * (24.0f / 9.0f),
                                          1.0f + (float)iy * (15.0f / 4.0f),
                                          -12.0f + (float)iz * (24.0f / 5.0f));
        bd.rotation = summa_spitball_quat_from_euler(
            rng_range(&rng, -0.8f, 0.8f), rng_range(&rng, -0.8f, 0.8f), rng_range(&rng, -0.8f, 0.8f));
        summa_spitball_world_create_body(world, &bd);
    }

    const uint32_t    ray_count     = 2000u;
    SummaSpitballVec3 origins[2000] = {};
    SummaSpitballVec3 dirs[2000]    = {};
    for (uint32_t r = 0u; r < ray_count; r++) {
        const SummaSpitballVec3 o = summa_spitball_vec3(
            rng_range(&rng, -18.0f, 18.0f), rng_range(&rng, 0.5f, 22.0f), rng_range(&rng, -18.0f, 18.0f));
        const SummaSpitballVec3 target = summa_spitball_vec3(
            rng_range(&rng, -10.0f, 10.0f), rng_range(&rng, 0.5f, 15.0f), rng_range(&rng, -10.0f, 10.0f));
        origins[r] = o;
        dirs[r]    = summa_spitball_vec3_normalize(summa_spitball_vec3_sub(target, o));
    }

    const SummaSpitballQueryFilter filter = summa_spitball_query_filter_default();
    size_t                         hits   = 0u;
    struct timespec                t0     = {};
    struct timespec                t1     = {};
    timespec_get(&t0, TIME_UTC);
    for (uint32_t r = 0u; r < ray_count; r++) {
        SummaSpitballRaycastHit hit = {};
        if (summa_spitball_raycast_closest(world, origins[r], dirs[r], 60.0f, filter, &hit)) {
            hits++;
        }
    }
    timespec_get(&t1, TIME_UTC);

    const double total = elapsed_ms(t0, t1);
    printf("spitball/raycast_batch_2000 bodies=%-4zu rays=%-4u hits=%-4zu us/ray=%.3f  total_ms=%.2f\n",
           summa_spitball_world_body_count(world),
           ray_count,
           hits,
           (total * 1000.0) / (double)ray_count,
           total);
    summa_spitball_world_destroy(world);
}

static void print_help(const char* const argv0) {
    printf("Usage: %s [--case <name>] [--help]\n", argv0);
    printf("Cases: box_pile_250, box_stack_64, sphere_pile_400, mixed_hulls_150, sleeping_pile_500, "
           "raycast_batch_2000\n");
}

int main(int argc, char** argv) {
    const char* only_case = nullptr;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_help(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--case") == 0 && i + 1 < argc) {
            only_case = argv[++i];
        }
    }

    if (only_case == nullptr || strcmp(only_case, "box_pile_250") == 0) {
        run_box_pile_250();
    }
    if (only_case == nullptr || strcmp(only_case, "box_stack_64") == 0) {
        run_box_stack_64();
    }
    if (only_case == nullptr || strcmp(only_case, "sphere_pile_400") == 0) {
        run_sphere_pile_400();
    }
    if (only_case == nullptr || strcmp(only_case, "mixed_hulls_150") == 0) {
        run_mixed_hulls_150();
    }
    if (only_case == nullptr || strcmp(only_case, "sleeping_pile_500") == 0) {
        run_sleeping_pile_500();
    }
    if (only_case == nullptr || strcmp(only_case, "raycast_batch_2000") == 0) {
        run_raycast_batch_2000();
    }
    return 0;
}
