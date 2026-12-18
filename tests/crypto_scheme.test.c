#define SUMMA_SCHEME_THREADSAFE
#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_CRYPTO_SCHEME_IMPLEMENTATION

#include <summa/crypto/crypto_scheme.h>
#include <summa/crypto/crypto_scheme.h> /* verify include guard and single-impl guard */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <string.h>

static void destroy_scoped_env(SummaSchemeEnvironment e) {
    if (e) {
        summa_scheme_environment_release(e);
        summa_scheme_collect_cycles();
    }
}

static void destroy_scoped_val(SummaSchemeValue v) {
    summa_scheme_value_free(&v);
}

#define SCOPED_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaSchemeEnvironment, var, summa_scheme_environment_make_global(), destroy_scoped_env)
#define SCOPED_VAL(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, summa_make_scheme_unspecified(), destroy_scoped_val)

static void eval_assert_eq_str(SummaSchemeEnvironment env, const char* expr, const char* expected) {
    SCOPED_VAL(res) {
        SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &res);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT_EQ(SummaSchemeStringType, res.type);
        SUMMA_TEST_ASSERT_NOT_NULL(res.value.string.value);
        SUMMA_TEST_ASSERT_EQ_STR(expected, res.value.string.value->value);
    }
}

static void eval_assert_true(SummaSchemeEnvironment env, const char* expr) {
    SCOPED_VAL(res) {
        SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &res);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT_EQ(SummaSchemeBooleanType, res.type);
        SUMMA_TEST_ASSERT(summa_scheme_truthy(&res));
    }
}

static void eval_assert_false(SummaSchemeEnvironment env, const char* expr) {
    SCOPED_VAL(res) {
        SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &res);
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT_EQ(SummaSchemeBooleanType, res.type);
        SUMMA_TEST_ASSERT(!summa_scheme_truthy(&res));
    }
}

