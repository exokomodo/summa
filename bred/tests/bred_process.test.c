#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <bred/bred_editor.h>
#include <bred/bred_kernel.h>
#include <bred/bred_process.h>
#include <bred/bred_process.h> /* verify include guard */
#include <bred/bred_subprocess.h>
#include <bred/bred_subprocess.h> /* verify include guard */
#include <errno.h>
#include <komodo/km_engine.h>
#include <komodo/km_mcp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    KmEngine   eng;
    BredEditor ed;
} ProcessEnv;
typedef ProcessEnv* ProcessEnvPtr;

static ProcessEnv* process_env_create(void) {
    ProcessEnv* env = calloc(1u, sizeof(*env));
    SUMMA_TEST_ASSERT_NOT_NULL(env);
    SUMMA_TEST_ASSERT(km_engine_init(&env->eng, 320u, 240u, 1u));
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&env->ed, &env->eng, &(BredInitOptions){.no_init = true}));
    return env;
}

static bool no_children(void) {
    return waitpid(-1, nullptr, WNOHANG) < 0 && errno == ECHILD;
}

/* Every test ends by checking that closing the editor left neither a running child nor a zombie. */
static void process_env_destroy(ProcessEnv* env) {
    bred_editor_free(&env->ed);
    km_engine_free(&env->eng);
    free(env);
    SUMMA_TEST_ASSERT(no_children());
}

#define SCOPED_ENV(var) SUMMA_TEST_SCOPED_VALUE(ProcessEnvPtr, var, process_env_create(), process_env_destroy)

static void sleep_ms(long ms) {
    (void)nanosleep(&(struct timespec){.tv_nsec = ms * 1000000L}, nullptr);
}

static bool eval(ProcessEnv* env, const char* expr) {
    char       out[1024] = {0};
    const bool ok        = bred_editor_eval_cstr(&env->ed, expr, out, sizeof(out));
    if (!ok)
        fprintf(stderr, "eval failed: %s\n  %s\n", expr, out);
    return ok;
}

static bool is_true(ProcessEnv* env, const char* expr) {
    char       out[1024] = {0};
    const bool ok        = bred_editor_eval_cstr(&env->ed, expr, out, sizeof(out));
    return ok && strcmp(out, "#t") == 0;
}

/* Runs editor updates until `expr` is true. */
static bool update_until(ProcessEnv* env, const char* expr) {
    for (int i = 0; i < 2000; ++i) {
        bred_editor_update(&env->ed, &env->eng.input);
        if (is_true(env, expr))
            return true;
        sleep_ms(5);
    }
    return false;
}

static void assert_eval_error(ProcessEnv* env, const char* expr, const char* needle) {
    char out[1024] = {0};
    SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(&env->ed, expr, out, sizeof(out)));
    if (!strstr(out, needle))
        fprintf(stderr, "expected \"%s\" in: %s\n", needle, out);
    SUMMA_TEST_ASSERT(strstr(out, needle) != nullptr);
}

/* ── C helper ───────────────────────────────────────────────────────────────── */

