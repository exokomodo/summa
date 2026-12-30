#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#define _XOPEN_SOURCE 700
#define _POSIX_C_SOURCE 200809L

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <bred/bred_editor.h>
#include <errno.h>
#include <komodo/km_engine.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/*
 * (bred http) against summa's own server. https:// cases run through a `curl` placed first in PATH that records its
 * argv and stdin, then hands both to the real curl with the URL turned back into http://.
 */

typedef struct {
    KmEngine   eng;
    BredEditor ed;
} HttpEnv;
typedef HttpEnv* HttpEnvPtr;

static char TMP_DIR[256];
static char REAL_PATH[4096];

static const char RECORDING_CURL[] = "#!/bin/sh\n"
                                     "printf '%s\\n' \"$@\" > \"$BRED_T_DIR/argv\"\n"
                                     "cat > \"$BRED_T_DIR/stdin\"\n"
                                     "PATH=$BRED_T_PATH\n"
                                     "sed 's#\"https://#\"http://#' \"$BRED_T_DIR/stdin\" | curl \"$@\"\n";

static HttpEnv* http_env_create(void) {
    HttpEnv* env = calloc(1u, sizeof(*env));
    SUMMA_TEST_ASSERT_NOT_NULL(env);
    SUMMA_TEST_ASSERT(km_engine_init(&env->eng, 320u, 240u, 1u));
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(&env->ed, &env->eng, &(BredInitOptions){.no_init = true}));
    return env;
}

/* Every test ends by checking that closing the editor left no curl behind. */
static void http_env_destroy(HttpEnv* env) {
    bred_editor_free(&env->ed);
    km_engine_free(&env->eng);
    free(env);
    SUMMA_TEST_ASSERT(waitpid(-1, nullptr, WNOHANG) < 0 && errno == ECHILD);
}

#define SCOPED_ENV(var) SUMMA_TEST_SCOPED_VALUE(HttpEnvPtr, var, http_env_create(), http_env_destroy)

static bool eval(HttpEnv* env, const char* expr) {
    char       out[1024] = {0};
    const bool ok        = bred_editor_eval_cstr(&env->ed, expr, out, sizeof(out));
    if (!ok)
        fprintf(stderr, "eval failed: %s\n  %s\n", expr, out);
    return ok;
}

static bool is_true(HttpEnv* env, const char* expr) {
    char       out[1024] = {0};
    const bool ok        = bred_editor_eval_cstr(&env->ed, expr, out, sizeof(out));
    return ok && strcmp(out, "#t") == 0;
}

static void update_for(HttpEnv* env, int updates) {
    for (int i = 0; i < updates; ++i) {
        bred_editor_update(&env->ed, &env->eng.input);
        (void)nanosleep(&(struct timespec){.tv_nsec = 5000000L}, nullptr);
    }
}

static bool update_until(HttpEnv* env, const char* expr) {
    for (int i = 0; i < 1000; ++i) {
        update_for(env, 1);
        if (is_true(env, expr))
            return true;
        /* Waiting longer cannot help once the request is over, or when setup already failed. */
        if (i > 50 && !is_true(env, "(not (or done failed))"))
            break;
    }
    char out[1024] = {0};
    (void)bred_editor_eval_cstr(&env->ed, "(list events done failed)", out, sizeof(out));
    fprintf(stderr, "never true: %s\n  (events done failed) = %s\n", expr, out);
    return false;
}

static void assert_eval_error(HttpEnv* env, const char* expr, const char* needle) {
    char out[1024] = {0};
    SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(&env->ed, expr, out, sizeof(out)));
    if (!strstr(out, needle))
        fprintf(stderr, "expected \"%s\" in: %s\n", needle, out);
    SUMMA_TEST_ASSERT(strstr(out, needle) != nullptr);
}

static void install_curl(const char* script) {
    char path[300];
    snprintf(path, sizeof(path), "%s/curl", TMP_DIR);
    FILE* f = fopen(path, "w");
    SUMMA_TEST_ASSERT_NOT_NULL(f);
    if (f) {
        SUMMA_TEST_ASSERT(fputs(script, f) >= 0);
        SUMMA_TEST_ASSERT(fclose(f) == 0);
    }
    SUMMA_TEST_ASSERT(chmod(path, 0700) == 0);
}

