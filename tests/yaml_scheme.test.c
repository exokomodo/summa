#define SUMMA_YAML_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_YAML_SCHEME_IMPLEMENTATION

#include <summa/yaml/yaml_scheme.h>
#include <summa/yaml/yaml_scheme.h> /* verify include & _ONCE guards */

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

void test_yaml_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_yaml_scheme_register(env));

        assert_scm_true(env,
                        "(let* ((doc (yaml-parse \"base: &b\\n  host: local\\nsvc:\\n  <<: *b\\n  port: 8080\\n  "
                        "tags: [a, b]\\n  ok: true\\n  nil: ~\\n\")) "
                        "       (svc (cdr (assoc \"svc\" doc))) "
                        "       (blk (yaml-emit doc)) "
                        "       (flw (yaml-emit doc '((flow? . #t)))) "
                        "       (rt1 (yaml-parse blk)) "
                        "       (rt2 (yaml-parse flw))) "
                        "  (and (string=? (cdr (assoc \"host\" svc)) \"local\") "
                        "       (= (cdr (assoc \"port\" svc)) 8080) "
                        "       (equal? (cdr (assoc \"tags\" svc)) #(\"a\" \"b\")) "
                        "       (eq? (cdr (assoc \"ok\" svc)) #t) "
                        "       (eq? (cdr (assoc \"nil\" svc)) 'null) "
                        "       (equal? (cdr (assoc \"svc\" rt1)) svc) "
                        "       (equal? (cdr (assoc \"svc\" rt2)) svc)))");

        assert_scm_true(env,
                        "(let ((docs (yaml-parse-all \"---\\n1\\n---\\n2\\n\"))) "
                        "  (and (= (length docs) 2) (= (car docs) 1) (= (cadr docs) 2) "
                        "       (yaml-valid? \"a: 1\\n\") "
                        "       (not (yaml-valid? \"a:\\n\\tb: 1\\n\"))))");

        assert_scm_error(env, "(yaml-parse \"x: *missing\\n\")");
        assert_scm_error(env, "(yaml-parse \"a:\\n\\tb: 1\\n\")");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("yaml_scheme", argc, argv);
    SUMMA_TEST_RUN(test_yaml_scheme_bindings);
    return summa_test_end();
}
