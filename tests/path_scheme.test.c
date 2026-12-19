#define SUMMA_PATH_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_PATH_SCHEME_IMPLEMENTATION

#include <summa/path/path_scheme.h>
#include <summa/path/path_scheme.h> /* verify include & _ONCE guards */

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

void test_path_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_path_scheme_register(env));

        assert_scm_true(env,
                        "(and (equal? (path-clean \"/a/b/../c/./d\") \"/a/c/d\") "
                        "     (equal? (path-join \"/var\" \"log\" \"app.log\") \"/var/log/app.log\") "
                        "     (equal? (path-join \"C:/a\" \"b/../c\" 'windows) \"C:\\\\a\\\\c\") "
                        "     (equal? (path-join-safe \"/srv/app\" \"img/logo.png\") \"/srv/app/img/logo.png\") "
                        "     (equal? (path-dirname \"/a/b/c.txt\") \"/a/b\") "
                        "     (equal? (path-basename \"/a/b/c.txt\") \"c.txt\") "
                        "     (equal? (path-ext \"/a/b/c.txt\") \".txt\") "
                        "     (equal? (path-stem \"/a/b/c.txt\") \"c\") "
                        "     (equal? (path-with-ext \"a.c\" \"h\") \"a.h\") "
                        "     (path-abs? \"/usr/bin\") "
                        "     (not (path-abs? \"rel/dir\")) "
                        "     (equal? (path-relative \"/a/b/c\" \"/a/d\") \"../../d\") "
                        "     (equal? (path-common-prefix '(\"/var/log\" \"/var/logs\")) \"/var\") "
                        "     (path-within? \"/srv/app\" \"/srv/app/ok\") "
                        "     (not (path-within? \"/srv/app\" \"/srv/app2/no\")) "
                        "     (equal? (path-split \"/a/b/c\") '(\"/\" \"a\" \"b\" \"c\")))");

        assert_scm_error(env, "(path-join-safe \"/srv/app\" \"../secret\")");
        assert_scm_error(env, "(path-join-safe \"/srv/app\" \"/etc/passwd\")");
        assert_scm_error(env, "(path-relative \"/abs\" \"rel\")");
        assert_scm_error(env, "(path-clean \"x\" 'mac9)");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("path_scheme", argc, argv);
    SUMMA_TEST_RUN(test_path_scheme_bindings);
    return summa_test_end();
}
