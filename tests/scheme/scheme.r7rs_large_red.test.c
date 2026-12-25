#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <summa/scheme/scheme.h>
#include <summa/scheme/scheme.h> /* verify include guard */
#define SUMMA_SCHEME_IMPLEMENTATION
#include <summa/scheme/scheme.h>

#include <stdint.h>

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

static void assert_eval_error(const SummaSchemeEnvironment env, const char* src) {
    SummaSchemeValue       out = summa_scheme_unspecified();
    const SummaSchemeError err = eval_src(env, src, &out);
    SUMMA_TEST_ASSERT(err.had);
    summa_scheme_value_free(&out);
}

void test_scheme_red_cond_expand_and_count(void) {
    SUMMA_TEST_ASSERT_EQ(15u, SUMMA_SCHEME_R7RS_LARGE_RED_LIB_COUNT);
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(env,
                         "(and (cond-expand ((library (scheme list)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme vector)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme sort)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme box)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme ephemeron)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme generator)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme ideque)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme ilist)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme rlist)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme lseq)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme stream)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme charset)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme set)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme hash-table)) #t) (else #f))\n"
                         "     (cond-expand ((library (scheme text)) #t) (else #f))\n"
                         "     (not (cond-expand ((library (scheme nonexistent-red)) #t) (else #f))))",
                         true);
    }
}

void test_scheme_red_list(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(
            env,
            "(begin\n"
            "  (import (scheme base) (scheme list))\n"
            "  (let* ((cyc (circular-list 10 20))\n"
            "         (dot (cons* 1 2 3))\n"
            "         (ten (iota 10 1))\n"
            "         (cp (list-copy dot)))\n"
            "    (and (equal? (xcons 'b 'a) '(a . b))\n"
            "         (equal? (list-tabulate 4 (lambda (i) (* i i))) '(0 1 4 9))\n"
            "         (equal? cp '(1 2 . 3))\n"
            "         (not (eq? cp dot))\n"
            "         (proper-list? ten) (not (circular-list? ten)) (not (dotted-list? ten))\n"
            "         (circular-list? cyc) (not (proper-list? cyc)) (not (dotted-list? cyc))\n"
            "         (dotted-list? dot) (dotted-list? 'atom) (not (dotted-list? '()))\n"
            "         (not-pair? '()) (null-list? '()) (not (null-list? '(1)))\n"
            "         (list= = '(1 2) '(1 2)) (not (list= = '(1 2) '(1 3)))\n"
            "         (= (tenth ten) 10) (= (fifth ten) 5)\n"
            "         (call-with-values (lambda () (car+cdr '(7 8))) (lambda (a b) (and (= a 7) (equal? b '(8)))))\n"
            "         (equal? (take ten 3) '(1 2 3))\n"
            "         (equal? (drop ten 8) '(9 10))\n"
            "         (equal? (take-right dot 1) '(2 . 3))\n"
            "         (equal? (drop-right dot 1) '(1))\n"
            "         (equal? (take! (list 1 2 3 4) 2) '(1 2))\n"
            "         (equal? (drop-right! (list 1 2 3 4) 2) '(1 2))\n"
            "         (call-with-values (lambda () (split-at '(a b c d) 2)) (lambda (l r) (and (equal? l '(a b)) "
            "(equal? r '(c d)))))\n"
            "         (= (last ten) 10)\n"
            "         (equal? (last-pair dot) '(2 . 3))\n"
            "         (= (length+ ten) 10)\n"
            "         (not (length+ cyc))\n"
            "         (equal? (concatenate '((1 2) () (3))) '(1 2 3))\n"
            "         (equal? (append! (list 1) '() (list 2 3)) '(1 2 3))\n"
            "         (equal? (reverse! (list 1 2 3)) '(3 2 1))\n"
            "         (equal? (append-reverse '(2 1) '(3 4)) '(1 2 3 4))\n"
            "         (equal? (append-reverse! (list 2 1) '(3 4)) '(1 2 3 4)))))",
            true);

        assert_eval_bool(
            env,
            "(begin\n"
            "  (import (scheme base) (scheme list))\n"
            "  (let ((cyc (circular-list 10 20)))\n"
            "    (and (equal? (zip '(1 2 3) cyc) '((1 10) (2 20) (3 10)))\n"
            "         (call-with-values (lambda () (unzip2 '((1 a) (2 b))))\n"
            "                           (lambda (ns syms) (and (equal? ns '(1 2)) (equal? syms '(a b)))))\n"
            "         (= (count < '(1 5 2) '(2 3 4)) 2)\n"
            "         (equal? (fold cons '() '(1 2 3)) '(3 2 1))\n"
            "         (equal? (fold-right cons '() '(1 2 3)) '(1 2 3))\n"
            "         (= (reduce + 0 '(1 2 3 4)) 10)\n"
            "         (= (reduce-right - 0 '(10 3 2)) 9)\n"
            "         (equal? (unfold (lambda (x) (> x 3)) (lambda (x) (* x 2)) (lambda (x) (+ x 1)) 1) '(2 4 6))\n"
            "         (equal? (unfold-right zero? (lambda (x) x) (lambda (x) (- x 1)) 3) '(1 2 3))\n"
            "         (equal? (map + '(1 2 3) cyc) '(11 22 13))\n"
            "         (equal? (map! + (list 1 2 3) '(10 20)) '(11 22))\n"
            "         (equal? (append-map (lambda (x) (list x (- x))) '(1 2)) '(1 -1 2 -2))\n"
            "         (equal? (filter-map (lambda (x) (and (even? x) (* x 10))) '(1 2 3 4)) '(20 40))\n"
            "         (equal? (filter even? '(1 2 3 4)) '(2 4))\n"
            "         (equal? (remove even? '(1 2 3 4)) '(1 3))\n"
            "         (call-with-values (lambda () (partition odd? '(1 2 3 4)))\n"
            "                           (lambda (o e) (and (equal? o '(1 3)) (equal? e '(2 4)))))\n"
            "         (= (find even? '(1 3 4 6)) 4)\n"
            "         (equal? (take-while even? '(2 4 5 6)) '(2 4))\n"
            "         (equal? (drop-while even? '(2 4 5 6)) '(5 6))\n"
            "         (call-with-values (lambda () (span even? '(2 4 5 6)))\n"
            "                           (lambda (a b) (and (equal? a '(2 4)) (equal? b '(5 6)))))\n"
            "         (call-with-values (lambda () (break odd? '(2 4 5 6)))\n"
            "                           (lambda (a b) (and (equal? a '(2 4)) (equal? b '(5 6)))))\n"
            "         (equal? (any (lambda (x) (and (> x 2) (* x 10))) '(1 2 3)) 30)\n"
            "         (every positive? '(1 2 3))\n"
            "         (= (list-index even? '(1 3 4 6)) 2)\n"
            "         (equal? (delete 2 '(1 2 3 2 4) =) '(1 3 4))\n"
            "         (equal? (delete-duplicates '(1 2 1 3 2 4) =) '(1 2 3 4))\n"
            "         (equal? (alist-delete 'b (alist-cons 'a 1 (alist-cons 'b 2 '())) eq?) '((a . 1)))\n"
            "         (lset<= = '(1 2) '(1 2 3))\n"
            "         (lset= = '(1 2 3) '(3 1 2))\n"
            "         (lset= = (lset-adjoin = '(1 2) 2 3) '(1 2 3))\n"
            "         (lset= = (lset-union = '(1 2) '(2 3)) '(1 2 3))\n"
            "         (lset= = (lset-intersection = '(1 2 3) '(2 3 4)) '(2 3))\n"
            "         (lset= = (lset-difference = '(1 2 3) '(2)) '(1 3))\n"
            "         (lset= = (lset-xor = '(1 2) '(2 3)) '(1 3))\n"
            "         (call-with-values (lambda () (lset-diff+intersection = '(1 2 3 4) '(2 4 5)))\n"
            "                           (lambda (d i) (and (lset= = d '(1 3)) (lset= = i '(2 4))))))))",
            true);

        assert_eval_error(env, "(begin (import (scheme list)) (null-list? 42))");
        assert_eval_error(env, "(begin (import (scheme list)) (take '(1 2) 5))");
    }
}

