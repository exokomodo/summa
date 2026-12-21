#define SUMMA_REGEX_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_REGEX_SCHEME_IMPLEMENTATION

#include <summa/regex/regex_scheme.h>
#include <summa/regex/regex_scheme.h> /* verify include & _ONCE guards */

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

static void test_regex_scheme_matches_and_captures(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(summa_regex_scheme_register(env));
        assert_scm_true(env,
                        "(and (regex-valid? \"a+\") (not (regex-valid? \"a(\")) "
                        "     (regex-match? \"b+\" \"abbc\") (not (regex-match? \"^b\" \"abbc\")))");
        assert_scm_true(env,
                        "(and (equal? (regex-find \"(a)|(b)\" \"xb\") '(\"b\" #f \"b\")) "
                        "     (not (regex-find \"z\" \"abc\")) "
                        "     (equal? (regex-find \"\" \"\") '(\"\")))");
        assert_scm_true(env,
                        "(and (equal? (regex-find-all \"[0-9]+\" \"1, 22, 333\") '((\"1\") (\"22\") (\"333\"))) "
                        "     (null? (regex-find-all \"z\" \"abc\")))");
        assert_scm_true(env, "(equal? (regex-replace-all \"(\\\\w+)=(\\\\w+)\" \"a=1 b=2\" \"$2=$1\") \"1=a 2=b\")");
    }
}

static void test_regex_scheme_flags(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(summa_regex_scheme_register(env));
        assert_scm_true(env,
                        "(and (not (regex-match? \"ABC\" \"abc\")) (regex-match? \"ABC\" \"abc\" 'icase) "
                        "     (= (length (regex-find-all \"^.\" \"a\\nb\" 'multiline)) 2) "
                        "     (regex-match? \"A.B\" \"a\\nb\" 'dotall 'icase))");
    }
}

static void test_regex_scheme_errors(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(summa_regex_scheme_register(env));
        assert_scm_error(env, "(regex-match? \"a(\" \"a\")");
        assert_scm_error(env, "(regex-match? \"a\")");
        assert_scm_error(env, "(regex-match? \"a\" 1)");
        assert_scm_error(env, "(regex-match? \"a\" \"a\" 'nope)");
        assert_scm_error(env, "(regex-find \"a\\x0;b\" \"a\")");
        assert_scm_error(env, "(regex-replace-all \"a\" \"a\\x0;b\" \"c\")");
    }
    SUMMA_TEST_ASSERT(!summa_regex_scheme_register(nullptr));
}

int main(int argc, char** argv) {
    summa_test_begin("regex_scheme", argc, argv);
    SUMMA_TEST_RUN(test_regex_scheme_matches_and_captures);
    SUMMA_TEST_RUN(test_regex_scheme_flags);
    SUMMA_TEST_RUN(test_regex_scheme_errors);
    return summa_test_end();
}
