#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#define SUMMA_SCHEME_IMPLEMENTATION
#include <summa/scheme/scheme.h>

#define SUMMA_STRING_IMPLEMENTATION
#include <summa/string/string.h>

#define SCOPED_GLOBAL_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(   \
        SummaSchemeEnvironment, var, summa_scheme_environment_make_global(), summa_scheme_environment_free)

static SummaSchemeError eval_all(const SummaSchemeEnvironment env, const char* program, SummaSchemeValue* out) {
    SummaSchemeError err = summa_scheme_eval_cstr(env, program, out);
    return err;
}

static void assert_prints(const char* program, const char* expected) {
    SCOPED_GLOBAL_ENV(env) {
        SummaSchemeValue       result = {};
        const SummaSchemeError err    = eval_all(env, program, &result);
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
        const SummaSchemeError err    = eval_all(env, program, &result);
        SUMMA_TEST_ASSERT(err.had);
        summa_scheme_value_free(&result);
    }
}

void test_scheme_numbers_exact_rationals_and_128bit_reduction(void) {
    assert_prints("(/ 1 3)", "1/3");
    assert_prints("(+ 1/3 1/6)", "1/2");
    assert_prints("(- 3/4 1/4)", "1/2");
    assert_prints("(* 2/3 3/5)", "2/5");
    assert_prints("(/ 2/3 4/9)", "3/2");
    assert_prints("(+ 1/2 1/2)", "1");
    assert_prints("(- 1/2 1/2)", "0");
    /* Large coprime/reducible fractions that overflow 64-bit cross-products
     * before GCD reduction, exercised via portable C23 128-bit helpers. */
    assert_prints("(+ 3037000501/3037000500 3037000499/3037000500)", "2");
    assert_prints("(* 1000000000/3 6/1000000000)", "2");
}

void test_scheme_numbers_predicates_and_contagion(void) {
    assert_prints("(list (number? 1+2i) (complex? 3/4) (real? 1+0i) (real? 1+2i) "
                  "(rational? 3/4) (rational? +inf.0) (integer? 3.0) (integer? 3/1) "
                  "(exact-integer? 4) (exact-integer? 4.0) (exact? 3/4) (inexact? 3.0))",
                  "(#t #t #t #f #t #f #t #t #t #f #t #t)");
    assert_prints("(list (finite? +inf.0) (finite? 1+2i) (infinite? -inf.0) "
                  "(infinite? +inf.0i) (nan? +nan.0) (nan? +nan.0+1i))",
                  "(#f #t #t #t #t #t)");
    assert_prints("(list (exact? (+ 1 1/2)) (inexact? (+ 1/2 0.5)) (inexact? (* 0 1.5)) "
                  "(exact? (* 0 1/2)) (+ 1/2 0.25))",
                  "(#t #t #t #t 0.75)");
}

void test_scheme_numbers_precision_comparisons(void) {
    assert_prints("(list (= 1 1.0 1/1 1+0i) (= 1/2 0.5) (< 1/3 1/2) (> 0.34 1/3))", "(#t #t #t #t)");
    /* Exact 64-bit integer 2^53 + 1 must NOT compare equal to (double)(2^53). */
    assert_prints("(= 9007199254740993 9007199254740992.0)", "#f");
    assert_prints("(< 9007199254740992.0 9007199254740993)", "#t");
    assert_prints("(> 9007199254740993 9007199254740992.0)", "#t");
    assert_prints("(= -0.0 0.0 0)", "#t");
    assert_prints("(list (eqv? 0.0 -0.0) (eqv? +nan.0 +nan.0) (eq? 1 1.0) (eqv? 1/2 2/4))", "(#f #t #f #t)");
}

void test_scheme_numbers_rounding_and_rationalize(void) {
    assert_prints("(list (floor 3.5) (floor -3.5) (floor 7/2) (floor -7/2))", "(3.0 -4.0 3 -4)");
    assert_prints("(list (ceiling 3.5) (ceiling -3.5) (ceiling 7/2) (ceiling -7/2))", "(4.0 -3.0 4 -3)");
    assert_prints("(list (truncate 3.5) (truncate -3.5) (truncate 7/2) (truncate -7/2))", "(3.0 -3.0 3 -3)");
    /* R7RS round ties to even. */
    assert_prints("(list (round 0.5) (round 1.5) (round 2.5) (round 7/2) (round 5/2))", "(0.0 2.0 2.0 4 2)");
    assert_prints("(list (round -0.5) (round -1.5) (round -7/2) (round -5/2))", "(-0.0 -2.0 -4 -2)");
    assert_prints("(list (rationalize 3/10 1/10) (rationalize (exact 0.3) 1/10))", "(1/3 1/3)");
    assert_prints("(<= (abs (- (rationalize 0.3 0.1) 0.3)) 0.1)", "#t");
}

