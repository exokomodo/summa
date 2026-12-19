#define SUMMA_SQL_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_SQL_SCHEME_IMPLEMENTATION

#include <summa/sql/sql_scheme.h>
#include <summa/sql/sql_scheme.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>

typedef SummaSchemeEnvironment ScopedScmEnv;
static void                    destroy_scoped_env(ScopedScmEnv e) {
    summa_sql_scheme_close_all();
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

void test_sql_scheme_bindings(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_sql_scheme_register(env));

        assert_scm_true(
            env,
            "(let ((db (sql-open \":memory:\"))) "
            "  (sql-exec! db \"CREATE TABLE t (id INTEGER PRIMARY KEY, name TEXT, score REAL, raw BLOB);\") "
            "  (sql-exec! db \"CREATE INDEX idx_score ON t (score);\") "
            "  (sql-exec! db \"INSERT INTO t (name, score, raw) VALUES (?, ?, ?);\" "
            "                (list \"alice\" 9.5 #u8(1 2 3))) "
            "  (sql-exec! db \"INSERT INTO t (name, score, raw) VALUES (?, ?, ?);\" "
            "                (list \"bob\" 7.0 'null)) "
            "  (let* ((rows (sql-query db \"SELECT name, score, raw FROM t WHERE score >= ? ORDER BY score DESC;\" "
            "'(5.0))) "
            "         (qr (sql-query-rows db \"SELECT name, score FROM t ORDER BY id;\")) "
            "         (st (sql-stats db)) "
            "         (r0 (car rows)) "
            "         (r1 (cadr rows)) "
            "         (ok (and (= (length rows) 2) "
            "                  (string=? (cdr (assq 'name r0)) \"alice\") "
            "                  (> (cdr (assq 'score r0)) 9.0) "
            "                  (equal? (cdr (assq 'raw r0)) #u8(1 2 3)) "
            "                  (eq? (cdr (assq 'raw r1)) 'null) "
            "                  (equal? (car qr) '(name score)) "
            "                  (= (length (cdr qr)) 2) "
            "                  (>= (cdr (assq 'index-lookups st)) 1) "
            "                  (sql-compact! db)))) "
            "    (sql-close! db) "
            "    ok))");

        assert_scm_error(env, "(let ((db (sql-open))) (sql-exec! db \"BAD SQL;\"))");
        assert_scm_error(env, "(sql-query 999 \"SELECT 1;\")");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("sql_scheme", argc, argv);
    SUMMA_TEST_RUN(test_sql_scheme_bindings);
    return summa_test_end();
}
