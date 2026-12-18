#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_SCHEME_THREADSAFE
#define SUMMA_DEFLATE_IMPLEMENTATION
#define SUMMA_CRYPTO_IMPLEMENTATION
#define SUMMA_KV_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_KV_SCHEME_IMPLEMENTATION

#include <summa/kv/kv_scheme.h>
#include <summa/kv/kv_scheme.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

typedef SummaSchemeEnvironment ScopedScmEnv;
static void                    destroy_scoped_env(ScopedScmEnv e) {
    if (e) {
        summa_scheme_environment_release(e);
        summa_scheme_collect_cycles();
    }
    summa_kv_scheme_shutdown_all();
}
#define SCOPED_SCM_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedScmEnv, var, summa_scheme_environment_make_global(), destroy_scoped_env)

static void destroy_scoped_scm_val(SummaSchemeValue v) {
    summa_scheme_value_free(&v);
}
#define SCOPED_SCM_VAL(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, summa_make_scheme_unspecified(), destroy_scoped_scm_val)

typedef char* ScopedTempPath;
static char*  alloc_temp_path(const char* tag) {
    char* p = malloc(256u);
    if (p) {
        snprintf(p, 256u, "/tmp/summa_kv_scm_%ld_%s.wal", (long)getpid(), tag);
        unlink(p);
    }
    return p;
}
static void destroy_temp_path(ScopedTempPath p) {
    if (p) {
        char tmp[300];
        snprintf(tmp, sizeof(tmp), "%s.compact.tmp", p);
        unlink(tmp);
        unlink(p);
        free(p);
    }
}
#define SCOPED_TEMP_PATH(var, tag) \
    SUMMA_TEST_SCOPED_VALUE(ScopedTempPath, var, alloc_temp_path(tag), destroy_temp_path)

static void assert_scm_true(SummaSchemeEnvironment env, const char* expr) {
    SCOPED_SCM_VAL(res) {
        SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &res);
        if (err.had)
            printf("  Scheme error for %s: %s\n", expr, err.message ? err.message : "unknown");
        SUMMA_TEST_ASSERT(!err.had);
        SUMMA_TEST_ASSERT(res.type == SummaSchemeBooleanType && summa_scheme_truthy(&res));
    }
}

void test_kv_scheme_in_memory_and_batches(void) {
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_kv_scheme_register(env));

        assert_scm_true(
            env,
            "(let ((db (kv-open))) "
            "  (kv-put! db \"k:2\" \"two\") "
            "  (kv-put! db \"k:1\" \"one\") "
            "  (kv-batch! db '((put \"k:3\" \"three\") (put \"k:4\" \"four\") (delete \"k:2\"))) "
            "  (let ((ok (and (not (kv-exists? db \"k:2\")) "
            "                 (string=? (kv-get db \"k:1\") \"one\") "
            "                 (bytevector? (kv-get-bytes db \"k:3\")) "
            "                 (equal? (kv-keys db \"k:\") '(\"k:1\" \"k:3\" \"k:4\")) "
            "                 (equal? (kv-prefix db \"k:\" 2) '((\"k:1\" . \"one\") (\"k:3\" . \"three\"))) "
            "                 (equal? (kv-range db \"k:3\" \"k:4\") '((\"k:3\" . \"three\"))) "
            "                 (= (cdr (assq 'live-keys (kv-stats db))) 3) "
            "                 (cdr (assq 'in-memory (kv-stats db)))))) "
            "    (kv-close! db) "
            "    ok))");
    }
}

void test_kv_scheme_persistent_encrypted_reopen(void) {
    SCOPED_TEMP_PATH(wal, "enc")
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(env != nullptr);
        SUMMA_TEST_ASSERT(summa_kv_scheme_register(env));

        char expr[2048];
        snprintf(expr,
                 sizeof(expr),
                 "(let* ((k #u8(1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 "
                 "              17 18 19 20 21 22 23 24 25 26 27 28 29 30 31 32)) "
                 "       (opts (list (cons 'encryption-key k) (cons 'sync 'commit))) "
                 "       (db1 (kv-open \"%s\" opts))) "
                 "  (kv-put! db1 \"sess:a\" \"alpha\") "
                 "  (kv-put! db1 \"sess:b\" \"beta\") "
                 "  (kv-compact! db1) "
                 "  (kv-sync! db1) "
                 "  (kv-close! db1) "
                 "  (let* ((db2 (kv-open \"%s\" (list (cons 'encryption-key k) (cons 'read-only? #t)))) "
                 "         (ok (and (cdr (assq 'encrypted (kv-stats db2))) "
                 "                  (not (cdr (assq 'in-memory (kv-stats db2)))) "
                 "                  (string=? (kv-get db2 \"sess:a\") \"alpha\") "
                 "                  (string=? (kv-get db2 \"sess:b\") \"beta\")))) "
                 "    (kv-close! db2) "
                 "    ok))",
                 wal,
                 wal);
        assert_scm_true(env, expr);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("kv_scheme", argc, argv);
    SUMMA_TEST_RUN(test_kv_scheme_in_memory_and_batches);
    SUMMA_TEST_RUN(test_kv_scheme_persistent_encrypted_reopen);
    return summa_test_end();
}
