#define _POSIX_C_SOURCE 200809L
#define SUMMA_TEST_IMPLEMENTATION
#include <bred/bred_editor.h>
#include <bred/bred_scheme.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/test/test.h>

typedef struct {
    KmEngine*   engine;
    BredEditor* ed;
} ScopedEditor;

static ScopedEditor make_editor(void) {
    const ScopedEditor s = {.engine = calloc(1u, sizeof(KmEngine)), .ed = calloc(1u, sizeof(BredEditor))};
    SUMMA_TEST_ASSERT(s.engine && s.ed && km_engine_init(s.engine, 320, 240, 1));
    const BredInitOptions opts = {.no_init = true};
    SUMMA_TEST_ASSERT(bred_editor_init_with_options(s.ed, s.engine, &opts));
    return s;
}

static void free_editor(ScopedEditor s) {
    bred_editor_free(s.ed);
    km_engine_free(s.engine);
    free(s.ed);
    free(s.engine);
}

#define SCOPED_EDITOR(var) SUMMA_TEST_SCOPED_VALUE(ScopedEditor, var, make_editor(), free_editor)

static void expect_eval(BredEditor* ed, const char* expr, const char* want) {
    char       out[1024] = {0};
    const bool ok        = bred_editor_eval_cstr(ed, expr, out, sizeof(out));
    if (!ok || strcmp(out, want) != 0)
        printf("  %s\n    => %s\n", expr, out);
    SUMMA_TEST_ASSERT(ok);
    SUMMA_TEST_ASSERT_EQ_STR(want, out);
}

typedef struct {
    const char* lib;
    const char* expr; /* evaluates to #t */
} LibCase;

