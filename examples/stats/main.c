#define SUMMA_STATS_IMPLEMENTATION
#include <summa/stats/stats.h>

#include <stdio.h>

int main(void) {
    static const double LATENCIES[] = {11.2, 12.5, 13.0, 14.1, 14.8, 15.2, 16.0, 17.4, 21.0, 29.5};
    const size_t        n           = sizeof(LATENCIES) / sizeof(LATENCIES[0]);

    /* Parallel online merge across two shards */
    SummaStatsOnline a, b;
    summa_stats_online_init(&a);
    summa_stats_online_init(&b);
    summa_stats_online_push_slice(&a, LATENCIES, n / 2u);
    summa_stats_online_push_slice(&b, LATENCIES + n / 2u, n - n / 2u);
    summa_stats_online_merge(&a, &b);

    double online_mean = 0.0, online_sd = 0.0;
    summa_stats_online_mean(&a, &online_mean);
    summa_stats_online_stddev(&a, true, &online_sd);
    printf("online: n=%llu mean=%.3f stddev=%.3f\n",
           (unsigned long long)summa_stats_online_count(&a),
           online_mean,
           online_sd);

    /* Batch summary */
    SummaStatsSummary sum;
    if (summa_stats_summarize(LATENCIES, n, &sum) == SUMMA_STATS_OK) {
        printf("summary: min=%.2f q1=%.2f med=%.2f q3=%.2f max=%.2f mad=%.2f skew=%.3f kurt=%.3f\n",
               sum.min,
               sum.q1,
               sum.median,
               sum.q3,
               sum.max,
               sum.mad,
               sum.skewness,
               sum.kurtosis);
    }

    /* OLS linear trend */
    static const double LOAD[] = {1.0, 2.0, 3.0, 4.0, 5.0};
    static const double MS[]   = {10.2, 12.1, 14.3, 16.0, 18.4};
    SummaStatsLinearFit fit;
    if (summa_stats_linear_regression(LOAD, MS, 5u, &fit) == SUMMA_STATS_OK) {
        printf("fit: y = %.3fx + %.3f (r2=%.4f), predict(8)=%.2f ms\n",
               fit.slope,
               fit.intercept,
               fit.r_squared,
               summa_stats_linear_predict(&fit, 8.0));
    }

    /* Histogram */
    SummaStatsHistogram hist;
    if (summa_stats_histogram_build(LATENCIES, n, 4u, &hist) == SUMMA_STATS_OK) {
        printf("histogram (%llu total):\n", (unsigned long long)hist.total);
        for (size_t i = 0u; i < hist.bin_count; ++i) {
            printf("  [%.2f, %.2f] %llu\n", hist.edges[i], hist.edges[i + 1u], (unsigned long long)hist.counts[i]);
        }
        summa_stats_histogram_free(&hist);
    }
    return 0;
}
