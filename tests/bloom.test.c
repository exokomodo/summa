#define SUMMA_BLOOM_IMPLEMENTATION
#include <summa/bloom/bloom.h>
#include <summa/bloom/bloom.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void destroy_bloom(SummaBloomFilter bf) {
    summa_bloom_free(&bf);
}
#define SCOPED_BLOOM(var, init_val) SUMMA_TEST_SCOPED_VALUE(SummaBloomFilter, var, init_val, destroy_bloom)

static void destroy_cbloom(SummaCountingBloom cbf) {
    summa_cbloom_free(&cbf);
}
#define SCOPED_CBLOOM(var, init_val) SUMMA_TEST_SCOPED_VALUE(SummaCountingBloom, var, init_val, destroy_cbloom)

static void destroy_hll(SummaHyperLogLog hll) {
    summa_hll_free(&hll);
}
#define SCOPED_HLL(var, init_val) SUMMA_TEST_SCOPED_VALUE(SummaHyperLogLog, var, init_val, destroy_hll)

static void destroy_cms(SummaCountMinSketch cms) {
    summa_cms_free(&cms);
}
#define SCOPED_CMS(var, init_val) SUMMA_TEST_SCOPED_VALUE(SummaCountMinSketch, var, init_val, destroy_cms)

static void destroy_reservoir(SummaReservoir r) {
    summa_reservoir_free(&r);
}
#define SCOPED_RESERVOIR(var, init_val) SUMMA_TEST_SCOPED_VALUE(SummaReservoir, var, init_val, destroy_reservoir)

typedef uint8_t* ScopedBytes;
static void      destroy_bytes(ScopedBytes p) {
    free(p);
}
#define SCOPED_BYTES(var, n) SUMMA_TEST_SCOPED_VALUE(ScopedBytes, var, (uint8_t*)malloc(n), destroy_bytes)

static SummaBloomFilter make_bloom(size_t n, double fpr, uint64_t seed) {
    SummaBloomFilter bf = {0};
    SUMMA_TEST_ASSERT(summa_bloom_init(&bf, n, fpr, seed) == SUMMA_BLOOM_OK);
    return bf;
}

static SummaCountingBloom make_cbloom_raw(size_t counters, uint32_t hashes, uint64_t seed) {
    SummaCountingBloom cbf = {0};
    SUMMA_TEST_ASSERT(summa_cbloom_init_raw(&cbf, counters, hashes, seed) == SUMMA_BLOOM_OK);
    return cbf;
}

static SummaHyperLogLog make_hll(uint8_t prec, uint64_t seed) {
    SummaHyperLogLog hll = {0};
    SUMMA_TEST_ASSERT(summa_hll_init(&hll, prec, seed) == SUMMA_BLOOM_OK);
    return hll;
}

static SummaCountMinSketch make_cms(double eps, double delta, uint64_t seed) {
    SummaCountMinSketch cms = {0};
    SUMMA_TEST_ASSERT(summa_cms_init(&cms, eps, delta, seed) == SUMMA_BLOOM_OK);
    return cms;
}

static SummaReservoir make_reservoir(size_t cap, uint64_t seed) {
    SummaReservoir r = {0};
    SUMMA_TEST_ASSERT(summa_reservoir_init(&r, cap, seed) == SUMMA_BLOOM_OK);
    return r;
}

