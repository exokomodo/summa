#define SUMMA_FUZZY_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_FUZZY_SCHEME_IMPLEMENTATION

#include <summa/fuzzy/fuzzy_scheme.h>
#include <summa/fuzzy/fuzzy_scheme.h> /* verify include & _ONCE guards */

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

void test_fuzzy_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_fuzzy_scheme_register(env));

        assert_scm_true(env,
                        "(let* ((m (fuzzy-match \"abc\" \"a_b_x_abc\")) "
                        "       (rk (fuzzy-rank \"fb\" '(\"foobar\" \"fooBar\" \"foo_bar\" \"zzz\") '((limit . 2))))) "
                        "  (and (equal? (cdr (assoc 'positions m)) '(6 7 8)) "
                        "       (not (fuzzy-match \"xyz\" \"abc\")) "
                        "       (not (fuzzy-match \"FB\" \"foobar\")) "
                        "       (= (length rk) 2) "
                        "       (equal? (cdr (assoc 'item (car rk))) \"foo_bar\") "
                        "       (equal? (cdr (assoc 'item (cadr rk))) \"fooBar\")))");

        assert_scm_true(env,
                        "(and (= (fuzzy-levenshtein \"kitten\" \"sitting\") 3) "
                        "     (= (fuzzy-damerau \"teh\" \"the\") 1) "
                        "     (> (fuzzy-jaro-winkler \"MARTHA\" \"MARHTA\") 0.96) "
                        "     (= (fuzzy-trigram \"summa\" \"summa\") 1.0))");

        assert_scm_error(env, "(fuzzy-match 123 \"a\")");
        assert_scm_error(env, "(fuzzy-rank \"a\" '(1 2))");
        assert_scm_error(env, "(fuzzy-levenshtein \"a\" 42)");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("fuzzy_scheme", argc, argv);
    SUMMA_TEST_RUN(test_fuzzy_scheme_bindings);
    return summa_test_end();
}
