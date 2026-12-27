#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L
#define SUMMA_TEST_IMPLEMENTATION
#include <bred/bred_dbg.h>
#include <bred/bred_editor.h>
#include <dirent.h>
#include <errno.h>
#include <komodo/km_engine.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    KmEngine   eng;
    BredEditor ed;
} DbgEnv;

typedef DbgEnv* DbgEnvPtr;

static DbgEnvPtr dbg_env_create(void) {
    DbgEnvPtr             env  = calloc(1u, sizeof(*env));
    const BredInitOptions opts = {.no_init = true};
    if (!env || !km_engine_init(&env->eng, 320u, 200u, 1u) ||
        !bred_editor_init_with_options(&env->ed, &env->eng, &opts)) {
        fprintf(stderr, "cannot create a test editor\n");
        exit(1);
    }
    return env;
}

/* Every test ends by checking that closing the editor left neither a running debugger nor a zombie. */
static void dbg_env_destroy(DbgEnvPtr env) {
    bred_editor_free(&env->ed);
    km_engine_free(&env->eng);
    free(env);
    SUMMA_TEST_ASSERT(waitpid(-1, nullptr, WNOHANG) < 0 && errno == ECHILD);
}
#define SCOPED_ENV(var) SUMMA_TEST_SCOPED_VALUE(DbgEnvPtr, var, dbg_env_create(), dbg_env_destroy)

/* Evaluates `expr` and checks how its value prints. */
static void assert_eval(DbgEnvPtr env, const char* want, const char* expr) {
    char out[2048] = {0};
    if (!bred_editor_eval_cstr(&env->ed, expr, out, sizeof(out)))
        fprintf(stderr, "eval failed: %s\n", expr);
    SUMMA_TEST_ASSERT_EQ_STR(want, out);
}

static void tmp_path(char* out, size_t cap, const char* name) {
    const char* dir = getenv("TEST_TMPDIR");
    snprintf(out, cap, "%.300s/bred_%ld_%s", dir ? dir : "/tmp", (long)getpid(), name);
}

static void write_file(const char* path, const char* text, mode_t mode) {
    FILE* f = fopen(path, "w");
    SUMMA_TEST_ASSERT_NOT_NULL(f);
    if (!f)
        return;
    fputs(text, f);
    fclose(f);
    (void)chmod(path, mode);
}

static bool file_contains(const char* path, const char* needle) {
    char  text[8192] = {0};
    FILE* f          = fopen(path, "r");
    if (!f)
        return false;
    const size_t len = fread(text, 1u, sizeof(text) - 1u, f);
    text[len]        = '\0';
    fclose(f);
    if (strstr(text, needle))
        return true;
    fprintf(stderr, "expected \"%s\" in:\n%s\n", needle, text);
    return false;
}

static bool poll_until(BredEditor* ed, BredDbgStateKind want) {
    for (int i = 0; i < 1000; ++i) {
        (void)bred_dbg_poll(ed);
        if (ed->dbg->state == want)
            return true;
        (void)nanosleep(&(struct timespec){.tv_nsec = 5000000L}, nullptr);
    }
    fprintf(stderr, "still %s: %s\n", bred_dbg_state_name(ed->dbg->state), ed->dbg->last_error);
    return false;
}

static void test_gdb_mi_parser_transcript(void) {
    SCOPED_ENV(env) {
        assert_eval(
            env,
            "ok",
            "(import (bred debug-gdb-mi) (bred debug-adapter)) (define mi mi-parse-line) (define mi-ref ref)"
            "(define r (mi \"*stopped,reason=\\\"breakpoint-hit\\\",bkptno=\\\"1\\\",frame={addr=\\\"0x00401020\\\","
            "func=\\\"main\\\",args=[],fullname=\\\"/src/app.c\\\",line=\\\"14\\\"},thread-id=\\\"1\\\"\")) 'ok");
        assert_eval(env, "(#\\* #f \"stopped\")", "(list (mi-type r) (mi-token r) (mi-class r))");
        assert_eval(env, "\"breakpoint-hit\"", "(mi-ref (mi-results r) \"reason\")");
        assert_eval(env, "\"1\"", "(mi-ref (mi-results r) \"thread-id\")");
        assert_eval(env, "\"/src/app.c\"", "(mi-ref (mi-ref (mi-results r) \"frame\") \"fullname\")");
        assert_eval(env, "\"14\"", "(mi-ref (mi-ref (mi-results r) \"frame\") \"line\")");

        assert_eval(
            env,
            "(#\\^ 42 \"done\" 2 \"foo\")",
            "(let* ((r (mi \"42^done,stack=[frame={level=\\\"0\\\",func=\\\"foo\\\"},frame={level=\\\"1\\\"}]\\r\"))"
            "       (st (mi-ref (mi-results r) \"stack\")))"
            "  (list (mi-type r) (mi-token r) (mi-class r) (length st) (mi-ref (cdar st) \"func\")))");
        assert_eval(env,
                    "(\"a\" \"\" \"b\")",
                    "(mi-ref (mi-results (mi \"1^done,names=[\\\"a\\\",\\\"\\\",\\\"b\\\"]\")) \"names\")");
        assert_eval(env, "\"hello \"gdb\"\n\"", "(mi-results (mi \"~\\\"hello \\\\\\\"gdb\\\\\\\"\\\\n\\\"\"))");

        /* Not records, and records cut short. */
        assert_eval(env, "(#f #f #f #f)", "(map mi '(\"(gdb) \" \"\" \"plain output\" \"~no quote\"))");
        assert_eval(env,
                    "(#\\^ 7 \"running\" ())",
                    "(let ((r (mi \"7^running\"))) (list (mi-type r) (mi-token r) (mi-class r) (mi-results r)))");
        assert_eval(env, "((\"a\" (\"b\" . \"c\")))", "(mi-results (mi \"^done,a={b=\\\"c\"))");
    }
}

