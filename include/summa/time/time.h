#ifndef SUMMA_TIME_H
#define SUMMA_TIME_H

/*
 * summa/time/time.h — Zero-dependency C23 nanosecond time, civil calendar,
 *                     RFC 3339, RFC 9110 HTTP-date, duration, and stopwatch
 *                     library.
 *
 * Locale- and timezone-independent (proleptic Gregorian calendar via exact
 * integer arithmetic; never mutates TZ or depends on strftime/strptime locales).
 *
 * Single-file STB-style C23 library. Zero external dependencies.
 * Define SUMMA_TIME_IMPLEMENTATION in exactly one translation unit before
 * including this header.
 */

#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_TIME_NS_PER_US INT64_C(1000)
#define SUMMA_TIME_NS_PER_MS INT64_C(1000000)
#define SUMMA_TIME_NS_PER_SEC INT64_C(1000000000)
#define SUMMA_TIME_SEC_PER_MIN INT64_C(60)
#define SUMMA_TIME_SEC_PER_HOUR INT64_C(3600)
#define SUMMA_TIME_SEC_PER_DAY INT64_C(86400)

#define SUMMA_TIME_RFC3339_BUF_SIZE 48u
#define SUMMA_TIME_HTTP_DATE_BUF_SIZE 32u

/* ── Types ────────────────────────────────────────────────────────────────── */

/* Unix UTC instant represented canonically as `sec + nsec * 1e-9` with
 * `nsec` always normalized to `[0, 999999999]`. */
typedef struct SummaInstant {
    int64_t sec;
    int32_t nsec;
} SummaInstant;

/* Signed elapsed duration represented canonically as `sec + nsec * 1e-9` with
 * `nsec` always normalized to `[0, 999999999]`. */
typedef struct SummaDuration {
    int64_t sec;
    int32_t nsec;
} SummaDuration;

/* Broken-down proleptic Gregorian calendar date/time with fixed UTC offset. */
typedef struct SummaDateTime {
    int32_t  year;
    uint8_t  month;      /* 1..12 */
    uint8_t  day;        /* 1..31 */
    uint8_t  hour;       /* 0..23 */
    uint8_t  minute;     /* 0..59 */
    uint8_t  second;     /* 0..60 (60 permitted for RFC 3339 leap second input) */
    int32_t  nsec;       /* 0..999999999 */
    int32_t  offset_sec; /* UTC offset in seconds (e.g. -28800 for -08:00) */
    uint8_t  weekday;    /* 0 = Sunday .. 6 = Saturday */
    uint16_t yearday;    /* 1..366 */
} SummaDateTime;

/* Monotonic high-resolution stopwatch supporting start, pause, resume, reset. */
typedef struct SummaStopwatch {
    int64_t start_ns;
    int64_t accumulated_ns;
    bool    running;
} SummaStopwatch;

/* ── Clocks, Sleep & Stopwatch API ────────────────────────────────────────── */

SummaInstant summa_time_now_utc(void);
int64_t      summa_time_now_ms(void);
int64_t      summa_time_now_us(void);

int64_t summa_time_monotonic_ns(void);
double  summa_time_monotonic_sec(void);

void summa_time_sleep_ns(int64_t ns);
void summa_time_sleep_ms(int64_t ms);

SummaStopwatch summa_stopwatch_start(void);
void           summa_stopwatch_pause(SummaStopwatch* sw);
void           summa_stopwatch_resume(SummaStopwatch* sw);
void           summa_stopwatch_reset(SummaStopwatch* sw);
int64_t        summa_stopwatch_elapsed_ns(const SummaStopwatch* sw);
double         summa_stopwatch_elapsed_ms(const SummaStopwatch* sw);

/* ── Instant & Duration Arithmetic & Codec API ────────────────────────────── */

SummaInstant  summa_instant_normalize(int64_t sec, int64_t nsec);
SummaInstant  summa_instant_from_ms(int64_t ms);
int64_t       summa_instant_to_ms(SummaInstant t);
int           summa_instant_cmp(SummaInstant a, SummaInstant b);
SummaInstant  summa_instant_add(SummaInstant t, SummaDuration d);
SummaDuration summa_instant_diff(SummaInstant a, SummaInstant b);

SummaDuration summa_duration_normalize(int64_t sec, int64_t nsec);
SummaDuration summa_duration_from_ns(int64_t ns);
SummaDuration summa_duration_from_ms(int64_t ms);
SummaDuration summa_duration_from_sec(int64_t sec);
SummaDuration summa_duration_from_sec_f64(double sec);
int64_t       summa_duration_to_ns(SummaDuration d);
int64_t       summa_duration_to_ms(SummaDuration d);
double        summa_duration_to_sec_f64(SummaDuration d);
SummaDuration summa_duration_add(SummaDuration a, SummaDuration b);
SummaDuration summa_duration_sub(SummaDuration a, SummaDuration b);
SummaDuration summa_duration_neg(SummaDuration d);
int           summa_duration_cmp(SummaDuration a, SummaDuration b);

/* Parses Go-style duration strings (`"1h2m3.5s"`, `"-250ms"`, `"45us"`, `"1d"`, `"1µs"`).
 * Rejects empty input, missing units, unknown units, overflow, and trailing text. */
bool summa_duration_parse(const char* str, size_t len, SummaDuration* out);

