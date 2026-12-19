#define SUMMA_BASE_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_BASE_SCHEME_IMPLEMENTATION

#include <summa/base/base_scheme.h>
#include <summa/base/base_scheme.h> /* verify include & _ONCE guards */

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

void test_base_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_base_scheme_register(env));

        assert_scm_true(env,
                        "(and (equal? (base16-encode \"foo\" #t) \"666F6F\") "
                        "     (equal? (base16-decode \"666f6f\") #u8(102 111 111)) "
                        "     (equal? (base32-encode \"foobar\") \"MZXW6YTBOI======\") "
                        "     (equal? (base32-decode \"MZXW6YTBOI======\") #u8(102 111 111 98 97 114)) "
                        "     (equal? (base64-encode \"foobar\") \"Zm9vYmFy\") "
                        "     (equal? (base64-decode \"Zm9vYmFy\") #u8(102 111 111 98 97 114)))");

        assert_scm_true(env,
                        "(and (equal? (base58-encode \"Hello World!\") \"2NEpo7TZRRrLZSi2U\") "
                        "     (equal? (base58-decode \"2NEpo7TZRRrLZSi2U\") "
                        "             #u8(72 101 108 108 111 32 87 111 114 108 100 33)) "
                        "     (equal? (base85-encode \"Man \" #t) \"<~9jqo^~>\") "
                        "     (equal? (base85-decode \"<~9jqo^~>\") #u8(77 97 110 32)) "
                        "     (equal? (z85-encode #u8(134 79 210 111 181 89 247 91)) \"HelloWorld\") "
                        "     (equal? (z85-decode \"HelloWorld\") #u8(134 79 210 111 181 89 247 91)))");

        assert_scm_true(env,
                        "(let* ((addr (bech32-encode \"bc\" #u8(1 2 3 4) 'bech32m)) "
                        "       (dec (bech32-decode addr))) "
                        "  (and (equal? (cdr (assoc 'hrp dec)) \"bc\") "
                        "       (eq? (cdr (assoc 'variant dec)) 'bech32m) "
                        "       (equal? (cdr (assoc 'data dec)) #u8(1 2 3 4))))");

        assert_scm_error(env, "(base16-decode \"abc\")");
        assert_scm_error(env, "(base64-decode \"Zh==\")");
        assert_scm_error(env, "(base58-decode \"0OIl\")");
        assert_scm_error(env, "(z85-decode \"abc\")");
        assert_scm_error(env, "(bech32-decode \"Bc1qpzry9x\")");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("base_scheme", argc, argv);
    SUMMA_TEST_RUN(test_base_scheme_bindings);
    return summa_test_end();
}