static const LibCase LIBS[] = {
    {"(summa base)", "(equal? (base64-encode \"foobar\") \"Zm9vYmFy\")"},
    {"(summa bloom)", "(let ((b (make-bloom 100 0.01 42))) (bloom-add! b \"a\") (bloom-contains? b \"a\"))"},
    {"(summa cbor)", "(equal? (cbor-decode (cbor-encode '(1 2))) '(1 2))"},
    {"(summa cidr)", "(cidr-contains? \"10.0.0.0/8\" \"10.1.2.3\")"},
    {"(summa color)", "(equal? (color->hex (color-parse \"rebeccapurple\")) \"#663399\")"},
    {"(summa cron)", "(cron-valid? \"0 9 * * MON-FRI\")"},
    {"(summa crypto cose)", "(bytevector? (cose-sign1-ed25519 \"msg\" (make-bytevector 32 7)))"},
    {"(summa crypto)",
     "(equal? (hex-encode (sha256 \"abc\")) \"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\")"},
    {"(summa csv)", "(equal? (csv-parse \"a,b\\n1,2\\n\") '((\"a\" \"b\") (\"1\" \"2\")))"},
    {"(summa diff)", "(string? (diff-unified \"a\\n\" \"b\\n\"))"},
    {"(summa dns)", "(= (dns-type->number 'AAAA) 28)"},
    {"(summa dron)", "(equal? (dron-decode (dron-encode '(1 2))) '(1 2))"},
    {"(summa expr)", "(= (expr-eval \"2 + 3 * 4\") 14)"},
    {"(summa fuzzy)", "(= (fuzzy-levenshtein \"kitten\" \"sitting\") 3)"},
    {"(summa glob)", "(glob-match? \"src/**/*.c\" \"src/core/app.c\")"},
    {"(summa graph)", "(equal? (graph-toposort '(\"a\" \"b\") '((\"a\" \"b\" 1))) '(\"a\" \"b\"))"},
    {"(summa http client)", "(let ((c (make-http-client))) (pair? (http-client-stats c)))"},
    {"(summa http)", "(procedure? (router->handler (make-http-router)))"},
    {"(summa ini)", "(equal? (ini-get (ini-parse \"[a]\\nb = c\\n\") \"a\" \"b\") \"c\")"},
    {"(summa json)", "(equal? (string->json (json->string '((\"a\" . (1 2))))) '((\"a\" 1 2)))"},
    {"(summa kv)", "(let ((db (kv-open))) (kv-put! db \"k\" \"v\") (equal? (kv-get db \"k\") \"v\"))"},
    {"(summa log)", "(let ((l (make-logger '((name . \"t\") (level . warn))))) (eq? (logger-level l) 'warn))"},
    {"(summa markdown)", "(equal? (markdown->html \"**hi**\\n\") \"<p><strong>hi</strong></p>\\n\")"},
    {"(summa mime)", "(equal? (mime-from-extension \"icon.png\") \"image/png\")"},
    {"(summa msgpack)", "(equal? (msgpack-decode (msgpack-encode '(1 2))) '(1 2))"},
    {"(summa otp)", "(string? (otp-secret->base32 #u8(1 2 3 4 5)))"},
    {"(summa path)", "(equal? (path-clean \"a/./b/../c\") \"a/c\")"},
    {"(summa pdf)", "(= (length (pdf-fonts)) 14)"},
    {"(summa qrcode)", "(string? (qr->svg \"HI\"))"},
    {"(summa regex)", "(equal? (regex-find \"(\\\\w+)@(\\\\w+)\" \"to: me@home\") '(\"me@home\" \"me\" \"home\"))"},
    {"(summa rhema)", "(equal? (rhema-query '((edge a b)) '() '(edge a ?x)) '((edge a b)))"},
    {"(summa semver)", "(semver-satisfies? \"1.2.3\" \"^1.0.0\")"},
    {"(summa sql)",
     "(let ((db (sql-open \":memory:\"))) (sql-exec! db \"CREATE TABLE t (id INTEGER);\") (sql-close! db) #t)"},
    {"(summa sqlite)",
     "(let* ((db (sqlite3-open \":memory:\")) (q (car (sqlite3-prepare-v2 db \"SELECT 6 * 7\"))))"
     "  (sqlite3-step q) (= (sqlite3-column-int q 0) 42))"},
    {"(summa stats)", "(= (stats-mean '(1 2 3)) 2)"},
    {"(summa tar)", "(not (tar-path-safe? \"../escape\"))"},
    {"(summa template)", "(equal? (template-render \"Hi {{n}}\" '((\"n\" . \"ada\"))) \"Hi ada\")"},
    {"(summa time)", "(> (time-now-ms) 1577836800000)"},
    {"(summa toml)", "(equal? (toml-get (toml-parse \"a = 1\\n\") \"a\") 1)"},
    {"(summa trie)", "(ac-contains? '(\"he\" \"she\") \"ushers\")"},
    {"(summa url)", "(equal? (cdr (assq 'host (url-parse \"https://a.dev/x\"))) \"a.dev\")"},
    {"(summa uuid)", "(uuid-valid? (uuid-v4))"},
    {"(summa worker-pool)", "(= (future-get (worker-pool-submit (make-worker-pool 1) + 1 2)) 3)"},
    {"(summa xml)", "(xml-valid? \"<ok/>\")"},
    {"(summa yaml)", "(equal? (yaml-parse \"a: 1\\n\") '((\"a\" . 1)))"},
};

static void test_every_library_imports_and_runs(void) {
    SCOPED_EDITOR(s) {
        /* The bindings must not leak into the global environment on their own. */
        char out[256] = {0};
        SUMMA_TEST_ASSERT(!bred_editor_eval_cstr(s.ed, "string->json", out, sizeof(out)));
        for (size_t i = 0; i < sizeof(LIBS) / sizeof(LIBS[0]); ++i) {
            char src[640] = {0};
            snprintf(src, sizeof(src), "(import %s) %s", LIBS[i].lib, LIBS[i].expr);
            expect_eval(s.ed, src, "#t");
        }
        /* A failed registration would only be a line in *messages*. */
        const BredBuffer* log = &s.ed->buffers[bred_editor_find_buffer(s.ed, "*messages*")];
        for (size_t i = 0; i < log->line_count; ++i)
            SUMMA_TEST_ASSERT(strstr(log->lines[i].text, "Failed to register") == nullptr);
    }
}

static void test_libraries_work_inside_define_library(void) {
    SCOPED_EDITOR(s) {
        expect_eval(s.ed,
                    "(define-library (my ext) (export host-of)"
                    "  (import (scheme base) (prefix (summa url) u:))"
                    "  (begin (define (host-of s) (cdr (assq 'host (u:url-parse s))))))"
                    "(import (my ext)) (host-of \"http://example.com/\")",
                    "\"example.com\"");
    }
}