static void read_recorded(const char* name, char* out, size_t cap) {
    char path[300];
    snprintf(path, sizeof(path), "%s/%s", TMP_DIR, name);
    FILE* f = fopen(path, "r");
    SUMMA_TEST_ASSERT_NOT_NULL(f);
    out[f ? fread(out, 1u, cap - 1u, f) : 0u] = '\0';
    if (f)
        fclose(f);
}

/* Starts the server and defines `base`, plus callbacks that record what happened. `scheme` is http or https. */
static void start_server(HttpEnv* env, const char* scheme) {
    char gate[320];
    snprintf(gate, sizeof(gate), "(define gate \"%s/gate\")", TMP_DIR);
    SUMMA_TEST_ASSERT(eval(env, gate));
    SUMMA_TEST_ASSERT(
        eval(env,
             "(import (bred http) (summa http) (summa json) (scheme time))"
             "(define (pause)"
             "  (let ((end (+ (current-jiffy) (quotient (jiffies-per-second) 50))))"
             "    (let loop () (if (< (current-jiffy) end) (loop)))))"
             "(define srv (make-web-server (list (cons 'port 0) (cons 'hostname \"127.0.0.1\") (cons 'handler"
             "  (lambda (req)"
             "    (cond"
             "      ((string=? (http-request-path req) \"/echo\")"
             "       (http-response 201 (list (cons \"X-Seen\" (http-request-header req \"Authorization\"))"
             "                                (cons \"X-Method\" (http-request-method req)))"
             "                      (http-request-body req)))"
             "      ((string=? (http-request-path req) \"/bin\")"
             "       (http-response 200 '() (bytevector 0 255 13 10 13 10 65)))"
             "      ((string=? (http-request-path req) \"/sse\")"
             "       (http-sse-response '()"
             "         (lambda (s)"
             "           (sse-comment! s \"hello\")"
             "           (sse-send! s '((event . \"greet\") (data . \"one\\ntwo\") (id . \"7\")))"
             "           (let wait ((tries 250))"
             "             (if (and (> tries 0) (not (file-exists? gate))) (begin (pause) (wait (- tries 1)))))"
             "           (sse-send! s '((data . \"caf\\xE9;\")))"
             "           (sse-close! s))))"
             "      ((string=? (http-request-path req) \"/endless\")"
             "       (http-sse-response '()"
             "         (lambda (s)"
             "           (let loop ()"
             "             (pause)"
             "             (if (and (sse-open? s) (sse-send! s '((data . \"tick\")))) (loop))))))"
             "      (else (http-response 404 '() \"no such page\"))))))))"
             "(web-server-start! srv)"
             "(define events '()) (define done #f) (define failed #f)"
             "(define (on-event e) (set! events (cons e events)))"
             "(define (on-done r) (set! done r))"
             "(define (on-error e) (set! failed e))"
             "(define (reset!) (set! events '()) (set! done #f) (set! failed #f))"
             "(define (field name alist) (cdr (or (assoc name alist) (cons name #f))))"));
    char expr[256];
    snprintf(expr,
             sizeof(expr),
             "(define base (string-append \"%s://127.0.0.1:\" (number->string (web-server-port srv))))",
             scheme);
    SUMMA_TEST_ASSERT(eval(env, expr));
}

