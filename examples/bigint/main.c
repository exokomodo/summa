#define SUMMA_BIGINT_IMPLEMENTATION
#include <summa/bigint/bigint.h>

#include <stdio.h>
#include <stdlib.h>

int main(void) {
    SummaBigInt_t fact = {};
    SummaBigInt_t p2   = {};
    summa_bigint_init_i64(&fact, 1);
    summa_bigint_init_i64(&p2, 2);

    for (uint32_t i = 2u; i <= 100u; i++) {
        summa_bigint_mul_u32(&fact, &fact, i);
    }
    summa_bigint_pow_u64(&p2, &p2, 256ULL);

    char* fact_str = summa_bigint_to_string(&fact, 10);
    char* p2_str   = summa_bigint_to_string(&p2, 10);
    printf("100!  = %s\n", fact_str);
    printf("2^256 = %s\n", p2_str);

    free(fact_str);
    free(p2_str);
    summa_bigint_dispose(&fact);
    summa_bigint_dispose(&p2);
    return 0;
}
