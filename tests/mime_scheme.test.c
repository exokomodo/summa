#define SUMMA_MIME_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_MIME_SCHEME_IMPLEMENTATION

#include <summa/mime/mime_scheme.h>
#include <summa/mime/mime_scheme.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>

typedef SummaSchemeEnvironment ScopedScmEnv;
static void                    destroy_scoped_env(ScopedScmEnv e) {
    if (e) {
        summa_scheme_environment_release(e);
        summa_scheme_collect_cycles();
    }
}
#define SCOPED_SCM_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedScmEnv, var, summa_scheme_environment_make_global(), destroy_scoped_env)

static void destroy_scoped_scm_val(SummaSchemeValue v) {
    summa_scheme_value_free(&v);
}
#define SCOPED_SCM_VAL(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, summa_make_scheme_unspecified(), destroy_scoped_scm_val)

static void assert_scm_true(SummaSchemeEnvironment env, const char* expr) {
    SCOPED_SCM_VAL(res) {
        SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &res);
        if (err.had) {
            printf("  Scheme error for %s: %s\n", expr, err.message ? err.message : "unknown");
        }
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && summa_scheme_truthy(&res));
    }
}

static void assert_scm_error(SummaSchemeEnvironment env, const char* expr) {
    SCOPED_SCM_VAL(res) {
        SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &res);
        SUMMA_TEST_ASSERT(err.had);
    }
}

void test_mime_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_mime_scheme_register(env));

        assert_scm_true(env,
                        "(and (equal? (mime-from-extension \"a/b/icon.png\") \"image/png\") "
                        "     (equal? (mime-extension-for-type \"application/json; charset=utf-8\") \"json\") "
                        "     (not (mime-extension-for-type \"x/unknown\")) "
                        "     (equal? (mime-sniff #u8(#x89 #x50 #x4e #x47 #x0d #x0a #x1a #x0a)) \"image/png\") "
                        "     (equal? (mime-sniff \"<!doctype html>\") \"text/html; charset=utf-8\"))");

        assert_scm_true(env,
                        "(let ((mt (mime-parse-media-type \"text/plain; charset=utf-8\")) "
                        "      (cd (mime-parse-disposition \"attachment; filename*=UTF-8''a%20b.txt\"))) "
                        "  (and (equal? (cdr (assoc 'type mt)) \"text\") "
                        "       (equal? (cdr (assoc 'subtype mt)) \"plain\") "
                        "       (equal? (cdr (assoc \"charset\" (cdr (assoc 'params mt)))) \"utf-8\") "
                        "       (equal? (cdr (assoc 'filename cd)) \"a b.txt\")))");

        assert_scm_true(env,
                        "(let* ((enc (mime-qp-encode \"a=b c\")) "
                        "       (dec (mime-qp-decode enc)) "
                        "       (w (mime-encode-word \"caf\xc3\xa9\" #t)) "
                        "       (uw (mime-decode-words w))) "
                        "  (and (equal? dec #u8(97 61 98 32 99)) "
                        "       (equal? uw \"caf\xc3\xa9\")))");

        assert_scm_true(env,
                        "(let* ((wire (mime-multipart-write "
                        "               '(((name . \"k\") (body . \"v\")) "
                        "                 ((name . \"f\") (filename . \"b.bin\") "
                        "                  (content-type . \"application/octet-stream\") "
                        "                  (body . #u8(0 1 2 255)))) "
                        "               \"b123\")) "
                        "       (parts (mime-multipart-parse wire \"b123\"))) "
                        "  (and (= (length parts) 2) "
                        "       (equal? (cdr (assoc 'body (car parts))) #u8(118)) "
                        "       (equal? (cdr (assoc 'filename (cadr parts))) \"b.bin\") "
                        "       (equal? (cdr (assoc 'body (cadr parts))) #u8(0 1 2 255))))");

        assert_scm_error(env, "(mime-parse-media-type \"bad\")");
        assert_scm_error(env, "(mime-qp-decode \"=ZZ\")");
        assert_scm_error(env, "(mime-multipart-parse \"no boundary\" \"b1\")");
        assert_scm_error(env, "(mime-from-extension 42)");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("mime_scheme", argc, argv);
    SUMMA_TEST_RUN(test_mime_scheme_bindings);
    return summa_test_end();
}
