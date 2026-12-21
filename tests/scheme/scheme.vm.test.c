#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <summa/scheme/scheme.h>
#include <summa/scheme/scheme.h> /* verify include guard */

#define SUMMA_SCHEME_IMPLEMENTATION
#include <summa/scheme/scheme.h>

#define SUMMA_STRING_IMPLEMENTATION
#include <summa/string/string.h>

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SCOPED_GLOBAL_ENV(var) \
    SUMMA_TEST_SCOPED_VALUE(   \
        SummaSchemeEnvironment, var, summa_scheme_environment_make_global(), summa_scheme_environment_free)

typedef char* VmCharBuf;

#define SCOPED_CHAR_BUF(var, size) SUMMA_TEST_SCOPED_VALUE(VmCharBuf, var, (char*)malloc((size)), free)

static void free_vm_val_slot(SummaVmVal v) {
    summa_vm_val_release(v);
}

#define SCOPED_VM_VAL(var, init) SUMMA_TEST_SCOPED_VALUE(SummaVmVal, var, init, free_vm_val_slot)

static void assert_eval_prints(const SummaSchemeEnvironment env, const char* program, const char* expected) {
    SummaSchemeValue       result = {};
    const SummaSchemeError err    = summa_scheme_eval_cstr(env, program, &result);
    SUMMA_TEST_ASSERT_MSG(!err.had, err.message);
    if (!err.had) {
        SUMMA_TEST_SCOPED_FILE(f) {
            SUMMA_TEST_ASSERT(!summa_scheme_print(result, f.file).had);
            SUMMA_TEST_ASSERT_FILE_EQ_STR(f, expected);
        }
    }
    summa_scheme_value_free(&result);
}

static void assert_vm_prints(const char* program, const char* expected) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_prints(env, program, expected);
    }
}

static void assert_vm_integer(const char* program, int64_t expected) {
    SCOPED_GLOBAL_ENV(env) {
        SummaSchemeValue       result = {};
        const SummaSchemeError err    = summa_scheme_eval_cstr(env, program, &result);
        SUMMA_TEST_ASSERT_MSG(!err.had, err.message);
        if (!err.had) {
            SUMMA_TEST_ASSERT_EQ(SummaSchemeIntegerType, result.type);
            if (result.type == SummaSchemeIntegerType) {
                SUMMA_TEST_ASSERT(result.value.integer.value == expected);
            }
        }
        summa_scheme_value_free(&result);
    }
}

static void assert_vm_error(const char* program, const char* expected_fragment) {
    SCOPED_GLOBAL_ENV(env) {
        SummaSchemeValue       result = {};
        const SummaSchemeError err    = summa_scheme_eval_cstr(env, program, &result);
        SUMMA_TEST_ASSERT(err.had);
        if (err.had && expected_fragment) {
            SUMMA_TEST_ASSERT_MSG(strstr(err.message, expected_fragment) != nullptr, err.message);
        }
        summa_scheme_value_free(&result);
    }
}

void test_vm_deep_closures_and_upvalues(void) {
    /* Multi-level closure upvalues (3+ nesting levels with local shadowing). */
    assert_vm_prints("((lambda (a b)"
                     "   ((lambda (c)"
                     "      ((lambda (d b)"
                     "         (list a b c d))"
                     "       (+ c 1) (* a 10)))"
                     "    (+ a b)))"
                     " 3 4)",
                     "(3 30 7 8)");

    /* Top-level let/let* chain (32-level nesting, matching lookup/chain-32 shape). */
    assert_vm_integer("(let ((v0 1))"
                      "  (let ((v1 (+ v0 1)) (v2 2) (v3 3) (v4 4) (v5 5) (v6 6) (v7 7) (v8 8))"
                      "    (let ((v9 v1) (v10 v2) (v11 v3) (v12 v4) (v13 v5) (v14 v6) (v15 v7) (v16 v8))"
                      "      (let ((v17 v9) (v18 v10) (v19 v11) (v20 v12) (v21 v13) (v22 v14) (v23 v15) (v24 v16))"
                      "        (let ((v25 v17) (v26 v18) (v27 v19) (v28 v20) (v29 v21) (v30 v22) (v31 v23) (v32 v24))"
                      "          (let loop ((i 0) (acc 0))"
                      "            (if (= i 1000)"
                      "                (+ acc v0 v32)"
                      "                (loop (+ i 1) (+ acc v25)))))))))",
                      2009);

    /* Multiple sibling closures sharing mix of read-only and mutable upvalues across tiers. */
    assert_vm_prints("(define (make-pair-ops x)"
                     "  (let ((y (* x 2)))"
                     "    (let ((z (+ y 1)))"
                     "      (list (lambda () (list x y z))"
                     "            (lambda (k) (set! y (+ y k)) (+ x y z))))))"
                     "(define ops (make-pair-ops 5))"
                     "(define get-all (car ops))"
                     "(define bump (cadr ops))"
                     "(list (get-all) (bump 4) (get-all))",
                     "((5 10 11) 30 (5 14 11))");
}

