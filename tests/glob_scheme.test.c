#define SUMMA_GLOB_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_GLOB_SCHEME_IMPLEMENTATION

#include <summa/glob/glob_scheme.h>
#include <summa/glob/glob_scheme.h> /* verify include & _ONCE guards */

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

void test_glob_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_glob_scheme_register(env));

        assert_scm_true(env,
                        "(and (glob-match? \"src/**/*.{c,h}\" \"src/core/app.h\") "
                        "     (not (glob-match? \"*.C\" \"main.c\")) "
                        "     (glob-match? \"*.C\" \"main.c\" '((case-insensitive? . #t))) "
                        "     (not (glob-match? \"**/x\" \".git/x\" '((period? . #t)))))");

        assert_scm_true(env,
                        "(and (equal? (glob-expand \"f{01..03}.{c,h}\") "
                        "             '(\"f01.c\" \"f01.h\" \"f02.c\" \"f02.h\" \"f03.c\" \"f03.h\")) "
                        "     (equal? (glob-filter \"*.{c,h}\" '(\"a.c\" \"b.rs\" \"c.h\" \"d/e.c\")) "
                        "             '(\"a.c\" \"c.h\")))");

        assert_scm_true(env,
                        "(let ((rules \"*.log\\n!keep.log\\nbuild/\\n\")) "
                        "  (and (gitignore-ignored? rules \"app.log\") "
                        "       (not (gitignore-ignored? rules \"keep.log\")) "
                        "       (gitignore-ignored? rules \"build\" #t) "
                        "       (gitignore-ignored? rules \"build/bin/app\")))");

        assert_scm_error(env, "(glob-match? 123 \"a\")");
        assert_scm_error(env, "(glob-expand \"{1..100}\" 5)");
        assert_scm_error(env, "(glob-filter \"*.c\" '(1 2))");
        assert_scm_error(env, "(gitignore-ignored? \"*.c\" \"a.c\" 'bad)");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("glob_scheme", argc, argv);
    SUMMA_TEST_RUN(test_glob_scheme_bindings);
    return summa_test_end();
}