/* Formats `d` into canonical duration text (`"0s"`, `"1h2m3s"`, `"250ms"`, `"-45us"`).
 * Returns characters required excluding NUL; supports `out == nullptr` length query. */
size_t summa_duration_format(SummaDuration d, char* out, size_t out_cap);

/* ── Proleptic Gregorian Calendar API ─────────────────────────────────────── */

bool    summa_time_is_leap_year(int32_t year);
uint8_t summa_time_days_in_month(int32_t year, uint8_t month);
int64_t summa_time_days_from_civil(int32_t year, uint8_t month, uint8_t day);
void    summa_time_civil_from_days(int64_t days, int32_t* out_year, uint8_t* out_month, uint8_t* out_day);
uint8_t summa_time_weekday_from_days(int64_t days);

bool          summa_datetime_is_valid(const SummaDateTime* dt);
SummaDateTime summa_datetime_from_instant(SummaInstant t, int32_t offset_sec);
bool          summa_datetime_to_instant(const SummaDateTime* dt, SummaInstant* out);

/* ── RFC 3339 & RFC 9110 HTTP-Date API ────────────────────────────────────── */

/* Formats `t` as RFC 3339 with explicit `offset_sec` (`0 => 'Z'`, else `±HH:MM`)
 * and `frac_digits` (`0..9`). Returns chars written excluding NUL (0 on invalid args). */
size_t summa_time_format_rfc3339(SummaInstant t, int32_t offset_sec, uint8_t frac_digits, char* out, size_t out_cap);

/* Strictly parses RFC 3339 timestamps (`YYYY-MM-DD[T|t| ]HH:MM:SS[.frac](Z|z|±HH:MM)`). */
bool summa_time_parse_rfc3339(const char* str, size_t len, SummaInstant* out_instant, SummaDateTime* out_dt_or_null);

/* Formats `t` as RFC 9110 §5.6.7 IMF-fixdate (`"Sun, 06 Nov 1994 08:49:37 GMT"`). */
size_t summa_time_format_http_date(SummaInstant t, char* out, size_t out_cap);

/* Parses all 3 RFC 9110 HTTP-date forms (IMF-fixdate, RFC 850, ANSI C asctime()). */
bool summa_time_parse_http_date(const char* str, size_t len, SummaInstant* out_instant);

#endif /* SUMMA_TIME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_TIME_IMPLEMENTATION
#ifndef SUMMA_TIME_IMPLEMENTATION_ONCE
#define SUMMA_TIME_IMPLEMENTATION_ONCE

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

/* ── Internal Helpers ─────────────────────────────────────────────────────── */

static int64_t summa_time__floor_div(int64_t a, int64_t b) {
    int64_t q = a / b;
    int64_t r = a % b;
    if (r != 0 && ((r < 0) != (b < 0)))
        --q;
    return q;
}

static void summa_time__norm_parts(int64_t sec, int64_t nsec, int64_t* out_sec, int32_t* out_nsec) {
    int64_t extra = summa_time__floor_div(nsec, SUMMA_TIME_NS_PER_SEC);
    int64_t rem   = nsec - extra * SUMMA_TIME_NS_PER_SEC;
    *out_sec      = sec + extra;
    *out_nsec     = (int32_t)rem;
}

static size_t summa_time__copy_out(const char* src, size_t src_len, char* out, size_t out_cap) {
    if (!out)
        return src_len;
    if (out_cap == 0u)
        return 0u;
    size_t n = (src_len < out_cap - 1u) ? src_len : out_cap - 1u;
    if (n > 0u)
        memcpy(out, src, n);
    out[n] = '\0';
    return (out_cap > src_len) ? src_len : 0u;
}

static bool summa_time__is_digit(char c) {
    return c >= '0' && c <= '9';
}

static bool summa_time__parse_u_digits(const char* s, size_t count, int32_t* out) {
    int32_t v = 0;
    for (size_t i = 0u; i < count; ++i) {
        if (!summa_time__is_digit(s[i]))
            return false;
        v = v * 10 + (s[i] - '0');
    }
    *out = v;
    return true;
}

/* ── Clocks, Sleep & Stopwatch ────────────────────────────────────────────── */

SummaInstant summa_time_now_utc(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0)
        return (SummaInstant){.sec = 0, .nsec = 0};
    return summa_instant_normalize((int64_t)ts.tv_sec, (int64_t)ts.tv_nsec);
}

int64_t summa_time_now_ms(void) {
    return summa_instant_to_ms(summa_time_now_utc());
}

int64_t summa_time_now_us(void) {
    SummaInstant t = summa_time_now_utc();
    return t.sec * INT64_C(1000000) + (int64_t)(t.nsec / 1000);
}

int64_t summa_time_monotonic_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0;
    return (int64_t)ts.tv_sec * SUMMA_TIME_NS_PER_SEC + (int64_t)ts.tv_nsec;
}

double summa_time_monotonic_sec(void) {
    return (double)summa_time_monotonic_ns() / 1.0e9;
}

void summa_time_sleep_ns(int64_t ns) {
    if (ns <= 0)
        return;
    struct timespec req = {
        .tv_sec  = (time_t)(ns / SUMMA_TIME_NS_PER_SEC),
        .tv_nsec = (long)(ns % SUMMA_TIME_NS_PER_SEC),
    };
    struct timespec rem = {0};
    while (nanosleep(&req, &rem) == -1 && errno == EINTR)
        req = rem;
}

