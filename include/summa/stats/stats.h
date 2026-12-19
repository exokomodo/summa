#ifndef SUMMA_STATS_H
#define SUMMA_STATS_H

/*
 * summa/stats/stats.h — zero-dependency descriptive & streaming statistics.
 *
 * Includes:
 *   - Online/streaming 4th-order moment accumulator (Pebay 2008 Welford-Chan)
 *     with alias-safe parallel merge
 *   - Batch descriptive summary, R-7 quantiles, median, MAD, weighted &
 *     trimmed means
 *   - Bivariate covariance, Pearson & Spearman (tie-averaged ranks)
 *     correlation, and OLS linear regression + prediction
 *   - Series transforms: SMA, EMA, z-score, min-max scaling (in-place safe)
 *   - Equal-width histogram builder/free
 *
 * No external dependencies. No <math.h> / -lm required. C23.
 * Define SUMMA_STATS_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum SummaStatsStatus {
    SUMMA_STATS_OK = 0,
    SUMMA_STATS_ERR_INVALID_ARG,
    SUMMA_STATS_ERR_EMPTY,
    SUMMA_STATS_ERR_DEGENERATE,
    SUMMA_STATS_ERR_OUT_OF_MEMORY,
} SummaStatsStatus;

typedef struct SummaStatsOnline {
    uint64_t count;
    double   mean;
    double   m2;
    double   m3;
    double   m4;
    double   min;
    double   max;
    double   sum;
} SummaStatsOnline;

typedef struct SummaStatsSummary {
    size_t count;
    double sum;
    double min;
    double q1;
    double median;
    double q3;
    double max;
    double iqr;
    double mad;
    double mean;
    double variance;     /* sample variance (0.0 when count < 2) */
    double pop_variance; /* population variance */
    double stddev;       /* sample stddev (0.0 when count < 2) */
    double pop_stddev;   /* population stddev */
    double skewness;     /* population g1 (0.0 when count < 2 or degenerate) */
    double kurtosis;     /* excess kurtosis g2 (0.0 when count < 2 or degenerate) */
} SummaStatsSummary;

typedef struct SummaStatsLinearFit {
    double slope;
    double intercept;
    double r;
    double r_squared;
    double residual_stderr; /* sqrt(SSE / (n - 2)) if n > 2 else 0.0 */
} SummaStatsLinearFit;

typedef struct SummaStatsHistogram {
    size_t    bin_count;
    double    min;
    double    max;
    double    bin_width;
    double*   edges;  /* bin_count + 1 */
    uint64_t* counts; /* bin_count */
    uint64_t  total;
} SummaStatsHistogram;

/* ── API ──────────────────────────────────────────────────────────────────── */

const char* summa_stats_status_str(SummaStatsStatus status);

/* Online / streaming accumulator */
void             summa_stats_online_init(SummaStatsOnline* s);
SummaStatsStatus summa_stats_online_push(SummaStatsOnline* s, double x);
SummaStatsStatus summa_stats_online_push_slice(SummaStatsOnline* s, const double* xs, size_t n);
SummaStatsStatus summa_stats_online_merge(SummaStatsOnline* dst, const SummaStatsOnline* src);
uint64_t         summa_stats_online_count(const SummaStatsOnline* s);
SummaStatsStatus summa_stats_online_mean(const SummaStatsOnline* s, double* out);
SummaStatsStatus summa_stats_online_variance(const SummaStatsOnline* s, bool sample, double* out);
SummaStatsStatus summa_stats_online_stddev(const SummaStatsOnline* s, bool sample, double* out);
SummaStatsStatus summa_stats_online_skewness(const SummaStatsOnline* s, double* out);
SummaStatsStatus summa_stats_online_kurtosis(const SummaStatsOnline* s, double* out);

/* Batch descriptive & order statistics */
SummaStatsStatus summa_stats_summarize(const double* xs, size_t n, SummaStatsSummary* out);
SummaStatsStatus summa_stats_quantile(const double* xs, size_t n, double p, double* out);
SummaStatsStatus summa_stats_quantiles(const double* xs, size_t n, const double* ps, size_t p_count, double* out);
SummaStatsStatus summa_stats_median(const double* xs, size_t n, double* out);
SummaStatsStatus summa_stats_mad(const double* xs, size_t n, double* out);
SummaStatsStatus summa_stats_weighted_mean(const double* xs, const double* weights, size_t n, double* out);
SummaStatsStatus summa_stats_trimmed_mean(const double* xs, size_t n, double proportion, double* out);

