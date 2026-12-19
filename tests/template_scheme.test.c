#define SUMMA_TEMPLATE_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_TEMPLATE_SCHEME_IMPLEMENTATION

#include <summa/template/template_scheme.h>
#include <summa/template/template_scheme.h> /* verify include & _ONCE guards */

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

void test_template_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_tpl_scheme_register(env));

        assert_scm_true(env,
                        "(let ((out (template-render \"Hi {{name | upper}}! {{#tags}}[{{.}}]{{/tags}} {{> p}}\" "
                        "                            '((\"name\" . \"ada\") (\"msg\" . \"<ok>\") "
                        "                              (\"tags\" . #(\"c\" \"lisp\"))) "
                        "                            '((partials . ((\"p\" . \"<span>{{msg}}</span>\"))))))) "
                        "  (equal? out \"Hi ADA! [c][lisp] <span>&lt;ok&gt;</span>\"))");

        assert_scm_true(env,
                        "(let ((out (template-render \"{{x}}\" '((\"x\" . \"<b>\")) '((auto-escape? . #f))))) "
                        "  (equal? out \"<b>\"))");

        assert_scm_true(env,
                        "(and (template-valid? \"{{#a}}{{b}}{{/a}}\") "
                        "     (not (template-valid? \"{{#a}}{{/b}}\")) "
                        "     (not (template-valid? 42)) "
                        "     (equal? (template-escape-html \"<a & 'b'>\") \"&lt;a &amp; &#39;b&#39;&gt;\"))");

        assert_scm_error(env, "(template-render \"{{missing}}\" '() '((strict-vars? . #t)))");
        assert_scm_error(env, "(template-render 123 '())");
        assert_scm_error(env, "(template-render \"{{x}}\" '() 'bad)");
        assert_scm_error(env, "(template-escape-html 123)");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("template_scheme", argc, argv);
    SUMMA_TEST_RUN(test_template_scheme_bindings);
    return summa_test_end();
}