static void test_subprocess_run_large_stdin_and_capped_output(void) {
    const size_t len  = 1024u * 1024u;
    char*        data = malloc(len);
    SUMMA_TEST_ASSERT_NOT_NULL(data);
    memset(data, 'x', len);
    BredSubprocessBuf        out  = {0};
    int                      code = -1;
    char                     err[128];
    const BredSubprocessSpec cat = {.argv = (const char* const[]){"cat", nullptr}};
    SUMMA_TEST_ASSERT(bred_subprocess_run(&cat, data, len, 0u, &out, nullptr, &code, err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_INT(0, code);
    SUMMA_TEST_ASSERT(out.len == len && memcmp(out.data, data, len) == 0);
    bred_subprocess_buf_free(&out);

    SUMMA_TEST_ASSERT(bred_subprocess_run(&cat, data, len, 1000u, &out, nullptr, &code, err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ(1000u, out.len);
    bred_subprocess_buf_free(&out);

    /* A child that never reads its input must not raise SIGPIPE here. */
    const BredSubprocessSpec quits = {.argv = (const char* const[]){"true", nullptr}};
    SUMMA_TEST_ASSERT(bred_subprocess_run(&quits, data, len, 0u, nullptr, nullptr, &code, err, sizeof(err)));
    SUMMA_TEST_ASSERT_EQ_INT(0, code);
    free(data);
    SUMMA_TEST_ASSERT(no_children());
}

static void test_subprocess_run_ignores_background_grandchild(void) {
    BredSubprocessBuf        out  = {0};
    int                      code = -1;
    char                     err[128];
    const BredSubprocessSpec spec = {.argv = (const char* const[]){"sh", "-c", "sleep 5 & echo hi; exit 3", nullptr}};
    const time_t             started = time(nullptr);
    SUMMA_TEST_ASSERT(bred_subprocess_run(&spec, nullptr, 0u, 0u, &out, nullptr, &code, err, sizeof(err)));
    SUMMA_TEST_ASSERT(time(nullptr) - started < 4);
    SUMMA_TEST_ASSERT_EQ_INT(3, code);
    SUMMA_TEST_ASSERT_EQ_STR("hi\n", out.data ? out.data : "");
    bred_subprocess_buf_free(&out);
}

/* ── bred/process-run ───────────────────────────────────────────────────────── */

static void test_process_run_stdin_and_exit_code(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval(env,
                               "(define r (bred/process-run '(\"sh\" \"-c\" \"cat; echo oops >&2; exit 7\")"
                               " #:stdin \"hello $HOME `x`\"))"));
        SUMMA_TEST_ASSERT(is_true(env, "(= 7 (cdr (assq 'exit r)))"));
        SUMMA_TEST_ASSERT(is_true(env, "(string=? \"hello $HOME `x`\" (cdr (assq 'stdout r)))"));
        SUMMA_TEST_ASSERT(is_true(env, "(string=? \"oops\\n\" (cdr (assq 'stderr r)))"));
        /* No stdin given: the child sees end of file, not the editor's stdin. */
        SUMMA_TEST_ASSERT(is_true(env, "(string=? \"\" (cdr (assq 'stdout (bred/process-run '(\"cat\")))))"));
    }
}

static void test_process_run_cwd_env_and_literal_argv(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(
            is_true(env, "(equal? \"/\\n\" (cdr (assq 'stdout (bred/process-run '(\"pwd\") #:cwd \"/\"))))"));
        SUMMA_TEST_ASSERT(is_true(env,
                                  "(equal? \"one two set\" (cdr (assq 'stdout (bred/process-run"
                                  " '(\"sh\" \"-c\" \"printf '%s %s %s' $BRED_T1 $BRED_T2 ${PATH:+set}\")"
                                  " #:env '((\"BRED_T1\" . \"one\") (\"BRED_T2\" \"two\"))))))"));
        SUMMA_TEST_ASSERT(is_true(env,
                                  "(equal? \"a;b $(c) *\" (cdr (assq 'stdout (bred/process-run (list \"printf\" "
                                  "\"%s\" \"a;b $(c) *\")))))"));
    }
}

static void test_process_run_binary_output(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(is_true(env,
                                  "(equal? (bytevector 97 0 98) (cdr (assq 'stdout (bred/process-run"
                                  " '(\"printf\" \"a\\\\000b\") #:binary #t))))"));
        SUMMA_TEST_ASSERT(is_true(
            env, "(equal? \"a\\xFFFD;b\" (cdr (assq 'stdout (bred/process-run '(\"printf\" \"a\\\\000b\")))))"));
    }
}

static void test_process_errors_name_the_problem(void) {
    SCOPED_ENV(env) {
        assert_eval_error(env, "(bred/process-run '(\"no-such-binary-xyz\"))", "no-such-binary-xyz");
        assert_eval_error(env, "(bred/process-start '(\"no-such-binary-xyz\"))", "no-such-binary-xyz");
        assert_eval_error(env, "(bred/process-run '(\"true\") #:cwd \"/no/such/dir\")", "/no/such/dir");
        assert_eval_error(env, "(bred/process-run \"ls -l\")", "list of strings");
        assert_eval_error(env, "(bred/process-run '())", "list of strings");
        assert_eval_error(env, "(bred/process-run '(\"true\") #:nope 1)", "#:nope");
        assert_eval_error(env, "(bred/process-run '(\"true\") #:cwd)", "#:cwd");
        assert_eval_error(env, "(bred/process-run '(\"true\") #:env '((\"A=B\" . \"c\")))", "#:env");
        assert_eval_error(env, "(bred/process-run '(\"true\") #:on-exit (lambda (c) c))", "#:on-exit");
        assert_eval_error(env, "(bred/process-kill! \"x\")", "handle");
        SUMMA_TEST_ASSERT(is_true(env, "(null? (bred/process-list))"));
    }
}

