#define SUMMA_ARENA_IMPLEMENTATION
#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_JSON_IMPLEMENTATION
#define SUMMA_SPITBALL_IMPLEMENTATION
#define SUMMA_MODELER_IMPLEMENTATION
#define SUMMA_TEST_IMPLEMENTATION
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <summa/modeler/modeler.h>
#include <summa/test/test.h>

typedef SummaModelerMesh* ModMeshPtr;
static ModMeshPtr         make_mod_mesh(void) {
    ModMeshPtr m = calloc(1u, sizeof(*m));
    if (m && !summa_modeler_mesh_init(m)) {
        free(m);
        return nullptr;
    }
    return m;
}
static ModMeshPtr make_mod_mesh_dron(const char* txt, char* err, size_t cap) {
    ModMeshPtr m = calloc(1u, sizeof(*m));
    if (m && !summa_modeler_from_dron_text(txt, m, err, cap)) {
        free(m);
        return nullptr;
    }
    return m;
}
static ModMeshPtr make_mod_mesh_obj(const char* obj) {
    ModMeshPtr m = calloc(1u, sizeof(*m));
    if (m && !summa_modeler_import_obj(obj, m)) {
        free(m);
        return nullptr;
    }
    return m;
}
static ModMeshPtr make_mod_mesh_eval(const SummaModelerMesh* src) {
    ModMeshPtr m = calloc(1u, sizeof(*m));
    if (m && !summa_modeler_eval_modifiers(src, m)) {
        free(m);
        return nullptr;
    }
    return m;
}
static ModMeshPtr make_mod_mesh_pose(const SummaModelerMesh* src, float time) {
    ModMeshPtr m = calloc(1u, sizeof(*m));
    if (m && !summa_modeler_eval_pose(src, time, m)) {
        free(m);
        return nullptr;
    }
    return m;
}
static void free_mod_mesh(ModMeshPtr m) {
    if (!m)
        return;
    summa_modeler_mesh_free(m);
    free(m);
}
#define SCOPED_MESH(var) SUMMA_TEST_SCOPED_VALUE(ModMeshPtr, var, make_mod_mesh(), free_mod_mesh)
#define SCOPED_MESH_EVAL(var, src) SUMMA_TEST_SCOPED_VALUE(ModMeshPtr, var, make_mod_mesh_eval(src), free_mod_mesh)
#define SCOPED_MESH_POSE(var, src, t) \
    SUMMA_TEST_SCOPED_VALUE(ModMeshPtr, var, make_mod_mesh_pose((src), (t)), free_mod_mesh)
#define SCOPED_MESH_DRON(var, txt, err, cap) \
    SUMMA_TEST_SCOPED_VALUE(ModMeshPtr, var, make_mod_mesh_dron((txt), (err), (cap)), free_mod_mesh)
#define SCOPED_MESH_OBJ(var, obj) SUMMA_TEST_SCOPED_VALUE(ModMeshPtr, var, make_mod_mesh_obj(obj), free_mod_mesh)

typedef char* ModStrPtr;
static void   free_mod_str(ModStrPtr p) {
    summa_modeler_free_ptr(p);
}
#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(ModStrPtr, var, init, free_mod_str)

typedef uint8_t* ModU8Ptr;
static void      free_mod_u8(ModU8Ptr p) {
    free(p);
}
#define SCOPED_U8(var, init) SUMMA_TEST_SCOPED_VALUE(ModU8Ptr, var, init, free_mod_u8)

