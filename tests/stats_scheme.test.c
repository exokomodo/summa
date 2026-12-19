#define SUMMA_STATS_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_STATS_SCHEME_IMPLEMENTATION

#include <summa/stats/stats_scheme.h>
#include <summa/stats/stats_scheme.h> /* verify include & _ONCE guards */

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

void test_stats_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_stats_scheme_register(env));

        assert_scm_true(env,
                        "(let ((near? (lambda (a b) (< (abs (- a b)) 1e-9))) "
                        "      (s (stats-summary '(9 1 5 3 7))) "
                        "      (fit (stats-linear-regression '(1 2 3 4 5) '(3 5 7 9 11))) "
                        "      (h (stats-histogram '(0 1 2.5 5 10) 5))) "
                        "  (and (= (cdr (assq 'count s)) 5) "
                        "       (near? (cdr (assq 'mean s)) 5.0) "
                        "       (near? (cdr (assq 'median s)) 5.0) "
                        "       (near? (cdr (assq 'iqr s)) 4.0) "
                        "       (near? (cdr (assq 'mad s)) 2.0) "
                        "       (near? (cdr (assq 'variance s)) 10.0) "
                        "       (near? (cdr (assq 'pop-variance s)) 8.0) "
                        "       (near? (stats-mean '(0 2 7)) 3.0) "
                        "       (near? (stats-variance '(0 2 7) 'sample) 13.0) "
                        "       (near? (stats-variance '(0 2 7) 'population) (/ 26.0 3.0)) "
                        "       (near? (stats-stddev '(1 3) 'population) 1.0) "
                        "       (near? (stats-median '(10 40 20 30)) 25.0) "
                        "       (near? (stats-quantile '(10 40 20 30) 0.75) 32.5) "
                        "       (near? (stats-mad '(10 40 20 30)) 10.0) "
                        "       (near? (stats-weighted-mean '(10 20 30) '(1 3 1)) 20.0) "
                        "       (near? (stats-trimmed-mean '(-100 2 4 6 8 1000) 0.2) 5.0) "
                        "       (near? (stats-covariance '(1 2 3 4 5) '(3 5 7 9 11) 'sample) 5.0) "
                        "       (near? (stats-covariance '(1 2 3 4 5) '(3 5 7 9 11) 'population) 4.0) "
                        "       (near? (stats-pearson '(1 2 3 4 5) '(3 5 7 9 11)) 1.0) "
                        "       (near? (stats-spearman '(1 2 3 4 5) '(1 8 27 64 125)) 1.0) "
                        "       (near? (cdr (assq 'slope fit)) 2.0) "
                        "       (near? (cdr (assq 'intercept fit)) 1.0) "
                        "       (near? (cdr (assq 'r-squared fit)) 1.0) "
                        "       (= (length (stats-sma '(1 2 3 4 5) 3)) 3) "
                        "       (near? (car (stats-sma '(1 2 3 4 5) 3)) 2.0) "
                        "       (near? (cadr (stats-ema '(1 2 3) 0.5)) 1.5) "
                        "       (near? (stats-mean (stats-zscore '(1 2 3 4 5) 'sample)) 0.0) "
                        "       (near? (stats-stddev (stats-zscore '(1 2 3 4 5) 'sample) 'sample) 1.0) "
                        "       (= (cdr (assq 'total h)) 5) "
                        "       (= (length (cdr (assq 'edges h))) 6) "
                        "       (= (length (cdr (assq 'counts h))) 5)))");

        assert_scm_error(env, "(stats-mean '())");
        assert_scm_error(env, "(stats-variance '(1 2) 'bad-mode)");
        assert_scm_error(env, "(stats-pearson '(1 2) '(1 2 3))");
        assert_scm_error(env, "(stats-pearson '(5 5 5) '(1 2 3))");
        assert_scm_error(env, "(stats-quantile '(1 2 3) 1.5)");
        assert_scm_error(env, "(stats-sma '(1 2 3) 0)");
        assert_scm_error(env, "(stats-ema '(1 2 3) 0.0)");
        assert_scm_error(env, "(stats-histogram '(1 2 3) 0)");
        assert_scm_error(env, "(stats-summary '(1 . 2))");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("stats_scheme", argc, argv);
    SUMMA_TEST_RUN(test_stats_scheme_bindings);
    return summa_test_end();
}
