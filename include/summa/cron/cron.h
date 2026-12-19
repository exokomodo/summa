#ifndef SUMMA_CRON_H
#define SUMMA_CRON_H

/*
 * summa/cron/cron.h — Self-contained 5/6-field cron expression parser,
 * fast calendar jumper (next/prev/next_n), and UTC ISO-8601 helpers.
 *
 * Zero external dependencies. C23.
 * Define SUMMA_CRON_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_CRON_OK = 0,
    SUMMA_CRON_ERR_INVALID_ARG,
    SUMMA_CRON_ERR_SYNTAX,
    SUMMA_CRON_ERR_RANGE,
    SUMMA_CRON_ERR_NO_MATCH,
} SummaCronError;

typedef struct {
    int32_t year;
    uint8_t month;   /* 1..12 */
    uint8_t day;     /* 1..31 */
    uint8_t hour;    /* 0..23 */
    uint8_t minute;  /* 0..59 */
    uint8_t second;  /* 0..59 */
    uint8_t weekday; /* 0 = Sunday .. 6 = Saturday */
} SummaCronDateTime;

typedef struct {
    uint64_t seconds;
    uint64_t minutes;
    uint32_t hours;
    uint32_t dom;
    uint16_t months;
    uint8_t  dow;
    bool     has_seconds;
    bool     dom_restricted;
    bool     dow_restricted;
    bool     dom_last_day;
    bool     dow_has_last;
    uint8_t  dow_last_mask;
    bool     dow_has_nth;
    uint8_t  dow_nth_mask[5];
} SummaCronExpr;

/* ── API ──────────────────────────────────────────────────────────────────── */

const char* summa_cron_error_str(SummaCronError err);

SummaCronError summa_cron_parse(const char* expr, size_t len, SummaCronExpr* out);
SummaCronError summa_cron_parse_cstr(const char* expr, SummaCronExpr* out);
SummaCronError summa_cron_parse_ex(const char* expr, size_t len, bool allow_seconds, SummaCronExpr* out);

SummaCronDateTime summa_cron_datetime_from_unix(int64_t unix_sec);
int64_t           summa_cron_datetime_to_unix(const SummaCronDateTime* dt);

bool summa_cron_matches_datetime(const SummaCronExpr* expr, const SummaCronDateTime* dt);
bool summa_cron_matches_unix(const SummaCronExpr* expr, int64_t unix_sec);

SummaCronError summa_cron_next(const SummaCronExpr* expr, int64_t after_unix_sec, int64_t* out_unix_sec);
SummaCronError summa_cron_prev(const SummaCronExpr* expr, int64_t before_unix_sec, int64_t* out_unix_sec);
SummaCronError
summa_cron_next_n(const SummaCronExpr* expr, int64_t after_unix_sec, int64_t* out_arr, size_t n, size_t* out_count);

size_t summa_cron_format_iso8601(int64_t unix_sec, char* buf, size_t cap);
bool   summa_cron_parse_iso8601(const char* s, size_t len, int64_t* out_unix_sec);

#endif /* SUMMA_CRON_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_CRON_IMPLEMENTATION
#ifndef SUMMA_CRON_IMPLEMENTATION_ONCE
#define SUMMA_CRON_IMPLEMENTATION_ONCE

#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

/* ── Helpers & Civil Calendar Math (Howard Hinnant) ───────────────────────── */

const char* summa_cron_error_str(SummaCronError err) {
    switch (err) {
    case SUMMA_CRON_OK:
        return "ok";
    case SUMMA_CRON_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_CRON_ERR_SYNTAX:
        return "invalid cron syntax";
    case SUMMA_CRON_ERR_RANGE:
        return "cron field value out of range";
    case SUMMA_CRON_ERR_NO_MATCH:
        return "no matching timestamp within 400 years";
    }
    return "unknown error";
}