void test_scheme_red_vector(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (scheme vector))\n"
                         "  (let ((fibs (vector-unfold (lambda (i a b) (values a b (+ a b))) 7 0 1))\n"
                         "        (v (vector 10 20 30 40 50)))\n"
                         "    (vector-reverse-copy! v 1 v 0 3)\n"
                         "    (and (equal? fibs #(0 1 1 2 3 5 8))\n"
                         "         (equal? v #(10 30 20 10 50))\n"
                         "         (equal? (vector-unfold-right (lambda (i) (* i 2)) 4) #(0 2 4 6))\n"
                         "         (equal? (vector-copy #(1 2) 0 4 'z) #(1 2 z z))\n"
                         "         (equal? (vector-reverse-copy #(a b c d) 1 3) #(c b))\n"
                         "         (equal? (vector-concatenate '(#(1 2) #(3 4))) #(1 2 3 4))\n"
                         "         (equal? (vector-append-subvectors #(1 2 3 4) 1 3 #(5 6 7) 0 2) #(2 3 5 6))\n"
                         "         (vector-empty? #()) (not (vector-empty? #(1)))\n"
                         "         (vector= = #(1 2) #(1 2)) (not (vector= = #(1 2) #(1 3)))\n"
                         "         (equal? (vector-fold (lambda (acc x) (cons x acc)) '() #(1 2 3)) '(3 2 1))\n"
                         "         (equal? (vector-fold-right (lambda (acc x) (cons x acc)) '() #(1 2 3)) '(1 2 3))\n"
                         "         (equal? (vector-cumulate + 0 #(1 2 3 4)) #(1 3 6 10))\n"
                         "         (= (vector-count even? #(1 2 3 4 6)) 3)\n"
                         "         (= (vector-index even? #(1 3 4 6)) 2)\n"
                         "         (= (vector-index-right even? #(1 3 4 6)) 3)\n"
                         "         (= (vector-skip odd? #(1 3 4 6)) 2)\n"
                         "         (= (vector-skip-right even? #(1 3 4 6)) 1)\n"
                         "         (= (vector-binary-search #(10 20 30 40 50) 40 - 1 5) 3)\n"
                         "         (not (vector-binary-search #(10 20 30 40) 25 -))\n"
                         "         (eq? (vector-any even? #(1 3 4)) #t)\n"
                         "         (eq? (vector-every positive? #(1 2 3)) #t)\n"
                         "         (call-with-values (lambda () (vector-partition even? #(1 2 3 4 5)))\n"
                         "                           (lambda (pv cnt) (and (= cnt 2) (equal? pv #(2 4 1 3 5)))))\n"
                         "         (equal? (reverse-vector->list #(1 2 3)) '(3 2 1))\n"
                         "         (equal? (reverse-list->vector '(1 2 3)) #(3 2 1))\n"
                         "         (let ((w (vector 1 2 3 4)))\n"
                         "           (vector-swap! w 0 3)\n"
                         "           (vector-reverse! w 1 3)\n"
                         "           (vector-map! + w #(10 10 10 10))\n"
                         "           (equal? w #(14 13 12 11))))))",
                         true);

        assert_eval_error(env, "(begin (import (scheme vector)) (vector-binary-search #(1 2) 1 - 0 5))");
        assert_eval_error(env, "(begin (import (scheme vector)) (vector-append-subvectors #(1) 0))");
    }
}