void summa_time_sleep_ms(int64_t ms) {
    if (ms <= 0)
        return;
    int64_t         sec  = ms / 1000;
    int64_t         nsec = (ms % 1000) * SUMMA_TIME_NS_PER_MS;
    struct timespec req  = {.tv_sec = (time_t)sec, .tv_nsec = (long)nsec};
    struct timespec rem  = {0};
    while (nanosleep(&req, &rem) == -1 && errno == EINTR)
        req = rem;
}

SummaStopwatch summa_stopwatch_start(void) {
    return (SummaStopwatch){
        .start_ns       = summa_time_monotonic_ns(),
        .accumulated_ns = 0,
        .running        = true,
    };
}

void summa_stopwatch_pause(SummaStopwatch* sw) {
    if (!sw || !sw->running)
        return;
    int64_t now = summa_time_monotonic_ns();
    if (now > sw->start_ns)
        sw->accumulated_ns += (now - sw->start_ns);
    sw->running = false;
}

void summa_stopwatch_resume(SummaStopwatch* sw) {
    if (!sw || sw->running)
        return;
    sw->start_ns = summa_time_monotonic_ns();
    sw->running  = true;
}

void summa_stopwatch_reset(SummaStopwatch* sw) {
    if (!sw)
        return;
    sw->accumulated_ns = 0;
    sw->start_ns       = summa_time_monotonic_ns();
}

int64_t summa_stopwatch_elapsed_ns(const SummaStopwatch* sw) {
    if (!sw)
        return 0;
    if (!sw->running)
        return sw->accumulated_ns;
    int64_t now = summa_time_monotonic_ns();
    return sw->accumulated_ns + ((now > sw->start_ns) ? (now - sw->start_ns) : 0);
}

double summa_stopwatch_elapsed_ms(const SummaStopwatch* sw) {
    return (double)summa_stopwatch_elapsed_ns(sw) / 1.0e6;
}

/* ── Instant & Duration Arithmetic ────────────────────────────────────────── */

SummaInstant summa_instant_normalize(int64_t sec, int64_t nsec) {
    SummaInstant out;
    summa_time__norm_parts(sec, nsec, &out.sec, &out.nsec);
    return out;
}

SummaInstant summa_instant_from_ms(int64_t ms) {
    int64_t sec = summa_time__floor_div(ms, 1000);
    int64_t rem = ms - sec * 1000;
    return (SummaInstant){.sec = sec, .nsec = (int32_t)(rem * SUMMA_TIME_NS_PER_MS)};
}

int64_t summa_instant_to_ms(SummaInstant t) {
    return t.sec * 1000 + (int64_t)(t.nsec / SUMMA_TIME_NS_PER_MS);
}

int summa_instant_cmp(SummaInstant a, SummaInstant b) {
    a = summa_instant_normalize(a.sec, a.nsec);
    b = summa_instant_normalize(b.sec, b.nsec);
    if (a.sec != b.sec)
        return (a.sec < b.sec) ? -1 : 1;
    if (a.nsec != b.nsec)
        return (a.nsec < b.nsec) ? -1 : 1;
    return 0;
}

SummaInstant summa_instant_add(SummaInstant t, SummaDuration d) {
    return summa_instant_normalize(t.sec + d.sec, (int64_t)t.nsec + (int64_t)d.nsec);
}

SummaDuration summa_instant_diff(SummaInstant a, SummaInstant b) {
    return summa_duration_normalize(a.sec - b.sec, (int64_t)a.nsec - (int64_t)b.nsec);
}

SummaDuration summa_duration_normalize(int64_t sec, int64_t nsec) {
    SummaDuration out;
    summa_time__norm_parts(sec, nsec, &out.sec, &out.nsec);
    return out;
}

SummaDuration summa_duration_from_ns(int64_t ns) {
    return summa_duration_normalize(0, ns);
}

SummaDuration summa_duration_from_ms(int64_t ms) {
    int64_t sec = summa_time__floor_div(ms, 1000);
    int64_t rem = ms - sec * 1000;
    return (SummaDuration){.sec = sec, .nsec = (int32_t)(rem * SUMMA_TIME_NS_PER_MS)};
}

SummaDuration summa_duration_from_sec(int64_t sec) {
    return (SummaDuration){.sec = sec, .nsec = 0};
}

SummaDuration summa_duration_from_sec_f64(double sec) {
    if (!isfinite(sec))
        return (SummaDuration){0, 0};
    double  f  = floor(sec);
    int64_t s  = (int64_t)f;
    int64_t ns = (int64_t)llround((sec - f) * 1.0e9);
    return summa_duration_normalize(s, ns);
}

int64_t summa_duration_to_ns(SummaDuration d) {
    return d.sec * SUMMA_TIME_NS_PER_SEC + (int64_t)d.nsec;
}

int64_t summa_duration_to_ms(SummaDuration d) {
    return d.sec * 1000 + (int64_t)(d.nsec / SUMMA_TIME_NS_PER_MS);
}

double summa_duration_to_sec_f64(SummaDuration d) {
    return (double)d.sec + (double)d.nsec / 1.0e9;
}

SummaDuration summa_duration_add(SummaDuration a, SummaDuration b) {
    return summa_duration_normalize(a.sec + b.sec, (int64_t)a.nsec + (int64_t)b.nsec);
}

