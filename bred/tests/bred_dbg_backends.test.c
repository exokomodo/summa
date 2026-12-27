#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L
#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <dirent.h>

#include "bred_dbg_testing.h"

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

/* Launches `program` with `script` in place of the debugger, which writes to `log`. */
static bool
fake_launch(DbgEnvPtr env, const char* backend, const char* script, const char* program, const char* args, char* log) {
    char exe[BRED_PATH_CAP];
    dbg_tmp_path(exe, sizeof(exe), "fake-debugger");
    dbg_tmp_path(log, BRED_PATH_CAP, "fake-debugger.log");
    dbg_write_file(exe, script, 0755);
    dbg_define(env, "exe", exe);
    dbg_define(env, "program", program);
    dbg_define(env, "args", args);
    dbg_define(env, "backend", backend);
    char out[256];
    SUMMA_TEST_ASSERT(
        dbg_eval(env, "(launch-config! (cons (cons 'args args) (config program backend exe)))", out, sizeof(out)));
    return strcmp(out, "#t") == 0;
}

static void test_gdb_mi_session(void) {
    char log[BRED_PATH_CAP];
    SCOPED_ENV(env) {
        assert_true(env, "(set-breakpoint-condition! (add-breakpoint! \"/src/a.c\" 14) \"n > 1\" #f)");
        assert_true(env, "(enable-breakpoint! (add-breakpoint! \"/src/a.c\" 20) #f)");
        SUMMA_TEST_ASSERT(fake_launch(env, "gdb-mi", FAKE_GDB, "/src/a \"b\"", "--fast 1", log));
        assert_eval(env, "(\"\" \"GDB\")", "(list (dbg/last-error) (backend-label))");
        SUMMA_TEST_ASSERT(dbg_poll_until(env, "stopped"));
        assert_eval(env, "(breakpoint #t #t)", "(cons (stop-reason) (map breakpoint-verified? (breakpoint-list)))");
        SUMMA_TEST_ASSERT(file_contains(log, "argv --nx --quiet --interpreter=mi3\n"));
        SUMMA_TEST_ASSERT(file_contains(log,
                                        "-file-exec-and-symbols \"/src/a \\\"b\\\"\"\n-exec-arguments --fast 1\n"
                                        "-break-delete\n-break-insert /src/a.c:14\n-break-condition 3 n > 1\n"
                                        "-break-insert -d /src/a.c:20\n-exec-run\n"));

        assert_eval(env,
                    "(2 (1 \"main\") (2 \"thread\"))",
                    "(cons (active-thread) (map (lambda (t) (list (field t 'id) (field t 'name))) (dbg/threads)))");
        assert_eval(env, "(\"step\" \"??\")", "(map frame-func (frame-list))");
        assert_eval(env,
                    "(\"/src/a.c\" 14 #t)",
                    "(list (frame-raw-file (top)) (frame-line (top)) (= (frame-address (top)) #xffffffff81000010))");
        assert_eval(env, "((n p) int 42)", "(list (names) (var-kind (local 'n)) (var-scalar (local 'n)))");

        assert_eval(
            env,
            "((0 2 #f) \"(p).x\" 1 #t 3)",
            "(begin (toggle-var! (local 'p))"
            "  (let ((x (child (local 'p) 0)) (q (child (local 'p) 1)))"
            "    (list (page (local 'p)) (var-expr x) (var-scalar x) (and (var-expandable? q) #t) (var-total q))))");

        assert_eval(env, "\"43\"", "(dbg/eval \"n + 1\")");
        assert_eval_fails(env, "No symbol", "(dbg/eval \"\\\"q\\\"\")");
        SUMMA_TEST_ASSERT(file_contains(log, "-data-evaluate-expression \"\\\"q\\\"\"\n"));
        /* A watch gets the type and the children, or just the value of what is no variable. */
        assert_eval(
            env,
            "(\"Point\" 2 43)",
            "(begin (add-watch! \"p\" #f) (add-watch! \"n + 1\" #f)"
            "  (list (watch-type (watch 0)) (var-total (watch-var (watch 0))) (var-scalar (watch-var (watch 1)))))");
        assert_eval(env, "#u8(65 66 239)", "(dbg/mem \"&n\" 3)");
        assert_eval(env, "4096", "(memory-address)");
        assert_eval(env, "(\"0x3\" #f 2)", "(list (dbg/reg \"rip\") (dbg/reg \"nope\") (length (register-list)))");
        assert_eval(env, "(\"nop\" \"ret\")", "(begin (show-tab! 'disassembly) (map cdr (disassembly)))");
        SUMMA_TEST_ASSERT(file_contains(log, "-data-disassemble -s 0xffffffff81000010 -e 0xffffffff81000050 -- 0\n"));
        assert_true(env, "(send-console! \"p \\\"x\\\"\")");
        SUMMA_TEST_ASSERT(file_contains(log, "-interpreter-exec console \"p \\\"x\\\"\"\n"));

        assert_moves(env, "(dbg/step-over!)", "stopped");
        assert_eval(env, "step", "(stop-reason)");
        assert_moves(env, "(dbg/continue!)", "exited");
        assert_eval(env, "(7 ())", "(list (exit-code) (frame-list))");
        assert_true(env, "(dbg/stop!)");
        assert_eval(env, "\"idle\"", "(dbg/state)");
    }
}