void test_vm_mutable_boxes_and_callcc(void) {
    /* Shared mutable box across two sibling closures + independent instances. */
    assert_vm_prints("(define (make-counter init)"
                     "  (let ((n init))"
                     "    (cons (lambda () (set! n (+ n 1)) n)"
                     "          (lambda () n))))"
                     "(define c1 (make-counter 10))"
                     "(define c2 (make-counter 100))"
                     "((car c1))"
                     "((car c1))"
                     "(list ((cdr c1)) ((car c2)) ((cdr c2)))",
                     "(12 101 101)");

    /* Captured AND uncaptured mutated locals preserve box sharing across call/cc re-entry. */
    assert_vm_prints("(define saved #f)"
                     "(define (run)"
                     "  (let ((boxed-uncap 0)"
                     "        (boxed-cap 10))"
                     "    (let ((read-cap (lambda () boxed-cap)))"
                     "      (let ((res (+ 1 (call/cc (lambda (k) (set! saved k) 0)))))"
                     "        (set! boxed-uncap (+ boxed-uncap res))"
                     "        (set! boxed-cap (+ boxed-cap res))"
                     "        (list boxed-uncap (read-cap))))))"
                     "(define (run-both)"
                     "  (let ((results '()))"
                     "    (set! results (cons (run) results))"
                     "    (if saved"
                     "        (let ((k saved)) (set! saved #f) (k 5))"
                     "        (reverse results))))"
                     "(run-both)",
                     "((1 11) (7 17))");
}

void test_vm_letrec_internal_define_and_cycle_gc(void) {
    /* letrec, letrec*, mutual recursion, named let, and internal define semantics. */
    assert_vm_prints("(define (check-letrec n)"
                     "  (letrec ((even? (lambda (k) (if (= k 0) #t (odd? (- k 1)))))"
                     "           (odd? (lambda (k) (if (= k 0) #f (even? (- k 1))))))"
                     "    (define base 10)"
                     "    (define (double x) (+ x x))"
                     "    (let ((seq (letrec* ((a 3) (b (+ a 4)) (f (lambda (x) (+ x b))))"
                     "                 (f base))))"
                     "      (list (even? n) (odd? n) (double seq)))))"
                     "(check-letrec 14)",
                     "(#t #f 34)");

    /* Cyclic closures + SummaSchemeVmBox must be reclaimed completely by cycle GC. */
    SCOPED_GLOBAL_ENV(env) {
        const char* setup = "(define (spawn-cycles n)"
                            "  (let loop ((i 0))"
                            "    (when (< i n)"
                            "      (letrec ((self (lambda (m)"
                            "                       (let ((cell self))"
                            "                         (if (> m 0) (begin (set! self cell) 1) 0)))))"
                            "        (self 1))"
                            "      (let ((box-holder #f))"
                            "        (define (a x) (if (= x 0) box-holder (b (- x 1))))"
                            "        (define (b x) (if (= x 0) 99 (a (- x 1))))"
                            "        (set! box-holder a)"
                            "        (b 2))"
                            "      (loop (+ i 1)))))";
        assert_eval_prints(env, setup, "spawn-cycles");
        assert_eval_prints(env, "(spawn-cycles 1)", "#<unspecified>");
        summa_scheme_collect_cycles();
        const size_t baseline_gc = summa_scheme_gc_live_count();
        assert_eval_prints(env, "(spawn-cycles 300)", "#<unspecified>");
        summa_scheme_collect_cycles();
        SUMMA_TEST_ASSERT_EQ(baseline_gc, summa_scheme_gc_live_count());
    }
}

void test_vm_rest_params_and_arity_errors(void) {
    /* Fixed + rest and bare rest args in both non-tail and tail call positions. */
    assert_vm_prints("(define (f a b . rest) (list a b rest))"
                     "(define (g . all) all)"
                     "(define (tail-f a b . rest)"
                     "  (if (= a 0) (apply f b (+ b 1) rest) (apply f a b rest)))"
                     "(define (rec-rest n . xs)"
                     "  (if (= n 0) xs (apply rec-rest (- n 1) n xs)))"
                     "(list (f 1 2) (f 1 2 3 4) (g) (g 7 8 9) (tail-f 0 5) (rec-rest 3))",
                     "((1 2 ()) (1 2 (3 4)) () (7 8 9) (5 6 ()) (1 2 3))");

    /* Variadic VM self-recursion (VM_OP_CALL_SELF / VM_OP_TAIL_SELF with has_rest). */
    assert_vm_prints("(define (variadic-self n . acc)"
                     "  (if (= n 0)"
                     "      acc"
                     "      (variadic-self (- n 1) n acc)))"
                     "(define (variadic-nontail n . tag)"
                     "  (if (= n 0)"
                     "      tag"
                     "      (cons (car tag) (variadic-nontail (- n 1) 'x))))"
                     "(list (variadic-self 3 'end) (variadic-nontail 2 'a))",
                     "((1 (2 (3 (end)))) (a x x))");

    /* Arity errors across entry, general call, tail call, and self-call paths. */
    assert_vm_error("((lambda (x y) (+ x y)) 1)", "expects 2 argument");
    assert_vm_error("(define (f x y . rest) (+ x y)) (f 1)", "expects at least 2 argument");
    assert_vm_error("(define (t a b) (if (= a 0) 0 (t a))) (t 1 2)", "expects 2 argument");
    assert_vm_error("(define (g a b) (+ a b)) (define (c f) (f 1)) (c g)", "expects 2 argument");
}

