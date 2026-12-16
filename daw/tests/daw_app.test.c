#define SUMMA_TEST_IMPLEMENTATION
#include <daw/daw_kernel.h>
#include <komodo/km_jobs.h>
#include <komodo/km_kernel.h>
#include <komodo/km_mcp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>
#include <unistd.h>

static void test_daw_kernel_ring_stream_mcp_and_scheme(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 720, 480, 1));
    KmJobSystem* jobs = km_job_system_create(0u);
    KmAppKernel  kern = {0};
    SUMMA_TEST_ASSERT(km_app_kernel_init(&kern, daw_kernel_vtable(), &eng, jobs));
    SUMMA_TEST_ASSERT_EQ(KM_KERNEL_THREAD_PARALLEL, kern.vt->thread_policy);

    DawKernelState* dst           = kern.state;
    daw_kernel_song(dst)->playing = true;

    KmPaneSurface surf = {0};
    km_pane_surface_init(&surf, (KmRect){0.0f, 0.0f, 720.0f, 480.0f}, &eng.fonts);
    km_pane_surface_reset_frame(&surf, (KmRect){0.0f, 0.0f, 720.0f, 480.0f}, &eng.fonts, &eng.input, 1.0f, nullptr);
    kern.vt->tick_and_draw(kern.state, &surf, 1.0f / 60.0f, &kern.cancel);
    km_ui_end(&surf.ui);
    km_pane_surface_commit_to_engine(&surf, &eng);
    SUMMA_TEST_ASSERT(eng.stream_ring != nullptr);
    SUMMA_TEST_ASSERT(km_audio_ring_available_read(eng.stream_ring) >= 512u);

    KmCartridge* cart = km_cartridge_create(&eng);
    SUMMA_TEST_ASSERT(cart != nullptr);
    char err[256] = {0}, res[128] = {0};
    SUMMA_TEST_ASSERT(daw_kernel_register_scheme(cart, kern.state, err, sizeof(err)));
    SUMMA_TEST_ASSERT(km_cartridge_eval(cart,
                                        "(import (summa daw kernel)) (daw-set-bpm! 145) (daw-add-note! 0 67 24 48)",
                                        res,
                                        sizeof(res),
                                        err,
                                        sizeof(err)));
    SUMMA_TEST_ASSERT(strcmp(res, "#t") == 0);
    SUMMA_TEST_ASSERT(daw_kernel_song(dst)->bpm > 144.0f);

    KmMcpServer mcp = {0};
    km_mcp_init(&mcp, &eng, cart);
    daw_kernel_register_mcp(&mcp, kern.state, "daw");
    char wav_path[128];
    snprintf(wav_path, sizeof(wav_path), "/tmp/daw_test_%d.wav", (int)getpid());
    char req[256], out[8192];
    snprintf(req,
             sizeof(req),
             "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"daw/bounce_wav\","
             "\"arguments\":{\"path\":\"%s\",\"track\":-1}}}",
             wav_path);
    SUMMA_TEST_ASSERT(km_mcp_handle_line(&mcp, req, out, sizeof(out)));
    SUMMA_TEST_ASSERT(strstr(out, "bounced WAV") != nullptr);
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
    summa_test_begin("daw_app_test", argc, argv);
    SUMMA_TEST_RUN(test_daw_kernel_ring_stream_mcp_and_scheme);
    return summa_test_end();
}
