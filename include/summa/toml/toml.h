#ifndef SUMMA_TOML_H
#define SUMMA_TOML_H

/*
 * summa/toml/toml.h — Strict TOML v1.0.0 parser, typed DOM/builder, and
 *                     round-trip serializer.
 *
 * Single-file STB-style C23 library. Zero external dependencies.
 * Define SUMMA_TOML_IMPLEMENTATION in exactly one translation unit before
 * including this header.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef SUMMA_TOML_DEFAULT_MAX_DEPTH
#define SUMMA_TOML_DEFAULT_MAX_DEPTH 128u
#endif

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_TOML_STRING = 0,
    SUMMA_TOML_INT,
    SUMMA_TOML_FLOAT,
    SUMMA_TOML_BOOL,
    SUMMA_TOML_DATETIME,
    SUMMA_TOML_ARRAY,
    SUMMA_TOML_TABLE,
} SummaTomlType;

typedef enum {
    SUMMA_TOML_DT_OFFSET_DATETIME = 0,
    SUMMA_TOML_DT_LOCAL_DATETIME,
    SUMMA_TOML_DT_LOCAL_DATE,
    SUMMA_TOML_DT_LOCAL_TIME,
} SummaTomlDateTimeKind;

typedef struct {
    SummaTomlDateTimeKind kind;
    int32_t               year;
    uint8_t               month;
    uint8_t               day;
    uint8_t               hour;
    uint8_t               minute;
    uint8_t               second;
    uint32_t              nanosecond;
    int16_t               offset_minutes;
    bool                  offset_z;
} SummaTomlDateTime;

typedef enum {
    SUMMA_TOML_TBL_OPEN = 0,
    SUMMA_TOML_TBL_EXPLICIT,
    SUMMA_TOML_TBL_DOTTED,
    SUMMA_TOML_TBL_INLINE,
} SummaTomlTableOrigin;

typedef struct SummaTomlValue  SummaTomlValue;
typedef struct SummaTomlMember SummaTomlMember;

typedef struct {
    char*  data;
    size_t len;
} SummaTomlString;

typedef struct {
    SummaTomlValue* items;
    size_t          len;
    size_t          cap;
    bool            is_array_of_tables;
} SummaTomlArray;

typedef struct {
    SummaTomlMember*     entries;
    size_t               len;
    size_t               cap;
    SummaTomlTableOrigin origin;
} SummaTomlTable;

struct SummaTomlValue {
    SummaTomlType type;
    union {
        SummaTomlString   string;
        int64_t           integer;
        double            floating;
        bool              boolean;
        SummaTomlDateTime datetime;
        SummaTomlArray    array;
        SummaTomlTable    table;
    } as;
};

struct SummaTomlMember {
    char*          key;
    size_t         key_len;
    SummaTomlValue value;
};

typedef struct {
    size_t offset;
    size_t line;
    size_t col;
    char   message[160];
} SummaTomlError;

typedef struct {
    bool           ok;
    SummaTomlValue value;
    SummaTomlError error;
} SummaTomlResult;

typedef struct {
    size_t max_depth;
} SummaTomlParseOptions;

typedef struct {
    bool   ok;
    char*  data;
    size_t len;
} SummaTomlStringResult;

/* ── Parser API ───────────────────────────────────────────────────────────── */

SummaTomlParseOptions summa_toml_default_parse_options(void);
SummaTomlResult       summa_toml_parse_opts(const char* input, size_t len, const SummaTomlParseOptions* opts);
SummaTomlResult       summa_toml_parse(const char* input, size_t len);
SummaTomlResult       summa_toml_parse_cstr(const char* input);
SummaTomlResult       summa_toml_parse_file(const char* path, const SummaTomlParseOptions* opts);

/* ── Constructors, Query, Mutation & Free ─────────────────────────────────── */

SummaTomlValue summa_toml_string(const char* str);
SummaTomlValue summa_toml_string_n(const char* str, size_t len);
SummaTomlValue summa_toml_int(int64_t value);
SummaTomlValue summa_toml_float(double value);
SummaTomlValue summa_toml_bool(bool value);
SummaTomlValue summa_toml_datetime(SummaTomlDateTime dt);
SummaTomlValue summa_toml_array(void);
SummaTomlValue summa_toml_table(void);

void           summa_toml_free(SummaTomlValue* val);
SummaTomlValue summa_toml_clone(const SummaTomlValue* val, bool* ok);
bool           summa_toml_equals(const SummaTomlValue* a, const SummaTomlValue* b);

/* ── DateTime Helpers ─────────────────────────────────────────────────────── */

bool   summa_toml_datetime_equals(const SummaTomlDateTime* a, const SummaTomlDateTime* b);
size_t summa_toml_datetime_format(const SummaTomlDateTime* dt, char* buf, size_t cap);
bool   summa_toml_datetime_parse(const char* str, size_t len, SummaTomlDateTime* out);

/* ── Array & Table Helpers ────────────────────────────────────────────────── */

size_t                summa_toml_array_len(const SummaTomlValue* arr);
const SummaTomlValue* summa_toml_array_get(const SummaTomlValue* arr, size_t index);
SummaTomlValue*       summa_toml_array_get_mut(SummaTomlValue* arr, size_t index);
bool                  summa_toml_array_push(SummaTomlValue* arr, SummaTomlValue item);

size_t                summa_toml_table_len(const SummaTomlValue* tbl);
const SummaTomlValue* summa_toml_table_get(const SummaTomlValue* tbl, const char* key);
const SummaTomlValue* summa_toml_table_get_n(const SummaTomlValue* tbl, const char* key, size_t key_len);
SummaTomlValue*       summa_toml_table_get_mut(SummaTomlValue* tbl, const char* key);
bool                  summa_toml_table_has(const SummaTomlValue* tbl, const char* key);
bool                  summa_toml_table_set(SummaTomlValue* tbl, const char* key, SummaTomlValue value);
bool        summa_toml_table_set_n(SummaTomlValue* tbl, const char* key, size_t key_len, SummaTomlValue value);
bool        summa_toml_table_remove(SummaTomlValue* tbl, const char* key);
bool        summa_toml_table_remove_n(SummaTomlValue* tbl, const char* key, size_t key_len);
const char* summa_toml_table_key_at(const SummaTomlValue* tbl, size_t index, size_t* out_len);
const SummaTomlValue* summa_toml_table_value_at(const SummaTomlValue* tbl, size_t index);
const SummaTomlValue* summa_toml_path_get(const SummaTomlValue* root, const char* dotted_path);

/* ── Serializer API ───────────────────────────────────────────────────────── */

SummaTomlStringResult summa_toml_stringify(const SummaTomlValue* root);
void                  summa_toml_free_string(SummaTomlStringResult* res);

#endif /* SUMMA_TOML_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_TOML_IMPLEMENTATION
#ifndef SUMMA_TOML_IMPLEMENTATION_ONCE
#define SUMMA_TOML_IMPLEMENTATION_ONCE

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUMMA_TOML__SAFETY_DEPTH 512u
#define SUMMA_TOML__MAX_KEY_PARTS 256u
#define SUMMA_TOML__MAX_FILE_BYTES (64u * 1024u * 1024u)

/* ── Internal Buffer & Byte Helpers ───────────────────────────────────────── */

static char* summa_toml__dup_bytes(const char* src, size_t len) {
    if (len == SIZE_MAX || (!src && len > 0u)) {
        return nullptr;
    }
    char* out = (char*)malloc(len + 1u);
    if (!out) {
        return nullptr;
    }
    if (len > 0u) {
        memcpy(out, src, len);
    }
    out[len] = '\0';
    return out;
}

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
} SummaTomlBuf;

static bool summa_toml__buf_reserve(SummaTomlBuf* b, size_t extra) {
    if (extra > SIZE_MAX - b->len) {
        return false;
    }
    size_t needed = b->len + extra;
    if (needed <= b->cap) {
        return true;
    }
    size_t new_cap = b->cap == 0u ? 64u : b->cap;
    while (new_cap < needed) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = needed;
            break;
        }
        new_cap *= 2u;
    }
    char* resized = (char*)realloc(b->data, new_cap);
    if (!resized) {
        return false;
    }
    b->data = resized;
    b->cap  = new_cap;
    return true;
}

static bool summa_toml__buf_push(SummaTomlBuf* b, char c) {
    if (!summa_toml__buf_reserve(b, 1u)) {
        return false;
    }
    b->data[b->len++] = c;
    return true;
}

static bool summa_toml__buf_append(SummaTomlBuf* b, const char* s, size_t n) {
    if (n == 0u) {
        return true;
    }
    if (!summa_toml__buf_reserve(b, n)) {
        return false;
    }
    memcpy(b->data + b->len, s, n);
    b->len += n;
    return true;
}

static bool summa_toml__buf_cstr(SummaTomlBuf* b, const char* s) {
    return summa_toml__buf_append(b, s, strlen(s));
}

static bool summa_toml__buf_utf8(SummaTomlBuf* b, uint32_t cp) {
    char buf[4];
    if (cp <= 0x7Fu) {
        buf[0] = (char)cp;
        return summa_toml__buf_append(b, buf, 1u);
    }
    if (cp <= 0x7FFu) {
        buf[0] = (char)(0xC0u | (cp >> 6u));
        buf[1] = (char)(0x80u | (cp & 0x3Fu));
        return summa_toml__buf_append(b, buf, 2u);
    }
    if (cp <= 0xFFFFu) {
        buf[0] = (char)(0xE0u | (cp >> 12u));
        buf[1] = (char)(0x80u | ((cp >> 6u) & 0x3Fu));
        buf[2] = (char)(0x80u | (cp & 0x3Fu));
        return summa_toml__buf_append(b, buf, 3u);
    }
    if (cp <= 0x10FFFFu) {
        buf[0] = (char)(0xF0u | (cp >> 18u));
        buf[1] = (char)(0x80u | ((cp >> 12u) & 0x3Fu));
        buf[2] = (char)(0x80u | ((cp >> 6u) & 0x3Fu));
        buf[3] = (char)(0x80u | (cp & 0x3Fu));
        return summa_toml__buf_append(b, buf, 4u);
    }
    return false;
}

static bool summa_toml__is_bare_char(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
}

static bool summa_toml__is_hex(unsigned char c, uint32_t* out) {
    if (c >= '0' && c <= '9') {
        *out = (uint32_t)(c - '0');
        return true;
    }
    if (c >= 'a' && c <= 'f') {
        *out = (uint32_t)(c - 'a' + 10);
        return true;
    }
    if (c >= 'A' && c <= 'F') {
        *out = (uint32_t)(c - 'A' + 10);
        return true;
    }
    return false;
}

static bool summa_toml__is_leap_year(int32_t year) {
    return (year % 4 == 0) && (year % 100 != 0 || year % 400 == 0);
}

static uint8_t summa_toml__days_in_month(int32_t year, uint8_t month) {
    static const uint8_t DAYS[12] = {31u, 28u, 31u, 30u, 31u, 30u, 31u, 31u, 30u, 31u, 30u, 31u};
    if (month < 1u || month > 12u) {
        return 0u;
    }
    uint8_t d = DAYS[month - 1u];
    if (month == 2u && summa_toml__is_leap_year(year)) {
        d = 29u;
    }
    return d;
}

/* ── DateTime Format & Parse ──────────────────────────────────────────────── */

static void summa_toml__write_u2(char* out, uint32_t v) {
    out[0] = (char)('0' + (v / 10u) % 10u);
    out[1] = (char)('0' + (v % 10u));
}