/* Bivariate statistics & OLS linear regression */
SummaStatsStatus summa_stats_covariance(const double* xs, const double* ys, size_t n, bool sample, double* out);
SummaStatsStatus summa_stats_pearson(const double* xs, const double* ys, size_t n, double* out);
SummaStatsStatus summa_stats_spearman(const double* xs, const double* ys, size_t n, double* out);
SummaStatsStatus summa_stats_linear_regression(const double* xs, const double* ys, size_t n, SummaStatsLinearFit* out);
double           summa_stats_linear_predict(const SummaStatsLinearFit* fit, double x);

/* Series transforms & normalization (all safe when out == xs) */
SummaStatsStatus summa_stats_sma(const double* xs, size_t n, size_t window, double* out);
SummaStatsStatus summa_stats_ema(const double* xs, size_t n, double alpha, double* out);
SummaStatsStatus summa_stats_zscore(const double* xs, size_t n, bool sample, double* out);
SummaStatsStatus summa_stats_minmax_scale(const double* xs, size_t n, double range_min, double range_max, double* out);

/* Equal-width histogram */
SummaStatsStatus summa_stats_histogram_build(const double* xs, size_t n, size_t bin_count, SummaStatsHistogram* out);
void             summa_stats_histogram_free(SummaStatsHistogram* h);

#endif /* SUMMA_STATS_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_STATS_IMPLEMENTATION
#ifndef SUMMA_STATS_IMPLEMENTATION_ONCE
#define SUMMA_STATS_IMPLEMENTATION_ONCE

#include <stdlib.h>
#include <string.h>

/* ── Pure C23 Math Helpers ────────────────────────────────────────────────── */

static bool summa_stats__is_finite(double x) {
    return (x == x) && ((x - x) == 0.0);
}

static double summa_stats__fabs(double x) {
    return x < 0.0 ? -x : x;
}

static double summa_stats__sqrt(double x) {
    if (x <= 0.0) {
        return 0.0;
    }
    if (!summa_stats__is_finite(x)) {
        return x;
    }
    double scale = 1.0;
    if (x < 2.2250738585072014e-308) {
        x *= 18014398509481984.0; /* 2^54 */
        scale = 134217728.0;      /* 2^27 */
    }
    uint64_t bits = 0u;
    memcpy(&bits, &x, sizeof(bits));
    int      exp   = (int)((bits >> 52) & 0x7ffu) - 1023;
    uint64_t gbits = ((uint64_t)((exp / 2) + 1023)) << 52;
    double   g     = 0.0;
    memcpy(&g, &gbits, sizeof(g));
    if (g <= 0.0) {
        g = x;
    }
    for (int i = 0; i < 7; ++i) {
        g = 0.5 * (g + x / g);
    }
    return g / scale;
}

static bool summa_stats__all_finite(const double* xs, size_t n) {
    for (size_t i = 0u; i < n; ++i) {
        if (!summa_stats__is_finite(xs[i])) {
            return false;
        }
    }
    return true;
}

static int summa_stats__cmp_double(const void* a, const void* b) {
    double da = *(const double*)a;
    double db = *(const double*)b;
    if (da < db) {
        return -1;
    }
    if (da > db) {
        return 1;
    }
    return 0;
}

typedef struct SummaStats__RankItem {
    double val;
    size_t idx;
} SummaStats__RankItem;

static int summa_stats__cmp_rank_item(const void* a, const void* b) {
    const SummaStats__RankItem* ra = (const SummaStats__RankItem*)a;
    const SummaStats__RankItem* rb = (const SummaStats__RankItem*)b;
    if (ra->val < rb->val) {
        return -1;
    }
    if (ra->val > rb->val) {
        return 1;
    }
    if (ra->idx < rb->idx) {
        return -1;
    }
    if (ra->idx > rb->idx) {
        return 1;
    }
    return 0;
}

static double summa_stats__quantile_sorted(const double* sorted, size_t n, double p) {
    if (n == 1u || p <= 0.0) {
        return sorted[0];
    }
    if (p >= 1.0) {
        return sorted[n - 1u];
    }
    double h    = p * (double)(n - 1u);
    size_t lo   = (size_t)h;
    double frac = h - (double)lo;
    if (lo + 1u >= n) {
        return sorted[n - 1u];
    }
    return sorted[lo] + frac * (sorted[lo + 1u] - sorted[lo]);
}

