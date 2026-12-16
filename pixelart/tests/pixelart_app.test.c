#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_cartridge.h>
#include <komodo/km_jobs.h>
#include <komodo/km_kernel.h>
#include <komodo/km_mcp.h>
#include <pixelart/pixelart_kernel.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>

typedef KmEngine* PaEngPtr;
static PaEngPtr   make_pa_eng(uint32_t w, uint32_t h) {
    PaEngPtr e = calloc(1u, sizeof(*e));
    if (e && !km_engine_init(e, w, h, 1u)) {
        free(e);
        return nullptr;
    }
    return e;
}
static void free_pa_eng(PaEngPtr e) {
    if (!e)
        return;
    km_engine_free(e);
    free(e);
}
#define SCOPED_ENG(var, w, h) SUMMA_TEST_SCOPED_VALUE(PaEngPtr, var, make_pa_eng((w), (h)), free_pa_eng)

typedef KmJobSystem* PaJobsPtr;
static void          free_pa_jobs(PaJobsPtr j) {
    km_job_system_destroy(j);
}
#define SCOPED_JOBS(var, n) SUMMA_TEST_SCOPED_VALUE(PaJobsPtr, var, km_job_system_create(n), free_pa_jobs)

typedef KmAppKernel* PaKernPtr;
static PaKernPtr     make_pa_kern(const KmAppKernelVTable* vt, KmEngine* e, KmJobSystem* j) {
    PaKernPtr k = calloc(1u, sizeof(*k));
    if (k && !km_app_kernel_init(k, vt, e, j)) {
        free(k);
        return nullptr;
    }
    return k;
}
static void free_pa_kern(PaKernPtr k) {
    if (!k)
        return;
    km_app_kernel_destroy(k);
    free(k);
}
#define SCOPED_KERN(var, vt, e, j) SUMMA_TEST_SCOPED_VALUE(PaKernPtr, var, make_pa_kern((vt), (e), (j)), free_pa_kern)

typedef KmCartridge* PaCartPtr;
static void          free_pa_cart(PaCartPtr c) {
    km_cartridge_destroy(c);
}
#define SCOPED_CART(var, e) SUMMA_TEST_SCOPED_VALUE(PaCartPtr, var, km_cartridge_create(e), free_pa_cart)

static void test_pixelart_kernel_parallel_mcp_atlas_and_scheme(void) {
    SCOPED_ENG(eng, 960u, 600u)
    SCOPED_JOBS(jobs, 2u)
    SCOPED_KERN(kernel, pixelart_kernel_vtable(), eng, jobs) {
        SUMMA_TEST_ASSERT_EQ(KM_KERNEL_THREAD_PARALLEL, kernel->vt->thread_policy);

        KmPaneSurface surf = {0};
        km_pane_surface_init(&surf, (KmRect){0.0f, 0.0f, 960.0f, 600.0f}, &eng->fonts);
        km_pane_surface_reset_frame(
            &surf, (KmRect){0.0f, 0.0f, 960.0f, 600.0f}, &eng->fonts, &eng->input, 1.0f, nullptr);
        kernel->vt->tick_and_draw(kernel->state, &surf, 1.0f / 60.0f, &kernel->cancel);
        km_ui_end(&surf.ui);
        SUMMA_TEST_ASSERT(surf.staged_tex_count >= 2u);
        SUMMA_TEST_ASSERT(surf.staged_asset_count == 1u);
        SUMMA_TEST_ASSERT_EQ_STR("sprite", surf.staged_assets[0].kind);
        km_pane_surface_commit_to_engine(&surf, eng);

        KmMcpServer mcp = {0};
        km_mcp_init(&mcp, eng, nullptr);
        pixelart_kernel_register_mcp(&mcp, kernel->state, "pixelart");

        char out[2048] = {0};
        SUMMA_TEST_ASSERT(km_mcp_handle_line(
            &mcp,
            "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"pixelart/draw_rect\","
            "\"arguments\":{\"x\":2,\"y\":2,\"w\":6,\"h\":6,\"filled\":true,\"color_idx\":9}}}",
            out,
            sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "\"isError\":false") != nullptr);

        const char* png_p  = "pixelart_app_atlas.png";
        const char* json_p = "pixelart_app_atlas.json";
        char        call_atlas[512];
        snprintf(
            call_atlas,
            sizeof(call_atlas),
            "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"pixelart/export_atlas\","
            "\"arguments\":{\"png_path\":\"%s\",\"meta_path\":\"%s\",\"json\":true}}}",
            png_p,
            json_p);
        SUMMA_TEST_ASSERT(km_mcp_handle_line(&mcp, call_atlas, out, sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "exported atlas") != nullptr);
        remove(png_p);
        remove(json_p);

        SCOPED_CART(cart, eng) {
            SUMMA_TEST_ASSERT(cart != nullptr);
            char err[256] = {0};
            SUMMA_TEST_ASSERT(pixelart_kernel_register_scheme(cart, kernel->state, err, sizeof(err)));
            char res[256] = {0};
            SUMMA_TEST_ASSERT(km_cartridge_eval(
                cart,
                "(import (summa pixelart kernel)) (pixelart-set-pixel! 4 4 8) (pixelart-add-frame! 90)",
                res,
                sizeof(res),
                err,
                sizeof(err)));
            SUMMA_TEST_ASSERT_EQ(3u, pixelart_kernel_sprite(kernel->state)->frame_count);
        }

        km_pane_surface_free(&surf, eng);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("pixelart_app", argc, argv);
    SUMMA_TEST_RUN(test_pixelart_kernel_parallel_mcp_atlas_and_scheme);
    return summa_test_end();
}
