#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_OTP_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_OTP_SCHEME_IMPLEMENTATION

#include <summa/otp/otp_scheme.h>
#include <summa/otp/otp_scheme.h> /* verify include & _ONCE guards */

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

void test_otp_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_otp_scheme_register(env));

        assert_scm_true(env,
                        "(let* ((b32 \"GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ\") "
                        "       (raw (otp-base32->secret b32)) "
                        "       (uri (otp-uri-build (list (cons 'kind 'totp) "
                        "                                 (cons 'issuer \"Summa\") "
                        "                                 (cons 'account \"alice@summa.dev\") "
                        "                                 (cons 'secret raw) "
                        "                                 (cons 'alg 'sha256) "
                        "                                 (cons 'digits 8) "
                        "                                 (cons 'period 30)))) "
                        "       (parsed (otp-uri-parse uri))) "
                        "  (and (equal? (otp-secret->base32 raw) b32) "
                        "       (equal? (otp-hotp b32 0) \"755224\") "
                        "       (equal? (otp-hotp raw 9 6 'sha1) \"520489\") "
                        "       (= (otp-hotp-verify b32 2 \"254676\" 4 6 'sha1) 5) "
                        "       (not (otp-hotp-verify b32 2 \"254676\" 1 6 'sha1)) "
                        "       (equal? (otp-totp b32 59 30 8 'sha1) \"94287082\") "
                        "       (= (otp-totp-verify b32 1111111111 \"07081804\" 1 30 8 'sha1) -1) "
                        "       (not (otp-totp-verify b32 1111111171 \"07081804\" 1 30 8 'sha1)) "
                        "       (= (otp-totp-remaining 29 30) 1) "
                        "       (eq? (cdr (assq 'kind parsed)) 'totp) "
                        "       (eq? (cdr (assq 'alg parsed)) 'sha256) "
                        "       (= (cdr (assq 'digits parsed)) 8) "
                        "       (equal? (cdr (assq 'issuer parsed)) \"Summa\") "
                        "       (equal? (cdr (assq 'account parsed)) \"alice@summa.dev\")))");

        assert_scm_error(env, "(otp-hotp \"!!!\" 0)");
        assert_scm_error(env, "(otp-totp \"GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ\" 59 30 5)");
        assert_scm_error(env, "(otp-uri-parse \"http://example.com\")");
        assert_scm_error(env, "(otp-uri-build '((kind . totp)))");
        assert_scm_error(env, "(otp-totp-remaining 10 0)");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("otp_scheme", argc, argv);
    SUMMA_TEST_RUN(test_otp_scheme_bindings);
    return summa_test_end();
}
