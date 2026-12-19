#define SUMMA_MSGPACK_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_MSGPACK_SCHEME_IMPLEMENTATION

#include <summa/msgpack/msgpack_scheme.h>
#include <summa/msgpack/msgpack_scheme.h> /* verify include & _ONCE guards */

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

void test_msgpack_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_msgpack_scheme_register(env));

        assert_scm_true(env,
                        "(let* ((m (msgpack-map (cons \"ok\" #t) "
                        "                       (cons \"n\" -42) "
                        "                       (cons \"x\" 3.25) "
                        "                       (cons \"nil\" 'nil) "
                        "                       (cons \"bin\" #u8(1 2 0 3)) "
                        "                       (cons \"arr\" '(1 \"two\" ())) "
                        "                       (cons \"ext\" (msgpack-ext 9 #u8(10 20 30))) "
                        "                       (cons \"ts32\" (msgpack-timestamp 1700000000 0)) "
                        "                       (cons \"ts64\" (msgpack-timestamp 1700000000 123456)) "
                        "                       (cons \"ts96\" (msgpack-timestamp -500 999)))) "
                        "       (bytes (msgpack-encode m)) "
                        "       (back (msgpack-decode bytes))) "
                        "  (and (msgpack-map? m) "
                        "       (not (msgpack-map? '(1 2))) "
                        "       (msgpack-ext? (msgpack-ext 5 #u8(1))) "
                        "       (msgpack-timestamp? (msgpack-timestamp 10 20)) "
                        "       (msgpack-valid? bytes) "
                        "       (not (msgpack-valid? #u8(#xc1))) "
                        "       (equal? back m) "
                        "       (equal? (msgpack-decode-stream #u8(#xc0 #xc3 #x2a)) '(nil #t 42))))");

        assert_scm_error(env, "(msgpack-decode #u8(#xc1))");
        assert_scm_error(env, "(msgpack-decode #u8(#xa5 65))");
        assert_scm_error(env, "(msgpack-ext 200 #u8(1))");
        assert_scm_error(env, "(msgpack-timestamp 10 1000000000)");
        assert_scm_error(env, "(msgpack-encode '(1 . 2))");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("msgpack_scheme", argc, argv);
    SUMMA_TEST_RUN(test_msgpack_scheme_bindings);
    return summa_test_end();
}
