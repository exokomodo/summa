#define SUMMA_TIME_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_TIME_SCHEME_IMPLEMENTATION

#include <summa/time/time_scheme.h>
#include <summa/time/time_scheme.h> /* verify include & _ONCE guards */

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

void test_time_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_time_scheme_register(env));

        assert_scm_true(env,
                        "(and (> (time-now-ms) 1577836800000) "
                        "     (> (time-now-us) (time-now-ms)) "
                        "     (string? (time-now-rfc3339)) "
                        "     (string? (time-now-rfc3339 6)) "
                        "     (integer? (time-monotonic-ns)) "
                        "     (number? (time-monotonic-ms)))");

        assert_scm_true(env,
                        "(let* ((t0 (time-monotonic-ns)) "
                        "       (_ (time-sleep-ms 2)) "
                        "       (t1 (time-monotonic-ns))) "
                        "  (>= t1 t0))");

        assert_scm_true(env,
                        "(let* ((s (time-format-rfc3339 784111777 500000000 -28800 3)) "
                        "       (p (time-parse-rfc3339 s)) "
                        "       (hd (time-format-http-date 784111777))) "
                        "  (and (string=? s \"1994-11-06T00:49:37.500-08:00\") "
                        "       (= (cdr (assq 'sec p)) 784111777) "
                        "       (= (cdr (assq 'nsec p)) 500000000) "
                        "       (= (cdr (assq 'year p)) 1994) "
                        "       (= (cdr (assq 'offset-sec p)) -28800) "
                        "       (not (time-parse-rfc3339 \"invalid\")) "
                        "       (string=? hd \"Sun, 06 Nov 1994 08:49:37 GMT\") "
                        "       (= (time-parse-http-date hd) 784111777) "
                        "       (= (time-parse-http-date \"Sunday, 06-Nov-94 08:49:37 GMT\") 784111777) "
                        "       (not (time-parse-http-date \"bad date\"))))");

        assert_scm_true(env,
                        "(and (= (duration-parse \"1m30s\") 90000000000) "
                        "     (string=? (duration-format 90000000000) \"1m30s\") "
                        "     (string=? (duration-format -250000000) \"-250ms\") "
                        "     (not (duration-parse \"bad-dur\")) "
                        "     (time-leap-year? 2024) "
                        "     (not (time-leap-year? 1900)) "
                        "     (= (time-days-in-month 2024 2) 29) "
                        "     (= (time-days-in-month 2025 2) 28))");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("time_scheme", argc, argv);
    SUMMA_TEST_RUN(test_time_scheme_bindings);
    return summa_test_end();
}
