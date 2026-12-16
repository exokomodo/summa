#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_jobs.h>
#include <komodo/km_kernel.h>
#include <komodo/km_mcp.h>
#include <sfx/sfx_kernel.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>
#include <unistd.h>

static void test_sfx_kernel_parallel_surface_mcp_and_scheme(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 640, 400, 1));
    KmJobSystem* jobs = km_job_system_create(0u);
    KmAppKernel  kern = {0};
    SUMMA_TEST_ASSERT(km_app_kernel_init(&kern, sfx_kernel_vtable(), &eng, jobs));
    SUMMA_TEST_ASSERT_EQ(KM_KERNEL_THREAD_PARALLEL, kern.vt->thread_policy);

    KmPaneSurface surf = {0};
    km_pane_surface_init(&surf, (KmRect){0.0f, 0.0f, 640.0f, 400.0f}, &eng.fonts);
    km_pane_surface_reset_frame(&surf, (KmRect){0.0f, 0.0f, 640.0f, 400.0f}, &eng.fonts, &eng.input, 1.0f, nullptr);
    kern.vt->tick_and_draw(kern.state, &surf, 1.0f / 60.0f, &kern.cancel);
    km_ui_end(&surf.ui);
    SUMMA_TEST_ASSERT(surf.dl.count > 20u);
    km_pane_surface_commit_to_engine(&surf, &eng);

    /* Scheme library registration */
    KmCartridge* cart = km_cartridge_create(&eng);
    SUMMA_TEST_ASSERT(cart != nullptr);
    char err[256] = {0};
    SUMMA_TEST_ASSERT(sfx_kernel_register_scheme(cart, kern.state, err, sizeof(err)));
    char res[128] = {0};
    SUMMA_TEST_ASSERT(km_cartridge_eval(
        cart, "(import (summa sfx kernel)) (sfx-synthesize-pcm \"laser\" 7)", res, sizeof(res), err, sizeof(err)));
    SUMMA_TEST_ASSERT(strtol(res, nullptr, 10) > 1000L);

    /* MCP tools */
    KmMcpServer mcp = {0};
    km_mcp_init(&mcp, &eng, cart);
    sfx_kernel_register_mcp(&mcp, kern.state, "sfx");
    char wav_path[128];
    snprintf(wav_path, sizeof(wav_path), "/tmp/sfx_test_%d.wav", (int)getpid());
    char req[256], out[8192];
    snprintf(req,
             sizeof(req),
             "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"sfx/generate_preset\","
             "\"arguments\":{\"kind\":\"explosion\",\"seed\":55}}}");
    SUMMA_TEST_ASSERT(km_mcp_handle_line(&mcp, req, out, sizeof(out)));
    SUMMA_TEST_ASSERT(strstr(out, "preset=explosion") != nullptr);

    snprintf(req,
             sizeof(req),
             "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"sfx/export_wav\","
             "\"arguments\":{\"path\":\"%s\"}}}",
             wav_path);
    SUMMA_TEST_ASSERT(km_mcp_handle_line(&mcp, req, out, sizeof(out)));
    SUMMA_TEST_ASSERT(strstr(out, "exported") != nullptr);
    FILE* f = fopen(wav_path, "rb");
    SUMMA_TEST_ASSERT(f != nullptr);
    if (f)
        fclose(f);
    remove(wav_path);

    km_cartridge_destroy(cart);
    km_pane_surface_free(&surf, &eng);
    km_app_kernel_destroy(&kern);
    km_job_system_destroy(jobs);
    km_engine_free(&eng);
}

int main(int argc, char** argv) {
    summa_test_begin("sfx_app_test", argc, argv);
    SUMMA_TEST_RUN(test_sfx_kernel_parallel_surface_mcp_and_scheme);
    return summa_test_end();
}
