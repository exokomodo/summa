#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L
#define SUMMA_TEST_IMPLEMENTATION
#include <bred/bred_dbg.h>
#include <bred/bred_dbg_daybreak.h>
#include <bred/bred_dbg_scheme.h>
#include <bred/bred_dbg_sourcemap.h>
#include <bred/bred_dbg_ui.h>
#include <bred/bred_editor.h>
#include <bred/bred_kernel.h>
#include <bred/bred_scheme.h>
#include <komodo/km_engine.h>
#include <komodo/km_mcp.h>
#include <komodo/km_raster.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    KmEngine   eng;
    BredEditor ed;
    bool       ok;
} BredE2EEnv;

typedef BredE2EEnv* BredE2EEnvPtr;

static BredE2EEnvPtr make_e2e_env(void) {
    BredE2EEnvPtr env = calloc(1u, sizeof(*env));
    if (!env)
        return nullptr;
    if (!km_engine_init(&env->eng, 960u, 600u, 1u)) {
        free(env);
        return nullptr;
    }
    BredInitOptions opts = {.no_init = true};
    if (!bred_editor_init_with_options(&env->ed, &env->eng, &opts)) {
        km_engine_free(&env->eng);
        free(env);
        return nullptr;
    }
    env->ok = true;
    return env;
}

static void free_e2e_env(BredE2EEnvPtr env) {
    if (!env)
        return;
    if (env->ok)
        bred_editor_free(&env->ed);
    km_engine_free(&env->eng);
    free(env);
}

#define SCOPED_E2E_ENV(name) SUMMA_TEST_SCOPED_VALUE(BredE2EEnvPtr, name, make_e2e_env(), free_e2e_env)

static const char* e2e_tmpdir(void) {
    const char* t = getenv("TEST_TMPDIR");
    return (t && t[0]) ? t : "/tmp";
}

static void e2e_sleep_ms(int ms) {
    struct timespec ts = {.tv_sec = ms / 1000, .tv_nsec = (long)(ms % 1000) * 1000000L};
    nanosleep(&ts, nullptr);
}

static bool e2e_poll_until_stopped(BredEditor* ed, int max_ms) {
    int elapsed = 0;
    while (elapsed < max_ms) {
        (void)bred_dbg_poll(ed);
        if (ed->dbg && ed->dbg->state == BRED_DBG_STOPPED)
            return true;
        if (ed->dbg && (ed->dbg->state == BRED_DBG_ERROR || ed->dbg->state == BRED_DBG_EXITED))
            return false;
        e2e_sleep_ms(20);
        elapsed += 20;
    }
    return false;
}

static bool e2e_run_ok(const char* const* argv) {
    BredDbgProc proc;
    bred_dbg_proc_init(&proc);
    if (!bred_dbg_proc_spawn(&proc, argv, nullptr, false))
        return false;
    int code  = -1;
    int spins = 0;
    while (spins < 1000) {
        char buf[256];
        (void)bred_dbg_proc_read_stdout(&proc, buf, sizeof(buf));
        (void)bred_dbg_proc_read_stderr(&proc, buf, sizeof(buf));
        if (!bred_dbg_proc_is_alive(&proc, &code))
            break;
        e2e_sleep_ms(10);
        spins++;
    }
    bred_dbg_proc_stop(&proc);
    return code == 0;
}

static bool e2e_write_file(const char* path, const char* content) {
    FILE* f = fopen(path, "w");
    if (!f)
        return false;
    size_t len = strlen(content);
    bool   ok  = fwrite(content, 1u, len, f) == len;
    if (fclose(f) != 0)
        ok = false;
    return ok;
}

typedef char* E2EOwnedStr;

static void test_e2e_live_host_debugger(void) {
    char               dbg_exe[BRED_PATH_CAP] = {0};
    BredDbgBackendKind chosen = bred_dbg_select_backend(BRED_DBG_BACKEND_AUTO, dbg_exe, sizeof(dbg_exe));
    if (chosen == BRED_DBG_BACKEND_MOCK || !dbg_exe[0]) {
        printf("    (skip: no host gdb/lldb backend available)\n");
        return;
    }

    char cc_exe[BRED_PATH_CAP] = {0};
    if (!bred_dbg_find_in_path("cc", cc_exe, sizeof(cc_exe)) &&
        !bred_dbg_find_in_path("clang", cc_exe, sizeof(cc_exe)) &&
        !bred_dbg_find_in_path("gcc", cc_exe, sizeof(cc_exe))) {
        printf("    (skip: no host C compiler available)\n");
        return;
    }

    char src_path[BRED_PATH_CAP];
    char bin_path[BRED_PATH_CAP];
    snprintf(src_path, sizeof(src_path), "%.420s/bred_dbg_target_%ld.c", e2e_tmpdir(), (long)getpid());
    snprintf(bin_path, sizeof(bin_path), "%.420s/bred_dbg_target_%ld", e2e_tmpdir(), (long)getpid());

    static const char* const FIXTURE_C = "#include <stdio.h>\n"
                                         "struct Point {\n"
                                         "    int x;\n"
                                         "    int y;\n"
                                         "};\n"
                                         "static int compute(struct Point p, int scale) {\n"
                                         "    int base = p.x * scale;\n"
                                         "    int total = base + p.y;\n"
                                         "    return total;\n"
                                         "}\n"
                                         "int main(void) {\n"
                                         "    struct Point pt = {3, 4};\n"
                                         "    int out = compute(pt, 10);\n"
                                         "    printf(\"%d\\n\", out);\n"
                                         "    return 0;\n"
                                         "}\n";

    SUMMA_TEST_ASSERT(e2e_write_file(src_path, FIXTURE_C));

    const char* const argv[] = {cc_exe, "-g", "-O0", "-o", bin_path, src_path, nullptr};
    SUMMA_TEST_ASSERT(e2e_run_ok(argv));
    struct stat st = {0};
    SUMMA_TEST_ASSERT(stat(bin_path, &st) == 0);

    SCOPED_E2E_ENV(env) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;

        /* Set breakpoint on `int base = p.x * scale;` (line 7) before launching */
        uint32_t bp_id = bred_dbg_add_breakpoint(ed, src_path, 7u, nullptr);
        SUMMA_TEST_ASSERT(bp_id != 0u);

        BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_AUTO};
        snprintf(cfg.program, sizeof(cfg.program), "%s", bin_path);
        bool launched = bred_dbg_launch(ed, &cfg);
        SUMMA_TEST_ASSERT(launched);
        if (launched && ed->dbg->state != BRED_DBG_STOPPED) {
            SUMMA_TEST_ASSERT(e2e_poll_until_stopped(ed, 10000));
        }

        if (ed->dbg && ed->dbg->state == BRED_DBG_STOPPED) {
            bred_dbg_jump_to_active_frame(ed);
            SUMMA_TEST_ASSERT(ed->dbg->frame_count > 0u);
            SUMMA_TEST_ASSERT(strstr(ed->dbg->frames[0].func, "compute") != nullptr);
            SUMMA_TEST_ASSERT_EQ(7u, ed->dbg->frames[0].line);

            /* Source mapping opened fixture buffer at line 7 */
            const BredBuffer* ab = bred_editor_active_buffer(ed);
            SUMMA_TEST_ASSERT(ab != nullptr);
            SUMMA_TEST_ASSERT(ab->path[0] != '\0');
            SUMMA_TEST_ASSERT(ed->dbg->local_count > 0u);

            /* Add native watch & Scheme watch referencing C local directly */
            uint32_t wn = bred_dbg_add_watch(ed, BRED_DBG_WATCH_NATIVE, "scale");
            uint32_t ws = bred_dbg_add_watch(ed, BRED_DBG_WATCH_SCHEME, "(* scale 2)");
            SUMMA_TEST_ASSERT(wn != 0u);
            SUMMA_TEST_ASSERT(ws != 0u);
            bred_dbg_refresh_watches(ed);
            SUMMA_TEST_ASSERT(!ed->dbg->watches[1].has_error);
            SUMMA_TEST_ASSERT_EQ_STR("20", ed->dbg->watches[1].value);

            /* Step over advances to line 8 */
            SUMMA_TEST_ASSERT(bred_dbg_step_over(ed));
            if (ed->dbg->state != BRED_DBG_STOPPED) {
                SUMMA_TEST_ASSERT(e2e_poll_until_stopped(ed, 5000));
            }
            SUMMA_TEST_ASSERT(ed->dbg->frames[0].line >= 8u);
        }

        (void)bred_dbg_stop(ed);
        SUMMA_TEST_ASSERT(!bred_dbg_is_active(ed));
    }

    unlink(src_path);
    unlink(bin_path);
    char dsym[BRED_PATH_CAP + 8u];
    snprintf(dsym, sizeof(dsym), "%s.dSYM", bin_path);
    /* Best effort cleanup of .dSYM dir left by macOS clang -g */
    const char* const rm_argv[] = {"rm", "-rf", dsym, nullptr};
    (void)e2e_run_ok(rm_argv);
}

