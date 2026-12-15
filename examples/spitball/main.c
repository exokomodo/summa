#define SUMMA_SPITBALL_IMPLEMENTATION
#include <summa/spitball/spitball.h>

#include <stdio.h>

int main(void) {
    SummaSpitballWorldConfig cfg   = summa_spitball_world_config_default();
    SummaSpitballWorld*      world = summa_spitball_world_create(&cfg);
    if (world == nullptr) {
        fprintf(stderr, "Failed to create Spitball world\n");
        return 1;
    }

    /* Static ground plane y <= 0. */
    SummaSpitballBodyDesc ground_desc = summa_spitball_body_desc_default();
    ground_desc.type                  = SUMMA_SPITBALL_BODY_STATIC;
    ground_desc.shape                 = summa_spitball_shape_plane(summa_spitball_vec3(0.0f, 1.0f, 0.0f), 0.0f);
    ground_desc.friction              = 0.8f;
    summa_spitball_world_create_body(world, &ground_desc);

    /* 3-high box stack. */
    SummaSpitballBodyId stack[3] = {};
    for (uint32_t i = 0u; i < 3u; i++) {
        SummaSpitballBodyDesc bd = summa_spitball_body_desc_default();
        bd.shape                 = summa_spitball_shape_box(summa_spitball_vec3(0.5f, 0.5f, 0.5f));
        bd.position              = summa_spitball_vec3(0.0f, 0.5f + (float)i * 1.0f, 0.0f);
        bd.friction              = 0.8f;
        stack[i]                 = summa_spitball_world_create_body(world, &bd);
    }

    /* Bouncing sphere beside the stack. */
    SummaSpitballBodyDesc sd         = summa_spitball_body_desc_default();
    sd.shape                         = summa_spitball_shape_sphere(0.4f);
    sd.position                      = summa_spitball_vec3(3.0f, 4.0f, 0.0f);
    sd.restitution                   = 0.75f;
    const SummaSpitballBodyId sphere = summa_spitball_world_create_body(world, &sd);

    /* Pendulum suspended via a POINT joint. */
    SummaSpitballBodyDesc anch_d     = summa_spitball_body_desc_default();
    anch_d.type                      = SUMMA_SPITBALL_BODY_STATIC;
    anch_d.shape                     = summa_spitball_shape_sphere(0.1f);
    anch_d.position                  = summa_spitball_vec3(-3.0f, 5.0f, 0.0f);
    const SummaSpitballBodyId anchor = summa_spitball_world_create_body(world, &anch_d);

    SummaSpitballBodyDesc bob_d   = summa_spitball_body_desc_default();
    bob_d.shape                   = summa_spitball_shape_sphere(0.25f);
    bob_d.position                = summa_spitball_vec3(-1.5f, 5.0f, 0.0f);
    const SummaSpitballBodyId bob = summa_spitball_world_create_body(world, &bob_d);

    SummaSpitballJointDesc jd = summa_spitball_joint_desc_default(SUMMA_SPITBALL_JOINT_POINT);
    jd.body_a                 = anchor;
    jd.body_b                 = bob;
    jd.local_anchor_b         = summa_spitball_vec3(-1.5f, 0.0f, 0.0f);
    summa_spitball_world_create_joint(world, &jd);

    printf("Spitball 3D Example: %zu bodies, %zu joints\n",
           summa_spitball_world_body_count(world),
           summa_spitball_world_joint_count(world));

    for (int step = 0; step < 120; step++) {
        summa_spitball_world_step(world, 1.0f / 60.0f);
        if ((step + 1) % 30 == 0) {
            const SummaSpitballVec3 top_p  = summa_spitball_body_get_position(world, stack[2]);
            const SummaSpitballVec3 sph_p  = summa_spitball_body_get_position(world, sphere);
            const SummaSpitballVec3 bob_p  = summa_spitball_body_get_position(world, bob);
            size_t                  ev_cnt = 0u;
            summa_spitball_world_get_contact_events(world, &ev_cnt);
            printf("  t=%.2fs | top_box=(%.3f, %.3f, %.3f) sleep=%d | sphere_y=%.3f | bob=(%.3f, %.3f) | events=%zu\n",
                   (double)(step + 1) / 60.0,
                   (double)top_p.x,
                   (double)top_p.y,
                   (double)top_p.z,
                   summa_spitball_body_is_sleeping(world, stack[2]) ? 1 : 0,
                   (double)sph_p.y,
                   (double)bob_p.x,
                   (double)bob_p.y,
                   ev_cnt);
        }
    }

    const SummaSpitballMat4 rmat = summa_spitball_body_get_render_matrix(world, stack[2]);
    printf("Top box render matrix translation: (%.3f, %.3f, %.3f)\n",
           (double)rmat.m[12],
           (double)rmat.m[13],
           (double)rmat.m[14]);

    SummaSpitballRaycastHit hit = {};
    if (summa_spitball_raycast_closest(world,
                                       summa_spitball_vec3(0.0f, 10.0f, 0.0f),
                                       summa_spitball_vec3(0.0f, -1.0f, 0.0f),
                                       20.0f,
                                       summa_spitball_query_filter_default(),
                                       &hit)) {
        printf("Downward raycast hit at y=%.3f (dist=%.3f, normal=(%.2f, %.2f, %.2f))\n",
               (double)hit.point.y,
               (double)hit.distance,
               (double)hit.normal.x,
               (double)hit.normal.y,
               (double)hit.normal.z);
    }

    if (summa_spitball_sphere_cast(world,
                                   summa_spitball_vec3(5.0f, 0.5f, 0.0f),
                                   0.25f,
                                   summa_spitball_vec3(-1.0f, 0.0f, 0.0f),
                                   10.0f,
                                   summa_spitball_query_filter_default(),
                                   &hit)) {
        printf("Sphere cast hit at x=%.3f (dist=%.3f)\n", (double)hit.point.x, (double)hit.distance);
    }

    summa_spitball_world_destroy(world);
    return 0;
}