static bool summa_cron__is_ws(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static bool summa_cron__is_digit(char c) {
    return c >= '0' && c <= '9';
}

static unsigned char summa_cron__upper(unsigned char c) {
    return (c >= 'a' && c <= 'z') ? (unsigned char)(c - ('a' - 'A')) : c;
}

static bool summa_cron__eq_ci(const char* a, size_t alen, const char* b) {
    size_t blen = strlen(b);
    if (alen != blen) {
        return false;
    }
    for (size_t i = 0u; i < alen; ++i) {
        if (summa_cron__upper((unsigned char)a[i]) != summa_cron__upper((unsigned char)b[i])) {
            return false;
        }
    }
    return true;
}

static bool summa_cron__is_leap_year(int32_t y) {
    return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
}

static uint8_t summa_cron__days_in_month(int32_t y, uint8_t m) {
    static const uint8_t DIM[12] = {31u, 28u, 31u, 30u, 31u, 30u, 31u, 31u, 30u, 31u, 30u, 31u};
    if (m < 1u || m > 12u) {
        return 30u;
    }
    if (m == 2u && summa_cron__is_leap_year(y)) {
        return 29u;
    }
    return DIM[m - 1u];
}

static int64_t summa_cron__days_from_civil(int32_t y, uint8_t m, uint8_t d) {
    int64_t  yr  = (int64_t)y - (m <= 2u ? 1 : 0);
    int64_t  era = (yr >= 0 ? yr : yr - 399) / 400;
    uint64_t yoe = (uint64_t)(yr - era * 400);
    uint64_t mp  = (uint64_t)(m > 2u ? (m - 3u) : (m + 9u));
    uint64_t doy = (153u * mp + 2u) / 5u + (uint64_t)d - 1u;
    uint64_t doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return era * 146097 + (int64_t)doe - 719468;
}

static void summa_cron__civil_from_days(int64_t z, int32_t* oy, uint8_t* om, uint8_t* od) {
    z += 719468;
    int64_t  era = (z >= 0 ? z : z - 146096) / 146097;
    uint64_t doe = (uint64_t)(z - era * 146097);
    uint64_t yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    int64_t  y   = (int64_t)yoe + era * 400;
    uint64_t doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    uint64_t mp  = (5u * doy + 2u) / 153u;
    uint64_t d   = doy - (153u * mp + 2u) / 5u + 1u;
    uint64_t m   = (mp < 10u) ? (mp + 3u) : (mp - 9u);
    y += (m <= 2u ? 1 : 0);
    *oy = (int32_t)y;
    *om = (uint8_t)m;
    *od = (uint8_t)d;
}

static uint8_t summa_cron__weekday_from_days(int64_t z) {
    return (uint8_t)(z >= -4 ? (z + 4) % 7 : (z + 5) % 7 + 6);
}

SummaCronDateTime summa_cron_datetime_from_unix(int64_t unix_sec) {
    int64_t days = unix_sec / 86400;
    int64_t rem  = unix_sec % 86400;
    if (rem < 0) {
        rem += 86400;
        --days;
    }
    SummaCronDateTime dt = {0};
    summa_cron__civil_from_days(days, &dt.year, &dt.month, &dt.day);
    dt.hour = (uint8_t)(rem / 3600);
    rem %= 3600;
    dt.minute  = (uint8_t)(rem / 60);
    dt.second  = (uint8_t)(rem % 60);
    dt.weekday = summa_cron__weekday_from_days(days);
    return dt;
}

int64_t summa_cron_datetime_to_unix(const SummaCronDateTime* dt) {
    int64_t days = summa_cron__days_from_civil(dt->year, dt->month, dt->day);
    return days * 86400 + (int64_t)dt->hour * 3600 + (int64_t)dt->minute * 60 + (int64_t)dt->second;
}

/* ── Field Parsing ────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_CRON_F_SEC = 0,
    SUMMA_CRON_F_MIN,
    SUMMA_CRON_F_HOUR,
    SUMMA_CRON_F_DOM,
    SUMMA_CRON_F_MONTH,
    SUMMA_CRON_F_DOW,
} SummaCronFieldKind;

static bool summa_cron__parse_uint(const char* s, size_t len, int* out) {
    if (len == 0u || len > 5u) {
        return false;
    }
    int v = 0;
    for (size_t i = 0u; i < len; ++i) {
        if (!summa_cron__is_digit(s[i])) {
            return false;
        }
        v = v * 10 + (s[i] - '0');
    }
    *out = v;
    return true;
}

static bool summa_cron__parse_name(const char* s, size_t len, SummaCronFieldKind kind, int* out) {
    if (kind == SUMMA_CRON_F_MONTH) {
        static const char* const MONTHS[12] = {
            "JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
        for (int i = 0; i < 12; ++i) {
            if (summa_cron__eq_ci(s, len, MONTHS[i])) {
                *out = i + 1;
                return true;
            }
        }
    } else if (kind == SUMMA_CRON_F_DOW) {
        static const char* const DAYS[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
        for (int i = 0; i < 7; ++i) {
            if (summa_cron__eq_ci(s, len, DAYS[i])) {
                *out = i;
                return true;
            }
        }
    }
    return false;
}

static SummaCronError summa_cron__parse_atom(const char* s, size_t len, SummaCronFieldKind kind, int* out) {
    if (summa_cron__parse_name(s, len, kind, out)) {
        return SUMMA_CRON_OK;
    }
    if (!summa_cron__parse_uint(s, len, out)) {
        return SUMMA_CRON_ERR_SYNTAX;
    }
    return SUMMA_CRON_OK;
}

static void summa_cron__set_bit(SummaCronExpr* expr, SummaCronFieldKind kind, int v) {
    switch (kind) {
    case SUMMA_CRON_F_SEC:
        expr->seconds |= (UINT64_C(1) << v);
        break;
    case SUMMA_CRON_F_MIN:
        expr->minutes |= (UINT64_C(1) << v);
        break;
    case SUMMA_CRON_F_HOUR:
        expr->hours |= (UINT32_C(1) << v);
        break;
    case SUMMA_CRON_F_DOM:
        expr->dom |= (UINT32_C(1) << v);
        break;
    case SUMMA_CRON_F_MONTH:
        expr->months |= (uint16_t)(1u << v);
        break;
    case SUMMA_CRON_F_DOW:
        expr->dow |= (uint8_t)(1u << (v == 7 ? 0 : v));
        break;
    }
}

static SummaCronError
summa_cron__parse_field(const char* s, size_t len, SummaCronFieldKind kind, SummaCronExpr* expr) {
    if (len == 0u) {
        return SUMMA_CRON_ERR_SYNTAX;
    }
    int fmin = 0;
    int fmax = 59;
    switch (kind) {
    case SUMMA_CRON_F_SEC:
    case SUMMA_CRON_F_MIN:
        fmin = 0;
        fmax = 59;
        break;
    case SUMMA_CRON_F_HOUR:
        fmin = 0;
        fmax = 23;
        break;
    case SUMMA_CRON_F_DOM:
        fmin = 1;
        fmax = 31;
        break;
    case SUMMA_CRON_F_MONTH:
        fmin = 1;
        fmax = 12;
        break;
    case SUMMA_CRON_F_DOW:
        fmin = 0;
        fmax = 7;
        break;
    }

    if (len == 1u && (s[0] == '*' || (s[0] == '?' && (kind == SUMMA_CRON_F_DOM || kind == SUMMA_CRON_F_DOW)))) {
        for (int v = fmin; v <= fmax; ++v) {
            summa_cron__set_bit(expr, kind, v);
        }
        return SUMMA_CRON_OK;
    }
    if (kind == SUMMA_CRON_F_DOM) {
        expr->dom_restricted = true;
    } else if (kind == SUMMA_CRON_F_DOW) {
        expr->dow_restricted = true;
    }

    size_t start = 0u;
    for (size_t i = 0u; i <= len; ++i) {
        if (i == len || s[i] == ',') {
            const char* part = s + start;
            size_t      plen = i - start;
            if (plen == 0u) {
                return SUMMA_CRON_ERR_SYNTAX;
            }

            /* DOM 'L' (last day of month). */
            if (kind == SUMMA_CRON_F_DOM && plen == 1u && summa_cron__upper((unsigned char)part[0]) == 'L') {
                expr->dom_last_day = true;
                start              = i + 1u;
                continue;
            }

            /* DOW '<dow>L' (last weekday of month). */
            if (kind == SUMMA_CRON_F_DOW && plen >= 2u && summa_cron__upper((unsigned char)part[plen - 1u]) == 'L') {
                int            dw  = 0;
                SummaCronError err = summa_cron__parse_atom(part, plen - 1u, kind, &dw);
                if (err != SUMMA_CRON_OK) {
                    return err;
                }
                if (dw < 0 || dw > 7) {
                    return SUMMA_CRON_ERR_RANGE;
                }
                expr->dow_has_last = true;
                expr->dow_last_mask |= (uint8_t)(1u << (dw == 7 ? 0 : dw));
                start = i + 1u;
                continue;
            }

            /* DOW '<dow>#<1..5>' (Nth weekday of month). */
            if (kind == SUMMA_CRON_F_DOW) {
                size_t hash = SIZE_MAX;
                for (size_t k = 0u; k < plen; ++k) {
                    if (part[k] == '#') {
                        hash = k;
                        break;
                    }
                }
                if (hash != SIZE_MAX) {
                    int            dw  = 0;
                    int            nth = 0;
                    SummaCronError err = summa_cron__parse_atom(part, hash, kind, &dw);
                    if (err != SUMMA_CRON_OK) {
                        return err;
                    }
                    if (!summa_cron__parse_uint(part + hash + 1u, plen - hash - 1u, &nth)) {
                        return SUMMA_CRON_ERR_SYNTAX;
                    }
                    if (dw < 0 || dw > 7 || nth < 1 || nth > 5) {
                        return SUMMA_CRON_ERR_RANGE;
                    }
                    expr->dow_has_nth = true;
                    expr->dow_nth_mask[nth - 1] |= (uint8_t)(1u << (dw == 7 ? 0 : dw));
                    start = i + 1u;
                    continue;
                }
            }

            /* Split optional '/step'. */
            size_t slash = SIZE_MAX;
            for (size_t k = 0u; k < plen; ++k) {
                if (part[k] == '/') {
                    if (slash != SIZE_MAX) {
                        return SUMMA_CRON_ERR_SYNTAX;
                    }
                    slash = k;
                }
            }
            const char* range_p   = part;
            size_t      range_len = (slash == SIZE_MAX) ? plen : slash;
            int         step      = 1;
            if (slash != SIZE_MAX) {
                if (!summa_cron__parse_uint(part + slash + 1u, plen - slash - 1u, &step) || step <= 0) {
                    return SUMMA_CRON_ERR_RANGE;
                }
            }
            if (range_len == 0u) {
                return SUMMA_CRON_ERR_SYNTAX;
            }

            int lo = fmin;
            int hi = fmax;
            if (range_len == 1u &&
                (range_p[0] == '*' || (range_p[0] == '?' && (kind == SUMMA_CRON_F_DOM || kind == SUMMA_CRON_F_DOW)))) {
                /* Keep [fmin, fmax]. */
            } else {
                size_t dash = SIZE_MAX;
                for (size_t k = 0u; k < range_len; ++k) {
                    if (range_p[k] == '-') {
                        if (dash != SIZE_MAX) {
                            return SUMMA_CRON_ERR_SYNTAX;
                        }
                        dash = k;
                    }
                }
                if (dash == SIZE_MAX) {
                    SummaCronError err = summa_cron__parse_atom(range_p, range_len, kind, &lo);
                    if (err != SUMMA_CRON_OK) {
                        return err;
                    }
                    if (lo < fmin || lo > fmax) {
                        return SUMMA_CRON_ERR_RANGE;
                    }
                    hi = (slash != SIZE_MAX) ? fmax : lo;
                } else {
                    SummaCronError err = summa_cron__parse_atom(range_p, dash, kind, &lo);
                    if (err != SUMMA_CRON_OK) {
                        return err;
                    }
                    err = summa_cron__parse_atom(range_p + dash + 1u, range_len - dash - 1u, kind, &hi);
                    if (err != SUMMA_CRON_OK) {
                        return err;
                    }
                    if (lo < fmin || lo > fmax || hi < fmin || hi > fmax || lo > hi) {
                        return SUMMA_CRON_ERR_RANGE;
                    }
                }
            }

            for (int v = lo; v <= hi; v += step) {
                summa_cron__set_bit(expr, kind, v);
            }
            start = i + 1u;
        }
    }
    return SUMMA_CRON_OK;
}

