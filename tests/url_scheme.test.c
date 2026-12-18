#define SUMMA_URL_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_URL_SCHEME_IMPLEMENTATION

#include <summa/url/url_scheme.h>
#include <summa/url/url_scheme.h> /* verify include & _ONCE guards */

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

void test_url_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_url_scheme_register(env));

        assert_scm_true(env,
                        "(let* ((u (url-parse \"https://alice:pw@[::1]:8443/v1/users?active=1#top\")) "
                        "       (rt (url-format u))) "
                        "  (and (string=? (cdr (assq 'scheme u)) \"https\") "
                        "       (cdr (assq 'has-authority? u)) "
                        "       (string=? (cdr (assq 'userinfo u)) \"alice:pw\") "
                        "       (string=? (cdr (assq 'host u)) \"::1\") "
                        "       (cdr (assq 'ipv6? u)) "
                        "       (= (cdr (assq 'port u)) 8443) "
                        "       (= (cdr (assq 'effective-port u)) 8443) "
                        "       (string=? (cdr (assq 'path u)) \"/v1/users\") "
                        "       (string=? (cdr (assq 'query u)) \"active=1\") "
                        "       (string=? (cdr (assq 'fragment u)) \"top\") "
                        "       (string=? (cdr (assq 'origin u)) \"https://[::1]:8443\") "
                        "       (string=? rt \"https://alice:pw@[::1]:8443/v1/users?active=1#top\") "
                        "       (not (url-parse \"1bad://host\"))))");

        assert_scm_true(env,
                        "(and (string=? (url-normalize \"HTTP://Example.COM:80/a/../%7euser\") "
                        "               \"http://example.com/~user\") "
                        "     (string=? (url-normalize \"HTTPS://EX.ORG:443\") \"https://ex.org/\") "
                        "     (string=? (url-resolve \"http://a/b/c/d;p?q\" \"g;x=1/../y\") "
                        "               \"http://a/b/c/y\") "
                        "     (string=? (url-resolve \"http://a/b/c/d;p?q\" \"../../../g\") "
                        "               \"http://a/g\") "
                        "     (not (url-resolve \"/rel/only\" \"sub\")) "
                        "     (string=? (url-origin \"HTTPS://Example.COM:443/p\") \"https://example.com\") "
                        "     (not (url-origin \"/relative\")))");

        assert_scm_true(env,
                        "(and (url-valid? \"/rel/path\") "
                        "     (not (url-valid? \"/rel/path\" 'absolute)) "
                        "     (url-valid? \"https://example.com\" 'absolute) "
                        "     (not (url-valid? \"http://[::1\")) "
                        "     (not (url-valid? 123)))");

        assert_scm_true(
            env,
            "(and (string=? (url-percent-encode \"a b/c\") \"a%20b%2Fc\") "
            "     (string=? (url-percent-encode \"a b/c\" 'path) \"a%20b/c\") "
            "     (string=? (url-percent-encode \"a b+c\" 'form) \"a+b%2Bc\") "
            "     (string=? (url-percent-decode \"a+b%20c\" #t) \"a b c\") "
            "     (string=? (url-percent-decode \"a+b%20c\") \"a+b c\") "
            "     (not (url-percent-decode \"bad%ZZ\")) "
            "     (equal? (url-query-parse \"a=1&name=hi+there\") '((\"a\" . \"1\") (\"name\" . \"hi there\"))) "
            "     (not (url-query-parse \"bad=%2\")) "
            "     (string=? (url-query-encode '((page . 2) (\"q\" . \"c lang\"))) \"page=2&q=c+lang\") "
            "     (string=? (url-query-encode '()) \"\"))");

        assert_scm_error(env, "(url-format '((port . 70000)))");
        assert_scm_error(env, "(url-percent-encode \"hi\" 'bogus)");
        assert_scm_error(env, "(url-valid? \"/a\" 'nope)");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("url_scheme", argc, argv);
    SUMMA_TEST_RUN(test_url_scheme_bindings);
    return summa_test_end();
}
