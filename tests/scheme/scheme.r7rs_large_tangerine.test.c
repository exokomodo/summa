#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <summa/scheme/scheme.h>
#include <summa/scheme/scheme.h> /* verify include guard */
#define SUMMA_SCHEME_IMPLEMENTATION
#include <summa/scheme/scheme.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define SCOPED_GLOBAL_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(   \
        SummaSchemeEnvironment, var, summa_scheme_environment_make_global(), summa_scheme_environment_free)

static SummaSchemeError eval_src(const SummaSchemeEnvironment env, const char* src, SummaSchemeValue* out) {
    return summa_scheme_eval_cstr(env, src, out);
}

static void assert_eval_bool(const SummaSchemeEnvironment env, const char* src, bool expected) {
    SummaSchemeValue       out = summa_scheme_unspecified();
    const SummaSchemeError err = eval_src(env, src, &out);
    SUMMA_TEST_ASSERT_MSG(!err.had, err.message);
    if (!err.had) {
        SUMMA_TEST_ASSERT_EQ(SummaSchemeBooleanType, out.type);
        if (out.type == SummaSchemeBooleanType) {
            SUMMA_TEST_ASSERT_EQ(expected, out.value.boolean.value);
        }
    }
    summa_scheme_value_free(&out);
}

static void assert_eval_int(const SummaSchemeEnvironment env, const char* src, int64_t expected) {
    SummaSchemeValue       out = summa_scheme_unspecified();
    const SummaSchemeError err = eval_src(env, src, &out);
    SUMMA_TEST_ASSERT_MSG(!err.had, err.message);
    if (!err.had) {
        SUMMA_TEST_ASSERT_EQ(SummaSchemeIntegerType, out.type);
        if (out.type == SummaSchemeIntegerType) {
            SUMMA_TEST_ASSERT_EQ_INT(expected, out.value.integer.value);
        }
    }
    summa_scheme_value_free(&out);
}

static void assert_eval_str(const SummaSchemeEnvironment env, const char* src, const char* expected) {
    SummaSchemeValue       out = summa_scheme_unspecified();
    const SummaSchemeError err = eval_src(env, src, &out);
    SUMMA_TEST_ASSERT_MSG(!err.had, err.message);
    if (!err.had) {
        SUMMA_TEST_ASSERT_EQ(SummaSchemeStringType, out.type);
        if (out.type == SummaSchemeStringType) {
            SUMMA_TEST_ASSERT_EQ_STR(expected, out.value.string.value->value);
        }
    }
    summa_scheme_value_free(&out);
}

static void assert_eval_err(const SummaSchemeEnvironment env, const char* src) {
    SummaSchemeValue       out = summa_scheme_unspecified();
    const SummaSchemeError err = eval_src(env, src, &out);
    SUMMA_TEST_ASSERT(err.had);
    summa_scheme_value_free(&out);
}

static void make_tmp_path(char* buf, size_t size, const char* suffix) {
    const char* dir = getenv("TEST_TMPDIR");
    if (!dir || !*dir) {
        dir = "/tmp";
    }
    snprintf(buf, size, "%s/summa_tangerine_%s", dir, suffix);
}

static void write_text_file(const char* path, const char* content) {
    FILE* fp = fopen(path, "wb");
    SUMMA_TEST_ASSERT_NOT_NULL(fp);
    if (fp) {
        fwrite(content, 1u, strlen(content), fp);
        fclose(fp);
    }
}

void test_tangerine_library_availability(void) {
    SUMMA_TEST_ASSERT(SUMMA_SCHEME_R7RS_LARGE_TANGERINE_LIB_COUNT >= 25u);
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_int(env, "(begin (import (scheme base) (scheme fixnum)) fx-width)", 64);
        assert_eval_bool(env,
                         "(and (cond-expand ((library (scheme fixnum)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme flonum)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme bitwise)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme division)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme bytevector)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme mapping)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme mapping hash)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme regex)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme show)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme show base)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme show numeric)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme show columnar)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme vector base)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme vector u8)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme vector s8)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme vector u16)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme vector s16)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme vector u32)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme vector s32)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme vector u64)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme vector s64)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme vector f32)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme vector f64)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme vector c64)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme vector c128)) #t) (else #f)))",
                         true);
    }
}

