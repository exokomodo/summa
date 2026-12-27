#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L
#define SUMMA_TEST_IMPLEMENTATION
#include <bred/bred_dbg_backends.h>
#include <bred/bred_dbg_backends.h> /* verify include guard */
#include <bred/bred_editor.h>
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

typedef char* BredOwnedStr;
static void   free_str(BredOwnedStr s) {
    free(s);
}
#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(BredOwnedStr, var, init, free_str)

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
            "(import (bred debug-gdb-mi)) (define (mi s) (mi-parse-line s))"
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

/* Answers what the adapter sends and records it in $LOG. It runs to a breakpoint, steps once, then exits. */
static const char FAKE_GDB[] =
    "#!/bin/sh\n"
    "LOG='%s'\n"
    "echo \"argv $*\" >\"$LOG\"\n"
    "echo '=thread-group-added,id=\"i1\"'\n"
    "echo '(gdb) '\n"
    "echo 'gdb warning' >&2\n"
    "while read -r line; do\n"
    "  t=\"${line%%%%[!0-9]*}\"; c=\"${line#\"$t\"}\"\n"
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

static BredDbgLaunchConfig fake_gdb_config(const char* program, char* log, size_t log_cap) {
    BredDbgLaunchConfig cfg = {.backend = BRED_DBG_BACKEND_GDB_MI};
    char                script[sizeof(FAKE_GDB) + BRED_PATH_CAP];
    tmp_path(log, log_cap, "gdb.log");
    tmp_path(cfg.backend_exe, sizeof(cfg.backend_exe), "fake-gdb");
    snprintf(script, sizeof(script), FAKE_GDB, log);
    write_file(cfg.backend_exe, script, 0755);
    snprintf(cfg.program, sizeof(cfg.program), "%s", program);
    return cfg;
}

static void test_gdb_mi_session(void) {
    char log[BRED_PATH_CAP];
    SCOPED_ENV(env) {
        BredEditor*         ed  = &env->ed;
        BredDbgLaunchConfig cfg = fake_gdb_config("/src/a \"b\"", log, sizeof(log));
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
        BredDbgLaunchConfig cfg = fake_gdb_config("/missing", log, sizeof(log));
        SUMMA_TEST_ASSERT(!bred_dbg_launch(ed, &cfg));
        SUMMA_TEST_ASSERT_EQ(BRED_DBG_ERROR, ed->dbg->state);
        SUMMA_TEST_ASSERT_EQ_STR("no such file", ed->dbg->last_error);

        /* gdb itself going away ends the session, also in the middle of a command. */
        cfg = fake_gdb_config("/src/a", log, sizeof(log));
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
        cfg = fake_gdb_config("/src/a", log, sizeof(log));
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
        SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(ed, "(dbg/register-adapter! \"dap\" \"X\" list)", out, sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, "already names") != nullptr);
        SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(ed, "(dbg/register-adapter! \"x\" \"X\" 5)", out, sizeof(out)));
    }
}

static void test_dap_framing_and_stop_reasons(void) {
    char        buf[256];
    const char* body =
        "{\"type\":\"event\",\"event\":\"stopped\",\"body\":{\"reason\":\"breakpoint\",\"threadId\":1}}";
    snprintf(buf, sizeof(buf), "Content-Length: %zu\r\n\r\n%s", strlen(body), body);
    size_t blen = strlen(buf);
    char*  json = nullptr;
    size_t jlen = 0;
    SUMMA_TEST_ASSERT(bred_dap_extract_frame(buf, &blen, &json, &jlen));
    SCOPED_STR(owned, json) {
        SUMMA_TEST_ASSERT_EQ(strlen(body), jlen);
        SUMMA_TEST_ASSERT_EQ_STR(body, owned);
        SUMMA_TEST_ASSERT_EQ(0u, blen);
    }

    /* Partial frame waits cleanly */
    snprintf(buf, sizeof(buf), "Content-Length: 50\r\n\r\n{\"short\":true}");
    blen = strlen(buf);
    SUMMA_TEST_ASSERT(!bred_dap_extract_frame(buf, &blen, &json, &jlen));
    SUMMA_TEST_ASSERT(json == nullptr);

    BredDbgStopReason sr = BRED_DBG_STOP_NONE;
    SUMMA_TEST_ASSERT(bred_dap_parse_stop_reason("breakpoint", &sr));
    SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOP_BREAKPOINT, sr);
    SUMMA_TEST_ASSERT(bred_dap_parse_stop_reason("step", &sr));
    SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOP_STEP, sr);
}