static double summa_stats__clamp(double x, double lo, double hi) {
    if (x < lo) {
        return lo;
    }
    if (x > hi) {
        return hi;
    }
    return x;
}

static SummaStatsStatus summa_stats__compute_ranks(const double* xs, size_t n, double* out_ranks) {
    SummaStats__RankItem* items = (SummaStats__RankItem*)malloc(n * sizeof(SummaStats__RankItem));
    if (!items) {
        return SUMMA_STATS_ERR_OUT_OF_MEMORY;
    }
    for (size_t i = 0u; i < n; ++i) {
        items[i].val = xs[i];
        items[i].idx = i;
    }
    qsort(items, n, sizeof(SummaStats__RankItem), summa_stats__cmp_rank_item);

    size_t i = 0u;
    while (i < n) {
        size_t j = i + 1u;
        while (j < n && items[j].val == items[i].val) {
            ++j;
        }
        double avg_rank = 0.5 * (double)(i + j - 1u) + 1.0;
        for (size_t k = i; k < j; ++k) {
            out_ranks[items[k].idx] = avg_rank;
        }
        i = j;
    }
    free(items);
    return SUMMA_STATS_OK;
}

/* ── Status ───────────────────────────────────────────────────────────────── */

const char* summa_stats_status_str(SummaStatsStatus status) {
    switch (status) {
    case SUMMA_STATS_OK:
        return "ok";
    case SUMMA_STATS_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_STATS_ERR_EMPTY:
        return "empty input";
    case SUMMA_STATS_ERR_DEGENERATE:
        return "degenerate input (zero variance or weight)";
    case SUMMA_STATS_ERR_OUT_OF_MEMORY:
        return "out of memory";
    }
    return "unknown error";
}

/* ── Online / Streaming Accumulator ───────────────────────────────────────── */

void summa_stats_online_init(SummaStatsOnline* s) {
    if (!s) {
        return;
    }
    memset(s, 0, sizeof(*s));
}

SummaStatsStatus summa_stats_online_push(SummaStatsOnline* s, double x) {
    if (!s || !summa_stats__is_finite(x)) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    uint64_t n1       = s->count;
    uint64_t n        = n1 + 1u;
    double   delta    = x - s->mean;
    double   delta_n  = delta / (double)n;
    double   delta_n2 = delta_n * delta_n;
    double   term1    = delta * delta_n * (double)n1;

    s->mean += delta_n;
    s->m4 += term1 * delta_n2 * ((double)n * (double)n - 3.0 * (double)n + 3.0) + 6.0 * delta_n2 * s->m2 -
             4.0 * delta_n * s->m3;
    s->m3 += term1 * delta_n * ((double)n - 2.0) - 3.0 * delta_n * s->m2;
    s->m2 += term1;
    s->sum += x;

    if (n1 == 0u) {
        s->min = x;
        s->max = x;
    } else {
        if (x < s->min) {
            s->min = x;
        }
        if (x > s->max) {
            s->max = x;
        }
    }
    s->count = n;
    return SUMMA_STATS_OK;
}

SummaStatsStatus summa_stats_online_push_slice(SummaStatsOnline* s, const double* xs, size_t n) {
    if (!s || (n > 0u && !xs)) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (!summa_stats__all_finite(xs, n)) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    for (size_t i = 0u; i < n; ++i) {
        SummaStatsStatus st = summa_stats_online_push(s, xs[i]);
        if (st != SUMMA_STATS_OK) {
            return st;
        }
    }
    return SUMMA_STATS_OK;
}