void test_tangerine_fixnum(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (scheme fixnum))\n"
                         "  (and (= fx-width 64)\n"
                         "       (= fx-greatest 9223372036854775807)\n"
                         "       (= fx-least -9223372036854775808)\n"
                         "       (fixnum? fx-greatest)\n"
                         "       (fixnum? fx-least)\n"
                         "       (not (fixnum? (+ fx-greatest 1)))\n"
                         "       (not (fixnum? (- fx-least 1)))\n"
                         "       (not (fixnum? 1.0))\n"
                         "       (fx=? 5 5 5)\n"
                         "       (fx<? -3 0 4 9)\n"
                         "       (fx>? 9 4 0 -3)\n"
                         "       (fx<=? 1 1 2)\n"
                         "       (fx>=? 2 1 1)\n"
                         "       (fxzero? 0) (not (fxzero? 1))\n"
                         "       (fxpositive? 7) (fxnegative? -7)\n"
                         "       (fxodd? -3) (fxeven? -4)\n"
                         "       (= (fxmax 3 9 2) 9)\n"
                         "       (= (fxmin 3 9 2) 2)\n"
                         "       (= (fx+ 10 32) 42)\n"
                         "       (= (fx- 10 32) -22)\n"
                         "       (= (fxneg -42) 42)\n"
                         "       (= (fx* 6 7) 42)\n"
                         "       (= (fxquotient -7 2) -3)\n"
                         "       (= (fxremainder -7 2) -1)\n"
                         "       (= (fxabs -42) 42)\n"
                         "       (= (fxsquare -9) 81)\n"
                         "       (equal? (let-values (((s r) (fxsqrt 20))) (list s r)) '(4 4))))",
                         true);

        /* Carry ops and two's-complement bit ops including bit 63 sign boundary */
        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (scheme fixnum))\n"
                         "  (and (equal? (let-values (((r c) (fx+/carry fx-greatest 1 0))) (list r c))\n"
                         "               (list fx-least 1))\n"
                         "       (equal? (let-values (((r c) (fx-/carry fx-least 1 0))) (list r c))\n"
                         "               (list fx-greatest -1))\n"
                         "       (equal? (let-values (((r c) (fx*/carry 1000000000000 1000000000000 5))) (list r c))\n"
                         "               (let* ((p (+ (* 1000000000000 1000000000000) 5)))\n"
                         "                 (let-values (((r c) (fx*/carry 1000000000000 1000000000000 5)))\n"
                         "                   (and (fixnum? r) (fixnum? c)\n"
                         "                        (= (+ (* c (expt 2 64)) r) p)\n"
                         "                        (list r c)))))\n"
                         "       (= (fxnot 0) -1)\n"
                         "       (= (fxand) -1)\n"
                         "       (= (fxior) 0)\n"
                         "       (= (fxxor) 0)\n"
                         "       (= (fxand #b1101 #b1011 #b1001) #b1001)\n"
                         "       (= (fxior #b1000 #b0010 #b0001) #b1011)\n"
                         "       (= (fxxor #b1100 #b1010) #b0110)\n"
                         "       (= (fxarithmetic-shift 3 4) 48)\n"
                         "       (= (fxarithmetic-shift-left 3 4) 48)\n"
                         "       (= (fxarithmetic-shift-right -16 2) -4)\n"
                         "       (= (fxbit-count #b101101) 4)\n"
                         "       (= (fxbit-count -2) 1)\n"
                         "       (= (fxlength 0) 0)\n"
                         "       (= (fxlength 15) 4)\n"
                         "       (= (fxif #b1100 #b1010 #b0101) #b1001)\n"
                         "       (fxbit-set? 3 #b1000)\n"
                         "       (fxbit-set? 63 fx-least)\n"
                         "       (not (fxbit-set? 63 fx-greatest))\n"
                         "       (= (fxcopy-bit 63 0 #t) fx-least)\n"
                         "       (= (fxcopy-bit 63 -1 #f) fx-greatest)\n"
                         "       (= (fxfirst-set-bit 0) -1)\n"
                         "       (= (fxfirst-set-bit 24) 3)\n"
                         "       (= (fxbit-field #b11010110 2 6) #b0101)\n"
                         "       (= (fxbit-field-rotate #b101100 1 1 5) #b111000)\n"
                         "       (= (fxbit-field-rotate 1 63 0 64) fx-least)\n"
                         "       (= (fxbit-field-reverse #b10110 0 5) #b01101)\n"
                         "       (= (fxbit-field-reverse 1 0 64) fx-least)))",
                         true);

        assert_eval_err(env, "(begin (import (scheme fixnum)) (fx+ fx-greatest 1))");
        assert_eval_err(env, "(begin (import (scheme fixnum)) (fxneg fx-least))");
        assert_eval_err(env, "(begin (import (scheme fixnum)) (fxquotient fx-least -1))");
    }
}

