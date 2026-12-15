/* Benchmark suite for summa/spitflat 2D rigid-body physics engine. */

#define SUMMA_SPITFLAT_IMPLEMENTATION
#include <summa/spitflat/spitflat.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double elapsed_ms(const struct timespec start, const struct timespec end) {
    const double s  = (double)(end.tv_sec - start.tv_sec) * 1000.0;
    const double ns = (double)(end.tv_nsec - start.tv_nsec) / 1000000.0;
    return s + ns;
}

static uint32_t lcg_next(uint32_t* state) {
    *state = (*state * 1664525u) + 1013904223u;
    return *state;
}

static double lcg_unit(uint32_t* state) {
    return (double)(lcg_next(state) >> 8u) / 16777216.0;
}

static double lcg_range(uint32_t* state, double lo, double hi) {
    return lo + (hi - lo) * lcg_unit(state);
}

static SummaSpitflatShape make_regular_poly(uint32_t sides, double radius) {
    SummaSpitflatVec2 verts[16] = {};
    uint32_t          n         = sides < 16u ? sides : 16u;
    for (uint32_t i = 0u; i < n; i++) {
        double theta = SUMMA_SPITFLAT_TWO_PI * (double)i / (double)n;
        verts[i]     = summa_spitflat_vec2(radius * cos(theta), radius * sin(theta));
    }
    return summa_spitflat_shape_polygon(verts, n);
}

static void add_container(SummaSpitflatWorld* w, double half_w, double wall_h) {
    SummaSpitflatBodyDef bd = summa_spitflat_body_def_default();
    bd.type                 = SUMMA_SPITFLAT_BODY_STATIC;
    bd.friction             = 0.5;
    bd.restitution          = 0.0;

    /* Floor */
    bd.shape    = summa_spitflat_shape_box(half_w + 1.0, 0.5);
    bd.position = summa_spitflat_vec2(0.0, -0.5);
    (void)summa_spitflat_body_create(w, &bd);

    /* Left wall */
    bd.shape    = summa_spitflat_shape_box(0.5, 0.5 * wall_h);
    bd.position = summa_spitflat_vec2(-(half_w + 0.5), 0.5 * wall_h);
    (void)summa_spitflat_body_create(w, &bd);

    /* Right wall */
    bd.position = summa_spitflat_vec2(half_w + 0.5, 0.5 * wall_h);
    (void)summa_spitflat_body_create(w, &bd);
}

static void bench_box_pile_400(void) {
    SummaSpitflatWorldConfig cfg = summa_spitflat_world_config_default();
    SummaSpitflatWorld*      w   = summa_spitflat_world_create(&cfg);
    add_container(w, 12.0, 30.0);

    uint32_t             rng = 0x12345678u;
    SummaSpitflatBodyDef bd  = summa_spitflat_body_def_default();
    bd.shape                 = summa_spitflat_shape_box(0.45, 0.45);
    bd.friction              = 0.5;
    bd.restitution           = 0.05;

    for (uint32_t row = 0u; row < 20u; row++) {
        for (uint32_t col = 0u; col < 20u; col++) {
            double jx   = lcg_range(&rng, -0.04, 0.04);
            double jang = lcg_range(&rng, -0.08, 0.08);
            bd.position = summa_spitflat_vec2(-9.975 + (double)col * 1.05 + jx, 0.6 + (double)row * 1.02);
            bd.angle    = jang;
            (void)summa_spitflat_body_create(w, &bd);
        }
    }

    const uint32_t  steps = 180u;
    const double    dt    = 1.0 / 60.0;
    uint64_t        csum  = 0u;
    struct timespec t0, t1;

    timespec_get(&t0, TIME_UTC);
    for (uint32_t s = 0u; s < steps; s++) {
        summa_spitflat_world_step(w, dt);
        csum += summa_spitflat_world_get_contact_count(w);
    }
    timespec_get(&t1, TIME_UTC);

    double total_ms = elapsed_ms(t0, t1);
    printf("spitflat/box_pile_400         steps=%-4u total_ms=%8.3f  ms/step=%7.4f  contacts=%llu\n",
           steps,
           total_ms,
           total_ms / (double)steps,
           (unsigned long long)csum);
    summa_spitflat_world_destroy(w);
}