void test_scheme_numbers_gcd_lcm_num_den_div_expt_square(void) {
    assert_prints("(list (gcd) (lcm) (gcd 32 -36) (lcm 32 -36) (lcm 32.0 -36) (gcd 12.0 -18))",
                  "(0 1 4 288 288.0 6.0)");
    assert_prints("(list (numerator 6/4) (denominator 6/4) (numerator -6/4) (denominator -6/4) "
                  "(numerator 3.5) (denominator 3.5))",
                  "(3 2 -3 2 7.0 2.0)");
    assert_prints("(list (floor-quotient 5 2) (floor-remainder 5 2) "
                  "(floor-quotient -5 2) (floor-remainder -5 2) "
                  "(floor-quotient 5 -2) (floor-remainder 5 -2) "
                  "(floor-quotient -5 -2) (floor-remainder -5 -2))",
                  "(2 1 -3 1 -3 -1 2 -1)");
    assert_prints("(list (truncate-quotient -5 2) (truncate-remainder -5 2) "
                  "(truncate-quotient 5 -2) (truncate-remainder 5 -2))",
                  "(-2 -1 -2 1)");
    assert_prints("(list (expt 2 10) (expt 2/3 -2) (expt 0 0) (expt 0.0 0) "
                  "(< (magnitude (- (expt -1+0i 1/2) 0+1i)) 1e-12) (square 3/4))",
                  "(1024 9/4 1 1.0 #t 9/16)");
    assert_prints("(list (square 2.0) (real? (square 2.0)) (< (square 2.0) 5) (square -3) (square 1.5) "
                  "(square (expt 2 40)) (square 1+2i) (square 1.0+2.0i) (exact? (square 2.0)))",
                  "(4.0 #t #t 9 2.25 1208925819614629174706176 -3+4i -3.0+4.0i #f)");
    assert_prints("(list (exact 1.5) (inexact 3/2) (inexact 1+1/2i) (exact 0.5-0.25i))",
                  "(3/2 1.5 1.0+0.5i 1/2-1/4i)");
}

void test_scheme_numbers_complex_and_inexact(void) {
    assert_prints("(list (make-rectangular 1 2) (make-rectangular 1/2 -3/4) "
                  "(real-part 3+4i) (imag-part 3+4i) (magnitude 3+4i))",
                  "(1+2i 1/2-3/4i 3 4 5)");
    assert_prints("(list (< (abs (- (real-part (make-polar 2 0)) 2.0)) 1e-12) "
                  "(< (abs (- (angle 0+1i) (* 2 (atan 1)))) 1e-12))",
                  "(#t #t)");
    assert_prints("(list (< (abs (- (exp (log 2.5)) 2.5)) 1e-12) "
                  "(< (abs (- (sin 0) 0)) 1e-12) (< (abs (- (cos 0) 1)) 1e-12) "
                  "(< (abs (- (tan 0) 0)) 1e-12) (< (abs (- (asin (sin 0.4)) 0.4)) 1e-12) "
                  "(< (abs (- (acos (cos 0.4)) 0.4)) 1e-12) (< (abs (- (atan 1 1) (/ (acos -1) 4))) 1e-12) "
                  "(= (sqrt 1/4) 1/2) (= (sqrt 9) 3) (sqrt -1))",
                  "(#t #t #t #t #t #t #t #t #t 0+1i)");
}