void test_tangerine_flonum(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (scheme inexact) (scheme flonum))\n"
                         "  (define (near a b eps) (< (flabs (fl- a b)) eps))\n"
                         "  (and (flonum? fl-pi) (flonum? fl-e) (flonum? fl-greatest) (flonum? fl-least)\n"
                         "       (fl=? 1.0 (fl+ (fl/ fl-epsilon 2.0) 1.0))\n"
                         "       (near fl-pi 3.141592653589793 1e-15)))",
                         true);

        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (scheme inexact) (scheme flonum))\n"
                         "  (define (near a b eps) (< (flabs (fl- a b)) eps))\n"
                         "  (and (> (fl+ 1.0 fl-epsilon) 1.0)\n"
                         "       (> fl-least 0.0)\n"
                         "       (flfinite? fl-greatest)\n"
                         "       (flinfinite? (fl* fl-greatest 2.0))\n"
                         "       (eq? fl-fast-fl+* #t)\n"
                         "       (exact-integer? fl-integer-exponent-zero)\n"
                         "       (exact-integer? fl-integer-exponent-nan)\n"
                         "       (near fl-phi 1.618033988749895 1e-14)\n"
                         "       (near fl-euler 0.5772156649015329 1e-14)\n"
                         "       (near fl-gamma-1/2 (flsqrt fl-pi) 1e-14)\n"
                         "       (fl=? (flcopysign 3.5 -2.0) -3.5)\n"
                         "       (fl=? (make-flonum 1.5 3) 12.0)\n"
                         "       (> (fladjacent 1.0 2.0) 1.0)\n"
                         "       (= (flsign-bit 0.0) 0)\n"
                         "       (= (flsign-bit -0.0) 1)\n"
                         "       (= (flsign-bit -5.0) 1)\n"
                         "       (let-values (((ip fp) (flinteger-fraction -3.25)))\n"
                         "         (and (fl=? ip -3.0) (fl=? fp -0.25)))\n"
                         "       (let-values (((ip fp) (flinteger-fraction -0.5)))\n"
                         "         (and (= (flsign-bit ip) 1) (fl=? fp -0.5)))\n"
                         "       (let-values (((f e) (flnormalized-fraction-exponent 6.0)))\n"
                         "         (and (fl=? f 0.75) (= e 3)))\n"
                         "       (fl=? (flexponent 8.0) 3.0)\n"
                         "       (= (flinteger-exponent 8.0) 3)\n"
                         "       (flnormalized? 1.0) (not (fldenormalized? 1.0))\n"
                         "       (fldenormalized? fl-least) (not (flnormalized? fl-least))\n"
                         "       (flunordered? +nan.0 1.0)\n"
                         "       (flodd? 3.0) (fleven? -4.0)\n"
                         "       (fl=? (flmax) -inf.0) (fl=? (flmin) +inf.0)\n"
                         "       (fl=? (flmax 1.0 +nan.0 5.0 2.0) 5.0)\n"
                         "       (fl=? (flmin 1.0 +nan.0 -5.0 2.0) -5.0)\n"
                         "       (flnan? (flmax +nan.0 +nan.0))\n"
                         "       (fl=? (fl+* 2.0 3.0 4.0) 10.0)\n"
                         "       (fl=? (flabsdiff 2.5 6.0) 3.5)\n"
                         "       (fl=? (flposdiff 2.5 6.0) 0.0)\n"
                         "       (fl=? (flposdiff 6.0 2.5) 3.5)\n"
                         "       (fl=? (flsgn -0.0) -1.0)\n"
                         "       (fl=? (flnumerator 0.75) 3.0)\n"
                         "       (fl=? (fldenominator 0.75) 4.0)\n"
                         "       (fl=? (fldenominator +inf.0) 1.0)\n"
                         "       (flnan? (flsqrt -1.0))\n"
                         "       (flnan? (fllog -1.0))\n"
                         "       (flnan? (flasin 2.0))\n"
                         "       (flnan? (flacos -2.0))\n"
                         "       (flnan? (flexpt -2.0 0.5))\n"
                         "       (fl=? (flexpt -1.0 +inf.0) 1.0)\n"
                         "       (near (flcbrt 27.0) 3.0 1e-14)\n"
                         "       (near (flhypot 3.0 4.0) 5.0 1e-14)\n"
                         "       (near ((make-fllog-base 2.0) 32.0) 5.0 1e-14)\n"
                         "       (near (flexp-1 1e-8) 1e-8 1e-15)\n"
                         "       (near (fllog1+ 1e-8) 1e-8 1e-15)\n"
                         "       (near (flsinh 0.0) 0.0 1e-15)\n"
                         "       (near (flcosh 0.0) 1.0 1e-15)\n"
                         "       (near (flasinh (flsinh 0.7)) 0.7 1e-14)\n"
                         "       (near (flacosh (flcosh 1.3)) 1.3 1e-14)\n"
                         "       (near (flatanh (fltanh 0.4)) 0.4 1e-14)\n"
                         "       (fl=? (flquotient 7.0 2.0) 3.0)\n"
                         "       (let-values (((r q) (flremquo 7.0 4.0)))\n"
                         "         (and (fl=? r -1.0) (= q 2)))\n"
                         "       (near (flgamma 5.0) 24.0 1e-12)\n"
                         "       (let-values (((lv sg) (flloggamma -2.5)))\n"
                         "         (and (flfinite? lv) (fl=? sg -1.0)))\n"
                         "       (near (flerf 1.0) 0.8427007929497149 1e-14)\n"
                         "       (near (flerfc 1.0) 0.15729920705028513 1e-14)\n"
                         "       (fl=? (flfirst-bessel 0 0.0) 1.0)\n"
                         "       (fl=? (flfirst-bessel 1 0.0) 0.0)\n"
                         "       (near (flfirst-bessel 0 1.0) 0.7651976865579666 1e-13)\n"
                         "       (near (flfirst-bessel 1 1.0) 0.4400505857449335 1e-13)\n"
                         "       (near (flfirst-bessel -1 1.0) -0.4400505857449335 1e-13)\n"
                         "       (near (flfirst-bessel 0 500.0) -0.034100556880732 1e-11)\n"
                         "       (near (flsecond-bessel 0 1.0) 0.08825696421567696 1e-12)\n"
                         "       (near (flsecond-bessel 1 1.0) -0.7812128213002887 1e-12)\n"
                         "       (near (flsecond-bessel 2 1.0) -1.6506826068162543 1e-12)\n"
                         "       (near (flsecond-bessel 0 20.0) 0.06264059680938382 1e-11)\n"
                         "       (fl=? (flsecond-bessel 0 0.0) -inf.0)\n"
                         "       (flnan? (flsecond-bessel 0 -1.0))))",
                         true);
    }
}