SummaStatsStatus summa_stats_online_merge(SummaStatsOnline* dst, const SummaStatsOnline* src) {
    if (!dst || !src) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    SummaStatsOnline a = *dst;
    SummaStatsOnline b = *src;
    if (b.count == 0u) {
        return SUMMA_STATS_OK;
    }
    if (a.count == 0u) {
        *dst = b;
        return SUMMA_STATS_OK;
    }
    uint64_t n   = a.count + b.count;
    double   dna = (double)a.count;
    double   dnb = (double)b.count;
    double   dn  = (double)n;
    double   d   = b.mean - a.mean;
    double   d2  = d * d;
    double   d3  = d2 * d;
    double   d4  = d2 * d2;

    dst->count = n;
    dst->sum   = a.sum + b.sum;
    dst->min   = a.min < b.min ? a.min : b.min;
    dst->max   = a.max > b.max ? a.max : b.max;
    dst->mean  = a.mean + d * (dnb / dn);
    dst->m2    = a.m2 + b.m2 + d2 * (dna * dnb / dn);
    dst->m3    = a.m3 + b.m3 + d3 * (dna * dnb * (dna - dnb) / (dn * dn)) + 3.0 * d * (dna * b.m2 - dnb * a.m2) / dn;
    dst->m4 = a.m4 + b.m4 + d4 * (dna * dnb * (dna * dna - dna * dnb + dnb * dnb) / (dn * dn * dn)) +
              6.0 * d2 * (dna * dna * b.m2 + dnb * dnb * a.m2) / (dn * dn) + 4.0 * d * (dna * b.m3 - dnb * a.m3) / dn;
    return SUMMA_STATS_OK;
}

uint64_t summa_stats_online_count(const SummaStatsOnline* s) {
    return s ? s->count : 0u;
}

SummaStatsStatus summa_stats_online_mean(const SummaStatsOnline* s, double* out) {
    if (!s || !out) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (s->count == 0u) {
        return SUMMA_STATS_ERR_EMPTY;
    }
    *out = s->mean;
    return SUMMA_STATS_OK;
}

SummaStatsStatus summa_stats_online_variance(const SummaStatsOnline* s, bool sample, double* out) {
    if (!s || !out) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (s->count == 0u || (sample && s->count < 2u)) {
        return SUMMA_STATS_ERR_EMPTY;
    }
    double denom = sample ? (double)(s->count - 1u) : (double)s->count;
    double var   = s->m2 / denom;
    *out         = (var <= 0.0) ? 0.0 : var;
    return SUMMA_STATS_OK;
}

SummaStatsStatus summa_stats_online_stddev(const SummaStatsOnline* s, bool sample, double* out) {
    if (!s || !out) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    double           var = 0.0;
    SummaStatsStatus st  = summa_stats_online_variance(s, sample, &var);
    if (st != SUMMA_STATS_OK) {
        return st;
    }
    *out = summa_stats__sqrt(var);
    return SUMMA_STATS_OK;
}

SummaStatsStatus summa_stats_online_skewness(const SummaStatsOnline* s, double* out) {
    if (!s || !out) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (s->count < 2u) {
        return SUMMA_STATS_ERR_EMPTY;
    }
    if (s->m2 <= 0.0) {
        return SUMMA_STATS_ERR_DEGENERATE;
    }
    double dn   = (double)s->count;
    double m2_n = s->m2 / dn;
    double m3_n = s->m3 / dn;
    *out        = m3_n / (m2_n * summa_stats__sqrt(m2_n));
    return SUMMA_STATS_OK;
}

SummaStatsStatus summa_stats_online_kurtosis(const SummaStatsOnline* s, double* out) {
    if (!s || !out) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (s->count < 2u) {
        return SUMMA_STATS_ERR_EMPTY;
    }
    if (s->m2 <= 0.0) {
        return SUMMA_STATS_ERR_DEGENERATE;
    }
    double dn   = (double)s->count;
    double m2_n = s->m2 / dn;
    double m4_n = s->m4 / dn;
    *out        = (m4_n / (m2_n * m2_n)) - 3.0;
    return SUMMA_STATS_OK;
}

/* ── Batch Descriptive & Order Statistics ─────────────────────────────────── */

