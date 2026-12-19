#define SUMMA_EXPR_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_EXPR_SCHEME_IMPLEMENTATION

#include <summa/expr/expr_scheme.h>
#include <summa/expr/expr_scheme.h> /* verify include & _ONCE guards */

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

void test_expr_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_expr_scheme_register(env));

        assert_scm_true(env,
                        "(let ((near? (lambda (a b) (< (abs (- a b)) 1e-9))) "
                        "      (batch (expr-eval-batch \"x^2 + y\" "
                        "                              '(((x . 1) (y . 2)) ((x . 3) (y . 4)))))) "
                        "  (and (near? (expr-eval \"2 + 3 * 4\") 14.0) "
                        "       (near? (expr-eval \"x * y + z\" '((x . 2) (\"y\" . 5) (z . 1))) 11.0) "
                        "       (near? (expr-eval \"if(x != 0, 10 / x, -1)\" '((x . 0))) -1.0) "
                        "       (near? (expr-eval \"sqrt(9) + ln(e)\") 4.0) "
                        "       (expr-valid? \"a + b * c\") "
                        "       (not (expr-valid? \"1 + * 2\")) "
                        "       (equal? (expr-vars \"x * y + x + sin(z)\") '(\"x\" \"y\" \"z\")) "
                        "       (= (length batch) 2) "
                        "       (near? (car batch) 3.0) "
                        "       (near? (cadr batch) 13.0)))");

        assert_scm_error(env, "(expr-eval \"1 + * 2\")");
        assert_scm_error(env, "(expr-eval \"1 / 0\")");
        assert_scm_error(env, "(expr-eval \"x\" '((x . \"bad\")))");
        assert_scm_error(env, "(expr-eval \"x\" '(123))");
        assert_scm_error(env, "(expr-vars \"1 +\")");
        assert_scm_error(env, "(expr-eval-batch \"x\" '(((x . 1)) . 2))");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("expr_scheme", argc, argv);
    SUMMA_TEST_RUN(test_expr_scheme_bindings);
    return summa_test_end();
}
