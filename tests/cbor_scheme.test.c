#define SUMMA_CBOR_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_CBOR_SCHEME_IMPLEMENTATION

#include <summa/cbor/cbor_scheme.h>
#include <summa/cbor/cbor_scheme.h> /* verify include & _ONCE guards */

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

void test_cbor_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_cbor_scheme_register(env));

        assert_scm_true(env,
                        "(let* ((src `((\"bytes\" . #u8(1 2 3)) "
                        "              (\"empty_arr\" . ()) "
                        "              (\"empty_map\" . ,(cbor-map)) "
                        "              (\"matrix\" . ((1 2) (3 4))) "
                        "              (\"tagged\" . ,(cbor-tag 1 1700000000)) "
                        "              (\"cose\" . ,(cbor-map '(1 . 2) '(-1 . 1))) "
                        "              (\"flag\" . #t) "
                        "              (\"nil\" . null) "
                        "              (\"undef\" . undefined))) "
                        "       (bv (cbor-encode src #t)) "
                        "       (rt (cbor-decode bv #t))) "
                        "  (and (bytevector? bv) "
                        "       (cbor-valid? bv #t) "
                        "       (equal? (cdr (assoc \"bytes\" rt)) #u8(1 2 3)) "
                        "       (equal? (cdr (assoc \"empty_arr\" rt)) '()) "
                        "       (equal? (cdr (assoc \"empty_map\" rt)) (cbor-map)) "
                        "       (cbor-map? (cdr (assoc \"empty_map\" rt))) "
                        "       (cbor-map? rt) "
                        "       (equal? (cdr (assoc \"matrix\" rt)) '((1 2) (3 4))) "
                        "       (cbor-tag? (cdr (assoc \"tagged\" rt))) "
                        "       (= (cbor-tag-number (cdr (assoc \"tagged\" rt))) 1) "
                        "       (= (cbor-tag-value (cdr (assoc \"tagged\" rt))) 1700000000) "
                        "       (cbor-map? (cdr (assoc \"cose\" rt))) "
                        "       (eq? (cdr (assoc \"flag\" rt)) #t) "
                        "       (eq? (cdr (assoc \"nil\" rt)) 'null) "
                        "       (eq? (cdr (assoc \"undef\" rt)) 'undefined)))");

        assert_scm_true(env,
                        "(and (string=? (cbor-diagnostic #u8(193 26 81 75 103 176)) \"1(1363896240)\") "
                        "     (not (cbor-valid? #u8(24 1) #t)) "
                        "     (cbor-valid? #u8(24 1) #f) "
                        "     (not (cbor-valid? #u8(98 195 40))))");

        assert_scm_error(env, "(cbor-decode #u8(24 1) #t)");
        assert_scm_error(env, "(cbor-decode #u8(24))");
        assert_scm_error(env, "(cbor-encode 'bad-symbol)");
        assert_scm_error(env, "(cbor-tag -1 \"x\")");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("cbor_scheme", argc, argv);
    SUMMA_TEST_RUN(test_cbor_scheme_bindings);
    return summa_test_end();
}