void test_scheme_red_sort(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (scheme sort))\n"
                         "  (let* ((pair< (lambda (a b) (< (car a) (car b))))\n"
                         "         (items '((2 . a) (1 . b) (2 . c) (1 . d)))\n"
                         "         (v (vector 5 1 4 1 3 2))\n"
                         "         (m (make-vector 6 0))\n"
                         "         (d (vector 1 1 2 2 2 3 3)))\n"
                         "    (vector-merge! < m #(1 3 5) #(2 4) 1 0 3 0 2)\n"
                         "    (let ((new-end (vector-delete-neighbor-dups! = d 0 7)))\n"
                         "      (and (list-sorted? < '(1 2 2 3))\n"
                         "           (not (list-sorted? < '(1 3 2)))\n"
                         "           (vector-sorted? < #(1 2 3))\n"
                         "           (equal? (list-stable-sort pair< items) '((1 . b) (1 . d) (2 . a) (2 . c)))\n"
                         "           (equal? (list-sort! < (list 4 1 3 2)) '(1 2 3 4))\n"
                         "           (equal? (vector-sort < v 1 5) #(1 1 3 4))\n"
                         "           (equal? v #(5 1 4 1 3 2))\n"
                         "           (let ((d1 (vector 3 1 4 1 5 9 2 6))\n"
                         "                 (d2 (vector 3 1 2))\n"
                         "                 (d3 (vector 1 2 3 4 5))\n"
                         "                 (d4 (vector))\n"
                         "                 (d5 (vector 7))\n"
                         "                 (d6 (vector 5 4 3 2 1))\n"
                         "                 (d7 (vector 3 1 4 1 5)))\n"
                         "             (vector-sort! > d1)\n"
                         "             (vector-sort! > d2)\n"
                         "             (vector-sort! > d3)\n"
                         "             (vector-sort! > d4)\n"
                         "             (vector-sort! > d5)\n"
                         "             (vector-sort! < d6)\n"
                         "             (vector-sort! (lambda (a b) (> a b)) d7)\n"
                         "             (and (equal? d1 #(9 6 5 4 3 2 1 1))\n"
                         "                  (equal? d2 #(3 2 1))\n"
                         "                  (equal? d3 #(5 4 3 2 1))\n"
                         "                  (equal? d4 #())\n"
                         "                  (equal? d5 #(7))\n"
                         "                  (equal? d6 #(1 2 3 4 5))\n"
                         "                  (equal? d7 #(5 4 3 1 1))))\n"
                         "           (equal? (list-merge < '(1 4) '(2 3 5)) '(1 2 3 4 5))\n"
                         "           (equal? m #(0 1 2 3 4 5))\n"
                         "           (equal? (list-delete-neighbor-dups = '(1 1 2 2 3)) '(1 2 3))\n"
                         "           (= new-end 3)\n"
                         "           (= (vector-ref d 0) 1) (= (vector-ref d 1) 2) (= (vector-ref d 2) 3)\n"
                         "           (eq? (vector-find-median < #() 'empty) 'empty)\n"
                         "           (= (vector-find-median < #(9 1 5) #f) 5)\n"
                         "           (= (vector-find-median < #(10 2 6 4) #f) 5)\n"
                         "           (let ((sv (vector 9 2 7 1 5 3)))\n"
                         "             (and (= (vector-select! < sv 2) 3)\n"
                         "                  (begin (vector-separate! < sv 3)\n"
                         "                         (and (< (vector-ref sv 0) 5)\n"
                         "                              (< (vector-ref sv 1) 5)\n"
                         "                              (< (vector-ref sv 2) 5)\n"
                         "                              (>= (vector-ref sv 3) 5)))))))))",
                         true);

        assert_eval_error(env, "(begin (import (scheme sort)) (vector-select! < #(1 2 3) 5))");
    }
}

void test_scheme_red_box_and_ephemeron(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (scheme box) (scheme ephemeron))\n"
                         "  (let* ((b (box 10))\n"
                         "         (k (list 'key))\n"
                         "         (e (make-ephemeron k 'val)))\n"
                         "    (set-box! b 42)\n"
                         "    (reference-barrier k)\n"
                         "    (and (box? b) (not (pair? b)) (not (vector? b)) (not (ephemeron? b))\n"
                         "         (= (unbox b) 42)\n"
                         "         (ephemeron? e) (not (box? e))\n"
                         "         (not (ephemeron-broken? e))\n"
                         "         (eq? (ephemeron-key e) k)\n"
                         "         (eq? (ephemeron-datum e) 'val))))",
                         true);

        assert_eval_error(env, "(begin (import (scheme box)) (unbox '(1)))");
        assert_eval_error(env, "(begin (import (scheme ephemeron)) (ephemeron-broken? 123))");
    }
}