static void test_e2e_headless_png_capture(void) {
    SCOPED_E2E_ENV(env) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        bred_dbg_use_mock_backend(ed);
        ed->has_viewport_bounds = true;
        ed->viewport_bounds     = (KmRect){0.0f, 0.0f, 960.0f, 600.0f};

        (void)bred_dbg_add_breakpoint(ed, "demo.c", 12u, "counter > 2");
        BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_MOCK};
        snprintf(cfg.program, sizeof(cfg.program), "demo.c");
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        (void)bred_dbg_add_watch(ed, BRED_DBG_WATCH_NATIVE, "counter");
        (void)bred_dbg_add_watch(ed, BRED_DBG_WATCH_SCHEME, "(* vx vy)");
        ed->dbg->sidebar_visible = true;
        bred_editor_ensure_layout(ed);

        km_engine_begin_step(&env->eng, 1.0f / 60.0f);
        bred_editor_render(ed, &env->eng);
        km_engine_end_step(&env->eng, true);

        char png_path[BRED_PATH_CAP];
        snprintf(png_path, sizeof(png_path), "%.420s/bred_dbg_capture.png", e2e_tmpdir());
        SUMMA_TEST_ASSERT(km_png_write_file(&env->eng.fb, png_path));
        struct stat st = {0};
        SUMMA_TEST_ASSERT(stat(png_path, &st) == 0);
        SUMMA_TEST_ASSERT(st.st_size > 100);
        unlink(png_path);
    }
}

typedef struct {
    void* state;
} E2EKernelBox;

static E2EKernelBox make_kernel_box(void) {
    return (E2EKernelBox){.state = bred_kernel_vtable()->create(nullptr, nullptr)};
}

static void free_kernel_box(E2EKernelBox box) {
    if (box.state) {
        bred_kernel_vtable()->destroy(box.state);
    }
}

#define SCOPED_KERNEL(name) SUMMA_TEST_SCOPED_VALUE(E2EKernelBox, name, make_kernel_box(), free_kernel_box)

static void test_e2e_dron_persistence_roundtrip(void) {
    char*  serialized = nullptr;
    size_t ser_len    = 0u;
    SCOPED_KERNEL(src) {
        SUMMA_TEST_ASSERT(src.state != nullptr);
        BredEditor* ed = bred_kernel_editor(src.state);
        SUMMA_TEST_ASSERT(ed != nullptr);
        uint32_t bp = bred_dbg_add_breakpoint(ed, "/work/foo.c", 42u, "x > 0");
        SUMMA_TEST_ASSERT(bp != 0u);
        SUMMA_TEST_ASSERT(bred_dbg_set_breakpoint_condition(ed, bp, "(> x 0)", true));
        SUMMA_TEST_ASSERT(bred_dbg_set_breakpoint_enabled(ed, bp, false));
        (void)bred_dbg_add_watch(ed, BRED_DBG_WATCH_NATIVE, "count");
        (void)bred_dbg_add_watch(ed, BRED_DBG_WATCH_SCHEME, "(* vx vy)");
        SUMMA_TEST_ASSERT(bred_dbg_sourcemap_add(ed, "/proc/self/cwd", "/work"));
        ed->dbg->sidebar_visible   = true;
        ed->dbg->sidebar_ratio     = 0.35f;
        ed->dbg->sidebar_dock_left = true;

        SUMMA_TEST_ASSERT(bred_kernel_vtable()->serialize_dron(src.state, &serialized, &ser_len));
        SUMMA_TEST_ASSERT(serialized != nullptr && ser_len > 0u);
    }

    SUMMA_TEST_SCOPED_VALUE(E2EOwnedStr, text, serialized, free) {
        SCOPED_KERNEL(dst) {
            SUMMA_TEST_ASSERT(dst.state != nullptr);
            char err[128] = {0};
            SUMMA_TEST_ASSERT(bred_kernel_vtable()->deserialize_dron(dst.state, text, err, sizeof(err)));
            BredEditor* ed = bred_kernel_editor(dst.state);
            SUMMA_TEST_ASSERT(ed->dbg != nullptr);
            SUMMA_TEST_ASSERT(ed->dbg->sidebar_visible);
            SUMMA_TEST_ASSERT(ed->dbg->sidebar_dock_left);
            SUMMA_TEST_ASSERT(ed->dbg->sidebar_ratio > 0.34f && ed->dbg->sidebar_ratio < 0.36f);
            SUMMA_TEST_ASSERT_EQ(1u, ed->dbg->bp_count);
            SUMMA_TEST_ASSERT_EQ_STR("/work/foo.c", ed->dbg->bps[0].file);
            SUMMA_TEST_ASSERT_EQ(42u, ed->dbg->bps[0].line);
            SUMMA_TEST_ASSERT(ed->dbg->bps[0].is_scheme_cond);
            SUMMA_TEST_ASSERT_EQ_STR("(> x 0)", ed->dbg->bps[0].condition);
            SUMMA_TEST_ASSERT(!ed->dbg->bps[0].enabled);
            SUMMA_TEST_ASSERT_EQ(2u, ed->dbg->watch_count);
            SUMMA_TEST_ASSERT_EQ(BRED_DBG_WATCH_NATIVE, ed->dbg->watches[0].kind);
            SUMMA_TEST_ASSERT_EQ_STR("count", ed->dbg->watches[0].expr);
            SUMMA_TEST_ASSERT_EQ(BRED_DBG_WATCH_SCHEME, ed->dbg->watches[1].kind);
            SUMMA_TEST_ASSERT_EQ_STR("(* vx vy)", ed->dbg->watches[1].expr);
            SUMMA_TEST_ASSERT_EQ(1u, ed->dbg->source_map_count);
            SUMMA_TEST_ASSERT_EQ_STR("/proc/self/cwd", ed->dbg->source_maps[0].target);
            SUMMA_TEST_ASSERT_EQ_STR("/work", ed->dbg->source_maps[0].local);
        }
    }
}