static void bench_box_stack_100(void) {
    SummaSpitflatWorldConfig cfg = summa_spitflat_world_config_default();
    SummaSpitflatWorld*      w   = summa_spitflat_world_create(&cfg);

    SummaSpitflatBodyDef floor_def = summa_spitflat_body_def_default();
    floor_def.type                 = SUMMA_SPITFLAT_BODY_STATIC;
    floor_def.shape                = summa_spitflat_shape_box(40.0, 0.5);
    floor_def.position             = summa_spitflat_vec2(0.0, -0.5);
    floor_def.friction             = 0.6;
    (void)summa_spitflat_body_create(w, &floor_def);

    SummaSpitflatBodyDef bd = summa_spitflat_body_def_default();
    bd.shape                = summa_spitflat_shape_box(0.5, 0.5);
    bd.friction             = 0.6;
    bd.restitution          = 0.0;

    for (uint32_t col = 0u; col < 10u; col++) {
        double x = -13.5 + (double)col * 3.0;
        for (uint32_t row = 0u; row < 10u; row++) {
            bd.position = summa_spitflat_vec2(x, 0.5 + (double)row * 1.002);
            (void)summa_spitflat_body_create(w, &bd);
        }
    }

    const uint32_t  steps = 240u;
    const double    dt    = 1.0 / 60.0;
    uint64_t        csum  = 0u;
    struct timespec t0, t1;

    timespec_get(&t0, TIME_UTC);
    for (uint32_t s = 0u; s < steps; s++) {
        summa_spitflat_world_step(w, dt);
        csum += summa_spitflat_world_get_contact_count(w);
    }
    timespec_get(&t1, TIME_UTC);

    double total_ms = elapsed_ms(t0, t1);
    printf("spitflat/box_stack_100        steps=%-4u total_ms=%8.3f  ms/step=%7.4f  contacts=%llu\n",
           steps,
           total_ms,
           total_ms / (double)steps,
           (unsigned long long)csum);
    summa_spitflat_world_destroy(w);
}

static void bench_circle_pile_600(void) {
    SummaSpitflatWorldConfig cfg = summa_spitflat_world_config_default();
    SummaSpitflatWorld*      w   = summa_spitflat_world_create(&cfg);

    /* Basin: floor + angled side walls */
    SummaSpitflatBodyDef wall_def = summa_spitflat_body_def_default();
    wall_def.type                 = SUMMA_SPITFLAT_BODY_STATIC;
    wall_def.friction             = 0.35;
    wall_def.restitution          = 0.1;

    wall_def.shape    = summa_spitflat_shape_box(16.0, 0.5);
    wall_def.position = summa_spitflat_vec2(0.0, -0.5);
    (void)summa_spitflat_body_create(w, &wall_def);

    wall_def.shape    = summa_spitflat_shape_box(0.5, 13.0);
    wall_def.position = summa_spitflat_vec2(-15.5, 12.4);
    wall_def.angle    = 0.3;
    (void)summa_spitflat_body_create(w, &wall_def);

    wall_def.position = summa_spitflat_vec2(15.5, 12.4);
    wall_def.angle    = -0.3;
    (void)summa_spitflat_body_create(w, &wall_def);

    uint32_t             rng = 0xCAFEBABEu;
    SummaSpitflatBodyDef bd  = summa_spitflat_body_def_default();
    bd.friction              = 0.3;
    bd.restitution           = 0.1;

    for (uint32_t row = 0u; row < 24u; row++) {
        for (uint32_t col = 0u; col < 25u; col++) {
            double r    = lcg_range(&rng, 0.32, 0.42);
            double jx   = lcg_range(&rng, -0.04, 0.04);
            bd.shape    = summa_spitflat_shape_circle(r, summa_spitflat_vec2_zero());
            bd.position = summa_spitflat_vec2(-11.4 + (double)col * 0.95 + jx, 0.6 + (double)row * 0.94);
            (void)summa_spitflat_body_create(w, &bd);
        }
    }

    const uint32_t  steps = 180u;
    const double    dt    = 1.0 / 60.0;
    uint64_t        csum  = 0u;
    struct timespec t0, t1;

    timespec_get(&t0, TIME_UTC);
    for (uint32_t s = 0u; s < steps; s++) {
        summa_spitflat_world_step(w, dt);
        csum += summa_spitflat_world_get_contact_count(w);
    }
    timespec_get(&t1, TIME_UTC);

    double total_ms = elapsed_ms(t0, t1);
    printf("spitflat/circle_pile_600      steps=%-4u total_ms=%8.3f  ms/step=%7.4f  contacts=%llu\n",
           steps,
           total_ms,
           total_ms / (double)steps,
           (unsigned long long)csum);
    summa_spitflat_world_destroy(w);
}