void test_tangerine_bitwise(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(
            env,
            "(begin\n"
            "  (import (scheme base) (scheme bitwise))\n"
            "  (let ((big (expt 2 80)))\n"
            "    (and (= (bitwise-not 0) -1)\n"
            "         (= (bitwise-and) -1)\n"
            "         (= (bitwise-ior) 0)\n"
            "         (= (bitwise-xor) 0)\n"
            "         (= (bitwise-eqv) -1)\n"
            "         (= (bitwise-eqv #b1010 #b1100) (bitwise-not #b0110))\n"
            "         (= (bitwise-nand 5 3) (bitwise-not 1))\n"
            "         (= (bitwise-nor 5 3) (bitwise-not 7))\n"
            "         (= (bitwise-andc1 #b1010 #b1100) #b0100)\n"
            "         (= (bitwise-andc2 #b1100 #b1010) #b0100)\n"
            "         (= (bitwise-orc1 #b1010 #b1100) (bitwise-not #b0010))\n"
            "         (= (bitwise-orc2 #b1100 #b1010) (bitwise-not #b0010))\n"
            "         (= (arithmetic-shift 1 80) big)\n"
            "         (= (bit-count (+ big 7)) 4)\n"
            "         (= (bit-count -1) 0)\n"
            "         (= (integer-length big) 81)\n"
            "         (= (bitwise-if #b1100 #b1010 #b0101) #b1001)\n"
            "         (bit-set? 80 big)\n"
            "         (= (copy-bit 80 0 #t) big)\n"
            "         (= (bit-swap 0 2 #b001) #b100)\n"
            "         (any-bit-set? #b100 #b110)\n"
            "         (every-bit-set? #b101 #b111)\n"
            "         (= (first-set-bit big) 80)\n"
            "         (= (bit-field #b110110 1 4) #b011)\n"
            "         (bit-field-any? #b1000 3 4)\n"
            "         (bit-field-every? #b1110 1 4)\n"
            "         (= (bit-field-clear #b1111 1 3) #b1001)\n"
            "         (= (bit-field-set #b1001 1 3) #b1111)\n"
            "         (= (bit-field-replace #b1111 #b01 1 3) #b1011)\n"
            "         (= (bit-field-replace-same #b1111 #b0010 1 3) #b1011)\n"
            "         (= (bit-field-rotate #b1011 1 0 4) #b0111)\n"
            "         (= (bit-field-reverse #b1011 0 4) #b1101)\n"
            "         (equal? (bits->list #b1011) '(#t #t #f #t))\n"
            "         (equal? (bits->list #b101 5) '(#t #f #t #f #f))\n"
            "         (= (list->bits '(#t #f #t)) 5)\n"
            "         (equal? (bits->vector #b101) #(#t #f #t))\n"
            "         (= (vector->bits #(#f #t #t)) 6)\n"
            "         (= (bits #t #f #t #t) #b1101)\n"
            "         (= (bitwise-fold (lambda (b c) (if b (+ c 1) c)) 0 #b10110) 3)\n"
            "         (let ((n 0)) (bitwise-for-each (lambda (b) (when b (set! n (+ n 1)))) #b1101) (= n 3))\n"
            "         (= (bitwise-unfold (lambda (x) (= x 4)) even? (lambda (x) (+ x 1)) 0) #b0101)\n"
            "         (let ((g (make-bitwise-generator #b101)))\n"
            "           (equal? (list (g) (g) (g) (g)) '(#t #f #t #f))))))",
            true);
    }
}

void test_tangerine_division(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (scheme division))\n"
                         "  (define (chk-mode div/ qfn rfn n d eq er)\n"
                         "    (let-values (((q r) (div/ n d)))\n"
                         "      (and (= q eq) (= r er) (= (qfn n d) eq) (= (rfn n d) er)\n"
                         "           (= (+ (* q d) r) n))))\n"
                         "  (and (chk-mode ceiling/ ceiling-quotient ceiling-remainder 7 3 3 -2)\n"
                         "       (chk-mode ceiling/ ceiling-quotient ceiling-remainder -7 3 -2 -1)\n"
                         "       (chk-mode ceiling/ ceiling-quotient ceiling-remainder 7 -3 -2 1)\n"
                         "       (chk-mode ceiling/ ceiling-quotient ceiling-remainder -7 -3 3 2)\n"
                         "       (chk-mode floor/ floor-quotient floor-remainder -7 3 -3 2)\n"
                         "       (chk-mode truncate/ truncate-quotient truncate-remainder -7 3 -2 -1)\n"
                         "       (chk-mode round/ round-quotient round-remainder 2 4 0 2)\n"
                         "       (chk-mode round/ round-quotient round-remainder 6 4 2 -2)\n"
                         "       (chk-mode round/ round-quotient round-remainder -2 4 0 -2)\n"
                         "       (chk-mode round/ round-quotient round-remainder -6 4 -2 2)\n"
                         "       (chk-mode round/ round-quotient round-remainder 6 -4 -2 -2)\n"
                         "       (chk-mode euclidean/ euclidean-quotient euclidean-remainder 7 -3 -2 1)\n"
                         "       (chk-mode euclidean/ euclidean-quotient euclidean-remainder -7 -3 3 2)\n"
                         "       (chk-mode euclidean/ euclidean-quotient euclidean-remainder -6 -3 2 0)\n"
                         "       (chk-mode balanced/ balanced-quotient balanced-remainder 2 4 1 -2)\n"
                         "       (chk-mode balanced/ balanced-quotient balanced-remainder 6 4 2 -2)\n"
                         "       (chk-mode balanced/ balanced-quotient balanced-remainder -2 4 0 -2)\n"
                         "       (chk-mode balanced/ balanced-quotient balanced-remainder 2 -4 -1 -2)\n"
                         "       (chk-mode balanced/ balanced-quotient balanced-remainder 1 4 0 1)\n"
                         "       (chk-mode balanced/ balanced-quotient balanced-remainder 3 4 1 -1)\n"
                         "       (let* ((big (+ (expt 2 90) 5)))\n"
                         "         (let-values (((q r) (balanced/ big 4)))\n"
                         "           (and (= (+ (* q 4) r) big) (<= -2 r) (< r 2))))))",
                         true);
    }
}

