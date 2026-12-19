#define SUMMA_STATS_IMPLEMENTATION
#include <summa/stats/stats.h>
#include <summa/stats/stats.h> /* verify include & _ONCE guards */

#define SUMMA_TEST_IMPLEMENTATION
#include <summa/test/test.h>

#include <stdint.h>
#include <string.h>

typedef SummaStatsHistogram ScopedHist;
#define SCOPED_HIST(var) \
    SUMMA_TEST_SCOPED_VALUE(ScopedHist, var, (ScopedHist){0}, summa_stats_histogram_free_ptr_bridge)

static void summa_stats_histogram_free_ptr_bridge(ScopedHist h) {
    summa_stats_histogram_free(&h);
}

static double abs_diff(double a, double b) {
    return a < b ? b - a : a - b;
}

static void assert_near(double expected, double actual, double tol) {
    SUMMA_TEST_ASSERT(abs_diff(expected, actual) <= tol);
}

static double ref_sqrt(double x) {
    return summa_stats__sqrt(x);
}

void test_stats_online_and_merge(void) {
    static const double XS[] = {0.0, 2.0, 7.0};
    SummaStatsOnline    s;
    summa_stats_online_init(&s);
    SUMMA_TEST_ASSERT(summa_stats_online_count(&s) == 0u);
    SUMMA_TEST_ASSERT(summa_stats_online_push_slice(&s, XS, 3u) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_count(&s) == 3u);

    double mean = 0.0, pvar = 0.0, svar = 0.0, psd = 0.0, ssd = 0.0, skew = 0.0, kurt = 0.0;
    SUMMA_TEST_ASSERT(summa_stats_online_mean(&s, &mean) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_variance(&s, false, &pvar) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_variance(&s, true, &svar) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_stddev(&s, false, &psd) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_stddev(&s, true, &ssd) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_skewness(&s, &skew) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_kurtosis(&s, &kurt) == SUMMA_STATS_OK);

    assert_near(3.0, mean, 1e-12);
    assert_near(26.0 / 3.0, pvar, 1e-12);
    assert_near(13.0, svar, 1e-12);
    assert_near(ref_sqrt(26.0 / 3.0), psd, 1e-12);
    assert_near(ref_sqrt(13.0), ssd, 1e-12);
    double expected_skew = 12.0 / ((26.0 / 3.0) * ref_sqrt(26.0 / 3.0));
    assert_near(expected_skew, skew, 1e-12);
    assert_near(-1.5, kurt, 1e-12);

    /* Parallel chunk merge equals single-pass across larger dataset */
    static const double DATA[] = {1.5, -2.0, 4.2, 8.7, 3.1, 0.0, 12.4, 5.5, -1.1, 7.8, 6.0, 2.3};
    const size_t        n      = sizeof(DATA) / sizeof(DATA[0]);

    SummaStatsOnline full, c1, c2, c3, empty;
    summa_stats_online_init(&full);
    summa_stats_online_init(&c1);
    summa_stats_online_init(&c2);
    summa_stats_online_init(&c3);
    summa_stats_online_init(&empty);

    SUMMA_TEST_ASSERT(summa_stats_online_push_slice(&full, DATA, n) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_push_slice(&c1, DATA, 4u) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_push_slice(&c2, DATA + 4u, 3u) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_push_slice(&c3, DATA + 7u, 5u) == SUMMA_STATS_OK);

    SUMMA_TEST_ASSERT(summa_stats_online_merge(&c1, &empty) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_merge(&empty, &c2) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_merge(&c1, &empty) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_merge(&c1, &c3) == SUMMA_STATS_OK);

    SUMMA_TEST_ASSERT(c1.count == full.count);
    assert_near(full.min, c1.min, 1e-12);
    assert_near(full.max, c1.max, 1e-12);
    assert_near(full.sum, c1.sum, 1e-11);
    double fm = 0.0, cm = 0.0, fv = 0.0, cv = 0.0, fs = 0.0, cs = 0.0, fk = 0.0, ck = 0.0;
    SUMMA_TEST_ASSERT(summa_stats_online_mean(&full, &fm) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_mean(&c1, &cm) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_variance(&full, true, &fv) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_variance(&c1, true, &cv) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_skewness(&full, &fs) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_skewness(&c1, &cs) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_kurtosis(&full, &fk) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_kurtosis(&c1, &ck) == SUMMA_STATS_OK);
    assert_near(fm, cm, 1e-11);
    assert_near(fv, cv, 1e-11);
    assert_near(fs, cs, 1e-11);
    assert_near(fk, ck, 1e-11);

    /* Alias-safe self-merge doubles count without changing mean or pop variance */
    SummaStatsOnline dbl = full;
    SUMMA_TEST_ASSERT(summa_stats_online_merge(&dbl, &dbl) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(dbl.count == full.count * 2u);
    double dm = 0.0, dpv = 0.0, fpv = 0.0;
    SUMMA_TEST_ASSERT(summa_stats_online_mean(&dbl, &dm) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_variance(&dbl, false, &dpv) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_variance(&full, false, &fpv) == SUMMA_STATS_OK);
    assert_near(fm, dm, 1e-12);
    assert_near(fpv, dpv, 1e-11);

    /* Catastrophic-cancellation stability under huge offset */
    static const double SHIFTED[] = {1e9 + 4.0, 1e9 + 7.0, 1e9 + 13.0, 1e9 + 16.0};
    SummaStatsOnline    sh;
    summa_stats_online_init(&sh);
    SUMMA_TEST_ASSERT(summa_stats_online_push_slice(&sh, SHIFTED, 4u) == SUMMA_STATS_OK);
    double sv = 0.0;
    SUMMA_TEST_ASSERT(summa_stats_online_variance(&sh, true, &sv) == SUMMA_STATS_OK);
    assert_near(30.0, sv, 1e-6);
}

void test_stats_summary_and_quantiles(void) {
    static const double XS[] = {9.0, 1.0, 5.0, 3.0, 7.0};
    SummaStatsSummary   sum;
    SUMMA_TEST_ASSERT(summa_stats_summarize(XS, 5u, &sum) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(sum.count == 5u);
    assert_near(25.0, sum.sum, 1e-12);
    assert_near(1.0, sum.min, 1e-12);
    assert_near(3.0, sum.q1, 1e-12);
    assert_near(5.0, sum.median, 1e-12);
    assert_near(7.0, sum.q3, 1e-12);
    assert_near(9.0, sum.max, 1e-12);
    assert_near(4.0, sum.iqr, 1e-12);
    assert_near(2.0, sum.mad, 1e-12);
    assert_near(5.0, sum.mean, 1e-12);
    assert_near(10.0, sum.variance, 1e-12);
    assert_near(8.0, sum.pop_variance, 1e-12);
    assert_near(0.0, sum.skewness, 1e-12);
    assert_near(-1.3, sum.kurtosis, 1e-12);

    /* Single-element summary */
    static const double ONE[] = {42.0};
    SUMMA_TEST_ASSERT(summa_stats_summarize(ONE, 1u, &sum) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(sum.count == 1u);
    assert_near(42.0, sum.mean, 1e-12);
    assert_near(42.0, sum.median, 1e-12);
    assert_near(0.0, sum.mad, 1e-12);
    assert_near(0.0, sum.variance, 1e-12);
    assert_near(0.0, sum.stddev, 1e-12);
    assert_near(0.0, sum.skewness, 1e-12);
    assert_near(0.0, sum.kurtosis, 1e-12);

    /* Even size R-7 quantiles & batch match */
    static const double EVEN[] = {10.0, 40.0, 20.0, 30.0};
    static const double PS[]   = {0.0, 0.25, 0.5, 0.75, 1.0, 0.1};
    double              qs[6]  = {0};
    SUMMA_TEST_ASSERT(summa_stats_quantiles(EVEN, 4u, PS, 6u, qs) == SUMMA_STATS_OK);
    assert_near(10.0, qs[0], 1e-12);
    assert_near(17.5, qs[1], 1e-12);
    assert_near(25.0, qs[2], 1e-12);
    assert_near(32.5, qs[3], 1e-12);
    assert_near(40.0, qs[4], 1e-12);
    assert_near(13.0, qs[5], 1e-12);

    double med = 0.0, q = 0.0, mad = 0.0;
    SUMMA_TEST_ASSERT(summa_stats_median(EVEN, 4u, &med) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_quantile(EVEN, 4u, 0.75, &q) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_mad(EVEN, 4u, &mad) == SUMMA_STATS_OK);
    assert_near(25.0, med, 1e-12);
    assert_near(32.5, q, 1e-12);
    assert_near(10.0, mad, 1e-12);

    /* Weighted & trimmed means */
    static const double VALS[] = {10.0, 20.0, 30.0};
    static const double WTS[]  = {1.0, 3.0, 1.0};
    double              wm     = 0.0;
    SUMMA_TEST_ASSERT(summa_stats_weighted_mean(VALS, WTS, 3u, &wm) == SUMMA_STATS_OK);
    assert_near(20.0, wm, 1e-12);

    static const double OUTLIER[] = {-100.0, 2.0, 4.0, 6.0, 8.0, 1000.0};
    double              tm        = 0.0;
    SUMMA_TEST_ASSERT(summa_stats_trimmed_mean(OUTLIER, 6u, 0.2, &tm) == SUMMA_STATS_OK);
    assert_near(5.0, tm, 1e-12);
}

void test_stats_correlation_and_regression(void) {
    static const double X[]   = {1.0, 2.0, 3.0, 4.0, 5.0};
    static const double Y[]   = {3.0, 5.0, 7.0, 9.0, 11.0};
    static const double NEG[] = {11.0, 9.0, 7.0, 5.0, 3.0};
    static const double CUB[] = {1.0, 8.0, 27.0, 64.0, 125.0};

    double cov = 0.0, r = 0.0, rho = 0.0;
    SUMMA_TEST_ASSERT(summa_stats_covariance(X, Y, 5u, true, &cov) == SUMMA_STATS_OK);
    assert_near(5.0, cov, 1e-12);
    SUMMA_TEST_ASSERT(summa_stats_covariance(X, Y, 5u, false, &cov) == SUMMA_STATS_OK);
    assert_near(4.0, cov, 1e-12);

    SUMMA_TEST_ASSERT(summa_stats_pearson(X, Y, 5u, &r) == SUMMA_STATS_OK);
    assert_near(1.0, r, 1e-12);
    SUMMA_TEST_ASSERT(summa_stats_pearson(X, NEG, 5u, &r) == SUMMA_STATS_OK);
    assert_near(-1.0, r, 1e-12);

    /* Spearman monotonic nonlinear */
    SUMMA_TEST_ASSERT(summa_stats_spearman(X, CUB, 5u, &rho) == SUMMA_STATS_OK);
    assert_near(1.0, rho, 1e-12);

    /* Spearman with ties: ranks {1,2.5,2.5,4} vs {1,2,3,4} -> sqrt(0.9) */
    static const double TX[] = {1.0, 2.0, 2.0, 4.0};
    static const double TY[] = {10.0, 20.0, 30.0, 40.0};
    SUMMA_TEST_ASSERT(summa_stats_spearman(TX, TY, 4u, &rho) == SUMMA_STATS_OK);
    assert_near(ref_sqrt(0.9), rho, 1e-12);

    /* Exact & noisy OLS linear regression */
    SummaStatsLinearFit fit;
    SUMMA_TEST_ASSERT(summa_stats_linear_regression(X, Y, 5u, &fit) == SUMMA_STATS_OK);
    assert_near(2.0, fit.slope, 1e-12);
    assert_near(1.0, fit.intercept, 1e-12);
    assert_near(1.0, fit.r, 1e-12);
    assert_near(1.0, fit.r_squared, 1e-12);
    assert_near(0.0, fit.residual_stderr, 1e-12);
    assert_near(21.0, summa_stats_linear_predict(&fit, 10.0), 1e-12);

    static const double NY[] = {2.0, 5.0, 5.0, 9.0, 10.0};
    SUMMA_TEST_ASSERT(summa_stats_linear_regression(X, NY, 5u, &fit) == SUMMA_STATS_OK);
    assert_near(2.0, fit.slope, 1e-12);
    assert_near(0.2, fit.intercept, 1e-12);
    SUMMA_TEST_ASSERT(fit.r > 0.9 && fit.r < 1.0);
    SUMMA_TEST_ASSERT(fit.r_squared > 0.85 && fit.r_squared < 1.0);
    SUMMA_TEST_ASSERT(fit.residual_stderr > 0.0);

    /* Constant Y horizontal line */
    static const double CY[] = {7.0, 7.0, 7.0, 7.0};
    SUMMA_TEST_ASSERT(summa_stats_linear_regression(X, CY, 4u, &fit) == SUMMA_STATS_OK);
    assert_near(0.0, fit.slope, 1e-12);
    assert_near(7.0, fit.intercept, 1e-12);
    assert_near(0.0, fit.r, 1e-12);
    assert_near(1.0, fit.r_squared, 1e-12);
    assert_near(0.0, fit.residual_stderr, 1e-12);
}

void test_stats_transforms(void) {
    static const double XS[] = {1.0, 2.0, 3.0, 4.0, 5.0};
    double              buf[5];

    SUMMA_TEST_ASSERT(summa_stats_sma(XS, 5u, 3u, buf) == SUMMA_STATS_OK);
    assert_near(2.0, buf[0], 1e-12);
    assert_near(3.0, buf[1], 1e-12);
    assert_near(4.0, buf[2], 1e-12);

    /* SMA window == 1 and window == n and in-place */
    memcpy(buf, XS, sizeof(XS));
    SUMMA_TEST_ASSERT(summa_stats_sma(buf, 5u, 3u, buf) == SUMMA_STATS_OK);
    assert_near(2.0, buf[0], 1e-12);
    assert_near(3.0, buf[1], 1e-12);
    assert_near(4.0, buf[2], 1e-12);

    SUMMA_TEST_ASSERT(summa_stats_sma(XS, 5u, 5u, buf) == SUMMA_STATS_OK);
    assert_near(3.0, buf[0], 1e-12);

    /* SMA periodic recompute (>256 steps) stays exact in-place */
    double series[300];
    for (size_t i = 0u; i < 300u; ++i) {
        series[i] = (double)i;
    }
    SUMMA_TEST_ASSERT(summa_stats_sma(series, 300u, 5u, series) == SUMMA_STATS_OK);
    assert_near(2.0, series[0], 1e-12);
    assert_near(260.0, series[258], 1e-12);
    assert_near(297.0, series[295], 1e-12);

    /* EMA out-of-place & in-place */
    SUMMA_TEST_ASSERT(summa_stats_ema(XS, 5u, 0.5, buf) == SUMMA_STATS_OK);
    assert_near(1.0, buf[0], 1e-12);
    assert_near(1.5, buf[1], 1e-12);
    assert_near(2.25, buf[2], 1e-12);
    assert_near(3.125, buf[3], 1e-12);
    assert_near(4.0625, buf[4], 1e-12);

    memcpy(buf, XS, sizeof(XS));
    SUMMA_TEST_ASSERT(summa_stats_ema(buf, 5u, 1.0, buf) == SUMMA_STATS_OK);
    for (size_t i = 0u; i < 5u; ++i) {
        assert_near(XS[i], buf[i], 1e-12);
    }

    /* Z-score sample & population (in-place) */
    memcpy(buf, XS, sizeof(XS));
    SUMMA_TEST_ASSERT(summa_stats_zscore(buf, 5u, true, buf) == SUMMA_STATS_OK);
    SummaStatsOnline z;
    summa_stats_online_init(&z);
    SUMMA_TEST_ASSERT(summa_stats_online_push_slice(&z, buf, 5u) == SUMMA_STATS_OK);
    double zm = 0.0, zsd = 0.0;
    SUMMA_TEST_ASSERT(summa_stats_online_mean(&z, &zm) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_stddev(&z, true, &zsd) == SUMMA_STATS_OK);
    assert_near(0.0, zm, 1e-12);
    assert_near(1.0, zsd, 1e-12);

    /* Min-max scale to [0, 1] and [-1, 1] */
    SUMMA_TEST_ASSERT(summa_stats_minmax_scale(XS, 5u, 0.0, 1.0, buf) == SUMMA_STATS_OK);
    assert_near(0.0, buf[0], 1e-12);
    assert_near(0.5, buf[2], 1e-12);
    assert_near(1.0, buf[4], 1e-12);

    memcpy(buf, XS, sizeof(XS));
    SUMMA_TEST_ASSERT(summa_stats_minmax_scale(buf, 5u, -1.0, 1.0, buf) == SUMMA_STATS_OK);
    assert_near(-1.0, buf[0], 1e-12);
    assert_near(0.0, buf[2], 1e-12);
    assert_near(1.0, buf[4], 1e-12);
}

void test_stats_histogram(void) {
    static const double XS[] = {0.0, 0.5, 1.0, 2.5, 5.0, 9.9, 10.0};
    SCOPED_HIST(h) {
        SUMMA_TEST_ASSERT(summa_stats_histogram_build(XS, 7u, 5u, &h) == SUMMA_STATS_OK);
        SUMMA_TEST_ASSERT(h.bin_count == 5u);
        SUMMA_TEST_ASSERT(h.total == 7u);
        assert_near(0.0, h.min, 1e-12);
        assert_near(10.0, h.max, 1e-12);
        assert_near(2.0, h.bin_width, 1e-12);
        assert_near(0.0, h.edges[0], 1e-12);
        assert_near(10.0, h.edges[5], 1e-12);
        uint64_t sum = 0u;
        for (size_t i = 0u; i < h.bin_count; ++i) {
            sum += h.counts[i];
        }
        SUMMA_TEST_ASSERT(sum == 7u);
        SUMMA_TEST_ASSERT(h.counts[0] == 3u);
        SUMMA_TEST_ASSERT(h.counts[4] == 2u);
    }

    static const double CONST[] = {5.0, 5.0, 5.0};
    SCOPED_HIST(hc) {
        SUMMA_TEST_ASSERT(summa_stats_histogram_build(CONST, 3u, 4u, &hc) == SUMMA_STATS_OK);
        SUMMA_TEST_ASSERT(hc.total == 3u);
        assert_near(4.5, hc.min, 1e-12);
        assert_near(5.5, hc.max, 1e-12);
        assert_near(0.25, hc.bin_width, 1e-12);
        uint64_t sum = 0u;
        for (size_t i = 0u; i < hc.bin_count; ++i) {
            sum += hc.counts[i];
        }
        SUMMA_TEST_ASSERT(sum == 3u);
    }
}

void test_stats_errors_and_nan(void) {
    volatile double z       = 0.0;
    double          nan_val = z / z;
    double          inf_val = 1.0 / z;

    static const double CONST[] = {3.0, 3.0, 3.0};
    static const double ONE[]   = {3.0};
    static const double GOOD[]  = {1.0, 2.0, 3.0};
    static const double NEGW[]  = {1.0, -0.5, 2.0};
    static const double ZEROW[] = {0.0, 0.0, 0.0};
    double              out[3]  = {0};
    SummaStatsOnline    s;
    SummaStatsLinearFit fit;
    SummaStatsSummary   sum;
    SummaStatsHistogram hist = {0};

    summa_stats_online_init(&s);
    SUMMA_TEST_ASSERT(summa_stats_online_push(&s, nan_val) == SUMMA_STATS_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_stats_online_push(&s, inf_val) == SUMMA_STATS_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_stats_online_mean(&s, out) == SUMMA_STATS_ERR_EMPTY);
    SUMMA_TEST_ASSERT(summa_stats_online_variance(&s, false, out) == SUMMA_STATS_ERR_EMPTY);
    SUMMA_TEST_ASSERT(summa_stats_online_skewness(&s, out) == SUMMA_STATS_ERR_EMPTY);
    SUMMA_TEST_ASSERT(summa_stats_online_kurtosis(&s, out) == SUMMA_STATS_ERR_EMPTY);

    SUMMA_TEST_ASSERT(summa_stats_online_push_slice(&s, ONE, 1u) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_variance(&s, true, out) == SUMMA_STATS_ERR_EMPTY);
    SUMMA_TEST_ASSERT(summa_stats_online_push_slice(&s, CONST, 3u) == SUMMA_STATS_OK);
    SUMMA_TEST_ASSERT(summa_stats_online_skewness(&s, out) == SUMMA_STATS_ERR_DEGENERATE);
    SUMMA_TEST_ASSERT(summa_stats_online_kurtosis(&s, out) == SUMMA_STATS_ERR_DEGENERATE);

    /* Reject NaN slice without mutating accumulator */
    double bad[2] = {1.0, nan_val};
    SUMMA_TEST_ASSERT(summa_stats_online_push_slice(&s, bad, 2u) == SUMMA_STATS_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_stats_online_count(&s) == 4u);

    SUMMA_TEST_ASSERT(summa_stats_summarize(GOOD, 0u, &sum) == SUMMA_STATS_ERR_EMPTY);
    SUMMA_TEST_ASSERT(summa_stats_quantile(GOOD, 3u, -0.1, out) == SUMMA_STATS_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_stats_quantile(GOOD, 3u, 1.1, out) == SUMMA_STATS_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_stats_weighted_mean(GOOD, NEGW, 3u, out) == SUMMA_STATS_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_stats_weighted_mean(GOOD, ZEROW, 3u, out) == SUMMA_STATS_ERR_DEGENERATE);
    SUMMA_TEST_ASSERT(summa_stats_trimmed_mean(GOOD, 3u, 0.5, out) == SUMMA_STATS_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_stats_pearson(CONST, GOOD, 3u, out) == SUMMA_STATS_ERR_DEGENERATE);
    SUMMA_TEST_ASSERT(summa_stats_linear_regression(CONST, GOOD, 3u, &fit) == SUMMA_STATS_ERR_DEGENERATE);
    SUMMA_TEST_ASSERT(summa_stats_sma(GOOD, 3u, 0u, out) == SUMMA_STATS_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_stats_sma(GOOD, 3u, 4u, out) == SUMMA_STATS_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_stats_ema(GOOD, 3u, 0.0, out) == SUMMA_STATS_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_stats_ema(GOOD, 3u, 1.5, out) == SUMMA_STATS_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_stats_zscore(CONST, 3u, true, out) == SUMMA_STATS_ERR_DEGENERATE);
    SUMMA_TEST_ASSERT(summa_stats_minmax_scale(CONST, 3u, 0.0, 1.0, out) == SUMMA_STATS_ERR_DEGENERATE);
    SUMMA_TEST_ASSERT(summa_stats_minmax_scale(GOOD, 3u, 2.0, 1.0, out) == SUMMA_STATS_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_stats_histogram_build(GOOD, 3u, 0u, &hist) == SUMMA_STATS_ERR_INVALID_ARG);
    SUMMA_TEST_ASSERT(summa_stats_histogram_build(GOOD, 0u, 3u, &hist) == SUMMA_STATS_ERR_EMPTY);

    SUMMA_TEST_ASSERT_EQ_STR("ok", summa_stats_status_str(SUMMA_STATS_OK));
    SUMMA_TEST_ASSERT(strlen(summa_stats_status_str(SUMMA_STATS_ERR_DEGENERATE)) > 0u);
    SUMMA_TEST_ASSERT(strlen(summa_stats_status_str((SummaStatsStatus)99)) > 0u);
}

void test_stats_sqrt_subnormal_and_extreme(void) {
    /* Variance = 1e-320 (subnormal double, ~11 bits precision -> ~5.6e-166 rounding) -> stddev ~= 1e-160 */
    static const double TINY[] = {1e-160, 3e-160};
    SummaStatsOnline    s_tiny;
    summa_stats_online_init(&s_tiny);
    SUMMA_TEST_ASSERT(summa_stats_online_push_slice(&s_tiny, TINY, 2u) == SUMMA_STATS_OK);
    double sd_tiny = 0.0;
    SUMMA_TEST_ASSERT(summa_stats_online_stddev(&s_tiny, false, &sd_tiny) == SUMMA_STATS_OK);
    assert_near(1e-160, sd_tiny, 1e-164);

    /* Variance = 1e300 (huge double) -> stddev = 1e150 */
    static const double HUGE[] = {1e150, 3e150};
    SummaStatsOnline    s_huge;
    summa_stats_online_init(&s_huge);
    SUMMA_TEST_ASSERT(summa_stats_online_push_slice(&s_huge, HUGE, 2u) == SUMMA_STATS_OK);
    double sd_huge = 0.0;
    SUMMA_TEST_ASSERT(summa_stats_online_stddev(&s_huge, false, &sd_huge) == SUMMA_STATS_OK);
    assert_near(1e150, sd_huge, 1e138);
}

int main(int argc, char** argv) {
    summa_test_begin("stats", argc, argv);
    SUMMA_TEST_RUN(test_stats_online_and_merge);
    SUMMA_TEST_RUN(test_stats_summary_and_quantiles);
    SUMMA_TEST_RUN(test_stats_correlation_and_regression);
    SUMMA_TEST_RUN(test_stats_transforms);
    SUMMA_TEST_RUN(test_stats_histogram);
    SUMMA_TEST_RUN(test_stats_errors_and_nan);
    SUMMA_TEST_RUN(test_stats_sqrt_subnormal_and_extreme);
    return summa_test_end();
}