static void test_modeler_primitives_half_edges_edit_ops_and_undo(void) {
    SCOPED_MESH(m) {
        SUMMA_TEST_ASSERT(summa_modeler_make_plane(m, 2.0f, 1u));
        SUMMA_TEST_ASSERT_EQ(4u, m->face_count);
        SUMMA_TEST_ASSERT(summa_modeler_make_sphere(m, 1.0f, 8u, 6u));
        SUMMA_TEST_ASSERT(m->face_count == 48u);
        SUMMA_TEST_ASSERT(summa_modeler_make_icosphere(m, 1.0f, 1u));
        SUMMA_TEST_ASSERT_EQ(80u, m->face_count);
        SUMMA_TEST_ASSERT(summa_modeler_make_cylinder(m, 0.5f, 1.0f, 8u));
        SUMMA_TEST_ASSERT(summa_modeler_make_cone(m, 0.5f, 1.0f, 8u));
        SUMMA_TEST_ASSERT(summa_modeler_make_torus(m, 1.0f, 0.25f, 8u, 6u));

        SUMMA_TEST_ASSERT(summa_modeler_make_cube(m, 1.0f, 0u));
        SUMMA_TEST_ASSERT_EQ(8u, m->vert_count);
        SUMMA_TEST_ASSERT_EQ(6u, m->face_count);
        SUMMA_TEST_ASSERT_EQ(24u, m->half_edge_count);

        /* Half-edge loop + ring selection */
        summa_modeler_select_all(m, false);
        SUMMA_TEST_ASSERT(summa_modeler_select_edge_loop(m, 0u));
        SUMMA_TEST_ASSERT(m->half_edges[0].selected);
        summa_modeler_select_all(m, false);
        SUMMA_TEST_ASSERT(summa_modeler_select_edge_ring(m, 0u));
        SUMMA_TEST_ASSERT(m->half_edges[0].selected);

        /* Select top face and extrude + inset + loop cut + transform + undo/redo */
        summa_modeler_select_face(m, 4u, true);
        uint32_t pre_verts = m->vert_count;
        SUMMA_TEST_ASSERT(summa_modeler_extrude_selected_faces(m, 0.5f));
        SUMMA_TEST_ASSERT(m->vert_count > pre_verts);
        SUMMA_TEST_ASSERT(summa_modeler_undo(m));
        SUMMA_TEST_ASSERT_EQ(pre_verts, m->vert_count);
        SUMMA_TEST_ASSERT(summa_modeler_redo(m));
        SUMMA_TEST_ASSERT(m->vert_count > pre_verts);

        SUMMA_TEST_ASSERT(summa_modeler_inset_selected_faces(m, 0.25f));
        SUMMA_TEST_ASSERT(summa_modeler_bevel_selected(m, 0.1f));
        SUMMA_TEST_ASSERT(summa_modeler_loop_cut(m, 0, 0.0f));
        summa_modeler_select_box(m, -2.0f, 0.0f, -2.0f, 2.0f, 2.0f, 2.0f);
        summa_modeler_translate_selected(m, 0.0f, 0.25f, 0.0f, SUMMA_MODELER_AXIS_Y);
        summa_modeler_rotate_selected(m, 0.0f, 0.1f, 0.0f, SUMMA_MODELER_AXIS_Y);
        summa_modeler_scale_selected(m, 1.1f, 1.0f, 1.0f, SUMMA_MODELER_AXIS_X);
        summa_modeler_set_smooth_shading(m, true, false);
        SUMMA_TEST_ASSERT(summa_modeler_mark_seam(m, 0u, true));
        summa_modeler_unwrap_uv(m, SUMMA_MODELER_UV_BOX);
    }
}