static void summa_toml__write_u4(char* out, uint32_t v) {
    out[0] = (char)('0' + (v / 1000u) % 10u);
    out[1] = (char)('0' + (v / 100u) % 10u);
    out[2] = (char)('0' + (v / 10u) % 10u);
    out[3] = (char)('0' + (v % 10u));
}

static bool summa_toml__datetime_valid(const SummaTomlDateTime* dt) {
    if (!dt) {
        return false;
    }
    if (dt->kind == SUMMA_TOML_DT_OFFSET_DATETIME || dt->kind == SUMMA_TOML_DT_LOCAL_DATETIME ||
        dt->kind == SUMMA_TOML_DT_LOCAL_DATE) {
        if (dt->year < 0 || dt->year > 9999) {
            return false;
        }
        uint8_t dim = summa_toml__days_in_month(dt->year, dt->month);
        if (dim == 0u || dt->day < 1u || dt->day > dim) {
            return false;
        }
    }
    if (dt->kind != SUMMA_TOML_DT_LOCAL_DATE) {
        if (dt->hour > 23u || dt->minute > 59u || dt->second > 59u || dt->nanosecond > 999999999u) {
            return false;
        }
    }
    if (dt->kind == SUMMA_TOML_DT_OFFSET_DATETIME && !dt->offset_z) {
        int32_t abs_m = dt->offset_minutes < 0 ? -(int32_t)dt->offset_minutes : (int32_t)dt->offset_minutes;
        if (abs_m > 23 * 60 + 59) {
            return false;
        }
    }
    return true;
}

size_t summa_toml_datetime_format(const SummaTomlDateTime* dt, char* buf, size_t cap) {
    if (!summa_toml__datetime_valid(dt)) {
        if (buf && cap > 0u) {
            buf[0] = '\0';
        }
        return 0u;
    }

    char   tmp[64];
    size_t pos = 0u;

    if (dt->kind != SUMMA_TOML_DT_LOCAL_TIME) {
        summa_toml__write_u4(tmp + pos, (uint32_t)dt->year);
        pos += 4u;
        tmp[pos++] = '-';
        summa_toml__write_u2(tmp + pos, dt->month);
        pos += 2u;
        tmp[pos++] = '-';
        summa_toml__write_u2(tmp + pos, dt->day);
        pos += 2u;
    }

    if (dt->kind == SUMMA_TOML_DT_OFFSET_DATETIME || dt->kind == SUMMA_TOML_DT_LOCAL_DATETIME) {
        tmp[pos++] = 'T';
    }

    if (dt->kind != SUMMA_TOML_DT_LOCAL_DATE) {
        summa_toml__write_u2(tmp + pos, dt->hour);
        pos += 2u;
        tmp[pos++] = ':';
        summa_toml__write_u2(tmp + pos, dt->minute);
        pos += 2u;
        tmp[pos++] = ':';
        summa_toml__write_u2(tmp + pos, dt->second);
        pos += 2u;

        if (dt->nanosecond > 0u) {
            char     frac[9];
            uint32_t ns = dt->nanosecond;
            for (int i = 8; i >= 0; --i) {
                frac[i] = (char)('0' + (ns % 10u));
                ns /= 10u;
            }
            size_t flen = 9u;
            while (flen > 1u && frac[flen - 1u] == '0') {
                --flen;
            }
            tmp[pos++] = '.';
            memcpy(tmp + pos, frac, flen);
            pos += flen;
        }
    }

    if (dt->kind == SUMMA_TOML_DT_OFFSET_DATETIME) {
        if (dt->offset_z) {
            tmp[pos++] = 'Z';
        } else {
            int32_t om = (int32_t)dt->offset_minutes;
            tmp[pos++] = om < 0 ? '-' : '+';
            if (om < 0) {
                om = -om;
            }
            summa_toml__write_u2(tmp + pos, (uint32_t)(om / 60));
            pos += 2u;
            tmp[pos++] = ':';
            summa_toml__write_u2(tmp + pos, (uint32_t)(om % 60));
            pos += 2u;
        }
    }

    tmp[pos] = '\0';
    if (buf && cap > 0u) {
        size_t copy = pos < cap - 1u ? pos : cap - 1u;
        if (copy > 0u) {
            memcpy(buf, tmp, copy);
        }
        buf[copy] = '\0';
    }
    return pos;
}

static bool summa_toml__parse_digits(const char* s, size_t count, uint32_t* out) {
    uint32_t v = 0u;
    for (size_t i = 0u; i < count; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c < '0' || c > '9') {
            return false;
        }
        v = v * 10u + (uint32_t)(c - '0');
    }
    *out = v;
    return true;
}

static bool summa_toml__parse_time_part(const char* s, size_t len, size_t* consumed, SummaTomlDateTime* out) {
    if (len < 8u || s[2] != ':' || s[5] != ':') {
        return false;
    }
    uint32_t hh = 0u, mm = 0u, ss = 0u;
    if (!summa_toml__parse_digits(s, 2u, &hh) || !summa_toml__parse_digits(s + 3, 2u, &mm) ||
        !summa_toml__parse_digits(s + 6, 2u, &ss)) {
        return false;
    }
    if (hh > 23u || mm > 59u || ss > 59u) {
        return false;
    }
    size_t   pos = 8u;
    uint32_t ns  = 0u;
    if (pos < len && s[pos] == '.') {
        ++pos;
        if (pos >= len || s[pos] < '0' || s[pos] > '9') {
            return false;
        }
        uint32_t mult = 100000000u;
        while (pos < len && s[pos] >= '0' && s[pos] <= '9') {
            if (mult > 0u) {
                ns += (uint32_t)(s[pos] - '0') * mult;
                mult /= 10u;
            }
            ++pos;
        }
    }
    out->hour       = (uint8_t)hh;
    out->minute     = (uint8_t)mm;
    out->second     = (uint8_t)ss;
    out->nanosecond = ns;
    *consumed       = pos;
    return true;
}

bool summa_toml_datetime_parse(const char* str, size_t len, SummaTomlDateTime* out) {
    if (!str || !out || len == 0u) {
        return false;
    }
    SummaTomlDateTime dt = {0};

    /* Local time: HH:MM:SS[.frac] */
    if (len >= 8u && str[2] == ':' && str[5] == ':') {
        size_t used = 0u;
        if (!summa_toml__parse_time_part(str, len, &used, &dt) || used != len) {
            return false;
        }
        dt.kind = SUMMA_TOML_DT_LOCAL_TIME;
        *out    = dt;
        return true;
    }

    /* Date prefix: YYYY-MM-DD */
    if (len < 10u || str[4] != '-' || str[7] != '-') {
        return false;
    }
    uint32_t yy = 0u, mo = 0u, dd = 0u;
    if (!summa_toml__parse_digits(str, 4u, &yy) || !summa_toml__parse_digits(str + 5, 2u, &mo) ||
        !summa_toml__parse_digits(str + 8, 2u, &dd)) {
        return false;
    }
    uint8_t dim = summa_toml__days_in_month((int32_t)yy, (uint8_t)mo);
    if (dim == 0u || dd < 1u || dd > dim) {
        return false;
    }
    dt.year  = (int32_t)yy;
    dt.month = (uint8_t)mo;
    dt.day   = (uint8_t)dd;

    if (len == 10u) {
        dt.kind = SUMMA_TOML_DT_LOCAL_DATE;
        *out    = dt;
        return true;
    }

    if (str[10] != 'T' && str[10] != 't' && str[10] != ' ') {
        return false;
    }
    size_t pos       = 11u;
    size_t time_used = 0u;
    if (!summa_toml__parse_time_part(str + pos, len - pos, &time_used, &dt)) {
        return false;
    }
    pos += time_used;

    if (pos == len) {
        dt.kind = SUMMA_TOML_DT_LOCAL_DATETIME;
        *out    = dt;
        return true;
    }

    if (str[pos] == 'Z' || str[pos] == 'z') {
        if (pos + 1u != len) {
            return false;
        }
        dt.kind     = SUMMA_TOML_DT_OFFSET_DATETIME;
        dt.offset_z = true;
        *out        = dt;
        return true;
    }

    if ((str[pos] == '+' || str[pos] == '-') && len - pos == 6u && str[pos + 3u] == ':') {
        bool     neg = (str[pos] == '-');
        uint32_t oh = 0u, om = 0u;
        if (!summa_toml__parse_digits(str + pos + 1u, 2u, &oh) || !summa_toml__parse_digits(str + pos + 4u, 2u, &om)) {
            return false;
        }
        if (oh > 23u || om > 59u) {
            return false;
        }
        int32_t mins = (int32_t)(oh * 60u + om);
        if (neg) {
            mins = -mins;
        }
        dt.kind           = SUMMA_TOML_DT_OFFSET_DATETIME;
        dt.offset_minutes = (int16_t)mins;
        dt.offset_z       = false;
        *out              = dt;
        return true;
    }

    return false;
}

bool summa_toml_datetime_equals(const SummaTomlDateTime* a, const SummaTomlDateTime* b) {
    if (!a || !b) {
        return a == b;
    }
    return a->kind == b->kind && a->year == b->year && a->month == b->month && a->day == b->day &&
           a->hour == b->hour && a->minute == b->minute && a->second == b->second && a->nanosecond == b->nanosecond &&
           a->offset_minutes == b->offset_minutes && a->offset_z == b->offset_z;
}

/* ── Constructors, Free, Clone & Equality ─────────────────────────────────── */

SummaTomlParseOptions summa_toml_default_parse_options(void) {
    return (SummaTomlParseOptions){.max_depth = SUMMA_TOML_DEFAULT_MAX_DEPTH};
}

SummaTomlValue summa_toml_string(const char* str) {
    return summa_toml_string_n(str ? str : "", str ? strlen(str) : 0u);
}

SummaTomlValue summa_toml_string_n(const char* str, size_t len) {
    SummaTomlValue v = {0};
    v.type           = SUMMA_TOML_STRING;
    v.as.string.data = summa_toml__dup_bytes(str ? str : "", len);
    v.as.string.len  = v.as.string.data ? len : 0u;
    return v;
}

SummaTomlValue summa_toml_int(int64_t value) {
    SummaTomlValue v = {0};
    v.type           = SUMMA_TOML_INT;
    v.as.integer     = value;
    return v;
}

SummaTomlValue summa_toml_float(double value) {
    SummaTomlValue v = {0};
    v.type           = SUMMA_TOML_FLOAT;
    v.as.floating    = value;
    return v;
}

SummaTomlValue summa_toml_bool(bool value) {
    SummaTomlValue v = {0};
    v.type           = SUMMA_TOML_BOOL;
    v.as.boolean     = value;
    return v;
}

SummaTomlValue summa_toml_datetime(SummaTomlDateTime dt) {
    SummaTomlValue v = {0};
    v.type           = SUMMA_TOML_DATETIME;
    v.as.datetime    = dt;
    return v;
}

SummaTomlValue summa_toml_array(void) {
    SummaTomlValue v = {0};
    v.type           = SUMMA_TOML_ARRAY;
    return v;
}

SummaTomlValue summa_toml_table(void) {
    SummaTomlValue v = {0};
    v.type           = SUMMA_TOML_TABLE;
    return v;
}