/* ── bred/process-start ─────────────────────────────────────────────────────── */

static void test_process_start_streams_chunks_then_exits(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval(env, "(define chunks '()) (define code #f)"));
        SUMMA_TEST_ASSERT(eval(env,
                               "(define p (bred/process-start '(\"sh\" \"-c\" \"echo one; read x; echo $x; exit 4\")"
                               " #:on-output (lambda (s) (set! chunks (cons s chunks)))"
                               " #:on-exit (lambda (c) (set! code (list c (length chunks))))))"));
        /* Nothing is delivered until the editor updates. */
        sleep_ms(50);
        SUMMA_TEST_ASSERT(is_true(env, "(and (null? chunks) (not code))"));
        SUMMA_TEST_ASSERT(is_true(env, "(and (bred/process-alive? p) (equal? (list p) (bred/process-list)))"));

        SUMMA_TEST_ASSERT(update_until(env, "(equal? chunks '(\"one\\n\"))"));
        SUMMA_TEST_ASSERT(is_true(env, "(not code)"));
        SUMMA_TEST_ASSERT(is_true(env, "(bred/process-send! p \"two\\n\")"));
        SUMMA_TEST_ASSERT(update_until(env, "(equal? code '(4 2))"));
        SUMMA_TEST_ASSERT(is_true(env, "(equal? chunks '(\"two\\n\" \"one\\n\"))"));
        SUMMA_TEST_ASSERT(is_true(env, "(not (bred/process-alive? p))"));
        SUMMA_TEST_ASSERT(is_true(env, "(null? (bred/process-list))"));
        SUMMA_TEST_ASSERT(is_true(env, "(not (or (bred/process-send! p \"x\") (bred/process-kill! p)))"));
        SUMMA_TEST_ASSERT(no_children());
    }
}

static void test_process_close_stdin_and_large_send(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval(env, "(define total 0) (define code #f)"));
        SUMMA_TEST_ASSERT(eval(env,
                               "(define p (bred/process-start '(\"cat\")"
                               " #:on-output (lambda (s) (set! total (+ total (string-length s))))"
                               " #:on-exit (lambda (c) (set! code c))))"));
        SUMMA_TEST_ASSERT(is_true(env, "(bred/process-send! p (make-string 500000 #\\a))"));
        SUMMA_TEST_ASSERT(is_true(env, "(bred/process-close-stdin! p)"));
        SUMMA_TEST_ASSERT(is_true(env, "(not (bred/process-send! p \"late\"))"));
        SUMMA_TEST_ASSERT(update_until(env, "(eqv? code 0)"));
        SUMMA_TEST_ASSERT(is_true(env, "(= total 500000)"));
    }
}

static void test_process_keeps_utf8_whole_and_splits_stderr(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval(env, "(define out '()) (define errs \"\") (define code #f)"));
        SUMMA_TEST_ASSERT(
            eval(env,
                 "(bred/process-start '(\"sh\" \"-c\" \"printf 'a\\\\303'; echo e >&2; sleep 0.2; printf '\\\\251b'\")"
                 " #:on-output (lambda (s) (set! out (cons s out)))"
                 " #:on-stderr (lambda (s) (set! errs (string-append errs s)))"
                 " #:on-exit (lambda (c) (set! code c)))"));
        SUMMA_TEST_ASSERT(update_until(env, "(eqv? code 0)"));
        SUMMA_TEST_ASSERT(is_true(env, "(equal? out '(\"\\xE9;b\" \"a\"))"));
        SUMMA_TEST_ASSERT(is_true(env, "(equal? errs \"e\\n\")"));
    }
}

