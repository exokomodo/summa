#define SUMMA_TRIE_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_TRIE_SCHEME_IMPLEMENTATION

#include <summa/trie/trie_scheme.h>
#include <summa/trie/trie_scheme.h> /* verify include & _ONCE guards */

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

void test_trie_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_trie_scheme_register(env));

        assert_scm_true(env,
                        "(let ((routes '((\"/\" . 1) (\"/api\" . 2) (\"/api/v2\" . 3))) "
                        "      (ms (ac-search '(\"he\" \"she\" \"his\" \"hers\") \"ushers\")) "
                        "      (first (ac-find-first '(\"he\" \"she\" \"hers\") \"ushers\"))) "
                        "  (and (equal? (trie-sort '(\"ruber\" \"romane\" \"ruber\" \"alpha\")) "
                        "               '(\"alpha\" \"romane\" \"ruber\")) "
                        "       (equal? (trie-prefix-keys '(\"rubicon\" \"romane\" \"ruber\" \"rubicundus\") \"rub\") "
                        "               '(\"ruber\" \"rubicon\" \"rubicundus\")) "
                        "       (equal? (trie-prefix-lookup routes \"/api\") "
                        "               '((\"/api\" . 2) (\"/api/v2\" . 3))) "
                        "       (equal? (trie-longest-prefix routes \"/api/v2/users\") '(\"/api/v2\" . 3)) "
                        "       (not (trie-longest-prefix routes \"relative\")) "
                        "       (= (length ms) 3) "
                        "       (equal? (cdr (assq 'match (car ms))) \"she\") "
                        "       (equal? (cdr (assq 'match (cadr ms))) \"he\") "
                        "       (equal? (cdr (assq 'match (caddr ms))) \"hers\") "
                        "       (ac-contains? '(\"he\" \"she\") \"ushers\") "
                        "       (not (ac-contains? '(\"xyz\") \"ushers\")) "
                        "       (not (ac-contains? '() \"ushers\")) "
                        "       (= (ac-count '(\"a\" \"aa\" \"aaa\") \"aaaa\") 9) "
                        "       (equal? (cdr (assq 'match first)) \"she\") "
                        "       (not (ac-find-first '(\"xyz\") \"ushers\"))))");

        assert_scm_error(env, "(ac-search '(\"\") \"abc\")");
        assert_scm_error(env, "(ac-search '(123) \"abc\")");
        assert_scm_error(env, "(trie-sort '(\"a\" . \"b\"))");
        assert_scm_error(env, "(trie-longest-prefix '((\"a\" . \"not-int\")) \"abc\")");
        assert_scm_error(env, "(trie-prefix-keys '(\"a\"))");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("trie_scheme", argc, argv);
    SUMMA_TEST_RUN(test_trie_scheme_bindings);
    return summa_test_end();
}
