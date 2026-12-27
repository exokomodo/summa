#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L
#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <bred/bred_dbg_sourcemap.h>
#include <bred/bred_kernel.h>
#include <dirent.h>
#include <komodo/km_raster.h>

#include "bred_dbg_testing.h"

static const char* tmpdir(void) {
    const char* const t = getenv("TEST_TMPDIR");
    return t && t[0] ? t : "/tmp";
}

/* What these tests use besides the prelude. Everything they write is in `dir`. */
static const char E2E_PRELUDE[] =
    "(define (run . argv) (let ((result (bred/process-run argv)))"
    "  (or (= 0 (field result 'exit)) (error (field result 'stderr)))))"
    "(define cc (or (in-path \"cc\") (in-path \"clang\") (in-path \"gcc\")))"
    "(define (in-dir name) (string-append dir \"/\" name))"
    "(define (at? name line)"
    "  (and (string-suffix? name (frame-raw-file (top))) (= line (frame-line (top)))))"
    "(define (showing? name)"
    "  (equal? (bred/file-truename (bred/buffer-path)) (bred/file-truename (in-dir name))))"
    "(define (buffers-of name)"
    "  (define (shows? path)"
    "    (and (string? path) (file-exists? path)"
    "         (equal? (bred/file-truename path) (bred/file-truename (in-dir name)))))"
    "  (length (filter (lambda (b) (shows? (bred/buffer-path b))) (bred/buffer-list))))"
    "(define ready? (and cc (find-backend \"auto\") #t))"
    "ready?";

/* False, after saying so, when the host has no debugger or no compiler. */
static bool e2e_ready(DbgEnvPtr env, const char* name) {
    char dir[BRED_PATH_CAP];
    char out[256];
    dbg_tmp_path(dir, sizeof(dir), name);
    (void)mkdir(dir, 0755);
    dbg_define(env, "dir", dir);
    SUMMA_TEST_ASSERT(dbg_eval(env, E2E_PRELUDE, out, sizeof(out)));
    if (strcmp(out, "#t") == 0)
        return true;
    printf("    (skip: no host debugger or C compiler available)\n");
    return false;
}

static void e2e_write(const char* dir_name, const char* name, const char* text) {
    char dir[BRED_PATH_CAP];
    char path[2u * BRED_PATH_CAP];
    dbg_tmp_path(dir, sizeof(dir), dir_name);
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    dbg_write_file(path, text, 0644);
}

static void e2e_clean(DbgEnvPtr env) {
    assert_eval(env, "(#t \"idle\")", "(let ((ok (dbg/stop!))) (list ok (dbg/state)))");
    assert_true(env, "(run \"rm\" \"-rf\" dir)");
}

static const char POINT_C[] = "#include <stdio.h>\n"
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

static void test_e2e_live_host_debugger(void) {
    SCOPED_ENV(env) {
        if (e2e_ready(env, "point")) {
            e2e_write("point", "point.c", POINT_C);
            assert_true(env, "(run cc \"-g\" \"-O0\" \"-o\" (in-dir \"point\") (in-dir \"point.c\"))");
            assert_true(env, "(dbg/toggle-breakpoint! (in-dir \"point.c\") 7)");
            assert_moves(env, "(dbg/launch! (in-dir \"point\"))", "stopped");
            assert_true(env, "(and (at? \"point.c\" 7) (has? (frame-func (top)) \"compute\") (pair? (local-list)))");
            assert_true(env, "(showing? \"point.c\")");

            /* Both kinds of watches see the locals of the C frame. */
            assert_eval(env,
                        "(\"10\" \"20\")",
                        "(begin (add-watch! \"scale\" #f) (add-watch! \"(* scale 2)\" #t) (values-of))");
            assert_moves(env, "(dbg/step-over!)", "stopped");
            assert_true(env, "(>= (frame-line (top)) 8)");
            e2e_clean(env);
        }
    }
}