static void bench_mixed_poly_joints_250(void) {
    SummaSpitflatWorldConfig cfg = summa_spitflat_world_config_default();
    SummaSpitflatWorld*      w   = summa_spitflat_world_create(&cfg);
    add_container(w, 14.0, 30.0);

    SummaSpitflatBodyDef anc_def = summa_spitflat_body_def_default();
    anc_def.type                 = SUMMA_SPITFLAT_BODY_STATIC;
    anc_def.shape                = summa_spitflat_shape_circle(0.15, summa_spitflat_vec2_zero());
    anc_def.category_bits        = 0u;
    anc_def.mask_bits            = 0u;

    /* 5 chains of 4 capsules -> 20 bodies, 20 revolute joints */
    for (uint32_t c = 0u; c < 5u; c++) {
        double ax                = -10.0 + (double)c * 5.0;
        double ay                = 24.0;
        anc_def.position         = summa_spitflat_vec2(ax, ay);
        SummaSpitflatBodyId prev = summa_spitflat_body_create(w, &anc_def);

        for (uint32_t seg = 0u; seg < 4u; seg++) {
            SummaSpitflatBodyDef cdef = summa_spitflat_body_def_default();
            cdef.shape =
                summa_spitflat_shape_capsule(summa_spitflat_vec2(-0.5, 0.0), summa_spitflat_vec2(0.5, 0.0), 0.16);
            cdef.position             = summa_spitflat_vec2(ax + 0.5 + (double)seg * 1.0, ay);
            SummaSpitflatBodyId   cur = summa_spitflat_body_create(w, &cdef);
            SummaSpitflatJointDef jd =
                summa_spitflat_joint_def_revolute(prev, cur, summa_spitflat_vec2(ax + (double)seg * 1.0, ay));
            (void)summa_spitflat_joint_create(w, &jd);
            prev = cur;
        }
    }

    /* 10 welded box pairs -> 20 bodies, 10 weld joints */
    for (uint32_t i = 0u; i < 10u; i++) {
        double               bx  = -11.0 + (double)(i % 5u) * 5.2;
        double               by  = 18.0 + (double)(i / 5u) * 2.2;
        SummaSpitflatBodyDef bd  = summa_spitflat_body_def_default();
        bd.shape                 = summa_spitflat_shape_box(0.4, 0.35);
        bd.position              = summa_spitflat_vec2(bx, by);
        SummaSpitflatBodyId ba   = summa_spitflat_body_create(w, &bd);
        bd.position              = summa_spitflat_vec2(bx + 0.85, by);
        SummaSpitflatBodyId   bb = summa_spitflat_body_create(w, &bd);
        SummaSpitflatJointDef wj = summa_spitflat_joint_def_weld(ba, bb, summa_spitflat_vec2(bx + 0.425, by));
        (void)summa_spitflat_joint_create(w, &wj);
    }

    /* 5 distance joint pairs -> 10 bodies, 5 distance joints */
    for (uint32_t i = 0u; i < 5u; i++) {
        double               dx  = -10.0 + (double)i * 5.0;
        double               dy  = 15.0;
        SummaSpitflatBodyDef bd  = summa_spitflat_body_def_default();
        bd.shape                 = make_regular_poly(5u, 0.4);
        bd.position              = summa_spitflat_vec2(dx, dy);
        SummaSpitflatBodyId ba   = summa_spitflat_body_create(w, &bd);
        bd.position              = summa_spitflat_vec2(dx + 1.1, dy);
        SummaSpitflatBodyId   bb = summa_spitflat_body_create(w, &bd);
        SummaSpitflatJointDef dj =
            summa_spitflat_joint_def_distance(ba, bb, summa_spitflat_vec2(dx, dy), summa_spitflat_vec2(dx + 1.1, dy));
        (void)summa_spitflat_joint_create(w, &dj);
    }

    /* 5 spring joint pairs -> 10 bodies, 5 spring joints */
    for (uint32_t i = 0u; i < 5u; i++) {
        double               sx  = -10.0 + (double)i * 5.0;
        double               sy  = 12.8;
        SummaSpitflatBodyDef bd  = summa_spitflat_body_def_default();
        bd.shape                 = summa_spitflat_shape_circle(0.35, summa_spitflat_vec2_zero());
        bd.position              = summa_spitflat_vec2(sx, sy);
        SummaSpitflatBodyId ba   = summa_spitflat_body_create(w, &bd);
        bd.position              = summa_spitflat_vec2(sx + 1.1, sy);
        SummaSpitflatBodyId   bb = summa_spitflat_body_create(w, &bd);
        SummaSpitflatJointDef sj = summa_spitflat_joint_def_spring(
            ba, bb, summa_spitflat_vec2(sx, sy), summa_spitflat_vec2(sx + 1.1, sy), 4.0, 0.6);
        (void)summa_spitflat_joint_create(w, &sj);
    }

    /* Remaining 190 free mixed dynamic shapes (pentagons, hexagons, capsules, boxes, circles) */
    uint32_t           rng  = 0xDEADBEEFu;
    SummaSpitflatShape pent = make_regular_poly(5u, 0.42);
    SummaSpitflatShape hex  = make_regular_poly(6u, 0.42);
    SummaSpitflatShape cap =
        summa_spitflat_shape_capsule(summa_spitflat_vec2(-0.3, 0.0), summa_spitflat_vec2(0.3, 0.0), 0.22);
    SummaSpitflatShape box  = summa_spitflat_shape_box(0.4, 0.35);
    SummaSpitflatShape circ = summa_spitflat_shape_circle(0.38, summa_spitflat_vec2_zero());

    for (uint32_t i = 0u; i < 190u; i++) {
        uint32_t             col = i % 19u;
        uint32_t             row = i / 19u;
        SummaSpitflatBodyDef bd  = summa_spitflat_body_def_default();
        switch (i % 5u) {
        case 0u:
            bd.shape = pent;
            break;
        case 1u:
            bd.shape = hex;
            break;
        case 2u:
            bd.shape = cap;
            break;
        case 3u:
            bd.shape = box;
            break;
        default:
            bd.shape = circ;
            break;
        }
        bd.position =
            summa_spitflat_vec2(-11.7 + (double)col * 1.3 + lcg_range(&rng, -0.05, 0.05), 0.7 + (double)row * 1.1);
        bd.angle = lcg_range(&rng, -0.3, 0.3);
        (void)summa_spitflat_body_create(w, &bd);
    }

    const uint32_t  steps = 180u;
    const double    dt    = 1.0 / 60.0;
    uint64_t        csum  = 0u;
    struct timespec t0, t1;

    timespec_get(&t0, TIME_UTC);
    for (uint32_t s = 0u; s < steps; s++) {
        summa_spitflat_world_step(w, dt);
        csum += summa_spitflat_world_get_contact_count(w);
    }
    timespec_get(&t1, TIME_UTC);

    double total_ms = elapsed_ms(t0, t1);
    printf("spitflat/mixed_poly_joints_250 steps=%-4u total_ms=%8.3f  ms/step=%7.4f  contacts=%llu\n",
           steps,
           total_ms,
           total_ms / (double)steps,
           (unsigned long long)csum);
    summa_spitflat_world_destroy(w);
}

