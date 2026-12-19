#define SUMMA_INI_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_INI_SCHEME_IMPLEMENTATION

#include <summa/ini/ini_scheme.h>
#include <summa/ini/ini_scheme.h> /* verify include & _ONCE guards */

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

void test_ini_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_ini_scheme_register(env));

        assert_scm_true(env,
                        "(let* ((doc (ini-parse \"[app]\\nname = demo\\npath = ${HOME}/x\\n\" "
                        "                       '((interpolate . #t) (env . ((\"HOME\" . \"/u\")))))) "
                        "       (txt (ini-write doc)) "
                        "       (rt (ini-parse txt))) "
                        "  (and (equal? (ini-get doc \"app\" \"name\") \"demo\") "
                        "       (equal? (ini-get doc \"app\" \"path\") \"/u/x\") "
                        "       (equal? (ini-get doc \"app\" \"missing\" \"fb\") \"fb\") "
                        "       (not (ini-get doc \"app\" \"missing\")) "
                        "       (equal? (ini-get rt \"app\" \"path\") \"/u/x\") "
                        "       (equal? (ini-expand doc \"app\" \"hi-${name}-${ENV}\" '((\"ENV\" . \"prod\"))) "
                        "               \"hi-demo-prod\")))");

        assert_scm_true(env,
                        "(let* ((e (dotenv-parse \"export A=hello\\nB=${A}_$WHO\\n\" '((\"WHO\" . \"world\")))) "
                        "       (out (dotenv-write e)) "
                        "       (rt (dotenv-parse out))) "
                        "  (and (equal? (cdr (assoc \"B\" e)) \"hello_world\") "
                        "       (equal? (cdr (assoc \"B\" rt)) \"hello_world\")))");

        assert_scm_error(env, "(ini-parse \"[bad\")");
        assert_scm_error(env, "(dotenv-parse \"A=$B\\nB=$A\\n\")");
        assert_scm_error(env, "(dotenv-parse \"X=${NEED:?err}\\n\")");
        assert_scm_error(env, "(ini-parse 123)");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("ini_scheme", argc, argv);
    SUMMA_TEST_RUN(test_ini_scheme_bindings);
    return summa_test_end();
}
