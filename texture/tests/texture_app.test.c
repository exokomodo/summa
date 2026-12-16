#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_cartridge.h>
#include <komodo/km_jobs.h>
#include <komodo/km_kernel.h>
#include <komodo/km_mcp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>
#include <texture/texture_kernel.h>

typedef KmEngine* TexEngPtr;
static TexEngPtr  make_tex_eng(uint32_t w, uint32_t h) {
    TexEngPtr e = calloc(1u, sizeof(*e));
    if (e && !km_engine_init(e, w, h, 1u)) {
        free(e);
        return nullptr;
    }
    return e;
}
static void free_tex_eng(TexEngPtr e) {
    if (!e)
        return;
    km_engine_free(e);
    free(e);
}
#define SCOPED_ENG(var, w, h) SUMMA_TEST_SCOPED_VALUE(TexEngPtr, var, make_tex_eng((w), (h)), free_tex_eng)

typedef KmJobSystem* TexJobsPtr;
static void          free_tex_jobs(TexJobsPtr j) {
    km_job_system_destroy(j);
}
#define SCOPED_JOBS(var, n) SUMMA_TEST_SCOPED_VALUE(TexJobsPtr, var, km_job_system_create(n), free_tex_jobs)

typedef KmAppKernel* TexKernPtr;
static TexKernPtr    make_tex_kern(const KmAppKernelVTable* vt, KmEngine* e, KmJobSystem* j) {
    TexKernPtr k = calloc(1u, sizeof(*k));
    if (k && !km_app_kernel_init(k, vt, e, j)) {
        free(k);
        return nullptr;
    }
    return k;
}
static void free_tex_kern(TexKernPtr k) {
    if (!k)
        return;
    km_app_kernel_destroy(k);
    free(k);
}
#define SCOPED_KERN(var, vt, e, j) \
    SUMMA_TEST_SCOPED_VALUE(TexKernPtr, var, make_tex_kern((vt), (e), (j)), free_tex_kern)

typedef KmCartridge* TexCartPtr;
static void          free_tex_cart(TexCartPtr c) {
    km_cartridge_destroy(c);
}
#define SCOPED_CART(var, e) SUMMA_TEST_SCOPED_VALUE(TexCartPtr, var, km_cartridge_create(e), free_tex_cart)

static void test_texture_kernel_parallel_async_bake_mcp_and_scheme(void) {
    SCOPED_ENG(eng, 960u, 600u)
    SCOPED_JOBS(jobs, 2u)
    SCOPED_KERN(kernel, texture_kernel_vtable(), eng, jobs) {
        SUMMA_TEST_ASSERT_EQ(KM_KERNEL_THREAD_PARALLEL, kernel->vt->thread_policy);

        KmPaneSurface surf = {0};
        km_pane_surface_init(&surf, (KmRect){0.0f, 0.0f, 960.0f, 600.0f}, &eng->fonts);
        km_pane_surface_reset_frame(
            &surf, (KmRect){0.0f, 0.0f, 960.0f, 600.0f}, &eng->fonts, &eng->input, 1.0f, nullptr);
        kernel->vt->tick_and_draw(kernel->state, &surf, 1.0f / 60.0f, &kernel->cancel);
        km_ui_end(&surf.ui);
        SUMMA_TEST_ASSERT(surf.staged_tex_count >= 2u);
        SUMMA_TEST_ASSERT(surf.staged_asset_count == 1u);
        SUMMA_TEST_ASSERT_EQ_STR("texture", surf.staged_assets[0].kind);
        km_pane_surface_commit_to_engine(&surf, eng);

        /* Async worker bake via KmJobSystem */
        KmJobFence f = {0};
        SUMMA_TEST_ASSERT(texture_kernel_bake_async(kernel->state, 256u, &f));

        KmMcpServer mcp = {0};
        km_mcp_init(&mcp, eng, nullptr);
        texture_kernel_register_mcp(&mcp, kernel->state, "texture");
        char        out[2048] = {0};
        const char* png_path  = "texture_app_test.png";
        char        call[512];
        snprintf(call,
                 sizeof(call),
                 "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"texture/bake_png\","
                 "\"arguments\":{\"channel\":0,\"resolution\":128,\"path\":\"%s\"}}}",
                 png_path);
        SUMMA_TEST_ASSERT(km_mcp_handle_line(&mcp, call, out, sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "\"isError\":false") != nullptr);
        remove(png_path);

        SCOPED_CART(cart, eng) {
            SUMMA_TEST_ASSERT(cart != nullptr);
            char err[256] = {0};
            SUMMA_TEST_ASSERT(texture_kernel_register_scheme(cart, kernel->state, err, sizeof(err)));
            char res[256] = {0};
            SUMMA_TEST_ASSERT(km_cartridge_eval(cart,
                                                "(import (summa texture kernel)) (texture-set-preset! \"metal\")",
                                                res,
                                                sizeof(res),
                                                err,
                                                sizeof(err)));
            SUMMA_TEST_ASSERT(texture_kernel_graph(kernel->state)->nodes[0].kind == SUMMA_TEX_NODE_BRICK);
        }

        km_pane_surface_free(&surf, eng);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("texture_app", argc, argv);
    SUMMA_TEST_RUN(test_texture_kernel_parallel_async_bake_mcp_and_scheme);
    return summa_test_end();
}