SummaCronError summa_cron_parse_ex(const char* expr, size_t len, bool allow_seconds, SummaCronExpr* out) {
    if (!out || (!expr && len > 0u)) {
        return SUMMA_CRON_ERR_INVALID_ARG;
    }
    *out = (SummaCronExpr){0};

    while (len > 0u && summa_cron__is_ws(*expr)) {
        ++expr;
        --len;
    }
    while (len > 0u && summa_cron__is_ws(expr[len - 1u])) {
        --len;
    }
    if (len == 0u) {
        return SUMMA_CRON_ERR_SYNTAX;
    }

    if (expr[0] == '@') {
        const char* expanded = nullptr;
        if (summa_cron__eq_ci(expr, len, "@yearly") || summa_cron__eq_ci(expr, len, "@annually")) {
            expanded = "0 0 1 1 *";
        } else if (summa_cron__eq_ci(expr, len, "@monthly")) {
            expanded = "0 0 1 * *";
        } else if (summa_cron__eq_ci(expr, len, "@weekly")) {
            expanded = "0 0 * * 0";
        } else if (summa_cron__eq_ci(expr, len, "@daily") || summa_cron__eq_ci(expr, len, "@midnight")) {
            expanded = "0 0 * * *";
        } else if (summa_cron__eq_ci(expr, len, "@hourly")) {
            expanded = "0 * * * *";
        } else {
            return SUMMA_CRON_ERR_SYNTAX;
        }
        return summa_cron_parse_ex(expanded, strlen(expanded), false, out);
    }

    const char* fields[6];
    size_t      flens[6];
    size_t      fcount = 0u;
    size_t      i      = 0u;
    while (i < len) {
        while (i < len && summa_cron__is_ws(expr[i])) {
            ++i;
        }
        if (i >= len) {
            break;
        }
        if (fcount >= 6u) {
            return SUMMA_CRON_ERR_SYNTAX;
        }
        size_t start = i;
        while (i < len && !summa_cron__is_ws(expr[i])) {
            ++i;
        }
        fields[fcount] = expr + start;
        flens[fcount]  = i - start;
        ++fcount;
    }

    if (fcount != 5u && !(allow_seconds && fcount == 6u)) {
        return SUMMA_CRON_ERR_SYNTAX;
    }

    size_t off = 0u;
    if (fcount == 6u) {
        out->has_seconds   = true;
        SummaCronError err = summa_cron__parse_field(fields[0], flens[0], SUMMA_CRON_F_SEC, out);
        if (err != SUMMA_CRON_OK) {
            return err;
        }
        off = 1u;
    } else {
        out->seconds = UINT64_C(1); /* Default second = 0. */
    }

    static const SummaCronFieldKind KINDS[5] = {
        SUMMA_CRON_F_MIN, SUMMA_CRON_F_HOUR, SUMMA_CRON_F_DOM, SUMMA_CRON_F_MONTH, SUMMA_CRON_F_DOW};
    for (size_t k = 0u; k < 5u; ++k) {
        SummaCronError err = summa_cron__parse_field(fields[off + k], flens[off + k], KINDS[k], out);
        if (err != SUMMA_CRON_OK) {
            return err;
        }
    }
    return SUMMA_CRON_OK;
}