/* Answers what the adapter sends and records it in "$0.log". It runs to a breakpoint, steps once, then exits. */
static const char FAKE_GDB[] =
    "#!/bin/sh\n"
    "LOG=\"$0.log\"\n"
    "echo \"argv $*\" >\"$LOG\"\n"
    "echo '=thread-group-added,id=\"i1\"'\n"
    "echo '(gdb) '\n"
    "echo 'gdb warning' >&2\n"
    "while read -r line; do\n"
    "  t=\"${line%%[!0-9]*}\"; c=\"${line#\"$t\"}\"\n"
    "  echo \"$c\" >>\"$LOG\"\n"
    "  case \"$c\" in\n"
    "  -file-exec-and-symbols*missing*) echo \"$t^error,msg=\\\"no such file\\\"\" ;;\n"
    "  -break-insert*) echo \"$t^done,bkpt={number=\\\"3\\\",type=\\\"breakpoint\\\"}\" ;;\n"
    "  -exec-run*) echo \"$t^running\"; echo '*running,thread-id=\"all\"'; echo '~\"Starting\\n\"'; echo "
    "'@\"out\\n\"'\n"
    "     echo '*stopped,reason=\"breakpoint-hit\",thread-id=\"2\"' ;;\n"
    "  -exec-next) echo \"$t^running\"; echo '*stopped,reason=\"end-stepping-range\",thread-id=\"2\"' ;;\n"
    "  -exec-continue) echo \"$t^running\"; echo '*stopped,reason=\"exited\",exit-code=\"07\"' ;;\n"
    "  -exec-step) exit 5 ;;\n"
    "  -thread-info) echo "
    "\"$t^done,threads=[{id=\\\"1\\\",name=\\\"main\\\",state=\\\"stopped\\\"},{id=\\\"2\\\",\"\\\n"
    "\"state=\\\"stopped\\\"}],current-thread-id=\\\"2\\\"\" ;;\n"
    "  '-stack-list-frames --thread 2') echo "
    "\"$t^done,stack=[frame={level=\\\"0\\\",addr=\\\"0xffffffff81000010\\\",\"\\\n"
    "\"func=\\\"step\\\",file=\\\"a.c\\\",fullname=\\\"/src/"
    "a.c\\\",line=\\\"14\\\"},frame={level=\\\"1\\\",addr=\\\"0x20\\\"}]\" ;;\n"
    "  -stack-list-variables*) echo \"$t^done,variables=[{name=\\\"n\\\",value=\\\"42\\\"},\"\\\n"
    "\"{name=\\\"p\\\",value=\\\"{x = 1, y = 2}\\\"}]\" ;;\n"
    "  '-var-create - * p') echo "
    "\"$t^done,name=\\\"var1\\\",numchild=\\\"2\\\",value=\\\"{...}\\\",type=\\\"Point\\\"\" ;;\n"
    "  -var-create*) echo \"$t^error,msg=\\\"cannot\\\"\" ;;\n"
    "  '-var-list-children --all-values var1') echo \"$t^done,numchild=\\\"2\\\",children=[\"\\\n"
    "\"child={name=\\\"var1.x\\\",exp=\\\"x\\\",numchild=\\\"0\\\",value=\\\"1\\\",type=\\\"int\\\"},\"\\\n"
    "\"child={name=\\\"var1.q\\\",exp=\\\"q\\\",numchild=\\\"3\\\",value=\\\"{...}\\\",type=\\\"Q\\\"}]\" ;;\n"
    "  '-data-evaluate-expression \"n + 1\"') echo \"$t^done,value=\\\"43\\\"\" ;;\n"
    "  -data-evaluate-expression*) echo \"$t^error,msg=\\\"No symbol\\\"\" ;;\n"
    "  -data-read-memory-bytes*) echo \"$t^done,memory=[{begin=\\\"0x1000\\\",contents=\\\"4142ef\\\"}]\" ;;\n"
    "  -data-list-register-names) echo \"$t^done,register-names=[\\\"rax\\\",\\\"\\\",\\\"rip\\\"]\" ;;\n"
    "  -data-list-register-values*) echo \"$t^done,register-values=[{number=\\\"0\\\",value=\\\"0x1\\\"},\"\\\n"
    "\"{number=\\\"1\\\",value=\\\"0x2\\\"},{number=\\\"2\\\",value=\\\"0x3\\\"}]\" ;;\n"
    "  -data-disassemble*) echo \"$t^done,asm_insns=[{address=\\\"0xffffffff81000010\\\",inst=\\\"nop\\\"},\"\\\n"
    "\"{address=\\\"0xffffffff81000011\\\",inst=\\\"ret\\\"}]\" ;;\n"
    "  -gdb-exit) exit 0 ;;\n"
    "  *) echo \"$t^done\" ;;\n"
    "  esac\n"
    "done\n";

/* A launch of `program` with `script` in place of the debugger. The script writes to `log`. */
static BredDbgLaunchConfig
fake_config(BredDbgBackendKind kind, const char* script, const char* program, char* log, size_t log_cap) {
    BredDbgLaunchConfig cfg = {.backend = kind};
    tmp_path(cfg.backend_exe, sizeof(cfg.backend_exe), "fake-debugger");
    tmp_path(log, log_cap, "fake-debugger.log");
    write_file(cfg.backend_exe, script, 0755);
    snprintf(cfg.program, sizeof(cfg.program), "%s", program);
    return cfg;
}

static void test_gdb_mi_session(void) {
    char log[BRED_PATH_CAP];
    SCOPED_ENV(env) {
        BredEditor*         ed  = &env->ed;
        BredDbgLaunchConfig cfg = fake_config(BRED_DBG_BACKEND_GDB_MI, FAKE_GDB, "/src/a \"b\"", log, sizeof(log));
        snprintf(cfg.args, sizeof(cfg.args), "--fast 1");
        const uint32_t bp = bred_dbg_add_breakpoint(ed, "/src/a.c", 14u, "n > 1");
        SUMMA_TEST_ASSERT(
            bred_dbg_set_breakpoint_enabled(ed, bred_dbg_add_breakpoint(ed, "/src/a.c", 20u, nullptr), false));
        SUMMA_TEST_ASSERT(bp != 0u);
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        SUMMA_TEST_ASSERT_EQ_STR("", ed->dbg->last_error);
        SUMMA_TEST_ASSERT_EQ_STR("GDB", ed->dbg->backend_label);
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_BACKEND_GDB_MI, ed->dbg->active_backend_kind);
        SUMMA_TEST_ASSERT(poll_until(ed, BRED_DBG_STOPPED));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOP_BREAKPOINT, ed->dbg->stop_reason);
        SUMMA_TEST_ASSERT(ed->dbg->bps[0].verified && ed->dbg->bps[1].verified);
        SUMMA_TEST_ASSERT(file_contains(log, "argv --nx --quiet --interpreter=mi3\n"));
        SUMMA_TEST_ASSERT(file_contains(log,
                                        "-file-exec-and-symbols \"/src/a \\\"b\\\"\"\n-exec-arguments --fast 1\n"
                                        "-break-delete\n-break-insert /src/a.c:14\n-break-condition 3 n > 1\n"
                                        "-break-insert -d /src/a.c:20\n-exec-run\n"));

        SUMMA_TEST_ASSERT_EQ(2u, ed->dbg->thread_count);
        SUMMA_TEST_ASSERT_EQ(2, ed->dbg->active_thread_id);
        SUMMA_TEST_ASSERT_EQ_STR("main", ed->dbg->threads[0].name);
        SUMMA_TEST_ASSERT_EQ_STR("thread", ed->dbg->threads[1].name);
        SUMMA_TEST_ASSERT_EQ(2u, ed->dbg->frame_count);
        SUMMA_TEST_ASSERT_EQ_STR("step", ed->dbg->frames[0].func);
        SUMMA_TEST_ASSERT_EQ_STR("/src/a.c", ed->dbg->frames[0].raw_file);
        SUMMA_TEST_ASSERT_EQ(14u, ed->dbg->frames[0].line);
        SUMMA_TEST_ASSERT(ed->dbg->frames[0].addr == 0xffffffff81000010ULL);
        SUMMA_TEST_ASSERT_EQ_STR("??", ed->dbg->frames[1].func);
        SUMMA_TEST_ASSERT_EQ(2u, ed->dbg->local_count);
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_VAL_INT, ed->dbg->locals[0].val_kind);
        SUMMA_TEST_ASSERT_EQ(42, ed->dbg->locals[0].scalar.i64);

        BredDbgVar* point = &ed->dbg->locals[1];
        SUMMA_TEST_ASSERT(bred_dbg_expand_var(ed, point));
        SUMMA_TEST_ASSERT_EQ(2u, point->child_count);
        SUMMA_TEST_ASSERT_EQ_STR("(p).x", point->children[0].eval_expr);
        SUMMA_TEST_ASSERT_EQ(1, point->children[0].scalar.i64);
        SUMMA_TEST_ASSERT(point->children[1].has_children);
        SUMMA_TEST_ASSERT_EQ(3u, point->children[1].total_children);
        SUMMA_TEST_ASSERT(!point->has_more_pages);

        assert_eval(env, "\"43\"", "(dbg/eval \"n + 1\")");
        char out[256] = {0};
        SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(ed, "(dbg/eval \"\\\"q\\\"\")", out, sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "No symbol") != nullptr);
        SUMMA_TEST_ASSERT(file_contains(log, "-data-evaluate-expression \"\\\"q\\\"\"\n"));
        BredDbgVar var = {0};
        SUMMA_TEST_ASSERT(bred_dbg_eval_var_native(ed, "p", &var, out, sizeof(out)));
        SUMMA_TEST_ASSERT_EQ_STR("Point", var.type_name);
        SUMMA_TEST_ASSERT_EQ(2u, var.total_children);
        bred_dbg_var_cleanup(&var);
        SUMMA_TEST_ASSERT(bred_dbg_eval_var_native(ed, "n + 1", &var, out, sizeof(out)));
        SUMMA_TEST_ASSERT_EQ(43, var.scalar.i64);
        bred_dbg_var_cleanup(&var);
        assert_eval(env, "#u8(65 66 239)", "(dbg/mem \"&n\" 3)");
        SUMMA_TEST_ASSERT(ed->dbg->mem.base_addr == 0x1000u);
        assert_eval(env, "(\"0x3\" #f)", "(list (dbg/reg \"rip\") (dbg/reg \"nope\"))");
        SUMMA_TEST_ASSERT_EQ(2u, ed->dbg->reg_count);
        SUMMA_TEST_ASSERT(bred_dbg_refresh_disasm(ed, 0xffffffff81000010ULL, 8u));
        SUMMA_TEST_ASSERT(file_contains(log, "-data-disassemble -s 0xffffffff81000010 -e 0xffffffff81000030 -- 0\n"));
        SUMMA_TEST_ASSERT_EQ(2u, ed->dbg->disasm_count);
        SUMMA_TEST_ASSERT(ed->dbg->disasm[0].is_pc && !ed->dbg->disasm[1].is_pc);
        SUMMA_TEST_ASSERT_EQ_STR("ret", ed->dbg->disasm[1].text);
        SUMMA_TEST_ASSERT(bred_dbg_send_console(ed, "p \"x\""));
        SUMMA_TEST_ASSERT(file_contains(log, "-interpreter-exec console \"p \\\"x\\\"\"\n"));

        const uint64_t seq = ed->dbg->stop_seq;
        assert_eval(env, "#t", "(dbg/step-over!)");
        SUMMA_TEST_ASSERT(poll_until(ed, BRED_DBG_STOPPED));
        SUMMA_TEST_ASSERT(ed->dbg->stop_seq == seq + 1u);
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOP_STEP, ed->dbg->stop_reason);
        assert_eval(env, "#t", "(dbg/continue!)");
        SUMMA_TEST_ASSERT(poll_until(ed, BRED_DBG_EXITED));
        SUMMA_TEST_ASSERT_EQ(7, ed->dbg->exit_code);
        SUMMA_TEST_ASSERT_EQ(0u, ed->dbg->frame_count);
        assert_eval(env, "#t", "(dbg/stop!)");
        assert_eval(env, "\"idle\"", "(dbg/state)");
    }
}

