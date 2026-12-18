#define SUMMA_CSV_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_CSV_SCHEME_IMPLEMENTATION

#include <summa/csv/csv_scheme.h>
#include <summa/csv/csv_scheme.h> /* verify include & _ONCE guards */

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
        if (err.had)
            printf("  Scheme error for %s: %s\n", expr, err.message ? err.message : "unknown");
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

void test_csv_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_csv_scheme_register(env));

        assert_scm_true(env,
                        "(and (equal? (csv-parse \"a,\\\"b,c\\\",\\\"d\\\"\\\"e\\\"\\n1,2,3\\n\") "
                        "             '((\"a\" \"b,c\" \"d\\\"e\") (\"1\" \"2\" \"3\"))) "
                        "     (equal? (csv-parse \"# comment\\n;\\n x | y \\n\" "
                        "                        '((delimiter . #\\|) (comment . #\\#) "
                        "                          (skip-empty? . #t) (trim? . #t))) "
                        "             '((\";\") (\"x\" \"y\"))) "
                        "     (equal? (csv-parse \"name,age\\nAlice,30\\nBob,25\" '((header? . #t))) "
                        "             '(((\"name\" . \"Alice\") (\"age\" . \"30\")) "
                        "               ((\"name\" . \"Bob\") (\"age\" . \"25\")))))");

        assert_scm_true(env,
                        "(let ((p (csv-parse-headers \"c1,c2\\nv1,v2\\nv3,v4\"))) "
                        "  (and (equal? (car p) '(\"c1\" \"c2\")) "
                        "       (equal? (cdr p) '((\"v1\" \"v2\") (\"v3\" \"v4\")))))");

        assert_scm_true(env,
                        "(and (string=? (csv-format '((\"a\" \"b,c\") (1 #t))) \"a,\\\"b,c\\\"\\n1,true\\n\") "
                        "     (string=? (csv-format '(((\"name\" . \"Ada\") (\"expr\" . \"=1+1\")) "
                        "                              ((\"name\" . \"Lin\"))) "
                        "                            '((headers . (\"name\" \"expr\")) "
                        "                              (sanitize-formula? . #t) "
                        "                              (crlf? . #t))) "
                        "               \"name,expr\\r\\nAda,'=1+1\\r\\nLin,\\r\\n\") "
                        "     (string=? (csv-format '((\"x\" \"y\")) '((always-quote? . #t))) "
                        "               \"\\\"x\\\",\\\"y\\\"\\n\"))");

        assert_scm_true(env,
                        "(and (equal? (tsv-parse \"k\\tv\\na\\tb\") '((\"k\" \"v\") (\"a\" \"b\"))) "
                        "     (string=? (tsv-format '((\"k\" \"v\") (1 2))) \"k\\tv\\n1\\t2\\n\"))");

        assert_scm_error(env, "(csv-parse \"a,\\\"unclosed\")");
        assert_scm_error(env, "(csv-parse \"a,b\\n1\" '((strict? . #t)))");
        assert_scm_error(env, "(csv-format '((1 2)) '((delimiter . \"!!\")))");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("csv_scheme", argc, argv);
    SUMMA_TEST_RUN(test_csv_scheme_bindings);
    return summa_test_end();
}
