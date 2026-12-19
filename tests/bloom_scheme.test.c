#define SUMMA_BLOOM_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_BLOOM_SCHEME_IMPLEMENTATION

#include <summa/bloom/bloom_scheme.h>
#include <summa/bloom/bloom_scheme.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>

typedef SummaSchemeEnvironment ScopedScmEnv;
static void                    destroy_scoped_env(ScopedScmEnv e) {
    summa_bloom_scheme_close_all();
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

void test_bloom_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_bloom_scheme_register(env));

        assert_scm_true(env,
                        "(let* ((a (make-bloom 500 0.01 42)) "
                        "       (b (make-bloom 500 0.01 42)) "
                        "       (u (make-bloom 500 0.01 42))) "
                        "  (bloom-add! a \"alpha\") "
                        "  (bloom-add! a #u8(1 2 3)) "
                        "  (bloom-add! u \"alpha\") "
                        "  (bloom-add! b \"beta\") "
                        "  (bloom-add! b #u8(1 2 3)) "
                        "  (bloom-union! u b) "
                        "  (bloom-intersect! a b) "
                        "  (let* ((bv (bloom->bytevector u)) "
                        "         (rt (bytevector->bloom bv)) "
                        "         (ok (and (bloom-contains? u \"alpha\") "
                        "                  (bloom-contains? u \"beta\") "
                        "                  (bloom-contains? rt #u8(1 2 3)) "
                        "                  (bloom-contains? a #u8(1 2 3)) "
                        "                  (> (bloom-estimate-count rt) 1.0) "
                        "                  (> (bloom-fill-ratio rt) 0.0)))) "
                        "    (bloom-free! rt) "
                        "    (bloom-free! u) "
                        "    (bloom-free! b) "
                        "    (bloom-free! a) "
                        "    ok))");

        assert_scm_true(env,
                        "(let ((c (make-counting-bloom 200 0.01 7))) "
                        "  (counting-bloom-add! c \"x\") "
                        "  (counting-bloom-add! c \"x\") "
                        "  (let* ((r1 (counting-bloom-remove! c \"x\")) "
                        "         (still (counting-bloom-contains? c \"x\")) "
                        "         (r2 (counting-bloom-remove! c \"x\")) "
                        "         (gone (not (counting-bloom-contains? c \"x\"))) "
                        "         (r3 (not (counting-bloom-remove! c \"x\")))) "
                        "    (counting-bloom-free! c) "
                        "    (and r1 still r2 gone r3)))");

        assert_scm_true(env,
                        "(let ((h1 (make-hll 10 55)) "
                        "      (h2 (make-hll 10 55))) "
                        "  (hll-add! h1 \"one\") "
                        "  (hll-add! h1 \"two\") "
                        "  (hll-add! h2 \"two\") "
                        "  (hll-add! h2 \"three\") "
                        "  (hll-merge! h1 h2) "
                        "  (let* ((bv (hll->bytevector h1)) "
                        "         (rt (bytevector->hll bv)) "
                        "         (ok (and (> (hll-count h1) 2.0) "
                        "                  (< (hll-count h1) 5.0) "
                        "                  (= (hll-count h1) (hll-count rt))))) "
                        "    (hll-free! rt) "
                        "    (hll-free! h2) "
                        "    (hll-free! h1) "
                        "    ok))");

        assert_scm_true(env,
                        "(let ((s1 (make-cms 0.01 0.01 9)) "
                        "      (s2 (make-cms 0.01 0.01 9))) "
                        "  (cms-add! s1 \"hits\" 5) "
                        "  (cms-add! s1 #u8(9 9)) "
                        "  (cms-add! s2 \"hits\" 3) "
                        "  (cms-merge! s1 s2) "
                        "  (let ((ok (and (>= (cms-query s1 \"hits\") 8) "
                        "                 (>= (cms-query s1 #u8(9 9)) 1)))) "
                        "    (cms-free! s2) "
                        "    (cms-free! s1) "
                        "    ok))");

        assert_scm_error(env, "(bloom-add! 999 \"bad\")");
        assert_scm_error(env, "(let ((h (make-hll 8))) (bloom-contains? h \"wrong-kind\"))");
        assert_scm_error(env, "(bytevector->bloom #u8(1 2 3 4))");
        assert_scm_error(env, "(bytevector->hll #u8(1 2 3 4))");
        assert_scm_error(env, "(make-bloom 0 0.01)");
        assert_scm_error(env, "(make-hll 3)");
        assert_scm_error(env, "(make-cms 0.0 0.01)");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("bloom_scheme", argc, argv);
    SUMMA_TEST_RUN(test_bloom_scheme_bindings);
    return summa_test_end();
}
