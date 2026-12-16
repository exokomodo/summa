#define _POSIX_C_SOURCE 200809L
#define SUMMA_TEST_IMPLEMENTATION
#include <komodo/km_cartridge.h>
#include <komodo/km_jobs.h>
#include <komodo/km_kernel.h>
#include <komodo/km_mcp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>
#include <terminal/terminal_kernel.h>
#include <time.h>

typedef KmEngine* TermEngPtr;
static TermEngPtr make_term_eng(uint32_t w, uint32_t h) {
    TermEngPtr e = calloc(1u, sizeof(*e));
    if (e && !km_engine_init(e, w, h, 1u)) {
        free(e);
        return nullptr;
    }
    return e;
}
static void free_term_eng(TermEngPtr e) {
    if (!e)
        return;
    km_engine_free(e);
    free(e);
}
#define SCOPED_ENG(var, w, h) SUMMA_TEST_SCOPED_VALUE(TermEngPtr, var, make_term_eng((w), (h)), free_term_eng)

typedef KmJobSystem* TermJobsPtr;
static void          free_term_jobs(TermJobsPtr j) {
    km_job_system_destroy(j);
}
#define SCOPED_JOBS(var, n) SUMMA_TEST_SCOPED_VALUE(TermJobsPtr, var, km_job_system_create(n), free_term_jobs)

typedef KmAppKernel* TermKernPtr;
static TermKernPtr   make_term_kern(const KmAppKernelVTable* vt, KmEngine* e, KmJobSystem* j) {
    TermKernPtr k = calloc(1u, sizeof(*k));
    if (k && !km_app_kernel_init(k, vt, e, j)) {
        free(k);
        return nullptr;
    }
    return k;
}
static void free_term_kern(TermKernPtr k) {
    if (!k)
        return;
    km_app_kernel_destroy(k);
    free(k);
}
#define SCOPED_KERN(var, vt, e, j) \
    SUMMA_TEST_SCOPED_VALUE(TermKernPtr, var, make_term_kern((vt), (e), (j)), free_term_kern)

typedef KmCartridge* TermCartPtr;
static void          free_term_cart(TermCartPtr c) {
    km_cartridge_destroy(c);
}
#define SCOPED_CART(var, e) SUMMA_TEST_SCOPED_VALUE(TermCartPtr, var, km_cartridge_create(e), free_term_cart)

static void sleep_ms(long ms) {
    struct timespec ts = {.tv_sec = ms / 1000L, .tv_nsec = (ms % 1000L) * 1000000L};
    nanosleep(&ts, nullptr);
}

static void test_terminal_kernel_pty_cartridge_mcp_and_scheme(void) {
    SCOPED_ENG(eng, 800u, 500u)
    SCOPED_JOBS(jobs, 2u)
    SCOPED_KERN(kernel, terminal_kernel_vtable(), eng, jobs) {
        SUMMA_TEST_ASSERT_EQ(KM_KERNEL_THREAD_PARALLEL, kernel->vt->thread_policy);

        /* Send real shell echo command via MCP and read PTY output from cell grid */
        KmMcpServer mcp = {0};
        km_mcp_init(&mcp, eng, nullptr);
        terminal_kernel_register_mcp(&mcp, kernel->state, "terminal");
        char out[8192] = {0};
        SUMMA_TEST_ASSERT(km_mcp_handle_line(
            &mcp,
            "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"terminal/send_input\","
            "\"arguments\":{\"text\":\"echo SUMMA_TERM_OK\\r\"}}}",
            out,
            sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "\"isError\":false") != nullptr);

        bool found = false;
        for (int tries = 0; tries < 25 && !found; ++tries) {
            sleep_ms(20);
            SUMMA_TEST_ASSERT(km_mcp_handle_line(&mcp,
                                                 "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/"
                                                 "call\",\"params\":{\"name\":\"terminal/read_screen\"}}",
                                                 out,
                                                 sizeof(out)));
            if (strstr(out, "SUMMA_TERM_OK") != nullptr)
                found = true;
        }
        SUMMA_TEST_ASSERT(found);

        /* Parallel KmPaneSurface render */
        KmPaneSurface surf = {0};
        km_pane_surface_init(&surf, (KmRect){0.0f, 0.0f, 800.0f, 500.0f}, &eng->fonts);
        km_pane_surface_reset_frame(
            &surf, (KmRect){0.0f, 0.0f, 800.0f, 500.0f}, &eng->fonts, &eng->input, 1.0f, nullptr);
        kernel->vt->tick_and_draw(kernel->state, &surf, 1.0f / 60.0f, &kernel->cancel);
        km_ui_end(&surf.ui);
        SUMMA_TEST_ASSERT(surf.dl.count > 0u);
        km_pane_surface_commit_to_engine(&surf, eng);
        km_pane_surface_free(&surf, eng);

        /* Loadable Komodo Scheme cartridge test */
        SCOPED_CART(cart, eng) {
            SUMMA_TEST_ASSERT(cart != nullptr);
            char err[256] = {0};
            SUMMA_TEST_ASSERT(terminal_kernel_register_scheme(cart, kernel->state, err, sizeof(err)));
            SUMMA_TEST_ASSERT(km_cartridge_load_file(cart, "terminal/cartridge.scm", err, sizeof(err)));
            SUMMA_TEST_ASSERT(km_cartridge_step(cart, 1.0f / 60.0f, true, err, sizeof(err)));
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("terminal_app", argc, argv);
    SUMMA_TEST_RUN(test_terminal_kernel_pty_cartridge_mcp_and_scheme);
    return summa_test_end();
}
