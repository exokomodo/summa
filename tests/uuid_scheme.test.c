#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_TIME_IMPLEMENTATION
#define SUMMA_UUID_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_UUID_SCHEME_IMPLEMENTATION

#include <summa/uuid/uuid_scheme.h>
#include <summa/uuid/uuid_scheme.h> /* verify include & _ONCE guards */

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
        if (err.had)
            printf("  Scheme error for %s: %s\n", expr, err.message ? err.message : "unknown");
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

void test_uuid_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_uuid_scheme_register(env));

        assert_scm_true(env,
                        "(and (string=? (uuid-nil) \"00000000-0000-0000-0000-000000000000\") "
                        "     (string=? (uuid-max) \"ffffffff-ffff-ffff-ffff-ffffffffffff\") "
                        "     (= (uuid-version (uuid-nil)) 0) "
                        "     (not (uuid-v7-timestamp-ms (uuid-nil))))");

        assert_scm_true(env,
                        "(let ((a (uuid-v4)) (b (uuid-v4))) "
                        "  (and (uuid-valid? a) "
                        "       (uuid-valid? b) "
                        "       (not (string=? a b)) "
                        "       (= (uuid-version a) 4) "
                        "       (not (uuid-v7-timestamp-ms a))))");

        assert_scm_true(env,
                        "(let ((u1 (uuid-v5 'dns \"www.example.com\")) "
                        "      (u2 (uuid-v5 \"6ba7b810-9dad-11d1-80b4-00c04fd430c8\" \"www.example.com\")) "
                        "      (u3 (uuid-v5 (uuid->bytevector \"6ba7b810-9dad-11d1-80b4-00c04fd430c8\") "
                        "                    #u8(119 119 119 46 101 120 97 109 112 108 101 46 99 111 109))) "
                        "      (u4 (uuid-v5 'url \"https://example.com/foo\"))) "
                        "  (and (string=? u1 \"2ed6657d-e927-568b-95e1-2665a8aea6a2\") "
                        "       (string=? u1 u2) "
                        "       (string=? u1 u3) "
                        "       (string=? u4 \"acf3fc70-1ffe-5b84-93ca-f0303f606193\") "
                        "       (= (uuid-version u1) 5)))");

        assert_scm_true(env,
                        "(let* ((v1 (uuid-v7)) "
                        "       (v2 (uuid-v7)) "
                        "       (vt (uuid-v7 1734500000123))) "
                        "  (and (uuid-valid? v1) "
                        "       (string<? v1 v2) "
                        "       (= (uuid-version v1) 7) "
                        "       (> (uuid-v7-timestamp-ms v1) 1577836800000) "
                        "       (= (uuid-v7-timestamp-ms vt) 1734500000123)))");

        assert_scm_true(env,
                        "(and (uuid-valid? \"{2ED6657D-E927-568B-95E1-2665A8AEA6A2}\") "
                        "     (uuid-valid? \"urn:uuid:2ed6657d-e927-568b-95e1-2665a8aea6a2\") "
                        "     (uuid-valid? \"2ed6657de927568b95e12665a8aea6a2\") "
                        "     (not (uuid-valid? \"not-a-uuid\")) "
                        "     (not (uuid-valid? 42)) "
                        "     (string=? (uuid-canonical \"URN:UUID:2ED6657D-E927-568B-95E1-2665A8AEA6A2\") "
                        "               \"2ed6657d-e927-568b-95e1-2665a8aea6a2\") "
                        "     (not (uuid-canonical \"bad\")) "
                        "     (not (uuid-version \"bad\")) "
                        "     (not (uuid->bytevector \"bad\")))");

        assert_scm_true(env,
                        "(let* ((s \"2ed6657d-e927-568b-95e1-2665a8aea6a2\") "
                        "       (bv (uuid->bytevector s))) "
                        "  (and (= (bytevector-length bv) 16) "
                        "       (string=? (bytevector->uuid bv) s)))");

        assert_scm_true(env,
                        "(let* ((l1 (ulid-new)) "
                        "       (l2 (ulid-new)) "
                        "       (lt (ulid-new 1469918176385)) "
                        "       (bv (ulid->bytevector \"01ARYZ6S410000000000000000\"))) "
                        "  (and (ulid-valid? l1) "
                        "       (string<? l1 l2) "
                        "       (ulid-valid? lt) "
                        "       (= (ulid-timestamp-ms lt) 1469918176385) "
                        "       (ulid-valid? \"o1aryz6s4i00000000000000Ol\") "
                        "       (not (ulid-valid? \"80000000000000000000000000\")) "
                        "       (not (ulid-valid? 123)) "
                        "       (not (ulid-timestamp-ms \"bad\")) "
                        "       (not (ulid->bytevector \"bad\")) "
                        "       (string=? (bytevector->ulid bv) \"01ARYZ6S410000000000000000\") "
                        "       (string=? (uuid->ulid (ulid->uuid l1)) l1) "
                        "       (not (ulid->uuid \"bad\")) "
                        "       (not (uuid->ulid \"bad\"))))");

        assert_scm_error(env, "(bytevector->uuid #u8(1 2 3))");
        assert_scm_error(env, "(bytevector->ulid \"nope\")");
        assert_scm_error(env, "(uuid-v7 -1)");
        assert_scm_error(env, "(ulid-new -1)");
        assert_scm_error(env, "(uuid-v5 'bogus \"abc\")");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("uuid_scheme", argc, argv);
    SUMMA_TEST_RUN(test_uuid_scheme_bindings);
    return summa_test_end();
}