void test_scheme_red_generator(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(
            env,
            "(begin\n"
            "  (import (scheme base) (scheme list) (scheme generator))\n"
            "  (let ((co (make-coroutine-generator\n"
            "              (lambda (yield)\n"
            "                (yield 'a) (yield 'b) (yield 'c))))\n"
            "        (v (make-vector 3 #f))\n"
            "        (bv (make-bytevector 3 0))\n"
            "        (sa (sum-accumulator))\n"
            "        (pa (product-accumulator))\n"
            "        (ca (count-accumulator))\n"
            "        (la (list-accumulator))\n"
            "        (str-a (string-accumulator))\n"
            "        (bva (bytevector-accumulator)))\n"
            "    (for-each (lambda (x) (sa x) (pa x) (ca x) (la x)) '(2 3 4))\n"
            "    (for-each str-a '(#\\h #\\i))\n"
            "    (for-each bva '(10 20 30))\n"
            "    (let ((written (generator->vector! v 1 (generator 'x 'y 'z)))\n"
            "          (va (vector-accumulator! (make-vector 2) 0)))\n"
            "      (va 'p) (va 'q)\n"
            "      ((bytevector-accumulator! bv 1) 7)\n"
            "      (and (equal? (generator->list co) '(a b c))\n"
            "           (eof-object? (co))\n"
            "           (equal? (generator->list (gtake (circular-generator 1 2) 5)) '(1 2 1 2 1))\n"
            "           (equal? (generator->list (make-iota-generator 4 10 2)) '(10 12 14 16))\n"
            "           (equal? (generator->list (make-range-generator 5 1 -2)) '(5 3))\n"
            "           (equal? (generator->list (reverse-vector->generator #(a b c))) '(c b a))\n"
            "           (equal? (generator->string (string->generator \"abc\")) \"abc\")\n"
            "           (equal? (generator->bytevector (bytevector->generator #u8(1 2 3))) #u8(1 2 3))\n"
            "           (equal? (generator->list (make-for-each-generator for-each '(7 8))) '(7 8))\n"
            "           (equal? (generator->list (make-unfold-generator zero? (lambda (n) (* n n)) (lambda (n) (- n "
            "1)) 3)) '(9 4 1))\n"
            "           (equal? (generator->list (gcons* 1 2 (generator 3 4))) '(1 2 3 4))\n"
            "           (equal? (generator->list (gappend (generator 1) (generator) (generator 2 3))) '(1 2 3))\n"
            "           (equal? (generator->list (gflatten (generator '(1 2) '() '(3)))) '(1 2 3))\n"
            "           (equal? (generator->list (ggroup (generator 1 2 3 4 5) 2 'x)) '((1 2) (3 4) (5 x)))\n"
            "           (equal? (generator->list (gmerge < (generator 1 4) (generator 2 3 5))) '(1 2 3 4 5))\n"
            "           (equal? (generator->list (gcombine (lambda (x s) (values (+ x s) (+ s 1))) 10 (generator 1 2 "
            "3))) '(11 13 15))\n"
            "           (equal? (generator->list (gstate-filter (lambda (x prev) (values (> x prev) x)) 0 (generator "
            "2 1 3 3 5))) '(2 3 5))\n"
            "           (equal? (generator->list (gtake (generator 1 2) 4 'z)) '(1 2 z z))\n"
            "           (equal? (generator->list (gdrop-while even? (generator 2 4 5 6))) '(5 6))\n"
            "           (equal? (generator->list (gdelete-neighbor-dups (generator 1 1 2 2 1))) '(1 2 1))\n"
            "           (equal? (generator->list (gindex (generator 'a 'b 'c 'd 'e) (generator 1 3))) '(b d))\n"
            "           (equal? (generator->list (gselect (generator 10 20 30) (generator #t #f #t))) '(10 30))\n"
            "           (= written 2) (equal? v #(#f x y))\n"
            "           (= (generator-fold + 0 (generator 1 2 3)) 6)\n"
            "           (= (generator-find even? (generator 1 3 4 6)) 4)\n"
            "           (= (generator-count odd? (generator 1 2 3 4 5)) 3)\n"
            "           (generator-every positive? (generator 1 2 3))\n"
            "           (equal? (generator-unfold (generator 1 2 3) unfold) '(1 2 3))\n"
            "           (= (sa (eof-object)) 9) (= (pa (eof-object)) 24) (= (ca (eof-object)) 3)\n"
            "           (equal? (la (eof-object)) '(2 3 4))\n"
            "           (equal? (str-a (eof-object)) \"hi\")\n"
            "           (equal? (bva (eof-object)) #u8(10 20 30))\n"
            "           (equal? (va (eof-object)) #(p q))\n"
            "           (equal? bv #u8(0 7 0))))))",
            true);

        assert_eval_error(
            env, "(begin (import (scheme generator)) (generator->list (gindex (generator 1 2) (generator 1 0))))");
        assert_eval_error(env,
                          "(begin (import (scheme generator)) (let ((a (bytevector-accumulator! (make-bytevector 1) "
                          "0))) (a 1) (a 2)))");
    }
}

void test_scheme_red_ideque(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (scheme ideque))\n"
                         "  (let loop ((i 0) (dq (ideque)))\n"
                         "    (if (< i 40)\n"
                         "        (loop (+ i 1) (if (even? i) (ideque-add-front dq i) (ideque-add-back dq i)))\n"
                         "        (let ((d1 (ideque 1 2 3 4 5))\n"
                         "              (d2 (ideque-tabulate 4 (lambda (k) (* k 10)))))\n"
                         "          (and (ideque? dq) (not (ideque-empty? dq)) (ideque-empty? (ideque))\n"
                         "               (= (ideque-length dq) 40)\n"
                         "               (= (ideque-front dq) 38) (= (ideque-back dq) 39)\n"
                         "               (= (ideque-front (ideque-remove-front dq)) 36)\n"
                         "               (= (ideque-back (ideque-remove-back dq)) 37)\n"
                         "               (= (ideque-ref d1 3) 4)\n"
                         "               (ideque= = d2 (ideque 0 10 20 30))\n"
                         "               (ideque= = (ideque-reverse d1) (ideque 5 4 3 2 1))\n"
                         "               (ideque= = (ideque-take d1 3) (ideque 1 2 3))\n"
                         "               (ideque= = (ideque-drop-right d1 2) (ideque 1 2 3))\n"
                         "               (ideque= = (ideque-map (lambda (x) (* x 2)) d1) (ideque 2 4 6 8 10))\n"
                         "               (ideque= = (ideque-append-map (lambda (x) (list x (- x))) (ideque 1 2))\n"
                         "                          (ideque 1 -1 2 -2))\n"
                         "               (equal? (ideque-fold cons '() d1) '(5 4 3 2 1))\n"
                         "               (equal? (ideque-fold-right cons '() d1) '(1 2 3 4 5))\n"
                         "               (= (ideque-find even? d1) 2)\n"
                         "               (eq? (ideque-find negative? d1 (lambda () 'none)) 'none)\n"
                         "               (= (ideque-find-right odd? d1) 5)\n"
                         "               (call-with-values (lambda () (ideque-span (lambda (x) (< x 3)) d1))\n"
                         "                                 (lambda (a b) (and (ideque= = a (ideque 1 2))\n"
                         "                                                    (ideque= = b (ideque 3 4 5)))))\n"
                         "               (ideque= equal? (ideque-zip (ideque 1 2) (ideque 'a 'b 'c))\n"
                         "                          (ideque '(1 a) '(2 b)))\n"
                         "               (let ((g (ideque->generator d1)))\n"
                         "                 (ideque= = (generator->ideque g) d1)))))))",
                         true);

        assert_eval_error(env, "(begin (import (scheme ideque)) (ideque-front (ideque)))");
        assert_eval_error(env, "(begin (import (scheme ideque)) (ideque-ref (ideque 1) 2))");
    }
}