static void test_gdb_mi_failures(void) {
    char log[BRED_PATH_CAP];
    SCOPED_ENV(env) {
        BredEditor*         ed  = &env->ed;
        BredDbgLaunchConfig cfg = fake_config(BRED_DBG_BACKEND_GDB_MI, FAKE_GDB, "/missing", log, sizeof(log));
        SUMMA_TEST_ASSERT(!bred_dbg_launch(ed, &cfg));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_ERROR, ed->dbg->state);
        SUMMA_TEST_ASSERT_EQ_STR("no such file", ed->dbg->last_error);

        /* gdb itself going away ends the session, also in the middle of a command. */
        cfg = fake_config(BRED_DBG_BACKEND_GDB_MI, FAKE_GDB, "/src/a", log, sizeof(log));
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        SUMMA_TEST_ASSERT(poll_until(ed, BRED_DBG_STOPPED));
        SUMMA_TEST_ASSERT(!bred_dbg_step_into(ed));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_EXITED, ed->dbg->state);
        SUMMA_TEST_ASSERT_EQ(5, ed->dbg->exit_code);
        SUMMA_TEST_ASSERT(!bred_dbg_step_into(ed));

        snprintf(cfg.backend_exe, sizeof(cfg.backend_exe), "/nonexistent/gdb");
        SUMMA_TEST_ASSERT(!bred_dbg_launch(ed, &cfg));
        SUMMA_TEST_ASSERT_EQ_STR("failed to spawn gdb: /nonexistent/gdb", ed->dbg->last_error);

        /* Left running: closing the editor must end it. */
        cfg = fake_config(BRED_DBG_BACKEND_GDB_MI, FAKE_GDB, "/src/a", log, sizeof(log));
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
    }
}

/* A debugger that exists only in this Scheme file. */
static const char TOY_ADAPTER[] =
    "(import (scheme base) (bred debug))\n"
    "(define toy-log '())\n"
    "(define (toy-note x) (set! toy-log (cons x toy-log)) #t)\n"
    "(define toy-poll (lambda () #f))\n"
    "(dbg/register-adapter! \"toy\" \"TOY\"\n"
    "  (lambda ()\n"
    "    (define line 1)\n"
    "    (list (cons 'launch (lambda (config)\n"
    "                          (toy-note (cdr (assq 'program config)))\n"
    "                          (if (string=? (cdr (assq 'program config)) \"bad\")\n"
    "                              \"toy says no\"\n"
    "                              (begin (dbg/notify-stopped! 'entry 9) #t))))\n"
    "          (cons 'stop (lambda () (toy-note 'stop)))\n"
    "          (cons 'poll (lambda () (toy-poll)))\n"
    "          (cons 'step-over (lambda () (set! line (+ line 1)) (dbg/notify-stopped! 'step) #t))\n"
    "          (cons 'stack (lambda (thread)\n"
    "                         (list (list (cons 'id 1) (cons 'func \"toy-main\") (cons 'file \"/toy\")\n"
    "                                     (cons 'line line)))))\n"
    "          (cons 'locals (lambda (frame) (list (list (cons 'name \"n\") (cons 'value \"5\")))))\n"
    "          (cons 'eval (lambda (frame expr) (if (string=? expr \"n\") '((value . \"5\")) \"toy error\"))))))\n";

static void test_adapter_registered_from_scheme_file(void) {
    char path[BRED_PATH_CAP];
    char call[BRED_PATH_CAP + 32];
    char out[256] = {0};
    tmp_path(path, sizeof(path), "toy.scm");
    write_file(path, TOY_ADAPTER, 0644);
    snprintf(call, sizeof(call), "(bred/load-file \"%s\")", path);
    SCOPED_ENV(env) {
        BredEditor* ed = &env->ed;
        /* A target may name an adapter before the file that registers it is loaded. */
        assert_eval(env, "#t", "(dbg/define-target! \"t\" \"prog\" \"\" \"toy\")");
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_BACKEND_ADAPTER, ed->dbg->saved_targets[0].backend);
        SUMMA_TEST_ASSERT(bred_editor_eval_cstr(ed, call, out, sizeof(out)));

        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &ed->dbg->saved_targets[0]));
        SUMMA_TEST_ASSERT_EQ_STR("TOY", ed->dbg->backend_label);
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOP_ENTRY, ed->dbg->stop_reason);
        SUMMA_TEST_ASSERT_EQ(9, ed->dbg->active_thread_id);
        assert_eval(env, "\"toy-main\"", "(cdr (assq 'func (car (dbg/stack))))");
        assert_eval(env, "((n . 5))", "(dbg/locals)");
        assert_eval(env, "(#t 2)", "(let ((ok (dbg/step-over!))) (list ok (cdr (assq 'line (car (dbg/stack))))))");
        assert_eval(env, "\"5\"", "(dbg/eval \"n\")");
        SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(ed, "(dbg/eval \"m\")", out, sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "toy error") != nullptr);
        /* Operations it does not have fail without disturbing the session. */
        assert_eval(env, "(#f #u8() \"stopped\")", "(list (dbg/step-out!) (dbg/mem \"0\") (dbg/state))");

        /* A handler that raises on every poll ends the session instead of repeating the error each frame. */
        assert_eval(
            env, "ok", "(set! toy-poll (lambda () (toy-note 'poll) (error \"toy broke\"))) (set! toy-log '()) 'ok");
        SUMMA_TEST_ASSERT(bred_dbg_poll(ed));
        SUMMA_TEST_ASSERT(!bred_dbg_poll(ed));
        assert_eval(env, "(\"error\" (poll))", "(list (dbg/state) toy-log)");
        SUMMA_TEST_ASSERT(strstr(ed->dbg->last_error, "toy broke") != nullptr);

        assert_eval(
            env, "(#f \"toy says no\")", "(let ((ok (dbg/launch! \"bad\" \"\" \"toy\"))) (list ok (dbg/last-error)))");
        SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(ed, "(dbg/register-adapter! \"mock\" \"X\" list)", out, sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "already names") != nullptr);
        SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(ed, "(dbg/register-adapter! \"x\" \"X\" 5)", out, sizeof(out)));
    }
}