void test_vm_tail_call_rest_does_not_release_stale_register(void) {
    /* g has exactly two registers, so h's empty rest list lands one past g's frame, in a slot spill's
     * return left holding an already released reference to keep. The tail call must not release it again. */
    assert_vm_prints("(define keep (list 1 2 3))"
                     "(define (h a b . rest) rest)"
                     "(define (touch x) (pair? x))"
                     "(define (spill a b c) (touch c) (touch c) a)"
                     "(define (g) (h 1 2))"
                     "(define (run) (spill 0 0 keep) (g) (list (list 'x 'y 'z) (list 'p 'q 'r)))"
                     "(run)"
                     "(define junk (list (list 'x 'y 'z) (list 'p 'q 'r)))"
                     "keep",
                     "(1 2 3)");
}

void test_vm_builtin_shadowing_mutation_and_self_rebind(void) {
    /* Lexical shadowing of VM fast-ops must bypass fast-ops cleanly. */
    assert_vm_prints("(let ((+ *)"
                     "      (< >)"
                     "      (vector-ref (lambda (v i) (+ i 10))))"
                     "  (list (+ 2 3) (< 5 2) (vector-ref '#(99 88) 1)))",
                     "(6 #t 11)");

    /* Top-level mutation of builtins invalidates fast_ops_ok on live and compiled frames. */
    assert_vm_prints("(define (compute i)"
                     "  (if (< i 5) (vector-ref '#(4 9) 0) (- i 1)))"
                     "(define before (compute 3))"
                     "(set! + *)"
                     "(set! < >)"
                     "(define after (compute 3))"
                     "(set! vector-set! (lambda (v i x) (+ i x)))"
                     "(define vs-val (let ((u (vector-set! '#(0 0 0) 2 5))) u))"
                     "(list before after vs-val)",
                     "(4 2 10)");

#ifndef SUMMA_SCHEME_COPY_PAYLOADS
    /* In standard refcounted mode, VM_OP_VEC_SET mutates vectors in-place. */
    assert_vm_prints("(define (vwrite! v i) (vector-set! v 0 (+ i 1)) (vector-ref v 0))"
                     "(define vec (vector 0))"
                     "(list (vwrite! vec 3) (vector-ref vec 0))",
                     "(4 4)");
#endif

    /* Top-level (set! fib ...) mid-flight triggers VM_OP_CALL_SELF / VM_OP_TAIL_SELF fallback. */
    assert_vm_prints("(define (fib n)"
                     "  (if (= n 2) (set! fib (lambda (k) (+ k 100))))"
                     "  (if (< n 2) n (+ (fib (- n 1)) (fib (- n 2)))))"
                     "(fib 3)",
                     "302");

    assert_vm_prints("(define (countdown n acc)"
                     "  (if (= n 2)"
                     "      (set! countdown (lambda (m a) (+ m a 500))))"
                     "  (if (= n 0) acc (countdown (- n 1) (+ acc n))))"
                     "(countdown 4 0)",
                     "510");

    /* Rebinding a fast-op to a Scheme continuation via set! inside a live VM frame. */
    assert_vm_integer("(define orig+ +)"
                      "(define (f x)"
                      "  (call/cc (lambda (k)"
                      "             (set! + (lambda (a b) (k (orig+ a b 100))))"
                      "             (+ x 5))))"
                      "(f 7)",
                      112);

    /* Recursive rebound fast-op in non-tail context must hit recursion limit cleanly (not OOM). */
    assert_vm_error("(define (g x)"
                    "  (set! + (lambda (a b) (call/cc (lambda (k) (+ a b)))))"
                    "  (+ x 1))"
                    "(g 5)",
                    "recursion limit exceeded");
}

void test_vm_numeric_overflow_float_rational_complex_nan(void) {
    /* int64_t overflow promotion into BigInt across +, -, unary -, *, remainder. */
    assert_vm_prints("(define big (+ 9223372036854775807 1))"
                     "(define neg-min (- (- 0 9223372036854775807 1)))"
                     "(define prod (* 4294967296 4294967296))"
                     "(define diff (- (- 9223372036854775807) 10))"
                     "(list big neg-min prod diff (remainder (+ big 5) 10))",
                     "(9223372036854775808 9223372036854775808 18446744073709551616 -9223372036854775817 3)");

    /* Rationals, floats, complex numbers, zero?, and NaN in fused compare-jumps. */
    assert_vm_prints(
        "(define (cmp-check x y)"
        "  (list (= x x)"
        "        (if (< x y) 'lt 'not-lt)"
        "        (if (not (< x y)) 'not-lt-branch 'lt-branch)"
        "        (if (> x 0) 'gt0 'not-gt0)"
        "        (if (zero? x) 'z 'nz)))"
        "(list (cmp-check 1/3 1/2)"
        "      (cmp-check +nan.0 1)"
        "      (cmp-check 0.0 1.5)"
        "      (= 0.0+0.0i 0)"
        "      (+ 1/2 1/3)"
        "      (* 1+2i 3+4i))",
        "((#t lt lt-branch gt0 nz) (#f not-lt not-lt-branch not-gt0 nz) (#t lt lt-branch not-gt0 z) #t 5/6 -5+10i)");
}