void test_scheme_numbers_bignums_and_exact_closed(void) {
    assert_prints("(exact-integer? (expt 2 100))", "#t");
    assert_prints("(integer? (expt 2 100))", "#t");
    assert_prints("(rational? (expt 2 100))", "#t");
    assert_prints("(real? (expt 2 100))", "#t");
    assert_prints("(number? (expt 2 100))", "#t");
    assert_prints("(number->string (expt 2 64))", "\"18446744073709551616\"");
    assert_prints("(expt 2 100)", "1267650600228229401496703205376");
    assert_prints("(- -9223372036854775808)", "9223372036854775808");
    assert_prints("(abs -9223372036854775808)", "9223372036854775808");
    assert_prints("(+ 9223372036854775807 1)", "9223372036854775808");
    assert_prints("(- -9223372036854775808 1)", "-9223372036854775809");
    assert_prints("(* 1000000000000 1000000000000)", "1000000000000000000000000");
    assert_prints("(exact? 100000000000000000000/3)", "#t");
    assert_prints("(+ 100000000000000000000/3 2/3)", "33333333333333333334");
    assert_prints("(call-with-values (lambda () (exact-integer-sqrt (expt 10 40))) list)",
                  "(100000000000000000000 0)");
    assert_prints("(sqrt 400000000000000000000/9)", "20000000000/3");
    assert_prints("(gcd (expt 2 100) (expt 2 90))", "1237940039285380274899124224");
    assert_prints("(lcm (expt 2 70) (* 3 (expt 2 69)))", "3541774862152233910272");
    assert_prints("(floor (/ (expt 10 30) 3))", "333333333333333333333333333333");
    assert_prints("(ceiling (- (/ (expt 10 30) 3)))", "-333333333333333333333333333333");
    assert_prints("(exact? (exact 1e100))", "#t");
    assert_prints("(exact? (exact 1e-50))", "#t");
    assert_prints("(< (abs (- (inexact (/ (expt 10 400) (* 3 (expt 10 400)))) (/ 1.0 3.0))) 1e-15)", "#t");
    assert_prints("(= (+ 1000000000000000000000/3 (* 100000000000000000000 +1i)) "
                  "(make-rectangular 1000000000000000000000/3 100000000000000000000))",
                  "#t");
    assert_prints("(list (expt -1 (expt 2 100)) (expt -1 (+ 1 (expt 2 100))))", "(1 -1)");
    assert_prints("(list (real? (expt -0.05 2)) (< (abs (- (expt -0.05 2) 0.0025)) 1e-15) "
                  "(real? (expt -0.05 3)) (< (abs (+ (expt -0.05 3) 0.000125)) 1e-15) "
                  "(real? (expt -2.0 0)) (= (expt -2.0 0) 1.0) "
                  "(real? (expt -2.0 -3)) (= (expt -2.0 -3) -0.125) "
                  "(= (expt -1.0 (+ (expt 2 100) 1)) -1.0) "
                  "(real? (expt -2.0 2.0)) (= (expt -2.0 2.0) 4.0) "
                  "(real? (expt -2.0 0.5)) (complex? (expt -2.0 0.5)))",
                  "(#t #t #t #t #t #t #t #t #t #t #t #f #t)");
    assert_prints("(cond-expand (exact-closed #t) (else #f))", "#t");
    assert_prints("(real? -2.5+0i)", "#t");
    assert_prints("(real? -2.5+0.0i)", "#f");
}

void test_scheme_numbers_string_conversions_and_errors(void) {
    assert_prints("(list (number->string 255 2) (number->string 255 8) "
                  "(number->string -255 16) (number->string 3/4 2))",
                  "(\"11111111\" \"377\" \"-ff\" \"11/100\")");
    assert_prints("(list (string->number \"11111111\" 2) (string->number \"#xFF\" 10) "
                  "(string->number \"#e#o77\") (string->number \"+i\") (string->number \"1-2i\") "
                  "(string->number \"100\" 8))",
                  "(255 255 63 0+1i 1-2i 64)");
    assert_fails("(gcd 1/2 1/3)");
    assert_fails("(lcm 1/2 1)");
    assert_fails("(sqrt-bad-name)");
    assert_fails("(/ 1/2 0)");
    assert_fails("(exact +inf.0)");
    assert_fails("(number->string 10 3)");
    assert_fails("(< 1 1+2i)");
}

int main(int argc, char** argv) {
    summa_test_begin("scheme.numbers", argc, argv);
    SUMMA_TEST_RUN(test_scheme_numbers_exact_rationals_and_128bit_reduction);
    SUMMA_TEST_RUN(test_scheme_numbers_predicates_and_contagion);
    SUMMA_TEST_RUN(test_scheme_numbers_precision_comparisons);
    SUMMA_TEST_RUN(test_scheme_numbers_rounding_and_rationalize);
    SUMMA_TEST_RUN(test_scheme_numbers_gcd_lcm_num_den_div_expt_square);
    SUMMA_TEST_RUN(test_scheme_numbers_complex_and_inexact);
    SUMMA_TEST_RUN(test_scheme_numbers_bignums_and_exact_closed);
    SUMMA_TEST_RUN(test_scheme_numbers_string_conversions_and_errors);
    return summa_test_end();
}