static void test_process_kill(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval(env, "(define code #f) (define stubborn #f) (define ready #f)"));
        SUMMA_TEST_ASSERT(
            eval(env, "(define p (bred/process-start '(\"sleep\" \"60\") #:on-exit (lambda (c) (set! code c))))"));
        SUMMA_TEST_ASSERT(is_true(env, "(bred/process-kill! p)"));
        SUMMA_TEST_ASSERT(update_until(env, "(eqv? code (+ 128 15))"));

        /* Ignoring SIGTERM only delays it. */
        SUMMA_TEST_ASSERT(
            eval(env,
                 "(define q (bred/process-start '(\"sh\" \"-c\" \"trap '' TERM; echo go; while :; do sleep 1; done\")"
                 " #:on-output (lambda (s) (set! ready #t)) #:on-exit (lambda (c) (set! stubborn c))))"));
        SUMMA_TEST_ASSERT(update_until(env, "ready"));
        SUMMA_TEST_ASSERT(is_true(env, "(bred/process-kill! q)"));
        SUMMA_TEST_ASSERT(update_until(env, "(eqv? stubborn (+ 128 9))"));
        SUMMA_TEST_ASSERT(no_children());
    }
}

static void test_process_dropped_handle_leaves_no_zombie(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval(env, "(begin (bred/process-start '(\"true\")) #t)"));
        SUMMA_TEST_ASSERT(update_until(env, "(null? (bred/process-list))"));
        SUMMA_TEST_ASSERT(no_children());
    }
}

static void test_process_editor_exit_kills_everything(void) {
    pid_t pid = -1;
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval(env, "(define pid #f)"));
        SUMMA_TEST_ASSERT(eval(env,
                               "(bred/process-start '(\"sh\" \"-c\" \"echo $$; exec sleep 60\")"
                               " #:on-output (lambda (s) (set! pid s)))"));
        SUMMA_TEST_ASSERT(eval(env, "(bred/process-start '(\"sleep\" \"60\"))"));
        SUMMA_TEST_ASSERT(update_until(env, "(string? pid)"));
        char out[64] = {0};
        SUMMA_TEST_ASSERT(bred_editor_eval_cstr(
            &env->ed, "(string->number (substring pid 0 (- (string-length pid) 1)))", out, sizeof(out)));
        pid = (pid_t)strtol(out, nullptr, 10);
        SUMMA_TEST_ASSERT(pid > 1);
    }
    SUMMA_TEST_ASSERT(pid > 1 && kill(pid, 0) != 0 && errno == ESRCH);
}

static void test_process_callbacks_may_use_the_process_api(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval(env, "(define log '())"));
        SUMMA_TEST_ASSERT(eval(env,
                               "(define (again n) (bred/process-start '(\"true\") #:on-exit (lambda (c)"
                               " (bred/process-run '(\"true\")) (set! log (cons n log))"
                               " (if (< n 3) (again (+ n 1))))))"));
        SUMMA_TEST_ASSERT(eval(env, "(again 1)"));
        SUMMA_TEST_ASSERT(update_until(env, "(equal? log '(3 2 1))"));

        /* A failing callback is reported and does not stop the exit from being delivered. */
        SUMMA_TEST_ASSERT(eval(env, "(define done #f)"));
        SUMMA_TEST_ASSERT(eval(env,
                               "(bred/process-start '(\"echo\" \"hi\") #:on-output (lambda (s) (car s))"
                               " #:on-exit (lambda (c) (set! done #t)))"));
        SUMMA_TEST_ASSERT(update_until(env, "done"));
        const size_t log = bred_editor_find_buffer(&env->ed, "*messages*");
        SUMMA_TEST_ASSERT_NEQ(BRED_INVALID_IDX, log);
        char* text = bred_buffer_to_string(&env->ed.buffers[log], nullptr);
        SUMMA_TEST_ASSERT(text && strstr(text, "Process callback error"));
        free(text);
    }
}

/* `bred --mcp` never calls bred_editor_update, so eval_scheme itself has to deliver callbacks. */
static bool mcp_eval(KmMcpServer* srv, const char* expr, char* out, size_t cap) {
    char req[1024];
    snprintf(req,
             sizeof(req),
             "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"bred/eval_scheme\","
             "\"arguments\":{\"expr\":\"%s\"}}}",
             expr);
    return km_mcp_handle_line(srv, req, out, cap);
}