static void test_e2e_post_exit_breakpoints_and_restarts(void) {
    SCOPED_ENV(env) {
        if (e2e_ready(env, "restart")) {
            e2e_write("restart", "point.c", POINT_C);
            assert_true(env, "(run cc \"-g\" \"-O0\" \"-o\" (in-dir \"point\") (in-dir \"point.c\"))");
            assert_eval(env, "1", "(begin (bred/find-file! (in-dir \"point.c\")) (buffers-of \"point.c\"))");
            assert_true(env, "(dbg/toggle-breakpoint! (in-dir \"point.c\") 7)");
            assert_moves(env, "(dbg/launch! (in-dir \"point\") \"\" \"auto\" dir)", "stopped");
            assert_true(env, "(at? \"point.c\" 7)");
            /* Debug info may name the file by another path. It is still the open buffer. */
            assert_eval(env, "1", "(buffers-of \"point.c\")");
            assert_moves(env, "(dbg/continue!)", "exited");

            /* A breakpoint set after the program ended holds in the next runs. */
            assert_true(env, "(remove-breakpoint! (breakpoint-id (bp 0)))");
            assert_true(env, "(dbg/toggle-breakpoint! (bred/file-truename (in-dir \"point.c\")) 8)");
            for (int r = 0; r < 3; ++r) {
                assert_moves(env, "(restart!)", "stopped");
                assert_true(env, "(and (at? \"point.c\" 8) (= 1 (buffers-of \"point.c\")))");
                assert_moves(env, "(dbg/continue!)", "exited");
            }

            dbg_click_text(env, "*debugger-toolbar*", "Restart", "Restart");
            SUMMA_TEST_ASSERT(dbg_poll_until(env, "stopped"));
            assert_true(env, "(at? \"point.c\" 8)");
            e2e_clean(env);
        }
    }
}

static void test_e2e_step_out_of_main_and_header_stepping(void) {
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
    SCOPED_ENV(env) {
        if (e2e_ready(env, "header")) {
            e2e_write("header", "fib_helper.h", FIXTURE_H);
            e2e_write("header", "main.c", FIXTURE_C);
            assert_true(env, "(run cc \"-g\" \"-O0\" \"-o\" (in-dir \"main\") (in-dir \"main.c\"))");
            assert_eval(env, "ok", "(begin (bred/find-file! (in-dir \"main.c\")) 'ok)");
            assert_true(env, "(dbg/toggle-breakpoint! (in-dir \"main.c\") 4)");
            assert_moves(env, "(dbg/launch! (in-dir \"main\") \"\" \"auto\" dir)", "stopped");
            assert_true(env, "(showing? \"main.c\")");
            assert_moves(env, "(dbg/step-into!)", "stopped");
            assert_true(env, "(and (showing? \"fib_helper.h\") (>= (bred/line-count) 5))");
            assert_moves(env, "(dbg/step-out!)", "stopped");
            assert_true(env, "(showing? \"main.c\")");

            /* Stepping past the end of main ends the program or stays in the source. It never opens an empty buffer
             * for a file that is not here. */
            for (int i = 0; i < 4; ++i) {
                char out[64];
                SUMMA_TEST_ASSERT(
                    dbg_eval(env, "(and (stopped?) (not (string=? \"\" (frame-raw-file (top)))))", out, sizeof(out)));
                if (strcmp(out, "#t") != 0)
                    break;
                assert_true(env, "(dbg/step-over!)");
                SUMMA_TEST_ASSERT(dbg_eval(env,
                                           "(let wait ((n 1000))"
                                           "  (when (and (> n 0) (string=? (dbg/state) \"running\"))"
                                           "    (bred/process-run '(\"sleep\" \"0.01\")) (poll!) (wait (- n 1))))",
                                           out,
                                           sizeof(out)));
                assert_true(env,
                            "(and (or (showing? \"main.c\") (showing? \"fib_helper.h\")) (> (bred/line-count) 1))");
            }
            e2e_clean(env);
        }
    }
}

