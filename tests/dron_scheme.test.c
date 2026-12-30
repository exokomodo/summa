#define SUMMA_DRON_IMPLEMENTATION
#define SUMMA_SCHEME_IMPLEMENTATION
#define SUMMA_DRON_SCHEME_IMPLEMENTATION

#include <summa/dron/dron_scheme.h>
#include <summa/dron/dron_scheme.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef SummaSchemeEnvironment ScopedScmEnv;
static ScopedScmEnv            make_env(void) {
    SummaSchemeEnvironment env = summa_scheme_environment_make_global();
    SUMMA_TEST_ASSERT(summa_dron_scheme_register(env));
    return env;
}
static void destroy_env(ScopedScmEnv e) {
    summa_scheme_environment_release(e);
    summa_scheme_collect_cycles();
}
#define SCOPED_SCM_ENV(var) SUMMA_TEST_SCOPED_VALUE(ScopedScmEnv, var, make_env(), destroy_env)

static void destroy_scm_val(SummaSchemeValue v) {
    summa_scheme_value_free(&v);
}
#define SCOPED_SCM_VAL(var) \
    SUMMA_TEST_SCOPED_VALUE(SummaSchemeValue, var, summa_make_scheme_unspecified(), destroy_scm_val)

static void free_dron(SummaDron v) {
    summa_dron_free(&v);
}
static void free_buf(SummaDronBuffer b) {
    summa_dron_buffer_free(&b);
}
#define SCOPED_DRON(var, init) SUMMA_TEST_SCOPED_VALUE(SummaDron, var, init, free_dron)
#define SCOPED_BUF(var, init) SUMMA_TEST_SCOPED_VALUE(SummaDronBuffer, var, init, free_buf)

static void assert_scm_true(SummaSchemeEnvironment env, const char* expr) {
    SCOPED_SCM_VAL(res) {
        const SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &res);
        const bool             ok  = !err.had && res.type == SummaSchemeBooleanType && summa_scheme_truthy(&res);
        if (!ok) {
            printf("  %s: %s\n", expr, err.had ? err.message : "not #t");
        }
        SUMMA_TEST_ASSERT(ok);
    }
}

static void assert_scm_error(SummaSchemeEnvironment env, const char* expr, const char* expected) {
    SCOPED_SCM_VAL(res) {
        const SummaSchemeError err = summa_scheme_eval_cstr(env, expr, &res);
        const bool             ok  = err.had && err.message && strstr(err.message, expected) != nullptr;
        if (!ok) {
            printf("  %s: expected \"%s\", got \"%s\"\n", expr, expected, err.had ? err.message : "no error");
        }
        SUMMA_TEST_ASSERT(ok);
    }
}

/* One entry per DRON type, plus the values each is most likely to lose. */
static const char* const SAMPLES[] = {
    "nil",
    "#t",
    "#f",
    "0",
    "-9223372036854775808",
    "9223372036854775807",
    "1.0",
    "-0.0",
    "0.1",
    "1e-310",
    "\"\"",
    "\"a\\0b\\n\\\"\\x7f\xff\"",
    "#x\"\"",
    "#x\"deadbeef00\"",
    "player",
    ":hp",
    "@hero/1",
    "()",
    "(1 (2 nil) \"x\")",
    "{}",
    "{:id @hero \"k\" (1 2) 3 nil}",
    "^Entity {:id @hero}",
    "^A ^B nil",
    /* A list that looks like a Scheme form of another type stays a list. */
    "(dron-nil dron-keyword dron-map)",
    "((:a 1) (:b 2))",
};

