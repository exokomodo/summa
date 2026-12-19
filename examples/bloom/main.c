#define SUMMA_BLOOM_IMPLEMENTATION
#include <summa/bloom/bloom.h>

#include <stdio.h>

int main(void) {
    SummaBloomFilter bf = {0};
    if (summa_bloom_init(&bf, 1000u, 0.01, 42u) != SUMMA_BLOOM_OK) {
        return 1;
    }
    summa_bloom_add_cstr(&bf, "apple");
    summa_bloom_add_cstr(&bf, "banana");
    printf("bloom contains apple=%d cherry=%d est=%.1f\n",
           summa_bloom_contains_cstr(&bf, "apple"),
           summa_bloom_contains_cstr(&bf, "cherry"),
           summa_bloom_estimate_count(&bf));
    summa_bloom_free(&bf);

    SummaCountingBloom cbf = {0};
    if (summa_cbloom_init(&cbf, 500u, 0.01, 7u) != SUMMA_BLOOM_OK) {
        return 1;
    }
    summa_cbloom_add(&cbf, "token", 5u);
    printf("cbloom before=%d ", summa_cbloom_contains(&cbf, "token", 5u));
    (void)summa_cbloom_remove(&cbf, "token", 5u);
    printf("after=%d\n", summa_cbloom_contains(&cbf, "token", 5u));
    summa_cbloom_free(&cbf);

    SummaHyperLogLog hll = {0};
    if (summa_hll_init(&hll, 10u, 99u) != SUMMA_BLOOM_OK) {
        return 1;
    }
    for (int i = 0; i < 200; ++i) {
        char buf[32];
        snprintf(buf, sizeof(buf), "user-%d", i);
        summa_hll_add_cstr(&hll, buf);
    }
    printf("hll est=%.1f\n", summa_hll_count(&hll));
    summa_hll_free(&hll);

    SummaCountMinSketch cms = {0};
    if (summa_cms_init(&cms, 0.01, 0.01, 13u) != SUMMA_BLOOM_OK) {
        return 1;
    }
    summa_cms_add_conservative(&cms, "hot", 3u, 42u);
    printf("cms hot=%llu\n", (unsigned long long)summa_cms_query(&cms, "hot", 3u));
    summa_cms_free(&cms);

    SummaReservoir res = {0};
    if (summa_reservoir_init(&res, 5u, 2025u) != SUMMA_BLOOM_OK) {
        return 1;
    }
    for (uint64_t i = 0u; i < 100u; ++i) {
        (void)summa_reservoir_offer(&res, i);
    }
    printf(
        "reservoir size=%zu seen=%llu\n", summa_reservoir_size(&res), (unsigned long long)summa_reservoir_seen(&res));
    summa_reservoir_free(&res);
    return 0;
}