void summa_toml_free(SummaTomlValue* val) {
    if (!val) {
        return;
    }
    switch (val->type) {
    case SUMMA_TOML_STRING:
        free(val->as.string.data);
        break;
    case SUMMA_TOML_ARRAY:
        for (size_t i = 0u; i < val->as.array.len; ++i) {
            summa_toml_free(&val->as.array.items[i]);
        }
        free(val->as.array.items);
        break;
    case SUMMA_TOML_TABLE:
        for (size_t i = 0u; i < val->as.table.len; ++i) {
            free(val->as.table.entries[i].key);
            summa_toml_free(&val->as.table.entries[i].value);
        }
        free(val->as.table.entries);
        break;
    case SUMMA_TOML_INT:
    case SUMMA_TOML_FLOAT:
    case SUMMA_TOML_BOOL:
    case SUMMA_TOML_DATETIME:
        break;
    }
    *val = (SummaTomlValue){0};
}

static SummaTomlValue summa_toml__clone_depth(const SummaTomlValue* val, size_t depth, bool* ok) {
    if (!val || depth > SUMMA_TOML__SAFETY_DEPTH) {
        *ok = false;
        return summa_toml_bool(false);
    }

    switch (val->type) {
    case SUMMA_TOML_STRING: {
        SummaTomlValue out = summa_toml_string_n(val->as.string.data, val->as.string.len);
        if (!out.as.string.data) {
            *ok = false;
        }
        return out;
    }
    case SUMMA_TOML_INT:
        return summa_toml_int(val->as.integer);
    case SUMMA_TOML_FLOAT:
        return summa_toml_float(val->as.floating);
    case SUMMA_TOML_BOOL:
        return summa_toml_bool(val->as.boolean);
    case SUMMA_TOML_DATETIME:
        return summa_toml_datetime(val->as.datetime);
    case SUMMA_TOML_ARRAY: {
        SummaTomlValue out              = summa_toml_array();
        out.as.array.is_array_of_tables = val->as.array.is_array_of_tables;
        if (val->as.array.len > 0u) {
            out.as.array.items = (SummaTomlValue*)calloc(val->as.array.len, sizeof(SummaTomlValue));
            if (!out.as.array.items) {
                *ok = false;
                return out;
            }
            out.as.array.cap = val->as.array.len;
            for (size_t i = 0u; i < val->as.array.len; ++i) {
                bool           item_ok = true;
                SummaTomlValue copy    = summa_toml__clone_depth(&val->as.array.items[i], depth + 1u, &item_ok);
                if (!item_ok) {
                    summa_toml_free(&copy);
                    summa_toml_free(&out);
                    *ok = false;
                    return summa_toml_array();
                }
                out.as.array.items[out.as.array.len++] = copy;
            }
        }
        return out;
    }
    case SUMMA_TOML_TABLE: {
        SummaTomlValue out  = summa_toml_table();
        out.as.table.origin = val->as.table.origin;
        if (val->as.table.len > 0u) {
            out.as.table.entries = (SummaTomlMember*)calloc(val->as.table.len, sizeof(SummaTomlMember));
            if (!out.as.table.entries) {
                *ok = false;
                return out;
            }
            out.as.table.cap = val->as.table.len;
            for (size_t i = 0u; i < val->as.table.len; ++i) {
                const SummaTomlMember* m    = &val->as.table.entries[i];
                char*                  kdup = summa_toml__dup_bytes(m->key ? m->key : "", m->key_len);
                if (!kdup) {
                    summa_toml_free(&out);
                    *ok = false;
                    return summa_toml_table();
                }
                bool           vok  = true;
                SummaTomlValue vdup = summa_toml__clone_depth(&m->value, depth + 1u, &vok);
                if (!vok) {
                    free(kdup);
                    summa_toml_free(&vdup);
                    summa_toml_free(&out);
                    *ok = false;
                    return summa_toml_table();
                }
                out.as.table.entries[out.as.table.len++] = (SummaTomlMember){
                    .key     = kdup,
                    .key_len = m->key_len,
                    .value   = vdup,
                };
            }
        }
        return out;
    }
    }
    *ok = false;
    return summa_toml_bool(false);
}

SummaTomlValue summa_toml_clone(const SummaTomlValue* val, bool* ok) {
    bool  dummy = true;
    bool* res   = ok ? ok : &dummy;
    *res        = true;
    return summa_toml__clone_depth(val, 0u, res);
}

static bool summa_toml__equals_depth(const SummaTomlValue* a, const SummaTomlValue* b, size_t depth) {
    if (!a || !b) {
        return a == b;
    }
    if (depth > SUMMA_TOML__SAFETY_DEPTH || a->type != b->type) {
        return false;
    }
    switch (a->type) {
    case SUMMA_TOML_STRING:
        if (a->as.string.len != b->as.string.len) {
            return false;
        }
        if (a->as.string.len == 0u) {
            return true;
        }
        return memcmp(a->as.string.data, b->as.string.data, a->as.string.len) == 0;
    case SUMMA_TOML_INT:
        return a->as.integer == b->as.integer;
    case SUMMA_TOML_FLOAT:
        if (isnan(a->as.floating) && isnan(b->as.floating)) {
            return true;
        }
        if (a->as.floating == 0.0 && b->as.floating == 0.0) {
            return signbit(a->as.floating) == signbit(b->as.floating);
        }
        return a->as.floating == b->as.floating;
    case SUMMA_TOML_BOOL:
        return a->as.boolean == b->as.boolean;
    case SUMMA_TOML_DATETIME:
        return summa_toml_datetime_equals(&a->as.datetime, &b->as.datetime);
    case SUMMA_TOML_ARRAY:
        if (a->as.array.len != b->as.array.len) {
            return false;
        }
        for (size_t i = 0u; i < a->as.array.len; ++i) {
            if (!summa_toml__equals_depth(&a->as.array.items[i], &b->as.array.items[i], depth + 1u)) {
                return false;
            }
        }
        return true;
    case SUMMA_TOML_TABLE:
        if (a->as.table.len != b->as.table.len) {
            return false;
        }
        for (size_t i = 0u; i < a->as.table.len; ++i) {
            const SummaTomlMember* m     = &a->as.table.entries[i];
            const SummaTomlValue*  other = summa_toml_table_get_n(b, m->key, m->key_len);
            if (!other || !summa_toml__equals_depth(&m->value, other, depth + 1u)) {
                return false;
            }
        }
        return true;
    }
    return false;
}

bool summa_toml_equals(const SummaTomlValue* a, const SummaTomlValue* b) {
    return summa_toml__equals_depth(a, b, 0u);
}

/* ── Array & Table Operations ─────────────────────────────────────────────── */

size_t summa_toml_array_len(const SummaTomlValue* arr) {
    return (arr && arr->type == SUMMA_TOML_ARRAY) ? arr->as.array.len : 0u;
}

const SummaTomlValue* summa_toml_array_get(const SummaTomlValue* arr, size_t index) {
    if (!arr || arr->type != SUMMA_TOML_ARRAY || index >= arr->as.array.len) {
        return nullptr;
    }
    return &arr->as.array.items[index];
}

SummaTomlValue* summa_toml_array_get_mut(SummaTomlValue* arr, size_t index) {
    if (!arr || arr->type != SUMMA_TOML_ARRAY || index >= arr->as.array.len) {
        return nullptr;
    }
    return &arr->as.array.items[index];
}

bool summa_toml_array_push(SummaTomlValue* arr, SummaTomlValue item) {
    if (!arr || arr->type != SUMMA_TOML_ARRAY) {
        return false;
    }
    if (arr->as.array.len == arr->as.array.cap) {
        size_t new_cap = arr->as.array.cap == 0u ? 8u : arr->as.array.cap * 2u;
        if (new_cap < arr->as.array.len + 1u || new_cap > SIZE_MAX / sizeof(SummaTomlValue)) {
            return false;
        }
        SummaTomlValue* next = (SummaTomlValue*)realloc(arr->as.array.items, new_cap * sizeof(SummaTomlValue));
        if (!next) {
            return false;
        }
        arr->as.array.items = next;
        arr->as.array.cap   = new_cap;
    }
    arr->as.array.items[arr->as.array.len++] = item;
    return true;
}

static size_t summa_toml__table_find_idx(const SummaTomlValue* tbl, const char* key, size_t key_len) {
    if (!tbl || tbl->type != SUMMA_TOML_TABLE || (!key && key_len > 0u)) {
        return SIZE_MAX;
    }
    for (size_t i = 0u; i < tbl->as.table.len; ++i) {
        const SummaTomlMember* m = &tbl->as.table.entries[i];
        if (m->key_len == key_len && (key_len == 0u || memcmp(m->key, key, key_len) == 0)) {
            return i;
        }
    }
    return SIZE_MAX;
}

size_t summa_toml_table_len(const SummaTomlValue* tbl) {
    return (tbl && tbl->type == SUMMA_TOML_TABLE) ? tbl->as.table.len : 0u;
}

const SummaTomlValue* summa_toml_table_get_n(const SummaTomlValue* tbl, const char* key, size_t key_len) {
    size_t idx = summa_toml__table_find_idx(tbl, key, key_len);
    return idx == SIZE_MAX ? nullptr : &tbl->as.table.entries[idx].value;
}

const SummaTomlValue* summa_toml_table_get(const SummaTomlValue* tbl, const char* key) {
    if (!key) {
        return nullptr;
    }
    return summa_toml_table_get_n(tbl, key, strlen(key));
}

SummaTomlValue* summa_toml_table_get_mut(SummaTomlValue* tbl, const char* key) {
    if (!key) {
        return nullptr;
    }
    size_t idx = summa_toml__table_find_idx(tbl, key, strlen(key));
    return idx == SIZE_MAX ? nullptr : &tbl->as.table.entries[idx].value;
}

bool summa_toml_table_has(const SummaTomlValue* tbl, const char* key) {
    return summa_toml_table_get(tbl, key) != nullptr;
}

static bool summa_toml__table_grow(SummaTomlValue* tbl) {
    if (tbl->as.table.len < tbl->as.table.cap) {
        return true;
    }
    size_t new_cap = tbl->as.table.cap == 0u ? 8u : tbl->as.table.cap * 2u;
    if (new_cap < tbl->as.table.len + 1u || new_cap > SIZE_MAX / sizeof(SummaTomlMember)) {
        return false;
    }
    SummaTomlMember* next = (SummaTomlMember*)realloc(tbl->as.table.entries, new_cap * sizeof(SummaTomlMember));
    if (!next) {
        return false;
    }
    tbl->as.table.entries = next;
    tbl->as.table.cap     = new_cap;
    return true;
}

static SummaTomlValue*
summa_toml__table_insert_new(SummaTomlValue* tbl, const char* key, size_t key_len, SummaTomlValue value) {
    if (!tbl || tbl->type != SUMMA_TOML_TABLE || (!key && key_len > 0u)) {
        return nullptr;
    }
    if (!summa_toml__table_grow(tbl)) {
        return nullptr;
    }
    char* kdup = summa_toml__dup_bytes(key ? key : "", key_len);
    if (!kdup) {
        return nullptr;
    }
    size_t idx                 = tbl->as.table.len++;
    tbl->as.table.entries[idx] = (SummaTomlMember){.key = kdup, .key_len = key_len, .value = value};
    return &tbl->as.table.entries[idx].value;
}

bool summa_toml_table_set_n(SummaTomlValue* tbl, const char* key, size_t key_len, SummaTomlValue value) {
    if (!tbl || tbl->type != SUMMA_TOML_TABLE || (!key && key_len > 0u)) {
        return false;
    }
    size_t idx = summa_toml__table_find_idx(tbl, key, key_len);
    if (idx != SIZE_MAX) {
        summa_toml_free(&tbl->as.table.entries[idx].value);
        tbl->as.table.entries[idx].value = value;
        return true;
    }
    return summa_toml__table_insert_new(tbl, key, key_len, value) != nullptr;
}

