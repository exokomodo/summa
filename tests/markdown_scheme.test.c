#define SUMMA_MARKDOWN_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_MARKDOWN_SCHEME_IMPLEMENTATION

#include <summa/markdown/markdown_scheme.h>
#include <summa/markdown/markdown_scheme.h> /* verify include & _ONCE guards */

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

void test_markdown_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_md_scheme_register(env));

        assert_scm_true(
            env,
            "(let ((h (markdown->html \"# Title\\n\\nHello **world**!\\n\" '((heading-ids? . #t))))) "
            "  (and (string? h) "
            "       (equal? h \"<h1 id=\\\"title\\\">Title</h1>\\n<p>Hello <strong>world</strong>!</p>\\n\")))");

        assert_scm_true(env,
                        "(let ((h (markdown->html \"# Title\\n[x](javascript:alert(1))\\n\" '((heading-ids? . #f))))) "
                        "  (equal? h \"<h1>Title</h1>\\n<p><a>x</a></p>\\n\"))");

        assert_scm_true(env,
                        "(let ((a (markdown->ansi \"# Hi\\n\\nBody\\n\" '((use-color? . #f)))) "
                        "      (p (markdown->plain \"# Hi\\n\\nBody [here](https://example.com)\\n\"))) "
                        "  (and (equal? a \"# Hi\\n\\nBody\\n\") "
                        "       (equal? p \"Hi\\n\\nBody here\\n\")))");

        assert_scm_true(env,
                        "(let* ((ast (markdown->ast \"# Top\\n\\n- [x] Task\\n\")) "
                        "       (kids (cdr (assoc 'children ast))) "
                        "       (h (car kids)) "
                        "       (lst (cadr kids))) "
                        "  (and (eq? (cdr (assoc 'type ast)) 'document) "
                        "       (eq? (cdr (assoc 'type h)) 'heading) "
                        "       (= (cdr (assoc 'level h)) 1) "
                        "       (eq? (cdr (assoc 'type lst)) 'list)))");

        assert_scm_true(env,
                        "(let ((toc (markdown-toc \"# One\\n## Two\\n## Two\\n\"))) "
                        "  (and (= (length toc) 3) "
                        "       (equal? (cdr (assoc 'slug (car toc))) \"one\") "
                        "       (equal? (cdr (assoc 'slug (cadr toc))) \"two\") "
                        "       (equal? (cdr (assoc 'slug (caddr toc))) \"two-1\")))");

        assert_scm_error(env, "(markdown->html 123)");
        assert_scm_error(env, "(markdown->ansi 123)");
        assert_scm_error(env, "(markdown->plain 123)");
        assert_scm_error(env, "(markdown->ast 123)");
        assert_scm_error(env, "(markdown-toc 123)");
        assert_scm_error(env, "(markdown->html \"hi\" 'bad)");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("markdown_scheme", argc, argv);
    SUMMA_TEST_RUN(test_markdown_scheme_bindings);
    return summa_test_end();
}
