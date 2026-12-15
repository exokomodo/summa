#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <summa/bigint/bigint.h>
#define SUMMA_BIGINT_IMPLEMENTATION
#include <summa/bigint/bigint.h>

#include <float.h>
#include <math.h>
#include <string.h>

typedef char* test_cstr_t;

#define SCOPED_BI(var, init) SUMMA_TEST_SCOPED_VALUE(SummaBigInt, var, init, summa_bigint_free)
#define SCOPED_STR(var, init) SUMMA_TEST_SCOPED_VALUE(test_cstr_t, var, init, free)

void test_bigint_basics_and_i64_limits() {
    SCOPED_BI(z, summa_bigint_make())
    SCOPED_BI(minv, summa_bigint_make_i64(INT64_MIN))
    SCOPED_BI(maxv, summa_bigint_make_i64(INT64_MAX)) {
        SUMMA_TEST_ASSERT(summa_bigint_is_zero(z));
        SUMMA_TEST_ASSERT(!summa_bigint_is_negative(z));
        SUMMA_TEST_ASSERT(summa_bigint_is_even(z));

        int64_t out = 0;
        SUMMA_TEST_ASSERT(summa_bigint_to_i64(minv, &out));
        SUMMA_TEST_ASSERT_EQ(INT64_MIN, out);
        SUMMA_TEST_ASSERT(summa_bigint_to_i64(maxv, &out));
        SUMMA_TEST_ASSERT_EQ(INT64_MAX, out);

        /* Negating INT64_MIN overflows i64 cleanly into positive 2^63. */
        summa_bigint_negate(minv);
        SUMMA_TEST_ASSERT(!summa_bigint_fits_i64(minv));
        uint64_t uout = 0ULL;
        SUMMA_TEST_ASSERT(summa_bigint_to_u64(minv, &uout));
        SUMMA_TEST_ASSERT_EQ((uint64_t)INT64_MAX + 1ULL, uout);
        SCOPED_STR(s, summa_bigint_to_string(minv, 10)) {
            SUMMA_TEST_ASSERT_EQ_STR("9223372036854775808", s);
        }
    }
}

void test_bigint_add_sub_mul_and_aliasing() {
    SCOPED_BI(a, summa_bigint_make())
    SCOPED_BI(b, summa_bigint_make())
    SCOPED_BI(c, summa_bigint_make()) {
        SUMMA_TEST_ASSERT(summa_bigint_from_string(a, "123456789012345678901234567890", 30, 10));
        SUMMA_TEST_ASSERT(summa_bigint_from_string(b, "-987654321098765432109876543210", 31, 10));

        SUMMA_TEST_ASSERT(summa_bigint_add(c, a, b));
        SCOPED_STR(s1, summa_bigint_to_string(c, 10)) {
            SUMMA_TEST_ASSERT_EQ_STR("-864197532086419753208641975320", s1);
        }

        SUMMA_TEST_ASSERT(summa_bigint_sub(c, a, b));
        SCOPED_STR(s2, summa_bigint_to_string(c, 10)) {
            SUMMA_TEST_ASSERT_EQ_STR("1111111110111111111011111111100", s2);
        }

        /* In-place aliasing: a = a + a; a = a * a */
        SUMMA_TEST_ASSERT(summa_bigint_set_i64(a, 1000000000));
        SUMMA_TEST_ASSERT(summa_bigint_add(a, a, a));
        SUMMA_TEST_ASSERT(summa_bigint_mul(a, a, a));
        SUMMA_TEST_ASSERT(summa_bigint_mul(a, a, a));
        SCOPED_STR(s3, summa_bigint_to_string(a, 10)) {
            SUMMA_TEST_ASSERT_EQ_STR("16000000000000000000000000000000000000", s3);
        }
    }
}