void test_bloom_basic_and_fpr(void) {
    static constexpr size_t N          = 2000u;
    static constexpr double TARGET_FPR = 0.01;
    SCOPED_BLOOM(bf, make_bloom(N, TARGET_FPR, 0x12345678ULL)) {
        char key[64];
        for (size_t i = 0u; i < N; ++i) {
            snprintf(key, sizeof(key), "present-%zu", i);
            summa_bloom_add_cstr(&bf, key);
        }
        SUMMA_TEST_ASSERT_EQ_INT((int)N, (int)bf.count);
        SUMMA_TEST_ASSERT(summa_bloom_popcount(&bf) > 0u);
        SUMMA_TEST_ASSERT(summa_bloom_fill_ratio(&bf) > 0.1 && summa_bloom_fill_ratio(&bf) < 0.9);

        for (size_t i = 0u; i < N; ++i) {
            snprintf(key, sizeof(key), "present-%zu", i);
            SUMMA_TEST_ASSERT(summa_bloom_contains_cstr(&bf, key));
        }

        size_t fps = 0u;
        for (size_t i = 0u; i < N; ++i) {
            snprintf(key, sizeof(key), "absent-%zu", i);
            if (summa_bloom_contains_cstr(&bf, key)) {
                fps += 1u;
            }
        }
        double emp_fpr = (double)fps / (double)N;
        SUMMA_TEST_ASSERT(emp_fpr < TARGET_FPR * 3.0);

        double est_n = summa_bloom_estimate_count(&bf);
        SUMMA_TEST_ASSERT(est_n > (double)N * 0.85 && est_n < (double)N * 1.15);

        double est_fpr = summa_bloom_estimate_fpr(&bf);
        SUMMA_TEST_ASSERT(est_fpr > 0.0 && est_fpr < 0.05);

        summa_bloom_clear(&bf);
        SUMMA_TEST_ASSERT_EQ_INT(0, (int)summa_bloom_popcount(&bf));
        SUMMA_TEST_ASSERT_EQ_INT(0, (int)bf.count);
        SUMMA_TEST_ASSERT(!summa_bloom_contains_cstr(&bf, "present-0"));
    }
}

void test_bloom_union_intersect_and_codec(void) {
    SCOPED_BLOOM(a, make_bloom(500u, 0.01, 42u))
    SCOPED_BLOOM(b, make_bloom(500u, 0.01, 42u))
    SCOPED_BLOOM(u, make_bloom(500u, 0.01, 42u))
    SCOPED_BLOOM(bad_seed, make_bloom(500u, 0.01, 99u)) {
        char key[64];
        for (size_t i = 0u; i < 100u; ++i) {
            snprintf(key, sizeof(key), "item-%zu", i);
            summa_bloom_add_cstr(&a, key);
            summa_bloom_add_cstr(&u, key);
        }
        for (size_t i = 50u; i < 150u; ++i) {
            snprintf(key, sizeof(key), "item-%zu", i);
            summa_bloom_add_cstr(&b, key);
        }

        SUMMA_TEST_ASSERT(summa_bloom_union(&u, &bad_seed) == SUMMA_BLOOM_ERR_INCOMPATIBLE);
        SUMMA_TEST_ASSERT(summa_bloom_intersect(&u, &bad_seed) == SUMMA_BLOOM_ERR_INCOMPATIBLE);

        SUMMA_TEST_ASSERT(summa_bloom_union(&u, &b) == SUMMA_BLOOM_OK);
        for (size_t i = 0u; i < 150u; ++i) {
            snprintf(key, sizeof(key), "item-%zu", i);
            SUMMA_TEST_ASSERT(summa_bloom_contains_cstr(&u, key));
        }

        SUMMA_TEST_ASSERT(summa_bloom_intersect(&a, &b) == SUMMA_BLOOM_OK);
        for (size_t i = 50u; i < 100u; ++i) {
            snprintf(key, sizeof(key), "item-%zu", i);
            SUMMA_TEST_ASSERT(summa_bloom_contains_cstr(&a, key));
        }

        size_t sz = summa_bloom_serialized_size(&u);
        SUMMA_TEST_ASSERT(sz > SUMMA_BLOOM_HEADER_SIZE);
        SCOPED_BYTES(buf, sz) {
            SUMMA_TEST_ASSERT(buf != nullptr);
            size_t written = 0u;
            SUMMA_TEST_ASSERT(summa_bloom_serialize(&u, buf, sz - 1u, &written) == SUMMA_BLOOM_ERR_CAPACITY);
            SUMMA_TEST_ASSERT(summa_bloom_serialize(&u, buf, sz, &written) == SUMMA_BLOOM_OK);
            SUMMA_TEST_ASSERT_EQ_INT((int)sz, (int)written);

            SCOPED_BLOOM(rt, (SummaBloomFilter){0}) {
                SUMMA_TEST_ASSERT(summa_bloom_deserialize(&rt, buf, written) == SUMMA_BLOOM_OK);
                SUMMA_TEST_ASSERT(rt.num_bits == u.num_bits);
                SUMMA_TEST_ASSERT(rt.num_hashes == u.num_hashes);
                SUMMA_TEST_ASSERT(rt.seed == u.seed);
                SUMMA_TEST_ASSERT(rt.count == u.count);
                SUMMA_TEST_ASSERT(summa_bloom_contains_cstr(&rt, "item-0"));
                SUMMA_TEST_ASSERT(summa_bloom_contains_cstr(&rt, "item-149"));
            }

            SCOPED_BLOOM(corrupt, (SummaBloomFilter){0}) {
                SUMMA_TEST_ASSERT(summa_bloom_deserialize(&corrupt, buf, written - 1u) == SUMMA_BLOOM_ERR_CORRUPT);
                buf[0] = 'X';
                SUMMA_TEST_ASSERT(summa_bloom_deserialize(&corrupt, buf, written) == SUMMA_BLOOM_ERR_CORRUPT);
            }
        }
    }
}