static void bench_sleeping_pile_800(void) {
    SummaSpitflatWorldConfig cfg = summa_spitflat_world_config_default();
    SummaSpitflatWorld*      w   = summa_spitflat_world_create(&cfg);
    add_container(w, 24.0, 35.0);

    SummaSpitflatBodyId  boxes[800] = {};
    SummaSpitflatBodyDef bd         = summa_spitflat_body_def_default();
    bd.shape                        = summa_spitflat_shape_box(0.45, 0.45);
    bd.friction                     = 0.6;
    bd.restitution                  = 0.0;

    uint32_t n = 0u;
    for (uint32_t col = 0u; col < 40u; col++) {
        double x = -20.475 + (double)col * 1.05;
        for (uint32_t row = 0u; row < 20u; row++) {
            bd.position = summa_spitflat_vec2(x, 0.45 + (double)row * 0.899);
            boxes[n++]  = summa_spitflat_body_create(w, &bd);
        }
    }

    /* Populate resting manifolds in 2 untimed steps, then put all 800 to sleep. */
    const double dt = 1.0 / 60.0;
    summa_spitflat_world_step(w, dt);
    summa_spitflat_world_step(w, dt);
    for (uint32_t i = 0u; i < 800u; i++) {
        summa_spitflat_body_set_awake(w, boxes[i], false);
    }

    /* Spawn 1 falling box above the sleeping pile. */
    bd.position = summa_spitflat_vec2(0.0, 32.0);
    (void)summa_spitflat_body_create(w, &bd);

    const uint32_t  steps = 180u;
    uint64_t        csum  = 0u;
    struct timespec t0, t1;

    timespec_get(&t0, TIME_UTC);
    for (uint32_t s = 0u; s < steps; s++) {
        summa_spitflat_world_step(w, dt);
        csum += summa_spitflat_world_get_contact_count(w);
    }
    timespec_get(&t1, TIME_UTC);

    double total_ms = elapsed_ms(t0, t1);
    printf("spitflat/sleeping_pile_800    steps=%-4u total_ms=%8.3f  ms/step=%7.4f  contacts=%llu\n",
           steps,
           total_ms,
           total_ms / (double)steps,
           (unsigned long long)csum);
    summa_spitflat_world_destroy(w);
}