void test_crypto_scheme_hashes_kdf_and_encodings(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(summa_crypto_scheme_register(env));

        eval_assert_eq_str(env, "(hex-encode (sha1 \"abc\"))", "a9993e364706816aba3e25717850c26c9cd0d89d");
        eval_assert_eq_str(
            env, "(hex-encode (sha256 \"abc\"))", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
        eval_assert_eq_str(env,
                           "(hex-encode (sha512 \"abc\"))",
                           "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3"
                           "feebbd454d4423643ce80e2a9ac94fa54ca49f");
        eval_assert_eq_str(env, "(hex-encode \"ab\" #t)", "6162");
        eval_assert_eq_str(env, "(utf8->string (hex-decode \"6869\"))", "hi");
        eval_assert_false(env, "(hex-decode \"abc\")");

        eval_assert_eq_str(env, "(base64-encode \"foobar\")", "Zm9vYmFy");
        eval_assert_eq_str(env, "(utf8->string (base64-decode \"Zm9vYmFy\"))", "foobar");
        eval_assert_false(env, "(base64-decode \"Zh==\")");

        eval_assert_eq_str(env, "(base64url-encode #u8(#xfb #xff #xef #xfe))", "-__v_g");
        eval_assert_eq_str(env, "(base64url-encode #u8(#xfb #xff #xef #xfe) #t)", "-__v_g==");
        eval_assert_eq_str(env, "(hex-encode (base64url-decode \"-__v_g\"))", "fbffeffe");
        eval_assert_false(env, "(base64url-decode \"+/+/\")");

        eval_assert_eq_str(env,
                           "(hex-encode (hmac-sha256 \"Jefe\" \"what do ya want for nothing?\"))",
                           "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
        eval_assert_true(env,
                         "(let ((m (hmac-sha256 \"Jefe\" \"what do ya want for nothing?\"))) "
                         "  (hmac-sha256-verify? \"Jefe\" \"what do ya want for nothing?\" m))");
        eval_assert_false(
            env,
            "(hmac-sha256-verify? \"Jefe\" \"tampered\" (hmac-sha256 \"Jefe\" \"what do ya want for nothing?\"))");
        eval_assert_true(env, "(let ((m (hmac-sha512 \"Jefe\" \"msg\"))) (hmac-sha512-verify? \"Jefe\" \"msg\" m))");

        eval_assert_eq_str(env,
                           "(hex-encode (hkdf-sha256 #f (make-bytevector 22 #x0b) #f 42))",
                           "8da4e775a563c18f715f802a063c5a31b8a11f5c5ee1879ec3454e5f3c738d2d9d201395faa4b61a96c8");
        eval_assert_eq_str(env,
                           "(hex-encode (pbkdf2-hmac-sha256 \"password\" \"salt\" 1 32))",
                           "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b");

        eval_assert_true(env, "(crypto-ct-eq? \"secret\" #u8(#x73 #x65 #x63 #x72 #x65 #x74))");
        eval_assert_false(env, "(crypto-ct-eq? \"secret\" \"secreX\")");
    }
}

void test_crypto_scheme_aead_x25519_ed25519_and_rng(void) {
    SCOPED_ENV(env) {
        SUMMA_TEST_ASSERT(summa_crypto_scheme_register(env));

        eval_assert_true(
            env,
            "(let ((a (crypto-random-bytes 32)) (b (crypto-random-bytes 32))) "
            "  (and (= (bytevector-length a) 32) (= (bytevector-length b) 32) (not (crypto-ct-eq? a b))))");

        /* X25519 + HKDF + ChaCha20-Poly1305 AEAD round-trip + tamper detection */
        eval_assert_true(
            env,
            "(let* ((sa (hex-decode \"77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a\")) "
            "       (sb (hex-decode \"5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb\")) "
            "       (pa (x25519-public-key sa)) "
            "       (pb (x25519-public-key sb)) "
            "       (sh1 (x25519 sa pb)) "
            "       (sh2 (x25519 sb pa)) "
            "       (key (hkdf-sha256 #f sh1 \"summa-test\" 32)) "
            "       (nonce (make-bytevector 12 7)) "
            "       (sealed (chacha20-poly1305-encrypt key nonce \"hdr\" \"hello scheme\")) "
            "       (pt (chacha20-poly1305-decrypt key nonce \"hdr\" (car sealed) (cdr sealed))) "
            "       (bad (chacha20-poly1305-decrypt key nonce \"bad-aad\" (car sealed) (cdr sealed)))) "
            "  (and (crypto-ct-eq? sh1 sh2) "
            "       (string=? (utf8->string pt) \"hello scheme\") "
            "       (not bad)))");

        eval_assert_false(env, "(x25519 (make-bytevector 32 1) (make-bytevector 32 0))");

        /* RFC 8032 Ed25519 vector 1 + generated seed sign/verify */
        eval_assert_eq_str(env,
                           "(hex-encode (ed25519-public-key (hex-decode "
                           "\"9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60\")))",
                           "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a");
        eval_assert_true(env,
                         "(let* ((seed (crypto-random-bytes 32)) "
                         "       (pub (ed25519-public-key seed)) "
                         "       (sig (ed25519-sign \"hello ed25519\" seed))) "
                         "  (and (= (bytevector-length sig) 64) "
                         "       (ed25519-verify? sig \"hello ed25519\" pub) "
                         "       (not (ed25519-verify? sig \"hello forged\" pub))))");

        /* Invalid arguments raise cleanly without leaking */
        SCOPED_VAL(err_v) {
            SummaSchemeError err = summa_scheme_eval_cstr(env, "(x25519 #u8(1 2) #u8(3 4))", &err_v);
            SUMMA_TEST_ASSERT(err.had);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("crypto_scheme", argc, argv);
    SUMMA_TEST_RUN(test_crypto_scheme_hashes_kdf_and_encodings);
    SUMMA_TEST_RUN(test_crypto_scheme_aead_x25519_ed25519_and_rng);
    return summa_test_end();
}
