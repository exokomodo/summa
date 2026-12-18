#define SUMMA_TOML_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_TOML_SCHEME_IMPLEMENTATION

#include <summa/toml/toml_scheme.h>
#include <summa/toml/toml_scheme.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

void test_toml_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_toml_scheme_register(env));

        assert_scm_true(env,
                        "(let ((doc (toml-parse \"name = \\\"summa\\\"\\n"
                        "created = 2026-12-18T09:00:00Z\\n"
                        "[server]\\nhost = \\\"127.0.0.1\\\"\\nports = [8080, 8443]\\ntls = true\\n"
                        "[[items]]\\nid = 1\\n[[items]]\\nid = 2\\n\"))) "
                        "  (and (equal? (toml-get doc \"name\") \"summa\") "
                        "       (equal? (toml-get doc \"server.host\") \"127.0.0.1\") "
                        "       (equal? (toml-get doc '(\"server\" \"ports\")) '(8080 8443)) "
                        "       (eq? (toml-get doc \"server.tls\") #t) "
                        "       (eq? (toml-get doc \"server.missing\") #f) "
                        "       (equal? (toml-get doc \"server.missing\" 'fallback) 'fallback) "
                        "       (toml-datetime? (toml-get doc \"created\")) "
                        "       (equal? (toml-get doc \"created\") (toml-datetime \"2026-12-18T09:00:00Z\"))))");

        assert_scm_true(env,
                        "(and (toml-valid? \"a = 1\\n[b]\\nc = [true, false]\") "
                        "     (not (toml-valid? \"a = 1\\na = 2\")) "
                        "     (toml-datetime? (toml-datetime \"2024-02-29\")) "
                        "     (not (toml-datetime? '(toml-datetime \"2023-02-29\"))) "
                        "     (not (toml-datetime? 42)))");

        assert_scm_true(
            env,
            "(let* ((src `((\"pkg\" . \"summa\") "
            "              (\"when\" . ,(toml-datetime \"2026-12-18T10:30:00Z\")) "
            "              (\"dates\" . (,(toml-datetime \"2026-01-01\") ,(toml-datetime \"2026-01-02\"))) "
            "              (\"empty\" . (toml-table)) "
            "              (\"net\" . ((\"host\" . \"localhost\") (\"port\" . 9000))))) "
            "       (text (toml-stringify src)) "
            "       (rt (toml-parse text))) "
            "  (and (equal? (toml-get rt \"pkg\") \"summa\") "
            "       (equal? (toml-get rt \"net.port\") 9000) "
            "       (equal? (toml-get rt \"empty\") '()) "
            "       (equal? (toml-get rt \"when\") (toml-datetime \"2026-12-18T10:30:00Z\")) "
            "       (equal? (length (toml-get rt \"dates\")) 2)))");

        assert_scm_true(env, "(string=? (toml-stringify '()) \"\")");

        assert_scm_error(env, "(toml-parse \"bad = [1, 2\")");
        assert_scm_error(env, "(toml-datetime \"not-a-date\")");
        assert_scm_error(env, "(toml-stringify '(1 2 3))");
        assert_scm_error(env, "(toml-stringify '((\"t\" . (toml-datetime \"bad\"))))");

        const char* tmpdir = getenv("TEST_TMPDIR");
        char        path[512];
        snprintf(path, sizeof(path), "%s/summa_toml_scm_tmp.toml", tmpdir ? tmpdir : ".");
        FILE* fp = fopen(path, "wb");
        SUMMA_TEST_ASSERT(fp != nullptr);
        if (fp) {
            const char* body = "[app]\nmode = \"release\"\n";
            SUMMA_TEST_ASSERT(fwrite(body, 1u, strlen(body), fp) == strlen(body));
            fclose(fp);

            char expr[640];
            snprintf(
                expr, sizeof(expr), "(equal? (toml-get (toml-parse-file \"%s\") \"app.mode\") \"release\")", path);
            assert_scm_true(env, expr);
            (void)remove(path);
        }
    }
}

int main(int argc, char** argv) {
    summa_test_begin("toml_scheme", argc, argv);
    SUMMA_TEST_RUN(test_toml_scheme_bindings);
    return summa_test_end();
}