static void test_e2e_mcp_tools_roundtrip(void) {
    SCOPED_KERNEL(k) {
        SUMMA_TEST_ASSERT(k.state != nullptr);
        BredEditor* ed  = bred_kernel_editor(k.state);
        KmMcpServer srv = {0};
        km_mcp_init(&srv, ed->engine, ed->scheme);
        km_mcp_set_server_name(&srv, "bred-test");
        bred_kernel_register_mcp(&srv, k.state, "bred");

        char out[2048] = {0};
        SUMMA_TEST_ASSERT(km_mcp_handle_line(
            &srv,
            "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"bred/dbg_launch\","
            "\"arguments\":{\"program\":\"demo.c\",\"backend\":\"mock\"}}}",
            out,
            sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "\"isError\":false") != nullptr);

        SUMMA_TEST_ASSERT(km_mcp_handle_line(&srv,
                                             "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/"
                                             "call\",\"params\":{\"name\":\"bred/dbg_toggle_breakpoint\","
                                             "\"arguments\":{\"file\":\"demo.c\",\"line\":12}}}",
                                             out,
                                             sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "\"isError\":false") != nullptr);

        SUMMA_TEST_ASSERT(km_mcp_handle_line(
            &srv,
            "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":\"bred/dbg_locals\","
            "\"arguments\":{}}}",
            out,
            sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "counter") != nullptr);

        SUMMA_TEST_ASSERT(km_mcp_handle_line(
            &srv,
            "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\",\"params\":{\"name\":\"bred/dbg_stack\","
            "\"arguments\":{}}}",
            out,
            sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "#0") != nullptr);

        SUMMA_TEST_ASSERT(km_mcp_handle_line(
            &srv,
            "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/call\",\"params\":{\"name\":\"bred/dbg_watch_eval\","
            "\"arguments\":{\"expr\":\"counter * 2\"}}}",
            out,
            sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "\"isError\":false") != nullptr);

        SUMMA_TEST_ASSERT(km_mcp_handle_line(
            &srv,
            "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"tools/call\",\"params\":{\"name\":\"bred/dbg_watch_eval\","
            "\"arguments\":{\"expr\":\"(* vx vy)\",\"scheme\":true}}}",
            out,
            sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "\"isError\":false") != nullptr);
        SUMMA_TEST_ASSERT(strstr(out, "12") != nullptr);

        SUMMA_TEST_ASSERT(km_mcp_handle_line(
            &srv,
            "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\",\"params\":{\"name\":\"bred/dbg_step\","
            "\"arguments\":{\"mode\":\"over\"}}}",
            out,
            sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "\"isError\":false") != nullptr);

        SUMMA_TEST_ASSERT(km_mcp_handle_line(
            &srv,
            "{\"jsonrpc\":\"2.0\",\"id\":8,\"method\":\"tools/call\",\"params\":{\"name\":\"bred/dbg_stop\","
            "\"arguments\":{}}}",
            out,
            sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "\"isError\":false") != nullptr);
    }
}

static void test_e2e_debug_config_scm(void) {
    char cfg_path[BRED_PATH_CAP];
    snprintf(cfg_path, sizeof(cfg_path), "%.420s/bred_debug_cfg_%ld.scm", e2e_tmpdir(), (long)getpid());
    static const char* const CFG = "(import (bred debug))\n"
                                   "(dbg/define-target! \"demo\" \"/tmp/demo\" \"--flag\" \"mock\")\n"
                                   "(dbg/add-source-map! \"/remote\" \"/local\")\n";
    SUMMA_TEST_ASSERT(e2e_write_file(cfg_path, CFG));

    SCOPED_E2E_ENV(env) {
        SUMMA_TEST_ASSERT(env && env->ok);
        char err[256] = {0};
        SUMMA_TEST_ASSERT(bred_scheme_load_file(&env->ed, cfg_path, err, sizeof(err)));
        SUMMA_TEST_ASSERT(env->ed.dbg != nullptr);
        if (env->ed.dbg) {
            SUMMA_TEST_ASSERT_EQ(1u, env->ed.dbg->saved_target_count);
            SUMMA_TEST_ASSERT_EQ_STR("demo", env->ed.dbg->saved_target_names[0]);
            SUMMA_TEST_ASSERT_EQ_STR("/tmp/demo", env->ed.dbg->saved_targets[0].program);
            SUMMA_TEST_ASSERT_EQ(BRED_DBG_BACKEND_MOCK, env->ed.dbg->saved_targets[0].backend);
            SUMMA_TEST_ASSERT_EQ(1u, env->ed.dbg->source_map_count);
            SUMMA_TEST_ASSERT_EQ_STR("/remote", env->ed.dbg->source_maps[0].target);
            SUMMA_TEST_ASSERT_EQ_STR("/local", env->ed.dbg->source_maps[0].local);
        }
    }

    unlink(cfg_path);
}

static size_t e2e_count_src_buffers(const BredEditor* ed, const char* path) {
    size_t n = 0;
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        if (ed->buffers[i].path[0] && bred_dbg_paths_same_file(ed->buffers[i].path, path))
            n++;
    }
    return n;
}

static bool e2e_poll_until_exited(BredEditor* ed, int max_ms) {
    int elapsed = 0;
    while (elapsed < max_ms) {
        (void)bred_dbg_poll(ed);
        if (ed->dbg && ed->dbg->state == BRED_DBG_EXITED)
            return true;
        if (ed->dbg && ed->dbg->state == BRED_DBG_ERROR)
            return false;
        e2e_sleep_ms(20);
        elapsed += 20;
    }
    return false;
}

static void e2e_click_at(BredEditor* ed, float x, float y) {
    KmInputState in     = {0};
    in.mouse_x          = x;
    in.mouse_y          = y;
    in.mouse_pressed[0] = true;
    in.mouse_down[0]    = true;
    in.mouse_clicks[0]  = 1u;
    bred_editor_update(ed, &in);
}