static void test_dap_framing(void) {
    SCOPED_ENV(env) {
        assert_eval(env,
                    "ok",
                    "(import (bred debug-dap)) (define (frame s start) (dap-frame (string->utf8 s) start))"
                    "(define two \"Content-Length: 2\\r\\n\\r\\n{}content-length:3\\n\\n[1]\") 'ok");
        assert_eval(env, "((21 . 23) (41 . 44))", "(list (frame two 0) (frame two 23))");
        /* A body still to come, a header cut short, and one without a length. */
        assert_eval(env,
                    "((22 . 72) #f #f (#f . 8))",
                    "(list (frame \"Content-Length: 50\\r\\n\\r\\n{\" 0) (frame \"Content-Length: 5\\r\\n\" 0)"
                    "      (frame \"\" 0) (frame \"X: y\\r\\n\\r\\n\" 0))");
    }
}

/* Speaks DAP as lldb-dap does: launch is answered last. It runs to a breakpoint, steps once, then exits. */
static const char FAKE_DAP[] =
    "#!/bin/sh\n"
    "LOG=\"$0.log\"\n"
    "echo \"argv $*\" >\"$LOG\"\n"
    "echo 'dap warning' >&2\n"
    "send() { printf 'Content-Length: %d\\r\\n\\r\\n%s' \"${#1}\" \"$1\"; }\n"
    "ok() { send '{\"type\":\"response\",\"request_seq\":'\"$id\"',\"success\":true,\"body\":'\"$1\"'}'; }\n"
    "no() { send '{\"type\":\"response\",\"request_seq\":'\"$id\"',\"success\":false,\"message\":\"'\"$1\"'\"}'; }\n"
    "event() { send '{\"type\":\"event\",\"event\":\"'\"$1\"'\",\"body\":'\"$2\"'}'; }\n"
    "while read -r header; do\n"
    "  size=\"${header#*: }\"; read -r blank\n"
    "  msg=\"$(dd bs=1 count=\"${size%?}\" 2>/dev/null)\"\n"
    "  id=\"${msg#*\\\"seq\\\":}\"; id=\"${id%%[!0-9]*}\"\n"
    "  msg=\"${msg#*\\\"command\\\":}\"; echo \"$msg\" >>\"$LOG\"\n"
    "  case \"$msg\" in\n"
    "  '\"initialize\"'*) ok '{}' ;;\n"
    "  '\"launch\"'*missing*) no 'no such file' ;;\n"
    "  '\"launch\"'*) launch=\"$id\"; event initialized '{}' ;;\n"
    "  '\"setBreakpoints\"'*real.c*) ok '{\"breakpoints\":[{\"verified\":true},{\"verified\":false}]}' ;;\n"
    "  '\"setBreakpoints\"'*) ok '{\"breakpoints\":[{\"verified\":false},{\"verified\":false}]}' ;;\n"
    "  '\"configurationDone\"'*) ok '{}'; id=\"$launch\"; ok '{}'; printf 'X-Junk: 1\\r\\n\\r\\n'\n"
    "     event output '{\"category\":\"stdout\",\"output\":\"out\\n\"}'\n"
    "     event stopped '{\"reason\":\"breakpoint\",\"threadId\":2}' ;;\n"
    "  '\"threads\"'*) ok '{\"threads\":[{\"id\":1,\"name\":\"main\"},{\"id\":2,\"name\":\"worker\"}]}' ;;\n"
    "  '\"stackTrace\"'*) ok '{\"stackFrames\":[{\"id\":7,\"name\":\"step\",\"line\":14,\"column\":3,\"source\":'\\\n"
    "'{\"path\":\"/src/a.c\"},\"instructionPointerReference\":\"0xffffffff81000010\"},'\\\n"
    "'{\"id\":8,\"name\":\"start\",\"line\":5,\"source\":{\"path\":\"start\",\"sourceReference\":9}}]}' ;;\n"
    "  '\"scopes\"'*) ok '{\"scopes\":[{\"name\":\"Registers\",\"variablesReference\":1},'\\\n"
    "'{\"name\":\"Locals\",\"variablesReference\":2}]}' ;;\n"
    "  '\"variables\"'*'\"variablesReference\":2}'*) ok '{\"variables\":['\\\n"
    "'{\"name\":\"n\",\"value\":\"42\",\"type\":\"int\"},'\\\n"
    "'{\"name\":\"p\",\"value\":\"Point @ 0x1\",\"type\":\"Point\",\"variablesReference\":3},'\\\n"
    "'{\"name\":\"a\",\"value\":\"int[40]\",\"type\":\"int[40]\",\"variablesReference\":4,\"indexedVariables\":40}'"
    "\\\n"
    "']}' ;;\n"
    "  '\"variables\"'*'\"variablesReference\":3}'*) ok '{\"variables\":[{\"name\":\"x\",\"value\":\"1\"},'\\\n"
    "'{\"name\":\"q\",\"evaluateName\":\"p.q\",\"value\":\"Q\",\"variablesReference\":5}]}' ;;\n"
    "  '\"variables\"'*'\"start\":32'*) ok '{\"variables\":[{\"name\":\"[32]\",\"value\":\"64\"}]}' ;;\n"
    "  '\"variables\"'*'\"start\":0'*) ok '{\"variables\":[{\"name\":\"[0]\",\"value\":\"0\"}]}' ;;\n"
    "  '\"evaluate\"'*'\"n + 1\"'* | '\"evaluate\"'*'\"print n\"'*) ok '{\"result\":\"43\",\"type\":\"int\"}' ;;\n"
    "  '\"evaluate\"'*) no 'No symbol' ;;\n"
    "  '\"readMemory\"'*) ok '{\"address\":\"0x1000\",\"data\":\"QULv\"}' ;;\n"
    "  '\"disassemble\"'*) ok '{\"instructions\":[{\"address\":\"0xffffffff81000010\",\"instruction\":\"nop\"},'\\\n"
    "'{\"address\":\"0xffffffff81000011\",\"instruction\":\"ret\"}]}' ;;\n"
    "  '\"next\"'*) ok '{}'; event stopped '{\"reason\":\"step\",\"threadId\":2}' ;;\n"
    "  '\"continue\"'*) ok '{}'; event exited '{\"exitCode\":7}'; event terminated '{}' ;;\n"
    "  '\"stepIn\"'*) exit 5 ;;\n"
    "  '\"disconnect\"'*) ok '{}'; exit 0 ;;\n"
    "  *) no unsupported ;;\n"
    "  esac\n"
    "done\n";

/* The fake frames of both backends: step at /src/a.c:14 and start without a source. */
static void assert_fake_frames(const BredEditor* ed) {
    SUMMA_TEST_ASSERT_EQ(2u, ed->dbg->thread_count);
    SUMMA_TEST_ASSERT_EQ(2, ed->dbg->active_thread_id);
    SUMMA_TEST_ASSERT_EQ_STR("worker", ed->dbg->threads[1].name);
    SUMMA_TEST_ASSERT_EQ(2u, ed->dbg->frame_count);
    SUMMA_TEST_ASSERT_EQ_STR("step", ed->dbg->frames[0].func);
    SUMMA_TEST_ASSERT_EQ_STR("/src/a.c", ed->dbg->frames[0].raw_file);
    SUMMA_TEST_ASSERT_EQ(14u, ed->dbg->frames[0].line);
    SUMMA_TEST_ASSERT_EQ(3u, ed->dbg->frames[0].col);
    SUMMA_TEST_ASSERT(ed->dbg->frames[0].addr == 0xffffffff81000010ULL);
    SUMMA_TEST_ASSERT_EQ_STR("start", ed->dbg->frames[1].func);
    SUMMA_TEST_ASSERT_EQ_STR("", ed->dbg->frames[1].raw_file);
}

/* What both fakes answer about memory and code. */
static void assert_fake_inspection(DbgEnvPtr env) {
    BredEditor* ed       = &env->ed;
    char        out[256] = {0};
    assert_eval(env, "\"43\"", "(dbg/eval \"n + 1\")");
    SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(ed, "(dbg/eval \"nope\")", out, sizeof(out)));
    SUMMA_TEST_ASSERT(strstr(out, "No symbol") != nullptr);
    assert_eval(env, "#u8(65 66 239)", "(dbg/mem \"&n\" 3)");
    SUMMA_TEST_ASSERT(ed->dbg->mem.base_addr == 0x1000u);
    SUMMA_TEST_ASSERT(bred_dbg_refresh_disasm(ed, 0xffffffff81000010ULL, 8u));
    SUMMA_TEST_ASSERT_EQ(2u, ed->dbg->disasm_count);
    SUMMA_TEST_ASSERT(ed->dbg->disasm[0].is_pc && !ed->dbg->disasm[1].is_pc);
    SUMMA_TEST_ASSERT_EQ_STR("ret", ed->dbg->disasm[1].text);
    SUMMA_TEST_ASSERT(bred_dbg_send_console(ed, "print n"));
}

