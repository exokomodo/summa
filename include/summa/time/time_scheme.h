#ifndef SUMMA_TIME_SCHEME_H
#define SUMMA_TIME_SCHEME_H

/*
 * summa/time/time_scheme.h — (summa time) R7RS Scheme bindings for summa/time.
 *
 * Exposes:
 *   time-now-ms, time-now-us, time-now-rfc3339,
 *   time-monotonic-ns, time-monotonic-ms, time-sleep-ms,
 *   time-format-rfc3339, time-parse-rfc3339,
 *   time-format-http-date, time-parse-http-date,
 *   duration-parse, duration-format,
 *   time-leap-year?, time-days-in-month
 *
 * Zero external dependencies. C23.
 * Define SUMMA_TIME_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_TIME_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <summa/scheme/scheme.h>
#include <summa/time/time.h>

/* Registers `(summa time)` native procedures into `env`. */
bool summa_time_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_TIME_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_TIME_SCHEME_IMPLEMENTATION
#ifndef SUMMA_TIME_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_TIME_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <string.h>

static SummaSchemeError summa_time_scm__ret_cstr(const char* s, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", s ? strlen(s) : 0u);
    if (!ss)
        return summa_make_error("time - out of memory");
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return summa_success();
}

static SummaSchemeValue summa_time_scm__cons_sym_int(const char* sym, int64_t val, SummaSchemeValue tail) {
    return summa_scheme_pair_make(
        summa_scheme_pair_make(summa_make_scheme_symbol(sym), summa_make_scheme_integer(val)), tail);
}

static SummaSchemeError summa_time_scm_now_ms([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 0u)
        return summa_make_error("time-now-ms - expects 0 arguments");
    *out = summa_make_scheme_integer(summa_time_now_ms());
    return summa_success();
}

static SummaSchemeError summa_time_scm_now_us([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 0u)
        return summa_make_error("time-now-us - expects 0 arguments");
    *out = summa_make_scheme_integer(summa_time_now_us());
    return summa_success();
}