static void test_e2e_post_exit_breakpoints_and_restarts(void) {
    char               dbg_exe[BRED_PATH_CAP] = {0};
    BredDbgBackendKind chosen = bred_dbg_select_backend(BRED_DBG_BACKEND_AUTO, dbg_exe, sizeof(dbg_exe));
    if (chosen == BRED_DBG_BACKEND_MOCK || !dbg_exe[0]) {
        printf("    (skip: no host gdb/lldb backend available)\n");
        return;
    }

    char cc_exe[BRED_PATH_CAP] = {0};
    if (!bred_dbg_find_in_path("cc", cc_exe, sizeof(cc_exe)) &&
        !bred_dbg_find_in_path("clang", cc_exe, sizeof(cc_exe)) &&
        !bred_dbg_find_in_path("gcc", cc_exe, sizeof(cc_exe))) {
        printf("    (skip: no host C compiler available)\n");
        return;
    }

    char src_path[BRED_PATH_CAP];
    char bin_path[BRED_PATH_CAP];
    snprintf(src_path, sizeof(src_path), "%.420s/bred_dbg_restart_%ld.c", e2e_tmpdir(), (long)getpid());
    snprintf(bin_path, sizeof(bin_path), "%.420s/bred_dbg_restart_%ld", e2e_tmpdir(), (long)getpid());

    static const char* const FIXTURE_C = "#include <stdio.h>\n"
                                         "struct Point {\n"
                                         "    int x;\n"
                                         "    int y;\n"
                                         "};\n"
                                         "static int compute(struct Point p, int scale) {\n"
                                         "    int base = p.x * scale;\n"
                                         "    int total = base + p.y;\n"
                                         "    return total;\n"
                                         "}\n"
                                         "int main(void) {\n"
                                         "    struct Point pt = {3, 4};\n"
                                         "    int out = compute(pt, 10);\n"
                                         "    printf(\"%d\\n\", out);\n"
                                         "    return 0;\n"
                                         "}\n";
    SUMMA_TEST_ASSERT(e2e_write_file(src_path, FIXTURE_C));

    const char* const argv[] = {cc_exe, "-g", "-O0", "-o", bin_path, src_path, nullptr};
    SUMMA_TEST_ASSERT(e2e_run_ok(argv));

    SCOPED_E2E_ENV(env) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed          = &env->ed;
        ed->has_viewport_bounds = true;
        ed->viewport_bounds     = (KmRect){0.0f, 0.0f, 960.0f, 600.0f};

        size_t orig_buf = bred_editor_open_file(ed, src_path);
        SUMMA_TEST_ASSERT(orig_buf != BRED_INVALID_IDX);
        SUMMA_TEST_ASSERT_EQ(1u, e2e_count_src_buffers(ed, src_path));

        uint32_t bp1 = bred_dbg_add_breakpoint(ed, src_path, 7u, nullptr);
        SUMMA_TEST_ASSERT(bp1 != 0u);

        BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_AUTO};
        snprintf(cfg.program, sizeof(cfg.program), "%s", bin_path);
        snprintf(cfg.cwd, sizeof(cfg.cwd), "%s", e2e_tmpdir());
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        if (ed->dbg->state != BRED_DBG_STOPPED)
            SUMMA_TEST_ASSERT(e2e_poll_until_stopped(ed, 10000));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOPPED, ed->dbg->state);
        if (ed->dbg->frame_count > 0)
            SUMMA_TEST_ASSERT_EQ(7u, ed->dbg->frames[0].line);
        /* No duplicate buffer created for symlink path alias */
        SUMMA_TEST_ASSERT_EQ(1u, e2e_count_src_buffers(ed, src_path));

        /* Continue to program exit */
        SUMMA_TEST_ASSERT(bred_dbg_continue(ed));
        SUMMA_TEST_ASSERT(e2e_poll_until_exited(ed, 10000));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_EXITED, ed->dbg->state);

        /* Remove BP1 and add BP2 on line 8 AFTER exit (using canonical realpath alias if different) */
        SUMMA_TEST_ASSERT(bred_dbg_remove_breakpoint(ed, bp1));
        char*       real_src = realpath(src_path, nullptr);
        const char* bp2_path = (real_src && real_src[0]) ? real_src : src_path;
        uint32_t    bp2      = bred_dbg_add_breakpoint(ed, bp2_path, 8u, nullptr);
        free(real_src);
        SUMMA_TEST_ASSERT(bp2 != 0u);
        SUMMA_TEST_ASSERT_EQ(1u, ed->dbg->bp_count);

        /* 3 consecutive restarts via bred_dbg_restart() */
        for (int r = 0; r < 3; ++r) {
            SUMMA_TEST_ASSERT(bred_dbg_restart(ed));
            if (ed->dbg->state != BRED_DBG_STOPPED)
                SUMMA_TEST_ASSERT(e2e_poll_until_stopped(ed, 10000));
            SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOPPED, ed->dbg->state);
            if (ed->dbg->frame_count > 0)
                SUMMA_TEST_ASSERT_EQ(8u, ed->dbg->frames[0].line);
            SUMMA_TEST_ASSERT_EQ(1u, e2e_count_src_buffers(ed, src_path));
            SUMMA_TEST_ASSERT(bred_dbg_continue(ed));
            SUMMA_TEST_ASSERT(e2e_poll_until_exited(ed, 10000));
        }

        /* 4th restart via clicking the toolbar Restart button */
        bred_editor_ensure_layout(ed);
        KmRect restart_r = {0};
        SUMMA_TEST_ASSERT(bred_dbg_toolbar_button_rect(ed, BRED_DBG_BTN_RESTART, &restart_r));
        e2e_click_at(ed, restart_r.x + restart_r.w * 0.5f, restart_r.y + restart_r.h * 0.5f);
        if (ed->dbg->state != BRED_DBG_STOPPED)
            SUMMA_TEST_ASSERT(e2e_poll_until_stopped(ed, 10000));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOPPED, ed->dbg->state);
        if (ed->dbg->frame_count > 0)
            SUMMA_TEST_ASSERT_EQ(8u, ed->dbg->frames[0].line);

        (void)bred_dbg_stop(ed);
        SUMMA_TEST_ASSERT(!bred_dbg_is_active(ed));
    }

    unlink(src_path);
    unlink(bin_path);
    char dsym[BRED_PATH_CAP + 8u];
    snprintf(dsym, sizeof(dsym), "%s.dSYM", bin_path);
    const char* const rm_argv[] = {"rm", "-rf", dsym, nullptr};
    (void)e2e_run_ok(rm_argv);
}

