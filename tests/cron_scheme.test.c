#define SUMMA_CRON_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_CRON_SCHEME_IMPLEMENTATION

#include <summa/cron/cron_scheme.h>
#include <summa/cron/cron_scheme.h> /* verify include & _ONCE guards */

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

void test_cron_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_cron_scheme_register(env));

        assert_scm_true(env,
                        "(and (cron-valid? \"0 9 * * MON-FRI\") "
                        "     (not (cron-valid? \"*/15 0 9 * * *\")) "
                        "     (cron-valid? \"*/15 0 9 * * *\" #t) "
                        "     (cron-matches? \"@daily\" \"2026-06-15T00:00:00Z\") "
                        "     (not (cron-matches? \"@daily\" \"2026-06-15T00:01:00Z\")))");

        assert_scm_true(env,
                        "(let* ((nxt (cron-next \"0 0 29 2 *\" \"2096-02-29T00:00:00Z\")) "
                        "       (prv (cron-prev \"0 0 29 2 *\" nxt)) "
                        "       (seq (cron-next-n \"@hourly\" \"2026-01-01T22:30:00Z\" 2))) "
                        "  (and (equal? (cron-format-utc nxt) \"2104-02-29T00:00:00Z\") "
                        "       (equal? (cron-format-utc prv) \"2096-02-29T00:00:00Z\") "
                        "       (= (length seq) 2) "
                        "       (= (car seq) (cron-parse-utc \"2026-01-01T23:00:00Z\")) "
                        "       (= (cadr seq) (cron-parse-utc \"2026-01-02T00:00:00Z\"))))");

        assert_scm_error(env, "(cron-next \"0 0 30 2 *\" \"2026-01-01T00:00:00Z\")");
        assert_scm_error(env, "(cron-parse-utc \"bad\")");
        assert_scm_error(env, "(cron-matches? \"@daily\" 'bad)");
        assert_scm_error(env, "(cron-next-n \"@daily\" 0 -1)");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("cron_scheme", argc, argv);
    SUMMA_TEST_RUN(test_cron_scheme_bindings);
    return summa_test_end();
}