SummaStatsStatus summa_stats_summarize(const double* xs, size_t n, SummaStatsSummary* out) {
    if (!xs || !out) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (n == 0u) {
        return SUMMA_STATS_ERR_EMPTY;
    }
    if (!summa_stats__all_finite(xs, n)) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }

    double* sorted = (double*)malloc(n * sizeof(double));
    double* devs   = (double*)malloc(n * sizeof(double));
    if (!sorted || !devs) {
        free(sorted);
        free(devs);
        return SUMMA_STATS_ERR_OUT_OF_MEMORY;
    }
    memcpy(sorted, xs, n * sizeof(double));
    qsort(sorted, n, sizeof(double), summa_stats__cmp_double);

    SummaStatsOnline online;
    summa_stats_online_init(&online);
    for (size_t i = 0u; i < n; ++i) {
        (void)summa_stats_online_push(&online, xs[i]);
    }

    SummaStatsSummary res;
    memset(&res, 0, sizeof(res));
    res.count  = n;
    res.sum    = online.sum;
    res.min    = sorted[0];
    res.q1     = summa_stats__quantile_sorted(sorted, n, 0.25);
    res.median = summa_stats__quantile_sorted(sorted, n, 0.50);
    res.q3     = summa_stats__quantile_sorted(sorted, n, 0.75);
    res.max    = sorted[n - 1u];
    res.iqr    = res.q3 - res.q1;
    res.mean   = online.mean;

    for (size_t i = 0u; i < n; ++i) {
        devs[i] = summa_stats__fabs(sorted[i] - res.median);
    }
    qsort(devs, n, sizeof(double), summa_stats__cmp_double);
    res.mad = summa_stats__quantile_sorted(devs, n, 0.50);

    free(sorted);
    free(devs);

    (void)summa_stats_online_variance(&online, false, &res.pop_variance);
    res.pop_stddev = summa_stats__sqrt(res.pop_variance);
    if (n >= 2u) {
        (void)summa_stats_online_variance(&online, true, &res.variance);
        res.stddev = summa_stats__sqrt(res.variance);
        if (online.m2 > 0.0) {
            (void)summa_stats_online_skewness(&online, &res.skewness);
            (void)summa_stats_online_kurtosis(&online, &res.kurtosis);
        }
    }

    *out = res;
    return SUMMA_STATS_OK;
}

SummaStatsStatus summa_stats_quantile(const double* xs, size_t n, double p, double* out) {
    if (!xs || !out || !summa_stats__is_finite(p) || p < 0.0 || p > 1.0) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (n == 0u) {
        return SUMMA_STATS_ERR_EMPTY;
    }
    return summa_stats_quantiles(xs, n, &p, 1u, out);
}

SummaStatsStatus summa_stats_quantiles(const double* xs, size_t n, const double* ps, size_t p_count, double* out) {
    if (!xs || (p_count > 0u && (!ps || !out))) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (n == 0u) {
        return SUMMA_STATS_ERR_EMPTY;
    }
    if (!summa_stats__all_finite(xs, n)) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    for (size_t i = 0u; i < p_count; ++i) {
        if (!summa_stats__is_finite(ps[i]) || ps[i] < 0.0 || ps[i] > 1.0) {
            return SUMMA_STATS_ERR_INVALID_ARG;
        }
    }
    if (p_count == 0u) {
        return SUMMA_STATS_OK;
    }

    double* sorted = (double*)malloc(n * sizeof(double));
    if (!sorted) {
        return SUMMA_STATS_ERR_OUT_OF_MEMORY;
    }
    memcpy(sorted, xs, n * sizeof(double));
    qsort(sorted, n, sizeof(double), summa_stats__cmp_double);
    for (size_t i = 0u; i < p_count; ++i) {
        out[i] = summa_stats__quantile_sorted(sorted, n, ps[i]);
    }
    free(sorted);
    return SUMMA_STATS_OK;
}

SummaStatsStatus summa_stats_median(const double* xs, size_t n, double* out) {
    return summa_stats_quantile(xs, n, 0.5, out);
}

SummaStatsStatus summa_stats_mad(const double* xs, size_t n, double* out) {
    if (!xs || !out) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (n == 0u) {
        return SUMMA_STATS_ERR_EMPTY;
    }
    if (!summa_stats__all_finite(xs, n)) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    double* buf = (double*)malloc(n * sizeof(double));
    if (!buf) {
        return SUMMA_STATS_ERR_OUT_OF_MEMORY;
    }
    memcpy(buf, xs, n * sizeof(double));
    qsort(buf, n, sizeof(double), summa_stats__cmp_double);
    double med = summa_stats__quantile_sorted(buf, n, 0.5);
    for (size_t i = 0u; i < n; ++i) {
        buf[i] = summa_stats__fabs(buf[i] - med);
    }
    qsort(buf, n, sizeof(double), summa_stats__cmp_double);
    *out = summa_stats__quantile_sorted(buf, n, 0.5);
    free(buf);
    return SUMMA_STATS_OK;
}

