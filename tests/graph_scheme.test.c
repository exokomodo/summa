#define SUMMA_GRAPH_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_GRAPH_SCHEME_IMPLEMENTATION

#include <summa/graph/graph_scheme.h>
#include <summa/graph/graph_scheme.h> /* verify include & _ONCE guards */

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

void test_graph_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_graph_scheme_register(env));

        assert_scm_true(env,
                        "(let* ((nodes '(\"a\" \"b\" \"c\" \"d\")) "
                        "       (edges '((\"a\" \"b\" 2) (\"a\" \"c\" 5) (\"b\" \"c\" 1) (\"c\" \"d\" 3))) "
                        "       (bfs (graph-bfs #t nodes edges \"a\")) "
                        "       (sp (graph-shortest-path #t nodes edges \"a\" \"d\")) "
                        "       (ts (graph-toposort nodes edges)) "
                        "       (mst (graph-mst nodes edges)) "
                        "       (dot (graph-to-dot #t nodes edges \"g1\"))) "
                        "  (and (equal? bfs '(\"a\" \"b\" \"c\" \"d\")) "
                        "       (= (cdr (assoc 'cost sp)) 6.0) "
                        "       (equal? (cdr (assoc 'path sp)) '(\"a\" \"b\" \"c\" \"d\")) "
                        "       (equal? ts '(\"a\" \"b\" \"c\" \"d\")) "
                        "       (not (graph-has-cycle? #t nodes edges)) "
                        "       (graph-has-cycle? #f nodes edges) "
                        "       (= (cdr (assoc 'weight mst)) 6.0) "
                        "       (string? dot)))");

        assert_scm_true(env,
                        "(let ((neg (graph-shortest-path #t '(\"a\" \"b\" \"c\") "
                        "                                '((\"a\" \"b\" 4) (\"a\" \"c\" 2) (\"b\" \"c\" -5)) "
                        "                                \"a\" \"c\")) "
                        "      (sccs (graph-scc '(\"x\" \"y\" \"z\") '((\"x\" \"y\") (\"y\" \"x\") (\"y\" \"z\"))))) "
                        "  (and (= (cdr (assoc 'cost neg)) -1.0) "
                        "       (= (length sccs) 2) "
                        "       (not (graph-toposort '(\"x\" \"y\") '((\"x\" \"y\") (\"y\" \"x\"))))))");

        assert_scm_error(env,
                         "(graph-shortest-path #t '(\"a\" \"b\") '((\"a\" \"b\" -1) (\"b\" \"a\" -1)) \"a\" \"b\")");
        assert_scm_error(env, "(graph-bfs #t '(\"a\") '() \"missing\")");
        assert_scm_error(env, "(graph-toposort '(1 2) '())");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("graph_scheme", argc, argv);
    SUMMA_TEST_RUN(test_graph_scheme_bindings);
    return summa_test_end();
}
