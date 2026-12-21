#define SUMMA_DEFLATE_IMPLEMENTATION
#define SUMMA_ZIP_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_ZIP_SCHEME_IMPLEMENTATION

#include <summa/zip/zip_scheme.h>
#include <summa/zip/zip_scheme.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>
#include <stdlib.h>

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

static void eval_ok(SummaSchemeEnvironment env, const char* expr, bool want_true) {
    SCOPED_SCM_VAL(res) {
        SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &res);
        if (err.had)
            printf("  Scheme error for %s: %s\n", expr, err.message ? err.message : "unknown");
        SUMMA_TEST_ASSERT_MSG(
            !err.had && (!want_true || (res.type == SummaSchemeBooleanType && summa_scheme_truthy(&res))), expr);
    }
}

typedef uint8_t* Blob;
static void      free_blob(Blob p) {
    free(p);
}

void test_zip_scheme_reads_memory_and_file(void) {
    uint8_t*       data = nullptr;
    size_t         len  = 0u;
    SummaZipWriter w    = {0};
    SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_writer_open_memory(&w));
    SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_writer_add_memory(&w, "dir/", "", 0u, 0));
    SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_writer_add_memory(&w, "dir/a.txt", "alpha", 5u, 6));
    SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_writer_add_memory(&w, "b.bin", "\0\1\2", 3u, 0));
    SUMMA_TEST_ASSERT_EQ(SUMMA_ZIP_OK, summa_zip_writer_finish_memory(&w, &data, &len));
    summa_zip_writer_close(&w);
    SUMMA_TEST_SCOPED_VALUE(Blob, blob, data, free_blob)
    SCOPED_SCM_ENV(env) {
        SUMMA_TEST_ASSERT(summa_zip_scheme_register(env));
        char        path[512];
        const char* tmp = getenv("TEST_TMPDIR");
        snprintf(path, sizeof(path), "%s/zip_scheme_test.zip", tmp && tmp[0] ? tmp : "/tmp");
        FILE* fp = fopen(path, "wb");
        SUMMA_TEST_ASSERT(fp != nullptr);
        if (fp) {
            SUMMA_TEST_ASSERT_EQ(len, fwrite(blob, 1u, len, fp));
            fclose(fp);
        }

        char expr[1024];
        snprintf(expr, sizeof(expr), "(define zpath \"%s\")", path);
        eval_ok(env, expr, false);
        eval_ok(env, "(equal? (zip-entries zpath) '(\"dir/a.txt\" \"b.bin\"))", true);
        eval_ok(env,
                "(let ((all (zip-read-all zpath)))"
                "  (and (equal? (utf8->string (cdr (assoc \"dir/a.txt\" all))) \"alpha\")"
                "       (equal? (cdr (assoc \"b.bin\" all)) (bytevector 0 1 2))))",
                true);
        eval_ok(env,
                "(let ((bv (call-with-port (open-binary-input-file zpath) (lambda (p) (read-bytevector 100000 p)))))"
                "  (equal? (zip-entries bv) (zip-entries zpath)))",
                true);
        eval_ok(env, "(guard (e (#t #t)) (zip-read-all zpath 2) #f)", true);
        eval_ok(env, "(guard (e (#t #t)) (zip-entries (bytevector 1 2 3)) #f)", true);
        eval_ok(env, "(guard (e (#t #t)) (zip-entries 'nope) #f)", true);
        remove(path);
    }
}

int main(int argc, char** argv) {
    summa_test_begin("zip_scheme", argc, argv);
    SUMMA_TEST_RUN(test_zip_scheme_reads_memory_and_file);
    return summa_test_end();
}