bool summa_toml_table_set(SummaTomlValue* tbl, const char* key, SummaTomlValue value) {
    if (!key) {
        return false;
    }
    return summa_toml_table_set_n(tbl, key, strlen(key), value);
}

bool summa_toml_table_remove_n(SummaTomlValue* tbl, const char* key, size_t key_len) {
    size_t idx = summa_toml__table_find_idx(tbl, key, key_len);
    if (idx == SIZE_MAX) {
        return false;
    }
    free(tbl->as.table.entries[idx].key);
    summa_toml_free(&tbl->as.table.entries[idx].value);
    for (size_t i = idx + 1u; i < tbl->as.table.len; ++i) {
        tbl->as.table.entries[i - 1u] = tbl->as.table.entries[i];
    }
    tbl->as.table.len--;
    return true;
}

bool summa_toml_table_remove(SummaTomlValue* tbl, const char* key) {
    if (!key) {
        return false;
    }
    return summa_toml_table_remove_n(tbl, key, strlen(key));
}

const char* summa_toml_table_key_at(const SummaTomlValue* tbl, size_t index, size_t* out_len) {
    if (!tbl || tbl->type != SUMMA_TOML_TABLE || index >= tbl->as.table.len) {
        if (out_len) {
            *out_len = 0u;
        }
        return nullptr;
    }
    if (out_len) {
        *out_len = tbl->as.table.entries[index].key_len;
    }
    return tbl->as.table.entries[index].key;
}

const SummaTomlValue* summa_toml_table_value_at(const SummaTomlValue* tbl, size_t index) {
    if (!tbl || tbl->type != SUMMA_TOML_TABLE || index >= tbl->as.table.len) {
        return nullptr;
    }
    return &tbl->as.table.entries[index].value;
}

const SummaTomlValue* summa_toml_path_get(const SummaTomlValue* root, const char* dotted_path) {
    if (!root || !dotted_path || dotted_path[0] == '\0') {
        return nullptr;
    }
    const SummaTomlValue* cur = root;
    const char*           p   = dotted_path;
    while (*p != '\0') {
        if (cur->type != SUMMA_TOML_TABLE) {
            return nullptr;
        }
        const char* dot = strchr(p, '.');
        size_t      len = dot ? (size_t)(dot - p) : strlen(p);
        if (len == 0u) {
            return nullptr;
        }
        cur = summa_toml_table_get_n(cur, p, len);
        if (!cur) {
            return nullptr;
        }
        if (!dot) {
            break;
        }
        p = dot + 1;
        if (*p == '\0') {
            return nullptr;
        }
    }
    return cur;
}

/* ── Parser State & Pre-validation ────────────────────────────────────────── */

typedef struct {
    const char*    src;
    size_t         len;
    size_t         pos;
    size_t         max_depth;
    SummaTomlError err;
    bool           has_err;
} SummaTomlParser;

typedef struct {
    char*  key;
    size_t len;
} SummaTomlKeyPart;

typedef struct {
    SummaTomlKeyPart parts[SUMMA_TOML__MAX_KEY_PARTS];
    size_t           count;
} SummaTomlKeyPath;

static void summa_toml__free_key_path(SummaTomlKeyPath* kp) {
    for (size_t i = 0u; i < kp->count; ++i) {
        free(kp->parts[i].key);
    }
    kp->count = 0u;
}

static void summa_toml__line_col_at(const char* src, size_t offset, size_t* out_line, size_t* out_col) {
    size_t line = 1u;
    size_t col  = 1u;
    for (size_t i = 0u; i < offset; ++i) {
        if (src[i] == '\n') {
            ++line;
            col = 1u;
        } else {
            ++col;
        }
    }
    *out_line = line;
    *out_col  = col;
}

static void summa_toml__fail_at(SummaTomlParser* p, size_t offset, const char* msg) {
    if (p->has_err) {
        return;
    }
    p->has_err     = true;
    size_t clamped = offset <= p->len ? offset : p->len;
    size_t line = 1u, col = 1u;
    summa_toml__line_col_at(p->src, clamped, &line, &col);
    p->err.offset = clamped;
    p->err.line   = line;
    p->err.col    = col;
    snprintf(p->err.message, sizeof(p->err.message), "%s", msg ? msg : "TOML syntax error");
}

static bool summa_toml__validate_input(SummaTomlParser* p) {
    size_t i = 0u;
    while (i < p->len) {
        unsigned char b0 = (unsigned char)p->src[i];
        if (b0 < 0x80u) {
            if (b0 == '\r') {
                if (i + 1u >= p->len || p->src[i + 1u] != '\n') {
                    summa_toml__fail_at(p, i, "bare CR is not allowed in TOML");
                    return false;
                }
            } else if ((b0 < 0x20u && b0 != '\t' && b0 != '\n') || b0 == 0x7Fu) {
                summa_toml__fail_at(p, i, "disallowed control character in TOML input");
                return false;
            }
            ++i;
            continue;
        }

        if (b0 >= 0xC2u && b0 <= 0xDFu) {
            if (i + 1u >= p->len) {
                summa_toml__fail_at(p, i, "truncated UTF-8 sequence");
                return false;
            }
            unsigned char b1 = (unsigned char)p->src[i + 1u];
            if ((b1 & 0xC0u) != 0x80u) {
                summa_toml__fail_at(p, i, "invalid UTF-8 continuation byte");
                return false;
            }
            i += 2u;
        } else if (b0 >= 0xE0u && b0 <= 0xEFu) {
            if (i + 2u >= p->len) {
                summa_toml__fail_at(p, i, "truncated UTF-8 sequence");
                return false;
            }
            unsigned char b1 = (unsigned char)p->src[i + 1u];
            unsigned char b2 = (unsigned char)p->src[i + 2u];
            if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u) {
                summa_toml__fail_at(p, i, "invalid UTF-8 continuation byte");
                return false;
            }
            if ((b0 == 0xE0u && b1 < 0xA0u) || (b0 == 0xEDu && b1 >= 0xA0u)) {
                summa_toml__fail_at(p, i, "overlong or surrogate UTF-8 sequence");
                return false;
            }
            i += 3u;
        } else if (b0 >= 0xF0u && b0 <= 0xF4u) {
            if (i + 3u >= p->len) {
                summa_toml__fail_at(p, i, "truncated UTF-8 sequence");
                return false;
            }
            unsigned char b1 = (unsigned char)p->src[i + 1u];
            unsigned char b2 = (unsigned char)p->src[i + 2u];
            unsigned char b3 = (unsigned char)p->src[i + 3u];
            if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u || (b3 & 0xC0u) != 0x80u) {
                summa_toml__fail_at(p, i, "invalid UTF-8 continuation byte");
                return false;
            }
            if ((b0 == 0xF0u && b1 < 0x90u) || (b0 == 0xF4u && b1 > 0x8Fu)) {
                summa_toml__fail_at(p, i, "out-of-range or overlong UTF-8 sequence");
                return false;
            }
            i += 4u;
        } else {
            summa_toml__fail_at(p, i, "invalid UTF-8 leading byte");
            return false;
        }
    }
    return true;
}

static void summa_toml__skip_ws(SummaTomlParser* p) {
    while (p->pos < p->len && (p->src[p->pos] == ' ' || p->src[p->pos] == '\t')) {
        ++p->pos;
    }
}

static bool summa_toml__consume_newline(SummaTomlParser* p) {
    if (p->pos < p->len && p->src[p->pos] == '\r' && p->pos + 1u < p->len && p->src[p->pos + 1u] == '\n') {
        p->pos += 2u;
        return true;
    }
    if (p->pos < p->len && p->src[p->pos] == '\n') {
        ++p->pos;
        return true;
    }
    return false;
}

static void summa_toml__skip_comment(SummaTomlParser* p) {
    if (p->pos < p->len && p->src[p->pos] == '#') {
        ++p->pos;
        while (p->pos < p->len && p->src[p->pos] != '\n' && p->src[p->pos] != '\r') {
            ++p->pos;
        }
    }
}

static void summa_toml__skip_ws_nl_comments(SummaTomlParser* p) {
    for (;;) {
        summa_toml__skip_ws(p);
        summa_toml__skip_comment(p);
        if (!summa_toml__consume_newline(p)) {
            break;
        }
    }
}

static bool summa_toml__expect_eol(SummaTomlParser* p) {
    summa_toml__skip_ws(p);
    summa_toml__skip_comment(p);
    if (p->pos >= p->len) {
        return true;
    }
    if (summa_toml__consume_newline(p)) {
        return true;
    }
    summa_toml__fail_at(p, p->pos, "expected newline or end of input");
    return false;
}

/* ── String Parsers ───────────────────────────────────────────────────────── */

static bool summa_toml__parse_escape(SummaTomlParser* p, SummaTomlBuf* out, bool multiline) {
    size_t esc_pos = p->pos;
    ++p->pos; /* consume '\\' */
    if (p->pos >= p->len) {
        summa_toml__fail_at(p, esc_pos, "unterminated escape sequence");
        return false;
    }
    char c = p->src[p->pos++];
    switch (c) {
    case 'b':
        return summa_toml__buf_push(out, '\b');
    case 't':
        return summa_toml__buf_push(out, '\t');
    case 'n':
        return summa_toml__buf_push(out, '\n');
    case 'f':
        return summa_toml__buf_push(out, '\f');
    case 'r':
        return summa_toml__buf_push(out, '\r');
    case '"':
        return summa_toml__buf_push(out, '"');
    case '\\':
        return summa_toml__buf_push(out, '\\');
    case 'u':
    case 'U': {
        size_t   digits = (c == 'u') ? 4u : 8u;
        uint32_t cp     = 0u;
        if (p->pos + digits > p->len) {
            summa_toml__fail_at(p, esc_pos, "truncated unicode escape");
            return false;
        }
        for (size_t i = 0u; i < digits; ++i) {
            uint32_t hv = 0u;
            if (!summa_toml__is_hex((unsigned char)p->src[p->pos + i], &hv)) {
                summa_toml__fail_at(p, p->pos + i, "invalid hex digit in unicode escape");
                return false;
            }
            cp = (cp << 4u) | hv;
        }
        p->pos += digits;
        if ((cp >= 0xD800u && cp <= 0xDFFFu) || cp > 0x10FFFFu) {
            summa_toml__fail_at(p, esc_pos, "unicode escape is not a valid scalar value");
            return false;
        }
        return summa_toml__buf_utf8(out, cp);
    }
    case ' ':
    case '\t':
    case '\n':
    case '\r':
        if (!multiline) {
            summa_toml__fail_at(p, esc_pos, "line-ending backslash is only valid in multiline basic strings");
            return false;
        }
        --p->pos;
        while (p->pos < p->len && (p->src[p->pos] == ' ' || p->src[p->pos] == '\t')) {
            ++p->pos;
        }
        if (!summa_toml__consume_newline(p)) {
            summa_toml__fail_at(p, esc_pos, "whitespace escape in multiline string must precede a newline");
            return false;
        }
        for (;;) {
            while (p->pos < p->len && (p->src[p->pos] == ' ' || p->src[p->pos] == '\t')) {
                ++p->pos;
            }
            if (!summa_toml__consume_newline(p)) {
                break;
            }
        }
        return true;
    default:
        summa_toml__fail_at(p, esc_pos, "invalid escape sequence in string");
        return false;
    }
}