SummaCronError summa_cron_parse(const char* expr, size_t len, SummaCronExpr* out) {
    return summa_cron_parse_ex(expr, len, false, out);
}

SummaCronError summa_cron_parse_cstr(const char* expr, SummaCronExpr* out) {
    if (!expr || !out) {
        return SUMMA_CRON_ERR_INVALID_ARG;
    }
    return summa_cron_parse_ex(expr, strlen(expr), false, out);
}

/* ── Matching & Calendar Jumping ──────────────────────────────────────────── */

static bool summa_cron__day_matches(const SummaCronExpr* expr, int32_t y, uint8_t m, uint8_t d) {
    uint8_t dim       = summa_cron__days_in_month(y, m);
    bool    dom_match = ((expr->dom & (UINT32_C(1) << d)) != 0u) || (expr->dom_last_day && d == dim);

    int64_t days      = summa_cron__days_from_civil(y, m, d);
    uint8_t wd        = summa_cron__weekday_from_days(days);
    bool    dow_match = ((expr->dow & (1u << wd)) != 0u);
    if (!dow_match && expr->dow_has_last && d + 7u > dim && (expr->dow_last_mask & (1u << wd)) != 0u) {
        dow_match = true;
    }
    if (!dow_match && expr->dow_has_nth && (expr->dow_nth_mask[(d - 1u) / 7u] & (1u << wd)) != 0u) {
        dow_match = true;
    }

    if (expr->dom_restricted && expr->dow_restricted) {
        return dom_match || dow_match; /* POSIX Vixie-cron OR rule. */
    }
    if (expr->dom_restricted) {
        return dom_match;
    }
    if (expr->dow_restricted) {
        return dow_match;
    }
    return true;
}