static void check_every_transfer(const char* scheme) {
    SCOPED_ENV(env) {
        start_server(env, scheme);

        /* JSON POST. The body has everything the curl config has to escape. */
        SUMMA_TEST_ASSERT(eval(env,
                               "(define sent (json->string '((\"q\" . \"a\\\"b\\\\c\\n\\t caf\\xE9; @$1\"))))"
                               "(define raw (string-append sent \"\\r\\n\\ttail\\\\\"))"
                               "(http-request \"POST\" (string-append base \"/echo\")"
                               " #:headers '((\"Content-Type\" . \"application/json\")"
                               "             (\"Authorization\" . \"Bearer s3cr3t\\\\\\\"x\"))"
                               " #:body raw #:on-response on-done #:on-error on-error)"));
        SUMMA_TEST_ASSERT(is_true(env, "(not (or done failed))"));
        SUMMA_TEST_ASSERT(update_until(env, "(and done #t)"));
        SUMMA_TEST_ASSERT(is_true(env, "(= 201 (field 'status done))"));
        SUMMA_TEST_ASSERT(is_true(env, "(string=? raw (field 'body done))"));
        SUMMA_TEST_ASSERT(is_true(env, "(equal? \"POST\" (field \"x-method\" (field 'headers done)))"));
        SUMMA_TEST_ASSERT(
            is_true(env, "(equal? \"Bearer s3cr3t\\\\\\\"x\" (field \"x-seen\" (field 'headers done)))"));

        /* Any status is a response, not an error. */
        SUMMA_TEST_ASSERT(eval(env,
                               "(reset!) (http-request \"GET\" (string-append base \"/nope\")"
                               " #:on-response on-done #:on-error on-error)"));
        SUMMA_TEST_ASSERT(update_until(env, "(and done #t)"));
        SUMMA_TEST_ASSERT(
            is_true(env, "(and (= 404 (field 'status done)) (string=? \"no such page\" (field 'body done)))"));
        SUMMA_TEST_ASSERT(eval(env,
                               "(reset!) (http-request \"HEAD\" (string-append base \"/nope\")"
                               " #:on-response on-done #:on-error on-error)"));
        SUMMA_TEST_ASSERT(update_until(env, "(and done #t)"));
        SUMMA_TEST_ASSERT(is_true(env, "(and (= 404 (field 'status done)) (string=? \"\" (field 'body done)))"));

        /* Binary bodies arrive as bytevectors, NUL and CRLF bytes intact. */
        SUMMA_TEST_ASSERT(eval(env,
                               "(reset!) (http-request \"GET\" (string-append base \"/bin\") #:binary #t"
                               " #:on-response on-done #:on-error on-error)"));
        SUMMA_TEST_ASSERT(update_until(env, "(and done #t)"));
        SUMMA_TEST_ASSERT(is_true(
            env, "(and (= 200 (field 'status done)) (equal? (bytevector 0 255 13 10 13 10 65) (field 'body done)))"));

        /* SSE, one event at a time: the server holds the second until the gate file says the first was seen. */
        SUMMA_TEST_ASSERT(eval(env,
                               "(reset!) (http-stream \"GET\" (string-append base \"/sse\")"
                               " #:on-event on-event #:on-done on-done #:on-error on-error)"));
        SUMMA_TEST_ASSERT(update_until(env, "(= 1 (length events))"));
        SUMMA_TEST_ASSERT(is_true(env, "(not done)"));
        SUMMA_TEST_ASSERT(eval(env, "(close-port (open-output-file gate))"));
        SUMMA_TEST_ASSERT(update_until(env, "(and done #t)"));
        SUMMA_TEST_ASSERT(eval(env, "(delete-file gate)"));
        SUMMA_TEST_ASSERT(is_true(env,
                                  "(equal? events '(((event . \"message\") (data . \"caf\\xE9;\") (id . \"7\"))"
                                  " ((event . \"greet\") (data . \"one\\ntwo\") (id . \"7\"))))"));
        SUMMA_TEST_ASSERT(is_true(env, "(and (= 200 (field 'status done)) (not failed))"));

        /* A stream that is refused says why. */
        SUMMA_TEST_ASSERT(eval(env,
                               "(reset!) (http-stream \"GET\" (string-append base \"/nope\")"
                               " #:on-event on-event #:on-done on-done #:on-error on-error)"));
        SUMMA_TEST_ASSERT(update_until(env, "(and done #t)"));
        SUMMA_TEST_ASSERT(is_true(env,
                                  "(and (null? events) (= 404 (field 'status done))"
                                  " (string=? \"no such page\" (field 'body done)))"));

        /* Cancel from inside a callback: nothing more is delivered. */
        SUMMA_TEST_ASSERT(eval(env,
                               "(reset!) (define h (http-stream \"GET\" (string-append base \"/endless\")"
                               " #:on-event (lambda (e) (on-event e) (if (= 2 (length events)) (http-cancel! h)))"
                               " #:on-done on-done #:on-error on-error))"));
        SUMMA_TEST_ASSERT(update_until(env, "(null? (bred/process-list))"));
        SUMMA_TEST_ASSERT(is_true(env, "(and (= 2 (length events)) (not done) (not failed))"));
        SUMMA_TEST_ASSERT(is_true(env, "(not (http-cancel! h))"));

        /* Timeout, mid-stream. */
        SUMMA_TEST_ASSERT(eval(env,
                               "(reset!) (http-stream \"GET\" (string-append base \"/endless\") #:timeout 0.5"
                               " #:on-event on-event #:on-done on-done #:on-error on-error)"));
        SUMMA_TEST_ASSERT(update_until(env, "(and failed #t)"));
        SUMMA_TEST_ASSERT(is_true(env, "(and (eq? 'timeout (field 'kind failed)) (pair? events) (not done))"));

        /* Port 1 refuses connections. */
        char refused[256];
        snprintf(refused,
                 sizeof(refused),
                 "(reset!) (http-request \"GET\" \"%s://127.0.0.1:1/\" #:on-response on-done #:on-error on-error)",
                 scheme);
        SUMMA_TEST_ASSERT(eval(env, refused));
        SUMMA_TEST_ASSERT(update_until(env, "(and failed #t)"));
        SUMMA_TEST_ASSERT(is_true(
            env,
            "(and (eq? 'network (field 'kind failed)) (< 0 (string-length (field 'message failed))) (not done))"));

        /* Left running on purpose: closing the editor has to stop it. */
        SUMMA_TEST_ASSERT(eval(env, "(reset!) (http-stream \"GET\" (string-append base \"/endless\"))"));
        update_for(env, 10);
    }
}