static void test_every_type_survives_text_binary_and_scheme(void) {
    for (size_t i = 0u; i < sizeof(SAMPLES) / sizeof(SAMPLES[0]); i++) {
        const SummaDronResult parsed = summa_dron_parse_cstr(SAMPLES[i]);
        SUMMA_TEST_ASSERT(parsed.ok);
        SCOPED_DRON(original, parsed.value)
        SCOPED_BUF(bin, summa_dron_encode_binary(&original).buffer)
        SCOPED_SCM_VAL(scm)
        SCOPED_SCM_VAL(scm2) {
            char err[256] = {};
            SUMMA_TEST_ASSERT(summa_dron_to_scheme(&original, &scm, err, sizeof(err)));
            SummaDron back = summa_dron_make_nil();
            SUMMA_TEST_ASSERT(summa_dron_from_scheme(&scm, &back, err, sizeof(err)));
            SCOPED_DRON(back_scoped, back)
            SCOPED_BUF(back_bin, summa_dron_encode_binary(&back_scoped).buffer)
            SCOPED_BUF(back_text, summa_dron_format_text(&back_scoped, false).buffer)
            SCOPED_DRON(from_bin, summa_dron_decode_binary(back_bin.data, back_bin.len).value) {
                SUMMA_TEST_ASSERT(summa_dron_equals(&original, &back_scoped));
                SUMMA_TEST_ASSERT_EQ_STR(SAMPLES[i], (const char*)back_text.data);
                /* Bytes, because equality treats 0.0 and -0.0 as the same. */
                SUMMA_TEST_ASSERT_EQ(bin.len, back_bin.len);
                SUMMA_TEST_ASSERT(memcmp(bin.data, back_bin.data, bin.len) == 0);
                SUMMA_TEST_ASSERT(summa_dron_to_scheme(&from_bin, &scm2, err, sizeof(err)));
                SUMMA_TEST_ASSERT(summa_scheme_value_equals(&scm, &scm2));
            }
        }
    }
}

static void test_scheme_api(void) {
    SCOPED_SCM_ENV(env) {
        assert_scm_true(
            env,
            "(let* ((m (dron-map (cons (dron-keyword 'id) (dron-ref \"hero/1\"))"
            "                    (cons (dron-keyword 'raw) #u8(1 2))"
            "                    (cons \"none\" (dron-nil))))"
            "       (v (dron-tagged 'Entity m)))"
            "  (and (equal? (dron-parse \"^Entity {:id @hero/1 :raw #x\\\"0102\\\" \\\"none\\\" nil}\") v)"
            "       (equal? (dron-format v) \"^Entity {:id @hero/1 :raw #x\\\"0102\\\" \\\"none\\\" nil}\")"
            "       (equal? (dron-parse (dron-format v #t)) v)"
            "       (equal? (dron-decode (dron-encode v)) v)"
            "       (eq? (dron-tagged-tag v) 'Entity)"
            "       (equal? (dron-tagged-value v) m)"
            "       (= (length (dron-map-entries m)) 3)"
            "       (eq? (dron-ref-name (dron-map-ref m (dron-keyword 'id))) 'hero/1)"
            "       (dron-nil? (dron-map-ref m \"none\"))"
            "       (eq? (dron-map-ref m \"absent\") #f)"
            "       (eq? (dron-map-ref m \"absent\" 'x) 'x)"
            "       (eq? (dron-keyword-name (dron-keyword \"hp\")) 'hp)))");
        assert_scm_true(env,
                        "(and (dron-nil? (dron-nil)) (not (dron-nil? '())) (not (dron-nil? 'nil))"
                        "     (dron-keyword? (dron-keyword 'a)) (not (dron-keyword? 'a))"
                        "     (dron-ref? (dron-ref 'a)) (not (dron-ref? (dron-keyword 'a)))"
                        "     (dron-map? (dron-map)) (not (dron-map? '()))"
                        "     (dron-tagged? (dron-tagged 'T 1)) (not (dron-tagged? #(1 2))))");
    }
}