static void test_e2e_step_out_of_main_and_header_stepping(void) {
    char               dbg_exe[BRED_PATH_CAP] = {0};
    BredDbgBackendKind chosen = bred_dbg_select_backend(BRED_DBG_BACKEND_AUTO, dbg_exe, sizeof(dbg_exe));
    if (chosen == BRED_DBG_BACKEND_MOCK || !dbg_exe[0]) {
        printf("    (skip: no host gdb/lldb backend available)\n");
        return;
    }

    char cc_exe[BRED_PATH_CAP] = {0};
    if (!bred_dbg_find_in_path("cc", cc_exe, sizeof(cc_exe)) &&
        !bred_dbg_find_in_path("clang", cc_exe, sizeof(cc_exe)) &&
        !bred_dbg_find_in_path("gcc", cc_exe, sizeof(cc_exe))) {
        printf("    (skip: no host C compiler available)\n");
        return;
    }

    char hdr_path[BRED_PATH_CAP];
    char src_path[BRED_PATH_CAP];
    char bin_path[BRED_PATH_CAP];
    snprintf(hdr_path, sizeof(hdr_path), "%.420s/fib_helper.h", e2e_tmpdir());
    snprintf(src_path, sizeof(src_path), "%.420s/main_hdr_%ld.c", e2e_tmpdir(), (long)getpid());
    snprintf(bin_path, sizeof(bin_path), "%.420s/main_hdr_%ld", e2e_tmpdir(), (long)getpid());

    static const char* const FIXTURE_H = "#ifndef FIB_HELPER_H\n"
                                         "#define FIB_HELPER_H\n"
                                         "typedef struct FibPair { int a; int b; } FibPair;\n"
                                         "static int fib_step(FibPair p) {\n"
                                         "    int sum = p.a + p.b;\n"
                                         "    return sum;\n"
                                         "}\n"
                                         "#endif\n";
    static const char* const FIXTURE_C = "#include \"fib_helper.h\"\n"
                                         "int main(void) {\n"
                                         "    FibPair p = {3, 5};\n"
                                         "    int r = fib_step(p);\n"
                                         "    return r - 8;\n"
                                         "}\n";
    SUMMA_TEST_ASSERT(e2e_write_file(hdr_path, FIXTURE_H));
    SUMMA_TEST_ASSERT(e2e_write_file(src_path, FIXTURE_C));

    const char* const argv[] = {cc_exe, "-g", "-O0", "-o", bin_path, src_path, nullptr};
    SUMMA_TEST_ASSERT(e2e_run_ok(argv));

    SCOPED_E2E_ENV(env) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed          = &env->ed;
        ed->has_viewport_bounds = true;
        ed->viewport_bounds     = (KmRect){0.0f, 0.0f, 960.0f, 600.0f};

        size_t orig_buf = bred_editor_open_file(ed, src_path);
        SUMMA_TEST_ASSERT(orig_buf != BRED_INVALID_IDX);

        uint32_t bp = bred_dbg_add_breakpoint(ed, src_path, 4u, nullptr);
        SUMMA_TEST_ASSERT(bp != 0u);

        BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_AUTO};
        snprintf(cfg.program, sizeof(cfg.program), "%s", bin_path);
        snprintf(cfg.cwd, sizeof(cfg.cwd), "%s", e2e_tmpdir());
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        if (ed->dbg->state != BRED_DBG_STOPPED)
            SUMMA_TEST_ASSERT(e2e_poll_until_stopped(ed, 10000));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOPPED, ed->dbg->state);
        bred_dbg_jump_to_active_frame(ed);
        const BredBuffer* active = bred_editor_active_buffer(ed);
        SUMMA_TEST_ASSERT(active != nullptr && bred_dbg_paths_same_file(active->path, src_path));

        /* Step into header function */
        SUMMA_TEST_ASSERT(bred_dbg_step_into(ed));
        if (ed->dbg->state != BRED_DBG_STOPPED)
            SUMMA_TEST_ASSERT(e2e_poll_until_stopped(ed, 10000));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOPPED, ed->dbg->state);
        bred_dbg_jump_to_active_frame(ed);
        active = bred_editor_active_buffer(ed);
        SUMMA_TEST_ASSERT(active != nullptr);
        SUMMA_TEST_ASSERT(bred_dbg_paths_same_file(active->path, hdr_path));
        SUMMA_TEST_ASSERT(active->line_count >= 5u);

        /* Step out back to main_hdr.c */
        SUMMA_TEST_ASSERT(bred_dbg_step_out(ed));
        if (ed->dbg->state != BRED_DBG_STOPPED)
            SUMMA_TEST_ASSERT(e2e_poll_until_stopped(ed, 10000));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOPPED, ed->dbg->state);
        bred_dbg_jump_to_active_frame(ed);
        active = bred_editor_active_buffer(ed);
        SUMMA_TEST_ASSERT(active != nullptr && bred_dbg_paths_same_file(active->path, src_path));

        /* Step over past return from main: must exit or stay on real source, never open an empty phantom buffer */
        for (int i = 0; i < 4; ++i) {
            if (ed->dbg->state == BRED_DBG_EXITED)
                break;
            if (ed->dbg->frame_count > 0 && ed->dbg->frames[0].raw_file[0] == '\0')
                break;
            SUMMA_TEST_ASSERT(bred_dbg_step_over(ed));
            if (ed->dbg->state != BRED_DBG_STOPPED && ed->dbg->state != BRED_DBG_EXITED) {
                (void)e2e_poll_until_stopped(ed, 5000);
            }
            if (ed->dbg->state == BRED_DBG_STOPPED)
                bred_dbg_jump_to_active_frame(ed);
            active = bred_editor_active_buffer(ed);
            SUMMA_TEST_ASSERT(active != nullptr);
            SUMMA_TEST_ASSERT(active->line_count > 1u);
            SUMMA_TEST_ASSERT(bred_dbg_paths_same_file(active->path, src_path) ||
                              bred_dbg_paths_same_file(active->path, hdr_path));
            SUMMA_TEST_ASSERT(strstr(active->name, "dyld") == nullptr);
        }

        (void)bred_dbg_stop(ed);
        SUMMA_TEST_ASSERT(!bred_dbg_is_active(ed));
    }

    unlink(hdr_path);
    unlink(src_path);
    unlink(bin_path);
    char dsym[BRED_PATH_CAP + 8u];
    snprintf(dsym, sizeof(dsym), "%s.dSYM", bin_path);
    const char* const rm_argv[] = {"rm", "-rf", dsym, nullptr};
    (void)e2e_run_ok(rm_argv);
}

static bool e2e_poll_until_done_or_stopped(BredEditor* ed, int max_ms) {
    int elapsed = 0;
    while (elapsed < max_ms) {
        (void)bred_dbg_poll(ed);
        if (ed->dbg && (ed->dbg->state == BRED_DBG_STOPPED || ed->dbg->state == BRED_DBG_EXITED ||
                        ed->dbg->state == BRED_DBG_ERROR))
            return true;
        e2e_sleep_ms(20);
        elapsed += 20;
    }
    return false;
}

static bool e2e_file_exists_exec(const char* path) {
    struct stat st = {0};
    return path && path[0] && stat(path, &st) == 0 && S_ISREG(st.st_mode) && access(path, X_OK) == 0;
}

static bool e2e_ends_with(const char* s, const char* suffix) {
    if (!s || !suffix)
        return false;
    size_t sl = strlen(s);
    size_t xl = strlen(suffix);
    return sl >= xl && strcmp(s + (sl - xl), suffix) == 0;
}

static const char* e2e_find_daybreak_exe(void) {
    if (e2e_file_exists_exec("daybreak/daybreak"))
        return "daybreak/daybreak";
    if (e2e_file_exists_exec("bazel-bin/daybreak/daybreak"))
        return "bazel-bin/daybreak/daybreak";
    return nullptr;
}

static bool e2e_find_var(const BredDbgState* dbg, const char* name, const BredDbgVar** out) {
    if (!dbg || !name)
        return false;
    for (size_t i = 0; i < dbg->local_count; ++i) {
        if (strcmp(dbg->locals[i].name, name) == 0) {
            if (out)
                *out = &dbg->locals[i];
            return true;
        }
    }
    return false;
}