static void test_modeler_modifiers_rigging_spitball_export_and_render(void) {
    SCOPED_MESH(m) {
        SUMMA_TEST_ASSERT(summa_modeler_make_cube(m, 1.0f, 0u));
        summa_modeler_translate_selected(m, 1.0f, 0.0f, 0.0f, 0u);
        SUMMA_TEST_ASSERT(summa_modeler_add_modifier(m, SUMMA_MODELER_MOD_MIRROR, 0, 1, 0.0f) == 0);
        SUMMA_TEST_ASSERT(summa_modeler_add_modifier(m, SUMMA_MODELER_MOD_SUBDIVIDE, 0, 1, 0.0f) == 1);

        SCOPED_MESH_EVAL(eval_m, m) {
            SUMMA_TEST_ASSERT(eval_m != nullptr);
            SUMMA_TEST_ASSERT(eval_m->face_count > m->face_count);

            /* Bone + skin weights + pose evaluation */
            int32_t b0 =
                summa_modeler_add_bone(eval_m, "Root", -1, (SummaModelerVec3){0, 0, 0}, (SummaModelerVec3){0, 1, 0});
            SUMMA_TEST_ASSERT_EQ(0, b0);
            eval_m->verts[0].bone_idx[0]    = 0u;
            eval_m->verts[0].bone_weight[0] = 1.0f;
            SUMMA_TEST_ASSERT(summa_modeler_add_keyframe(eval_m, 0.0f, 0u, (SummaModelerVec3){0, 0, 0}));
            SUMMA_TEST_ASSERT(summa_modeler_add_keyframe(eval_m, 1.0f, 0u, (SummaModelerVec3){0, 1.5f, 0}));
            SCOPED_MESH_POSE(posed, eval_m, 0.5f) {
                SUMMA_TEST_ASSERT(posed != nullptr);
                SUMMA_TEST_ASSERT(posed->vert_count == eval_m->vert_count);
            }

            /* Direct Spitball convex hull shape */
            SummaSpitballShape hull = summa_modeler_build_spitball_hull(eval_m);
            SUMMA_TEST_ASSERT_EQ(SUMMA_SPITBALL_SHAPE_CONVEX_HULL, hull.type);
            SUMMA_TEST_ASSERT(hull.as.hull.vertex_count > 4u);

            /* Render 3D viewport */
            SCOPED_U8(fb, malloc(64u * 64u * 4u)) {
                SUMMA_TEST_ASSERT(fb != nullptr);
                SUMMA_TEST_ASSERT(summa_modeler_render_viewport(eval_m,
                                                                0.5f,
                                                                0.35f,
                                                                3.0f,
                                                                0.0f,
                                                                0.0f,
                                                                SUMMA_MODELER_SHADE_SOLID,
                                                                true,
                                                                nullptr,
                                                                0u,
                                                                0u,
                                                                64u,
                                                                64u,
                                                                fb));
            }
        }

        /* .mesh.dron, .obj, .gltf, and .glb interchange */
        SCOPED_STR(dron, nullptr) {
            SUMMA_TEST_ASSERT(summa_modeler_to_dron_text(m, true, &dron, nullptr));
            SUMMA_TEST_ASSERT(strstr(dron, "^MeshAsset") != nullptr);
            char err[128] = {0};
            SCOPED_MESH_DRON(loaded, dron, err, sizeof(err)) {
                SUMMA_TEST_ASSERT(loaded != nullptr);
                SUMMA_TEST_ASSERT_EQ(m->vert_count, loaded->vert_count);
                SUMMA_TEST_ASSERT_EQ(m->face_count, loaded->face_count);
                SUMMA_TEST_ASSERT_EQ(m->modifier_count, loaded->modifier_count);
            }
        }
        SCOPED_STR(obj, nullptr) {
            SUMMA_TEST_ASSERT(summa_modeler_export_obj(m, &obj, nullptr));
            SUMMA_TEST_ASSERT(strstr(obj, "v ") != nullptr);
            SCOPED_MESH_OBJ(obj_m, obj) {
                SUMMA_TEST_ASSERT(obj_m != nullptr);
                SUMMA_TEST_ASSERT_EQ(m->vert_count, obj_m->vert_count);
            }
        }
        SCOPED_STR(gltf, nullptr) {
            SUMMA_TEST_ASSERT(summa_modeler_export_gltf_json(m, true, &gltf, nullptr));
            SUMMA_TEST_ASSERT(strstr(gltf, "\"accessors\"") != nullptr);
            SUMMA_TEST_ASSERT(strstr(gltf, "data:application/octet-stream;base64,") != nullptr);
        }
        size_t   glb_len = 0u;
        uint8_t* glb_raw = nullptr;
        SUMMA_TEST_ASSERT(summa_modeler_export_glb(m, &glb_raw, &glb_len));
        SCOPED_U8(glb, glb_raw) {
            SUMMA_TEST_ASSERT(glb_len > 28u);
            SUMMA_TEST_ASSERT(memcmp(glb, "glTF", 4u) == 0);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("modeler", argc, argv);
    SUMMA_TEST_RUN(test_modeler_primitives_half_edges_edit_ops_and_undo);
    SUMMA_TEST_RUN(test_modeler_modifiers_rigging_spitball_export_and_render);
    return summa_test_end();
}