SummaStatsStatus summa_stats_weighted_mean(const double* xs, const double* weights, size_t n, double* out) {
    if (!xs || !weights || !out) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (n == 0u) {
        return SUMMA_STATS_ERR_EMPTY;
    }
    double sum_w  = 0.0;
    double sum_wx = 0.0;
    for (size_t i = 0u; i < n; ++i) {
        if (!summa_stats__is_finite(xs[i]) || !summa_stats__is_finite(weights[i]) || weights[i] < 0.0) {
            return SUMMA_STATS_ERR_INVALID_ARG;
        }
        sum_w += weights[i];
        sum_wx += weights[i] * xs[i];
    }
    if (sum_w <= 0.0) {
        return SUMMA_STATS_ERR_DEGENERATE;
    }
    *out = sum_wx / sum_w;
    return SUMMA_STATS_OK;
}

SummaStatsStatus summa_stats_trimmed_mean(const double* xs, size_t n, double proportion, double* out) {
    if (!xs || !out || !summa_stats__is_finite(proportion) || proportion < 0.0 || proportion >= 0.5) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (n == 0u) {
        return SUMMA_STATS_ERR_EMPTY;
    }
    if (!summa_stats__all_finite(xs, n)) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    double* sorted = (double*)malloc(n * sizeof(double));
    if (!sorted) {
        return SUMMA_STATS_ERR_OUT_OF_MEMORY;
    }
    memcpy(sorted, xs, n * sizeof(double));
    qsort(sorted, n, sizeof(double), summa_stats__cmp_double);
    size_t k = (size_t)(proportion * (double)n);
    if (2u * k >= n) {
        k = (n - 1u) / 2u;
    }
    size_t start = k;
    size_t end   = n - k;
    double sum   = 0.0;
    for (size_t i = start; i < end; ++i) {
        sum += sorted[i];
    }
    free(sorted);
    *out = sum / (double)(end - start);
    return SUMMA_STATS_OK;
}

/* ── Bivariate Statistics & OLS Linear Regression ─────────────────────────── */

SummaStatsStatus summa_stats_covariance(const double* xs, const double* ys, size_t n, bool sample, double* out) {
    if (!xs || !ys || !out) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (n == 0u || (sample && n < 2u)) {
        return SUMMA_STATS_ERR_EMPTY;
    }
    if (!summa_stats__all_finite(xs, n) || !summa_stats__all_finite(ys, n)) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    double sx = 0.0;
    double sy = 0.0;
    for (size_t i = 0u; i < n; ++i) {
        sx += xs[i];
        sy += ys[i];
    }
    double mx  = sx / (double)n;
    double my  = sy / (double)n;
    double sxy = 0.0;
    for (size_t i = 0u; i < n; ++i) {
        sxy += (xs[i] - mx) * (ys[i] - my);
    }
    double denom = sample ? (double)(n - 1u) : (double)n;
    *out         = sxy / denom;
    return SUMMA_STATS_OK;
}

SummaStatsStatus summa_stats_pearson(const double* xs, const double* ys, size_t n, double* out) {
    if (!xs || !ys || !out) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (n < 2u) {
        return SUMMA_STATS_ERR_EMPTY;
    }
    if (!summa_stats__all_finite(xs, n) || !summa_stats__all_finite(ys, n)) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    double sx = 0.0;
    double sy = 0.0;
    for (size_t i = 0u; i < n; ++i) {
        sx += xs[i];
        sy += ys[i];
    }
    double mx  = sx / (double)n;
    double my  = sy / (double)n;
    double sxx = 0.0;
    double syy = 0.0;
    double sxy = 0.0;
    for (size_t i = 0u; i < n; ++i) {
        double dx = xs[i] - mx;
        double dy = ys[i] - my;
        sxx += dx * dx;
        syy += dy * dy;
        sxy += dx * dy;
    }
    if (sxx <= 0.0 || syy <= 0.0) {
        return SUMMA_STATS_ERR_DEGENERATE;
    }
    double denom = summa_stats__sqrt(sxx * syy);
    if (denom <= 0.0) {
        return SUMMA_STATS_ERR_DEGENERATE;
    }
    *out = summa_stats__clamp(sxy / denom, -1.0, 1.0);
    return SUMMA_STATS_OK;
}

SummaStatsStatus summa_stats_spearman(const double* xs, const double* ys, size_t n, double* out) {
    if (!xs || !ys || !out) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (n < 2u) {
        return SUMMA_STATS_ERR_EMPTY;
    }
    if (!summa_stats__all_finite(xs, n) || !summa_stats__all_finite(ys, n)) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    double* rx = (double*)malloc(n * sizeof(double));
    double* ry = (double*)malloc(n * sizeof(double));
    if (!rx || !ry) {
        free(rx);
        free(ry);
        return SUMMA_STATS_ERR_OUT_OF_MEMORY;
    }
    SummaStatsStatus st = summa_stats__compute_ranks(xs, n, rx);
    if (st == SUMMA_STATS_OK) {
        st = summa_stats__compute_ranks(ys, n, ry);
    }
    if (st == SUMMA_STATS_OK) {
        st = summa_stats_pearson(rx, ry, n, out);
    }
    free(rx);
    free(ry);
    return st;
}