SummaDuration summa_duration_sub(SummaDuration a, SummaDuration b) {
    return summa_duration_normalize(a.sec - b.sec, (int64_t)a.nsec - (int64_t)b.nsec);
}

SummaDuration summa_duration_neg(SummaDuration d) {
    if (d.nsec == 0)
        return (SummaDuration){.sec = -d.sec, .nsec = 0};
    return (SummaDuration){.sec = -(d.sec + 1), .nsec = (int32_t)(SUMMA_TIME_NS_PER_SEC - d.nsec)};
}

int summa_duration_cmp(SummaDuration a, SummaDuration b) {
    a = summa_duration_normalize(a.sec, a.nsec);
    b = summa_duration_normalize(b.sec, b.nsec);
    if (a.sec != b.sec)
        return (a.sec < b.sec) ? -1 : 1;
    if (a.nsec != b.nsec)
        return (a.nsec < b.nsec) ? -1 : 1;
    return 0;
}

/* ── Human Duration Parser & Formatter ────────────────────────────────────── */

bool summa_duration_parse(const char* str, size_t len, SummaDuration* out) {
    if (out)
        *out = (SummaDuration){0, 0};
    if (!str || len == 0u || !out)
        return false;

    size_t pos = 0u;
    bool   neg = false;
    if (str[pos] == '-' || str[pos] == '+') {
        neg = (str[pos] == '-');
        pos++;
    }
    if (pos >= len)
        return false;

    /* Exact "0", "+0", "-0" accepted like Go's time.ParseDuration. */
    if (pos + 1u == len && str[pos] == '0') {
        *out = (SummaDuration){0, 0};
        return true;
    }

    uint64_t total_sec  = 0u;
    uint64_t total_nsec = 0u;

    while (pos < len) {
        if (!summa_time__is_digit(str[pos]) && str[pos] != '.')
            return false;

        bool     has_digits = false;
        uint64_t int_part   = 0u;
        uint64_t frac_ns    = 0u;
        uint64_t frac_scale = UINT64_C(1000000000); /* 10^9: frac_ns / 10^9 = fractional part */

        while (pos < len && summa_time__is_digit(str[pos])) {
            has_digits = true;
            uint64_t d = (uint64_t)(str[pos] - '0');
            if (int_part > (UINT64_MAX - d) / 10u)
                return false;
            int_part = int_part * 10u + d;
            pos++;
        }

        if (pos < len && str[pos] == '.') {
            pos++;
            while (pos < len && summa_time__is_digit(str[pos])) {
                has_digits = true;
                if (frac_scale > 1u) {
                    frac_scale /= 10u;
                    frac_ns += (uint64_t)(str[pos] - '0') * frac_scale;
                }
                pos++;
            }
        }

        if (!has_digits || pos >= len)
            return false;

        /* Match unit suffix: ns, us, µs (0xC2 0xB5 s), ms, s, m, h, d. */
        uint64_t sec_mult = 0u;
        uint64_t ns_mult  = 0u;
        if (pos + 1u < len && str[pos] == 'n' && str[pos + 1u] == 's') {
            ns_mult = 1u;
            pos += 2u;
        } else if (pos + 1u < len && str[pos] == 'u' && str[pos + 1u] == 's') {
            ns_mult = 1000u;
            pos += 2u;
        } else if (pos + 2u < len && (unsigned char)str[pos] == 0xc2u && (unsigned char)str[pos + 1u] == 0xb5u &&
                   str[pos + 2u] == 's') {
            ns_mult = 1000u;
            pos += 3u;
        } else if (pos + 1u < len && str[pos] == 'm' && str[pos + 1u] == 's') {
            ns_mult = 1000000u;
            pos += 2u;
        } else if (str[pos] == 's') {
            sec_mult = 1u;
            pos++;
        } else if (str[pos] == 'm') {
            sec_mult = 60u;
            pos++;
        } else if (str[pos] == 'h') {
            sec_mult = 3600u;
            pos++;
        } else if (str[pos] == 'd') {
            sec_mult = 86400u;
            pos++;
        } else {
            return false;
        }

        if (sec_mult > 0u) {
            if (int_part > (uint64_t)INT64_MAX / sec_mult)
                return false;
            uint64_t add_s  = int_part * sec_mult;
            uint64_t f_prod = frac_ns * sec_mult; /* <= 9.99e8 * 86400 < 9e13 << UINT64_MAX */
            add_s += f_prod / UINT64_C(1000000000);
            uint64_t add_ns = f_prod % UINT64_C(1000000000);
            if (add_s > (uint64_t)INT64_MAX - total_sec)
                return false;
            total_sec += add_s;
            total_nsec += add_ns;
        } else {
            if (int_part > (uint64_t)INT64_MAX)
                return false;
            /* int_part * ns_mult safely carried in sec + nsec */
            uint64_t units_per_sec = UINT64_C(1000000000) / ns_mult;
            uint64_t add_s         = int_part / units_per_sec;
            uint64_t rem_u         = int_part % units_per_sec;
            uint64_t add_ns        = rem_u * ns_mult + (frac_ns * ns_mult) / UINT64_C(1000000000);
            add_s += add_ns / UINT64_C(1000000000);
            add_ns %= UINT64_C(1000000000);
            if (add_s > (uint64_t)INT64_MAX - total_sec)
                return false;
            total_sec += add_s;
            total_nsec += add_ns;
        }

        total_sec += total_nsec / UINT64_C(1000000000);
        total_nsec %= UINT64_C(1000000000);
        if (total_sec > (uint64_t)INT64_MAX)
            return false;
    }

    SummaDuration d = {.sec = (int64_t)total_sec, .nsec = (int32_t)total_nsec};
    *out            = neg ? summa_duration_neg(d) : d;
    return true;
}