static bool summa_toml__parse_basic_string(SummaTomlParser* p, bool allow_multiline, char** out_str, size_t* out_len) {
    size_t start = p->pos;
    if (p->pos >= p->len || p->src[p->pos] != '"') {
        summa_toml__fail_at(p, p->pos, "expected '\"'");
        return false;
    }

    bool is_multi =
        allow_multiline && (p->pos + 2u < p->len && p->src[p->pos + 1u] == '"' && p->src[p->pos + 2u] == '"');
    SummaTomlBuf buf = {0};

    if (is_multi) {
        p->pos += 3u;
        /* Trim a single newline immediately after opening delimiter */
        (void)summa_toml__consume_newline(p);

        for (;;) {
            if (p->pos >= p->len) {
                free(buf.data);
                summa_toml__fail_at(p, start, "unterminated multiline basic string");
                return false;
            }
            char c = p->src[p->pos];
            if (c == '"') {
                size_t q = 0u;
                while (p->pos + q < p->len && p->src[p->pos + q] == '"') {
                    ++q;
                }
                if (q >= 3u) {
                    if (q >= 6u) {
                        free(buf.data);
                        summa_toml__fail_at(p, p->pos, "too many quotes in multiline basic string");
                        return false;
                    }
                    for (size_t i = 0u; i < q - 3u; ++i) {
                        if (!summa_toml__buf_push(&buf, '"')) {
                            free(buf.data);
                            summa_toml__fail_at(p, p->pos, "out of memory");
                            return false;
                        }
                    }
                    p->pos += q;
                    break;
                }
                for (size_t i = 0u; i < q; ++i) {
                    if (!summa_toml__buf_push(&buf, '"')) {
                        free(buf.data);
                        summa_toml__fail_at(p, p->pos, "out of memory");
                        return false;
                    }
                }
                p->pos += q;
                continue;
            }
            if (c == '\\') {
                if (!summa_toml__parse_escape(p, &buf, true)) {
                    free(buf.data);
                    if (!p->has_err) {
                        summa_toml__fail_at(p, p->pos, "out of memory");
                    }
                    return false;
                }
                continue;
            }
            if (!summa_toml__buf_push(&buf, c)) {
                free(buf.data);
                summa_toml__fail_at(p, p->pos, "out of memory");
                return false;
            }
            ++p->pos;
        }
    } else {
        ++p->pos;
        for (;;) {
            if (p->pos >= p->len) {
                free(buf.data);
                summa_toml__fail_at(p, start, "unterminated basic string");
                return false;
            }
            char c = p->src[p->pos];
            if (c == '\n' || c == '\r') {
                free(buf.data);
                summa_toml__fail_at(p, p->pos, "newline is not allowed in single-line basic string");
                return false;
            }
            if (c == '"') {
                ++p->pos;
                break;
            }
            if (c == '\\') {
                if (!summa_toml__parse_escape(p, &buf, false)) {
                    free(buf.data);
                    if (!p->has_err) {
                        summa_toml__fail_at(p, p->pos, "out of memory");
                    }
                    return false;
                }
                continue;
            }
            if (!summa_toml__buf_push(&buf, c)) {
                free(buf.data);
                summa_toml__fail_at(p, p->pos, "out of memory");
                return false;
            }
            ++p->pos;
        }
    }

    char* final = summa_toml__dup_bytes(buf.data ? buf.data : "", buf.len);
    free(buf.data);
    if (!final) {
        summa_toml__fail_at(p, start, "out of memory");
        return false;
    }
    *out_str = final;
    *out_len = buf.len;
    return true;
}

static bool
summa_toml__parse_literal_string(SummaTomlParser* p, bool allow_multiline, char** out_str, size_t* out_len) {
    size_t start = p->pos;
    if (p->pos >= p->len || p->src[p->pos] != '\'') {
        summa_toml__fail_at(p, p->pos, "expected '\''");
        return false;
    }

    bool is_multi =
        allow_multiline && (p->pos + 2u < p->len && p->src[p->pos + 1u] == '\'' && p->src[p->pos + 2u] == '\'');
    SummaTomlBuf buf = {0};

    if (is_multi) {
        p->pos += 3u;
        (void)summa_toml__consume_newline(p);

        for (;;) {
            if (p->pos >= p->len) {
                free(buf.data);
                summa_toml__fail_at(p, start, "unterminated multiline literal string");
                return false;
            }
            char c = p->src[p->pos];
            if (c == '\'') {
                size_t q = 0u;
                while (p->pos + q < p->len && p->src[p->pos + q] == '\'') {
                    ++q;
                }
                if (q >= 3u) {
                    if (q >= 6u) {
                        free(buf.data);
                        summa_toml__fail_at(p, p->pos, "too many quotes in multiline literal string");
                        return false;
                    }
                    for (size_t i = 0u; i < q - 3u; ++i) {
                        if (!summa_toml__buf_push(&buf, '\'')) {
                            free(buf.data);
                            summa_toml__fail_at(p, p->pos, "out of memory");
                            return false;
                        }
                    }
                    p->pos += q;
                    break;
                }
                for (size_t i = 0u; i < q; ++i) {
                    if (!summa_toml__buf_push(&buf, '\'')) {
                        free(buf.data);
                        summa_toml__fail_at(p, p->pos, "out of memory");
                        return false;
                    }
                }
                p->pos += q;
                continue;
            }
            if (!summa_toml__buf_push(&buf, c)) {
                free(buf.data);
                summa_toml__fail_at(p, p->pos, "out of memory");
                return false;
            }
            ++p->pos;
        }
    } else {
        ++p->pos;
        for (;;) {
            if (p->pos >= p->len) {
                free(buf.data);
                summa_toml__fail_at(p, start, "unterminated literal string");
                return false;
            }
            char c = p->src[p->pos];
            if (c == '\n' || c == '\r') {
                free(buf.data);
                summa_toml__fail_at(p, p->pos, "newline is not allowed in single-line literal string");
                return false;
            }
            if (c == '\'') {
                ++p->pos;
                break;
            }
            if (!summa_toml__buf_push(&buf, c)) {
                free(buf.data);
                summa_toml__fail_at(p, p->pos, "out of memory");
                return false;
            }
            ++p->pos;
        }
    }

    char* final = summa_toml__dup_bytes(buf.data ? buf.data : "", buf.len);
    free(buf.data);
    if (!final) {
        summa_toml__fail_at(p, start, "out of memory");
        return false;
    }
    *out_str = final;
    *out_len = buf.len;
    return true;
}

/* ── Key Parsing & Path Resolution ────────────────────────────────────────── */

static bool summa_toml__parse_simple_key(SummaTomlParser* p, char** out_key, size_t* out_len) {
    if (p->pos >= p->len) {
        summa_toml__fail_at(p, p->pos, "expected key");
        return false;
    }
    char c = p->src[p->pos];
    if (c == '"') {
        if (p->pos + 2u < p->len && p->src[p->pos + 1u] == '"' && p->src[p->pos + 2u] == '"') {
            summa_toml__fail_at(p, p->pos, "multiline basic string cannot be used as a key");
            return false;
        }
        return summa_toml__parse_basic_string(p, false, out_key, out_len);
    }
    if (c == '\'') {
        if (p->pos + 2u < p->len && p->src[p->pos + 1u] == '\'' && p->src[p->pos + 2u] == '\'') {
            summa_toml__fail_at(p, p->pos, "multiline literal string cannot be used as a key");
            return false;
        }
        return summa_toml__parse_literal_string(p, false, out_key, out_len);
    }
    size_t start = p->pos;
    while (p->pos < p->len && summa_toml__is_bare_char((unsigned char)p->src[p->pos])) {
        ++p->pos;
    }
    size_t klen = p->pos - start;
    if (klen == 0u) {
        summa_toml__fail_at(p, p->pos, "expected bare or quoted key");
        return false;
    }
    char* dup = summa_toml__dup_bytes(p->src + start, klen);
    if (!dup) {
        summa_toml__fail_at(p, start, "out of memory");
        return false;
    }
    *out_key = dup;
    *out_len = klen;
    return true;
}

static bool summa_toml__parse_key_path(SummaTomlParser* p, SummaTomlKeyPath* kp) {
    kp->count = 0u;
    for (;;) {
        if (kp->count >= SUMMA_TOML__MAX_KEY_PARTS) {
            summa_toml__free_key_path(kp);
            summa_toml__fail_at(p, p->pos, "key path exceeds maximum segments");
            return false;
        }
        char*  key  = nullptr;
        size_t klen = 0u;
        if (!summa_toml__parse_simple_key(p, &key, &klen)) {
            summa_toml__free_key_path(kp);
            return false;
        }
        kp->parts[kp->count++] = (SummaTomlKeyPart){.key = key, .len = klen};
        summa_toml__skip_ws(p);
        if (p->pos < p->len && p->src[p->pos] == '.') {
            ++p->pos;
            summa_toml__skip_ws(p);
            continue;
        }
        break;
    }
    return true;
}

static SummaTomlValue*
summa_toml__descend_header_prefix(SummaTomlParser* p, SummaTomlValue* root, const SummaTomlKeyPath* kp, size_t stop) {
    SummaTomlValue* cur = root;
    for (size_t i = 0u; i < stop; ++i) {
        const SummaTomlKeyPart* part = &kp->parts[i];
        size_t                  idx  = summa_toml__table_find_idx(cur, part->key, part->len);
        if (idx == SIZE_MAX) {
            SummaTomlValue sub  = summa_toml_table();
            sub.as.table.origin = SUMMA_TOML_TBL_OPEN;
            cur                 = summa_toml__table_insert_new(cur, part->key, part->len, sub);
            if (!cur) {
                summa_toml__fail_at(p, p->pos, "out of memory");
                return nullptr;
            }
            continue;
        }
        SummaTomlValue* existing = &cur->as.table.entries[idx].value;
        if (existing->type == SUMMA_TOML_TABLE) {
            if (existing->as.table.origin == SUMMA_TOML_TBL_INLINE) {
                summa_toml__fail_at(p, p->pos, "cannot reopen or extend inline table");
                return nullptr;
            }
            cur = existing;
        } else if (existing->type == SUMMA_TOML_ARRAY && existing->as.array.is_array_of_tables &&
                   existing->as.array.len > 0u) {
            SummaTomlValue* last = &existing->as.array.items[existing->as.array.len - 1u];
            if (last->type != SUMMA_TOML_TABLE) {
                summa_toml__fail_at(p, p->pos, "array of tables element is not a table");
                return nullptr;
            }
            cur = last;
        } else {
            summa_toml__fail_at(p, p->pos, "key in table header conflicts with non-table value");
            return nullptr;
        }
    }
    return cur;
}

static SummaTomlValue*
summa_toml__open_std_table(SummaTomlParser* p, SummaTomlValue* root, const SummaTomlKeyPath* kp) {
    SummaTomlValue* parent = summa_toml__descend_header_prefix(p, root, kp, kp->count - 1u);
    if (!parent) {
        return nullptr;
    }
    const SummaTomlKeyPart* last = &kp->parts[kp->count - 1u];
    size_t                  idx  = summa_toml__table_find_idx(parent, last->key, last->len);
    if (idx == SIZE_MAX) {
        SummaTomlValue sub  = summa_toml_table();
        sub.as.table.origin = SUMMA_TOML_TBL_EXPLICIT;
        SummaTomlValue* ins = summa_toml__table_insert_new(parent, last->key, last->len, sub);
        if (!ins) {
            summa_toml__fail_at(p, p->pos, "out of memory");
        }
        return ins;
    }
    SummaTomlValue* target = &parent->as.table.entries[idx].value;
    if (target->type != SUMMA_TOML_TABLE || target->as.table.origin != SUMMA_TOML_TBL_OPEN) {
        summa_toml__fail_at(p, p->pos, "cannot redefine already defined table or key");
        return nullptr;
    }
    target->as.table.origin = SUMMA_TOML_TBL_EXPLICIT;
    return target;
}