void test_tangerine_bytevector(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (scheme bytevector))\n"
                         "  (let ((bv (make-bytevector 16 0)))\n"
                         "    (bytevector-fill! bv -1 2 5)\n"
                         "    (and (memq (native-endianness) '(big little))\n"
                         "         (eq? (endianness big) 'big)\n"
                         "         (eq? (endianness little) 'little)\n"
                         "         (eq? (endianness native) (native-endianness))\n"
                         "         (= (bytevector-u8-ref bv 2) 255)\n"
                         "         (= (bytevector-s8-ref bv 3) -1)\n"
                         "         (begin (bytevector-s8-set! bv 0 -42) (= (bytevector-s8-ref bv 0) -42))\n"
                         "         (bytevector=? #u8(1 2 3) (u8-list->bytevector '(1 2 3)))\n"
                         "         (equal? (bytevector->u8-list #u8(4 5 6)) '(4 5 6)))))\n",
                         true);

        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (scheme bytevector))\n"
                         "  (let ((bv (make-bytevector 16 0)))\n"
                         "    (bytevector-u16-set! bv 0 #x1234 (endianness big))\n"
                         "    (bytevector-s16-set! bv 2 -1234 (endianness little))\n"
                         "    (bytevector-u32-native-set! bv 4 #xdeadbeef)\n"
                         "    (bytevector-s64-set! bv 8 -9000000000000000000 (endianness big))\n"
                         "    (and (= (bytevector-u8-ref bv 0) #x12)\n"
                         "         (= (bytevector-u16-ref bv 0 'big) #x1234)\n"
                         "         (= (bytevector-s16-ref bv 2 'little) -1234)\n"
                         "         (= (bytevector-u32-native-ref bv 4) #xdeadbeef)\n"
                         "         (= (bytevector-s64-ref bv 8 'big) -9000000000000000000))))",
                         true);

        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (scheme bytevector))\n"
                         "  (let* ((bv (sint-list->bytevector '(-100000 0 123456) 'little 3))\n"
                         "         (lst (bytevector->sint-list bv 'little 3))\n"
                         "         (ubv (uint-list->bytevector '(1 65535) 'big 2))\n"
                         "         (ulst (bytevector->uint-list ubv 'big 2))\n"
                         "         (fbv (make-bytevector 16 0)))\n"
                         "    (bytevector-ieee-single-set! fbv 0 -3.25 'big)\n"
                         "    (bytevector-ieee-double-set! fbv 4 123.625 'little)\n"
                         "    (bytevector-ieee-double-native-set! fbv 4 -42.5)\n"
                         "    (and (equal? lst '(-100000 0 123456))\n"
                         "         (equal? ulst '(1 65535))\n"
                         "         (= (bytevector-ieee-single-ref fbv 0 'big) -3.25)\n"
                         "         (= (bytevector-ieee-double-native-ref fbv 4) -42.5))))",
                         true);

        /* UTF-16 and UTF-32 with supplementary codepoints and BOM detection */
        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (scheme bytevector))\n"
                         "  (let* ((s \"A😀λ\")\n"
                         "         (u16b (string->utf16 s 'big))\n"
                         "         (u16l (string->utf16 s 'little))\n"
                         "         (u16bom (bytevector-append #u8(#xff #xfe) u16l))\n"
                         "         (u32l (string->utf32 s 'little))\n"
                         "         (u32bom (bytevector-append #u8(#x00 #x00 #xfe #xff) (string->utf32 s 'big))))\n"
                         "    (and (equal? (utf16->string u16b 'big) s)\n"
                         "         (equal? (utf16->string u16l 'little) s)\n"
                         "         (equal? (utf16->string u16bom 'big) s)\n"
                         "         (equal? (utf32->string u32l 'little) s)\n"
                         "         (equal? (utf32->string u32bom 'little) s))))",
                         true);
    }
}

void test_tangerine_mapping(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(
            env,
            "(begin\n"
            "  (import (scheme base) (scheme comparator) (scheme mapping))\n"
            "  (let* ((c (make-default-comparator))\n"
            "         (m1 (mapping c 'b 2 'a 1 'b 99 'c 3))\n"
            "         (m2 (mapping-set m1 'd 4 'b 20))\n"
            "         (m3 (mapping-adjoin m1 'b 999 'e 5))\n"
            "         (m4 (mapping-delete m2 'a 'c 'missing)))\n"
            "    (and (mapping? m1)\n"
            "         (= (mapping-size m1) 3)\n"
            "         (= (mapping-ref m1 'b) 2)\n"
            "         (= (mapping-ref m2 'b) 20)\n"
            "         (= (mapping-ref m3 'b) 2)\n"
            "         (= (mapping-ref/default m3 'z 77) 77)\n"
            "         (equal? (mapping-keys m1) '(a b c))\n"
            "         (equal? (mapping-values m1) '(1 2 3))\n"
            "         (equal? (mapping->alist m4) '((b . 20) (d . 4)))\n"
            "         (mapping=? c m1 (alist->mapping (make-default-comparator) '((c . 3) (a . 1) (b . 2))))\n"
            "         (let ((rev-sym (make-comparator symbol? eq?\n"
            "                         (lambda (x y) (string>? (symbol->string x) (symbol->string y)))\n"
            "                         symbol-hash)))\n"
            "           (not (mapping=? c m1 (mapping rev-sym 'a 1 'b 2 'c 3)))))))",
            true);

        /* 60-element AVL stress, split, range, predecessor/successor, search, catenate */
        assert_eval_bool(
            env,
            "(begin\n"
            "  (import (scheme base) (scheme comparator) (scheme mapping))\n"
            "  (let* ((c (make-default-comparator))\n"
            "         (m (mapping-unfold (lambda (i) (= i 60))\n"
            "                            (lambda (i) (values (* i 2) (* i 10)))\n"
            "                            (lambda (i) (+ i 1))\n"
            "                            0 c))\n"
            "         (m-del (let loop ((i 0) (cur m))\n"
            "                  (if (= i 60) cur (loop (+ i 3) (mapping-delete cur (* i 2)))))))\n"
            "    (let-values (((lt le eq ge gt) (mapping-split m 50))\n"
            "                 ((m-s obj-s) (mapping-search m 50\n"
            "                                (lambda (ins ign) (ign 'missing))\n"
            "                                (lambda (k v upd rem) (upd 51 999 'updated))))\n"
            "                 ((m-p pk pv) (mapping-pop (mapping c 1 'one 2 'two))))\n"
            "      (and (= (mapping-size m) 60)\n"
            "           (= (mapping-size m-del) 40)\n"
            "           (= (mapping-min-key m) 0)\n"
            "           (= (mapping-max-key m) 118)\n"
            "           (= (mapping-key-predecessor m 50 (lambda () #f)) 48)\n"
            "           (= (mapping-key-successor m 50 (lambda () #f)) 52)\n"
            "           (= (mapping-size lt) 25)\n"
            "           (= (mapping-size le) 26)\n"
            "           (= (mapping-size eq) 1)\n"
            "           (= (mapping-ref eq 50) 250)\n"
            "           (= (mapping-size ge) 35)\n"
            "           (= (mapping-size gt) 34)\n"
            "           (eq? obj-s 'updated)\n"
            "           (= (mapping-ref m-s 51) 999)\n"
            "           (not (mapping-contains? m-s 50))\n"
            "           (= pk 1) (eq? pv 'one) (= (mapping-size m-p) 1)\n"
            "           (mapping=? c (mapping-catenate c lt 50 250 gt) m)\n"
            "           (let-values (((ys ns) (mapping-partition (lambda (k v) (< k 6)) (mapping c 1 1 8 8))))\n"
            "             (and (= (mapping-size ys) 1) (= (mapping-size ns) 1)))\n"
            "           (=? (make-default-comparator) (mapping c 1 'a) (mapping c 1 'a))\n"
            "           (<? (make-default-comparator) (mapping c 1 'a) (mapping c 1 'b))))))",
            true);
    }
}

