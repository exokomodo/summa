#ifndef SUMMA_CRON_SCHEME_H
#define SUMMA_CRON_SCHEME_H

/*
 * summa/cron/cron_scheme.h — (summa cron) R7RS Scheme bindings.
 *
 * Exposes:
 *   cron-valid?, cron-matches?, cron-next, cron-prev, cron-next-n,
 *   cron-format-utc, cron-parse-utc
 *
 * Zero external dependencies. C23.
 * Define SUMMA_CRON_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_CRON_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/cron/cron.h>

bool summa_cron_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_CRON_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_CRON_SCHEME_IMPLEMENTATION
#ifndef SUMMA_CRON_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_CRON_SCHEME_IMPLEMENTATION_ONCE

#include <stdlib.h>
#include <string.h>

static bool summa_cron_scm__read_ts(const SummaSchemeValue* v, int64_t* out) {
    if (!v) {
        return false;
    }
    if (v->type == SummaSchemeIntegerType) {
        *out = v->value.integer.value;
        return true;
    }
    if (v->type == SummaSchemeStringType && v->value.string.value) {
        return summa_cron_parse_iso8601(v->value.string.value->value, v->value.string.value->length, out);
    }
    return false;
}

static bool summa_cron_scm__read_allow_sec(const SummaList args, size_t idx, bool* out) {
    if (args->length <= idx) {
        *out = false;
        return true;
    }
    if (args->value[idx].type != SummaSchemeBooleanType) {
        return false;
    }
    *out = args->value[idx].value.boolean.value;
    return true;
}

static SummaSchemeError summa_cron_scm_valid_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u)) {
        return summa_make_error("cron-valid? - expects (expr [allow-seconds?])");
    }
    bool allow_sec = false;
    if (!summa_cron_scm__read_allow_sec(args, 1u, &allow_sec)) {
        return summa_make_error("cron-valid? - allow-seconds? must be a boolean");
    }
    if (args->value[0].type != SummaSchemeStringType || !args->value[0].value.string.value) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaString   s  = args->value[0].value.string.value;
    SummaCronExpr ce = {0};
    *out = summa_make_scheme_boolean(summa_cron_parse_ex(s->value, s->length, allow_sec, &ce) == SUMMA_CRON_OK);
    return summa_success();
}

static SummaSchemeError summa_cron_scm_matches_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("cron-matches? - expects (expr ts [allow-seconds?])");
    }
    int64_t ts        = 0;
    bool    allow_sec = false;
    if (!summa_cron_scm__read_ts(&args->value[1], &ts)) {
        return summa_make_error("cron-matches? - ts must be Unix seconds or UTC ISO-8601 string");
    }
    if (!summa_cron_scm__read_allow_sec(args, 2u, &allow_sec)) {
        return summa_make_error("cron-matches? - allow-seconds? must be a boolean");
    }
    SummaString    s   = args->value[0].value.string.value;
    SummaCronExpr  ce  = {0};
    SummaCronError err = summa_cron_parse_ex(s->value, s->length, allow_sec, &ce);
    if (err != SUMMA_CRON_OK) {
        return summa_make_error(summa_cron_error_str(err));
    }
    *out = summa_make_scheme_boolean(summa_cron_matches_unix(&ce, ts));
    return summa_success();
}

static SummaSchemeError summa_cron_scm_next([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("cron-next - expects (expr after-ts [allow-seconds?])");
    }
    int64_t ts        = 0;
    bool    allow_sec = false;
    if (!summa_cron_scm__read_ts(&args->value[1], &ts)) {
        return summa_make_error("cron-next - after-ts must be Unix seconds or UTC ISO-8601 string");
    }
    if (!summa_cron_scm__read_allow_sec(args, 2u, &allow_sec)) {
        return summa_make_error("cron-next - allow-seconds? must be a boolean");
    }
    SummaString    s   = args->value[0].value.string.value;
    SummaCronExpr  ce  = {0};
    SummaCronError err = summa_cron_parse_ex(s->value, s->length, allow_sec, &ce);
    if (err != SUMMA_CRON_OK) {
        return summa_make_error(summa_cron_error_str(err));
    }
    int64_t res = 0;
    err         = summa_cron_next(&ce, ts, &res);
    if (err != SUMMA_CRON_OK) {
        return summa_make_error(summa_cron_error_str(err));
    }
    *out = summa_make_scheme_integer(res);
    return summa_success();
}

static SummaSchemeError summa_cron_scm_prev([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("cron-prev - expects (expr before-ts [allow-seconds?])");
    }
    int64_t ts        = 0;
    bool    allow_sec = false;
    if (!summa_cron_scm__read_ts(&args->value[1], &ts)) {
        return summa_make_error("cron-prev - before-ts must be Unix seconds or UTC ISO-8601 string");
    }
    if (!summa_cron_scm__read_allow_sec(args, 2u, &allow_sec)) {
        return summa_make_error("cron-prev - allow-seconds? must be a boolean");
    }
    SummaString    s   = args->value[0].value.string.value;
    SummaCronExpr  ce  = {0};
    SummaCronError err = summa_cron_parse_ex(s->value, s->length, allow_sec, &ce);
    if (err != SUMMA_CRON_OK) {
        return summa_make_error(summa_cron_error_str(err));
    }
    int64_t res = 0;
    err         = summa_cron_prev(&ce, ts, &res);
    if (err != SUMMA_CRON_OK) {
        return summa_make_error(summa_cron_error_str(err));
    }
    *out = summa_make_scheme_integer(res);
    return summa_success();
}

static SummaSchemeError summa_cron_scm_next_n([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || (args->length != 3u && args->length != 4u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || args->value[2].type != SummaSchemeIntegerType ||
        args->value[2].value.integer.value < 0) {
        return summa_make_error("cron-next-n - expects (expr after-ts count [allow-seconds?])");
    }
    int64_t ts        = 0;
    bool    allow_sec = false;
    if (!summa_cron_scm__read_ts(&args->value[1], &ts)) {
        return summa_make_error("cron-next-n - after-ts must be Unix seconds or UTC ISO-8601 string");
    }
    if (!summa_cron_scm__read_allow_sec(args, 3u, &allow_sec)) {
        return summa_make_error("cron-next-n - allow-seconds? must be a boolean");
    }
    size_t count = (size_t)args->value[2].value.integer.value;
    if (count > 10000u) {
        return summa_make_error("cron-next-n - count exceeds maximum (10000)");
    }
    SummaString    s   = args->value[0].value.string.value;
    SummaCronExpr  ce  = {0};
    SummaCronError err = summa_cron_parse_ex(s->value, s->length, allow_sec, &ce);
    if (err != SUMMA_CRON_OK) {
        return summa_make_error(summa_cron_error_str(err));
    }
    int64_t* arr = count > 0u ? (int64_t*)malloc(count * sizeof(int64_t)) : nullptr;
    if (count > 0u && !arr) {
        return summa_make_error("cron-next-n - out of memory");
    }
    size_t got = 0u;
    err        = summa_cron_next_n(&ce, ts, arr, count, &got);
    if (err != SUMMA_CRON_OK) {
        free(arr);
        return summa_make_error(summa_cron_error_str(err));
    }
    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t i = got; i > 0u; --i) {
        list = summa_scheme_pair_make(summa_make_scheme_integer(arr[i - 1u]), list);
    }
    free(arr);
    *out = list;
    return summa_success();
}

static SummaSchemeError summa_cron_scm_format_utc([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeIntegerType) {
        return summa_make_error("cron-format-utc - expects (unix-sec)");
    }
    char        buf[64];
    size_t      n  = summa_cron_format_iso8601(args->value[0].value.integer.value, buf, sizeof(buf));
    SummaString ss = summa_scheme_string_make_n(buf, n);
    if (!ss) {
        return summa_make_error("cron-format-utc - out of memory");
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return summa_success();
}

static SummaSchemeError summa_cron_scm_parse_utc([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("cron-parse-utc - expects (iso-string)");
    }
    SummaString s  = args->value[0].value.string.value;
    int64_t     ts = 0;
    if (!summa_cron_parse_iso8601(s->value, s->length, &ts)) {
        return summa_make_error("cron-parse-utc - invalid UTC ISO-8601 timestamp");
    }
    *out = summa_make_scheme_integer(ts);
    return summa_success();
}

bool summa_cron_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"cron-valid?", summa_cron_scm_valid_p},
        {"cron-matches?", summa_cron_scm_matches_p},
        {"cron-next", summa_cron_scm_next},
        {"cron-prev", summa_cron_scm_prev},
        {"cron-next-n", summa_cron_scm_next_n},
        {"cron-format-utc", summa_cron_scm_format_utc},
        {"cron-parse-utc", summa_cron_scm_parse_utc},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_CRON_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_CRON_SCHEME_IMPLEMENTATION */