static void test_gdb_mi_failures(void) {
    char log[BRED_PATH_CAP];
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(!fake_launch(env, "gdb-mi", FAKE_GDB, "/missing", "", log));
        assert_eval(env, "(\"error\" \"no such file\")", "(list (dbg/state) (dbg/last-error))");

        /* gdb itself going away ends the session, also in the middle of a command. */
        SUMMA_TEST_ASSERT(fake_launch(env, "gdb-mi", FAKE_GDB, "/src/a", "", log));
        SUMMA_TEST_ASSERT(dbg_poll_until(env, "stopped"));
        assert_eval(env,
                    "(#f \"exited\" 5 #f)",
                    "(let ((ok (dbg/step-into!))) (list ok (dbg/state) (exit-code) (dbg/step-into!)))");

        assert_eval(env, "#f", "(launch-config! (config \"/src/a\" \"gdb-mi\" \"/nonexistent/gdb\"))");
        assert_eval(env, "\"failed to spawn gdb: /nonexistent/gdb\"", "(dbg/last-error)");

        /* Left running: closing the editor must end it. */
        SUMMA_TEST_ASSERT(fake_launch(env, "gdb-mi", FAKE_GDB, "/src/a", "", log));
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
    dbg_tmp_path(path, sizeof(path), "toy.scm");
    dbg_write_file(path, TOY_ADAPTER, 0644);
    SCOPED_ENV(env) {
        /* A target may name an adapter before the file that registers it is loaded. */
        assert_true(env, "(dbg/define-target! \"t\" \"prog\" \"\" \"toy\")");
        dbg_define(env, "path", path);
        assert_eval(env, "ok", "(begin (bred/load-file path) 'ok)");

        assert_true(env, "(launch-line! \"t\")");
        assert_eval(env, "(\"TOY\" entry 9)", "(list (backend-label) (stop-reason) (active-thread))");
        assert_eval(env, "\"toy-main\"", "(cdr (assq 'func (car (dbg/stack))))");
        assert_eval(env, "((n . 5))", "(dbg/locals)");
        assert_eval(env, "(#t 2)", "(let ((ok (dbg/step-over!))) (list ok (cdr (assq 'line (car (dbg/stack))))))");
        assert_eval(env, "\"5\"", "(dbg/eval \"n\")");
        assert_eval_fails(env, "toy error", "(dbg/eval \"m\")");
        /* Operations it does not have fail without disturbing the session. */
        assert_eval(env, "(#f #u8() \"stopped\")", "(list (dbg/step-out!) (dbg/mem \"0\") (dbg/state))");

        /* A handler that raises on every poll ends the session instead of repeating the error each frame. */
        assert_eval(
            env,
            "ok",
            "(begin (set! toy-poll (lambda () (toy-note 'poll) (error \"toy broke\"))) (set! toy-log '()) 'ok)");
        assert_eval(env,
                    "(\"error\" (poll) #t)",
                    "(begin (poll!) (poll!) (list (dbg/state) toy-log (has? (dbg/last-error) \"toy broke\")))");

        assert_eval(
            env, "(#f \"toy says no\")", "(let ((ok (dbg/launch! \"bad\" \"\" \"toy\"))) (list ok (dbg/last-error)))");
        assert_eval_fails(env, "already names", "(dbg/register-adapter! \"mock\" \"X\" list)");
        assert_eval_fails(env, "expects", "(dbg/register-adapter! \"x\" \"X\" 5)");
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
static void assert_fake_frames(DbgEnvPtr env) {
    assert_eval(env,
                "(2 (1 2) \"worker\")",
                "(list (active-thread) (map (lambda (t) (field t 'id)) (dbg/threads))"
                "      (field (cadr (dbg/threads)) 'name))");
    assert_eval(env,
                "((\"step\" \"/src/a.c\") (\"start\" \"\"))",
                "(map (lambda (f) (list (frame-func f) (frame-raw-file f))) (frame-list))");
    assert_eval(
        env, "(14 3 #t)", "(list (frame-line (top)) (frame-col (top)) (= (frame-address (top)) #xffffffff81000010))");
}

/* What both fakes answer about memory and code. */
static void assert_fake_inspection(DbgEnvPtr env) {
    assert_eval(env, "\"43\"", "(dbg/eval \"n + 1\")");
    assert_eval_fails(env, "No symbol", "(dbg/eval \"nope\")");
    assert_eval(env, "#u8(65 66 239)", "(dbg/mem \"&n\" 3)");
    assert_eval(env, "4096", "(memory-address)");
    assert_eval(env,
                "((#t . \"nop\") (#f . \"ret\"))",
                "(begin (show-tab! 'disassembly)"
                "       (map (lambda (l) (cons (= (car l) (frame-address (top))) (cdr l))) (disassembly)))");
    assert_true(env, "(send-console! \"print n\")");
}

/* Both fakes step once, then exit with status 7. */
static void assert_fake_run(DbgEnvPtr env) {
    assert_moves(env, "(dbg/step-over!)", "stopped");
    assert_eval(env, "step", "(stop-reason)");
    assert_eval(env, "(#f \"stopped\")", "(let ((ok (dbg/step-out!))) (list ok (dbg/state)))");
    assert_moves(env, "(dbg/continue!)", "exited");
    assert_eval(env, "7", "(exit-code)");
    assert_true(env, "(dbg/stop!)");
    assert_eval(env, "\"idle\"", "(dbg/state)");
}

/* A program that is missing, a debugger that dies or does not exist, and closing the editor on a live session. */
static void assert_fake_failures(const char* backend, const char* script, const char* spawn_error) {
    char log[BRED_PATH_CAP];
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(!fake_launch(env, backend, script, "/missing", "", log));
        assert_eval(env, "(\"error\" #t)", "(list (dbg/state) (has? (dbg/last-error) \"no such file\"))");

        SUMMA_TEST_ASSERT(fake_launch(env, backend, script, "/src/a", "", log));
        SUMMA_TEST_ASSERT(dbg_poll_until(env, "stopped"));
        assert_eval(env, "(#f \"exited\" 5)", "(let ((ok (dbg/step-into!))) (list ok (dbg/state) (exit-code)))");

        assert_eval(env, "#f", "(launch-config! (config \"/src/a\" backend \"/nonexistent/x\"))");
        char out[256];
        SUMMA_TEST_ASSERT(dbg_eval(env, "(string->symbol (dbg/last-error))", out, sizeof(out)));
        SUMMA_TEST_ASSERT(strstr(out, spawn_error) != nullptr);

        SUMMA_TEST_ASSERT(fake_launch(env, backend, script, "/src/a", "", log));
    }
}

static void test_dap_session(void) {
    char log[BRED_PATH_CAP];
    char real[BRED_PATH_CAP];
    char alias[BRED_PATH_CAP];
    dbg_tmp_path(real, sizeof(real), "real.c");
    dbg_tmp_path(alias, sizeof(alias), "alias.c");
    dbg_write_file(real, "", 0644);
    SUMMA_TEST_ASSERT_EQ(0, symlink(real, alias));
    SCOPED_ENV(env) {
        /* The adapter knows the file only by its other name, and cannot place the second breakpoint. */
        dbg_define(env, "alias", alias);
        assert_true(env, "(set-breakpoint-condition! (add-breakpoint! alias 14) \"n > 1\" #f)");
        assert_true(env, "(dbg/toggle-breakpoint! alias 99)");
        assert_true(env, "(enable-breakpoint! (add-breakpoint! alias 20) #f)");
        SUMMA_TEST_ASSERT(fake_launch(env, "dap", FAKE_DAP, "/src/a", "--fast  1", log));
        assert_eval(env, "(\"\" \"LLDB\")", "(list (dbg/last-error) (backend-label))");
        SUMMA_TEST_ASSERT(dbg_poll_until(env, "stopped"));
        assert_eval(env,
                    "(breakpoint #t #f)",
                    "(list (stop-reason) (breakpoint-verified? (bp 0)) (breakpoint-verified? (bp 1)))");
        SUMMA_TEST_ASSERT(file_contains(log, "\"args\":[\"--fast\",\"1\"]"));
        SUMMA_TEST_ASSERT(file_contains(log, "[{\"line\":14,\"condition\":\"n > 1\"},{\"line\":99}]"));
        assert_fake_frames(env);

        assert_eval(env, "((n p a) 42)", "(list (names) (var-scalar (local 'n)))");
        assert_eval(
            env,
            "((\"(p).x\" #f) (\"p.q\" #t))",
            "(begin (toggle-var! (local 'p))"
            "  (map (lambda (v) (list (var-expr v) (and (var-expandable? v) #t))) (var-children (local 'p))))");
        assert_eval(env,
                    "(40 #t \"(a)[32]\")",
                    "(begin (toggle-var! (local 'a))"
                    "  (let ((more (and (var-more? (local 'a)) #t)))"
                    "    (turn-page! (local 'a) 1)"
                    "    (list (var-total (local 'a)) more (var-expr (child (local 'a) 0)))))");

        assert_fake_inspection(env);
        assert_fake_run(env);
        assert_eval(env, "#f", "(breakpoint-verified? (bp 0))");
    }
    SCOPED_ENV(env) {
        /* gdb is told which protocol to speak. */
        char exe[BRED_PATH_CAP];
        dbg_tmp_path(exe, sizeof(exe), "fake-gdb");
        dbg_tmp_path(log, sizeof(log), "fake-gdb.log");
        dbg_write_file(exe, FAKE_DAP, 0755);
        dbg_define(env, "exe", exe);
        assert_true(env, "(launch-config! (config \"/src/a\" \"dap\" exe))");
        assert_eval(env, "\"GDB-DAP\"", "(backend-label)");
        SUMMA_TEST_ASSERT(file_contains(log, "argv -i dap\n"));
    }
    (void)unlink(alias);
    (void)unlink(real);
}

static void test_dap_failures(void) {
    assert_fake_failures("dap", FAKE_DAP, "failed to spawn dap adapter: /nonexistent/x");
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
        assert_true(env, "(set-breakpoint-condition! (add-breakpoint! \"/src/a.c\" 14) \"s == \\\"x\\\"\" #f)");
        assert_true(env, "(dbg/toggle-breakpoint! \"/src/a.c\" 99)");
        assert_true(env, "(enable-breakpoint! (add-breakpoint! \"/src/a.c\" 20) #f)");
        SUMMA_TEST_ASSERT(fake_launch(env, "lldb-cli", FAKE_LLDB, "/src/a b", "--fast 1", log));
        assert_eval(env, "(\"\" \"LLDB\")", "(list (dbg/last-error) (backend-label))");
        SUMMA_TEST_ASSERT(dbg_poll_until(env, "stopped"));
        assert_eval(env,
                    "(breakpoint #t #f)",
                    "(list (stop-reason) (breakpoint-verified? (bp 0)) (breakpoint-verified? (bp 1)))");
        SUMMA_TEST_ASSERT(file_contains(log,
                                        "target create \"/src/a b\"\nbreakpoint delete -f\n"
                                        "breakpoint set --file \"/src/a.c\" --line 14\n"
                                        "breakpoint modify -c \"s == \\\"x\\\"\" 3\n"
                                        "breakpoint set --file \"/src/a.c\" --line 99\n"
                                        "breakpoint set --file \"/src/a.c\" --line 20\nbreakpoint disable 4\n"
                                        "process launch -- --fast 1\n"));
        assert_fake_frames(env);

        assert_eval(env, "((n p) 42)", "(list (names) (var-scalar (local 'n)))");
        assert_eval(
            env,
            "((\"(p).x\" #f) (\"(p).q\" #t))",
            "(begin (toggle-var! (local 'p))"
            "  (map (lambda (v) (list (var-expr v) (and (var-expandable? v) #t))) (var-children (local 'p))))");

        assert_fake_inspection(env);
        assert_eval(env, "(\"0x3\" #f)", "(list (dbg/reg \"rip\") (dbg/reg \"nope\"))");
        assert_fake_run(env);
    }
}