SummaStatsStatus
summa_stats_linear_regression(const double* xs, const double* ys, size_t n, SummaStatsLinearFit* out) {
    if (!xs || !ys || !out) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (n < 2u) {
        return SUMMA_STATS_ERR_EMPTY;
    }
    if (!summa_stats__all_finite(xs, n) || !summa_stats__all_finite(ys, n)) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    double sx = 0.0;
    double sy = 0.0;
    for (size_t i = 0u; i < n; ++i) {
        sx += xs[i];
        sy += ys[i];
    }
    double mx  = sx / (double)n;
    double my  = sy / (double)n;
    double sxx = 0.0;
    double syy = 0.0;
    double sxy = 0.0;
    for (size_t i = 0u; i < n; ++i) {
        double dx = xs[i] - mx;
        double dy = ys[i] - my;
        sxx += dx * dx;
        syy += dy * dy;
        sxy += dx * dy;
    }
    if (sxx <= 0.0) {
        return SUMMA_STATS_ERR_DEGENERATE;
    }
    SummaStatsLinearFit fit;
    memset(&fit, 0, sizeof(fit));
    fit.slope     = sxy / sxx;
    fit.intercept = my - fit.slope * mx;

    if (syy <= 0.0) {
        fit.r               = 0.0;
        fit.r_squared       = 1.0;
        fit.residual_stderr = 0.0;
    } else {
        double sse = 0.0;
        for (size_t i = 0u; i < n; ++i) {
            double resid = ys[i] - (fit.intercept + fit.slope * xs[i]);
            sse += resid * resid;
        }
        double denom        = summa_stats__sqrt(sxx * syy);
        fit.r               = denom > 0.0 ? summa_stats__clamp(sxy / denom, -1.0, 1.0) : 0.0;
        fit.r_squared       = fit.r * fit.r;
        fit.residual_stderr = (n > 2u) ? summa_stats__sqrt(sse / (double)(n - 2u)) : 0.0;
    }

    *out = fit;
    return SUMMA_STATS_OK;
}

double summa_stats_linear_predict(const SummaStatsLinearFit* fit, double x) {
    if (!fit) {
        return 0.0;
    }
    return fit->intercept + fit->slope * x;
}

/* ── Series Transforms & Normalization ────────────────────────────────────── */

SummaStatsStatus summa_stats_sma(const double* xs, size_t n, size_t window, double* out) {
    if (!xs || !out || window == 0u || window > n) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (n == 0u) {
        return SUMMA_STATS_ERR_EMPTY;
    }
    if (!summa_stats__all_finite(xs, n)) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    size_t out_n = n - window + 1u;
    double dw    = (double)window;
    double sum   = 0.0;
    for (size_t i = 0u; i < window; ++i) {
        sum += xs[i];
    }
    for (size_t i = 0u; i < out_n; ++i) {
        double leaving = xs[i];
        out[i]         = sum / dw;
        if (i + 1u < out_n) {
            if (((i + 1u) & 255u) == 0u) {
                /* Recompute from strictly unread suffix so out == xs stays safe. */
                sum = 0.0;
                for (size_t k = 0u; k < window; ++k) {
                    sum += xs[i + 1u + k];
                }
            } else {
                sum = sum - leaving + xs[i + window];
            }
        }
    }
    return SUMMA_STATS_OK;
}

SummaStatsStatus summa_stats_ema(const double* xs, size_t n, double alpha, double* out) {
    if (!xs || !out || !summa_stats__is_finite(alpha) || alpha <= 0.0 || alpha > 1.0) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (n == 0u) {
        return SUMMA_STATS_ERR_EMPTY;
    }
    if (!summa_stats__all_finite(xs, n)) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    double one_minus = 1.0 - alpha;
    double cur       = xs[0];
    out[0]           = cur;
    for (size_t i = 1u; i < n; ++i) {
        cur    = alpha * xs[i] + one_minus * cur;
        out[i] = cur;
    }
    return SUMMA_STATS_OK;
}