static void test_http_request_can_be_polled_without_blocking(void) {
    SCOPED_EDITOR(s) {
        expect_eval(s.ed,
                    "(import (summa http) (summa http client) (summa time))"
                    "(define srv (make-web-server (list (cons 'port 0) (cons 'workers 1) (cons 'handler"
                    "  (lambda (req) (http-response-json '((\"ok\" . #t))))))))"
                    "(web-server-start! srv)",
                    "#t");
        expect_eval(s.ed,
                    "(define cli (make-http-client))"
                    "(define got #f)"
                    "(define req (http-client-submit! cli"
                    "  (string-append \"http://127.0.0.1:\" (number->string (web-server-port srv)) \"/\")"
                    "  (list (cons 'on-complete (lambda (r) (set! got (http-response-body r)))))))"
                    "(let loop ((n 0))"
                    "  (cond ((http-client-ready? req) (http-client-wait! req) got)"
                    "        ((> n 5000) 'timeout)"
                    "        (else (time-sleep-ms 2) (loop (+ n 1)))))",
                    "\"{\"ok\":true}\"");
    }
}

static void test_worker_pool_takes_a_closure_from_the_editor(void) {
    SCOPED_EDITOR(s) {
        expect_eval(s.ed,
                    "(import (summa worker-pool))"
                    "(define pool (make-worker-pool 1))"
                    "(define factor 6)"
                    "(future-get (worker-pool-submit-thunk pool (lambda () (* factor 7))))",
                    "42");
    }
}

/* Teardown runs with a server, a request holding a closure, and a pool still open. */
static void test_editor_frees_handles_left_open(void) {
    for (int round = 0; round < 2; ++round) {
        SCOPED_EDITOR(s) {
            expect_eval(s.ed,
                        "(import (summa http) (summa http client) (summa worker-pool))"
                        "(define pool (make-worker-pool 1))"
                        "(define srv (make-web-server (list (cons 'port 0) (cons 'workers 1) (cons 'handler"
                        "  (lambda (req) (http-response 200 \"hi\"))))))"
                        "(web-server-start! srv)"
                        "(define req (http-client-submit! (make-http-client)"
                        "  (string-append \"http://127.0.0.1:\" (number->string (web-server-port srv)) \"/\")"
                        "  (list (cons 'on-complete (lambda (r) srv)))))"
                        "(pair? req)",
                        "#t");
        }
    }
}

static void free_file_text(char* text) {
    free(text);
}
typedef char* FileText;

static char* read_text(const char* path) {
    FILE* f    = fopen(path, "rb");
    char* text = calloc(1u, 1u << 17);
    SUMMA_TEST_ASSERT(f != nullptr && text != nullptr);
    if (f && text)
        SUMMA_TEST_ASSERT(fread(text, 1u, (1u << 17) - 1u, f) > 0u);
    if (f)
        fclose(f);
    return text;
}

static void test_guide_lists_every_library(void) {
    SUMMA_TEST_SCOPED_VALUE(FileText, text, read_text("bred/lisp/EXTENDING.md"), free_file_text) {
        for (size_t i = 0; i < sizeof(LIBS) / sizeof(LIBS[0]); ++i) {
            char cell[64] = {0};
            snprintf(cell, sizeof(cell), "| `%s`", LIBS[i].lib);
            if (!strstr(text, cell))
                printf("  missing from EXTENDING.md: %s\n", LIBS[i].lib);
            SUMMA_TEST_ASSERT(strstr(text, cell) != nullptr);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("bred_scheme_libs", argc, argv);
    SUMMA_TEST_RUN(test_every_library_imports_and_runs);
    SUMMA_TEST_RUN(test_libraries_work_inside_define_library);
    SUMMA_TEST_RUN(test_http_request_can_be_polled_without_blocking);
    SUMMA_TEST_RUN(test_worker_pool_takes_a_closure_from_the_editor);
    SUMMA_TEST_RUN(test_editor_frees_handles_left_open);
    SUMMA_TEST_RUN(test_guide_lists_every_library);
    return summa_test_end();
}