void test_vm_multishot_callcc_dynamic_wind_parameterize(void) {
    assert_vm_prints("(define log '())"
                     "(define p (make-parameter 10 (lambda (v) (* v 2))))"
                     "(define saved #f)"
                     "(define (outer n)"
                     "  (+ 1000"
                     "     (parameterize ((p 3))"
                     "       (dynamic-wind"
                     "         (lambda () (set! log (cons (list 'in (p)) log)))"
                     "         (lambda ()"
                     "           (if (= n 0)"
                     "               (call/cc (lambda (k) (set! saved k) (+ (p) 1)))"
                     "               (+ 10 (outer (- n 1)))))"
                     "         (lambda () (set! log (cons (list 'out (p)) log)))))))"
                     "(define (run-both)"
                     "  (let ((results '()))"
                     "    (set! results (cons (outer 1) results))"
                     "    (if saved"
                     "        (let ((k saved)) (set! saved #f) (k 50))"
                     "        (list (reverse results) (p) (reverse log)))))"
                     "(run-both)",
                     "((2017 2060) 20 ((in 6) (in 6) (out 6) (out 6) (in 6) (in 6) (out 6) (out 6)))");
}

void test_vm_exceptions_and_raise_continuable(void) {
    /* Separate clean assertions: guard recovery + raise-continuable resuming in VM frames. */
    assert_vm_prints("(define (inner x) (if (= x 0) (car 42) (+ 1 (inner (- x 1)))))"
                     "(guard (e (#t 'caught-vm-error)) (+ 100 (inner 4)))",
                     "caught-vm-error");

    assert_vm_integer("(define (add-deep n)"
                      "  (if (= n 0)"
                      "      (+ 5 (raise-continuable 17))"
                      "      (+ 10 (add-deep (- n 1)))))"
                      "(with-exception-handler"
                      "  (lambda (v) (* v 2))"
                      "  (lambda () (add-deep 3)))",
                      69);

    assert_vm_error("(define (boom x) (if (= x 0) (car 9) (+ 1 (boom (- x 1)))))"
                    "(with-exception-handler (lambda (e) 'ignored) (lambda () (boom 2)))",
                    "exception handler returned");
}

void test_vm_call_with_values_and_values(void) {
    assert_vm_prints("(define (prod a b) (values a b (+ a b)))"
                     "(define (cons-sum x y z) (+ x (* y 10) (* z 100)))"
                     "(define (in-tail a b) (call-with-values (lambda () (prod a b)) cons-sum))"
                     "(define (in-nontail a b) (+ 1000 (call-with-values (lambda () (prod a b)) cons-sum)))"
                     "(define (discard-effect)"
                     "  (begin (values 1 2 3) (prod 4 5) 'ok))"
                     "(list (in-tail 2 3) (in-nontail 2 3) (discard-effect))",
                     "(532 1532 ok)");

    assert_vm_error("(define (f) (values 1 2)) (+ (f) 3)", "expected 1 value");
    assert_vm_error("(define (f) (values 1 2)) (let ((x (f))) x)", "expected 1 value");
}

void test_vm_cek_hybrid_interop_and_macros(void) {
    /* VM caller <-> CEK callee (quasiquote/syntax-rules) + user macro shadowing syntax. */
    assert_vm_prints("(define (cek-proc x)"
                     "  (let ((q `(item ,x ,(+ x 1))))"
                     "    q))"
                     "(define (vm-caller n)"
                     "  (if (= n 0)"
                     "      '()"
                     "      (cons (cek-proc n) (vm-caller (- n 1)))))"
                     "(define (macro-shadow x)"
                     "  (let-syntax ((if (syntax-rules () ((_ a b c) (list a b c)))))"
                     "    (if x 't 'f)))"
                     "(list (vm-caller 2) (macro-shadow #f))",
                     "(((item 2 3) (item 1 2)) (#f t f))");

    /* Delay / force crossing VM calls. */
    assert_vm_prints("(define (make-lazy n)"
                     "  (define (step k) (if (= k 0) 7 (+ k (step (- k 1)))))"
                     "  (delay (+ 10 (step n))))"
                     "(define p (make-lazy 4))"
                     "(list (force p) (force p))",
                     "(27 27)");
}

void test_vm_limits_tail_flatness_and_large_branch(void) {
    /* Non-tail recursion hits SUMMA_SCHEME_MAX_DEPTH with the standard message. */
    assert_vm_error("(define (nontail n) (if (= n 0) 0 (+ 1 (nontail (- n 1)))))"
                    "(nontail 2500)",
                    "recursion limit exceeded");

    /* 100k tail iterations (both self-tail and mutual tail ping/pong) keep live envs flat. */
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_prints(env,
                           "(define (loop n acc)"
                           "  (if (= n 0) acc (loop (- n 1) (+ acc 1))))"
                           "(define (ping n acc)"
                           "  (if (= n 0) acc (pong (- n 1) (+ acc 1))))"
                           "(define (pong n acc)"
                           "  (if (= n 0) acc (ping (- n 1) (+ acc 2))))"
                           "(list (loop 5 0) (ping 4 0))",
                           "(5 6)");
        const size_t envs_before = summa_scheme_environment_live_count();
        assert_eval_prints(env, "(list (loop 100000 0) (ping 100000 0))", "(100000 150000)");
        const size_t envs_after = summa_scheme_environment_live_count();
        SUMMA_TEST_ASSERT_EQ(envs_before, envs_after);
    }

    /* Large branch body (> 255 instructions) forcing 8-bit -> 16-bit branch retry. */
    SCOPED_CHAR_BUF(prog, 8192u) {
        SUMMA_TEST_ASSERT_NOT_NULL(prog);
        size_t pos = (size_t)snprintf(prog,
                                      8192u,
                                      "(define (big-branch flag)"
                                      "  (let ((acc 0))"
                                      "    (if flag"
                                      "        (begin");
        for (int i = 0; i < 160; i++) {
            pos += (size_t)snprintf(prog + pos, 8192u - pos, " (set! acc (+ acc 1))");
        }
        pos += (size_t)snprintf(prog + pos, 8192u - pos, " acc) -99))) (list (big-branch #t) (big-branch #f))");
        SUMMA_TEST_ASSERT(pos < 8192u);
        assert_vm_prints(prog, "(160 -99)");
    }
}