static void test_e2e_daybreak_multi_module_debugging(void) {
    char               dbg_exe[BRED_PATH_CAP] = {0};
    BredDbgBackendKind chosen = bred_dbg_select_backend(BRED_DBG_BACKEND_AUTO, dbg_exe, sizeof(dbg_exe));
    if (chosen == BRED_DBG_BACKEND_MOCK || !dbg_exe[0]) {
        printf("    (skip: no host gdb/lldb backend available)\n");
        return;
    }
    const char* db_exe = e2e_find_daybreak_exe();
    if (!db_exe) {
        printf("    (skip: daybreak binary not found)\n");
        return;
    }
    char cc_exe[BRED_PATH_CAP] = {0};
    if (!bred_dbg_find_in_path("cc", cc_exe, sizeof(cc_exe)) &&
        !bred_dbg_find_in_path("clang", cc_exe, sizeof(cc_exe)) &&
        !bred_dbg_find_in_path("gcc", cc_exe, sizeof(cc_exe))) {
        printf("    (skip: no host C compiler available)\n");
        return;
    }

    char helper_path[BRED_PATH_CAP];
    char app_path[BRED_PATH_CAP];
    char c_path[BRED_PATH_CAP];
    char bin_path[BRED_PATH_CAP];
    char map_path[BRED_PATH_CAP + 16u];
    long pid = (long)getpid();
    snprintf(helper_path, sizeof(helper_path), "%.400s/db_e2e_helper_%ld.day", e2e_tmpdir(), pid);
    snprintf(app_path, sizeof(app_path), "%.400s/db_e2e_app_%ld.day", e2e_tmpdir(), pid);
    snprintf(c_path, sizeof(c_path), "%.400s/db_e2e_app_%ld.c", e2e_tmpdir(), pid);
    snprintf(bin_path, sizeof(bin_path), "%.400s/db_e2e_app_%ld", e2e_tmpdir(), pid);
    snprintf(map_path, sizeof(map_path), "%s.daymap.json", bin_path);

    static const char* const HELPER_DAY = "fun scale_add (x: int factor: int bonus: int) int do\n"
                                          "  let scaled: int <- (mul x factor)\n"
                                          "  (add scaled bonus)\n"
                                          "end\n";

    char app_src[1024];
    snprintf(app_src,
             sizeof(app_src),
             "import \"db_e2e_helper_%ld.day\"\n"
             "\n"
             "type Mode enum is\n"
             "  Idle <- 0\n"
             "  Active <- 7\n"
             "end\n"
             "\n"
             "fun main () int do\n"
             "  let mode: Mode <- #Mode.Active\n"
             "  let xs <- (db_list_new)\n"
             "  (db_list_push xs 4)\n"
             "  let first: int <- (cast int (db_list_get xs 0))\n"
             "  let ans: int <- (scale_add first 10 2)\n"
             "  (db_list_free xs)\n"
             "  match\n"
             "    (and (eq ans 42) (eq mode 7)) => 0\n"
             "    (default) => 1\n"
             "  end\n"
             "end\n",
             pid);

    SUMMA_TEST_ASSERT(e2e_write_file(helper_path, HELPER_DAY));
    SUMMA_TEST_ASSERT(e2e_write_file(app_path, app_src));

    const char* const db_argv[] = {
        db_exe,
        "emit",
        "-g",
        "--debug-map",
        map_path,
        "-I",
        e2e_tmpdir(),
        app_path,
        "-o",
        c_path,
        nullptr,
    };
    SUMMA_TEST_ASSERT(e2e_run_ok(db_argv));

    const char* const cc_argv[] = {
        cc_exe,
        "-std=c2x",
        "-g",
        "-O0",
        "-Idaybreak/include",
        "-Iinclude",
        "-o",
        bin_path,
        c_path,
        "-lm",
        nullptr,
    };
    SUMMA_TEST_ASSERT(e2e_run_ok(cc_argv));

    SCOPED_E2E_ENV(env) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;

        /* Breakpoint directly on line 10 of app.day: `let xs <- (db_list_new)` */
        uint32_t bp_id = bred_dbg_add_breakpoint(ed, app_path, 10u, nullptr);
        SUMMA_TEST_ASSERT(bp_id != 0u);

        BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_AUTO};
        snprintf(cfg.program, sizeof(cfg.program), "%s", bin_path);
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        SUMMA_TEST_ASSERT(bred_dbg_daybreak_is_active(ed->dbg));

        if (ed->dbg->state != BRED_DBG_STOPPED) {
            SUMMA_TEST_ASSERT(e2e_poll_until_stopped(ed, 10000));
        }
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOPPED, ed->dbg->state);
        bred_dbg_jump_to_active_frame(ed);

        /* Must stop directly in app.day line 10, never generated .c or db_runtime.h */
        SUMMA_TEST_ASSERT(ed->dbg->frame_count > 0u);
        SUMMA_TEST_ASSERT(e2e_ends_with(ed->dbg->frames[0].raw_file, ".day"));
        SUMMA_TEST_ASSERT(strstr(ed->dbg->frames[0].raw_file, "db_e2e_app_") != nullptr);
        SUMMA_TEST_ASSERT_EQ(10u, ed->dbg->frames[0].line);
        const BredBuffer* ab = bred_editor_active_buffer(ed);
        SUMMA_TEST_ASSERT(ab != nullptr && e2e_ends_with(ab->path, ".day"));

        /* Enum local formats cleanly as Mode.Active */
        const BredDbgVar* mode_var = nullptr;
        SUMMA_TEST_ASSERT(e2e_find_var(ed->dbg, "mode", &mode_var));
        if (mode_var) {
            SUMMA_TEST_ASSERT_EQ_STR("Mode.Active", mode_var->display_val);
        }

        /* Step Into on (db_list_new) must skip db_runtime.h and stay in app.day */
        SUMMA_TEST_ASSERT(bred_dbg_step_into(ed));
        if (ed->dbg->state != BRED_DBG_STOPPED) {
            SUMMA_TEST_ASSERT(e2e_poll_until_stopped(ed, 8000));
        }
        SUMMA_TEST_ASSERT(ed->dbg->frame_count > 0u);
        SUMMA_TEST_ASSERT(e2e_ends_with(ed->dbg->frames[0].raw_file, ".day"));
        SUMMA_TEST_ASSERT(strstr(ed->dbg->frames[0].raw_file, "db_runtime.h") == nullptr);

        /* Step over until we reach line 13: `let ans: int <- (scale_add first 10 2)` */
        for (int i = 0; i < 6 && ed->dbg->state == BRED_DBG_STOPPED && ed->dbg->frames[0].line < 13u; ++i) {
            SUMMA_TEST_ASSERT(bred_dbg_step_over(ed));
            if (ed->dbg->state != BRED_DBG_STOPPED) {
                SUMMA_TEST_ASSERT(e2e_poll_until_stopped(ed, 8000));
            }
            SUMMA_TEST_ASSERT(e2e_ends_with(ed->dbg->frames[0].raw_file, ".day"));
        }
        SUMMA_TEST_ASSERT_EQ(13u, ed->dbg->frames[0].line);

        /* Step Into scale_add -> lands directly in imported helper.day */
        SUMMA_TEST_ASSERT(bred_dbg_step_into(ed));
        if (ed->dbg->state != BRED_DBG_STOPPED) {
            SUMMA_TEST_ASSERT(e2e_poll_until_stopped(ed, 8000));
        }
        SUMMA_TEST_ASSERT(ed->dbg->frame_count > 0u);
        SUMMA_TEST_ASSERT(e2e_ends_with(ed->dbg->frames[0].raw_file, ".day"));
        SUMMA_TEST_ASSERT(strstr(ed->dbg->frames[0].raw_file, "db_e2e_helper_") != nullptr);

        const BredDbgVar* x_var = nullptr;
        SUMMA_TEST_ASSERT(e2e_find_var(ed->dbg, "x", &x_var));
        if (x_var)
            SUMMA_TEST_ASSERT_EQ_STR("4", x_var->display_val);

        uint32_t ws = bred_dbg_add_watch(ed, BRED_DBG_WATCH_SCHEME, "(* x factor)");
        SUMMA_TEST_ASSERT(ws != 0u);
        bred_dbg_refresh_watches(ed);
        SUMMA_TEST_ASSERT(!ed->dbg->watches[0].has_error);
        SUMMA_TEST_ASSERT_EQ_STR("40", ed->dbg->watches[0].value);

        /* Step Out returns to app.day */
        SUMMA_TEST_ASSERT(bred_dbg_step_out(ed));
        if (ed->dbg->state != BRED_DBG_STOPPED) {
            SUMMA_TEST_ASSERT(e2e_poll_until_stopped(ed, 8000));
        }
        SUMMA_TEST_ASSERT(e2e_ends_with(ed->dbg->frames[0].raw_file, ".day"));
        SUMMA_TEST_ASSERT(strstr(ed->dbg->frames[0].raw_file, "db_e2e_app_") != nullptr);

        /* Continue exits cleanly with code 0 */
        SUMMA_TEST_ASSERT(bred_dbg_continue(ed));
        if (ed->dbg->state != BRED_DBG_EXITED) {
            (void)e2e_poll_until_done_or_stopped(ed, 10000);
        }
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_EXITED, ed->dbg->state);
        SUMMA_TEST_ASSERT_EQ(0, ed->dbg->exit_code);

        (void)bred_dbg_stop(ed);
    }

    unlink(helper_path);
    unlink(app_path);
    unlink(c_path);
    unlink(bin_path);
    unlink(map_path);
    char dsym[BRED_PATH_CAP + 8u];
    snprintf(dsym, sizeof(dsym), "%s.dSYM", bin_path);
    const char* const rm_argv[] = {"rm", "-rf", dsym, nullptr};
    (void)e2e_run_ok(rm_argv);
}

