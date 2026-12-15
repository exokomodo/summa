#define SUMMA_SPITFLAT_IMPLEMENTATION
#include <summa/spitflat/spitflat.h>

#include <math.h>
#include <stdio.h>

int main(void) {
    SummaSpitflatWorldConfig cfg = summa_spitflat_world_config_default();
    SummaSpitflatWorld*      w   = summa_spitflat_world_create(&cfg);
    if (!w) {
        fprintf(stderr, "failed to create spitflat world\n");
        return 1;
    }

    /* Static segment floor at y = 0 */
    SummaSpitflatBodyDef floor_def = summa_spitflat_body_def_default();
    floor_def.type                 = SUMMA_SPITFLAT_BODY_STATIC;
    floor_def.shape = summa_spitflat_shape_segment(summa_spitflat_vec2(-15.0, 0.0), summa_spitflat_vec2(15.0, 0.0));
    SummaSpitflatBodyId floor_id = summa_spitflat_body_create(w, &floor_def);

    /* 3-box tower */
    SummaSpitflatBodyId tower[3] = {};
    for (int i = 0; i < 3; i++) {
        SummaSpitflatBodyDef bd = summa_spitflat_body_def_default();
        bd.shape                = summa_spitflat_shape_box(0.5, 0.5);
        bd.position             = summa_spitflat_vec2(0.0, 0.5 + (double)i);
        tower[i]                = summa_spitflat_body_create(w, &bd);
    }

    /* Convex pentagon resting nearby */
    SummaSpitflatVec2 pverts[5] = {};
    for (uint32_t i = 0u; i < 5u; i++) {
        double a  = SUMMA_SPITFLAT_TWO_PI * (double)i / 5.0;
        pverts[i] = summa_spitflat_vec2(0.6 * cos(a), 0.6 * sin(a));
    }
    SummaSpitflatBodyDef pent_def = summa_spitflat_body_def_default();
    pent_def.shape                = summa_spitflat_shape_polygon(pverts, 5u);
    pent_def.position             = summa_spitflat_vec2(3.0, 1.5);
    SummaSpitflatBodyId pent_id   = summa_spitflat_body_create(w, &pent_def);

    /* Revolute pendulum + sensor zone */
    SummaSpitflatBodyDef pend_def = summa_spitflat_body_def_default();
    pend_def.shape                = summa_spitflat_shape_circle(0.3, summa_spitflat_vec2_zero());
    pend_def.position             = summa_spitflat_vec2(-4.0, 4.0);
    SummaSpitflatBodyId   pend_id = summa_spitflat_body_create(w, &pend_def);
    SummaSpitflatJointDef jdef = summa_spitflat_joint_def_revolute(floor_id, pend_id, summa_spitflat_vec2(-5.5, 4.0));
    (void)summa_spitflat_joint_create(w, &jdef);

    SummaSpitflatBodyDef sens_def = summa_spitflat_body_def_default();
    sens_def.type                 = SUMMA_SPITFLAT_BODY_STATIC;
    sens_def.shape                = summa_spitflat_shape_box(0.8, 0.8);
    sens_def.position             = summa_spitflat_vec2(-5.5, 2.5);
    sens_def.is_sensor            = true;
    (void)summa_spitflat_body_create(w, &sens_def);

    uint32_t sensor_begins = 0u;
    for (int step = 0; step < 180; step++) {
        summa_spitflat_world_step(w, 1.0 / 60.0);
        uint32_t                         ev_count = 0u;
        const SummaSpitflatContactEvent* evs      = summa_spitflat_world_get_events(w, &ev_count);
        for (uint32_t k = 0u; k < ev_count; k++) {
            if (evs[k].is_sensor && evs[k].type == SUMMA_SPITFLAT_EVENT_BEGIN) {
                sensor_begins++;
            }
        }
    }

    SummaSpitflatVec2 top_pos      = summa_spitflat_body_get_position(w, tower[2]);
    SummaSpitflatVec2 top_verts[4] = {};
    uint32_t          nv           = summa_spitflat_body_get_world_vertices(w, tower[2], top_verts, 4u);
    SummaSpitflatVec2 pent_pos     = summa_spitflat_body_get_position(w, pent_id);

    printf("Spitflat 180-step telemetry (bodies=%u joints=%u contacts=%u sensor_begins=%u):\n",
           summa_spitflat_world_get_body_count(w),
           summa_spitflat_world_get_joint_count(w),
           summa_spitflat_world_get_contact_count(w),
           sensor_begins);
    printf("  tower[2]: pos=(%.3f, %.3f) sleeping=%d verts=%u v0=(%.3f, %.3f)\n",
           top_pos.x,
           top_pos.y,
           summa_spitflat_body_is_sleeping(w, tower[2]) ? 1 : 0,
           nv,
           top_verts[0].x,
           top_verts[0].y);
    printf("  pentagon: pos=(%.3f, %.3f) angle=%.3f\n",
           pent_pos.x,
           pent_pos.y,
           summa_spitflat_body_get_angle(w, pent_id));

    SummaSpitflatRaycastHit hit = {};
    if (summa_spitflat_raycast_closest(w,
                                       summa_spitflat_vec2(-10.0, 1.5),
                                       summa_spitflat_vec2(1.0, 0.0),
                                       20.0,
                                       SUMMA_SPITFLAT_DEFAULT_MASK,
                                       &hit)) {
        printf("  raycast: hit=(%.3f, %.3f) normal=(%.3f, %.3f) dist=%.3f\n",
               hit.point.x,
               hit.point.y,
               hit.normal.x,
               hit.normal.y,
               hit.distance);
    }

    SummaSpitflatBodyId found[8] = {};
    uint32_t            nq       = summa_spitflat_query_aabb(
        w,
        summa_spitflat_aabb_make(summa_spitflat_vec2(-1.0, 0.0), summa_spitflat_vec2(4.0, 3.0)),
        0xFFFFu,
        found,
        8u);
    printf("  query_aabb hits=%u\n", nq);

    summa_spitflat_world_destroy(w);
    return 0;
}