SummaStatsStatus summa_stats_zscore(const double* xs, size_t n, bool sample, double* out) {
    if (!xs || !out) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (n == 0u || (sample && n < 2u)) {
        return SUMMA_STATS_ERR_EMPTY;
    }
    SummaStatsOnline online;
    summa_stats_online_init(&online);
    SummaStatsStatus st = summa_stats_online_push_slice(&online, xs, n);
    if (st != SUMMA_STATS_OK) {
        return st;
    }
    double sd = 0.0;
    st        = summa_stats_online_stddev(&online, sample, &sd);
    if (st != SUMMA_STATS_OK) {
        return st;
    }
    if (sd <= 0.0) {
        return SUMMA_STATS_ERR_DEGENERATE;
    }
    double mean = online.mean;
    for (size_t i = 0u; i < n; ++i) {
        out[i] = (xs[i] - mean) / sd;
    }
    return SUMMA_STATS_OK;
}

SummaStatsStatus
summa_stats_minmax_scale(const double* xs, size_t n, double range_min, double range_max, double* out) {
    if (!xs || !out || !summa_stats__is_finite(range_min) || !summa_stats__is_finite(range_max) ||
        range_min >= range_max) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (n == 0u) {
        return SUMMA_STATS_ERR_EMPTY;
    }
    if (!summa_stats__all_finite(xs, n)) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    double lo = xs[0];
    double hi = xs[0];
    for (size_t i = 1u; i < n; ++i) {
        if (xs[i] < lo) {
            lo = xs[i];
        }
        if (xs[i] > hi) {
            hi = xs[i];
        }
    }
    double span = hi - lo;
    if (span <= 0.0) {
        return SUMMA_STATS_ERR_DEGENERATE;
    }
    double out_span = range_max - range_min;
    for (size_t i = 0u; i < n; ++i) {
        out[i] = range_min + ((xs[i] - lo) / span) * out_span;
    }
    return SUMMA_STATS_OK;
}

/* ── Equal-Width Histogram ────────────────────────────────────────────────── */

SummaStatsStatus summa_stats_histogram_build(const double* xs, size_t n, size_t bin_count, SummaStatsHistogram* out) {
    if (!out) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    if (!xs || bin_count == 0u) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (n == 0u) {
        return SUMMA_STATS_ERR_EMPTY;
    }
    if (!summa_stats__all_finite(xs, n)) {
        return SUMMA_STATS_ERR_INVALID_ARG;
    }
    if (bin_count == SIZE_MAX) {
        return SUMMA_STATS_ERR_OUT_OF_MEMORY;
    }

    double min_v = xs[0];
    double max_v = xs[0];
    for (size_t i = 1u; i < n; ++i) {
        if (xs[i] < min_v) {
            min_v = xs[i];
        }
        if (xs[i] > max_v) {
            max_v = xs[i];
        }
    }

    double*   edges  = (double*)malloc((bin_count + 1u) * sizeof(double));
    uint64_t* counts = (uint64_t*)calloc(bin_count, sizeof(uint64_t));
    if (!edges || !counts) {
        free(edges);
        free(counts);
        return SUMMA_STATS_ERR_OUT_OF_MEMORY;
    }

    double lo = min_v;
    double hi = max_v;
    if (min_v == max_v) {
        lo = min_v - 0.5;
        hi = max_v + 0.5;
    }
    double width = (hi - lo) / (double)bin_count;
    for (size_t i = 0u; i < bin_count; ++i) {
        edges[i] = lo + (double)i * width;
    }
    edges[bin_count] = hi;

    for (size_t i = 0u; i < n; ++i) {
        double pos = (xs[i] - lo) / width;
        size_t b   = (pos <= 0.0) ? 0u : (size_t)pos;
        if (b >= bin_count) {
            b = bin_count - 1u;
        }
        counts[b] += 1u;
    }

    out->bin_count = bin_count;
    out->min       = lo;
    out->max       = hi;
    out->bin_width = width;
    out->edges     = edges;
    out->counts    = counts;
    out->total     = (uint64_t)n;
    return SUMMA_STATS_OK;
}

void summa_stats_histogram_free(SummaStatsHistogram* h) {
    if (!h) {
        return;
    }
    free(h->edges);
    free(h->counts);
    memset(h, 0, sizeof(*h));
}

#endif /* SUMMA_STATS_IMPLEMENTATION_ONCE */
#endif /* SUMMA_STATS_IMPLEMENTATION */