static void test_e2e_daybreak_direct_day_launch(void) {
    char               dbg_exe[BRED_PATH_CAP] = {0};
    BredDbgBackendKind chosen = bred_dbg_select_backend(BRED_DBG_BACKEND_AUTO, dbg_exe, sizeof(dbg_exe));
    if (chosen == BRED_DBG_BACKEND_MOCK || !dbg_exe[0]) {
        printf("    (skip: no host gdb/lldb backend available)\n");
        return;
    }
    if (!e2e_find_daybreak_exe()) {
        printf("    (skip: daybreak binary not found)\n");
        return;
    }
    char cc_exe[BRED_PATH_CAP] = {0};
    if (!bred_dbg_find_in_path("cc", cc_exe, sizeof(cc_exe)) &&
        !bred_dbg_find_in_path("clang", cc_exe, sizeof(cc_exe)) &&
        !bred_dbg_find_in_path("gcc", cc_exe, sizeof(cc_exe))) {
        printf("    (skip: no host C compiler available)\n");
        return;
    }

    SCOPED_E2E_ENV(env) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;

        /* Breakpoint on line 8 of euler/001.day: `let threes: int <- (partial_sum limit n)` */
        uint32_t bp_id = bred_dbg_add_breakpoint(ed, "daybreak/examples/euler/001.day", 8u, nullptr);
        SUMMA_TEST_ASSERT(bp_id != 0u);

        BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_AUTO};
        snprintf(cfg.program, sizeof(cfg.program), "daybreak/examples/euler/001.day");
        snprintf(cfg.daybreak_include_dir, sizeof(cfg.daybreak_include_dir), "daybreak/examples");

        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        SUMMA_TEST_ASSERT(bred_dbg_daybreak_is_active(ed->dbg));
        SUMMA_TEST_ASSERT(ed->dbg->daybreak->owns_temp_artifacts);
        char saved_temp_bin[BRED_PATH_CAP];
        snprintf(saved_temp_bin, sizeof(saved_temp_bin), "%s", ed->dbg->daybreak->temp_bin_path);

        if (ed->dbg->state != BRED_DBG_STOPPED) {
            SUMMA_TEST_ASSERT(e2e_poll_until_stopped(ed, 10000));
        }
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOPPED, ed->dbg->state);
        SUMMA_TEST_ASSERT(ed->dbg->frame_count > 0u);
        SUMMA_TEST_ASSERT(strstr(ed->dbg->frames[0].raw_file, "001.day") != nullptr);
        SUMMA_TEST_ASSERT_EQ(8u, ed->dbg->frames[0].line);

        /* Step into partial_sum in imported helpers.day */
        SUMMA_TEST_ASSERT(bred_dbg_step_into(ed));
        if (ed->dbg->state != BRED_DBG_STOPPED) {
            SUMMA_TEST_ASSERT(e2e_poll_until_stopped(ed, 8000));
        }
        SUMMA_TEST_ASSERT(ed->dbg->frame_count > 0u);
        SUMMA_TEST_ASSERT(strstr(ed->dbg->frames[0].raw_file, "helpers.day") != nullptr);
        SUMMA_TEST_ASSERT(e2e_ends_with(ed->dbg->frames[0].raw_file, ".day"));

        const BredDbgVar* scale_var = nullptr;
        SUMMA_TEST_ASSERT(e2e_find_var(ed->dbg, "scale", &scale_var));
        if (scale_var)
            SUMMA_TEST_ASSERT_EQ_STR("3", scale_var->display_val);

        (void)bred_dbg_stop(ed);
        SUMMA_TEST_ASSERT(!bred_dbg_is_active(ed));
        /* Temp binary cleaned up on stop */
        struct stat st = {0};
        SUMMA_TEST_ASSERT(stat(saved_temp_bin, &st) != 0);
    }
}