static void test_e2e_headless_png_capture(void) {
    SCOPED_ENV(env) {
        BredEditor* const ed = &env->ed;
        assert_true(env, "(set-breakpoint-condition! (add-breakpoint! \"demo.c\" 12) \"counter > 2\" #f)");
        assert_true(env, "(mock!)");
        assert_eval(env, "2", "(begin (add-watch! \"counter\" #f) (add-watch! \"(* vx vy)\" #t))");
        bred_editor_ensure_layout(ed);

        km_engine_begin_step(&env->eng, 1.0f / 60.0f);
        bred_editor_render(ed, &env->eng);
        km_engine_end_step(&env->eng, true);

        char png_path[BRED_PATH_CAP];
        dbg_tmp_path(png_path, sizeof(png_path), "capture.png");
        SUMMA_TEST_ASSERT(km_png_write_file(&env->eng.fb, png_path));
        struct stat st = {0};
        SUMMA_TEST_ASSERT(stat(png_path, &st) == 0);
        SUMMA_TEST_ASSERT(st.st_size > 100);
        if (!getenv("BRED_KEEP_CAPTURE"))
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

static void assert_kernel_eval(void* state, const char* want, const char* expr) {
    char out[2048] = {0};
    SUMMA_TEST_ASSERT(bred_editor_eval_cstr(bred_kernel_editor(state), expr, out, sizeof(out)));
    SUMMA_TEST_ASSERT_EQ_STR(want, out);
}

typedef char* E2EOwnedStr;

static void test_e2e_dron_persistence_roundtrip(void) {
    char*  serialized = nullptr;
    size_t ser_len    = 0u;
    SCOPED_KERNEL(src) {
        SUMMA_TEST_ASSERT(src.state != nullptr);
        assert_kernel_eval(src.state,
                           "left",
                           "(begin"
                           "  (import (bred debug) (bred debug-session) (bred debug-ui))"
                           "  (define id (add-breakpoint! \"/work/foo.c\" 42))"
                           "  (set-breakpoint-condition! id \"(> x 0)\" #t)"
                           "  (enable-breakpoint! id #f)"
                           "  (dbg/add-watch! \"count\")"
                           "  (dbg/add-scheme-watch! \"(* vx vy)\")"
                           "  (dbg/add-source-map! \"/proc/self/cwd\" \"/work\")"
                           "  (bred/exec-command! \"dbg-toggle-sidebar-side\")"
                           "  (bred/set-window-ratio! (list-ref (bred/window-tree) 3) 0.35)"
                           "  (cadr (bred/window-tree)))");
        SUMMA_TEST_ASSERT(bred_kernel_vtable()->serialize_dron(src.state, &serialized, &ser_len));
        SUMMA_TEST_ASSERT(serialized != nullptr && ser_len > 0u);
    }

    SUMMA_TEST_SCOPED_VALUE(E2EOwnedStr, text, serialized, free) {
        SCOPED_KERNEL(dst) {
            SUMMA_TEST_ASSERT(dst.state != nullptr);
            char err[128] = {0};
            SUMMA_TEST_ASSERT(bred_kernel_vtable()->deserialize_dron(dst.state, text, err, sizeof(err)));
            assert_kernel_eval(dst.state,
                               "(left #t)",
                               "(begin (import (bred debug-session) (bred debug-native))"
                               "       (let ((tree (bred/window-tree)))"
                               "         (list (cadr tree) (< 0.34 (list-ref tree 2) 0.36))))");
            assert_kernel_eval(dst.state,
                               "((\"/work/foo.c\" 42 #t \"(> x 0)\" #f))",
                               "(map (lambda (b) (list (breakpoint-file b) (breakpoint-line b) (breakpoint-scheme? b)"
                               "                       (breakpoint-condition b) (breakpoint-enabled? b)))"
                               "     (breakpoint-list))");
            assert_kernel_eval(dst.state,
                               "((#f \"count\") (#t \"(* vx vy)\"))",
                               "(map (lambda (w) (list (watch-scheme? w) (watch-expr w))) (watch-list))");
            assert_kernel_eval(dst.state, "((\"/proc/self/cwd\" \"/work\"))", "(debug/source-maps)");
        }
    }
}

/* .bred-debug.scm of the project, and the user's, load when the editor starts and with dbg-load-config. */
static void test_e2e_debug_config_scm(void) {
    static const char* const CFG = "(import (bred debug))\n"
                                   "(dbg/define-target! \"demo\" \"/tmp/demo\" \"--flag\" \"mock\")\n"
                                   "(dbg/add-source-map! \"/remote\" \"/local\")\n";
    SCOPED_ENV(env) {
        char dir[BRED_PATH_CAP];
        dbg_tmp_path(dir, sizeof(dir), "project");
        (void)mkdir(dir, 0755);
        e2e_write("project", ".bred-debug.scm", CFG);
        bred_editor_set_project_root(&env->ed, dir);
        SUMMA_TEST_ASSERT(bred_editor_exec_command(&env->ed, "dbg-load-config"));
        SUMMA_TEST_ASSERT_EQ_STR("Loaded debug config (.bred-debug.scm)", env->ed.echo);
        assert_eval(env, "(\"demo\")", "(target-names)");
        assert_eval(env, "((\"/remote\" \"/local\"))", "(begin (import (bred debug-native)) (debug/source-maps))");
        assert_eval(env,
                    "(\"/tmp/demo\" \"--flag\" \"mock\")",
                    "(begin (launch-line! \"demo\")"
                    "       (map (lambda (k) (field (launch-config) k)) '(program args backend)))");
        dbg_define(env, "dir", dir);
        assert_eval(env, "0", "(field (bred/process-run (list \"rm\" \"-rf\" dir)) 'exit)");
    }
}

static const char* find_daybreak_exe(void) {
    static const char* const PATHS[] = {"daybreak/daybreak", "bazel-bin/daybreak/daybreak"};
    for (size_t i = 0; i < sizeof(PATHS) / sizeof(PATHS[0]); ++i) {
        struct stat st = {0};
        if (stat(PATHS[i], &st) == 0 && S_ISREG(st.st_mode) && access(PATHS[i], X_OK) == 0)
            return PATHS[i];
    }
    printf("    (skip: daybreak binary not found)\n");
    return nullptr;
}

/* Whether a direct launch has its build directory in the temporary directory. */
static bool daybreak_build_exists(void) {
    DIR* const dir   = opendir(tmpdir());
    bool       found = false;
    for (const struct dirent* ent = dir ? readdir(dir) : nullptr; ent; ent = readdir(dir))
        found = found || strncmp(ent->d_name, "bred_db_", strlen("bred_db_")) == 0;
    if (dir)
        closedir(dir);
    return found;
}

static void test_e2e_daybreak_multi_module_debugging(void) {
    static const char* const HELPER_DAY = "fun scale_add (x: int factor: int bonus: int) int do\n"
                                          "  let scaled: int <- (mul x factor)\n"
                                          "  (add scaled bonus)\n"
                                          "end\n";
    static const char* const APP_DAY    = "import \"helper.day\"\n"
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
                                          "end\n";
    const char* const        daybreak   = find_daybreak_exe();
    SCOPED_ENV(env) {
        if (daybreak && e2e_ready(env, "day")) {
            e2e_write("day", "helper.day", HELPER_DAY);
            e2e_write("day", "app.day", APP_DAY);
            dbg_define(env, "daybreak", daybreak);
            assert_true(env,
                        "(run daybreak \"emit\" \"-g\" \"--debug-map\" (in-dir \"app.daymap.json\") \"-I\" dir"
                        "     (in-dir \"app.day\") \"-o\" (in-dir \"app.c\"))");
            assert_true(
                env,
                "(run cc \"-std=c2x\" \"-g\" \"-O0\" \"-Idaybreak/include\" \"-Iinclude\" \"-o\" (in-dir \"app\")"
                "     (in-dir \"app.c\") \"-lm\")");

            /* Stops in the Daybreak source, never in the C made from it, with values as Daybreak writes them. */
            assert_true(env, "(dbg/toggle-breakpoint! (in-dir \"app.day\") 10)");
            assert_moves(env, "(dbg/launch! (in-dir \"app\"))", "stopped");
            assert_true(env, "(and (dbg/daybreak-active?) (at? \"app.day\" 10) (showing? \"app.day\"))");
            assert_eval(env, "\"Mode.Active\"", "(shown 'mode)");

            /* Stepping into db_list_new skips the runtime. */
            assert_moves(env, "(dbg/step-into!)", "stopped");
            assert_true(env, "(string-suffix? \"/app.day\" (frame-raw-file (top)))");
            for (int i = 0; i < 6; ++i) {
                char out[64];
                SUMMA_TEST_ASSERT(dbg_eval(env, "(< (frame-line (top)) 13)", out, sizeof(out)));
                if (strcmp(out, "#t") != 0)
                    break;
                assert_moves(env, "(dbg/step-over!)", "stopped");
            }
            assert_true(env, "(at? \"app.day\" 13)");

            /* scale_add is in the other module. */
            assert_moves(env, "(dbg/step-into!)", "stopped");
            assert_true(env, "(string-suffix? \"/helper.day\" (frame-raw-file (top)))");
            assert_eval(env,
                        "(\"4\" \"40\")",
                        "(begin (add-watch! \"(* x factor)\" #t) (list (shown 'x) (watch-value (watch 0))))");
            assert_moves(env, "(dbg/step-out!)", "stopped");
            assert_true(env, "(string-suffix? \"/app.day\" (frame-raw-file (top)))");
            assert_moves(env, "(dbg/continue!)", "exited");
            assert_eval(env, "0", "(exit-code)");
            e2e_clean(env);
        }
    }
}

static void test_e2e_daybreak_direct_day_launch(void) {
    const char* const daybreak = find_daybreak_exe();
    SCOPED_ENV(env) {
        if (daybreak && e2e_ready(env, "direct")) {
            assert_true(env, "(dbg/toggle-breakpoint! \"daybreak/examples/euler/001.day\" 8)");
            assert_moves(
                env, "(dbg/daybreak-launch! \"daybreak/examples/euler/001.day\" \"daybreak/examples\")", "stopped");
            assert_true(env, "(and (dbg/daybreak-active?) (at? \"001.day\" 8))");
            SUMMA_TEST_ASSERT(daybreak_build_exists());

            /* partial_sum is in an imported module. */
            assert_moves(env, "(dbg/step-into!)", "stopped");
            assert_true(env, "(string-suffix? \"helpers.day\" (frame-raw-file (top)))");
            assert_eval(env, "\"3\"", "(shown 'scale)");
            e2e_clean(env);
            SUMMA_TEST_ASSERT(!daybreak_build_exists());
        }
    }
}

static void test_e2e_var_inspection_watch_pagination_and_dyn_array(void) {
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
    SCOPED_ENV(env) {
        if (e2e_ready(env, "inspect")) {
            e2e_write("inspect", "inspect.c", src);
            assert_true(env,
                        "(run cc \"-std=c2x\" \"-g\" \"-O0\" (in-dir \"inspect.c\") \"-o\" (in-dir \"inspect\"))");
            assert_true(env, "(dbg/toggle-breakpoint! (in-dir \"inspect.c\") 19)");
            assert_moves(env, "(dbg/launch! (in-dir \"inspect\"))", "stopped");

            /* A fixed array, page by page. */
            assert_eval(
                env,
                "(80 (0 32 #t))",
                "(begin (toggle-var! (local 'fixed)) (list (var-total (local 'fixed)) (page (local 'fixed))))");
            assert_eval(env,
                        "((64 16 #f) \"158\")",
                        "(begin (page-var! (local 'fixed) 64)"
                        "       (list (page (local 'fixed)) (var-display (child (local 'fixed) 15))))");

            /* A pointer and a count in a struct. */
            assert_true(env,
                        "(begin (dbg/pair-array-fields! \"Buf\" \"values\" \"count\") (toggle-var! (local 'buf)) #t)");
            assert_eval(env,
                        "(2 \"values\" 80 (0 32 #t) \"0\")",
                        "(begin (define (vals) (child (local 'buf) 0))"
                        "       (toggle-var! (vals))"
                        "       (list (child-count (local 'buf)) (var-name (vals)) (var-total (vals)) (page (vals))"
                        "             (var-display (child (vals) 0))))");
            assert_eval(env,
                        "((64 16 #f) \"790\")",
                        "(begin (page-var! (vals) 64) (list (page (vals)) (var-display (child (vals) 15))))");

            /* A watch on it stays on its page while the program changes what is there. */
            assert_eval(env,
                        "(#f (32 32 #t) \"350\")",
                        "(begin (add-watch! \"buf\" #f)"
                        "       (define (watched) (child (watch-var (watch 0)) 0))"
                        "       (toggle-var! (watch-var (watch 0)))"
                        "       (toggle-var! (watched))"
                        "       (page-var! (watched) 32)"
                        "       (list (watch-error (watch 0)) (page (watched)) (var-display (child (watched) 3))))");
            for (int i = 0; i < 3; ++i)
                assert_moves(env, "(dbg/step-over!)", "stopped");
            assert_eval(env,
                        "(#t (32 32 #t) \"355\")",
                        "(list (var-expanded? (watched)) (page (watched)) (var-display (child (watched) 3)))");
            e2e_clean(env);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("bred_dbg_e2e", argc, argv);
    SUMMA_TEST_RUN(test_e2e_live_host_debugger);
    SUMMA_TEST_RUN(test_e2e_post_exit_breakpoints_and_restarts);
    SUMMA_TEST_RUN(test_e2e_step_out_of_main_and_header_stepping);
    SUMMA_TEST_RUN(test_e2e_headless_png_capture);
    SUMMA_TEST_RUN(test_e2e_dron_persistence_roundtrip);
    SUMMA_TEST_RUN(test_e2e_debug_config_scm);
    SUMMA_TEST_RUN(test_e2e_daybreak_multi_module_debugging);
    SUMMA_TEST_RUN(test_e2e_daybreak_direct_day_launch);
    SUMMA_TEST_RUN(test_e2e_var_inspection_watch_pagination_and_dyn_array);
    return summa_test_end();
}