static void test_bad_input_names_the_problem(void) {
    SCOPED_SCM_ENV(env) {
        assert_scm_error(env, "(dron-parse \"(1\\n  }\")", "dron-parse - line 2, column 3: unexpected closing");
        assert_scm_error(env, "(dron-parse 42)", "dron-parse - expects");
        assert_scm_error(env, "(dron-decode #u8(1 2 3))", "header truncated");
        assert_scm_error(env, "(dron-decode #u8(68 82 79 78 1 0 0 0 0 0 0 0 99))", "byte 12: unknown binary opcode");
        assert_scm_error(env, "(dron-encode (vector 1 2))", "vector");
        assert_scm_error(env, "(dron-encode (list 1 #\\a))", "a char has");
        assert_scm_error(env, "(dron-encode car)", "procedure");
        assert_scm_error(env, "(dron-encode (/ 1 3))", "rational");
        assert_scm_error(env, "(dron-encode (expt 2 80))", "64-bit");
        assert_scm_error(env, "(dron-encode +inf.0)", "non-finite");
        assert_scm_error(env, "(dron-encode '(1 . 2))", "improper");
        assert_scm_error(env, "(let ((l (list 1 2))) (set-cdr! (cdr l) l) (dron-encode l))", "circular");
        assert_scm_error(env, "(let ((l (list 1 2))) (set-car! l l) (dron-encode l))", "depth");
        assert_scm_error(env, "(dron-encode (dron-map (cons 1 2) (cons 1 3)))", "duplicate map key 1");
        assert_scm_error(env, "(dron-encode #(dron-map (1)))", "dron-map");
        assert_scm_error(env, "(dron-map 1)", "pairs");
        assert_scm_error(env, "(dron-keyword 1)", "symbol or string");
        assert_scm_error(env, "(dron-keyword-name 1)", "keyword");
        /* Names that text would read back as something else. */
        assert_scm_error(env, "(dron-format (dron-keyword \"a b\"))", "keyword \"a b\"");
        assert_scm_error(env, "(dron-format (dron-tagged \"\" 1))", "tag \"\"");
        assert_scm_error(env, "(dron-format 'nil)", "symbol \"nil\"");
        assert_scm_error(env, "(dron-format (string->symbol \"-5\"))", "symbol \"-5\"");
        /* The Scheme side stores names as C strings. */
        assert_scm_error(env, "(dron-keyword \"a\\x0;b\")", "NUL");
        assert_scm_error(env, "(dron-decode #u8(68 82 79 78 1 0 0 0 1 0 0 0 1 0 7 0))", "NUL");
    }
}

static void test_files(void) {
    const char* const tmp = getenv("TEST_TMPDIR") ? getenv("TEST_TMPDIR") : "/tmp";
    char              src[2048];
    SCOPED_SCM_ENV(env) {
        SCOPED_SCM_VAL(res) {
            snprintf(src, sizeof(src), "(define dir \"%s/\")", tmp);
            SUMMA_TEST_ASSERT(!summa_scheme_eval_cstr(env, src, &res).had);
        }
        assert_scm_true(env,
                        "(let ((v (dron-parse \"^World {:rows (\\\"#..#\\\" \\\"....\\\") :none nil}\")))"
                        "  (dron-write-file (string-append dir \"scm_w.dron\") v)"
                        "  (dron-write-file (string-append dir \"scm_w.dronb\") v)"
                        "  (and (equal? (dron-read-file (string-append dir \"scm_w.dron\")) v)"
                        "       (equal? (dron-read-file (string-append dir \"scm_w.dronb\")) v)))");
        /* A save that fails leaves the previous file alone. */
        assert_scm_error(env, "(dron-write-file (string-append dir \"scm_w.dron\") (list 1 car))", "procedure");
        assert_scm_error(env, "(dron-write-file (string-append dir \"scm_w.dron\") 'nil)", "symbol \"nil\"");
        assert_scm_true(env, "(dron-tagged? (dron-read-file (string-append dir \"scm_w.dron\")))");
        assert_scm_error(env, "(dron-write-file (string-append dir \"scm_w.txt\") 1)", ".dronb");
        assert_scm_error(env, "(dron-write-file (string-append dir \"no/such/dir.dron\") 1)", "dir.dron: cannot");
        assert_scm_error(env, "(dron-read-file (string-append dir \"absent.dron\"))", "absent.dron: cannot open");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("dron_scheme", argc, argv);
    SUMMA_TEST_RUN(test_every_type_survives_text_binary_and_scheme);
    SUMMA_TEST_RUN(test_scheme_api);
    SUMMA_TEST_RUN(test_bad_input_names_the_problem);
    SUMMA_TEST_RUN(test_files);
    return summa_test_end();
}