static SummaSchemeError
test_native_closure_lookup(SummaSchemeEnvironment env, const SummaList args, void* userdata, SummaSchemeValue* out) {
    (void)env;
    (void)userdata;
    if (args->length != 2u || args->value[0].type != SummaSchemeProcedureType ||
        args->value[1].type != SummaSchemeSymbolType) {
        return summa_make_error("inspect-closure expects (proc sym)");
    }
    const SummaSchemeProcedure p = args->value[0].value.procedure;
    SummaSchemeBinding         b = {};
    if (!p->closure) {
        return summa_make_error("inspect-closure missing closure env");
    }
    const SummaSchemeError err = summa_scheme_environment_get(p->closure, args->value[1].value.symbol, &b);
    if (err.had) {
        return err;
    }
    return summa_scheme_value_copy(out, &b.value);
}

static SummaSchemeError
test_native_rebind_caller(SummaSchemeEnvironment env, const SummaList args, void* userdata, SummaSchemeValue* out) {
    (void)userdata;
    if (args->length != 1u || args->value[0].type != SummaSchemeSymbolType) {
        return summa_make_error("rebind-target expects 1 symbol");
    }
    const SummaSchemeError err =
        summa_scheme_environment_assign(env, args->value[0].value.symbol.value, summa_make_scheme_integer(999));
    if (err.had) {
        return err;
    }
    *out = summa_make_scheme_integer(77);
    return summa_success();
}

void test_vm_tier4a_self_tail_lowering_and_boxed_params(void) {
    /* Overlapping param reads (swap-loop) and identity-passed heap lists. */
    assert_vm_prints("(define (swap-fib n a b)"
                     "  (if (= n 0) (list a b) (swap-fib (- n 1) b (+ a b))))"
                     "(define (thread-list n xs acc)"
                     "  (if (= n 0) acc (thread-list (- n 1) xs (+ acc (car xs)))))"
                     "(list (swap-fib 10 0 1) (thread-list 50 '(3 4 5) 0))",
                     "((55 89) 150)");

    /* Boxed/mutated params captured by closures on each iteration of a lowered self-tail loop. */
    assert_vm_prints("(define (make-boxed-fns n acc)"
                     "  (if (= n 0)"
                     "      acc"
                     "      (let ((fn (lambda () n)))"
                     "        (set! n (+ n 100))"
                     "        (make-boxed-fns (- n 101) (cons fn acc)))))"
                     "(let ((fns (make-boxed-fns 4 '())))"
                     "  (list ((car fns)) ((cadr fns)) ((caddr fns)) ((cadddr fns))))",
                     "(101 102 103 104)");

    /* Direct-param dest safety for `and`, `or`, and 1-clause `cond` reading the updated param. */
    assert_vm_prints("(define (and-tail n acc)"
                     "  (if (= n 0) acc (and-tail (- n 1) (and (> n 0) (+ acc n)))))"
                     "(define (or-tail n acc)"
                     "  (if (= n 0) acc (or-tail (- n 1) (or (and (= n 3) (+ acc 100)) (+ acc n)))))"
                     "(define (cond-tail n acc)"
                     "  (if (= n 0)"
                     "      acc"
                     "      (cond-tail (- n 1) (cond ((and (= n 2) (+ acc 50))) (else (+ acc n))))))"
                     "(list (and-tail 5 0) (or-tail 5 0) (cond-tail 5 0))",
                     "(15 112 63)");
}

void test_vm_tier4a_inline_cache_and_leaf_inlining(void) {
    /* Tiny 1-expression leaf inlining + mid-flight rebind via set! (VM_OP_JMP_NOT_EPOCH cold stub). */
    assert_vm_prints("(define (unit) 1)"
                     "(define (three a b c) a)"
                     "(define (wide a b c d)"
                     "  (let* ((p (+ a b)) (q (+ c d))) (+ p q)))"
                     "(define (loop-inlined n acc)"
                     "  (if (= n 3) (set! unit (lambda () 100)))"
                     "  (if (= n 2) (set! three (lambda (a b c) c)))"
                     "  (if (= n 0)"
                     "      acc"
                     "      (loop-inlined (- n 1) (+ acc (unit) (three 1 2 10) (wide 1 2 3 4)))))"
                     "(loop-inlined 5 0)",
                     "375");

    /* Leaf inlining hygiene: caller lexically shadows `+`, callee must still use global `+`. */
    assert_vm_integer("(define (inc x) (+ x 1))"
                      "(define (caller +) (inc 5))"
                      "(caller *)",
                      6);

    /* VM_OP_CALL_KNOWN & VM_OP_TAIL_CALL_KNOWN: mutual tail recursion + mid-flight rebind + direct C rebind. */
    assert_vm_prints("(define (ping n acc)"
                     "  (if (= n 2) (set! pong (lambda (k a) (+ k a 500))))"
                     "  (if (= n 0) acc (pong (- n 1) (+ acc 1))))"
                     "(define (pong n acc)"
                     "  (if (= n 0) acc (ping (- n 1) (+ acc 2))))"
                     "(define (use-len xs) (length xs))"
                     "(define l1 (use-len '(1 2 3)))"
                     "(set! length (lambda (xs) (+ 10 (car xs))))"
                     "(define l2 (use-len '(4 5)))"
                     "(list (ping 4 0) l1 l2)",
                     "(505 3 14)");

    /* VM_OP_CALL_KNOWN rebinding to a non-procedure must raise wrong-type error cleanly. */
    assert_vm_error("(define (helper x) (+ x 1))"
                    "(define (run n)"
                    "  (if (= n 2) (set! helper 42))"
                    "  (if (= n 0) 0 (+ (helper n) (run (- n 1)))))"
                    "(run 4)",
                    "Wrong type to apply");

    /* Recompiling a proc mid-flight (deferred_protos) while an outer frame executes old proto + call/cc. */
    assert_vm_prints("(define saved-k #f)"
                     "(define (recomp n)"
                     "  (if (= n 2)"
                     "      (begin (set! + +) (call/cc (lambda (k) (set! saved-k k) (recomp (- n 1)))))"
                     "      (if (= n 0) 1 (+ 10 (recomp (- n 1))))))"
                     "(define (run-recomp)"
                     "  (let ((out '()))"
                     "    (set! out (cons (recomp 3) out))"
                     "    (if saved-k"
                     "        (let ((k saved-k)) (set! saved-k #f) (k 5))"
                     "        (reverse out))))"
                     "(run-recomp)",
                     "(21 15)");
}