static SummaSchemeError summa_time_scm_now_rfc3339([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    if (!args || args->length > 1u)
        return summa_make_error("time-now-rfc3339 - expects ([frac-digits])");
    int64_t frac = 3;
    if (args->length == 1u && (!summa_scheme_number_to_i64(&args->value[0], &frac) || frac < 0 || frac > 9))
        return summa_make_error("time-now-rfc3339 - frac-digits must be in 0..9");
    char   buf[SUMMA_TIME_RFC3339_BUF_SIZE];
    size_t n = summa_time_format_rfc3339(summa_time_now_utc(), 0, (uint8_t)frac, buf, sizeof(buf));
    if (n == 0u)
        return summa_make_error("time-now-rfc3339 - failed formatting current time");
    return summa_time_scm__ret_cstr(buf, out);
}

static SummaSchemeError summa_time_scm_monotonic_ns([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    [[maybe_unused]] void*                        userdata,
                                                    SummaSchemeValue*                             out) {
    if (!args || args->length != 0u)
        return summa_make_error("time-monotonic-ns - expects 0 arguments");
    *out = summa_make_scheme_integer(summa_time_monotonic_ns());
    return summa_success();
}

static SummaSchemeError summa_time_scm_monotonic_ms([[maybe_unused]] const SummaSchemeEnvironment env,
                                                    const SummaList                               args,
                                                    [[maybe_unused]] void*                        userdata,
                                                    SummaSchemeValue*                             out) {
    if (!args || args->length != 0u)
        return summa_make_error("time-monotonic-ms - expects 0 arguments");
    *out = summa_make_scheme_floating((double)summa_time_monotonic_ns() / 1.0e6);
    return summa_success();
}

static SummaSchemeError summa_time_scm_sleep_ms([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("time-sleep-ms - expects 1 integer ms argument");
    int64_t ms = 0;
    if (!summa_scheme_number_to_i64(&args->value[0], &ms) || ms < 0)
        return summa_make_error("time-sleep-ms - ms must be a non-negative integer");
    summa_time_sleep_ms(ms);
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_time_scm_format_rfc3339([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      [[maybe_unused]] void*                        userdata,
                                                      SummaSchemeValue*                             out) {
    if (!args || args->length < 1u || args->length > 4u)
        return summa_make_error("time-format-rfc3339 - expects (sec [nsec [offset-sec [frac-digits]]])");

    int64_t sec = 0, nsec = 0, offset = 0, frac = 0;
    if (!summa_scheme_number_to_i64(&args->value[0], &sec))
        return summa_make_error("time-format-rfc3339 - sec must be an exact integer");
    if (args->length >= 2u && !summa_scheme_number_to_i64(&args->value[1], &nsec))
        return summa_make_error("time-format-rfc3339 - nsec must be an exact integer");
    if (args->length >= 3u && !summa_scheme_number_to_i64(&args->value[2], &offset))
        return summa_make_error("time-format-rfc3339 - offset-sec must be an exact integer");
    if (args->length >= 4u) {
        if (!summa_scheme_number_to_i64(&args->value[3], &frac) || frac < 0 || frac > 9)
            return summa_make_error("time-format-rfc3339 - frac-digits must be in 0..9");
    } else if (nsec != 0) {
        frac = 9;
    }

    if (offset < -86340 || offset > 86340)
        return summa_make_error("time-format-rfc3339 - offset-sec out of [-86340, 86340]");

    char   buf[SUMMA_TIME_RFC3339_BUF_SIZE];
    size_t n = summa_time_format_rfc3339(
        summa_instant_normalize(sec, nsec), (int32_t)offset, (uint8_t)frac, buf, sizeof(buf));
    if (n == 0u)
        return summa_make_error("time-format-rfc3339 - timestamp year out of 0000..9999");
    return summa_time_scm__ret_cstr(buf, out);
}

static SummaSchemeError summa_time_scm_parse_rfc3339([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     [[maybe_unused]] void*                        userdata,
                                                     SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("time-parse-rfc3339 - expects 1 string argument");
    }
    SummaString   s    = args->value[0].value.string.value;
    SummaInstant  inst = {0};
    SummaDateTime dt   = {0};
    if (!summa_time_parse_rfc3339(s->value ? s->value : "", s->length, &inst, &dt)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    SummaSchemeValue res = summa_make_scheme_null();
    res                  = summa_time_scm__cons_sym_int("yearday", dt.yearday, res);
    res                  = summa_time_scm__cons_sym_int("weekday", dt.weekday, res);
    res                  = summa_time_scm__cons_sym_int("offset-sec", dt.offset_sec, res);
    res                  = summa_time_scm__cons_sym_int("second", dt.second, res);
    res                  = summa_time_scm__cons_sym_int("minute", dt.minute, res);
    res                  = summa_time_scm__cons_sym_int("hour", dt.hour, res);
    res                  = summa_time_scm__cons_sym_int("day", dt.day, res);
    res                  = summa_time_scm__cons_sym_int("month", dt.month, res);
    res                  = summa_time_scm__cons_sym_int("year", dt.year, res);
    res                  = summa_time_scm__cons_sym_int("nsec", inst.nsec, res);
    res                  = summa_time_scm__cons_sym_int("sec", inst.sec, res);
    *out                 = res;
    return summa_success();
}

static SummaSchemeError summa_time_scm_format_http_date([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        [[maybe_unused]] void*                        userdata,
                                                        SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("time-format-http-date - expects 1 integer sec argument");
    int64_t sec = 0;
    if (!summa_scheme_number_to_i64(&args->value[0], &sec))
        return summa_make_error("time-format-http-date - sec must be an exact integer");
    char   buf[SUMMA_TIME_HTTP_DATE_BUF_SIZE];
    size_t n = summa_time_format_http_date((SummaInstant){.sec = sec, .nsec = 0}, buf, sizeof(buf));
    if (n == 0u)
        return summa_make_error("time-format-http-date - year out of 0000..9999");
    return summa_time_scm__ret_cstr(buf, out);
}

static SummaSchemeError summa_time_scm_parse_http_date([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       [[maybe_unused]] void*                        userdata,
                                                       SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("time-parse-http-date - expects 1 string argument");
    }
    SummaString  s    = args->value[0].value.string.value;
    SummaInstant inst = {0};
    if (!summa_time_parse_http_date(s->value ? s->value : "", s->length, &inst)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    *out = summa_make_scheme_integer(inst.sec);
    return summa_success();
}

static SummaSchemeError summa_time_scm_duration_parse([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      [[maybe_unused]] void*                        userdata,
                                                      SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("duration-parse - expects 1 string argument");
    }
    SummaString   s = args->value[0].value.string.value;
    SummaDuration d = {0};
    if (!summa_duration_parse(s->value ? s->value : "", s->length, &d)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    *out = summa_make_scheme_integer(summa_duration_to_ns(d));
    return summa_success();
}

static SummaSchemeError summa_time_scm_duration_format([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       [[maybe_unused]] void*                        userdata,
                                                       SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("duration-format - expects 1 integer ns argument");
    int64_t ns = 0;
    if (!summa_scheme_number_to_i64(&args->value[0], &ns))
        return summa_make_error("duration-format - ns must be an exact integer");
    char   buf[96];
    size_t n = summa_duration_format(summa_duration_from_ns(ns), buf, sizeof(buf));
    if (n == 0u)
        return summa_make_error("duration-format - formatting error");
    return summa_time_scm__ret_cstr(buf, out);
}

static SummaSchemeError summa_time_scm_leap_year([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("time-leap-year? - expects 1 year integer argument");
    int64_t y = 0;
    if (!summa_scheme_number_to_i64(&args->value[0], &y) || y < INT32_MIN || y > INT32_MAX)
        return summa_make_error("time-leap-year? - invalid year");
    *out = summa_make_scheme_boolean(summa_time_is_leap_year((int32_t)y));
    return summa_success();
}

static SummaSchemeError summa_time_scm_days_in_month([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     [[maybe_unused]] void*                        userdata,
                                                     SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_make_error("time-days-in-month - expects (year month)");
    int64_t y = 0, m = 0;
    if (!summa_scheme_number_to_i64(&args->value[0], &y) || y < INT32_MIN || y > INT32_MAX ||
        !summa_scheme_number_to_i64(&args->value[1], &m) || m < 1 || m > 12) {
        return summa_make_error("time-days-in-month - expects valid year and month 1..12");
    }
    *out = summa_make_scheme_integer(summa_time_days_in_month((int32_t)y, (uint8_t)m));
    return summa_success();
}

bool summa_time_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"time-now-ms", summa_time_scm_now_ms},
        {"time-now-us", summa_time_scm_now_us},
        {"time-now-rfc3339", summa_time_scm_now_rfc3339},
        {"time-monotonic-ns", summa_time_scm_monotonic_ns},
        {"time-monotonic-ms", summa_time_scm_monotonic_ms},
        {"time-sleep-ms", summa_time_scm_sleep_ms},
        {"time-format-rfc3339", summa_time_scm_format_rfc3339},
        {"time-parse-rfc3339", summa_time_scm_parse_rfc3339},
        {"time-format-http-date", summa_time_scm_format_http_date},
        {"time-parse-http-date", summa_time_scm_parse_http_date},
        {"duration-parse", summa_time_scm_duration_parse},
        {"duration-format", summa_time_scm_duration_format},
        {"time-leap-year?", summa_time_scm_leap_year},
        {"time-days-in-month", summa_time_scm_days_in_month},
    };

    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }
    return true;
}

#endif /* SUMMA_TIME_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_TIME_SCHEME_IMPLEMENTATION */