/* Both fakes step once, then exit with status 7. */
static void assert_fake_run(DbgEnvPtr env) {
    BredEditor*    ed  = &env->ed;
    const uint64_t seq = ed->dbg->stop_seq;
    assert_eval(env, "#t", "(dbg/step-over!)");
    SUMMA_TEST_ASSERT(poll_until(ed, BRED_DBG_STOPPED));
    SUMMA_TEST_ASSERT(ed->dbg->stop_seq == seq + 1u);
    SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOP_STEP, ed->dbg->stop_reason);
    assert_eval(env, "(#f \"stopped\")", "(let ((ok (dbg/step-out!))) (list ok (dbg/state)))");
    assert_eval(env, "#t", "(dbg/continue!)");
    SUMMA_TEST_ASSERT(poll_until(ed, BRED_DBG_EXITED));
    SUMMA_TEST_ASSERT_EQ(7, ed->dbg->exit_code);
    assert_eval(env, "#t", "(dbg/stop!)");
    assert_eval(env, "\"idle\"", "(dbg/state)");
}

/* A program that is missing, a debugger that dies or does not exist, and closing the editor on a live session. */
static void assert_fake_failures(BredDbgBackendKind kind, const char* script, const char* spawn_error) {
    char log[BRED_PATH_CAP];
    SCOPED_ENV(env) {
        BredEditor*         ed  = &env->ed;
        BredDbgLaunchConfig cfg = fake_config(kind, script, "/missing", log, sizeof(log));
        SUMMA_TEST_ASSERT(!bred_dbg_launch(ed, &cfg));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_ERROR, ed->dbg->state);
        SUMMA_TEST_ASSERT(strstr(ed->dbg->last_error, "no such file") != nullptr);

        cfg = fake_config(kind, script, "/src/a", log, sizeof(log));
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        SUMMA_TEST_ASSERT(poll_until(ed, BRED_DBG_STOPPED));
        SUMMA_TEST_ASSERT(!bred_dbg_step_into(ed));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_EXITED, ed->dbg->state);
        SUMMA_TEST_ASSERT_EQ(5, ed->dbg->exit_code);

        snprintf(cfg.backend_exe, sizeof(cfg.backend_exe), "/nonexistent/x");
        SUMMA_TEST_ASSERT(!bred_dbg_launch(ed, &cfg));
        SUMMA_TEST_ASSERT_EQ_STR(spawn_error, ed->dbg->last_error);

        cfg = fake_config(kind, script, "/src/a", log, sizeof(log));
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
    }
}

static void test_dap_session(void) {
    char log[BRED_PATH_CAP];
    char real[BRED_PATH_CAP];
    char alias[BRED_PATH_CAP];
    tmp_path(real, sizeof(real), "real.c");
    tmp_path(alias, sizeof(alias), "alias.c");
    write_file(real, "", 0644);
    SUMMA_TEST_ASSERT_EQ(0, symlink(real, alias));
    SCOPED_ENV(env) {
        BredEditor*         ed  = &env->ed;
        BredDbgLaunchConfig cfg = fake_config(BRED_DBG_BACKEND_DAP, FAKE_DAP, "/src/a", log, sizeof(log));
        snprintf(cfg.args, sizeof(cfg.args), "--fast  1");
        /* The adapter knows the file only by its other name, and cannot place the second breakpoint. */
        SUMMA_TEST_ASSERT(bred_dbg_add_breakpoint(ed, alias, 14u, "n > 1") != 0u);
        SUMMA_TEST_ASSERT(bred_dbg_add_breakpoint(ed, alias, 99u, nullptr) != 0u);
        SUMMA_TEST_ASSERT(
            bred_dbg_set_breakpoint_enabled(ed, bred_dbg_add_breakpoint(ed, alias, 20u, nullptr), false));
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        SUMMA_TEST_ASSERT_EQ_STR("", ed->dbg->last_error);
        SUMMA_TEST_ASSERT_EQ_STR("LLDB", ed->dbg->backend_label);
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_BACKEND_DAP, ed->dbg->active_backend_kind);
        SUMMA_TEST_ASSERT(poll_until(ed, BRED_DBG_STOPPED));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOP_BREAKPOINT, ed->dbg->stop_reason);
        SUMMA_TEST_ASSERT(ed->dbg->bps[0].verified && !ed->dbg->bps[1].verified);
        SUMMA_TEST_ASSERT(file_contains(log, "\"args\":[\"--fast\",\"1\"]"));
        SUMMA_TEST_ASSERT(file_contains(log, "[{\"line\":14,\"condition\":\"n > 1\"},{\"line\":99}]"));
        assert_fake_frames(ed);

        SUMMA_TEST_ASSERT_EQ(3u, ed->dbg->local_count);
        SUMMA_TEST_ASSERT_EQ(42, ed->dbg->locals[0].scalar.i64);
        BredDbgVar* const point = &ed->dbg->locals[1];
        SUMMA_TEST_ASSERT(bred_dbg_expand_var(ed, point));
        SUMMA_TEST_ASSERT_EQ(2u, point->child_count);
        SUMMA_TEST_ASSERT_EQ_STR("(p).x", point->children[0].eval_expr);
        SUMMA_TEST_ASSERT_EQ_STR("p.q", point->children[1].eval_expr);
        SUMMA_TEST_ASSERT(!point->children[0].has_children && point->children[1].has_children);
        BredDbgVar* const array = &ed->dbg->locals[2];
        SUMMA_TEST_ASSERT(bred_dbg_expand_var(ed, array));
        SUMMA_TEST_ASSERT_EQ(40u, array->total_children);
        SUMMA_TEST_ASSERT(array->has_more_pages);
        SUMMA_TEST_ASSERT(bred_dbg_var_next_page(ed, array));
        SUMMA_TEST_ASSERT_EQ_STR("(a)[32]", array->children[0].eval_expr);

        assert_fake_inspection(env);
        assert_fake_run(env);
        SUMMA_TEST_ASSERT(!ed->dbg->bps[0].verified);
    }
    SCOPED_ENV(env) {
        /* gdb is told which protocol to speak. */
        BredDbgLaunchConfig cfg = fake_config(BRED_DBG_BACKEND_DAP, FAKE_DAP, "/src/a", log, sizeof(log));
        tmp_path(cfg.backend_exe, sizeof(cfg.backend_exe), "fake-gdb");
        tmp_path(log, sizeof(log), "fake-gdb.log");
        write_file(cfg.backend_exe, FAKE_DAP, 0755);
        SUMMA_TEST_ASSERT(bred_dbg_launch(&env->ed, &cfg));
        SUMMA_TEST_ASSERT_EQ_STR("GDB-DAP", env->ed.dbg->backend_label);
        SUMMA_TEST_ASSERT(file_contains(log, "argv -i dap\n"));
    }
    (void)unlink(alias);
    (void)unlink(real);
}

static void test_dap_failures(void) {
    assert_fake_failures(BRED_DBG_BACKEND_DAP, FAKE_DAP, "failed to spawn dap adapter: /nonexistent/x");
}