static void test_http_uses_the_native_client(void) {
    install_curl("#!/bin/sh\nexit 99\n");
    check_every_transfer("http");
}

static void test_https_uses_curl(void) {
    install_curl(RECORDING_CURL);
    check_every_transfer("https");
}

static void test_secrets_stay_out_of_curl_argv(void) {
    install_curl(RECORDING_CURL);
    SCOPED_ENV(env) {
        start_server(env, "https");
        SUMMA_TEST_ASSERT(eval(env,
                               "(http-request \"POST\" (string-append base \"/echo?token=hush\")"
                               " #:headers '((\"Authorization\" . \"Bearer hush\") (\"x-api-key\" . \"hush\"))"
                               " #:body \"hush\" #:on-response on-done #:on-error on-error)"));
        SUMMA_TEST_ASSERT(update_until(env, "(and done #t)"));
        char argv[1024];
        char config[4096];
        read_recorded("argv", argv, sizeof(argv));
        read_recorded("stdin", config, sizeof(config));
        SUMMA_TEST_ASSERT_EQ_STR("-q\n--config\n-\n", argv);
        SUMMA_TEST_ASSERT(strstr(config, "Authorization: Bearer hush") != nullptr);
        SUMMA_TEST_ASSERT(strstr(config, "x-api-key: hush") != nullptr);
    }
}

/* Canned bytes, cut where a parser is likely to get it wrong. */
static void test_stream_parser_handles_awkward_chunks(void) {
    install_curl("#!/bin/sh\n"
                 "cat > /dev/null\n"
                 "printf 'HTTP/1.1 100 Continue\\r\\n\\r\\nHTTP/2 200 \\r\\nX-A: b:c\\r\\n\\r'; sleep 0.1\n"
                 "printf '\\n\\357\\273\\277data: spl'; sleep 0.1\n"
                 "printf 'it\\r'; sleep 0.1\n"
                 "printf '\\ndata:  x\\r\\n\\r\\n: note\\nevent: only-a-name\\n\\nda'; sleep 0.1\n"
                 "printf 'ta\\nid: 9\\nretry: 5\\n\\ndata: never finished\\n'\n");
    SCOPED_ENV(env) {
        start_server(env, "https");
        SUMMA_TEST_ASSERT(eval(env,
                               "(http-stream \"GET\" base"
                               " #:on-event (lambda (e) (on-event e) (car 'boom)) #:on-done on-done"
                               " #:on-error on-error)"));
        SUMMA_TEST_ASSERT(update_until(env, "(and done #t)"));
        SUMMA_TEST_ASSERT(is_true(env,
                                  "(equal? (reverse events)"
                                  " '(((event . \"message\") (data . \"split\\n x\") (id . \"\"))"
                                  "   ((event . \"message\") (data . \"\") (id . \"9\"))))"));
        SUMMA_TEST_ASSERT(is_true(env, "(= 200 (field 'status done))"));
        SUMMA_TEST_ASSERT(is_true(env, "(equal? '((\"x-a\" . \"b:c\")) (field 'headers done))"));
    }
}