void test_counting_bloom_remove_and_saturation(void) {
    SCOPED_CBLOOM(cbf, (SummaCountingBloom){0}) {
        SUMMA_TEST_ASSERT(summa_cbloom_init(&cbf, 500u, 0.01, 7u) == SUMMA_BLOOM_OK);
        summa_cbloom_add(&cbf, "alpha", 5u);
        summa_cbloom_add(&cbf, "alpha", 5u);
        summa_cbloom_add(&cbf, "beta", 4u);

        SUMMA_TEST_ASSERT(summa_cbloom_contains(&cbf, "alpha", 5u));
        SUMMA_TEST_ASSERT(summa_cbloom_min_count(&cbf, "alpha", 5u) >= 2u);
        SUMMA_TEST_ASSERT(!summa_cbloom_remove(&cbf, "gamma", 5u));

        SUMMA_TEST_ASSERT(summa_cbloom_remove(&cbf, "alpha", 5u));
        SUMMA_TEST_ASSERT(summa_cbloom_contains(&cbf, "alpha", 5u));
        SUMMA_TEST_ASSERT(summa_cbloom_remove(&cbf, "alpha", 5u));
        SUMMA_TEST_ASSERT(!summa_cbloom_contains(&cbf, "alpha", 5u));
        SUMMA_TEST_ASSERT(summa_cbloom_contains(&cbf, "beta", 4u));
    }

    /* Single-bucket filter guarantees colliding hashes during add/remove. */
    SCOPED_CBLOOM(tiny, make_cbloom_raw(1u, 4u, 11u)) {
        SUMMA_TEST_ASSERT(!summa_cbloom_remove(&tiny, "x", 1u));
        summa_cbloom_add(&tiny, "x", 1u);
        SUMMA_TEST_ASSERT_EQ_INT(4, (int)tiny.counters[0]);
        SUMMA_TEST_ASSERT(summa_cbloom_remove(&tiny, "x", 1u));
        SUMMA_TEST_ASSERT_EQ_INT(0, (int)tiny.counters[0]);
        SUMMA_TEST_ASSERT(!summa_cbloom_remove(&tiny, "x", 1u));

        /* Saturate bucket at UINT8_MAX and ensure remove keeps it pinned. */
        for (int i = 0; i < 80; ++i) {
            summa_cbloom_add(&tiny, "sat", 3u);
        }
        SUMMA_TEST_ASSERT_EQ_INT(UINT8_MAX, (int)tiny.counters[0]);
        SUMMA_TEST_ASSERT(summa_cbloom_remove(&tiny, "sat", 3u));
        SUMMA_TEST_ASSERT_EQ_INT(UINT8_MAX, (int)tiny.counters[0]);
    }
}