void test_bigint_factorial_pow_and_radices() {
    SCOPED_BI(fact, summa_bigint_make_i64(1))
    SCOPED_BI(p2, summa_bigint_make_i64(2)) {
        for (uint32_t i = 2u; i <= 50u; i++) {
            SUMMA_TEST_ASSERT(summa_bigint_mul_u32(fact, fact, i));
        }
        SCOPED_STR(s50, summa_bigint_to_string(fact, 10)) {
            SUMMA_TEST_ASSERT_EQ_STR("30414093201713378043612608166064768844377641568960512000000000000", s50);
        }

        SUMMA_TEST_ASSERT(summa_bigint_pow_u64(p2, p2, 128ULL));
        SCOPED_STR(hex, summa_bigint_to_string(p2, 16))
        SCOPED_STR(oct, summa_bigint_to_string(p2, 8))
        SCOPED_STR(bin, summa_bigint_to_string(p2, 2)) {
            SUMMA_TEST_ASSERT_EQ_STR("100000000000000000000000000000000", hex);
            SUMMA_TEST_ASSERT_EQ_STR("4000000000000000000000000000000000000000000", oct);
            SUMMA_TEST_ASSERT_EQ(129u, strlen(bin));
            SUMMA_TEST_ASSERT_EQ('1', bin[0]);
        }

        SCOPED_BI(parsed, summa_bigint_make()) {
            const char* hex_in = "-deadbeef0123456789abcdef01234567";
            SUMMA_TEST_ASSERT(summa_bigint_from_string(parsed, hex_in, strlen(hex_in), 16));
            SCOPED_STR(back, summa_bigint_to_string(parsed, 16)) {
                SUMMA_TEST_ASSERT_EQ_STR(hex_in, back);
            }
        }
    }
}

void test_bigint_divmod_knuth_and_identities() {
    /* Trigger Knuth D3 qhat >= B and D6 add-back edge cases explicitly. */
    const char* cases[][2] = {
        {"170141183460469231731687303715884105727", "85070591730234615865843651857942052864"},
        {"184467440737095516150000000000000000001", "42949672959999999999"},
        {"-99999999999999999999999999999999999999999999", "1234567890123456789012345"},
        {"99999999999999999999999999999999999999999999", "-1234567890123456789012345"},
        {"-99999999999999999999999999999999999999999999", "-1234567890123456789012345"},
    };
    SCOPED_BI(a, summa_bigint_make())
    SCOPED_BI(b, summa_bigint_make())
    SCOPED_BI(q, summa_bigint_make())
    SCOPED_BI(r, summa_bigint_make())
    SCOPED_BI(check, summa_bigint_make()) {
        for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            SUMMA_TEST_ASSERT(summa_bigint_from_string(a, cases[i][0], strlen(cases[i][0]), 10));
            SUMMA_TEST_ASSERT(summa_bigint_from_string(b, cases[i][1], strlen(cases[i][1]), 10));
            SUMMA_TEST_ASSERT(summa_bigint_divmod(q, r, a, b));
            SUMMA_TEST_ASSERT(summa_bigint_mul(check, q, b));
            SUMMA_TEST_ASSERT(summa_bigint_add(check, check, r));
            SUMMA_TEST_ASSERT_EQ(0, summa_bigint_cmp(check, a));
            SUMMA_TEST_ASSERT(summa_bigint_cmp_abs(r, b) < 0);
        }

        /* Explicit D6 add-back trigger: u = (2^32-1)*2^64 + (2^32-1)*2^32 + 0, v = 2^32*2^32 + (2^32-1). */
        SUMMA_TEST_ASSERT(summa_bigint_from_string(a, "ffffffffffffffff0000000000000000", 32, 16));
        SUMMA_TEST_ASSERT(summa_bigint_from_string(b, "80000000ffffffff00000001", 24, 16));
        SUMMA_TEST_ASSERT(summa_bigint_divmod(q, r, a, b));
        SUMMA_TEST_ASSERT(summa_bigint_mul(check, q, b));
        SUMMA_TEST_ASSERT(summa_bigint_add(check, check, r));
        SUMMA_TEST_ASSERT_EQ(0, summa_bigint_cmp(check, a));
        SUMMA_TEST_ASSERT(summa_bigint_cmp_abs(r, b) < 0);

        /* In-place aliased divmod(a, b, a, b). */
        SUMMA_TEST_ASSERT(summa_bigint_set_copy(check, a));
        SUMMA_TEST_ASSERT(summa_bigint_divmod(a, b, a, b));
        SUMMA_TEST_ASSERT_EQ(0, summa_bigint_cmp(a, q));
        SUMMA_TEST_ASSERT_EQ(0, summa_bigint_cmp(b, r));

        /* Division by zero fails cleanly. */
        SUMMA_TEST_ASSERT(summa_bigint_set_u64(b, 0ULL));
        SUMMA_TEST_ASSERT(!summa_bigint_divmod(q, r, check, b));
    }
}

