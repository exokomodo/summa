#define SUMMA_PDF_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_PDF_SCHEME_IMPLEMENTATION

#include <summa/pdf/pdf_scheme.h>
#include <summa/pdf/pdf_scheme.h> /* verify include & _ONCE guards */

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

void test_pdf_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_pdf_scheme_register(env));

        assert_scm_true(env,
                        "(and (= (length (pdf-fonts)) 14) "
                        "     (= (car (pdf-page-size 'letter)) 612.0) "
                        "     (= (cdr (pdf-page-size \"a4\")) 841.89))");

        assert_scm_true(env,
                        "(let* ((sz (pdf-page-size 'letter)) "
                        "       (bv (pdf-render "
                        "             (list "
                        "               (list (list (car sz) (cdr sz)) "
                        "                     '(save) "
                        "                     '(fill-rgb 0.1 0.4 0.8) "
                        "                     '(rect 50 700 100 40 #t #t) "
                        "                     '(circle 250 700 20 #t #f) "
                        "                     '(text \"Helvetica-Bold\" 16 50 650 \"Hello\") "
                        "                     '(text-wrapped \"Helvetica\" 11 50 620 120 14 \"Wrap this line\") "
                        "                     '(link 50 600 80 14 \"https://example.com\") "
                        "                     '(image-rgb 1 1 #u8(255 0 0) 200 600 20 20) "
                        "                     '(image-gray 1 1 #u8(128) 230 600 20 20) "
                        "                     '(restore))) "
                        "             '((title . \"Spec\") (author . \"Summa\"))))) "
                        "  (and (bytevector? bv) "
                        "       (> (bytevector-length bv) 200) "
                        "       (= (bytevector-u8-ref bv 0) 37) "
                        "       (= (bytevector-u8-ref bv 1) 80) "
                        "       (= (bytevector-u8-ref bv 2) 68) "
                        "       (= (bytevector-u8-ref bv 3) 70)))");

        assert_scm_error(env, "(pdf-page-size 'tabloid)");
        assert_scm_error(env, "(pdf-render '())");
        assert_scm_error(env, "(pdf-render '(((100 100) (bogus 1))))");
        assert_scm_error(env, "(pdf-render '(((100 100) (image-rgb 2 2 #u8(1 2 3) 0 0 10 10))))");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("pdf_scheme", argc, argv);
    SUMMA_TEST_RUN(test_pdf_scheme_bindings);
    return summa_test_end();
}