static SummaTomlValue*
summa_toml__open_array_table(SummaTomlParser* p, SummaTomlValue* root, const SummaTomlKeyPath* kp) {
    SummaTomlValue* parent = summa_toml__descend_header_prefix(p, root, kp, kp->count - 1u);
    if (!parent) {
        return nullptr;
    }
    const SummaTomlKeyPart* last = &kp->parts[kp->count - 1u];
    size_t                  idx  = summa_toml__table_find_idx(parent, last->key, last->len);
    SummaTomlValue*         arr  = nullptr;
    if (idx == SIZE_MAX) {
        SummaTomlValue new_arr              = summa_toml_array();
        new_arr.as.array.is_array_of_tables = true;
        arr                                 = summa_toml__table_insert_new(parent, last->key, last->len, new_arr);
        if (!arr) {
            summa_toml__fail_at(p, p->pos, "out of memory");
            return nullptr;
        }
    } else {
        arr = &parent->as.table.entries[idx].value;
        if (arr->type != SUMMA_TOML_ARRAY || !arr->as.array.is_array_of_tables) {
            summa_toml__fail_at(p, p->pos, "key conflicts with non-array-of-tables value");
            return nullptr;
        }
    }
    SummaTomlValue elem  = summa_toml_table();
    elem.as.table.origin = SUMMA_TOML_TBL_EXPLICIT;
    if (!summa_toml_array_push(arr, elem)) {
        summa_toml__fail_at(p, p->pos, "out of memory");
        return nullptr;
    }
    return &arr->as.array.items[arr->as.array.len - 1u];
}

static bool summa_toml__insert_dotted_kv(SummaTomlParser*        p,
                                         SummaTomlValue*         table,
                                         const SummaTomlKeyPath* kp,
                                         SummaTomlValue          val) {
    SummaTomlValue* cur = table;
    for (size_t i = 0u; i + 1u < kp->count; ++i) {
        const SummaTomlKeyPart* part = &kp->parts[i];
        size_t                  idx  = summa_toml__table_find_idx(cur, part->key, part->len);
        if (idx == SIZE_MAX) {
            SummaTomlValue sub  = summa_toml_table();
            sub.as.table.origin = SUMMA_TOML_TBL_DOTTED;
            cur                 = summa_toml__table_insert_new(cur, part->key, part->len, sub);
            if (!cur) {
                summa_toml__fail_at(p, p->pos, "out of memory");
                return false;
            }
        } else {
            SummaTomlValue* existing = &cur->as.table.entries[idx].value;
            if (existing->type != SUMMA_TOML_TABLE || existing->as.table.origin != SUMMA_TOML_TBL_DOTTED) {
                summa_toml__fail_at(p, p->pos, "dotted key attempts to modify already defined table or value");
                return false;
            }
            cur = existing;
        }
    }
    const SummaTomlKeyPart* leaf = &kp->parts[kp->count - 1u];
    if (summa_toml__table_find_idx(cur, leaf->key, leaf->len) != SIZE_MAX) {
        summa_toml__fail_at(p, p->pos, "duplicate key in table");
        return false;
    }
    if (!summa_toml__table_insert_new(cur, leaf->key, leaf->len, val)) {
        summa_toml__fail_at(p, p->pos, "out of memory");
        return false;
    }
    return true;
}

/* ── Scalar Token Parsing (Int, Float, Bool, DateTime) ────────────────────── */

static bool summa_toml__is_token_delim(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == ',' || c == ']' || c == '}' || c == '#';
}

static bool summa_toml__parse_prefixed_int(const char* tok, size_t len, int base, int64_t* out) {
    if (len <= 2u) {
        return false;
    }
    uint64_t acc      = 0u;
    bool     prev_sep = true; /* forbid leading _ immediately after 0x/0o/0b */
    for (size_t i = 2u; i < len; ++i) {
        unsigned char c = (unsigned char)tok[i];
        if (c == '_') {
            if (prev_sep || i + 1u == len) {
                return false;
            }
            prev_sep = true;
            continue;
        }
        prev_sep       = false;
        uint32_t digit = 0u;
        if (base == 16) {
            if (!summa_toml__is_hex(c, &digit)) {
                return false;
            }
        } else if (base == 8) {
            if (c < '0' || c > '7') {
                return false;
            }
            digit = (uint32_t)(c - '0');
        } else {
            if (c != '0' && c != '1') {
                return false;
            }
            digit = (uint32_t)(c - '0');
        }
        uint64_t ub = (uint64_t)base;
        if (acc > ((uint64_t)INT64_MAX - digit) / ub) {
            return false;
        }
        acc = acc * ub + digit;
    }
    *out = (int64_t)acc;
    return true;
}

static bool summa_toml__parse_decimal_int(const char* tok, size_t len, int64_t* out) {
    size_t pos = 0u;
    bool   neg = false;
    if (tok[pos] == '+' || tok[pos] == '-') {
        neg = (tok[pos] == '-');
        ++pos;
    }
    if (pos >= len) {
        return false;
    }
    if (tok[pos] == '0') {
        if (pos + 1u != len) {
            return false;
        }
        *out = 0;
        return true;
    }
    uint64_t limit    = neg ? 9223372036854775808ULL : (uint64_t)INT64_MAX;
    uint64_t acc      = 0u;
    bool     prev_sep = true;
    for (size_t i = pos; i < len; ++i) {
        unsigned char c = (unsigned char)tok[i];
        if (c == '_') {
            if (prev_sep || i + 1u == len) {
                return false;
            }
            prev_sep = true;
            continue;
        }
        if (c < '0' || c > '9') {
            return false;
        }
        prev_sep       = false;
        uint64_t digit = (uint64_t)(c - '0');
        if (acc > (limit - digit) / 10ULL) {
            return false;
        }
        acc = acc * 10ULL + digit;
    }
    if (neg) {
        *out = (acc == 9223372036854775808ULL) ? INT64_MIN : -(int64_t)acc;
    } else {
        *out = (int64_t)acc;
    }
    return true;
}

static bool summa_toml__validate_and_strip_float(const char* tok, size_t len, char* clean, size_t cap) {
    size_t pos  = 0u;
    size_t clen = 0u;
    if (len == 0u || len >= cap) {
        return false;
    }
    if (tok[pos] == '+' || tok[pos] == '-') {
        clean[clen++] = tok[pos++];
    }
    if (pos >= len) {
        return false;
    }

    /* Integer part */
    if (tok[pos] == '0') {
        clean[clen++] = '0';
        ++pos;
        if (pos < len && tok[pos] != '.' && tok[pos] != 'e' && tok[pos] != 'E') {
            return false;
        }
    } else if (tok[pos] >= '1' && tok[pos] <= '9') {
        bool prev_sep = false;
        while (pos < len && ((tok[pos] >= '0' && tok[pos] <= '9') || tok[pos] == '_')) {
            if (tok[pos] == '_') {
                if (prev_sep || pos + 1u >= len || tok[pos + 1u] < '0' || tok[pos + 1u] > '9') {
                    return false;
                }
                prev_sep = true;
            } else {
                prev_sep      = false;
                clean[clen++] = tok[pos];
            }
            ++pos;
        }
    } else {
        return false;
    }

    bool seen_frac_or_exp = false;
    if (pos < len && tok[pos] == '.') {
        seen_frac_or_exp = true;
        clean[clen++]    = '.';
        ++pos;
        if (pos >= len || tok[pos] < '0' || tok[pos] > '9') {
            return false;
        }
        bool prev_sep = false;
        while (pos < len && ((tok[pos] >= '0' && tok[pos] <= '9') || tok[pos] == '_')) {
            if (tok[pos] == '_') {
                if (prev_sep || pos + 1u >= len || tok[pos + 1u] < '0' || tok[pos + 1u] > '9') {
                    return false;
                }
                prev_sep = true;
            } else {
                prev_sep      = false;
                clean[clen++] = tok[pos];
            }
            ++pos;
        }
    }

    if (pos < len && (tok[pos] == 'e' || tok[pos] == 'E')) {
        seen_frac_or_exp = true;
        clean[clen++]    = tok[pos++];
        if (pos < len && (tok[pos] == '+' || tok[pos] == '-')) {
            clean[clen++] = tok[pos++];
        }
        if (pos >= len || tok[pos] < '0' || tok[pos] > '9') {
            return false;
        }
        bool prev_sep = false;
        while (pos < len && ((tok[pos] >= '0' && tok[pos] <= '9') || tok[pos] == '_')) {
            if (tok[pos] == '_') {
                if (prev_sep || pos + 1u >= len || tok[pos + 1u] < '0' || tok[pos + 1u] > '9') {
                    return false;
                }
                prev_sep = true;
            } else {
                prev_sep      = false;
                clean[clen++] = tok[pos];
            }
            ++pos;
        }
    }

    if (!seen_frac_or_exp || pos != len) {
        return false;
    }
    clean[clen] = '\0';
    return true;
}

static bool summa_toml__parse_scalar(SummaTomlParser* p, SummaTomlValue* out) {
    size_t start = p->pos;
    size_t end   = start;
    while (end < p->len && !summa_toml__is_token_delim(p->src[end])) {
        ++end;
    }

    /* Disambiguate space-separated RFC 3339 date-time: YYYY-MM-DD HH:MM:SS... */
    if (end - start == 10u && p->src[start + 4u] == '-' && p->src[start + 7u] == '-' && end < p->len &&
        p->src[end] == ' ' && end + 8u < p->len && p->src[end + 3u] == ':' && p->src[end + 6u] == ':' &&
        p->src[end + 1u] >= '0' && p->src[end + 1u] <= '9' && p->src[end + 2u] >= '0' && p->src[end + 2u] <= '9') {
        ++end;
        while (end < p->len && !summa_toml__is_token_delim(p->src[end])) {
            ++end;
        }
    }

    size_t      tlen = end - start;
    const char* tok  = p->src + start;
    if (tlen == 0u) {
        summa_toml__fail_at(p, start, "expected value");
        return false;
    }
    p->pos = end;

    if (tlen == 4u && memcmp(tok, "true", 4u) == 0) {
        *out = summa_toml_bool(true);
        return true;
    }
    if (tlen == 5u && memcmp(tok, "false", 5u) == 0) {
        *out = summa_toml_bool(false);
        return true;
    }

    if ((tlen == 3u && memcmp(tok, "inf", 3u) == 0) || (tlen == 4u && memcmp(tok, "+inf", 4u) == 0)) {
        *out = summa_toml_float(INFINITY);
        return true;
    }
    if (tlen == 4u && memcmp(tok, "-inf", 4u) == 0) {
        *out = summa_toml_float(-INFINITY);
        return true;
    }
    if ((tlen == 3u && memcmp(tok, "nan", 3u) == 0) || (tlen == 4u && memcmp(tok, "+nan", 4u) == 0) ||
        (tlen == 4u && memcmp(tok, "-nan", 4u) == 0)) {
        double nv = NAN;
        *out      = summa_toml_float(tok[0] == '-' ? -nv : nv);
        return true;
    }

    SummaTomlDateTime dt = {0};
    if (memchr(tok, ':', tlen) != nullptr ||
        (tlen >= 10u && tok[4] == '-' && tok[7] == '-' && tok[0] >= '0' && tok[0] <= '9')) {
        if (summa_toml_datetime_parse(tok, tlen, &dt)) {
            *out = summa_toml_datetime(dt);
            return true;
        }
        summa_toml__fail_at(p, start, "invalid date or time literal");
        return false;
    }

    if (tlen >= 3u && tok[0] == '0' && (tok[1] == 'x' || tok[1] == 'o' || tok[1] == 'b')) {
        int     base = tok[1] == 'x' ? 16 : (tok[1] == 'o' ? 8 : 2);
        int64_t iv   = 0;
        if (!summa_toml__parse_prefixed_int(tok, tlen, base, &iv)) {
            summa_toml__fail_at(p, start, "invalid or out-of-range prefixed integer");
            return false;
        }
        *out = summa_toml_int(iv);
        return true;
    }

    bool is_float =
        (memchr(tok, '.', tlen) != nullptr || memchr(tok, 'e', tlen) != nullptr || memchr(tok, 'E', tlen) != nullptr);
    if (!is_float) {
        int64_t iv = 0;
        if (!summa_toml__parse_decimal_int(tok, tlen, &iv)) {
            summa_toml__fail_at(p, start, "invalid or out-of-range integer literal");
            return false;
        }
        *out = summa_toml_int(iv);
        return true;
    }

    char clean[512];
    if (!summa_toml__validate_and_strip_float(tok, tlen, clean, sizeof(clean))) {
        summa_toml__fail_at(p, start, "invalid float literal");
        return false;
    }
    errno       = 0;
    char*  endp = nullptr;
    double fv   = strtod(clean, &endp);
    if (endp == clean || *endp != '\0' || (errno == ERANGE && (fv == HUGE_VAL || fv == -HUGE_VAL))) {
        summa_toml__fail_at(p, start, "float literal out of range");
        return false;
    }
    *out = summa_toml_float(fv);
    return true;
}

