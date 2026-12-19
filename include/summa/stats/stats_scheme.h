#ifndef SUMMA_STATS_SCHEME_H
#define SUMMA_STATS_SCHEME_H

/*
 * summa/stats/stats_scheme.h — (summa stats) pure functional R7RS Scheme bindings.
 *
 * Exposes:
 *   stats-summary, stats-mean, stats-variance, stats-stddev, stats-median,
 *   stats-quantile, stats-mad, stats-weighted-mean, stats-trimmed-mean,
 *   stats-covariance, stats-pearson, stats-spearman, stats-linear-regression,
 *   stats-sma, stats-ema, stats-zscore, stats-histogram
 *
 * Zero external dependencies. C23.
 * Define SUMMA_STATS_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_STATS_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/stats/stats.h>

bool summa_stats_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_STATS_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_STATS_SCHEME_IMPLEMENTATION
#ifndef SUMMA_STATS_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_STATS_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool summa_stats_scm__is_sym(const SummaSchemeValue* v, const char* name) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, name) == 0;
}

static SummaSchemeError summa_stats_scm__err(const char* fn, SummaStatsStatus st) {
    char msg[256];
    snprintf(msg, sizeof(msg), "%.80s - %.128s", fn, summa_stats_status_str(st));
    return summa_make_error(msg);
}

static void summa_stats_scm__push_kv(SummaSchemeValue* alist, const char* key, SummaSchemeValue val) {
    *alist = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol(key), val), *alist);
}

static bool summa_stats_scm__extract_double(const SummaSchemeValue* v, double* out) {
    if (!v || !out) {
        return false;
    }
    if (v->type == SummaSchemeFloatingType) {
        *out = v->value.floating.value;
        return true;
    }
    if (v->type == SummaSchemeIntegerType) {
        *out = (double)v->value.integer.value;
        return true;
    }
    return false;
}

static bool summa_stats_scm__parse_sample_mode(const SummaSchemeValue* v, bool* out_sample) {
    if (summa_stats_scm__is_sym(v, "sample")) {
        *out_sample = true;
        return true;
    }
    if (summa_stats_scm__is_sym(v, "population")) {
        *out_sample = false;
        return true;
    }
    return false;
}

static SummaSchemeError
summa_stats_scm__extract_doubles(const char* fn, const SummaSchemeValue* list, double** out_arr, size_t* out_n) {
    *out_arr = nullptr;
    *out_n   = 0u;
    if (!list) {
        return summa_make_error(fn);
    }
    size_t           n   = 0u;
    SummaSchemeValue cur = *list;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        double tmp = 0.0;
        if (!summa_stats_scm__extract_double(&cur.value.pair->car, &tmp)) {
            char msg[256];
            snprintf(msg, sizeof(msg), "%.80s - expected list of numbers", fn);
            return summa_make_error(msg);
        }
        ++n;
        cur = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        char msg[256];
        snprintf(msg, sizeof(msg), "%.80s - expected proper list", fn);
        return summa_make_error(msg);
    }
    if (n == 0u) {
        return summa_success();
    }
    double* arr = (double*)malloc(n * sizeof(double));
    if (!arr) {
        return summa_stats_scm__err(fn, SUMMA_STATS_ERR_OUT_OF_MEMORY);
    }
    cur = *list;
    for (size_t i = 0u; i < n; ++i) {
        (void)summa_stats_scm__extract_double(&cur.value.pair->car, &arr[i]);
        cur = cur.value.pair->cdr;
    }
    *out_arr = arr;
    *out_n   = n;
    return summa_success();
}

static SummaSchemeValue summa_stats_scm__make_double_list(const double* arr, size_t n) {
    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t i = n; i > 0u; --i) {
        list = summa_scheme_pair_make(summa_make_scheme_floating(arr[i - 1u]), list);
    }
    return list;
}

static SummaSchemeError summa_stats_scm_summary([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("stats-summary - expects (xs)");
    }
    double*          xs  = nullptr;
    size_t           n   = 0u;
    SummaSchemeError err = summa_stats_scm__extract_doubles("stats-summary", &args->value[0], &xs, &n);
    if (err.had) {
        return err;
    }
    SummaStatsSummary s;
    SummaStatsStatus  st = xs ? summa_stats_summarize(xs, n, &s) : SUMMA_STATS_ERR_EMPTY;
    free(xs);
    if (st != SUMMA_STATS_OK) {
        return summa_stats_scm__err("stats-summary", st);
    }
    SummaSchemeValue alist = summa_make_scheme_null();
    summa_stats_scm__push_kv(&alist, "kurtosis", summa_make_scheme_floating(s.kurtosis));
    summa_stats_scm__push_kv(&alist, "skewness", summa_make_scheme_floating(s.skewness));
    summa_stats_scm__push_kv(&alist, "pop-stddev", summa_make_scheme_floating(s.pop_stddev));
    summa_stats_scm__push_kv(&alist, "stddev", summa_make_scheme_floating(s.stddev));
    summa_stats_scm__push_kv(&alist, "pop-variance", summa_make_scheme_floating(s.pop_variance));
    summa_stats_scm__push_kv(&alist, "variance", summa_make_scheme_floating(s.variance));
    summa_stats_scm__push_kv(&alist, "mean", summa_make_scheme_floating(s.mean));
    summa_stats_scm__push_kv(&alist, "mad", summa_make_scheme_floating(s.mad));
    summa_stats_scm__push_kv(&alist, "iqr", summa_make_scheme_floating(s.iqr));
    summa_stats_scm__push_kv(&alist, "max", summa_make_scheme_floating(s.max));
    summa_stats_scm__push_kv(&alist, "q3", summa_make_scheme_floating(s.q3));
    summa_stats_scm__push_kv(&alist, "median", summa_make_scheme_floating(s.median));
    summa_stats_scm__push_kv(&alist, "q1", summa_make_scheme_floating(s.q1));
    summa_stats_scm__push_kv(&alist, "min", summa_make_scheme_floating(s.min));
    summa_stats_scm__push_kv(&alist, "sum", summa_make_scheme_floating(s.sum));
    summa_stats_scm__push_kv(&alist, "count", summa_make_scheme_integer((int64_t)s.count));
    *out = alist;
    return summa_success();
}

static SummaSchemeError summa_stats_scm_mean([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("stats-mean - expects (xs)");
    }
    double*          xs  = nullptr;
    size_t           n   = 0u;
    SummaSchemeError err = summa_stats_scm__extract_doubles("stats-mean", &args->value[0], &xs, &n);
    if (err.had) {
        return err;
    }
    SummaStatsOnline online;
    summa_stats_online_init(&online);
    SummaStatsStatus st = summa_stats_online_push_slice(&online, xs, n);
    free(xs);
    double val = 0.0;
    if (st == SUMMA_STATS_OK) {
        st = summa_stats_online_mean(&online, &val);
    }
    if (st != SUMMA_STATS_OK) {
        return summa_stats_scm__err("stats-mean", st);
    }
    *out = summa_make_scheme_floating(val);
    return summa_success();
}

static SummaSchemeError
summa_stats_scm_variance_or_stddev(const char* fn, bool want_stddev, const SummaList args, SummaSchemeValue* out) {
    if (!args || (args->length != 1u && args->length != 2u)) {
        char msg[160];
        snprintf(msg, sizeof(msg), "%.80s - expects (xs [sample|population])", fn);
        return summa_make_error(msg);
    }
    bool sample = true;
    if (args->length == 2u && !summa_stats_scm__parse_sample_mode(&args->value[1], &sample)) {
        char msg[160];
        snprintf(msg, sizeof(msg), "%.80s - mode must be 'sample or 'population", fn);
        return summa_make_error(msg);
    }
    double*          xs  = nullptr;
    size_t           n   = 0u;
    SummaSchemeError err = summa_stats_scm__extract_doubles(fn, &args->value[0], &xs, &n);
    if (err.had) {
        return err;
    }
    SummaStatsOnline online;
    summa_stats_online_init(&online);
    SummaStatsStatus st = summa_stats_online_push_slice(&online, xs, n);
    free(xs);
    double val = 0.0;
    if (st == SUMMA_STATS_OK) {
        st = want_stddev ? summa_stats_online_stddev(&online, sample, &val)
                         : summa_stats_online_variance(&online, sample, &val);
    }
    if (st != SUMMA_STATS_OK) {
        return summa_stats_scm__err(fn, st);
    }
    *out = summa_make_scheme_floating(val);
    return summa_success();
}

static SummaSchemeError summa_stats_scm_variance([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    return summa_stats_scm_variance_or_stddev("stats-variance", false, args, out);
}

static SummaSchemeError summa_stats_scm_stddev([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    return summa_stats_scm_variance_or_stddev("stats-stddev", true, args, out);
}

static SummaSchemeError summa_stats_scm_median([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("stats-median - expects (xs)");
    }
    double*          xs  = nullptr;
    size_t           n   = 0u;
    SummaSchemeError err = summa_stats_scm__extract_doubles("stats-median", &args->value[0], &xs, &n);
    if (err.had) {
        return err;
    }
    double           val = 0.0;
    SummaStatsStatus st  = xs ? summa_stats_median(xs, n, &val) : SUMMA_STATS_ERR_EMPTY;
    free(xs);
    if (st != SUMMA_STATS_OK) {
        return summa_stats_scm__err("stats-median", st);
    }
    *out = summa_make_scheme_floating(val);
    return summa_success();
}

static SummaSchemeError summa_stats_scm_quantile([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    double p = 0.0;
    if (!args || args->length != 2u || !summa_stats_scm__extract_double(&args->value[1], &p)) {
        return summa_make_error("stats-quantile - expects (xs p)");
    }
    double*          xs  = nullptr;
    size_t           n   = 0u;
    SummaSchemeError err = summa_stats_scm__extract_doubles("stats-quantile", &args->value[0], &xs, &n);
    if (err.had) {
        return err;
    }
    double           val = 0.0;
    SummaStatsStatus st  = xs ? summa_stats_quantile(xs, n, p, &val) : SUMMA_STATS_ERR_EMPTY;
    free(xs);
    if (st != SUMMA_STATS_OK) {
        return summa_stats_scm__err("stats-quantile", st);
    }
    *out = summa_make_scheme_floating(val);
    return summa_success();
}

static SummaSchemeError summa_stats_scm_mad([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("stats-mad - expects (xs)");
    }
    double*          xs  = nullptr;
    size_t           n   = 0u;
    SummaSchemeError err = summa_stats_scm__extract_doubles("stats-mad", &args->value[0], &xs, &n);
    if (err.had) {
        return err;
    }
    double           val = 0.0;
    SummaStatsStatus st  = xs ? summa_stats_mad(xs, n, &val) : SUMMA_STATS_ERR_EMPTY;
    free(xs);
    if (st != SUMMA_STATS_OK) {
        return summa_stats_scm__err("stats-mad", st);
    }
    *out = summa_make_scheme_floating(val);
    return summa_success();
}

static SummaSchemeError summa_stats_scm_weighted_mean([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      [[maybe_unused]] void*                        userdata,
                                                      SummaSchemeValue*                             out) {
    if (!args || args->length != 2u) {
        return summa_make_error("stats-weighted-mean - expects (xs ws)");
    }
    double*          xs  = nullptr;
    double*          ws  = nullptr;
    size_t           nx  = 0u;
    size_t           nw  = 0u;
    SummaSchemeError err = summa_stats_scm__extract_doubles("stats-weighted-mean", &args->value[0], &xs, &nx);
    if (err.had) {
        return err;
    }
    err = summa_stats_scm__extract_doubles("stats-weighted-mean", &args->value[1], &ws, &nw);
    if (err.had) {
        free(xs);
        return err;
    }
    if (nx != nw) {
        free(xs);
        free(ws);
        return summa_make_error("stats-weighted-mean - lists must have equal length");
    }
    double           val = 0.0;
    SummaStatsStatus st  = (xs && ws) ? summa_stats_weighted_mean(xs, ws, nx, &val) : SUMMA_STATS_ERR_EMPTY;
    free(xs);
    free(ws);
    if (st != SUMMA_STATS_OK) {
        return summa_stats_scm__err("stats-weighted-mean", st);
    }
    *out = summa_make_scheme_floating(val);
    return summa_success();
}

static SummaSchemeError summa_stats_scm_trimmed_mean([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     [[maybe_unused]] void*                        userdata,
                                                     SummaSchemeValue*                             out) {
    double prop = 0.0;
    if (!args || args->length != 2u || !summa_stats_scm__extract_double(&args->value[1], &prop)) {
        return summa_make_error("stats-trimmed-mean - expects (xs proportion)");
    }
    double*          xs  = nullptr;
    size_t           n   = 0u;
    SummaSchemeError err = summa_stats_scm__extract_doubles("stats-trimmed-mean", &args->value[0], &xs, &n);
    if (err.had) {
        return err;
    }
    double           val = 0.0;
    SummaStatsStatus st  = xs ? summa_stats_trimmed_mean(xs, n, prop, &val) : SUMMA_STATS_ERR_EMPTY;
    free(xs);
    if (st != SUMMA_STATS_OK) {
        return summa_stats_scm__err("stats-trimmed-mean", st);
    }
    *out = summa_make_scheme_floating(val);
    return summa_success();
}

static SummaSchemeError summa_stats_scm_covariance([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u)) {
        return summa_make_error("stats-covariance - expects (xs ys [sample|population])");
    }
    bool sample = true;
    if (args->length == 3u && !summa_stats_scm__parse_sample_mode(&args->value[2], &sample)) {
        return summa_make_error("stats-covariance - mode must be 'sample or 'population");
    }
    double*          xs  = nullptr;
    double*          ys  = nullptr;
    size_t           nx  = 0u;
    size_t           ny  = 0u;
    SummaSchemeError err = summa_stats_scm__extract_doubles("stats-covariance", &args->value[0], &xs, &nx);
    if (err.had) {
        return err;
    }
    err = summa_stats_scm__extract_doubles("stats-covariance", &args->value[1], &ys, &ny);
    if (err.had) {
        free(xs);
        return err;
    }
    if (nx != ny) {
        free(xs);
        free(ys);
        return summa_make_error("stats-covariance - lists must have equal length");
    }
    double           val = 0.0;
    SummaStatsStatus st  = (xs && ys) ? summa_stats_covariance(xs, ys, nx, sample, &val) : SUMMA_STATS_ERR_EMPTY;
    free(xs);
    free(ys);
    if (st != SUMMA_STATS_OK) {
        return summa_stats_scm__err("stats-covariance", st);
    }
    *out = summa_make_scheme_floating(val);
    return summa_success();
}

static SummaSchemeError
summa_stats_scm_corr(const char* fn, bool spearman, const SummaList args, SummaSchemeValue* out) {
    if (!args || args->length != 2u) {
        char msg[160];
        snprintf(msg, sizeof(msg), "%.80s - expects (xs ys)", fn);
        return summa_make_error(msg);
    }
    double*          xs  = nullptr;
    double*          ys  = nullptr;
    size_t           nx  = 0u;
    size_t           ny  = 0u;
    SummaSchemeError err = summa_stats_scm__extract_doubles(fn, &args->value[0], &xs, &nx);
    if (err.had) {
        return err;
    }
    err = summa_stats_scm__extract_doubles(fn, &args->value[1], &ys, &ny);
    if (err.had) {
        free(xs);
        return err;
    }
    if (nx != ny) {
        free(xs);
        free(ys);
        char msg[160];
        snprintf(msg, sizeof(msg), "%.80s - lists must have equal length", fn);
        return summa_make_error(msg);
    }
    double           val = 0.0;
    SummaStatsStatus st  = SUMMA_STATS_ERR_EMPTY;
    if (xs && ys) {
        st = spearman ? summa_stats_spearman(xs, ys, nx, &val) : summa_stats_pearson(xs, ys, nx, &val);
    }
    free(xs);
    free(ys);
    if (st != SUMMA_STATS_OK) {
        return summa_stats_scm__err(fn, st);
    }
    *out = summa_make_scheme_floating(val);
    return summa_success();
}

static SummaSchemeError summa_stats_scm_pearson([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    return summa_stats_scm_corr("stats-pearson", false, args, out);
}

static SummaSchemeError summa_stats_scm_spearman([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    return summa_stats_scm_corr("stats-spearman", true, args, out);
}

static SummaSchemeError summa_stats_scm_linear_regression([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          [[maybe_unused]] void*                        userdata,
                                                          SummaSchemeValue*                             out) {
    if (!args || args->length != 2u) {
        return summa_make_error("stats-linear-regression - expects (xs ys)");
    }
    double*          xs  = nullptr;
    double*          ys  = nullptr;
    size_t           nx  = 0u;
    size_t           ny  = 0u;
    SummaSchemeError err = summa_stats_scm__extract_doubles("stats-linear-regression", &args->value[0], &xs, &nx);
    if (err.had) {
        return err;
    }
    err = summa_stats_scm__extract_doubles("stats-linear-regression", &args->value[1], &ys, &ny);
    if (err.had) {
        free(xs);
        return err;
    }
    if (nx != ny) {
        free(xs);
        free(ys);
        return summa_make_error("stats-linear-regression - lists must have equal length");
    }
    SummaStatsLinearFit fit;
    SummaStatsStatus    st = (xs && ys) ? summa_stats_linear_regression(xs, ys, nx, &fit) : SUMMA_STATS_ERR_EMPTY;
    free(xs);
    free(ys);
    if (st != SUMMA_STATS_OK) {
        return summa_stats_scm__err("stats-linear-regression", st);
    }
    SummaSchemeValue alist = summa_make_scheme_null();
    summa_stats_scm__push_kv(&alist, "residual-stderr", summa_make_scheme_floating(fit.residual_stderr));
    summa_stats_scm__push_kv(&alist, "r-squared", summa_make_scheme_floating(fit.r_squared));
    summa_stats_scm__push_kv(&alist, "r", summa_make_scheme_floating(fit.r));
    summa_stats_scm__push_kv(&alist, "intercept", summa_make_scheme_floating(fit.intercept));
    summa_stats_scm__push_kv(&alist, "slope", summa_make_scheme_floating(fit.slope));
    *out = alist;
    return summa_success();
}

static SummaSchemeError summa_stats_scm_sma([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[1].type != SummaSchemeIntegerType ||
        args->value[1].value.integer.value < 1) {
        return summa_make_error("stats-sma - expects (xs positive-window)");
    }
    size_t           window = (size_t)args->value[1].value.integer.value;
    double*          xs     = nullptr;
    size_t           n      = 0u;
    SummaSchemeError err    = summa_stats_scm__extract_doubles("stats-sma", &args->value[0], &xs, &n);
    if (err.had) {
        return err;
    }
    if (!xs || window > n) {
        free(xs);
        return summa_stats_scm__err("stats-sma", n == 0u ? SUMMA_STATS_ERR_EMPTY : SUMMA_STATS_ERR_INVALID_ARG);
    }
    size_t  out_n = n - window + 1u;
    double* res   = (double*)malloc(out_n * sizeof(double));
    if (!res) {
        free(xs);
        return summa_stats_scm__err("stats-sma", SUMMA_STATS_ERR_OUT_OF_MEMORY);
    }
    SummaStatsStatus st = summa_stats_sma(xs, n, window, res);
    free(xs);
    if (st != SUMMA_STATS_OK) {
        free(res);
        return summa_stats_scm__err("stats-sma", st);
    }
    *out = summa_stats_scm__make_double_list(res, out_n);
    free(res);
    return summa_success();
}

static SummaSchemeError summa_stats_scm_ema([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    double alpha = 0.0;
    if (!args || args->length != 2u || !summa_stats_scm__extract_double(&args->value[1], &alpha)) {
        return summa_make_error("stats-ema - expects (xs alpha)");
    }
    double*          xs  = nullptr;
    size_t           n   = 0u;
    SummaSchemeError err = summa_stats_scm__extract_doubles("stats-ema", &args->value[0], &xs, &n);
    if (err.had) {
        return err;
    }
    if (!xs) {
        return summa_stats_scm__err("stats-ema", SUMMA_STATS_ERR_EMPTY);
    }
    double* res = (double*)malloc(n * sizeof(double));
    if (!res) {
        free(xs);
        return summa_stats_scm__err("stats-ema", SUMMA_STATS_ERR_OUT_OF_MEMORY);
    }
    SummaStatsStatus st = summa_stats_ema(xs, n, alpha, res);
    free(xs);
    if (st != SUMMA_STATS_OK) {
        free(res);
        return summa_stats_scm__err("stats-ema", st);
    }
    *out = summa_stats_scm__make_double_list(res, n);
    free(res);
    return summa_success();
}

static SummaSchemeError summa_stats_scm_zscore([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u)) {
        return summa_make_error("stats-zscore - expects (xs [sample|population])");
    }
    bool sample = true;
    if (args->length == 2u && !summa_stats_scm__parse_sample_mode(&args->value[1], &sample)) {
        return summa_make_error("stats-zscore - mode must be 'sample or 'population");
    }
    double*          xs  = nullptr;
    size_t           n   = 0u;
    SummaSchemeError err = summa_stats_scm__extract_doubles("stats-zscore", &args->value[0], &xs, &n);
    if (err.had) {
        return err;
    }
    if (!xs) {
        return summa_stats_scm__err("stats-zscore", SUMMA_STATS_ERR_EMPTY);
    }
    double* res = (double*)malloc(n * sizeof(double));
    if (!res) {
        free(xs);
        return summa_stats_scm__err("stats-zscore", SUMMA_STATS_ERR_OUT_OF_MEMORY);
    }
    SummaStatsStatus st = summa_stats_zscore(xs, n, sample, res);
    free(xs);
    if (st != SUMMA_STATS_OK) {
        free(res);
        return summa_stats_scm__err("stats-zscore", st);
    }
    *out = summa_stats_scm__make_double_list(res, n);
    free(res);
    return summa_success();
}

static SummaSchemeError summa_stats_scm_histogram([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[1].type != SummaSchemeIntegerType ||
        args->value[1].value.integer.value < 1) {
        return summa_make_error("stats-histogram - expects (xs positive-bins)");
    }
    size_t           bins = (size_t)args->value[1].value.integer.value;
    double*          xs   = nullptr;
    size_t           n    = 0u;
    SummaSchemeError err  = summa_stats_scm__extract_doubles("stats-histogram", &args->value[0], &xs, &n);
    if (err.had) {
        return err;
    }
    SummaStatsHistogram h;
    SummaStatsStatus    st = xs ? summa_stats_histogram_build(xs, n, bins, &h) : SUMMA_STATS_ERR_EMPTY;
    free(xs);
    if (st != SUMMA_STATS_OK) {
        return summa_stats_scm__err("stats-histogram", st);
    }
    SummaSchemeValue edges  = summa_stats_scm__make_double_list(h.edges, h.bin_count + 1u);
    SummaSchemeValue counts = summa_make_scheme_null();
    for (size_t i = h.bin_count; i > 0u; --i) {
        counts = summa_scheme_pair_make(summa_make_scheme_integer((int64_t)h.counts[i - 1u]), counts);
    }
    SummaSchemeValue alist = summa_make_scheme_null();
    summa_stats_scm__push_kv(&alist, "counts", counts);
    summa_stats_scm__push_kv(&alist, "edges", edges);
    summa_stats_scm__push_kv(&alist, "total", summa_make_scheme_integer((int64_t)h.total));
    summa_stats_scm__push_kv(&alist, "bin-width", summa_make_scheme_floating(h.bin_width));
    summa_stats_scm__push_kv(&alist, "max", summa_make_scheme_floating(h.max));
    summa_stats_scm__push_kv(&alist, "min", summa_make_scheme_floating(h.min));
    summa_stats_histogram_free(&h);
    *out = alist;
    return summa_success();
}

bool summa_stats_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"stats-summary", summa_stats_scm_summary},
        {"stats-mean", summa_stats_scm_mean},
        {"stats-variance", summa_stats_scm_variance},
        {"stats-stddev", summa_stats_scm_stddev},
        {"stats-median", summa_stats_scm_median},
        {"stats-quantile", summa_stats_scm_quantile},
        {"stats-mad", summa_stats_scm_mad},
        {"stats-weighted-mean", summa_stats_scm_weighted_mean},
        {"stats-trimmed-mean", summa_stats_scm_trimmed_mean},
        {"stats-covariance", summa_stats_scm_covariance},
        {"stats-pearson", summa_stats_scm_pearson},
        {"stats-spearman", summa_stats_scm_spearman},
        {"stats-linear-regression", summa_stats_scm_linear_regression},
        {"stats-sma", summa_stats_scm_sma},
        {"stats-ema", summa_stats_scm_ema},
        {"stats-zscore", summa_stats_scm_zscore},
        {"stats-histogram", summa_stats_scm_histogram},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_STATS_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_STATS_SCHEME_IMPLEMENTATION */