void test_scheme_red_ilist(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (scheme comparator) (scheme ilist))\n"
                         "  (let* ((il (iq 1 (2 3) 4))\n"
                         "         (nums (ilist 1 2 3 4 5))\n"
                         "         (dot (ipair 1 (ipair 2 3)))\n"
                         "         (icomp (make-improper-ilist-comparator (make-default-comparator)))\n"
                         "         (carc (make-icar-comparator (make-default-comparator))))\n"
                         "    (and (ipair? il) (not (pair? il))\n"
                         "         (proper-ilist? il) (ilist? nums) (not (ilist? '(1 2)))\n"
                         "         (dotted-ilist? dot) (not (dotted-ilist? '())) (not-ipair? '())\n"
                         "         (null-ilist? '()) (not (null-ilist? nums))\n"
                         "         (= (icar il) 1) (= (icaadr il) 2) (= (icaddr il) 4)\n"
                         "         (= (ifirst nums) 1) (= (ififth nums) 5)\n"
                         "         (ilist= = (iiota 4 10 2) (iq 10 12 14 16))\n"
                         "         (ilist= = (iappend (iq 1 2) (iq 3 4)) (iq 1 2 3 4))\n"
                         "         (ilist= = (ireverse (iq 1 2 3)) (iq 3 2 1))\n"
                         "         (=? ipair-comparator (itake-right dot 1) (ipair 2 3))\n"
                         "         (ilist= = (idrop-right dot 1) (iq 1))\n"
                         "         (ilist= = (imap + (iq 1 2) (iq 10 20)) (iq 11 22))\n"
                         "         (equal? (ifold cons '() (iq 1 2 3)) '(3 2 1))\n"
                         "         (equal? (ifold-right cons '() (iq 1 2 3)) '(1 2 3))\n"
                         "         (ilist= = (ifilter even? nums) (iq 2 4))\n"
                         "         (= (ifind even? nums) 2)\n"
                         "         (ilist= = (replace-icar (iq 1 2 3) 99) (iq 99 2 3))\n"
                         "         (=? ipair-comparator (replace-icdr (ipair 1 2) 99) (ipair 1 99))\n"
                         "         (equal? (itree->tree il) '(1 (2 3) 4))\n"
                         "         (equal? (gtree->tree (ipair 1 (list 2 3))) '(1 2 3))\n"
                         "         (= (iapply + 1 (iq 2 3 4)) 10)\n"
                         "         (=? ipair-comparator (ipair 1 'a) (ipair 1 'a))\n"
                         "         (=? ilist-comparator (iq 1 2) (iq 1 2))\n"
                         "         (<? icomp '() (iq 1) dot)\n"
                         "         (<? carc (ipair 1 'z) (ipair 2 'a)))))",
                         true);

        assert_eval_error(env, "(begin (import (scheme ilist)) (null-ilist? 1))");
        assert_eval_error(env, "(begin (import (scheme ilist)) (ilength (ipair 1 2)))");
    }
}

void test_scheme_red_rlist(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(
            env,
            "(begin\n"
            "  (import (scheme base) (scheme rlist))\n"
            "  (let* ((rl (rquote (1 (2 3) 4)))\n"
            "         (dot (rcons 1 (rcons 2 3)))\n"
            "         (big (let loop ((i 0) (acc '()))\n"
            "                (if (= i 300) acc (loop (+ i 1) (rcons i acc)))))\n"
            "         (big2 (rlist-set big 150 9999)))\n"
            "    (and (rpair? rl) (not (pair? rl))\n"
            "         (rnull? '()) (rlist? '()) (rlist? rl) (not (rlist? dot)) (rpair? dot)\n"
            "         (= (rcar rl) 1) (= (rcaadr rl) 2) (= (rcaddr rl) 4)\n"
            "         (= (rcar dot) 1) (= (rcadr dot) 2) (= (rcddr dot) 3)\n"
            "         (= (rlength big) 300)\n"
            "         (= (rlist-ref big 0) 299)\n"
            "         (= (rlist-ref big 150) 149)\n"
            "         (= (rlist-ref big 299) 0)\n"
            "         (= (rlist-ref big2 150) 9999)\n"
            "         (= (rlist-ref big 150) 149)\n"
            "         (call-with-values (lambda () (rlist-ref/update (rlist 10 20 30) 1 (lambda (x) (+ x 5))))\n"
            "                           (lambda (old upd) (and (= old 20) (equal? (rlist->list upd) '(10 25 30)))))\n"
            "         (equal? (rlist->list (rlist-tail (rlist 1 2 3 4 5) 3)) '(4 5))\n"
            "         (equal? (rlist->list (rappend (rlist 1 2) (rlist 3 4))) '(1 2 3 4))\n"
            "         (equal? (rlist->list (rreverse (rlist 1 2 3))) '(3 2 1))\n"
            "         (equal? (rlist->list (rmap + (rlist 1 2 3) (rlist 10 20 30))) '(11 22 33))\n"
            "         (equal? (rlist->list (make-rlist 4 'x)) '(x x x x)))))",
            true);

        assert_eval_int(env, "(begin (import (scheme base) (scheme rlist)) (rlength (rlist 1 2 3 4)))", 4);
        assert_eval_error(env, "(begin (import (scheme rlist)) (rlist-ref (rlist 1 2) 5))");
        assert_eval_error(env, "(begin (import (scheme rlist)) (rlength (rcons 1 2)))");
    }
}

