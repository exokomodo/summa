#define SUMMA_ARENA_IMPLEMENTATION
#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_JSON_IMPLEMENTATION
#define SUMMA_SPITBALL_IMPLEMENTATION
#define SUMMA_MODELER_IMPLEMENTATION
#include <stdio.h>
#include <summa/modeler/modeler.h>

int main(void) {
    SummaModelerMesh m = {0};
    if (!summa_modeler_mesh_init(&m))
        return 1;
    summa_modeler_make_cube(&m, 1.0f, 0u);
    summa_modeler_select_face(&m, 4u, true);
    summa_modeler_extrude_selected_faces(&m, 0.5f);
    summa_modeler_unwrap_uv(&m, SUMMA_MODELER_UV_BOX);
    SummaSpitballShape hull = summa_modeler_build_spitball_hull(&m);
    printf("modeler cube+extrude: verts=%u faces=%u hull_verts=%u\n",
           m.vert_count,
           m.face_count,
           hull.as.hull.vertex_count);
    summa_modeler_mesh_free(&m);
    return 0;
}