bool summa_cron_matches_datetime(const SummaCronExpr* expr, const SummaCronDateTime* dt) {
    if (!expr || !dt) {
        return false;
    }
    if (dt->month < 1u || dt->month > 12u || dt->day < 1u ||
        dt->day > summa_cron__days_in_month(dt->year, dt->month) || dt->hour > 23u || dt->minute > 59u ||
        dt->second > 59u) {
        return false;
    }
    if ((expr->months & (1u << dt->month)) == 0u) {
        return false;
    }
    if (!summa_cron__day_matches(expr, dt->year, dt->month, dt->day)) {
        return false;
    }
    if ((expr->hours & (UINT32_C(1) << dt->hour)) == 0u) {
        return false;
    }
    if ((expr->minutes & (UINT64_C(1) << dt->minute)) == 0u) {
        return false;
    }
    return (expr->seconds & (UINT64_C(1) << dt->second)) != 0u;
}

bool summa_cron_matches_unix(const SummaCronExpr* expr, int64_t unix_sec) {
    SummaCronDateTime dt = summa_cron_datetime_from_unix(unix_sec);
    return summa_cron_matches_datetime(expr, &dt);
}

static void summa_cron__inc_day(SummaCronDateTime* dt) {
    uint8_t dim = summa_cron__days_in_month(dt->year, dt->month);
    if (dt->day < dim) {
        dt->day++;
    } else {
        dt->day = 1u;
        if (dt->month < 12u) {
            dt->month++;
        } else {
            dt->month = 1u;
            dt->year++;
        }
    }
}