void test_tangerine_mapping_hash(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(
            env,
            "(begin\n"
            "  (import (scheme base) (scheme comparator) (scheme mapping hash))\n"
            "  (let* ((coll-comp (make-comparator integer? = #f (lambda (n) (modulo n 4))))\n"
            "         (eqc (make-eq-comparator))\n"
            "         (hm1 (hashmap coll-comp 1 'a 5 'b 9 'c 2 'd 1 'ignored))\n"
            "         (hm2 (hashmap-set hm1 5 'B 13 'e))\n"
            "         (hm3 (hashmap-delete hm2 9))\n"
            "         (hm-eq (hashmap eqc 'x 10 'y 20)))\n"
            "    (and (hashmap? hm1)\n"
            "         (= (hashmap-size hm1) 4)\n"
            "         (eq? (hashmap-ref hm1 1) 'a)\n"
            "         (eq? (hashmap-ref hm1 5) 'b)\n"
            "         (eq? (hashmap-ref hm1 9) 'c)\n"
            "         (eq? (hashmap-ref hm2 5) 'B)\n"
            "         (= (hashmap-size hm3) 4)\n"
            "         (not (hashmap-contains? hm3 9))\n"
            "         (= (hashmap-ref hm-eq 'x) 10)\n"
            "         (hashmap=? (make-default-comparator)\n"
            "                    (hashmap-union (hashmap coll-comp 1 'a 2 'b) (hashmap coll-comp 2 'x 3 'c))\n"
            "                    (hashmap coll-comp 1 'a 2 'b 3 'c))\n"
            "         (hashmap=? (make-default-comparator)\n"
            "                    (hashmap-xor (hashmap coll-comp 1 'a 2 'b) (hashmap coll-comp 2 'x 3 'c))\n"
            "                    (hashmap coll-comp 1 'a 3 'c))\n"
            "         (let ((dc (make-default-comparator)))\n"
            "           (and (=? dc (hashmap (make-default-comparator) 'a 1 'b 2)\n"
            "                       (hashmap (make-default-comparator) 'b 2 'a 1))\n"
            "                (= (comparator-hash dc (hashmap (make-default-comparator) 'a 1 'b 2))\n"
            "                   (comparator-hash dc (hashmap (make-default-comparator) 'b 2 'a 1))))))))",
            true);
    }
}

