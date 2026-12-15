#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#define SUMMA_SCHEME_IMPLEMENTATION
#include <summa/scheme/scheme.h>

#define SUMMA_STRING_IMPLEMENTATION
#include <summa/string/string.h>

#define SCOPED_GLOBAL_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(   \
        SummaSchemeEnvironment, var, summa_scheme_environment_make_global(), summa_scheme_environment_free)

static void assert_prints(const char* program, const char* expected) {
    SCOPED_GLOBAL_ENV(env) {
        SummaSchemeValue       result = {};
        const SummaSchemeError err    = summa_scheme_eval_cstr(env, program, &result);
        SUMMA_TEST_ASSERT_MSG(!err.had, err.message);
        if (!err.had) {
            SUMMA_TEST_SCOPED_FILE(f) {
                const SummaSchemeError print_err = summa_scheme_print(result, f.file);
                SUMMA_TEST_ASSERT(!print_err.had);
                SUMMA_TEST_ASSERT_FILE_EQ_STR(f, expected);
            }
        }
        summa_scheme_value_free(&result);
    }
}

static void assert_fails(const char* program) {
    SCOPED_GLOBAL_ENV(env) {
        SummaSchemeValue       result = {};
        const SummaSchemeError err    = summa_scheme_eval_cstr(env, program, &result);
        SUMMA_TEST_ASSERT(err.had);
        summa_scheme_value_free(&result);
    }
}

void test_scheme_char_unicode_and_comparisons(void) {
    assert_prints("(list (char=? #\\a #\\a #\\a) (char<? #\\a #\\b #\\λ) "
                  "(char-ci=? #\\A #\\a) (char-ci=? #\\Σ #\\σ #\\ς) "
                  "(char-ci<? #\\a #\\B))",
                  "(#t #t #t #t #t)");
    assert_prints("(list (char-alphabetic? #\\λ) (char-numeric? #\\٥) (char-whitespace? #\\space) "
                  "(char-upper-case? #\\Δ) (char-lower-case? #\\δ) "
                  "(digit-value #\\7) (digit-value #\\٠) (digit-value #\\a))",
                  "(#t #t #t #t #t 7 0 #f)");
    assert_prints("(list (char-upcase #\\a) (char-downcase #\\Δ) (char-foldcase #\\Σ))", "(#\\A #\\δ #\\σ)");
}

void test_scheme_strings_unicode_utf8_and_mutations(void) {
    assert_prints("(list (string-length \"aλ🎉\") (string-ref \"aλ🎉\" 1) (string-ref \"aλ🎉\" 2) "
                  "(substring \"aλ🎉b\" 1 3))",
                  "(3 #\\λ #\\🎉 \"λ🎉\")");
    /* string-set! replacing a 1-byte ASCII char with a 4-byte emoji and back. */
    assert_prints("(let ((s (string-copy \"abc\"))) "
                  "(string-set! s 1 #\\🎉) "
                  "(let ((first (string-copy s))) "
                  "(string-set! s 1 #\\B) "
                  "(list first s (string-length first) (string-length s))))",
                  "(\"a🎉c\" \"aBc\" 3 3)");
    assert_prints("(list (string-ci=? \"Straße\" \"STRASSE\") (string-ci=? \"λ\" \"Λ\") "
                  "(string-downcase \"Σ\") (string-upcase \"straße\") (string-foldcase \"Straße\"))",
                  "(#t #t \"σ\" \"STRASSE\" \"strasse\")");
    assert_prints("(let ((s (make-string 3 #\\λ))) "
                  "(string-fill! s #\\a 1 2) "
                  "(let ((dst (string-copy \"12345\"))) "
                  "(string-copy! dst 1 \"λ🎉\" 0 2) "
                  "(list s dst (string->list \"aλ\") (list->string '(#\\λ #\\b)))))",
                  "(\"λaλ\" \"1λ🎉45\" (#\\a #\\λ) \"λb\")");
    assert_prints("(list (string->utf8 \"aλ\") (utf8->string #u8(97 206 187)))", "(#u8(97 206 187) \"aλ\")");
    assert_fails("(utf8->string #u8(255))");
}

void test_scheme_vectors_full_api(void) {
    assert_prints("(let ((v (make-vector 4 'x))) "
                  "(vector-set! v 1 'y) "
                  "(let ((v2 (vector-copy v 1 3))) "
                  "(vector-copy! v 2 v2) "
                  "(vector-fill! v2 'z 0 1) "
                  "(list (vector-length v) (vector-ref v 2) v v2 "
                  "(vector-append #(1 2) #(3)) (vector->list #(a b)) (list->vector '(c d)) "
                  "(vector->string #(#\\a #\\λ)) (string->vector \"aλ\"))))",
                  "(4 y #(x y y x) #(z x) #(1 2 3) (a b) #(c d) \"aλ\" #(#\\a #\\λ))");
}

void test_scheme_bytevectors_full_api(void) {
    assert_prints("(let ((bv (make-bytevector 4 7))) "
                  "(bytevector-u8-set! bv 1 200) "
                  "(let ((c (bytevector-copy bv 1 3))) "
                  "(bytevector-copy! bv 2 c) "
                  "(list (bytevector? bv) (bytevector-length bv) (bytevector-u8-ref bv 1) "
                  "bv c (bytevector-append #u8(1 2) #u8(3 4)))))",
                  "(#t 4 200 #u8(7 200 200 7) #u8(200 7) #u8(1 2 3 4))");
    assert_fails("(bytevector 256)");
    assert_fails("(bytevector-u8-set! #u8(1) 0 -1)");
}

void test_scheme_booleans_and_symbols_variadic(void) {
    assert_prints("(list (boolean=? #t #t #true) (boolean=? #t #f) "
                  "(symbol=? 'foo 'foo) (symbol=? 'foo 'bar) (symbol=? 'a 'a 'a))",
                  "(#t #f #t #f #t)");
    assert_fails("(boolean=? #t 1)");
    assert_fails("(symbol=? 'a \"a\")");
}

int main(int argc, char** argv) {
    summa_test_begin("scheme.containers", argc, argv);
    SUMMA_TEST_RUN(test_scheme_char_unicode_and_comparisons);
    SUMMA_TEST_RUN(test_scheme_strings_unicode_utf8_and_mutations);
    SUMMA_TEST_RUN(test_scheme_vectors_full_api);
    SUMMA_TEST_RUN(test_scheme_bytevectors_full_api);
    SUMMA_TEST_RUN(test_scheme_booleans_and_symbols_variadic);
    return summa_test_end();
}