static void summa_cron__dec_day(SummaCronDateTime* dt) {
    if (dt->day > 1u) {
        dt->day--;
    } else {
        if (dt->month > 1u) {
            dt->month--;
        } else {
            dt->month = 12u;
            dt->year--;
        }
        dt->day = summa_cron__days_in_month(dt->year, dt->month);
    }
}

SummaCronError summa_cron_next(const SummaCronExpr* expr, int64_t after_unix_sec, int64_t* out_unix_sec) {
    if (!expr || !out_unix_sec) {
        return SUMMA_CRON_ERR_INVALID_ARG;
    }
    if (after_unix_sec == INT64_MAX) {
        return SUMMA_CRON_ERR_NO_MATCH;
    }
    SummaCronDateTime dt         = summa_cron_datetime_from_unix(after_unix_sec + 1);
    int32_t           limit_year = dt.year + 400;

    while (dt.year <= limit_year) {
        if ((expr->months & (1u << dt.month)) == 0u) {
            if (dt.month < 12u) {
                dt.month++;
            } else {
                dt.month = 1u;
                dt.year++;
            }
            dt.day    = 1u;
            dt.hour   = 0u;
            dt.minute = 0u;
            dt.second = 0u;
            continue;
        }
        if (!summa_cron__day_matches(expr, dt.year, dt.month, dt.day)) {
            summa_cron__inc_day(&dt);
            dt.hour   = 0u;
            dt.minute = 0u;
            dt.second = 0u;
            continue;
        }
        if ((expr->hours & (UINT32_C(1) << dt.hour)) == 0u) {
            if (dt.hour < 23u) {
                dt.hour++;
            } else {
                dt.hour = 0u;
                summa_cron__inc_day(&dt);
            }
            dt.minute = 0u;
            dt.second = 0u;
            continue;
        }
        if ((expr->minutes & (UINT64_C(1) << dt.minute)) == 0u) {
            if (dt.minute < 59u) {
                dt.minute++;
            } else {
                dt.minute = 0u;
                if (dt.hour < 23u) {
                    dt.hour++;
                } else {
                    dt.hour = 0u;
                    summa_cron__inc_day(&dt);
                }
            }
            dt.second = 0u;
            continue;
        }
        if ((expr->seconds & (UINT64_C(1) << dt.second)) == 0u) {
            if (dt.second < 59u) {
                dt.second++;
            } else {
                dt.second = 0u;
                if (dt.minute < 59u) {
                    dt.minute++;
                } else {
                    dt.minute = 0u;
                    if (dt.hour < 23u) {
                        dt.hour++;
                    } else {
                        dt.hour = 0u;
                        summa_cron__inc_day(&dt);
                    }
                }
            }
            continue;
        }
        *out_unix_sec = summa_cron_datetime_to_unix(&dt);
        return SUMMA_CRON_OK;
    }
    return SUMMA_CRON_ERR_NO_MATCH;
}