void test_tangerine_regex(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (scheme regex))\n"
                         "  (let* ((re (rx ($ (+ alpha)) \"=\" (-> val (+ numeric))))\n"
                         "         (m (regexp-search re \"foo=1234 bar=99\")))\n"
                         "    (and (regexp? re)\n"
                         "         (valid-sre? '(seq bos (+ alpha) eos))\n"
                         "         (not (valid-sre? '(invalid-op 1)))\n"
                         "         (regexp-match? m)\n"
                         "         (= (regexp-match-count m) 2)\n"
                         "         (equal? (regexp-match-submatch m 0) \"foo=1234\")\n"
                         "         (equal? (regexp-match-submatch m 1) \"foo\")\n"
                         "         (equal? (regexp-match-submatch m 'val) \"1234\")\n"
                         "         (= (regexp-match-submatch-start m 'val) 4)\n"
                         "         (= (regexp-match-submatch-end m 'val) 8)\n"
                         "         (equal? (regexp-match->list m) '(\"foo=1234\" \"foo\" \"1234\"))\n"
                         "         (regexp-matches? '(seq ($ (+ alpha)) \":\" (backref 1)) \"hi:hi\")\n"
                         "         (not (regexp-matches? '(seq ($ (+ alpha)) \":\" (backref 1)) \"hi:ho\"))\n"
                         "         (regexp-matches? '(w/nocase \"HeLLo\") \"hello\")\n"
                         "         (equal? (regexp-match-submatch (regexp-search '(seq \"a\" (*? any) \"b\") "
                         "\"axbxb\") 0) \"axb\")\n"
                         "         (equal? (regexp-match-submatch (regexp-search '(seq \"a\" (* any) \"b\") "
                         "\"axbxb\") 0) \"axbxb\")\n"
                         "         (regexp-matches? '(seq bos (word \"cat\") (+ space) (look-ahead \"dog\") \"dog\" "
                         "eos) \"cat dog\")\n"
                         "         (regexp-matches? '(seq \"a\" (neg-look-ahead \"b\") \"c\") \"ac\"))))",
                         true);

        /* extract, split, partition, replace, replace-all, zero-length safety, Unicode */
        assert_eval_bool(
            env,
            "(begin\n"
            "  (import (scheme base) (scheme regex))\n"
            "  (and (equal? (regexp-extract '(+ numeric) \"a1b22c333\") '(\"1\" \"22\" \"333\"))\n"
            "       (equal? (regexp-split '(+ space) \" fee fi \") '(\"\" \"fee\" \"fi\" \"\"))\n"
            "       (equal? (regexp-partition '(+ (or space punct)) \"\") '(\"\"))\n"
            "       (equal? (regexp-partition '(+ (or space punct)) \"hi, world!\") '(\"hi\" \", \" \"world\" "
            "\"!\"))\n"
            "       (equal? (regexp-replace '(: ($ (+ alpha)) \"=\" ($ (+ numeric))) \"a=1 b=2\" '(2 \":\" 1) 0 #f "
            "1)\n"
            "               \"a=1 2:b\")\n"
            "       (equal? (regexp-replace-all '(: ($ (+ alpha)) \"=\" ($ (+ numeric))) \"a=1 b=2\" '(1 \"->\" 2))\n"
            "               \"a->1 b->2\")\n"
            "       (equal? (regexp-extract '(* \"x\") \"ab\") '(\"\" \"\" \"\"))\n"
            "       (equal? (regexp-extract '(+ (~ ascii)) \"Aλ😀Z\") '(\"λ😀\"))))",
            true);
    }
}

void test_tangerine_show(void) {
    char file_path[512];
    make_tmp_path(file_path, sizeof(file_path), "show_lines.txt");
    remove(file_path);
    write_text_file(file_path, "alpha\nbeta\ngamma\n");

    SCOPED_GLOBAL_ENV(env) {
        summa_scheme_environment_set(env,
                                     summa_scheme_binding_make(summa_scheme_symbol_intern("test-show-path"),
                                                               summa_make_scheme_string(file_path)));

        assert_eval_str(env,
                        "(begin (import (scheme base) (scheme show))\n"
                        "  (show #f \"x=\" 42 \", \" (upcased \"hi\") \", \" (padded/right 5 \"a\") \", \" "
                        "(fitted 4 \"abcdef\")))",
                        "x=42, HI, a    , cdef");

        assert_eval_str(env,
                        "(begin (import (scheme base) (scheme show base))\n"
                        "  (show #f (with ((ellipsis \"...\")) (trimmed/right 6 \"abcdefghij\")) \"|\"\n"
                        "           (trimmed/lazy 5 (joined/range displayed 1 #f \",\"))))",
                        "abc...|1,2,3");

        assert_eval_str(env,
                        "(begin (import (scheme base) (scheme show base) (scheme show numeric))\n"
                        "  (show #f (with ((radix 16)) (numeric 255)) \" \"\n"
                        "           (numeric -3.14159 10 2) \" \"\n"
                        "           (numeric/comma 1234567) \" \"\n"
                        "           (numeric/si 1536) \" \"\n"
                        "           (numeric/fitted 4 12345) \" \"\n"
                        "           (with ((sign-rule '(\"\" . (\"(\" . \")\")))) (numeric -50))))",
                        "ff -3.14 1,234,567 1.5Ki #### (50)");

        assert_eval_str(env,
                        "(begin (import (scheme base) (scheme show columnar))\n"
                        "  (show #f (columnar 2 'right (line-numbers) \" | \" (from-file test-show-path))))",
                        " 1 | alpha\n 2 | beta\n 3 | gamma\n");

        assert_eval_str(env,
                        "(begin (import (scheme base) (scheme show))\n"
                        "  (show #f (tabular \"a\\nbb\" \" | \" 'right \"1\\n222\")\n"
                        "           (with ((width 9)) (wrapped \"one two three\")) \"\\n\"\n"
                        "           (with ((width 9)) (justified \"a b c dddd\"))))",
                        "a  |   1\nbb | 222\none two\nthree\na   b   c\ndddd");

        assert_eval_bool(env,
                         "(begin (import (scheme base) (scheme show))\n"
                         "  (let ((x (list 'a 'b)))\n"
                         "    (set-cdr! (cdr x) x)\n"
                         "    (let ((s (show #f (written-shared x))))\n"
                         "      (and (string? s) (> (string-length s) 3)))))",
                         true);
    }
    remove(file_path);
}