void test_hyperloglog_accuracy_merge_and_codec(void) {
    SCOPED_HLL(small, make_hll(12u, 123u))
    SCOPED_HLL(a, make_hll(12u, 123u))
    SCOPED_HLL(b, make_hll(12u, 123u))
    SCOPED_HLL(diff_p, make_hll(10u, 123u)) {
        char key[64];
        for (size_t i = 0u; i < 50u; ++i) {
            snprintf(key, sizeof(key), "small-%zu", i);
            summa_hll_add_cstr(&small, key);
            summa_hll_add_cstr(&small, key);
        }
        double small_est = summa_hll_count(&small);
        SUMMA_TEST_ASSERT(small_est >= 46.0 && small_est <= 54.0);

        for (size_t i = 0u; i < 10000u; ++i) {
            snprintf(key, sizeof(key), "elem-%zu", i);
            summa_hll_add_cstr(&a, key);
            if ((i & 1u) == 0u) {
                summa_hll_add_cstr(&a, key);
            }
        }
        double a_est = summa_hll_count(&a);
        SUMMA_TEST_ASSERT(a_est >= 9400.0 && a_est <= 10600.0);

        for (size_t i = 5000u; i < 15000u; ++i) {
            snprintf(key, sizeof(key), "elem-%zu", i);
            summa_hll_add_cstr(&b, key);
        }
        SUMMA_TEST_ASSERT(summa_hll_merge(&a, &diff_p) == SUMMA_BLOOM_ERR_INCOMPATIBLE);
        SUMMA_TEST_ASSERT(summa_hll_merge(&a, &b) == SUMMA_BLOOM_OK);
        double union_est = summa_hll_count(&a);
        SUMMA_TEST_ASSERT(union_est >= 14100.0 && union_est <= 15900.0);

        size_t sz = summa_hll_serialized_size(&a);
        SCOPED_BYTES(buf, sz) {
            SUMMA_TEST_ASSERT(buf != nullptr);
            size_t written = 0u;
            SUMMA_TEST_ASSERT(summa_hll_serialize(&a, buf, sz, &written) == SUMMA_BLOOM_OK);
            SUMMA_TEST_ASSERT_EQ_INT((int)sz, (int)written);

            SCOPED_HLL(rt, (SummaHyperLogLog){0}) {
                SUMMA_TEST_ASSERT(summa_hll_deserialize(&rt, buf, written) == SUMMA_BLOOM_OK);
                double rt_est = summa_hll_count(&rt);
                SUMMA_TEST_ASSERT(rt_est == union_est);
            }

            SCOPED_HLL(bad, (SummaHyperLogLog){0}) {
                buf[4] = 3u;
                SUMMA_TEST_ASSERT(summa_hll_deserialize(&bad, buf, written) == SUMMA_BLOOM_ERR_CORRUPT);
            }
        }
    }
}

void test_count_min_sketch_and_conservative(void) {
    SCOPED_CMS(std_cms, make_cms(0.01, 0.001, 77u))
    SCOPED_CMS(cu_cms, make_cms(0.01, 0.001, 77u))
    SCOPED_CMS(other, make_cms(0.01, 0.001, 77u))
    SCOPED_CMS(incompat, (SummaCountMinSketch){0}) {
        SUMMA_TEST_ASSERT(summa_cms_init_raw(&incompat, 16u, 3u, 77u) == SUMMA_BLOOM_OK);
        SUMMA_TEST_ASSERT(summa_cms_merge(&std_cms, &incompat) == SUMMA_BLOOM_ERR_INCOMPATIBLE);

        char key[64];
        for (size_t i = 0u; i < 500u; ++i) {
            snprintf(key, sizeof(key), "noise-%zu", i);
            summa_cms_add(&std_cms, key, strlen(key), 1u);
            summa_cms_add_conservative(&cu_cms, key, strlen(key), 1u);
        }
        summa_cms_add(&std_cms, "heavy", 5u, 1000u);
        summa_cms_add_conservative(&cu_cms, "heavy", 5u, 1000u);
        summa_cms_add(&other, "heavy", 5u, 250u);

        uint64_t q_std = summa_cms_query(&std_cms, "heavy", 5u);
        uint64_t q_cu  = summa_cms_query(&cu_cms, "heavy", 5u);
        SUMMA_TEST_ASSERT(q_std >= 1000u && q_cu >= 1000u);
        SUMMA_TEST_ASSERT(q_cu <= q_std);

        uint64_t rare_std = summa_cms_query(&std_cms, "noise-7", 7u);
        uint64_t rare_cu  = summa_cms_query(&cu_cms, "noise-7", 7u);
        SUMMA_TEST_ASSERT(rare_std >= 1u && rare_cu >= 1u && rare_cu <= rare_std);

        SUMMA_TEST_ASSERT(summa_cms_merge(&std_cms, &other) == SUMMA_BLOOM_OK);
        SUMMA_TEST_ASSERT(summa_cms_query(&std_cms, "heavy", 5u) >= 1250u);
        SUMMA_TEST_ASSERT(std_cms.total_count == 1750u);
    }
}