static void summa_time__append_frac_trimmed(char* buf, size_t cap, size_t* pos, uint64_t rem, uint64_t scale) {
    if (rem == 0u || *pos + 2u >= cap)
        return;
    char digits[10];
    int  len = 0;
    while (scale > 1u && rem > 0u) {
        scale /= 10u;
        digits[len++] = (char)('0' + (rem / scale));
        rem %= scale;
    }
    if (len == 0)
        return;
    buf[(*pos)++] = '.';
    for (int i = 0; i < len && *pos + 1u < cap; ++i)
        buf[(*pos)++] = digits[i];
    buf[*pos] = '\0';
}

size_t summa_duration_format(SummaDuration d, char* out, size_t out_cap) {
    d = summa_duration_normalize(d.sec, d.nsec);

    char   buf[96];
    size_t pos = 0u;

    bool     neg = (d.sec < 0);
    uint64_t abs_sec;
    uint32_t abs_nsec;
    if (neg) {
        if (d.nsec > 0) {
            abs_sec  = (uint64_t)(-(d.sec + 1));
            abs_nsec = (uint32_t)(SUMMA_TIME_NS_PER_SEC - d.nsec);
        } else {
            abs_sec  = (uint64_t)(-(d.sec + 1)) + 1ULL;
            abs_nsec = 0u;
        }
        buf[pos++] = '-';
    } else {
        abs_sec  = (uint64_t)d.sec;
        abs_nsec = (uint32_t)d.nsec;
    }
    buf[pos] = '\0';

    if (abs_sec == 0u && abs_nsec == 0u)
        return summa_time__copy_out("0s", 2u, out, out_cap);

    if (abs_sec == 0u) {
        if (abs_nsec >= 1000000u) {
            int n = snprintf(buf + pos, sizeof(buf) - pos, "%u", (unsigned)(abs_nsec / 1000000u));
            if (n > 0)
                pos += (size_t)n;
            summa_time__append_frac_trimmed(buf, sizeof(buf), &pos, (uint64_t)(abs_nsec % 1000000u), 1000000u);
            pos += (size_t)snprintf(buf + pos, sizeof(buf) - pos, "ms");
        } else if (abs_nsec >= 1000u) {
            int n = snprintf(buf + pos, sizeof(buf) - pos, "%u", (unsigned)(abs_nsec / 1000u));
            if (n > 0)
                pos += (size_t)n;
            summa_time__append_frac_trimmed(buf, sizeof(buf), &pos, (uint64_t)(abs_nsec % 1000u), 1000u);
            pos += (size_t)snprintf(buf + pos, sizeof(buf) - pos, "us");
        } else {
            pos += (size_t)snprintf(buf + pos, sizeof(buf) - pos, "%uns", (unsigned)abs_nsec);
        }
        return summa_time__copy_out(buf, pos, out, out_cap);
    }

    uint64_t hours = abs_sec / 3600u;
    uint64_t mins  = (abs_sec % 3600u) / 60u;
    uint64_t secs  = abs_sec % 60u;

    if (hours > 0u) {
        int n = snprintf(buf + pos, sizeof(buf) - pos, "%lluh", (unsigned long long)hours);
        if (n > 0)
            pos += (size_t)n;
    }
    if (mins > 0u) {
        int n = snprintf(buf + pos, sizeof(buf) - pos, "%llum", (unsigned long long)mins);
        if (n > 0)
            pos += (size_t)n;
    }
    if (secs > 0u || abs_nsec > 0u) {
        int n = snprintf(buf + pos, sizeof(buf) - pos, "%llu", (unsigned long long)secs);
        if (n > 0)
            pos += (size_t)n;
        summa_time__append_frac_trimmed(buf, sizeof(buf), &pos, (uint64_t)abs_nsec, 1000000000u);
        if (pos + 1u < sizeof(buf)) {
            buf[pos++] = 's';
            buf[pos]   = '\0';
        }
    }

    return summa_time__copy_out(buf, pos, out, out_cap);
}

/* ── Proleptic Gregorian Calendar Math ────────────────────────────────────── */

bool summa_time_is_leap_year(int32_t year) {
    return (year % 4 == 0) && ((year % 100 != 0) || (year % 400 == 0));
}

uint8_t summa_time_days_in_month(int32_t year, uint8_t month) {
    static const uint8_t DAYS[12] = {31u, 28u, 31u, 30u, 31u, 30u, 31u, 31u, 30u, 31u, 30u, 31u};
    if (month < 1u || month > 12u)
        return 0u;
    if (month == 2u && summa_time_is_leap_year(year))
        return 29u;
    return DAYS[month - 1u];
}