static void bench_raycast_batch_5000(void) {
    SummaSpitflatWorldConfig cfg = summa_spitflat_world_config_default();
    SummaSpitflatWorld*      w   = summa_spitflat_world_create(&cfg);

    SummaSpitflatShape box  = summa_spitflat_shape_box(0.55, 0.45);
    SummaSpitflatShape circ = summa_spitflat_shape_circle(0.5, summa_spitflat_vec2_zero());
    SummaSpitflatShape pent = make_regular_poly(5u, 0.55);
    SummaSpitflatShape cap =
        summa_spitflat_shape_capsule(summa_spitflat_vec2(-0.4, 0.0), summa_spitflat_vec2(0.4, 0.0), 0.25);

    uint32_t             rng = 0x51515151u;
    SummaSpitflatBodyDef bd  = summa_spitflat_body_def_default();
    bd.type                  = SUMMA_SPITFLAT_BODY_STATIC;

    for (uint32_t row = 0u; row < 20u; row++) {
        for (uint32_t col = 0u; col < 20u; col++) {
            uint32_t idx = row * 20u + col;
            switch (idx % 4u) {
            case 0u:
                bd.shape = box;
                break;
            case 1u:
                bd.shape = circ;
                break;
            case 2u:
                bd.shape = pent;
                break;
            default:
                bd.shape = cap;
                break;
            }
            bd.position = summa_spitflat_vec2(-19.0 + (double)col * 2.0, -19.0 + (double)row * 2.0);
            bd.angle    = lcg_range(&rng, 0.0, SUMMA_SPITFLAT_TWO_PI);
            (void)summa_spitflat_body_create(w, &bd);
        }
    }

    const uint32_t  rays = 5000u;
    uint64_t        hits = 0u;
    struct timespec t0, t1;

    timespec_get(&t0, TIME_UTC);
    for (uint32_t i = 0u; i < rays; i++) {
        double                  theta  = SUMMA_SPITFLAT_TWO_PI * (double)i / (double)rays;
        double                  ox     = -24.0 * cos(theta * 3.0);
        double                  oy     = -24.0 * sin(theta * 5.0);
        SummaSpitflatVec2       origin = summa_spitflat_vec2(ox, oy);
        SummaSpitflatVec2       dir    = summa_spitflat_vec2(cos(theta), sin(theta));
        SummaSpitflatRaycastHit hit    = {};
        if (summa_spitflat_raycast_closest(w, origin, dir, 60.0, 0xFFFFFFFFu, &hit)) {
            hits++;
        }
    }
    timespec_get(&t1, TIME_UTC);

    double total_ms = elapsed_ms(t0, t1);
    printf("spitflat/raycast_batch_5000   rays=%-5u total_ms=%8.3f  us/ray=%8.4f  hits=%llu\n",
           rays,
           total_ms,
           (total_ms * 1000.0) / (double)rays,
           (unsigned long long)hits);
    summa_spitflat_world_destroy(w);
}

static void print_help(const char* const argv0) {
    printf("Usage: %s [--help]\n", argv0);
    printf("Benchmarks summa/spitflat 2D rigid-body physics across 6 workloads:\n");
    printf("  box_pile_400, box_stack_100, circle_pile_600,\n");
    printf("  mixed_poly_joints_250, sleeping_pile_800, raycast_batch_5000\n");
}

int main(int argc, char** argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_help(argv[0]);
            return 0;
        }
    }

    bench_box_pile_400();
    bench_box_stack_100();
    bench_circle_pile_600();
    bench_mixed_poly_joints_250();
    bench_sleeping_pile_800();
    bench_raycast_batch_5000();
    return 0;
}