static void test_process_callbacks_run_between_mcp_calls(void) {
    KmEngine eng = {0};
    SUMMA_TEST_ASSERT(km_engine_init(&eng, 320u, 240u, 1u));
    void* state = bred_kernel_vtable()->create(&eng, nullptr);
    SUMMA_TEST_ASSERT_NOT_NULL(state);
    KmMcpServer srv = {0};
    km_mcp_init(&srv, &eng, nullptr);
    bred_kernel_register_mcp(&srv, state, "bred");
    char out[4096] = {0};
    SUMMA_TEST_ASSERT(mcp_eval(&srv, "(define mcp-code #f)", out, sizeof(out)));
    SUMMA_TEST_ASSERT(mcp_eval(
        &srv, "(bred/process-start '(\\\"true\\\") #:on-exit (lambda (c) (set! mcp-code 4242)))", out, sizeof(out)));
    bool seen = false;
    for (int i = 0; i < 1000 && !seen; ++i) {
        sleep_ms(5);
        seen = mcp_eval(&srv, "mcp-code", out, sizeof(out)) && strstr(out, "4242") != nullptr;
    }
    SUMMA_TEST_ASSERT(seen);
    bred_kernel_vtable()->destroy(state);
    km_engine_free(&eng);
    SUMMA_TEST_ASSERT(no_children());
}

static void test_process_wait(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval(env, "(define got \"\") (define codes '())"));
        SUMMA_TEST_ASSERT(eval(env,
                               "(define p (bred/process-start '(\"sh\" \"-c\" \"read x; echo got $x; read y; exit 4\")"
                               " #:on-output (lambda (s) (set! got (string-append got s)))"
                               " #:on-exit (lambda (c) (set! codes (cons c codes)))))"));
        SUMMA_TEST_ASSERT(is_true(env, "(eq? #f (bred/process-wait! p 10))"));
        SUMMA_TEST_ASSERT(eval(env, "(bred/process-send! p \"one\\n\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(and (eq? #t (bred/process-wait! p 5000)) (string=? got \"got one\\n\"))"));
        SUMMA_TEST_ASSERT(eval(env, "(bred/process-send! p \"two\\n\")"));
        SUMMA_TEST_ASSERT(is_true(env, "(eqv? 4 (bred/process-wait! p 5000))"));
        /* on-exit still runs, once, from the next update. */
        SUMMA_TEST_ASSERT(is_true(env, "(and (null? codes) (bred/process-alive? p))"));
        SUMMA_TEST_ASSERT(update_until(env, "(equal? codes '(4))"));
        SUMMA_TEST_ASSERT(is_true(env, "(eq? #f (bred/process-wait! p 5000))"));

        /* From inside one of its own callbacks. */
        SUMMA_TEST_ASSERT(
            eval(env,
                 "(define seen '()) (define q #f)"
                 "(set! q (bred/process-start '(\"sh\" \"-c\" \"echo a; read x; echo b\")"
                 " #:on-output (lambda (s) (set! seen (cons s seen))"
                 "   (when (null? (cdr seen)) (bred/process-send! q \"\\n\") (bred/process-wait! q 5000)))"
                 " #:on-exit (lambda (c) (set! seen (cons c seen)))))"));
        SUMMA_TEST_ASSERT(update_until(env, "(equal? seen '(0 \"b\\n\" \"a\\n\"))"));
        assert_eval_error(env, "(bred/process-wait! p)", "handle milliseconds");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("bred_process", argc, argv);
    SUMMA_TEST_RUN(test_subprocess_run_large_stdin_and_capped_output);
    SUMMA_TEST_RUN(test_subprocess_run_ignores_background_grandchild);
    SUMMA_TEST_RUN(test_process_run_stdin_and_exit_code);
    SUMMA_TEST_RUN(test_process_run_cwd_env_and_literal_argv);
    SUMMA_TEST_RUN(test_process_run_binary_output);
    SUMMA_TEST_RUN(test_process_errors_name_the_problem);
    SUMMA_TEST_RUN(test_process_start_streams_chunks_then_exits);
    SUMMA_TEST_RUN(test_process_close_stdin_and_large_send);
    SUMMA_TEST_RUN(test_process_keeps_utf8_whole_and_splits_stderr);
    SUMMA_TEST_RUN(test_process_kill);
    SUMMA_TEST_RUN(test_process_dropped_handle_leaves_no_zombie);
    SUMMA_TEST_RUN(test_process_editor_exit_kills_everything);
    SUMMA_TEST_RUN(test_process_callbacks_may_use_the_process_api);
    SUMMA_TEST_RUN(test_process_callbacks_run_between_mcp_calls);
    SUMMA_TEST_RUN(test_process_wait);
    return summa_test_end();
}