void test_vm_tier4a_non_escaping_closures_and_borrowed_frames(void) {
    /* Non-escaping closures skip SummaSchemeEnvironment materialization while keeping values intact. */
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_prints(env,
                           "(define (fold-sum n)"
                           "  (define (step i acc)"
                           "    (if (= i 0) acc (step (- i 1) (+ acc i))))"
                           "  (let ((apply2 (lambda (f a b) (f a b))))"
                           "    (let loop ((k n) (tot 0))"
                           "      (if (= k 0)"
                           "          tot"
                           "          (loop (- k 1) (apply2 (lambda (x y) (+ x y)) tot (step k 0)))))))"
                           "(fold-sum 5)",
                           "35");
        const size_t envs_before = summa_scheme_environment_live_count();
        assert_eval_prints(env, "(fold-sum 40)", "11480");
        const size_t envs_after = summa_scheme_environment_live_count();
        SUMMA_TEST_ASSERT_EQ(envs_before, envs_after);
    }

    /* Multi-shot call/cc across a chain of non-owning CALL_KNOWN and CALL_SELF frames. */
    assert_vm_prints("(define saved #f)"
                     "(define (leaf n)"
                     "  (if (= n 0)"
                     "      (call/cc (lambda (k) (set! saved k) 1))"
                     "      (+ 10 (leaf (- n 1)))))"
                     "(define (mid n) (+ 100 (leaf n)))"
                     "(define (top n) (+ 1000 (mid n)))"
                     "(define (driver)"
                     "  (let ((out '()))"
                     "    (set! out (cons (top 2) out))"
                     "    (if saved"
                     "        (let ((k saved)) (set! saved #f) (k 7))"
                     "        (reverse out))))"
                     "(driver)",
                     "(1121 1127)");

    /* Native C proc mutating global binding of its borrowed VM caller (tests pin_borrowed_frames). */
    SCOPED_GLOBAL_ENV(env) {
        summa_scheme_environment_set(
            env,
            summa_scheme_binding_make(summa_scheme_symbol_intern("inspect-closure"),
                                      summa_make_scheme_native(summa_scheme_symbol_intern("inspect-closure"),
                                                               test_native_closure_lookup,
                                                               nullptr)));
        assert_eval_prints(env, "(let ((bias 5)) (inspect-closure (lambda (x) (+ x bias)) 'bias))", "5");
        assert_eval_prints(env, "(let ((bias 5)) ((lambda (x) (+ x bias)) 4))", "9");
        summa_scheme_environment_set(
            env,
            summa_scheme_binding_make(summa_scheme_symbol_intern("rebind-target!"),
                                      summa_make_scheme_native(summa_scheme_symbol_intern("rebind-target!"),
                                                               test_native_rebind_caller,
                                                               nullptr)));
        assert_eval_prints(env,
                           "(define (victim x) (+ x (rebind-target! 'victim)))"
                           "(define (entry x) (+ 1 (victim x)))"
                           "(list (entry 5) victim)",
                           "(83 999)");
    }
}

static SummaSchemeError
test_native_vm_roundtrip(SummaSchemeEnvironment env, const SummaList args, void* userdata, SummaSchemeValue* out) {
    (void)env;
    (void)userdata;
    if (args->length != 1u) {
        return summa_make_error("vm-roundtrip expects 1 arg");
    }
    return summa_scheme_value_copy(out, &args->value[0]);
}

