#define SUMMA_CBOR_IMPLEMENTATION
#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_COSE_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_CRYPTO_SCHEME_IMPLEMENTATION
#define SUMMA_COSE_SCHEME_IMPLEMENTATION

#include <summa/crypto/crypto_scheme.h>

#include <summa/crypto/cose_scheme.h>
#include <summa/crypto/cose_scheme.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>

static void destroy_env(SummaSchemeEnvironment env) {
    if (env)
        summa_scheme_environment_release(env);
    summa_scheme_collect_cycles();
}
static SummaSchemeEnvironment make_cose_env(void) {
    SummaSchemeEnvironment env = summa_scheme_environment_make_global();
    if (!env || !summa_crypto_scheme_register(env) || !summa_cose_scheme_register(env)) {
        destroy_env(env);
        return nullptr;
    }
    return env;
}
#define SCOPED_ENV(var) SUMMA_TEST_SCOPED_VALUE(SummaSchemeEnvironment, var, make_cose_env(), destroy_env)

static void destroy_val(SummaSchemeValue v) {
    summa_scheme_value_free(&v);
}
#define SCOPED_VAL(var) SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, summa_make_scheme_unspecified(), destroy_val)

void test_cose_scheme_all_bindings(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        const char* code =
            "(let* ((seed (make-bytevector 32 7))\n"
            "       (pub (ed25519-public-key seed))\n"
            "       (key (make-bytevector 32 9))\n"
            "       (s1 (cose-sign1-ed25519 \"msg\" seed '((kid . \"k1\") (content-type . \"text/plain\") (aad . "
            "\"a\"))))\n"
            "       (v1 (cose-verify1-ed25519 s1 pub '((aad . \"a\"))))\n"
            "       (bad-s1 (guard (e (else #t)) (cose-verify1-ed25519 s1 pub '((aad . \"wrong\"))) #f))\n"
            "       (m0 (cose-mac0-create \"body\" key '((alg . hmac-512) (aad . \"m\"))))\n"
            "       (mv (cose-mac0-verify m0 key '((aad . \"m\"))))\n"
            "       (e0 (cose-encrypt0-chacha20 \"secret\" key '((aad . \"ctx\"))))\n"
            "       (dv (cose-decrypt0-chacha20 e0 key '((aad . \"ctx\"))))\n"
            "       (bad-e0 (guard (e (else #t)) (cose-decrypt0-chacha20 e0 (make-bytevector 32 1) '((aad . "
            "\"ctx\"))) #f))\n"
            "       (tok (cwt-sign-ed25519 '((iss . \"summa\") (sub . \"alice\") (aud . \"api\") (exp . 2000) (nbf . "
            "1000)) seed))\n"
            "       (cl (cwt-verify-ed25519 tok pub '((now-unix . 1500) (iss . \"summa\") (aud . \"api\"))))\n"
            "       (exp-fail (guard (e (else #t)) (cwt-verify-ed25519 tok pub '((now-unix . 2500))) #f)))\n"
            "  (and (= (cdr (assq 'alg v1)) -8)\n"
            "       (equal? (utf8->string (cdr (assq 'payload v1))) \"msg\")\n"
            "       (equal? (cdr (assq 'content-type v1)) \"text/plain\")\n"
            "       bad-s1\n"
            "       (= (cdr (assq 'alg mv)) 7)\n"
            "       (equal? (utf8->string (cdr (assq 'payload mv))) \"body\")\n"
            "       (= (cdr (assq 'alg dv)) 24)\n"
            "       (equal? (utf8->string (cdr (assq 'payload dv))) \"secret\")\n"
            "       bad-e0\n"
            "       (equal? (cdr (assq 'sub cl)) \"alice\")\n"
            "       exp-fail))";
        SCOPED_VAL(res) {
            SummaSchemeError err = summa_scheme_eval_cstr(env, code, &res);
            if (err.had)
                fprintf(stderr, "Scheme err: %s\n", err.message ? err.message : "");
            SUMMA_TEST_ASSERT(!err.had);
            SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && res.value.boolean.value);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("cose_scheme", argc, argv);
    SUMMA_TEST_RUN(test_cose_scheme_all_bindings);
    return summa_test_end();
}