void test_scheme_red_lseq(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (scheme lseq))\n"
                         "  (let* ((calls 0)\n"
                         "         (ls (generator->lseq\n"
                         "               (lambda () (set! calls (+ calls 1)) calls)))\n"
                         "         (taken (lseq-take ls 4))\n"
                         "         (mapped (lseq-map (lambda (x) (* x 10)) (lseq-take ls 3)))\n"
                         "         (filtered (lseq-filter even? (lseq-take ls 6)))\n"
                         "         (guard-ls (cons 1 (lambda () (error \"must not force\")))))\n"
                         "    (and (lseq? ls) (lseq? '()) (lseq? '(1 2)) (not (lseq? '(1 . 2)))\n"
                         "         (= (lseq-car ls) 1)\n"
                         "         (= (lseq-ref ls 2) 3)\n"
                         "         (= (lseq-ref ls 2) 3)\n"
                         "         (= calls 3)\n"
                         "         (= (lseq-car (lseq-take guard-ls 1)) 1)\n"
                         "         (equal? (lseq-realize taken) '(1 2 3 4))\n"
                         "         (equal? (lseq-realize mapped) '(10 20 30))\n"
                         "         (equal? (lseq-realize filtered) '(2 4 6))\n"
                         "         (lseq=? = '(1 2 3) (lseq-take ls 3))\n"
                         "         (= (lseq-length (lseq-append '(1 2) '(3 4))) 4)\n"
                         "         (equal? (lseq-realize (lseq-zip '(1 2) '(a b c))) '((1 a) (2 b)))\n"
                         "         (= (lseq-find even? '(1 3 4 6)) 4)\n"
                         "         (= (lseq-index even? '(1 3 4 6)) 2)\n"
                         "         (lseq-every positive? '(1 2 3))\n"
                         "         (equal? (lseq-memq 'b '(a b c)) '(b c)))))",
                         true);

        assert_eval_error(env, "(begin (import (scheme lseq)) (lseq-car '()))");
        assert_eval_error(env, "(begin (import (scheme lseq)) (lseq-ref '(1) 3))");
    }
}

void test_scheme_red_stream(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(
            env,
            "(begin\n"
            "  (import (scheme base) (scheme stream))\n"
            "  (define-stream (s-fibs)\n"
            "    (stream-cons 0 (stream-cons 1 (stream-map + (s-fibs) (stream-cdr (s-fibs))))))\n"
            "  (let* ((safe (stream-cons 42 (error \"tail must stay lazy\")))\n"
            "         (p (open-input-string \"abc\"))\n"
            "         (ps (port->stream p))\n"
            "         (big (stream-filter (lambda (x) (= x 3000)) (stream-from 0)))\n"
            "         (comp (stream-of (* x y) (x in (stream 1 2)) (y in (stream 10 20)) (even? x)))\n"
            "         (matched (stream-match (stream 10 20 30)\n"
            "                    (() 'empty)\n"
            "                    ((a b) 'two)\n"
            "                    ((a b c) (> b a) (+ a b c))\n"
            "                    (_ 'other))))\n"
            "    (call-with-values\n"
            "      (lambda ()\n"
            "        (stream-unfolds\n"
            "          (lambda (s)\n"
            "            (cond ((> s 4) (values s '() '()))\n"
            "                  ((even? s) (values (+ s 1) (list s) #f))\n"
            "                  (else (values (+ s 1) #f (list s)))))\n"
            "          1))\n"
            "      (lambda (evens odds)\n"
            "        (and (stream? safe) (stream-pair? safe) (stream-null? stream-null)\n"
            "             (= (stream-car safe) 42)\n"
            "             (equal? (stream->list 7 (s-fibs)) '(0 1 1 2 3 5 8))\n"
            "             (equal? (stream->list ps) '(#\\a #\\b #\\c))\n"
            "             (= (stream-car big) 3000)\n"
            "             (equal? (stream->list comp) '(20 40))\n"
            "             (= matched 60)\n"
            "             (equal? (stream->list evens) '(2 4))\n"
            "             (equal? (stream->list odds) '(1 3))\n"
            "             (equal? (stream->list (stream-range 5 0)) '(5 4 3 2 1))\n"
            "             (equal? (stream->list (stream-scan + 0 (stream 1 2 3))) '(0 1 3 6))\n"
            "             (equal? (stream->list (stream-reverse (stream 1 2 3))) '(3 2 1))\n"
            "             (equal? (stream->list (stream-concat (stream (stream 1) stream-null (stream 2 3))))\n"
            "                     '(1 2 3))\n"
            "             (equal? (stream->list 4 (stream-constant 'a 'b)) '(a b a b))\n"
            "             (equal? (stream->list (stream-zip (stream 1 2) (stream 'x 'y 'z))) '((1 x) (2 y)))\n"
            "             (= (stream-fold + 0 (stream 1 2 3 4)) 10))))))",
            true);

        assert_eval_error(env, "(begin (import (scheme stream)) (stream-car stream-null))");
        assert_eval_error(env, "(begin (import (scheme stream)) (stream-match (stream 1) (() 'empty)))");
    }
}

void test_scheme_red_charset(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (scheme char) (scheme charset))\n"
                         "  (let* ((cs (char-set #\\a #\\b #\\c))\n"
                         "         (cs2 (string->char-set \"bcd\"))\n"
                         "         (u (char-set-union cs cs2))\n"
                         "         (i (char-set-intersection cs cs2))\n"
                         "         (d (char-set-difference cs cs2))\n"
                         "         (x (char-set-xor cs cs2))\n"
                         "         (sur (ucs-range->char-set #xD7FE #xE002 #f)))\n"
                         "    (and (char-set? cs) (char-set= u (string->char-set \"abcd\"))\n"
                         "         (char-set= i (string->char-set \"bc\"))\n"
                         "         (char-set= d (char-set #\\a))\n"
                         "         (char-set= x (string->char-set \"ad\"))\n"
                         "         (char-set<= d cs)\n"
                         "         (= (char-set-size char-set:empty) 0)\n"
                         "         (= (char-set-size char-set:ascii) 128)\n"
                         "         (= (char-set-size char-set:full) (- #x110000 2048))\n"
                         "         (char-set= (char-set-complement char-set:empty) char-set:full)\n"
                         "         (char-set= (char-set-complement char-set:full) char-set:empty)\n"
                         "         (= (char-set-size sur) 4)\n"
                         "         (char-set-contains? char-set:letter #\\λ)\n"
                         "         (char-set-contains? char-set:digit #\\5)\n"
                         "         (char-set-contains? char-set:hex-digit #\\f)\n"
                         "         (char-set-contains? char-set:whitespace #\\space)\n"
                         "         (char-set-contains? char-set:blank #\\tab)\n"
                         "         (char-set-contains? char-set:iso-control #\\newline)\n"
                         "         (char-set-contains? char-set:punctuation #\\!)\n"
                         "         (char-set-contains? char-set:symbol #\\+)\n"
                         "         (char-set-every char-lower-case? cs)\n"
                         "         (char-set-any (lambda (c) (char=? c #\\b)) cs)\n"
                         "         (= (char-set-count char-upper-case? (string->char-set \"AbCd\")) 2)\n"
                         "         (= (char-set-hash cs 1000) (char-set-hash (char-set #\\c #\\b #\\a) 1000))\n"
                         "         (call-with-values (lambda () (char-set-diff+intersection cs cs2))\n"
                         "                           (lambda (df in) (and (char-set= df (char-set #\\a))\n"
                         "                                              (char-set= in (char-set #\\b #\\c)))))\n"
                         "         (let ((m (char-set-copy cs)))\n"
                         "           (char-set-adjoin! m #\\z)\n"
                         "           (char-set-delete! m #\\a)\n"
                         "           (and (char-set= m (string->char-set \"bcz\"))\n"
                         "                (char-set= cs (string->char-set \"abc\")))))))",
                         true);

        assert_eval_error(env, "(begin (import (scheme charset)) (ucs-range->char-set #xD700 #xE100 #t))");
    }
}

