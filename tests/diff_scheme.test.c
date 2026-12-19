#define SUMMA_DIFF_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_DIFF_SCHEME_IMPLEMENTATION

#include <summa/diff/diff_scheme.h>
#include <summa/diff/diff_scheme.h> /* verify include & _ONCE guards */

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

void test_diff_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_diff_scheme_register(env));

        assert_scm_true(
            env,
            "(let* ((old \"a\\nb\\nc\\n\") "
            "       (new \"a\\nB\\nc\\nd\\n\") "
            "       (edits (diff-lines old new '((algo . patience)))) "
            "       (st (diff-stats old new '((context . 1)))) "
            "       (patch (diff-unified old new '((old-label . \"a/t\") (new-label . \"b/t\") (context . 1))))) "
            "  (and (pair? edits) "
            "       (= (cdr (assq 'equal st)) 2) "
            "       (= (cdr (assq 'deleted st)) 1) "
            "       (= (cdr (assq 'inserted st)) 2) "
            "       (= (cdr (assq 'hunks st)) 1) "
            "       (string=? (diff-apply old patch) new) "
            "       (string=? (diff-apply new patch #t) old)))");

        assert_scm_true(env,
                        "(let* ((base \"1\\n2\\n3\\n4\\n\") "
                        "       (ours \"ONE\\n2\\n3\\n4\\n\") "
                        "       (theirs \"1\\n2\\n3\\nFOUR\\n\") "
                        "       (m (diff-merge3 base ours theirs))) "
                        "  (and (eq? (cdr (assq 'clean? m)) #t) "
                        "       (= (cdr (assq 'conflicts m)) 0) "
                        "       (string=? (cdr (assq 'text m)) \"ONE\\n2\\n3\\nFOUR\\n\")))");

        assert_scm_true(env,
                        "(let* ((m (diff-merge3 \"a\\nb\\nc\\n\" \"a\\nX\\nc\\n\" \"a\\nY\\nc\\n\" "
                        "                       '((diff3? . #t) (ours-label . \"L\") (base-label . \"B\") "
                        "(theirs-label . \"R\"))))) "
                        "  (and (eq? (cdr (assq 'clean? m)) #f) "
                        "       (= (cdr (assq 'conflicts m)) 1) "
                        "       (string=? (cdr (assq 'text m)) "
                        "                 \"a\\n<<<<<<< L\\nX\\n||||||| B\\nb\\n=======\\nY\\n>>>>>>> R\\nc\\n\")))");

        assert_scm_error(env, "(diff-apply \"a\\n\" \"@@ bad @@\\n\")");
        assert_scm_error(env, "(diff-apply \"actual\\n\" \"@@ -1,1 +1,1 @@\\n-expected\\n+new\\n\")");
        assert_scm_error(env, "(diff-lines \"a\" \"b\" '((algo . unknown)))");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("diff_scheme", argc, argv);
    SUMMA_TEST_RUN(test_diff_scheme_bindings);
    return summa_test_end();
}