void test_vm_tier4b_nan_boxing_and_slab_nursery(void) {
    static_assert(sizeof(SummaVmVal) == 8, "SummaVmVal must be 8 bytes");
    static_assert(SUMMA_VM_FIXNUM_MIN == -(INT64_C(1) << 47), "48-bit signed fixnum min");
    static_assert(SUMMA_VM_FIXNUM_MAX == ((INT64_C(1) << 47) - 1), "48-bit signed fixnum max");

    /* Direct C SummaSchemeValue <-> 8-byte SummaVmVal boundary roundtrips across all immediate/boxed tags. */
    const int64_t int_cases[] = {
        SUMMA_VM_FIXNUM_MIN,
        -1,
        0,
        1,
        SUMMA_VM_FIXNUM_MAX,
        SUMMA_VM_FIXNUM_MIN - 1,
        SUMMA_VM_FIXNUM_MAX + 1,
        INT64_MAX,
        INT64_MIN,
    };
    for (size_t i = 0; i < sizeof(int_cases) / sizeof(int_cases[0]); i++) {
        const SummaSchemeValue src = summa_make_scheme_integer(int_cases[i]);
        SCOPED_VM_VAL(vv, summa_vm_box_copy(&src)) {
            const bool expect_fix = (int_cases[i] >= SUMMA_VM_FIXNUM_MIN && int_cases[i] <= SUMMA_VM_FIXNUM_MAX);
            SUMMA_TEST_ASSERT_EQ(expect_fix, summa_vm_is_fixnum(vv));
            const SummaSchemeValue out = summa_vm_unbox_borrow(vv);
            SUMMA_TEST_ASSERT_EQ(SummaSchemeIntegerType, out.type);
            if (out.type == SummaSchemeIntegerType) {
                SUMMA_TEST_ASSERT_EQ(int_cases[i], out.value.integer.value);
            }
        }
    }

    const SummaSchemeValue neg_zero_src = summa_make_scheme_floating(-0.0);
    SCOPED_VM_VAL(neg_zero_vm, summa_vm_box_copy(&neg_zero_src)) {
        SUMMA_TEST_ASSERT(summa_vm_is_double(neg_zero_vm));
        const SummaSchemeValue out = summa_vm_unbox_borrow(neg_zero_vm);
        SUMMA_TEST_ASSERT_EQ(SummaSchemeFloatingType, out.type);
        SUMMA_TEST_ASSERT(out.value.floating.value == 0.0 && signbit(out.value.floating.value) != 0);
    }

    const SummaSchemeValue pinf_src = summa_make_scheme_floating(INFINITY);
    SCOPED_VM_VAL(pinf_vm, summa_vm_box_copy(&pinf_src)) {
        SUMMA_TEST_ASSERT(summa_vm_is_double(pinf_vm));
        const SummaSchemeValue out = summa_vm_unbox_borrow(pinf_vm);
        SUMMA_TEST_ASSERT(isinf(out.value.floating.value) && out.value.floating.value > 0.0);
    }

    const SummaSchemeValue ninf_src = summa_make_scheme_floating(-INFINITY);
    SCOPED_VM_VAL(ninf_vm, summa_vm_box_copy(&ninf_src)) {
        SUMMA_TEST_ASSERT(summa_vm_is_double(ninf_vm));
        const SummaSchemeValue out = summa_vm_unbox_borrow(ninf_vm);
        SUMMA_TEST_ASSERT(isinf(out.value.floating.value) && out.value.floating.value < 0.0);
    }

    const SummaSchemeValue nan_src = summa_make_scheme_floating(NAN);
    SCOPED_VM_VAL(nan_vm, summa_vm_box_copy(&nan_src)) {
        SUMMA_TEST_ASSERT(summa_vm_is_double(nan_vm));
        const SummaSchemeValue out = summa_vm_unbox_borrow(nan_vm);
        SUMMA_TEST_ASSERT(isnan(out.value.floating.value));
    }

    const SummaSchemeValue bool_t_src = summa_make_scheme_boolean(true);
    const SummaSchemeValue bool_f_src = summa_make_scheme_boolean(false);
    const SummaSchemeValue null_src   = summa_make_scheme_null();
    const SummaSchemeValue char_src   = summa_make_scheme_character(UINT32_C(0x03BB));
    const SummaSchemeValue sym_src    = summa_make_scheme_symbol("tier4b-sym");
    SCOPED_VM_VAL(bt_vm, summa_vm_box_copy(&bool_t_src))
    SCOPED_VM_VAL(bf_vm, summa_vm_box_copy(&bool_f_src))
    SCOPED_VM_VAL(nu_vm, summa_vm_box_copy(&null_src))
    SCOPED_VM_VAL(ch_vm, summa_vm_box_copy(&char_src))
    SCOPED_VM_VAL(sy_vm, summa_vm_box_copy(&sym_src)) {
        SUMMA_TEST_ASSERT(summa_vm_is_truthy(bt_vm));
        SUMMA_TEST_ASSERT(!summa_vm_is_truthy(bf_vm));
        SUMMA_TEST_ASSERT(summa_vm_is_null(nu_vm));
        SUMMA_TEST_ASSERT(summa_vm_is_char(ch_vm));
        SUMMA_TEST_ASSERT_EQ(UINT32_C(0x03BB), summa_vm_as_char(ch_vm));
        const SummaSchemeValue sy_out = summa_vm_unbox_borrow(sy_vm);
        SUMMA_TEST_ASSERT_EQ(SummaSchemeSymbolType, sy_out.type);
        SUMMA_TEST_ASSERT(sy_out.value.symbol.value != nullptr);
        if (sy_out.type == SummaSchemeSymbolType && sy_out.value.symbol.value) {
            SUMMA_TEST_ASSERT_EQ_STR("tier4b-sym", sy_out.value.symbol.value->value);
        }
    }

    /* Fixnum boundary overflow/underflow, doubles, and C native / upvalue roundtrips inside the VM. */
    SCOPED_GLOBAL_ENV(env) {
        summa_scheme_environment_set(
            env,
            summa_scheme_binding_make(summa_scheme_symbol_intern("vm-roundtrip"),
                                      summa_make_scheme_native(summa_scheme_symbol_intern("vm-roundtrip"),
                                                               test_native_vm_roundtrip,
                                                               nullptr)));
        assert_eval_prints(env,
                           "(let ((fmin -140737488355328)"
                           "      (fmax 140737488355327)"
                           "      (i64max 9223372036854775807)"
                           "      (nz -0.0)"
                           "      (pinf +inf.0)"
                           "      (ninf -inf.0)"
                           "      (nanv +nan.0)"
                           "      (fn (lambda (x) (+ x 1))))"
                           "  (let ((closure (lambda (tag)"
                           "                   (list (vm-roundtrip fmin)"
                           "                         (vm-roundtrip fmax)"
                           "                         (vm-roundtrip (- fmin 1))"
                           "                         (vm-roundtrip (+ fmax 1))"
                           "                         (vm-roundtrip i64max)"
                           "                         (vm-roundtrip (- 0 i64max 1))"
                           "                         (vm-roundtrip nz)"
                           "                         (vm-roundtrip pinf)"
                           "                         (vm-roundtrip ninf)"
                           "                         (vm-roundtrip nanv)"
                           "                         (vm-roundtrip #t)"
                           "                         (vm-roundtrip #f)"
                           "                         (vm-roundtrip '())"
                           "                         (vm-roundtrip #\\a)"
                           "                         ((vm-roundtrip fn) 41)"
                           "                         (vm-roundtrip tag)))))"
                           "    (closure 'ok)))",
                           "(-140737488355328 140737488355327 -140737488355329 140737488355328 "
                           "9223372036854775807 -9223372036854775808 -0.0 +inf.0 -inf.0 +nan.0 #t #f () #\\a 42 ok)");
    }

    /* Multi-slab transient pair/closure/box allocation + cyclic set-car!/set-cdr! GC promotion & cleanup. */
    SCOPED_GLOBAL_ENV(env) {
        const char* slab_prog = "(define (burn-transient-slabs n)"
                                "  (let loop ((i 0) (acc 0))"
                                "    (if (= i n)"
                                "        acc"
                                "        (let* ((cell (list i (+ i 1) (+ i 2)))"
                                "               (box i)"
                                "               (fn (lambda (d) (set! box (+ box d)) (+ (car cell) box))))"
                                "          (loop (+ i 1) (+ acc (fn 1)))))))"
                                "(define (spawn-cyclic-pairs n)"
                                "  (let loop ((i 0))"
                                "    (when (< i n)"
                                "      (let ((p (cons i '()))"
                                "            (q (cons (+ i 1) '())))"
                                "        (set-cdr! p q)"
                                "        (set-car! q p))"
                                "      (loop (+ i 1)))))";
        assert_eval_prints(env, slab_prog, "spawn-cyclic-pairs");
        assert_eval_prints(env, "(burn-transient-slabs 10)", "100");
        assert_eval_prints(env, "(spawn-cyclic-pairs 1)", "#<unspecified>");
        summa_scheme_collect_cycles();
        const size_t baseline_gc = summa_scheme_gc_live_count();

        /* >2000 transient pairs across multiple 512-slot pair slabs without polluting cyclic GC registry. */
        assert_eval_prints(env, "(burn-transient-slabs 800)", "640000");
        SUMMA_TEST_ASSERT_EQ(baseline_gc, summa_scheme_gc_live_count());

        /* Cyclic set-car!/set-cdr! pairs promote into GC registry and are collected completely. */
        assert_eval_prints(env, "(spawn-cyclic-pairs 300)", "#<unspecified>");
        summa_scheme_collect_cycles();
        SUMMA_TEST_ASSERT_EQ(baseline_gc, summa_scheme_gc_live_count());
    }
}