void test_reservoir_sampling(void) {
    SCOPED_RESERVOIR(small, make_reservoir(10u, 99u)) {
        for (uint64_t i = 0u; i < 5u; ++i) {
            SUMMA_TEST_ASSERT(summa_reservoir_offer(&small, i));
        }
        SUMMA_TEST_ASSERT_EQ_INT(5, (int)summa_reservoir_size(&small));
        SUMMA_TEST_ASSERT(summa_reservoir_seen(&small) == 5u);
    }

    SCOPED_RESERVOIR(r1, make_reservoir(100u, 2025u))
    SCOPED_RESERVOIR(r2, make_reservoir(100u, 2025u)) {
        static constexpr uint64_t STREAM = 100000u;
        for (uint64_t i = 0u; i < STREAM; ++i) {
            (void)summa_reservoir_offer(&r1, i);
            (void)summa_reservoir_offer(&r2, i);
        }
        SUMMA_TEST_ASSERT_EQ_INT(100, (int)summa_reservoir_size(&r1));
        SUMMA_TEST_ASSERT(summa_reservoir_seen(&r1) == STREAM);

        double sum = 0.0;
        for (size_t i = 0u; i < r1.count; ++i) {
            SUMMA_TEST_ASSERT(r1.items[i] == r2.items[i]);
            SUMMA_TEST_ASSERT(r1.items[i] < STREAM);
            sum += (double)r1.items[i];
            for (size_t j = i + 1u; j < r1.count; ++j) {
                SUMMA_TEST_ASSERT(r1.items[i] != r1.items[j]);
            }
        }
        double mean = sum / (double)r1.count;
        SUMMA_TEST_ASSERT(mean >= 35000.0 && mean <= 65000.0);
    }
}

void test_bloom_edge_cases_and_invalid_args(void) {
    SummaBloomFilter    bf  = {0};
    SummaCountingBloom  cbf = {0};
    SummaHyperLogLog    hll = {0};
    SummaCountMinSketch cms = {0};
    SummaReservoir      res = {0};

    SUMMA_TEST_ASSERT(summa_bloom_init(nullptr, 100u, 0.01, 0u) == SUMMA_BLOOM_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_bloom_init(&bf, 0u, 0.01, 0u) == SUMMA_BLOOM_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_bloom_init(&bf, 100u, 0.0, 0u) == SUMMA_BLOOM_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_bloom_init(&bf, 100u, 1.0, 0u) == SUMMA_BLOOM_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_bloom_init_raw(&bf, 64u, 0u, 0u) == SUMMA_BLOOM_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_bloom_init_raw(&bf, 64u, 65u, 0u) == SUMMA_BLOOM_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_cbloom_init(&cbf, 0u, 0.01, 0u) == SUMMA_BLOOM_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_hll_init(&hll, 3u, 0u) == SUMMA_BLOOM_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_hll_init(&hll, 17u, 0u) == SUMMA_BLOOM_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_cms_init(&cms, 0.0, 0.01, 0u) == SUMMA_BLOOM_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_cms_init(&cms, 0.01, 1.0, 0u) == SUMMA_BLOOM_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_cms_init_raw(&cms, 8u, 0u, 0u) == SUMMA_BLOOM_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_reservoir_init(&res, 0u, 0u) == SUMMA_BLOOM_ERR_INVALID_ARG);

    SCOPED_BLOOM(empty_bf, make_bloom(64u, 0.01, 5u)) {
        summa_bloom_add(&empty_bf, nullptr, 0u);
        SUMMA_TEST_ASSERT(summa_bloom_contains(&empty_bf, "", 0u));
        SUMMA_TEST_ASSERT(summa_bloom_contains(&empty_bf, nullptr, 0u));
    }

    uint64_t h1 = 0u, h2 = 0u;
    summa_bloom_hash128(nullptr, 0u, 42u, &h1, &h2);
    SUMMA_TEST_ASSERT(h1 == summa_bloom_hash64("", 0u, 42u));
    SUMMA_TEST_ASSERT(strcmp(summa_bloom_status_str(SUMMA_BLOOM_OK), "ok") == 0);
}

int main(int argc, char** argv) {
    summa_test_begin("bloom", argc, argv);
    SUMMA_TEST_RUN(test_bloom_basic_and_fpr);
    SUMMA_TEST_RUN(test_bloom_union_intersect_and_codec);
    SUMMA_TEST_RUN(test_counting_bloom_remove_and_saturation);
    SUMMA_TEST_RUN(test_hyperloglog_accuracy_merge_and_codec);
    SUMMA_TEST_RUN(test_count_min_sketch_and_conservative);
    SUMMA_TEST_RUN(test_reservoir_sampling);
    SUMMA_TEST_RUN(test_bloom_edge_cases_and_invalid_args);
    return summa_test_end();
}
