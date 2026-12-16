#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_cartridge.h>
#include <komodo/km_jobs.h>
#include <komodo/km_kernel.h>
#include <komodo/km_mcp.h>
#include <modeler/modeler_kernel.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>

typedef KmEngine* ModEngPtr;
static ModEngPtr  make_mod_eng(uint32_t w, uint32_t h) {
    ModEngPtr e = calloc(1u, sizeof(*e));
    if (e && !km_engine_init(e, w, h, 1u)) {
        free(e);
        return nullptr;
    }
    return e;
}
static void free_mod_eng(ModEngPtr e) {
    if (!e)
        return;
    km_engine_free(e);
    free(e);
}
#define SCOPED_ENG(var, w, h) SUMMA_TEST_SCOPED_VALUE(ModEngPtr, var, make_mod_eng((w), (h)), free_mod_eng)

typedef KmJobSystem* ModJobsPtr;
static void          free_mod_jobs(ModJobsPtr j) {
    km_job_system_destroy(j);
}
#define SCOPED_JOBS(var, n) SUMMA_TEST_SCOPED_VALUE(ModJobsPtr, var, km_job_system_create(n), free_mod_jobs)

typedef KmAppKernel* ModKernPtr;
static ModKernPtr    make_mod_kern(const KmAppKernelVTable* vt, KmEngine* e, KmJobSystem* j) {
    ModKernPtr k = calloc(1u, sizeof(*k));
    if (k && !km_app_kernel_init(k, vt, e, j)) {
        free(k);
        return nullptr;
    }
    return k;
}
static void free_mod_kern(ModKernPtr k) {
    if (!k)
        return;
    km_app_kernel_destroy(k);
    free(k);
}
#define SCOPED_KERN(var, vt, e, j) \
    SUMMA_TEST_SCOPED_VALUE(ModKernPtr, var, make_mod_kern((vt), (e), (j)), free_mod_kern)

typedef KmCartridge* ModCartPtr;
static void          free_mod_cart(ModCartPtr c) {
    km_cartridge_destroy(c);
}
#define SCOPED_CART(var, e) SUMMA_TEST_SCOPED_VALUE(ModCartPtr, var, km_cartridge_create(e), free_mod_cart)

static void test_modeler_kernel_parallel_texture_hotreload_mcp_and_scheme(void) {
    SCOPED_ENG(eng, 960u, 600u)
    SCOPED_JOBS(jobs, 2u)
    SCOPED_KERN(kernel, modeler_kernel_vtable(), eng, jobs) {
        SUMMA_TEST_ASSERT_EQ(KM_KERNEL_THREAD_PARALLEL, kernel->vt->thread_policy);

        /* Simulate linked texture hot-reload event from Texture Lab */
        uint8_t  fake_tex[12u + 4u * 4u * 4u];
        uint32_t hdr[3] = {0x54585042u, 4u, 4u};
        memcpy(fake_tex, hdr, 12u);
        memset(fake_tex + 12u, 200, 64u);
        kernel->vt->on_asset_event(kernel->state, "texture", "stone.tex.dron", 1u, fake_tex, sizeof(fake_tex));
        SUMMA_TEST_ASSERT_EQ(SUMMA_MODELER_SHADE_TEXTURED, modeler_kernel_mesh(kernel->state)->shade_mode);

        KmPaneSurface surf = {0};
        km_pane_surface_init(&surf, (KmRect){0.0f, 0.0f, 960.0f, 600.0f}, &eng->fonts);
        km_pane_surface_reset_frame(
            &surf, (KmRect){0.0f, 0.0f, 960.0f, 600.0f}, &eng->fonts, &eng->input, 1.0f, nullptr);
        kernel->vt->tick_and_draw(kernel->state, &surf, 1.0f / 60.0f, &kernel->cancel);
        km_ui_end(&surf.ui);
        SUMMA_TEST_ASSERT(surf.staged_tex_count >= 1u);
        SUMMA_TEST_ASSERT(surf.staged_asset_count == 1u);
        SUMMA_TEST_ASSERT_EQ_STR("mesh", surf.staged_assets[0].kind);
        km_pane_surface_commit_to_engine(&surf, eng);

        SummaSpitballShape hull = modeler_kernel_collision_hull(kernel->state);
        SUMMA_TEST_ASSERT_EQ(SUMMA_SPITBALL_SHAPE_CONVEX_HULL, hull.type);

        KmMcpServer mcp = {0};
        km_mcp_init(&mcp, eng, nullptr);
        modeler_kernel_register_mcp(&mcp, kernel->state, "modeler");
        char out[2048] = {0};
        SUMMA_TEST_ASSERT(km_mcp_handle_line(
            &mcp,
            "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"modeler/add_primitive\","
            "\"arguments\":{\"kind\":\"torus\",\"size\":1.0}}}",
            out,
            sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "\"isError\":false") != nullptr);

        const char* obj_p  = "modeler_test.obj";
        const char* gltf_p = "modeler_test.gltf";
        char        call[512];
        snprintf(call,
                 sizeof(call),
                 "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"modeler/export_obj\","
                 "\"arguments\":{\"path\":\"%s\"}}}",
                 obj_p);
        SUMMA_TEST_ASSERT(km_mcp_handle_line(&mcp, call, out, sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "exported obj") != nullptr);
        snprintf(
            call,
            sizeof(call),
            "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":\"modeler/export_gltf\","
            "\"arguments\":{\"path\":\"%s\"}}}",
            gltf_p);
        SUMMA_TEST_ASSERT(km_mcp_handle_line(&mcp, call, out, sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "exported gltf") != nullptr);
        remove(obj_p);
        remove(gltf_p);

        SCOPED_CART(cart, eng) {
            SUMMA_TEST_ASSERT(cart != nullptr);
            char err[256] = {0};
            SUMMA_TEST_ASSERT(modeler_kernel_register_scheme(cart, kernel->state, err, sizeof(err)));
            char res[128] = {0};
            SUMMA_TEST_ASSERT(km_cartridge_eval(cart,
                                                "(import (summa modeler kernel)) (modeler-primitive! \"cube\") "
                                                "(modeler-extrude! 0.5) (modeler-vertex-count)",
                                                res,
                                                sizeof(res),
                                                err,
                                                sizeof(err)));
            SUMMA_TEST_ASSERT(strtol(res, nullptr, 10) > 8L);
        }

        km_pane_surface_free(&surf, eng);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("modeler_app", argc, argv);
    SUMMA_TEST_RUN(test_modeler_kernel_parallel_texture_hotreload_mcp_and_scheme);
    return summa_test_end();
}