static void test_lldb_cli_parsers(void) {
    SCOPED_ENV(env) {
        assert_eval(env, "ok", "(import (bred debug-lldb-cli) (bred debug-adapter)) 'ok");

        /* An answer ends at its marker. What came before the previous one is late, and one without a prompt was read
         * by the target. */
        assert_eval(env,
                    "(\"a\nb\n\" #f \"error: x\n\")",
                    "(list (lldb-answer \"bt\" 3 \"late\n(bred-lldb) # 2\n(bred-lldb) bt\na\nb\n(bred-lldb) # 3\n\")"
                    "      (lldb-answer \"bt\" 3 \"(bred-lldb) # 2\nbt\n# 3\n\")"
                    "      (lldb-answer \"bt\" 3 \"(bred-lldb)bt\nerror: x\n(bred-lldb)# 3\r\n\"))");

        assert_eval(env,
                    "((breakpoint . 2) (step . 1) (exception . 1) (#f . 1) (exited . 7) #f)",
                    "(map lldb-parse-stop"
                    " '(\"* thread #2, queue = 'q', stop reason = breakpoint 1.1\n\" \"stop reason = step over\""
                    "   \"stop reason = EXC_BAD_ACCESS (code=1)\" \"stop reason = trace\""
                    "   \"Process 1 exited with status = 7 (0x00000007)\" \"Process 1 resuming\"))");
        assert_eval(env,
                    "((1 \"thread-1\") (2 \"worker\"))",
                    "(map (lambda (t) (list (field t 'id) (field t 'name)))"
                    "     (lldb-parse-threads \"Process 1 stopped\n* thread #1: tid = 0x1, 0x2 a`main, queue = 'q'\n"
                    "  thread #2: tid = 0x3, 0x4 a`f, name = 'worker', stop reason = signal SIGSTOP\n\"))");
        assert_eval(
            env,
            "((0 \"0x0000000100003f20\" \"step\" \"/tmp/my demo.c\" 18 5) (1 \"0x01\" \"start\" \"\" 0 0))",
            "(map (lambda (f) (map (lambda (k) (field f k)) '(id address func file line col)))"
            "     (lldb-parse-frames \"  * frame #0: 0x0000000100003f20 demo`step(x=3) at /tmp/my demo.c:18:5\n"
            "    frame #1: 0x01 dyld`start + 6992\n\"))");
        assert_eval(
            env,
            "((\"count\" \"int\" \"42\") (\"name\" \"const char *\" \"0x01 \"bred\"\") (\"p\" \"Point\" \"{...}\"))",
            "(map (lambda (v) (map (lambda (k) (field v k)) '(name type value)))"
            "     (lldb-parse-variables \"(int) count = 42\n(const char *) name = 0x01 \\\"bred\\\"\n"
            "(Point) p = {...}\n\"))");
        assert_eval(env,
                    "(\"{ x = 3 y = 4 }\" #f)",
                    "(list (field (lldb-parse-value \"(Point) $0 = {\n  x = 3\n  y = 4\n}\n\") 'value)"
                    "      (lldb-parse-value \"error: nope\n\"))");
        assert_eval(
            env,
            "(((name . \"x0\") (value . \"0x2a\")) ((name . \"sp\") (value . \"0x01  a`x\")))",
            "(lldb-parse-registers \"General Purpose Registers:\n        x0 = 0x2a\n        sp = 0x01  a`x\n\")");
        assert_eval(env,
                    "((address . \"0x100004000\") (bytes . \"414243de\"))",
                    "(lldb-parse-memory \"0x100004000: 0x41 0x42\n0x100004002: 43 de\n\")");
        assert_eval(env,
                    "((\"0x10\" \"nop\") (\"0x14\" \"b 0x20 ; <+8>\"))",
                    "(map (lambda (i) (list (field i 'address) (field i 'text)))"
                    "     (lldb-parse-instructions \"a`f:\n->  0x10 <+0>: nop\n    0x14 <+4>: b 0x20 ; <+8>\n\"))");
    }
}

/* Prints what lldb does when it reads commands from a pipe. For a moment after a stop, the target gets them instead.
 */
static const char FAKE_LLDB[] =
    "#!/bin/sh\n"
    "LOG=\"$0.log\"\n"
    "echo \"argv $*\" >\"$LOG\"\n"
    "echo '(lldb) settings set prompt (bred-lldb) '\n"
    "stop() {\n"
    "  echo 'Process 1 stopped'; echo \"* thread #2, name = 'worker', stop reason = $1\"\n"
    "  echo 'Target 0: (a) stopped.'\n"
    "}\n"
    "lose() { read -r line; echo \"$line\"; }\n"
    "while read -r line; do\n"
    "  printf '(bred-lldb) %s\\n' \"$line\"\n"
    "  case \"$line\" in '#'*) continue ;; esac\n"
    "  echo \"$line\" >>\"$LOG\"\n"
    "  case \"$line\" in\n"
    "  'target create'*missing*) echo 'error: no such file' ;;\n"
    "  'breakpoint set'*' 14') echo 'Breakpoint 3: where = a`step + 4 at a.c:14:3, address = 0x1' ;;\n"
    "  'breakpoint set'*' 20') echo 'Breakpoint 4: where = a`step + 8 at a.c:20:3, address = 0x2' ;;\n"
    "  'breakpoint set'*) echo 'Breakpoint 5: no locations (pending).' ;;\n"
    "  'process launch'*) stop 'breakpoint 3.1'; echo \"Process 1 launched: '/src/a' (arm64)\"; lose ;;\n"
    "  'thread step-over') stop 'step over'; lose ;;\n"
    "  'thread step-out') echo 'error: cannot step out' ;;\n"
    "  'thread step-in') exit 5 ;;\n"
    "  'process continue') echo 'Process 1 resuming'\n"
    "     echo 'no newlineProcess 1 exited with status = 7 (0x00000007) ' ;;\n"
    "  'thread list') echo 'Process 1 stopped'; echo '  thread #1: tid = 0x1, 0x2 a`main'\n"
    "     echo \"* thread #2: tid = 0x3, 0x4 a\\`step, name = 'worker', stop reason = x\" ;;\n"
    "  bt) echo '  * frame #0: 0xffffffff81000010 a`step(n=42) at /src/a.c:14:3'\n"
    "     echo '    frame #1: 0x0000000000000020 a`start + 4' ;;\n"
    "  'frame variable --depth 0') echo '(int) n = 42'; echo '(Point) p = {...}' ;;\n"
    "  'frame variable '*' p') echo '(Point) p = {'; echo '  (int) x = 1'; echo '  (Q) q = {...}'; echo '}' ;;\n"
    "  'expression -- n + 1') echo '(int) $0 = 43' ;;\n"
    "  expression*) echo 'error: No symbol' ;;\n"
    "  'print n') echo '(int) 42' ;;\n"
    "  'memory read'*) echo '0x1000: 0x41 0x42 0xef' ;;\n"
    "  'register read') echo 'General Purpose Registers:'; echo '  rax = 0x1'; echo '  rip = 0x3' ;;\n"
    "  disassemble*) echo 'a`step:'; echo '->  0xffffffff81000010 <+0>: nop'\n"
    "     echo '    0xffffffff81000011 <+1>: ret' ;;\n"
    "  quit) exit 0 ;;\n"
    "  esac\n"
    "done\n";

static void test_lldb_cli_session(void) {
    char log[BRED_PATH_CAP];
    SCOPED_ENV(env) {
        BredEditor*         ed  = &env->ed;
        BredDbgLaunchConfig cfg = fake_config(BRED_DBG_BACKEND_LLDB_CLI, FAKE_LLDB, "/src/a b", log, sizeof(log));
        snprintf(cfg.args, sizeof(cfg.args), "--fast 1");
        SUMMA_TEST_ASSERT(bred_dbg_add_breakpoint(ed, "/src/a.c", 14u, "s == \"x\"") != 0u);
        SUMMA_TEST_ASSERT(bred_dbg_add_breakpoint(ed, "/src/a.c", 99u, nullptr) != 0u);
        SUMMA_TEST_ASSERT(
            bred_dbg_set_breakpoint_enabled(ed, bred_dbg_add_breakpoint(ed, "/src/a.c", 20u, nullptr), false));
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        SUMMA_TEST_ASSERT_EQ_STR("", ed->dbg->last_error);
        SUMMA_TEST_ASSERT_EQ_STR("LLDB", ed->dbg->backend_label);
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_BACKEND_LLDB_CLI, ed->dbg->active_backend_kind);
        SUMMA_TEST_ASSERT(poll_until(ed, BRED_DBG_STOPPED));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOP_BREAKPOINT, ed->dbg->stop_reason);
        SUMMA_TEST_ASSERT(ed->dbg->bps[0].verified && !ed->dbg->bps[1].verified);
        SUMMA_TEST_ASSERT(file_contains(log,
                                        "target create \"/src/a b\"\nbreakpoint delete -f\n"
                                        "breakpoint set --file \"/src/a.c\" --line 14\n"
                                        "breakpoint modify -c \"s == \\\"x\\\"\" 3\n"
                                        "breakpoint set --file \"/src/a.c\" --line 99\n"
                                        "breakpoint set --file \"/src/a.c\" --line 20\nbreakpoint disable 4\n"
                                        "process launch -- --fast 1\n"));
        assert_fake_frames(ed);

        SUMMA_TEST_ASSERT_EQ(2u, ed->dbg->local_count);
        SUMMA_TEST_ASSERT_EQ(42, ed->dbg->locals[0].scalar.i64);
        BredDbgVar* const point = &ed->dbg->locals[1];
        SUMMA_TEST_ASSERT(bred_dbg_expand_var(ed, point));
        SUMMA_TEST_ASSERT_EQ(2u, point->child_count);
        SUMMA_TEST_ASSERT_EQ_STR("(p).x", point->children[0].eval_expr);
        SUMMA_TEST_ASSERT(point->children[1].has_children);

        assert_fake_inspection(env);
        assert_eval(env, "(\"0x3\" #f)", "(list (dbg/reg \"rip\") (dbg/reg \"nope\"))");
        assert_fake_run(env);
    }
}