static void test_e2e_var_inspection_watch_pagination_and_dyn_array(void) {
    char               dbg_exe[BRED_PATH_CAP] = {0};
    char               cc_exe[BRED_PATH_CAP]  = {0};
    BredDbgBackendKind chosen = bred_dbg_select_backend(BRED_DBG_BACKEND_AUTO, dbg_exe, sizeof(dbg_exe));
    if (chosen == BRED_DBG_BACKEND_MOCK || !dbg_exe[0]) {
        printf("    (skip: no host gdb/lldb backend available)\n");
        return;
    }
    if (!bred_dbg_find_in_path("cc", cc_exe, sizeof(cc_exe)) &&
        !bred_dbg_find_in_path("clang", cc_exe, sizeof(cc_exe)) &&
        !bred_dbg_find_in_path("gcc", cc_exe, sizeof(cc_exe))) {
        printf("    (skip: no host C compiler available)\n");
        return;
    }

    char src_path[BRED_PATH_CAP], bin_path[BRED_PATH_CAP];
    snprintf(src_path, sizeof(src_path), "%s/bred_dbg_inspect_e2e.c", e2e_tmpdir());
    snprintf(bin_path, sizeof(bin_path), "%s/bred_dbg_inspect_e2e", e2e_tmpdir());

    const char* src = "#include <stddef.h>\n"
                      "#include <stdlib.h>\n"
                      "typedef struct {\n"
                      "    int* values;\n"
                      "    size_t count;\n"
                      "} Buf;\n"
                      "int main(void) {\n"
                      "    int fixed[80];\n"
                      "    Buf buf = {0};\n"
                      "    buf.count = 80;\n"
                      "    buf.values = (int*)malloc(buf.count * sizeof(int));\n"
                      "    if (!buf.values) return 1;\n"
                      "    for (int i = 0; i < 80; ++i) {\n"
                      "        fixed[i] = i * 2;\n"
                      "        buf.values[i] = i * 10;\n"
                      "    }\n"
                      "    int sink = 0;\n"
                      "    for (int step = 0; step < 3; ++step) {\n"
                      "        sink += fixed[0] + buf.values[35];\n" /* line 19 */
                      "        fixed[0] += 1;\n"                     /* line 20 */
                      "        buf.values[35] += 5;\n"               /* line 21 */
                      "    }\n"
                      "    free(buf.values);\n"
                      "    return sink > 0 ? 0 : 1;\n"
                      "}\n";
    SUMMA_TEST_ASSERT(e2e_write_file(src_path, src));
    const char* const compile_argv[] = {cc_exe, "-std=c2x", "-g", "-O0", src_path, "-o", bin_path, nullptr};
    SUMMA_TEST_ASSERT(e2e_run_ok(compile_argv));

    SCOPED_E2E_ENV(env) {
        SUMMA_TEST_ASSERT(env && env->ok);
        BredEditor* ed = &env->ed;
        SUMMA_TEST_ASSERT(bred_dbg_add_breakpoint(ed, src_path, 19u, nullptr) != 0u);

        BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_AUTO};
        snprintf(cfg.program, sizeof(cfg.program), "%s", bin_path);
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        if (ed->dbg && ed->dbg->state != BRED_DBG_STOPPED)
            SUMMA_TEST_ASSERT(e2e_poll_until_stopped(ed, 10000));
        SUMMA_TEST_ASSERT(ed->dbg != nullptr && ed->dbg->state == BRED_DBG_STOPPED);

        if (ed->dbg && ed->dbg->state == BRED_DBG_STOPPED) {
            /* 1. Fixed array pagination */
            const BredDbgVar* fixed_ro = nullptr;
            SUMMA_TEST_ASSERT(e2e_find_var(ed->dbg, "fixed", &fixed_ro));
            BredDbgVar* fixed = (BredDbgVar*)fixed_ro;
            SUMMA_TEST_ASSERT(fixed != nullptr && fixed->has_children);
            if (fixed && fixed->has_children) {
                SUMMA_TEST_ASSERT_EQ(80u, fixed->total_children);
                SUMMA_TEST_ASSERT(bred_dbg_toggle_var_expand(ed, fixed));
                SUMMA_TEST_ASSERT_EQ(32u, fixed->child_count);
                SUMMA_TEST_ASSERT(fixed->has_more_pages);
                SUMMA_TEST_ASSERT(bred_dbg_var_set_page(ed, fixed, 64u));
                SUMMA_TEST_ASSERT_EQ(64u, fixed->page_offset);
                SUMMA_TEST_ASSERT_EQ(16u, fixed->child_count);
                SUMMA_TEST_ASSERT(!fixed->has_more_pages);
                if (fixed->children && fixed->child_count > 15u)
                    SUMMA_TEST_ASSERT_EQ_STR("158", fixed->children[15].display_val);
            }

            /* 2. Dynamic array pairing on Buf.values + Buf.count */
            SUMMA_TEST_ASSERT(bred_dbg_pair_array_fields(ed, "Buf", "values", "count") != 0u);
            const BredDbgVar* buf_ro = nullptr;
            SUMMA_TEST_ASSERT(e2e_find_var(ed->dbg, "buf", &buf_ro));
            BredDbgVar* buf = (BredDbgVar*)buf_ro;
            SUMMA_TEST_ASSERT(buf != nullptr && bred_dbg_toggle_var_expand(ed, buf));
            if (buf && buf->children && buf->child_count >= 2u) {
                SUMMA_TEST_ASSERT_EQ(2u, buf->child_count);
                BredDbgVar* vals = &buf->children[0];
                SUMMA_TEST_ASSERT_EQ_STR("values", vals->name);
                SUMMA_TEST_ASSERT(vals->is_dyn_array);
                SUMMA_TEST_ASSERT_EQ(80u, vals->total_children);
                SUMMA_TEST_ASSERT(bred_dbg_toggle_var_expand(ed, vals));
                SUMMA_TEST_ASSERT_EQ(32u, vals->child_count);
                if (vals->children && vals->child_count > 0u)
                    SUMMA_TEST_ASSERT_EQ_STR("0", vals->children[0].display_val);
                SUMMA_TEST_ASSERT(bred_dbg_var_set_page(ed, vals, 64u));
                SUMMA_TEST_ASSERT_EQ(16u, vals->child_count);
                if (vals->children && vals->child_count > 15u)
                    SUMMA_TEST_ASSERT_EQ_STR("790", vals->children[15].display_val);
            }

            /* 3. Expandable watch on buf stays expanded on page 1 across steps */
            uint32_t wid = bred_dbg_add_watch(ed, BRED_DBG_WATCH_NATIVE, "buf");
            SUMMA_TEST_ASSERT(wid != 0u);
            if (ed->dbg->watch_count > 0u) {
                BredDbgWatch* wb = &ed->dbg->watches[ed->dbg->watch_count - 1u];
                SUMMA_TEST_ASSERT(!wb->has_error);
                SUMMA_TEST_ASSERT(bred_dbg_toggle_var_expand(ed, &wb->var));
                if (wb->var.children && wb->var.child_count > 0u) {
                    SUMMA_TEST_ASSERT(wb->var.children[0].is_dyn_array);
                    SUMMA_TEST_ASSERT(bred_dbg_toggle_var_expand(ed, &wb->var.children[0]));
                    SUMMA_TEST_ASSERT(bred_dbg_var_set_page(ed, &wb->var.children[0], 32u));
                    SUMMA_TEST_ASSERT_EQ(32u, wb->var.children[0].page_offset);
                    if (wb->var.children[0].children && wb->var.children[0].child_count > 3u)
                        SUMMA_TEST_ASSERT_EQ_STR("350", wb->var.children[0].children[3].display_val);
                }

                /* Step across lines 19->20->21->19 (3 steps) and verify mutation on buf.values[35] */
                for (int s = 0; s < 3; ++s) {
                    SUMMA_TEST_ASSERT(bred_dbg_step_over(ed));
                    if (ed->dbg->state != BRED_DBG_STOPPED)
                        SUMMA_TEST_ASSERT(e2e_poll_until_stopped(ed, 8000));
                    SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOPPED, ed->dbg->state);
                }
                wb = &ed->dbg->watches[ed->dbg->watch_count - 1u];
                SUMMA_TEST_ASSERT(wb->var.expanded);
                if (wb->var.children && wb->var.child_count > 0u) {
                    SUMMA_TEST_ASSERT(wb->var.children[0].is_dyn_array && wb->var.children[0].expanded);
                    SUMMA_TEST_ASSERT_EQ(32u, wb->var.children[0].page_offset);
                    if (wb->var.children[0].children && wb->var.children[0].child_count > 3u)
                        SUMMA_TEST_ASSERT_EQ_STR("355", wb->var.children[0].children[3].display_val);
                }
            }
        }

        (void)bred_dbg_stop(ed);
    }
    (void)unlink(src_path);
    (void)unlink(bin_path);
}

int main(int argc, char** argv) {
    summa_test_begin("bred_dbg_e2e", argc, argv);
    SUMMA_TEST_RUN(test_e2e_live_host_debugger);
    SUMMA_TEST_RUN(test_e2e_post_exit_breakpoints_and_restarts);
    SUMMA_TEST_RUN(test_e2e_step_out_of_main_and_header_stepping);
    SUMMA_TEST_RUN(test_e2e_headless_png_capture);
    SUMMA_TEST_RUN(test_e2e_dron_persistence_roundtrip);
    SUMMA_TEST_RUN(test_e2e_mcp_tools_roundtrip);
    SUMMA_TEST_RUN(test_e2e_debug_config_scm);
    SUMMA_TEST_RUN(test_e2e_daybreak_multi_module_debugging);
    SUMMA_TEST_RUN(test_e2e_daybreak_direct_day_launch);
    SUMMA_TEST_RUN(test_e2e_var_inspection_watch_pagination_and_dyn_array);
    return summa_test_end();
}