void test_bigint_gcd_lcm_and_isqrt() {
    SCOPED_BI(a, summa_bigint_make())
    SCOPED_BI(b, summa_bigint_make())
    SCOPED_BI(g, summa_bigint_make())
    SCOPED_BI(l, summa_bigint_make())
    SCOPED_BI(root, summa_bigint_make())
    SCOPED_BI(rem, summa_bigint_make())
    SCOPED_BI(sq, summa_bigint_make()) {
        SUMMA_TEST_ASSERT(summa_bigint_from_string(a, "1200000000000000000000000000000", 31, 10));
        SUMMA_TEST_ASSERT(summa_bigint_from_string(b, "-1800000000000000000000000000000", 32, 10));
        SUMMA_TEST_ASSERT(summa_bigint_gcd(g, a, b));
        SCOPED_STR(gs, summa_bigint_to_string(g, 10)) {
            SUMMA_TEST_ASSERT_EQ_STR("600000000000000000000000000000", gs);
        }
        SUMMA_TEST_ASSERT(summa_bigint_lcm(l, a, b));
        SCOPED_STR(ls, summa_bigint_to_string(l, 10)) {
            SUMMA_TEST_ASSERT_EQ_STR("3600000000000000000000000000000", ls);
        }

        SUMMA_TEST_ASSERT(summa_bigint_from_string(a, "10000000000000000000000000000000000000007", 41, 10));
        SUMMA_TEST_ASSERT(summa_bigint_isqrt(root, rem, a));
        SCOPED_STR(rs, summa_bigint_to_string(root, 10))
        SCOPED_STR(rems, summa_bigint_to_string(rem, 10)) {
            SUMMA_TEST_ASSERT_EQ_STR("100000000000000000000", rs);
            SUMMA_TEST_ASSERT_EQ_STR("7", rems);
        }
        SUMMA_TEST_ASSERT(summa_bigint_mul(sq, root, root));
        SUMMA_TEST_ASSERT(summa_bigint_add(sq, sq, rem));
        SUMMA_TEST_ASSERT_EQ(0, summa_bigint_cmp(sq, a));
    }
}

void test_bigint_double_conversions_and_exact_cmp() {
    SCOPED_BI(num, summa_bigint_make())
    SCOPED_BI(den, summa_bigint_make())
    SCOPED_BI(p10, summa_bigint_make_i64(10))
    SCOPED_BI(big_num, summa_bigint_make())
    SCOPED_BI(big_den, summa_bigint_make()) {
        double samples[] = {0.0, 0.5, 0.1, -42.25, 1e100, -1e-100, DBL_MAX, DBL_TRUE_MIN, -DBL_TRUE_MIN};
        for (size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); i++) {
            SUMMA_TEST_ASSERT(summa_bigint_from_double_exact(samples[i], num, den));
            const double back = summa_bigint_div_to_double(num, den);
            SUMMA_TEST_ASSERT_EQ(samples[i], back);
            SUMMA_TEST_ASSERT_EQ(0, summa_bigint_rational_cmp_double(num, den, samples[i]));
        }

        /* Giant ratio where both num and den exceed DBL_MAX (~10^400). */
        SUMMA_TEST_ASSERT(summa_bigint_pow_u64(big_num, p10, 400ULL));
        SUMMA_TEST_ASSERT(summa_bigint_mul_u32(big_den, big_num, 3u));
        const double third = summa_bigint_div_to_double(big_num, big_den);
        SUMMA_TEST_ASSERT(fabs(third - (1.0 / 3.0)) < 1e-15);
        SUMMA_TEST_ASSERT(summa_bigint_rational_cmp_double(big_num, big_den, 0.3333333333333333) > 0);
        SUMMA_TEST_ASSERT(summa_bigint_rational_cmp_double(big_num, big_den, 0.3333333333333334) < 0);
        SUMMA_TEST_ASSERT_EQ(-2, summa_bigint_rational_cmp_double(big_num, big_den, NAN));
        SUMMA_TEST_ASSERT_EQ(-1, summa_bigint_rational_cmp_double(big_num, big_den, INFINITY));
        SUMMA_TEST_ASSERT_EQ(1, summa_bigint_rational_cmp_double(big_num, big_den, -INFINITY));
    }
}

int main(int argc, char** argv) {
    summa_test_begin("bigint", argc, argv);
    SUMMA_TEST_RUN(test_bigint_basics_and_i64_limits);
    SUMMA_TEST_RUN(test_bigint_add_sub_mul_and_aliasing);
    SUMMA_TEST_RUN(test_bigint_factorial_pow_and_radices);
    SUMMA_TEST_RUN(test_bigint_divmod_knuth_and_identities);
    SUMMA_TEST_RUN(test_bigint_gcd_lcm_and_isqrt);
    SUMMA_TEST_RUN(test_bigint_double_conversions_and_exact_cmp);
    return summa_test_end();
}