/* ── Recursive Value Parser ───────────────────────────────────────────────── */

static bool summa_toml__parse_value(SummaTomlParser* p, size_t depth, SummaTomlValue* out);

static bool summa_toml__parse_array(SummaTomlParser* p, size_t depth, SummaTomlValue* out) {
    if (depth >= p->max_depth) {
        summa_toml__fail_at(p, p->pos, "maximum TOML nesting depth exceeded");
        return false;
    }
    ++p->pos; /* '[' */
    SummaTomlValue arr = summa_toml_array();

    for (;;) {
        summa_toml__skip_ws_nl_comments(p);
        if (p->pos >= p->len) {
            summa_toml_free(&arr);
            summa_toml__fail_at(p, p->pos, "unterminated array");
            return false;
        }
        if (p->src[p->pos] == ']') {
            ++p->pos;
            *out = arr;
            return true;
        }
        SummaTomlValue elem = {0};
        if (!summa_toml__parse_value(p, depth + 1u, &elem)) {
            summa_toml_free(&arr);
            return false;
        }
        if (!summa_toml_array_push(&arr, elem)) {
            summa_toml_free(&elem);
            summa_toml_free(&arr);
            summa_toml__fail_at(p, p->pos, "out of memory");
            return false;
        }
        summa_toml__skip_ws_nl_comments(p);
        if (p->pos >= p->len) {
            summa_toml_free(&arr);
            summa_toml__fail_at(p, p->pos, "unterminated array");
            return false;
        }
        if (p->src[p->pos] == ',') {
            ++p->pos;
            continue;
        }
        if (p->src[p->pos] == ']') {
            ++p->pos;
            *out = arr;
            return true;
        }
        summa_toml_free(&arr);
        summa_toml__fail_at(p, p->pos, "expected ',' or ']' in array");
        return false;
    }
}

static bool summa_toml__parse_inline_table(SummaTomlParser* p, size_t depth, SummaTomlValue* out) {
    if (depth >= p->max_depth) {
        summa_toml__fail_at(p, p->pos, "maximum TOML nesting depth exceeded");
        return false;
    }
    ++p->pos; /* '{' */
    SummaTomlValue tbl  = summa_toml_table();
    tbl.as.table.origin = SUMMA_TOML_TBL_INLINE;

    summa_toml__skip_ws(p);
    if (p->pos < p->len && p->src[p->pos] == '}') {
        ++p->pos;
        *out = tbl;
        return true;
    }

    for (;;) {
        summa_toml__skip_ws(p);
        if (p->pos >= p->len || p->src[p->pos] == '\n' || p->src[p->pos] == '\r') {
            summa_toml_free(&tbl);
            summa_toml__fail_at(p, p->pos, "newlines and unterminated braces are invalid inside inline table");
            return false;
        }
        if (p->src[p->pos] == '}') {
            summa_toml_free(&tbl);
            summa_toml__fail_at(p, p->pos, "trailing comma is not allowed in inline table");
            return false;
        }

        SummaTomlKeyPath kp = {0};
        if (!summa_toml__parse_key_path(p, &kp)) {
            summa_toml_free(&tbl);
            return false;
        }
        summa_toml__skip_ws(p);
        if (p->pos >= p->len || p->src[p->pos] != '=') {
            summa_toml__free_key_path(&kp);
            summa_toml_free(&tbl);
            summa_toml__fail_at(p, p->pos, "expected '=' after key in inline table");
            return false;
        }
        ++p->pos;
        summa_toml__skip_ws(p);

        SummaTomlValue val = {0};
        if (!summa_toml__parse_value(p, depth + 1u, &val)) {
            summa_toml__free_key_path(&kp);
            summa_toml_free(&tbl);
            return false;
        }
        if (!summa_toml__insert_dotted_kv(p, &tbl, &kp, val)) {
            summa_toml_free(&val);
            summa_toml__free_key_path(&kp);
            summa_toml_free(&tbl);
            return false;
        }
        summa_toml__free_key_path(&kp);

        summa_toml__skip_ws(p);
        if (p->pos < p->len && p->src[p->pos] == ',') {
            ++p->pos;
            continue;
        }
        if (p->pos < p->len && p->src[p->pos] == '}') {
            ++p->pos;
            *out = tbl;
            return true;
        }
        summa_toml_free(&tbl);
        summa_toml__fail_at(p, p->pos, "expected ',' or '}' in inline table");
        return false;
    }
}

static bool summa_toml__parse_value(SummaTomlParser* p, size_t depth, SummaTomlValue* out) {
    if (p->pos >= p->len) {
        summa_toml__fail_at(p, p->pos, "expected value");
        return false;
    }
    char c = p->src[p->pos];
    if (c == '"') {
        char*  s = nullptr;
        size_t n = 0u;
        if (!summa_toml__parse_basic_string(p, true, &s, &n)) {
            return false;
        }
        out->type           = SUMMA_TOML_STRING;
        out->as.string.data = s;
        out->as.string.len  = n;
        return true;
    }
    if (c == '\'') {
        char*  s = nullptr;
        size_t n = 0u;
        if (!summa_toml__parse_literal_string(p, true, &s, &n)) {
            return false;
        }
        out->type           = SUMMA_TOML_STRING;
        out->as.string.data = s;
        out->as.string.len  = n;
        return true;
    }
    if (c == '[') {
        return summa_toml__parse_array(p, depth, out);
    }
    if (c == '{') {
        return summa_toml__parse_inline_table(p, depth, out);
    }
    return summa_toml__parse_scalar(p, out);
}

/* ── Top-Level Parse Entrypoints ──────────────────────────────────────────── */

SummaTomlResult summa_toml_parse_opts(const char* input, size_t len, const SummaTomlParseOptions* opts) {
    SummaTomlResult res = {0};
    if (!input && len > 0u) {
        res.error.line = 1u;
        res.error.col  = 1u;
        snprintf(res.error.message, sizeof(res.error.message), "null input buffer");
        return res;
    }

    size_t max_depth = (opts && opts->max_depth > 0u) ? opts->max_depth : SUMMA_TOML_DEFAULT_MAX_DEPTH;
    if (max_depth > SUMMA_TOML__SAFETY_DEPTH) {
        max_depth = SUMMA_TOML__SAFETY_DEPTH;
    }

    SummaTomlParser p = {
        .src       = input ? input : "",
        .len       = len,
        .pos       = 0u,
        .max_depth = max_depth,
    };

    if (!summa_toml__validate_input(&p)) {
        res.error = p.err;
        return res;
    }

    SummaTomlValue root       = summa_toml_table();
    root.as.table.origin      = SUMMA_TOML_TBL_OPEN;
    SummaTomlValue* cur_table = &root;

    for (;;) {
        summa_toml__skip_ws_nl_comments(&p);
        if (p.pos >= p.len) {
            break;
        }

        if (p.src[p.pos] == '[') {
            bool is_aot = (p.pos + 1u < p.len && p.src[p.pos + 1u] == '[');
            p.pos += is_aot ? 2u : 1u;
            summa_toml__skip_ws(&p);

            SummaTomlKeyPath kp = {0};
            if (!summa_toml__parse_key_path(&p, &kp)) {
                summa_toml_free(&root);
                res.error = p.err;
                return res;
            }
            summa_toml__skip_ws(&p);

            if (is_aot) {
                if (p.pos + 1u >= p.len || p.src[p.pos] != ']' || p.src[p.pos + 1u] != ']') {
                    summa_toml__free_key_path(&kp);
                    summa_toml__fail_at(&p, p.pos, "expected ']]' closing array of tables header");
                    summa_toml_free(&root);
                    res.error = p.err;
                    return res;
                }
                p.pos += 2u;
                if (!summa_toml__expect_eol(&p)) {
                    summa_toml__free_key_path(&kp);
                    summa_toml_free(&root);
                    res.error = p.err;
                    return res;
                }
                cur_table = summa_toml__open_array_table(&p, &root, &kp);
            } else {
                if (p.pos >= p.len || p.src[p.pos] != ']') {
                    summa_toml__free_key_path(&kp);
                    summa_toml__fail_at(&p, p.pos, "expected ']' closing table header");
                    summa_toml_free(&root);
                    res.error = p.err;
                    return res;
                }
                ++p.pos;
                if (!summa_toml__expect_eol(&p)) {
                    summa_toml__free_key_path(&kp);
                    summa_toml_free(&root);
                    res.error = p.err;
                    return res;
                }
                cur_table = summa_toml__open_std_table(&p, &root, &kp);
            }

            summa_toml__free_key_path(&kp);
            if (!cur_table) {
                summa_toml_free(&root);
                res.error = p.err;
                return res;
            }
            continue;
        }

        SummaTomlKeyPath kp = {0};
        if (!summa_toml__parse_key_path(&p, &kp)) {
            summa_toml_free(&root);
            res.error = p.err;
            return res;
        }
        summa_toml__skip_ws(&p);
        if (p.pos >= p.len || p.src[p.pos] != '=') {
            summa_toml__free_key_path(&kp);
            summa_toml__fail_at(&p, p.pos, "expected '=' after key");
            summa_toml_free(&root);
            res.error = p.err;
            return res;
        }
        ++p.pos;
        summa_toml__skip_ws(&p);

        SummaTomlValue val = {0};
        if (!summa_toml__parse_value(&p, 0u, &val)) {
            summa_toml__free_key_path(&kp);
            summa_toml_free(&root);
            res.error = p.err;
            return res;
        }
        if (!summa_toml__expect_eol(&p)) {
            summa_toml_free(&val);
            summa_toml__free_key_path(&kp);
            summa_toml_free(&root);
            res.error = p.err;
            return res;
        }
        if (!summa_toml__insert_dotted_kv(&p, cur_table, &kp, val)) {
            summa_toml_free(&val);
            summa_toml__free_key_path(&kp);
            summa_toml_free(&root);
            res.error = p.err;
            return res;
        }
        summa_toml__free_key_path(&kp);
    }

    res.ok    = true;
    res.value = root;
    return res;
}