void test_tangerine_vectors(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (scheme vector base)\n"
                         "          (scheme vector u8) (scheme vector s8)\n"
                         "          (scheme vector u16) (scheme vector s16)\n"
                         "          (scheme vector u32) (scheme vector s32)\n"
                         "          (scheme vector u64) (scheme vector s64)\n"
                         "          (scheme vector f32) (scheme vector f64)\n"
                         "          (scheme vector c64) (scheme vector c128)\n"
                         "          (scheme comparator))\n"
                         "  (let ((u8v (u8vector 1 2 3))\n"
                         "        (s8v (s8vector -5 0 5))\n"
                         "        (u16v (u16vector 100 65000))\n"
                         "        (s16v (s16vector -30000 30000))\n"
                         "        (u32v (u32vector 0 4000000000))\n"
                         "        (s32v (s32vector -2000000000 2000000000))\n"
                         "        (u64v (u64vector 0 18446744073709551615))\n"
                         "        (s64v (s64vector -9223372036854775808 9223372036854775807))\n"
                         "        (f32v (f32vector 1.5 -2.25))\n"
                         "        (f64v (f64vector 1.125 -99.5))\n"
                         "        (c64v (c64vector 1.0+2.0i -3.0))\n"
                         "        (c128v (c128vector 1.5-2.5i 4.0+0.5i)))\n"
                         "    (and (bytevector? u8v) (u8vector? u8v) (not (s8vector? u8v))\n"
                         "         (s8vector? s8v) (not (u8vector? s8v))\n"
                         "         (u16vector? u16v) (s16vector? s16v)\n"
                         "         (u32vector? u32v) (s32vector? s32v)\n"
                         "         (u64vector? u64v) (s64vector? s64v)\n"
                         "         (f32vector? f32v) (f64vector? f64v)\n"
                         "         (c64vector? c64v) (c128vector? c128v)\n"
                         "         (= (u64vector-ref u64v 1) 18446744073709551615)\n"
                         "         (= (s64vector-ref s64v 0) -9223372036854775808)\n"
                         "         (= (f32vector-ref f32v 1) -2.25)\n"
                         "         (= (f64vector-ref f64v 0) 1.125)\n"
                         "         (= (c64vector-ref c64v 0) 1.0+2.0i)\n"
                         "         (= (c64vector-ref c64v 1) -3.0)\n"
                         "         (= (c128vector-ref c128v 1) 4.0+0.5i)\n"
                         "         (u8? 255) (not (u8? 256)) (s8? -128) (not (s8? 128))\n"
                         "         (f32? 1.0) (not (f32? 1)) (c64? 1.0+0.0i) (not (c64? 1+2i))\n"
                         "         (=? (make-default-comparator) s8v (s8vector -5 0 5))\n"
                         "         (<? (make-default-comparator) (s16vector 1 2) (s16vector 1 3))\n"
                         "         (=? c64vector-comparator c64v (c64vector 1.0+2.0i -3.0))\n"
                         "         (not (comparator-ordered? c128vector-comparator)))))",
                         true);

        /* Extended SRFI-160 ops, overlapping copy!, generators, and write-@vector */
        assert_eval_bool(
            env,
            "(begin\n"
            "  (import (scheme base) (scheme vector s32) (scheme vector f64))\n"
            "  (let* ((v (s32vector-unfold (lambda (i s) (values (* s 2) (+ s 1))) 5 1))\n"
            "         (vr (s32vector-unfold-right (lambda (i) (* i 10)) 4))\n"
            "         (cum (s32vector-cumulate + 0 v))\n"
            "         (segs (s32vector-segment v 2))\n"
            "         (g (make-s32vector-generator v))\n"
            "         (vg (generator->s32vector g))\n"
            "         (p (open-output-string)))\n"
            "    (s32vector-copy! v 1 v 0 3)\n"
            "    (write-s32vector (s32vector -1 2 3) p)\n"
            "    (let-values (((evens odds) (s32vector-partition even? (s32vector 1 2 3 4 5))))\n"
            "      (and (s32vector= = vr (s32vector 0 10 20 30))\n"
            "           (s32vector= = cum (s32vector 2 6 12 20 30))\n"
            "           (= (length segs) 3)\n"
            "           (s32vector= = (car segs) (s32vector 2 4))\n"
            "           (s32vector= = vg (s32vector 2 4 6 8 10))\n"
            "           (s32vector= = v (s32vector 2 2 4 6 10))\n"
            "           (equal? (get-output-string p) \"#s32(-1 2 3)\")\n"
            "           (s32vector= = evens (s32vector 2 4))\n"
            "           (s32vector= = odds (s32vector 1 3 5))\n"
            "           (= (s32vector-fold + 0 (s32vector 1 2 3) (s32vector 10 20)) 33)\n"
            "           (s32vector= = (s32vector-map + (s32vector 1 2 3) (s32vector 4 5)) (s32vector 5 7))\n"
            "           (= (s32vector-index even? (s32vector 1 3 4 6)) 2)\n"
            "           (equal? (reverse-s32vector->list (s32vector 1 2 3)) '(3 2 1))\n"
            "           (equal? (f64vector->vector (f64vector 1.5 2.5)) #(1.5 2.5))))))",
            true);

        assert_eval_err(env, "(begin (import (scheme vector u8)) (u8vector 256))");
        assert_eval_err(env, "(begin (import (scheme vector f32)) (f32vector 1))");
        assert_eval_err(env, "(begin (import (scheme vector c64)) (c64vector 1+2i))");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("scheme.r7rs_large_tangerine", argc, argv);
    SUMMA_TEST_RUN(test_tangerine_library_availability);
    SUMMA_TEST_RUN(test_tangerine_fixnum);
    SUMMA_TEST_RUN(test_tangerine_flonum);
    SUMMA_TEST_RUN(test_tangerine_bitwise);
    SUMMA_TEST_RUN(test_tangerine_division);
    SUMMA_TEST_RUN(test_tangerine_bytevector);
    SUMMA_TEST_RUN(test_tangerine_mapping);
    SUMMA_TEST_RUN(test_tangerine_mapping_hash);
    SUMMA_TEST_RUN(test_tangerine_regex);
    SUMMA_TEST_RUN(test_tangerine_show);
    SUMMA_TEST_RUN(test_tangerine_vectors);
    return summa_test_end();
}