void test_scheme_red_hash_table(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (scheme comparator) (scheme hash-table))\n"
                         "  (let* ((comp (make-default-comparator))\n"
                         "         (imm (hash-table comp 'a 1 'b 2 'a 99))\n"
                         "         (ht (make-hash-table comp))\n"
                         "         (ht69 (make-hash-table equal?)))\n"
                         "    (let loop ((i 0))\n"
                         "      (when (< i 120)\n"
                         "        (hash-table-set! ht i (* i i))\n"
                         "        (loop (+ i 1))))\n"
                         "    (hash-table-set! ht69 \"k\" 42)\n"
                         "    (let ((mapped (hash-table-map (lambda (v) (+ v 10)) comp imm))\n"
                         "          (cp (hash-table-copy imm #t)))\n"
                         "      (hash-table-map! (lambda (k v) (+ v 100)) cp)\n"
                         "      (hash-table-intern! cp 'c (lambda () 300))\n"
                         "      (hash-table-update! cp 'a (lambda (v) (+ v 1)))\n"
                         "      (let ((deleted (hash-table-delete! ht 0 1 999)))\n"
                         "        (and (hash-table? imm) (not (hash-table-mutable? imm))\n"
                         "             (hash-table-mutable? ht)\n"
                         "             (= (hash-table-ref imm 'a) 1)\n"
                         "             (= (hash-table-ref/default imm 'missing 77) 77)\n"
                         "             (= (hash-table-size ht) 118)\n"
                         "             (= deleted 2)\n"
                         "             (= (hash-table-ref ht 11) 121)\n"
                         "             (= (hash-table-ref ht69 \"k\") 42)\n"
                         "             (= (hash-table-ref mapped 'b) 12)\n"
                         "             (= (hash-table-ref cp 'a) 102)\n"
                         "             (= (hash-table-ref cp 'c) 300)\n"
                         "             (= (hash-table-fold (lambda (k v acc) (+ v acc)) 0 imm) 3)\n"
                         "             (hash-table=? comp imm (hash-table-copy imm))\n"
                         "             (let ((a (alist->hash-table '((x . 1) (y . 2)) comp))\n"
                         "                   (b (alist->hash-table '((y . 20) (z . 3)) comp)))\n"
                         "               (hash-table-union! a b)\n"
                         "               (and (= (hash-table-ref a 'y) 2) (= (hash-table-ref a 'z) 3)\n"
                         "                    (begin (hash-table-xor! a b)\n"
                         "                           (and (hash-table-contains? a 'x)\n"
                         "                                (not (hash-table-contains? a 'y))\n"
                         "                                (not (hash-table-contains? a 'z)))))))))))",
                         true);

        assert_eval_error(env,
                          "(begin (import (scheme comparator) (scheme hash-table))\n"
                          "  (hash-table-set! (hash-table (make-default-comparator) 'a 1) 'b 2))");
        assert_eval_error(env,
                          "(begin (import (scheme comparator) (scheme hash-table))\n"
                          "  (hash-table-pop! (make-hash-table (make-default-comparator))))");
        assert_eval_error(env,
                          "(begin (import (scheme comparator) (scheme hash-table))\n"
                          "  (hash-table-ref (make-hash-table (make-default-comparator)) 'nope))");
    }
}

void test_scheme_red_set(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(env,
                         "(begin\n"
                         "  (import (scheme base) (scheme comparator) (scheme set))\n"
                         "  (let* ((dc (make-default-comparator))\n"
                         "         (ord-only (make-comparator integer? = < #f))\n"
                         "         (s1 (set dc 1 2 3))\n"
                         "         (s2 (set dc 2 3 4))\n"
                         "         (os (set ord-only 5 10 15))\n"
                         "         (nested (set set-comparator (set dc 1 2) (set dc 2 1) (set dc 3)))\n"
                         "         (b1 (bag dc 'a 'a 'b))\n"
                         "         (b2 (bag dc 'a 'b 'b 'c)))\n"
                         "    (call-with-values\n"
                         "      (lambda ()\n"
                         "        (set-search! (set-copy s1) 2\n"
                         "                     (lambda (ins ign) (ign 'missing))\n"
                         "                     (lambda (found upd rem) (rem 'removed))))\n"
                         "      (lambda (s-after tag)\n"
                         "        (call-with-values\n"
                         "          (lambda ()\n"
                         "            (bag-search! (bag-copy b1) 'a\n"
                         "                         (lambda (ins ign) (ign 'missing))\n"
                         "                         (lambda (found upd rem) (rem 'one-less))))\n"
                         "          (lambda (b-after btag)\n"
                         "            (and (set? s1) (bag? b1)\n"
                         "                 (set=? (set-union s1 s2) (set dc 1 2 3 4))\n"
                         "                 (set=? (set-intersection s1 s2) (set dc 2 3))\n"
                         "                 (set=? (set-difference s1 s2) (set dc 1))\n"
                         "                 (set=? (set-xor s1 s2) (set dc 1 4))\n"
                         "                 (set<? (set dc 2 3) s1)\n"
                         "                 (not (set-contains? s-after 2)) (eq? tag 'removed)\n"
                         "                 (set-contains? os 10) (= (set-size os) 3)\n"
                         "                 (= (set-size nested) 2)\n"
                         "                 (= (bag-element-count b-after 'a) 1) (eq? btag 'one-less)\n"
                         "                 (= (bag-size (bag-union b1 b2)) 5)\n"
                         "                 (= (bag-size (bag-sum b1 b2)) 7)\n"
                         "                 (= (bag-element-count (bag-intersection b1 b2) 'a) 1)\n"
                         "                 (= (bag-element-count (bag-difference b2 b1) 'b) 1)\n"
                         "                 (= (bag-element-count (bag-product 3 b1) 'a) 6)\n"
                         "                 (bag=? (alist->bag dc '((a . 2) (b . 1))) b1))))))))",
                         true);

        assert_eval_error(env,
                          "(begin (import (scheme comparator) (scheme set))\n"
                          "  (set=? (set (make-eq-comparator)) (set (make-equal-comparator))))");
    }
}