SummaTomlResult summa_toml_parse(const char* input, size_t len) {
    return summa_toml_parse_opts(input, len, nullptr);
}

SummaTomlResult summa_toml_parse_cstr(const char* input) {
    if (!input) {
        return summa_toml_parse_opts(nullptr, 1u, nullptr);
    }
    return summa_toml_parse_opts(input, strlen(input), nullptr);
}

SummaTomlResult summa_toml_parse_file(const char* path, const SummaTomlParseOptions* opts) {
    SummaTomlResult res = {0};
    res.error.line      = 1u;
    res.error.col       = 1u;
    if (!path || path[0] == '\0') {
        snprintf(res.error.message, sizeof(res.error.message), "invalid TOML file path");
        return res;
    }

    FILE* fp = fopen(path, "rb");
    if (!fp) {
        snprintf(res.error.message, sizeof(res.error.message), "unable to open TOML file");
        return res;
    }

    SummaTomlBuf buf = {0};
    char         chunk[4096];
    for (;;) {
        size_t n = fread(chunk, 1u, sizeof(chunk), fp);
        if (n > 0u) {
            if (buf.len + n > SUMMA_TOML__MAX_FILE_BYTES || !summa_toml__buf_append(&buf, chunk, n)) {
                free(buf.data);
                fclose(fp);
                snprintf(res.error.message, sizeof(res.error.message), "out of memory or file exceeds limit");
                return res;
            }
        }
        if (n < sizeof(chunk)) {
            if (ferror(fp)) {
                free(buf.data);
                fclose(fp);
                snprintf(res.error.message, sizeof(res.error.message), "error reading TOML file");
                return res;
            }
            break;
        }
    }
    fclose(fp);

    res = summa_toml_parse_opts(buf.data ? buf.data : "", buf.len, opts);
    free(buf.data);
    return res;
}

/* ── Serializer ───────────────────────────────────────────────────────────── */

static bool summa_toml__write_escaped_string(SummaTomlBuf* b, const char* s, size_t len) {
    if (!summa_toml__buf_push(b, '"')) {
        return false;
    }
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        switch (c) {
        case '"':
            if (!summa_toml__buf_cstr(b, "\\\"")) {
                return false;
            }
            break;
        case '\\':
            if (!summa_toml__buf_cstr(b, "\\\\")) {
                return false;
            }
            break;
        case '\b':
            if (!summa_toml__buf_cstr(b, "\\b")) {
                return false;
            }
            break;
        case '\t':
            if (!summa_toml__buf_cstr(b, "\\t")) {
                return false;
            }
            break;
        case '\n':
            if (!summa_toml__buf_cstr(b, "\\n")) {
                return false;
            }
            break;
        case '\f':
            if (!summa_toml__buf_cstr(b, "\\f")) {
                return false;
            }
            break;
        case '\r':
            if (!summa_toml__buf_cstr(b, "\\r")) {
                return false;
            }
            break;
        default:
            if (c < 0x20u || c == 0x7Fu) {
                static const char HEX[]  = "0123456789ABCDEF";
                char              esc[6] = {'\\', 'u', '0', '0', HEX[(c >> 4u) & 0xFu], HEX[c & 0xFu]};
                if (!summa_toml__buf_append(b, esc, sizeof(esc))) {
                    return false;
                }
            } else {
                if (!summa_toml__buf_push(b, (char)c)) {
                    return false;
                }
            }
            break;
        }
    }
    return summa_toml__buf_push(b, '"');
}

static bool summa_toml__write_key(SummaTomlBuf* b, const char* key, size_t len) {
    bool bare = (len > 0u);
    for (size_t i = 0u; i < len && bare; ++i) {
        if (!summa_toml__is_bare_char((unsigned char)key[i])) {
            bare = false;
        }
    }
    if (bare) {
        return summa_toml__buf_append(b, key, len);
    }
    return summa_toml__write_escaped_string(b, key ? key : "", len);
}

static bool summa_toml__is_aot_candidate(const SummaTomlValue* v) {
    if (!v || v->type != SUMMA_TOML_ARRAY || !v->as.array.is_array_of_tables || v->as.array.len == 0u) {
        return false;
    }
    for (size_t i = 0u; i < v->as.array.len; ++i) {
        if (v->as.array.items[i].type != SUMMA_TOML_TABLE) {
            return false;
        }
    }
    return true;
}

static bool summa_toml__write_inline_value(SummaTomlBuf* b, const SummaTomlValue* v, size_t depth) {
    if (!v || depth > SUMMA_TOML__SAFETY_DEPTH) {
        return false;
    }
    switch (v->type) {
    case SUMMA_TOML_STRING:
        return summa_toml__write_escaped_string(b, v->as.string.data ? v->as.string.data : "", v->as.string.len);
    case SUMMA_TOML_INT: {
        char num[32];
        int  n = snprintf(num, sizeof(num), "%lld", (long long)v->as.integer);
        return n > 0 && (size_t)n < sizeof(num) && summa_toml__buf_append(b, num, (size_t)n);
    }
    case SUMMA_TOML_FLOAT: {
        double d = v->as.floating;
        if (isnan(d)) {
            return summa_toml__buf_cstr(b, signbit(d) ? "-nan" : "nan");
        }
        if (isinf(d)) {
            return summa_toml__buf_cstr(b, d < 0.0 ? "-inf" : "inf");
        }
        if (d == 0.0) {
            return summa_toml__buf_cstr(b, signbit(d) ? "-0.0" : "0.0");
        }
        char num[64];
        int  n = snprintf(num, sizeof(num), "%.17g", d);
        if (n <= 0 || (size_t)n >= sizeof(num)) {
            return false;
        }
        if (!summa_toml__buf_append(b, num, (size_t)n)) {
            return false;
        }
        if (!strchr(num, '.') && !strchr(num, 'e') && !strchr(num, 'E')) {
            return summa_toml__buf_cstr(b, ".0");
        }
        return true;
    }
    case SUMMA_TOML_BOOL:
        return summa_toml__buf_cstr(b, v->as.boolean ? "true" : "false");
    case SUMMA_TOML_DATETIME: {
        char   dt[64];
        size_t n = summa_toml_datetime_format(&v->as.datetime, dt, sizeof(dt));
        return n > 0u && summa_toml__buf_append(b, dt, n);
    }
    case SUMMA_TOML_ARRAY:
        if (!summa_toml__buf_push(b, '[')) {
            return false;
        }
        for (size_t i = 0u; i < v->as.array.len; ++i) {
            if (i > 0u && !summa_toml__buf_cstr(b, ", ")) {
                return false;
            }
            if (!summa_toml__write_inline_value(b, &v->as.array.items[i], depth + 1u)) {
                return false;
            }
        }
        return summa_toml__buf_push(b, ']');
    case SUMMA_TOML_TABLE:
        if (!summa_toml__buf_push(b, '{')) {
            return false;
        }
        for (size_t i = 0u; i < v->as.table.len; ++i) {
            if (i > 0u && !summa_toml__buf_cstr(b, ", ")) {
                return false;
            }
            const SummaTomlMember* m = &v->as.table.entries[i];
            if (!summa_toml__write_key(b, m->key, m->key_len) || !summa_toml__buf_cstr(b, " = ") ||
                !summa_toml__write_inline_value(b, &m->value, depth + 1u)) {
                return false;
            }
        }
        return summa_toml__buf_push(b, '}');
    }
    return false;
}

static bool summa_toml__write_table_contents(SummaTomlBuf*         b,
                                             const SummaTomlValue* tbl,
                                             const char*           prefix,
                                             size_t                prefix_len,
                                             size_t                depth,
                                             bool*                 has_output) {
    if (!tbl || tbl->type != SUMMA_TOML_TABLE || depth > SUMMA_TOML__SAFETY_DEPTH) {
        return false;
    }

    /* Pass 1: inline key = value pairs (scalars, regular arrays) */
    for (size_t i = 0u; i < tbl->as.table.len; ++i) {
        const SummaTomlMember* m = &tbl->as.table.entries[i];
        if (m->value.type == SUMMA_TOML_TABLE || summa_toml__is_aot_candidate(&m->value)) {
            continue;
        }
        if (!summa_toml__write_key(b, m->key, m->key_len) || !summa_toml__buf_cstr(b, " = ") ||
            !summa_toml__write_inline_value(b, &m->value, depth + 1u) || !summa_toml__buf_push(b, '\n')) {
            return false;
        }
        *has_output = true;
    }

    /* Pass 2: subtables and arrays of tables */
    for (size_t i = 0u; i < tbl->as.table.len; ++i) {
        const SummaTomlMember* m = &tbl->as.table.entries[i];
        if (m->value.type != SUMMA_TOML_TABLE && !summa_toml__is_aot_candidate(&m->value)) {
            continue;
        }

        SummaTomlBuf sub_path = {0};
        if (prefix_len > 0u) {
            if (!summa_toml__buf_append(&sub_path, prefix, prefix_len) || !summa_toml__buf_push(&sub_path, '.')) {
                free(sub_path.data);
                return false;
            }
        }
        if (!summa_toml__write_key(&sub_path, m->key, m->key_len)) {
            free(sub_path.data);
            return false;
        }

        if (m->value.type == SUMMA_TOML_TABLE) {
            if (*has_output && !summa_toml__buf_push(b, '\n')) {
                free(sub_path.data);
                return false;
            }
            if (!summa_toml__buf_push(b, '[') || !summa_toml__buf_append(b, sub_path.data, sub_path.len) ||
                !summa_toml__buf_cstr(b, "]\n")) {
                free(sub_path.data);
                return false;
            }
            *has_output = true;
            if (!summa_toml__write_table_contents(b, &m->value, sub_path.data, sub_path.len, depth + 1u, has_output)) {
                free(sub_path.data);
                return false;
            }
        } else {
            for (size_t j = 0u; j < m->value.as.array.len; ++j) {
                if (*has_output && !summa_toml__buf_push(b, '\n')) {
                    free(sub_path.data);
                    return false;
                }
                if (!summa_toml__buf_cstr(b, "[[") || !summa_toml__buf_append(b, sub_path.data, sub_path.len) ||
                    !summa_toml__buf_cstr(b, "]]\n")) {
                    free(sub_path.data);
                    return false;
                }
                *has_output = true;
                if (!summa_toml__write_table_contents(
                        b, &m->value.as.array.items[j], sub_path.data, sub_path.len, depth + 1u, has_output)) {
                    free(sub_path.data);
                    return false;
                }
            }
        }

        free(sub_path.data);
    }

    return true;
}

SummaTomlStringResult summa_toml_stringify(const SummaTomlValue* root) {
    SummaTomlStringResult res = {0};
    if (!root || root->type != SUMMA_TOML_TABLE) {
        return res;
    }

    SummaTomlBuf b          = {0};
    bool         has_output = false;
    if (!summa_toml__write_table_contents(&b, root, "", 0u, 0u, &has_output)) {
        free(b.data);
        return res;
    }

    char* final = summa_toml__dup_bytes(b.data ? b.data : "", b.len);
    free(b.data);
    if (!final) {
        return res;
    }
    res.ok   = true;
    res.data = final;
    res.len  = b.len;
    return res;
}

void summa_toml_free_string(SummaTomlStringResult* res) {
    if (!res) {
        return;
    }
    free(res->data);
    *res = (SummaTomlStringResult){0};
}

#endif /* SUMMA_TOML_IMPLEMENTATION_ONCE */
#endif /* SUMMA_TOML_IMPLEMENTATION */