static void test_lldb_cli_failures(void) {
    assert_fake_failures(BRED_DBG_BACKEND_LLDB_CLI, FAKE_LLDB, "failed to spawn lldb: /nonexistent/x");
}

/* ── Daybreak ────────────────────────────────────────────────────────────── */

/* Stands in for the Daybreak compiler: `emit -g --debug-map MAP ... -o OUT`. */
static const char FAKE_DAYBREAK[] =
    "#!/bin/sh\n"
    "echo \"daybreak $*\" >>\"${0%/*}/tools.log\"\n"
    "case \"$*\" in *broken.day*) echo 'broken.day:1: bad syntax' >&2; exit 1 ;; esac\n"
    "echo \"{\\\"modules\\\": [\\\"$DAY_MODULE\\\"], \\\"enums\\\": [{\\\"name\\\": \\\"Mode\\\", \\\"variants\\\":\n"
    "  [{\\\"name\\\": \\\"Idle\\\", \\\"c_name\\\": \\\"Mode_Idle\\\"},\n"
    "   {\\\"name\\\": \\\"Active\\\", \\\"c_name\\\": \\\"Mode_Active\\\"}]}]}\" >\"$4\"\n";

static const char FAKE_CC[] = "#!/bin/sh\n"
                              "echo \"cc $*\" >>\"${0%/*}/tools.log\"\n"
                              "while [ \"$1\" != -o ]; do shift; done\n"
                              "echo built >\"$2\"\n";

/* A target stopped in main.day whose values have to be looked up with further expressions. */
static const char DAY_ADAPTER[] =
    "(import (scheme base) (bred debug))\n"
    "(define day-program #f)\n"
    "(define day-stops 0)\n"
    "(define (var name type value) (list (cons 'name name) (cons 'expr name) (cons 'type type) (cons 'value value)))\n"
    "(define answers\n"
    "  '((\"((SummaString)(s))->value\" . \"0x10 \\\"a, \\\\\\\"b\\\\\\\"\\\"\") (\"((SummaString)(s))->length\" . "
    "\"6\")\n"
    "    (\"((SummaArray)(xs))->length\" . \"9\") (\"((SummaArray)(arr))->length\" . \"3\")\n"
    "    (\"((SummaArray)(none))->length\" . \"0\") (\"((SummaArray)(torn))->length\" . \"2\")))\n"
    "(define (day-eval frame expr)\n"
    "  (define (ends? tail)\n"
    "    (let ((n (string-length expr)) (m (string-length tail)))\n"
    "      (and (>= n m) (string=? tail (substring expr (- n m) n)))))\n"
    "  (define (element i) (string-append \"((const int64_t*)(((SummaArray)(xs))->elements))[\" (number->string i) "
    "\"]\"))\n"
    "  (cond ((assoc expr answers) => (lambda (hit) (list (cons 'value (cdr hit)))))\n"
    "        (else (let loop ((i 0))\n"
    "                (cond ((= i 9) \"no such value\")\n"
    "                      ((string=? expr (element i)) (list (cons 'value (number->string (* i i)))))\n"
    "                      (else (loop (+ i 1))))))))\n"
    "(dbg/register-adapter! \"day\" \"DAY\"\n"
    "  (lambda ()\n"
    "    (list (cons 'launch (lambda (config) (set! day-program (cdr (assq 'program config)))\n"
    "                          (dbg/notify-stopped! 'breakpoint) #t))\n"
    "          (cons 'stop (lambda () (set! day-stops (+ day-stops 1)) #t))\n"
    "          (cons 'stack (lambda (thread) '(((id . 1) (func . \"main\") (file . \"/x/main.day\") (line . 2)))))\n"
    "          (cons 'eval day-eval)\n"
    "          (cons 'locals (lambda (frame)\n"
    "            (list (var \"_db_1\" \"int\" \"1\") (var \"mode\" \"const Mode\" \"0x1\") (var \"s\" \"SummaString\" "
    "\"0x20\")\n"
    "                  (var \"nil\" \"SummaString\" \"0x0\") (var \"xs\" \"DbIntList\" \"0x30\") (var \"none\" "
    "\"DbIntList\" \"0x30\")\n"
    "                  (var \"torn\" \"DbIntList\" \"0x30\") (var \"arr\" \"SummaArray\" \"0x40\")\n"
    "                  (var \"flat\" \"SummaArray\" \"{elements = 0x1, length = 4}\")\n"
    "                  (var \"n\" \"int\" \"7\"))))))) \n";

static size_t count_builds(const char* dir_path) {
    DIR* const dir   = opendir(dir_path);
    size_t     count = 0u;
    for (const struct dirent* ent = dir ? readdir(dir) : nullptr; ent; ent = readdir(dir))
        count += strncmp(ent->d_name, "bred_db_", strlen("bred_db_")) == 0;
    if (dir)
        closedir(dir);
    return count;
}

/* A project with what a build needs, and a fake toolchain in its bin/ that comes first in PATH. */
static void make_day_project(DbgEnvPtr env, const char* dir) {
    static const struct {
        const char* path;
        const char* text;
        mode_t      mode;
    } FILES[] = {
        {"daybreak/include/daybreak/db_runtime.h", "", 0644},
        {"include/summa/array/array.h", "", 0644},
        {"app/src/main.day", "", 0644},
        {"app/src/broken.day", "", 0644},
        {"bin/daybreak-under-test", FAKE_DAYBREAK, 0755},
        {"bin/cc", FAKE_CC, 0755},
        {"day.scm", DAY_ADAPTER, 0644},
    };
    for (size_t i = 0; i < sizeof(FILES) / sizeof(FILES[0]); ++i) {
        char path[BRED_PATH_CAP];
        char expr[BRED_PATH_CAP + 64u];
        snprintf(path, sizeof(path), "%.300s/%s", dir, FILES[i].path);
        snprintf(expr, sizeof(expr), "(bred/make-directory! \"%.*s\")", (int)(strrchr(path, '/') - path), path);
        assert_eval(env, "#t", expr);
        write_file(path, FILES[i].text, FILES[i].mode);
    }
}

static const char* shown_local(const BredDbgState* dbg, const char* name) {
    for (size_t i = 0; i < dbg->local_count; ++i) {
        if (strcmp(dbg->locals[i].name, name) == 0)
            return dbg->locals[i].display_val;
    }
    return "<missing>";
}