static void test_lldb_cli_failures(void) {
    assert_fake_failures("lldb-cli", FAKE_LLDB, "failed to spawn lldb: /nonexistent/x");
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
        dbg_write_file(path, FILES[i].text, FILES[i].mode);
    }
}

static void test_daybreak_builds_and_debugs_source(void) {
    char              dir[BRED_PATH_CAP], path[BRED_PATH_CAP], log[BRED_PATH_CAP], expr[2u * BRED_PATH_CAP];
    const char* const old_path  = getenv("PATH");
    char* const       saved     = strdup(old_path ? old_path : "/usr/bin:/bin");
    const char* const old_tmp   = getenv("TEST_TMPDIR");
    char* const       saved_tmp = old_tmp ? strdup(old_tmp) : nullptr;
    dbg_tmp_path(dir, sizeof(dir), "day_project");
    snprintf(log, sizeof(log), "%.300s/bin/tools.log", dir);
    SCOPED_ENV(env) {
        make_day_project(env, dir);
        char search[8192];
        snprintf(search, sizeof(search), "%.300s/bin:%s", dir, saved);
        (void)setenv("PATH", search, 1);
        snprintf(path, sizeof(path), "%.300s/bin/daybreak-under-test", dir);
        (void)setenv("BRED_DAYBREAK_EXE", path, 1);
        (void)setenv("TEST_TMPDIR", dir, 1);
        (void)setenv("DAY_MODULE", "/built/elsewhere/main.day", 1);
        dbg_define(env, "dir", dir);
        assert_true(env,
                    "(begin (bred/load-file (string-append dir \"/day.scm\"))"
                    "       (define main (string-append dir \"/app/src/main.day\"))"
                    "       (define (day-config file) (list (cons 'program file) (cons 'backend \"day\") (cons "
                    "'include-dir \"/extra\")))"
                    "       (dbg/toggle-breakpoint! main 2)"
                    "       (launch-config! (day-config main)))");
        assert_eval(env, "(\"\" \"DAY\")", "(list (dbg/last-error) (backend-label))");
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
        assert_eval(env, "\"/built/elsewhere/main.day\"", "(field (car (dbg/adapter-breakpoints)) 'file)");

        assert_eval(env, "(mode s nil xs none torn arr flat n)", "(names)");
        assert_eval(env,
                    "(\"Mode.Active\" \"\"a, \\\"b\\\"\" (len=6)\" \"<null>\" \"[0, 1, 4, 9, 16, 25, 36, 49, ...]\""
                    " \"DbIntList[len=0]\" \"DbIntList[len=2]\" \"SummaArray[len=3]\" \"SummaArray[len=4]\" \"7\")",
                    "(map var-display (local-list))");

        assert_eval(env, "#t", "(dbg/stop!)");
        SUMMA_TEST_ASSERT_EQ(0u, count_builds(dir));

        /* A failed build says why, reaches no debugger, and leaves nothing behind. */
        assert_eval(env,
                    "(#f \"error\" #t)",
                    "(let ((ok (launch-config! (day-config (string-append dir \"/app/src/broken.day\")))))"
                    "  (list ok (dbg/state)"
                    "        (has? (dbg/last-error) \"daybreak emit failed: broken.day:1: bad syntax\")))");
        SUMMA_TEST_ASSERT_EQ(0u, count_builds(dir));

        /* Closing the editor removes the build of a session that is still open. */
        assert_true(env, "(launch-config! (day-config main))");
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
    char program[BRED_PATH_CAP];
    char path[BRED_PATH_CAP];
    SCOPED_ENV(env) {
        assert_true(env, "(mock!)");
        assert_eval(env, "(#f #f)", "(list (dbg/daybreak-active?) (dbg/daybreak-enum-name \"Mode\" 1))");
        assert_eval(env, "\"auto\"", "(canonical-backend \"daybreak\")");

        /* A map next to the program is found by itself; one that was asked for must load. */
        dbg_tmp_path(program, sizeof(program), "mapped");
        snprintf(path, sizeof(path), "%.400s.daymap.json", program);
        dbg_write_file(path, "{\"modules\": [\"/x/main.day\"]}", 0644);
        dbg_define(env, "program", program);
        assert_eval(
            env, "(#t #t)", "(let ((ok (dbg/launch! program \"\" \"mock\"))) (list ok (dbg/daybreak-active?)))");
        assert_eval(env,
                    "(#f \"failed to load daymap: /nonexistent.json\")",
                    "(let ((ok (launch-config! (config program \"mock\" #f (cons 'map \"/nonexistent.json\")))))"
                    "  (list ok (dbg/last-error)))");
    }
}

static void test_backend_auto_select(void) {
#if defined(__APPLE__)
    SCOPED_ENV(env) {
        assert_true(env,
                    "(let ((found (find-backend \"auto\")))"
                    "  (and (member (car found) '(\"dap\" \"lldb-cli\")) (string? (cdr found))))");
    }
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