int main(int argc, char** argv) {
    summa_test_begin("scheme.vm", argc, argv);
    SUMMA_TEST_RUN(test_vm_deep_closures_and_upvalues);
    SUMMA_TEST_RUN(test_vm_mutable_boxes_and_callcc);
    SUMMA_TEST_RUN(test_vm_letrec_internal_define_and_cycle_gc);
    SUMMA_TEST_RUN(test_vm_rest_params_and_arity_errors);
    SUMMA_TEST_RUN(test_vm_tail_call_rest_does_not_release_stale_register);
    SUMMA_TEST_RUN(test_vm_builtin_shadowing_mutation_and_self_rebind);
    SUMMA_TEST_RUN(test_vm_numeric_overflow_float_rational_complex_nan);
    SUMMA_TEST_RUN(test_vm_multishot_callcc_dynamic_wind_parameterize);
    SUMMA_TEST_RUN(test_vm_exceptions_and_raise_continuable);
    SUMMA_TEST_RUN(test_vm_call_with_values_and_values);
    SUMMA_TEST_RUN(test_vm_cek_hybrid_interop_and_macros);
    SUMMA_TEST_RUN(test_vm_limits_tail_flatness_and_large_branch);
    SUMMA_TEST_RUN(test_vm_tier4a_self_tail_lowering_and_boxed_params);
    SUMMA_TEST_RUN(test_vm_tier4a_inline_cache_and_leaf_inlining);
    SUMMA_TEST_RUN(test_vm_tier4a_non_escaping_closures_and_borrowed_frames);
    SUMMA_TEST_RUN(test_vm_tier4b_nan_boxing_and_slab_nursery);
    return summa_test_end();
}
