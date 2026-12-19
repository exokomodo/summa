#define SUMMA_COLOR_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_COLOR_SCHEME_IMPLEMENTATION

#include <summa/color/color_scheme.h>
#include <summa/color/color_scheme.h> /* verify include & _ONCE guards */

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

void test_color_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_color_scheme_register(env));

        assert_scm_true(env,
                        "(let ((rp (color-parse \"rebeccapurple\"))) "
                        "  (and (equal? (color->hex rp) \"#663399\") "
                        "       (equal? (color->hex rp #t #t) \"#663399FF\") "
                        "       (equal? (color->css-rgb rp) \"rgb(102, 51, 153)\") "
                        "       (equal? (color->css-hsl rp) \"hsl(270, 50%, 40%)\") "
                        "       (equal? (color->hex (hsl->color (color->hsl rp))) \"#663399\") "
                        "       (equal? (color->hex (hsv->color (color->hsv rp))) \"#663399\") "
                        "       (equal? (color->hex (oklab->color (color->oklab rp))) \"#663399\") "
                        "       (equal? (color->hex (oklch->color (color->oklch rp))) \"#663399\")))");

        assert_scm_true(env,
                        "(and (< (abs (- (color-luminance \"#000\") 0.0)) 0.001) "
                        "     (< (abs (- (color-contrast \"#000\" \"#fff\") 21.0)) 0.01) "
                        "     (color-wcag-aa? \"#000\" \"#fff\") "
                        "     (color-wcag-aaa? \"#000\" \"#fff\") "
                        "     (equal? (color->hex (color-rotate-hue \"#ff0000\" 120)) \"#00ff00\") "
                        "     (equal? (color->hex (color-blend \"#ff0000\" \"#0000ff\" 'screen)) \"#ff00ff\") "
                        "     (= (length (color-mix \"#ff0000\" \"#0000ff\" 0.5)) 4))");

        assert_scm_error(env, "(color-parse \"#xyz\")");
        assert_scm_error(env, "(color-blend \"#000\" \"#fff\" 'bogus)");
        assert_scm_error(env, "(color-contrast \"#000\" 42)");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("color_scheme", argc, argv);
    SUMMA_TEST_RUN(test_color_scheme_bindings);
    return summa_test_end();
}
