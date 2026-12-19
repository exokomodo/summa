#define SUMMA_SEMVER_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_SEMVER_SCHEME_IMPLEMENTATION

#include <summa/semver/semver_scheme.h>
#include <summa/semver/semver_scheme.h> /* verify include & _ONCE guards */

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

void test_semver_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_semver_scheme_register(env));

        assert_scm_true(env,
                        "(and (semver-valid? \"1.2.3-alpha.1+b1\") "
                        "     (not (semver-valid? \"v1.2.3\")) "
                        "     (not (semver-valid? 42)))");

        assert_scm_true(env,
                        "(let ((v (semver-parse \"1.2.3-rc.2+exp.1\"))) "
                        "  (and (= (cdr (assoc 'major v)) 1) "
                        "       (= (cdr (assoc 'minor v)) 2) "
                        "       (= (cdr (assoc 'patch v)) 3) "
                        "       (equal? (cdr (assoc 'prerelease v)) '(\"rc\" 2)) "
                        "       (equal? (cdr (assoc 'build v)) '(\"exp\" \"1\"))))");

        assert_scm_true(env,
                        "(and (= (semver-compare \"1.0.0-alpha\" \"1.0.0\") -1) "
                        "     (= (semver-compare \"1.0.0+a\" \"1.0.0+b\") 0) "
                        "     (semver-satisfies? \"1.4.2\" \"^1.2.0\") "
                        "     (not (semver-satisfies? \"1.4.2-alpha\" \"^1.2.0\")) "
                        "     (semver-satisfies? \"1.4.2-alpha\" \"^1.2.0\" #t) "
                        "     (equal? (semver-bump \"1.2.3\" 'minor) \"1.3.0\") "
                        "     (equal? (semver-sort '(\"2.0.0\" \"1.0.0-alpha\" \"1.0.0\")) "
                        "             '(\"1.0.0-alpha\" \"1.0.0\" \"2.0.0\")) "
                        "     (equal? (semver-max-satisfying '(\"1.0.0\" \"1.9.0\" \"2.0.0\") \"^1.0.0\") \"1.9.0\") "
                        "     (not (semver-max-satisfying '(\"2.0.0\") \"^1.0.0\")))");

        assert_scm_error(env, "(semver-parse \"bad\")");
        assert_scm_error(env, "(semver-bump \"1.2.3\" 'invalid)");
        assert_scm_error(env, "(semver-satisfies? \"1.2.3\" \"1.2.3-01\")");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("semver_scheme", argc, argv);
    SUMMA_TEST_RUN(test_semver_scheme_bindings);
    return summa_test_end();
}