static void test_lldb_cli_parsers(void) {
    const char*    threads_txt = "* thread #1, queue = 'com.apple.main-thread', stop reason = breakpoint 1.1\n"
                                 "  thread #2, name = 'worker', stop reason = signal SIGSTOP\n";
    BredDbgThread* th          = nullptr;
    size_t         tc          = 0;
    SUMMA_TEST_ASSERT(bred_lldb_parse_threads(threads_txt, &th, &tc));
    SUMMA_TEST_ASSERT_EQ(2u, tc);
    SUMMA_TEST_ASSERT_EQ(1, th[0].id);
    SUMMA_TEST_ASSERT_EQ(BRED_DBG_STOP_BREAKPOINT, th[0].stop_reason);
    SUMMA_TEST_ASSERT_EQ_STR("worker", th[1].name);
    free(th);

    const char*   bt_txt = "  * frame #0: 0x0000000100003f20 demo`step(x=3) at /tmp/demo.c:18:5\n"
                           "    frame #1: 0x0000000100003fa0 demo`main at /tmp/demo.c:30:9\n";
    BredDbgFrame* fr     = nullptr;
    size_t        fc     = 0;
    SUMMA_TEST_ASSERT(bred_lldb_parse_frames(bt_txt, &fr, &fc));
    SUMMA_TEST_ASSERT_EQ(2u, fc);
    SUMMA_TEST_ASSERT_EQ_STR("step", fr[0].func);
    SUMMA_TEST_ASSERT_EQ_STR("/tmp/demo.c", fr[0].raw_file);
    SUMMA_TEST_ASSERT_EQ(18u, fr[0].line);
    SUMMA_TEST_ASSERT_EQ(5u, fr[0].col);
    SUMMA_TEST_ASSERT_EQ_STR("main", fr[1].func);
    free(fr);

    const char* vars_txt = "(int) count = 42\n"
                           "(double) speed = 3.5\n"
                           "(const char *) name = \"bred\"\n";
    BredDbgVar* vs       = nullptr;
    size_t      vc       = 0;
    SUMMA_TEST_ASSERT(bred_lldb_parse_vars(vars_txt, &vs, &vc));
    SUMMA_TEST_ASSERT_EQ(3u, vc);
    SUMMA_TEST_ASSERT_EQ_STR("count", vs[0].name);
    SUMMA_TEST_ASSERT_EQ(BRED_DBG_VAL_INT, vs[0].val_kind);
    SUMMA_TEST_ASSERT_EQ(42, vs[0].scalar.i64);
    SUMMA_TEST_ASSERT_EQ_STR("speed", vs[1].name);
    SUMMA_TEST_ASSERT_EQ(BRED_DBG_VAL_FLOAT, vs[1].val_kind);
    bred_dbg_vars_free(vs, vc);

    const char*      regs_txt = "  x0 = 0x000000000000002a\n  sp = 0x000000016fdfe800\n";
    BredDbgRegister* rs       = nullptr;
    size_t           rc       = 0;
    SUMMA_TEST_ASSERT(bred_lldb_parse_registers(regs_txt, &rs, &rc));
    SUMMA_TEST_ASSERT_EQ(2u, rc);
    SUMMA_TEST_ASSERT_EQ_STR("x0", rs[0].name);
    free(rs);

    const char* mem_txt = "0x100004000: 41 42 43 44 de ad be ef\n";
    uint8_t*    bytes   = nullptr;
    size_t      blen    = 0;
    uint64_t    base    = 0;
    SUMMA_TEST_ASSERT(bred_lldb_parse_memory(mem_txt, &bytes, &blen, &base));
    SUMMA_TEST_ASSERT_EQ(0x100004000ULL, base);
    SUMMA_TEST_ASSERT_EQ(8u, blen);
    SUMMA_TEST_ASSERT_EQ(0x41u, bytes[0]);
    SUMMA_TEST_ASSERT_EQ(0xefu, bytes[7]);
    free(bytes);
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
    SUMMA_TEST_RUN(test_dap_framing_and_stop_reasons);
    SUMMA_TEST_RUN(test_lldb_cli_parsers);
    SUMMA_TEST_RUN(test_backend_auto_select);
    return summa_test_end();
}