void test_scheme_red_text(void) {
    SCOPED_GLOBAL_ENV(env) {
        assert_eval_bool(
            env,
            "(begin\n"
            "  (import (scheme base) (scheme char) (scheme text))\n"
            "  (let* ((t (string->text \"aλ😀b\"))\n"
            "         (sub (subtext t 1 3))\n"
            "         (cp (textual-copy sub))\n"
            "         (u8 (textual->utf8 t))\n"
            "         (u16 (textual->utf16 t))\n"
            "         (u16le (textual->utf16le t)))\n"
            "    (and (text? t) (textual? t) (textual? \"str\") (not (text? \"str\"))\n"
            "         (= (text-length t) 4)\n"
            "         (char=? (text-ref t 2) #\\x1f600)\n"
            "         (= (text-length sub) 2)\n"
            "         (textual=? sub \"λ😀\")\n"
            "         (textual=? cp sub)\n"
            "         (textual=? (utf8->text u8) t)\n"
            "         (textual=? (utf16->text u16) t)\n"
            "         (textual=? (utf16le->text u16le) t)\n"
            "         (textual<? \"abc\" (string->text \"abd\"))\n"
            "         (textual-ci=? \"AbC\" (string->text \"aBc\"))\n"
            "         (textual=? (textual-pad (string->text \"42\") 5 #\\0) \"00042\")\n"
            "         (textual=? (textual-pad-right (string->text \"hi\") 4 #\\!) \"hi!!\")\n"
            "         (textual=? (textual-trim-both \"  hi  \") \"hi\")\n"
            "         (textual=? (textual-replace \"abcde\" \"XYZ\" 1 4) \"aXYZe\")\n"
            "         (= (textual-prefix-length \"abcd\" \"abxy\") 2)\n"
            "         (= (textual-suffix-length \"abcd\" \"zzcd\") 2)\n"
            "         (textual-prefix? \"ab\" \"abcd\")\n"
            "         (textual-suffix? \"cd\" \"abcd\")\n"
            "         (= (textual-index \"abcde\" (lambda (c) (char=? c #\\d)) 2 5) 3)\n"
            "         (= (textual-contains \"hello world\" \"world\") 6)\n"
            "         (= (textual-contains-right \"ababa\" \"aba\") 2)\n"
            "         (textual=? (textual-titlecase \"hello WORLD\") \"Hello World\")\n"
            "         (textual=? (textual-join '(\"a\" \"b\" \"c\") \",\") \"a,b,c\")\n"
            "         (equal? (map textual->string (textual-split \"a,b,c\" \",\" 'infix 1))\n"
            "                 '(\"a\" \"b,c\"))\n"
            "         (equal? (map textual->string (textual-split \",a,b,\" \",\" 'prefix))\n"
            "                 '(\"a\" \"b\" \"\"))\n"
            "         (equal? (map textual->string (textual-split \"\" \",\")) '())\n"
            "         (textual=? (textual-replicate \"abc\" -2 4) \"bcabca\")\n"
            "         (= (textual-count char-alphabetic? \"a1b2c\") 3)\n"
            "         (textual=? (textual-map (lambda (a b) (string a b)) \"ab\" \"12\") \"a1b2\")\n"
            "         (textual=? (text-unfold zero? (lambda (n) (integer->char (+ 64 n))) (lambda (n) (- n 1)) 3)\n"
            "                    \"CBA\"))))",
            true);

        assert_eval_str(env,
                        "(begin (import (scheme text)) (textual->string (textual-titlecase \"summa scheme\")))",
                        "Summa Scheme");
        assert_eval_error(env, "(begin (import (scheme text)) (text-length \"plain\"))");
        assert_eval_error(env, "(begin (import (scheme text)) (text-ref \"plain\" 0))");
        assert_eval_error(env, "(begin (import (scheme text)) (textual-split \"\" \",\" 'strict-infix))");
        assert_eval_error(env, "(begin (import (scheme text)) (utf16be->text #u8(#xD8 #x00)))");
    }
}

int main(int argc, char** argv) {
    summa_test_begin("scheme.r7rs_large_red", argc, argv);
    SUMMA_TEST_RUN(test_scheme_red_cond_expand_and_count);
    SUMMA_TEST_RUN(test_scheme_red_list);
    SUMMA_TEST_RUN(test_scheme_red_vector);
    SUMMA_TEST_RUN(test_scheme_red_sort);
    SUMMA_TEST_RUN(test_scheme_red_box_and_ephemeron);
    SUMMA_TEST_RUN(test_scheme_red_generator);
    SUMMA_TEST_RUN(test_scheme_red_ideque);
    SUMMA_TEST_RUN(test_scheme_red_ilist);
    SUMMA_TEST_RUN(test_scheme_red_rlist);
    SUMMA_TEST_RUN(test_scheme_red_lseq);
    SUMMA_TEST_RUN(test_scheme_red_stream);
    SUMMA_TEST_RUN(test_scheme_red_charset);
    SUMMA_TEST_RUN(test_scheme_red_hash_table);
    SUMMA_TEST_RUN(test_scheme_red_set);
    SUMMA_TEST_RUN(test_scheme_red_text);
    return summa_test_end();
}