SummaCronError summa_cron_prev(const SummaCronExpr* expr, int64_t before_unix_sec, int64_t* out_unix_sec) {
    if (!expr || !out_unix_sec) {
        return SUMMA_CRON_ERR_INVALID_ARG;
    }
    if (before_unix_sec == INT64_MIN) {
        return SUMMA_CRON_ERR_NO_MATCH;
    }
    SummaCronDateTime dt         = summa_cron_datetime_from_unix(before_unix_sec - 1);
    int32_t           limit_year = dt.year - 400;

    while (dt.year >= limit_year) {
        if ((expr->months & (1u << dt.month)) == 0u) {
            if (dt.month > 1u) {
                dt.month--;
            } else {
                dt.month = 12u;
                dt.year--;
            }
            dt.day    = summa_cron__days_in_month(dt.year, dt.month);
            dt.hour   = 23u;
            dt.minute = 59u;
            dt.second = 59u;
            continue;
        }
        if (!summa_cron__day_matches(expr, dt.year, dt.month, dt.day)) {
            summa_cron__dec_day(&dt);
            dt.hour   = 23u;
            dt.minute = 59u;
            dt.second = 59u;
            continue;
        }
        if ((expr->hours & (UINT32_C(1) << dt.hour)) == 0u) {
            if (dt.hour > 0u) {
                dt.hour--;
            } else {
                dt.hour = 23u;
                summa_cron__dec_day(&dt);
            }
            dt.minute = 59u;
            dt.second = 59u;
            continue;
        }
        if ((expr->minutes & (UINT64_C(1) << dt.minute)) == 0u) {
            if (dt.minute > 0u) {
                dt.minute--;
            } else {
                dt.minute = 59u;
                if (dt.hour > 0u) {
                    dt.hour--;
                } else {
                    dt.hour = 23u;
                    summa_cron__dec_day(&dt);
                }
            }
            dt.second = 59u;
            continue;
        }
        if ((expr->seconds & (UINT64_C(1) << dt.second)) == 0u) {
            if (dt.second > 0u) {
                dt.second--;
            } else {
                dt.second = 59u;
                if (dt.minute > 0u) {
                    dt.minute--;
                } else {
                    dt.minute = 59u;
                    if (dt.hour > 0u) {
                        dt.hour--;
                    } else {
                        dt.hour = 23u;
                        summa_cron__dec_day(&dt);
                    }
                }
            }
            continue;
        }
        *out_unix_sec = summa_cron_datetime_to_unix(&dt);
        return SUMMA_CRON_OK;
    }
    return SUMMA_CRON_ERR_NO_MATCH;
}