static void test_missing_curl_says_how_to_install_it(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval(env, "(import (bred http))"));
        SUMMA_TEST_ASSERT(setenv("PATH", "/nonexistent", 1) == 0);
        assert_eval_error(env, "(http-request \"GET\" \"https://example.com/\")", "curl");
        assert_eval_error(env, "(http-request \"GET\" \"https://example.com/\")", "install");
    }
    char path[4400];
    snprintf(path, sizeof(path), "%s:%s", TMP_DIR, REAL_PATH);
    SUMMA_TEST_ASSERT(setenv("PATH", path, 1) == 0);
}

static void test_bad_arguments_are_refused(void) {
    install_curl("#!/bin/sh\nexit 99\n");
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(eval(env, "(import (bred http))"));
        assert_eval_error(env, "(http-request \"GET\" \"ftp://a/\")", "http:// or https://");
        assert_eval_error(env, "(http-request \"GET\" \"https://a/ b\")", "http:// or https://");
        assert_eval_error(env, "(http-request \"GE T\" \"https://a/\")", "method");
        assert_eval_error(env, "(http-request \"GET\" \"https://a/\" #:nope 1)", "#:nope");
        assert_eval_error(env, "(http-request \"GET\" \"https://a/\" #:on-event car)", "#:on-event");
        assert_eval_error(env, "(http-request \"GET\" \"https://a/\" #:body)", "#:body");
        assert_eval_error(env, "(http-request \"GET\" \"https://a/\" #:body 1)", "#:body");
        assert_eval_error(env, "(http-request \"GET\" \"https://a/\" #:timeout 0)", "#:timeout");
        /* Neither transport may let a value add headers, nor curl read a file for `@name`. */
        assert_eval_error(
            env, "(http-request \"GET\" \"http://a/\" #:headers '((\"A\" . \"b\\r\\nC: d\")))", "#:headers");
        assert_eval_error(
            env, "(http-request \"GET\" \"https://a/\" #:headers '((\"@/etc/passwd\" . \"\")))", "#:headers");
        SUMMA_TEST_ASSERT(is_true(env, "(null? (bred/process-list))"));
    }
}

int main(int argc, char** argv) {
    const char* const base = getenv("TEST_TMPDIR");
    const char* const path = getenv("PATH");
    snprintf(TMP_DIR, sizeof(TMP_DIR), "%.200s/bred_http_XXXXXX", base ? base : "/tmp");
    snprintf(REAL_PATH, sizeof(REAL_PATH), "%s", path ? path : "/usr/bin:/bin");
    char with_shim[4400];
    if (!mkdtemp(TMP_DIR) || setenv("BRED_T_DIR", TMP_DIR, 1) != 0 || setenv("BRED_T_PATH", REAL_PATH, 1) != 0) {
        perror("bred_http test setup");
        return 1;
    }
    snprintf(with_shim, sizeof(with_shim), "%s:%s", TMP_DIR, REAL_PATH);
    if (setenv("PATH", with_shim, 1) != 0)
        return 1;

    summa_test_begin("bred_http", argc, argv);
    SUMMA_TEST_RUN(test_http_uses_the_native_client);
    SUMMA_TEST_RUN(test_https_uses_curl);
    SUMMA_TEST_RUN(test_secrets_stay_out_of_curl_argv);
    SUMMA_TEST_RUN(test_stream_parser_handles_awkward_chunks);
    SUMMA_TEST_RUN(test_missing_curl_says_how_to_install_it);
    SUMMA_TEST_RUN(test_bad_arguments_are_refused);
    static const char* const LEFTOVERS[] = {"curl", "argv", "stdin"};
    for (size_t i = 0u; i < sizeof(LEFTOVERS) / sizeof(LEFTOVERS[0]); ++i) {
        char file[300];
        snprintf(file, sizeof(file), "%s/%s", TMP_DIR, LEFTOVERS[i]);
        (void)unlink(file);
    }
    (void)rmdir(TMP_DIR);
    return summa_test_end();
}