/* Howard Hinnant's exact civil-to-days algorithm (1970-01-01 == 0). */
int64_t summa_time_days_from_civil(int32_t year, uint8_t month, uint8_t day) {
    int64_t yr  = (int64_t)year - (month <= 2u ? 1 : 0);
    int64_t era = (yr >= 0 ? yr : yr - 399) / 400;
    int64_t yoe = yr - era * 400;
    int64_t doy = (153 * ((int64_t)month + (month > 2u ? -3 : 9)) + 2) / 5 + (int64_t)day - 1;
    int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

/* Howard Hinnant's exact days-to-civil algorithm (inverse of days_from_civil). */
void summa_time_civil_from_days(int64_t days, int32_t* out_year, uint8_t* out_month, uint8_t* out_day) {
    int64_t z   = days + 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    int64_t doe = z - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t yr  = yoe + era * 400;
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int64_t mp  = (5 * doy + 2) / 153;
    int64_t d   = doy - (153 * mp + 2) / 5 + 1;
    int64_t m   = mp + (mp < 10 ? 3 : -9);
    int64_t y   = yr + (m <= 2 ? 1 : 0);
    if (out_year)
        *out_year = (int32_t)y;
    if (out_month)
        *out_month = (uint8_t)m;
    if (out_day)
        *out_day = (uint8_t)d;
}

uint8_t summa_time_weekday_from_days(int64_t days) {
    int64_t w = (days + 4) % 7;
    if (w < 0)
        w += 7;
    return (uint8_t)w;
}

bool summa_datetime_is_valid(const SummaDateTime* dt) {
    if (!dt)
        return false;
    if (dt->month < 1u || dt->month > 12u)
        return false;
    uint8_t dim = summa_time_days_in_month(dt->year, dt->month);
    if (dt->day < 1u || dt->day > dim)
        return false;
    if (dt->hour > 23u || dt->minute > 59u || dt->second > 60u)
        return false;
    if (dt->nsec < 0 || dt->nsec >= SUMMA_TIME_NS_PER_SEC)
        return false;
    if (dt->offset_sec < -86340 || dt->offset_sec > 86340)
        return false;
    return true;
}

SummaDateTime summa_datetime_from_instant(SummaInstant t, int32_t offset_sec) {
    t                 = summa_instant_normalize(t.sec, t.nsec);
    int64_t local_sec = t.sec + (int64_t)offset_sec;
    int64_t days      = summa_time__floor_div(local_sec, SUMMA_TIME_SEC_PER_DAY);
    int64_t sod       = local_sec - days * SUMMA_TIME_SEC_PER_DAY;

    int32_t y = 0;
    uint8_t m = 0u, d = 0u;
    summa_time_civil_from_days(days, &y, &m, &d);

    int64_t jan1 = summa_time_days_from_civil(y, 1u, 1u);

    return (SummaDateTime){
        .year       = y,
        .month      = m,
        .day        = d,
        .hour       = (uint8_t)(sod / 3600),
        .minute     = (uint8_t)((sod % 3600) / 60),
        .second     = (uint8_t)(sod % 60),
        .nsec       = t.nsec,
        .offset_sec = offset_sec,
        .weekday    = summa_time_weekday_from_days(days),
        .yearday    = (uint16_t)(days - jan1 + 1),
    };
}

bool summa_datetime_to_instant(const SummaDateTime* dt, SummaInstant* out) {
    if (out)
        *out = (SummaInstant){0, 0};
    if (!summa_datetime_is_valid(dt) || !out)
        return false;
    int64_t days = summa_time_days_from_civil(dt->year, dt->month, dt->day);
    int64_t local_sec =
        days * SUMMA_TIME_SEC_PER_DAY + (int64_t)dt->hour * 3600 + (int64_t)dt->minute * 60 + (int64_t)dt->second;
    *out = summa_instant_normalize(local_sec - (int64_t)dt->offset_sec, dt->nsec);
    return true;
}

/* ── RFC 3339 / ISO-8601 Codec ────────────────────────────────────────────── */

size_t summa_time_format_rfc3339(SummaInstant t, int32_t offset_sec, uint8_t frac_digits, char* out, size_t out_cap) {
    if (offset_sec < -86340 || offset_sec > 86340) {
        if (out && out_cap > 0u)
            out[0] = '\0';
        return 0u;
    }
    if (frac_digits > 9u)
        frac_digits = 9u;

    SummaDateTime dt = summa_datetime_from_instant(t, offset_sec);
    if (dt.year < 0 || dt.year > 9999) {
        if (out && out_cap > 0u)
            out[0] = '\0';
        return 0u;
    }

    char   buf[SUMMA_TIME_RFC3339_BUF_SIZE];
    int    n   = snprintf(buf,
                          sizeof(buf),
                          "%04d-%02u-%02uT%02u:%02u:%02u",
                          dt.year,
                          (unsigned)dt.month,
                          (unsigned)dt.day,
                          (unsigned)dt.hour,
                          (unsigned)dt.minute,
                          (unsigned)dt.second);
    size_t pos = (n > 0) ? (size_t)n : 0u;

    if (frac_digits > 0u && pos + 1u + frac_digits < sizeof(buf)) {
        char ns_buf[16];
        snprintf(ns_buf, sizeof(ns_buf), "%09d", dt.nsec);
        buf[pos++] = '.';
        memcpy(buf + pos, ns_buf, frac_digits);
        pos += frac_digits;
        buf[pos] = '\0';
    }

    if (offset_sec == 0) {
        if (pos + 1u < sizeof(buf)) {
            buf[pos++] = 'Z';
            buf[pos]   = '\0';
        }
    } else {
        int32_t abs_off = (offset_sec < 0) ? -offset_sec : offset_sec;
        int32_t oh      = abs_off / 3600;
        int32_t om      = (abs_off % 3600) / 60;
        int     m       = snprintf(buf + pos, sizeof(buf) - pos, "%c%02d:%02d", offset_sec < 0 ? '-' : '+', oh, om);
        if (m > 0)
            pos += (size_t)m;
    }

    return summa_time__copy_out(buf, pos, out, out_cap);
}

bool summa_time_parse_rfc3339(const char* str, size_t len, SummaInstant* out_instant, SummaDateTime* out_dt_or_null) {
    if (out_instant)
        *out_instant = (SummaInstant){0, 0};
    if (!str || len < 20u || !out_instant)
        return false;

    /* YYYY-MM-DD[T|t| ]HH:MM:SS */
    int32_t y = 0, m = 0, d = 0, hh = 0, mm = 0, ss = 0;
    if (!summa_time__parse_u_digits(str + 0u, 4u, &y) || str[4] != '-' ||
        !summa_time__parse_u_digits(str + 5u, 2u, &m) || str[7] != '-' ||
        !summa_time__parse_u_digits(str + 8u, 2u, &d)) {
        return false;
    }
    char sep = str[10];
    if (sep != 'T' && sep != 't' && sep != ' ')
        return false;
    if (!summa_time__parse_u_digits(str + 11u, 2u, &hh) || str[13] != ':' ||
        !summa_time__parse_u_digits(str + 14u, 2u, &mm) || str[16] != ':' ||
        !summa_time__parse_u_digits(str + 17u, 2u, &ss)) {
        return false;
    }

    size_t  pos  = 19u;
    int32_t nsec = 0;
    if (pos < len && str[pos] == '.') {
        pos++;
        if (pos >= len || !summa_time__is_digit(str[pos]))
            return false; /* bare '.' without fractional digits is invalid RFC 3339 */
        int32_t scale = 100000000;
        while (pos < len && summa_time__is_digit(str[pos])) {
            if (scale > 0) {
                nsec += (str[pos] - '0') * scale;
                scale /= 10;
            }
            pos++;
        }
    }

    if (pos >= len)
        return false;

    int32_t offset_sec = 0;
    if (str[pos] == 'Z' || str[pos] == 'z') {
        pos++;
    } else if (str[pos] == '+' || str[pos] == '-') {
        bool neg_off = (str[pos] == '-');
        pos++;
        if (pos + 5u > len || str[pos + 2u] != ':')
            return false;
        int32_t oh = 0, om = 0;
        if (!summa_time__parse_u_digits(str + pos, 2u, &oh) || !summa_time__parse_u_digits(str + pos + 3u, 2u, &om)) {
            return false;
        }
        if (oh > 23 || om > 59)
            return false;
        offset_sec = oh * 3600 + om * 60;
        if (neg_off)
            offset_sec = -offset_sec;
        pos += 5u;
    } else {
        return false;
    }

    if (pos != len)
        return false;

    SummaDateTime dt = {
        .year       = y,
        .month      = (uint8_t)m,
        .day        = (uint8_t)d,
        .hour       = (uint8_t)hh,
        .minute     = (uint8_t)mm,
        .second     = (uint8_t)ss,
        .nsec       = nsec,
        .offset_sec = offset_sec,
    };
    if (!summa_datetime_is_valid(&dt))
        return false;

    int64_t days = summa_time_days_from_civil(dt.year, dt.month, dt.day);
    int64_t jan1 = summa_time_days_from_civil(dt.year, 1u, 1u);
    dt.weekday   = summa_time_weekday_from_days(days);
    dt.yearday   = (uint16_t)(days - jan1 + 1);

    SummaInstant inst;
    if (!summa_datetime_to_instant(&dt, &inst))
        return false;

    *out_instant = inst;
    if (out_dt_or_null)
        *out_dt_or_null = dt;
    return true;
}

/* ── RFC 9110 §5.6.7 HTTP-Date Codec ────────────────────────────────────── */

static const char* const SUMMA_TIME__WDAY_SHORT[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
static const char* const SUMMA_TIME__WDAY_LONG[7]  = {
    "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
static const char* const SUMMA_TIME__MONTH_SHORT[12] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

static int summa_time__parse_month_name(const char* s) {
    for (int i = 0; i < 12; ++i) {
        if (memcmp(s, SUMMA_TIME__MONTH_SHORT[i], 3u) == 0)
            return i + 1;
    }
    return 0;
}

static bool summa_time__match_wday_short(const char* s) {
    for (int i = 0; i < 7; ++i) {
        if (memcmp(s, SUMMA_TIME__WDAY_SHORT[i], 3u) == 0)
            return true;
    }
    return false;
}

static int summa_time__match_wday_long(const char* s, size_t max_len) {
    for (int i = 0; i < 7; ++i) {
        size_t wlen = strlen(SUMMA_TIME__WDAY_LONG[i]);
        if (max_len >= wlen && memcmp(s, SUMMA_TIME__WDAY_LONG[i], wlen) == 0)
            return (int)wlen;
    }
    return 0;
}

size_t summa_time_format_http_date(SummaInstant t, char* out, size_t out_cap) {
    SummaDateTime dt = summa_datetime_from_instant(t, 0);
    if (dt.year < 0 || dt.year > 9999 || dt.weekday > 6u || dt.month < 1u || dt.month > 12u) {
        if (out && out_cap > 0u)
            out[0] = '\0';
        return 0u;
    }
    char buf[SUMMA_TIME_HTTP_DATE_BUF_SIZE];
    int  n = snprintf(buf,
                      sizeof(buf),
                      "%s, %02u %s %04d %02u:%02u:%02u GMT",
                      SUMMA_TIME__WDAY_SHORT[dt.weekday],
                      (unsigned)dt.day,
                      SUMMA_TIME__MONTH_SHORT[dt.month - 1u],
                      dt.year,
                      (unsigned)dt.hour,
                      (unsigned)dt.minute,
                      (unsigned)dt.second);
    return (n > 0) ? summa_time__copy_out(buf, (size_t)n, out, out_cap) : 0u;
}

bool summa_time_parse_http_date(const char* str, size_t len, SummaInstant* out_instant) {
    if (out_instant)
        *out_instant = (SummaInstant){0, 0};
    if (!str || len < 24u || !out_instant)
        return false;

    int32_t y = 0, d = 0, hh = 0, mm = 0, ss = 0;
    int     mon = 0;

    /* 1. IMF-fixdate: "Sun, 06 Nov 1994 08:49:37 GMT" (exact 29 bytes) */
    if (len == 29u && summa_time__match_wday_short(str) && str[3] == ',' && str[4] == ' ' && str[7] == ' ' &&
        str[11] == ' ' && str[16] == ' ' && str[19] == ':' && str[22] == ':' && memcmp(str + 25u, " GMT", 4u) == 0) {
        mon = summa_time__parse_month_name(str + 8u);
        if (mon > 0 && summa_time__parse_u_digits(str + 5u, 2u, &d) && summa_time__parse_u_digits(str + 12u, 4u, &y) &&
            summa_time__parse_u_digits(str + 17u, 2u, &hh) && summa_time__parse_u_digits(str + 20u, 2u, &mm) &&
            summa_time__parse_u_digits(str + 23u, 2u, &ss)) {
            SummaDateTime dt = {.year   = y,
                                .month  = (uint8_t)mon,
                                .day    = (uint8_t)d,
                                .hour   = (uint8_t)hh,
                                .minute = (uint8_t)mm,
                                .second = (uint8_t)ss};
            return summa_datetime_to_instant(&dt, out_instant);
        }
        return false;
    }

    /* 2. ANSI C asctime(): "Sun Nov  6 08:49:37 1994" (exact 24 bytes) */
    if (len == 24u && summa_time__match_wday_short(str) && str[3] == ' ' && str[7] == ' ' && str[10] == ' ' &&
        str[13] == ':' && str[16] == ':' && str[19] == ' ') {
        mon = summa_time__parse_month_name(str + 4u);
        if (mon > 0) {
            bool d_ok = false;
            if (str[8] == ' ') {
                d_ok = summa_time__parse_u_digits(str + 9u, 1u, &d);
            } else {
                d_ok = summa_time__parse_u_digits(str + 8u, 2u, &d);
            }
            if (d_ok && summa_time__parse_u_digits(str + 11u, 2u, &hh) &&
                summa_time__parse_u_digits(str + 14u, 2u, &mm) && summa_time__parse_u_digits(str + 17u, 2u, &ss) &&
                summa_time__parse_u_digits(str + 20u, 4u, &y)) {
                SummaDateTime dt = {.year   = y,
                                    .month  = (uint8_t)mon,
                                    .day    = (uint8_t)d,
                                    .hour   = (uint8_t)hh,
                                    .minute = (uint8_t)mm,
                                    .second = (uint8_t)ss};
                return summa_datetime_to_instant(&dt, out_instant);
            }
        }
        return false;
    }

    /* 3. Obsolete RFC 850: "Sunday, 06-Nov-94 08:49:37 GMT" */
    int wlen = summa_time__match_wday_long(str, len);
    if (wlen > 0 && len == (size_t)wlen + 24u && str[wlen] == ',' && str[wlen + 1] == ' ') {
        const char* p  = str + wlen + 2;
        int32_t     yy = 0;
        if (p[2] == '-' && p[6] == '-' && p[9] == ' ' && p[12] == ':' && p[15] == ':' &&
            memcmp(p + 18u, " GMT", 4u) == 0) {
            mon = summa_time__parse_month_name(p + 3u);
            if (mon > 0 && summa_time__parse_u_digits(p, 2u, &d) && summa_time__parse_u_digits(p + 7u, 2u, &yy) &&
                summa_time__parse_u_digits(p + 10u, 2u, &hh) && summa_time__parse_u_digits(p + 13u, 2u, &mm) &&
                summa_time__parse_u_digits(p + 16u, 2u, &ss)) {
                y                = (yy < 70) ? (2000 + yy) : (1900 + yy);
                SummaDateTime dt = {.year   = y,
                                    .month  = (uint8_t)mon,
                                    .day    = (uint8_t)d,
                                    .hour   = (uint8_t)hh,
                                    .minute = (uint8_t)mm,
                                    .second = (uint8_t)ss};
                return summa_datetime_to_instant(&dt, out_instant);
            }
        }
    }

    return false;
}

#endif /* SUMMA_TIME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_TIME_IMPLEMENTATION */
