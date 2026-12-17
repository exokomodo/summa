#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#define SUMMA_SCHEME_IMPLEMENTATION
#include <summa/scheme/scheme.h>

#define SUMMA_STRING_IMPLEMENTATION
#include <summa/string/string.h>

#include "euler.h"

/* Problem 10 -- the sum of every prime below two million.
 *
 * Iterations: two million, each one trial-divided -- roughly 10^8 Scheme-level
 * calls, and by a wide margin the heaviest problem in the set.
 *
 * Once blocked on per-call cost (minutes in interpreter), now unblocked by the
 * Tier 3/4A/4B register bytecode VM and NaN-boxed slab allocator (~5s Release,
 * ~15.5s ASan), keeping the original trial-division prelude intact. */
void test_scheme_euler_010_summation_of_primes() {
    assert_euler_answer(EULER_PRELUDE "(define (sum-primes n acc)"
                                      "  (cond ((< n 2) acc)"
                                      "        ((prime? n) (sum-primes (- n 1) (+ acc n)))"
                                      "        (else (sum-primes (- n 1) acc))))"
                                      "(sum-primes 1999999 0)",
                        142913828922);
}

int main(int argc, char** argv) {
    summa_test_begin("scheme.euler.010", argc, argv);

    SUMMA_TEST_RUN(test_scheme_euler_010_summation_of_primes);

    return summa_test_end();
}
