#define SUMMA_CIDR_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_CIDR_SCHEME_IMPLEMENTATION

#include <summa/cidr/cidr_scheme.h>
#include <summa/cidr/cidr_scheme.h> /* verify include & _ONCE guards */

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

void test_cidr_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_cidr_scheme_register(env));

        assert_scm_true(
            env,
            "(let ((cls (ip-classify \"192.168.1.1\")) "
            "      (info (cidr-info \"192.168.1.5/24\"))) "
            "  (and (ip-valid? \"2001:db8::1\") "
            "       (not (ip-valid? \"01.2.3.4\")) "
            "       (equal? (ip-normalize \"2001:0DB8:0:0:1:0:0:1\") \"2001:db8::1:0:0:1\") "
            "       (equal? (ip-normalize \"0:0:0:0:0:ffff:c000:0280\") \"::ffff:192.0.2.128\") "
            "       (eq? (ip-family \"8.8.8.8\") 'ipv4) "
            "       (eq? (ip-family \"::1\") 'ipv6) "
            "       (cdr (assq 'private? cls)) "
            "       (not (cdr (assq 'global-unicast? cls))) "
            "       (cidr-valid? \"10.0.0.0/8\" #t) "
            "       (not (cidr-valid? \"10.0.0.1/8\" #t)) "
            "       (equal? (cdr (assq 'cidr info)) \"192.168.1.0/24\") "
            "       (equal? (cdr (assq 'last info)) \"192.168.1.255\") "
            "       (cidr-contains? \"10.0.0.0/8\" \"10.2.3.4\") "
            "       (cidr-contains? \"10.0.0.0/8\" \"10.2.0.0/16\") "
            "       (not (cidr-contains? \"10.0.0.0/8\" \"192.168.1.1\")) "
            "       (cidr-overlaps? \"10.0.0.0/24\" \"10.0.0.128/25\") "
            "       (equal? (cidr-split \"10.0.0.0/24\" 26) "
            "               '(\"10.0.0.0/26\" \"10.0.0.64/26\" \"10.0.0.128/26\" \"10.0.0.192/26\")) "
            "       (equal? (cidr-range \"192.168.1.1\" \"192.168.1.6\") "
            "               '(\"192.168.1.1/32\" \"192.168.1.2/31\" \"192.168.1.4/31\" \"192.168.1.6/32\")) "
            "       (equal? (cidr-coalesce '(\"10.0.0.0/25\" \"10.0.0.128/25\" \"10.0.1.0/24\")) "
            "               '(\"10.0.0.0/23\")) "
            "       (equal? (cidr-exclude \"10.0.0.0/24\" \"10.0.0.128/26\") "
            "               '(\"10.0.0.0/25\" \"10.0.0.192/26\"))))");

        assert_scm_error(env, "(ip-normalize \"not-an-ip\")");
        assert_scm_error(env, "(cidr-info \"10.0.0.1/24\" #t)");
        assert_scm_error(env, "(cidr-range \"10.0.0.1\" \"::1\")");
        assert_scm_error(env, "(cidr-split \"10.0.0.0/24\" 16)");
        assert_scm_error(env, "(cidr-coalesce '(\"bad\"))");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("cidr_scheme", argc, argv);
    SUMMA_TEST_RUN(test_cidr_scheme_bindings);
    return summa_test_end();
}