static void test_daybreak_builds_and_debugs_source(void) {
    char              dir[BRED_PATH_CAP], path[BRED_PATH_CAP], log[BRED_PATH_CAP], expr[BRED_PATH_CAP + 64u];
    char              out[256]  = {0};
    const char* const old_path  = getenv("PATH");
    char* const       saved     = strdup(old_path ? old_path : "/usr/bin:/bin");
    const char* const old_tmp   = getenv("TEST_TMPDIR");
    char* const       saved_tmp = old_tmp ? strdup(old_tmp) : nullptr;
    tmp_path(dir, sizeof(dir), "day_project");
    snprintf(log, sizeof(log), "%.300s/bin/tools.log", dir);
    SCOPED_ENV(env) {
        BredEditor* ed = &env->ed;
        make_day_project(env, dir);
        char search[8192];
        snprintf(search, sizeof(search), "%.300s/bin:%s", dir, saved);
        (void)setenv("PATH", search, 1);
        snprintf(path, sizeof(path), "%.300s/bin/daybreak-under-test", dir);
        (void)setenv("BRED_DAYBREAK_EXE", path, 1);
        (void)setenv("TEST_TMPDIR", dir, 1);
        (void)setenv("DAY_MODULE", "/built/elsewhere/main.day", 1);
        snprintf(expr, sizeof(expr), "(bred/load-file \"%.300s/day.scm\")", dir);
        SUMMA_TEST_ASSERT(bred_editor_eval_cstr(ed, expr, out, sizeof(out)));

        BredDbgLaunchConfig cfg = {0};
        bred_dbg_config_set_backend(&cfg, "day");
        snprintf(cfg.program, sizeof(cfg.program), "%.300s/app/src/main.day", dir);
        snprintf(cfg.daybreak_include_dir, sizeof(cfg.daybreak_include_dir), "/extra");
        SUMMA_TEST_ASSERT(bred_dbg_add_breakpoint(ed, cfg.program, 2u, nullptr) != 0u);
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        SUMMA_TEST_ASSERT_EQ_STR("", ed->dbg->last_error);
        SUMMA_TEST_ASSERT_EQ_STR("DAY", ed->dbg->backend_label);
        SUMMA_TEST_ASSERT_EQ(1u, count_builds(dir));

        /* The compiler, then cc on what it wrote, then the debugger on that. */
        snprintf(expr,
                 sizeof(expr),
                 " -I %.200s/app/src -I %.200s/app -I /extra %.200s/app/src/main.day -o ",
                 dir,
                 dir,
                 dir);
        SUMMA_TEST_ASSERT(file_contains(log, "daybreak emit -g --debug-map "));
        SUMMA_TEST_ASSERT(file_contains(log, expr));
        SUMMA_TEST_ASSERT(file_contains(log, "cc -std=c2x -g -O0 -I"));
        assert_eval(env, "#t", "(begin (import (scheme file)) (file-exists? day-program))");

        /* The breakpoint goes by the only module with the same name. */
        SUMMA_TEST_ASSERT_EQ_STR("/built/elsewhere/main.day", ed->dbg->bps[0].remote_file);

        SUMMA_TEST_ASSERT_EQ(9u, ed->dbg->local_count);
        SUMMA_TEST_ASSERT_EQ_STR("Mode.Active", shown_local(ed->dbg, "mode"));
        SUMMA_TEST_ASSERT_EQ_STR("\"a, \\\"b\\\"\" (len=6)", shown_local(ed->dbg, "s"));
        SUMMA_TEST_ASSERT_EQ_STR("<null>", shown_local(ed->dbg, "nil"));
        SUMMA_TEST_ASSERT_EQ_STR("[0, 1, 4, 9, 16, 25, 36, 49, ...]", shown_local(ed->dbg, "xs"));
        SUMMA_TEST_ASSERT_EQ_STR("DbIntList[len=0]", shown_local(ed->dbg, "none"));
        SUMMA_TEST_ASSERT_EQ_STR("DbIntList[len=2]", shown_local(ed->dbg, "torn"));
        SUMMA_TEST_ASSERT_EQ_STR("SummaArray[len=3]", shown_local(ed->dbg, "arr"));
        SUMMA_TEST_ASSERT_EQ_STR("SummaArray[len=4]", shown_local(ed->dbg, "flat"));
        SUMMA_TEST_ASSERT_EQ_STR("7", shown_local(ed->dbg, "n"));

        assert_eval(env, "#t", "(dbg/stop!)");
        SUMMA_TEST_ASSERT_EQ(0u, count_builds(dir));

        /* A failed build says why, reaches no debugger, and leaves nothing behind. */
        snprintf(cfg.program, sizeof(cfg.program), "%.300s/app/src/broken.day", dir);
        SUMMA_TEST_ASSERT(!bred_dbg_launch(ed, &cfg));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_ERROR, ed->dbg->state);
        SUMMA_TEST_ASSERT(strstr(ed->dbg->last_error, "daybreak emit failed: broken.day:1: bad syntax") != nullptr);
        SUMMA_TEST_ASSERT_EQ(0u, count_builds(dir));

        /* Closing the editor removes the build of a session that is still open. */
        snprintf(cfg.program, sizeof(cfg.program), "%.300s/app/src/main.day", dir);
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        SUMMA_TEST_ASSERT_EQ(1u, count_builds(dir));
    }
    SUMMA_TEST_ASSERT_EQ(0u, count_builds(dir));
    (void)setenv("PATH", saved, 1);
    (void)unsetenv("BRED_DAYBREAK_EXE");
    if (saved_tmp)
        (void)setenv("TEST_TMPDIR", saved_tmp, 1);
    else
        (void)unsetenv("TEST_TMPDIR");
    free(saved);
    free(saved_tmp);
}

/* Programs without a map do not load the library, and "daybreak" is no backend of its own. */
static void test_daybreak_stays_out_of_other_sessions(void) {
    char path[BRED_PATH_CAP];
    SCOPED_ENV(env) {
        BredEditor*         ed  = &env->ed;
        BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_MOCK};
        snprintf(cfg.program, sizeof(cfg.program), "/x/prog");
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        assert_eval(env, "(#f #f)", "(list (dbg/daybreak-active?) (dbg/daybreak-enum-name \"Mode\" 1))");
        SUMMA_TEST_ASSERT(ed->dbg->daybreak == nullptr);
        bred_dbg_config_set_backend(&cfg, "daybreak");
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_BACKEND_AUTO, cfg.backend);

        /* A map next to the program is found by itself; one that was asked for must load. */
        cfg.backend = BRED_DBG_BACKEND_MOCK;
        tmp_path(cfg.program, sizeof(cfg.program), "mapped");
        snprintf(path, sizeof(path), "%.400s.daymap.json", cfg.program);
        write_file(path, "{\"modules\": [\"/x/main.day\"]}", 0644);
        SUMMA_TEST_ASSERT(bred_dbg_launch(ed, &cfg));
        assert_eval(env, "#t", "(dbg/daybreak-active?)");
        snprintf(cfg.daybreak_map, sizeof(cfg.daybreak_map), "/nonexistent.json");
        SUMMA_TEST_ASSERT(!bred_dbg_launch(ed, &cfg));
        SUMMA_TEST_ASSERT_EQ_STR("failed to load daymap: /nonexistent.json", ed->dbg->last_error);
    }
}

static void test_backend_auto_select(void) {
    char               exe[BRED_PATH_CAP] = {0};
    BredDbgBackendKind k                  = bred_dbg_select_backend(BRED_DBG_BACKEND_AUTO, exe, sizeof(exe));
#if defined(__APPLE__)
    SUMMA_TEST_ASSERT(k == BRED_DBG_BACKEND_DAP || k == BRED_DBG_BACKEND_LLDB_CLI);
    SUMMA_TEST_ASSERT(exe[0] != '\0');
#else
    (void)k;
#endif
}

int main(int argc, char** argv) {
    summa_test_begin("bred_dbg_backends", argc, argv);
    SUMMA_TEST_RUN(test_gdb_mi_parser_transcript);
    SUMMA_TEST_RUN(test_gdb_mi_session);
    SUMMA_TEST_RUN(test_gdb_mi_failures);
    SUMMA_TEST_RUN(test_adapter_registered_from_scheme_file);
    SUMMA_TEST_RUN(test_dap_framing);
    SUMMA_TEST_RUN(test_dap_session);
    SUMMA_TEST_RUN(test_dap_failures);
    SUMMA_TEST_RUN(test_lldb_cli_parsers);
    SUMMA_TEST_RUN(test_lldb_cli_session);
    SUMMA_TEST_RUN(test_lldb_cli_failures);
    SUMMA_TEST_RUN(test_daybreak_builds_and_debugs_source);
    SUMMA_TEST_RUN(test_daybreak_stays_out_of_other_sessions);
    SUMMA_TEST_RUN(test_backend_auto_select);
    return summa_test_end();
}