SummaCronError
summa_cron_next_n(const SummaCronExpr* expr, int64_t after_unix_sec, int64_t* out_arr, size_t n, size_t* out_count) {
    if (!expr || (!out_arr && n > 0u)) {
        return SUMMA_CRON_ERR_INVALID_ARG;
    }
    size_t         produced = 0u;
    int64_t        cur      = after_unix_sec;
    SummaCronError err      = SUMMA_CRON_OK;
    for (size_t i = 0u; i < n; ++i) {
        int64_t next = 0;
        err          = summa_cron_next(expr, cur, &next);
        if (err != SUMMA_CRON_OK) {
            break;
        }
        out_arr[produced++] = next;
        cur                 = next;
    }
    if (out_count) {
        *out_count = produced;
    }
    return produced == n ? SUMMA_CRON_OK : err;
}

/* ── ISO-8601 UTC Formatting & Parsing ────────────────────────────────────── */

size_t summa_cron_format_iso8601(int64_t unix_sec, char* buf, size_t cap) {
    SummaCronDateTime dt = summa_cron_datetime_from_unix(unix_sec);
    char              tmp[64];
    int               n = snprintf(tmp,
                                   sizeof(tmp),
                                   "%04" PRId32 "-%02u-%02uT%02u:%02u:%02uZ",
                                   dt.year,
                                   (unsigned)dt.month,
                                   (unsigned)dt.day,
                                   (unsigned)dt.hour,
                                   (unsigned)dt.minute,
                                   (unsigned)dt.second);
    if (n <= 0) {
        return 0u;
    }
    size_t need = (size_t)n;
    if (buf && cap > 0u) {
        size_t copy = (need < cap - 1u) ? need : (cap - 1u);
        memcpy(buf, tmp, copy);
        buf[copy] = '\0';
    }
    return need;
}

bool summa_cron_parse_iso8601(const char* s, size_t len, int64_t* out_unix_sec) {
    if (!s || !out_unix_sec || len != 20u) {
        return false;
    }
    if (s[4] != '-' || s[7] != '-' || (s[10] != 'T' && s[10] != 't' && s[10] != ' ') || s[13] != ':' || s[16] != ':' ||
        (s[19] != 'Z' && s[19] != 'z')) {
        return false;
    }
    int y = 0, m = 0, d = 0, hh = 0, mm = 0, ss = 0;
    if (!summa_cron__parse_uint(s, 4u, &y) || !summa_cron__parse_uint(s + 5u, 2u, &m) ||
        !summa_cron__parse_uint(s + 8u, 2u, &d) || !summa_cron__parse_uint(s + 11u, 2u, &hh) ||
        !summa_cron__parse_uint(s + 14u, 2u, &mm) || !summa_cron__parse_uint(s + 17u, 2u, &ss)) {
        return false;
    }
    if (m < 1 || m > 12 || d < 1 || d > (int)summa_cron__days_in_month((int32_t)y, (uint8_t)m) || hh > 23 || mm > 59 ||
        ss > 59) {
        return false;
    }
    SummaCronDateTime dt = {
        .year   = (int32_t)y,
        .month  = (uint8_t)m,
        .day    = (uint8_t)d,
        .hour   = (uint8_t)hh,
        .minute = (uint8_t)mm,
        .second = (uint8_t)ss,
    };
    *out_unix_sec = summa_cron_datetime_to_unix(&dt);
    return true;
}

#endif /* SUMMA_CRON_IMPLEMENTATION_ONCE */
#endif /* SUMMA_CRON_IMPLEMENTATION */
