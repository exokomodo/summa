#ifndef SUMMA_LOG_H
#define SUMMA_LOG_H

/*
 * summa/log/log.h — Zero-dependency C23 structured logger (plain text, ANSI
 *                   color, and RFC 8259 NDJSON) with child loggers, rotating
 *                   file sinks, bounded ring buffer sink, and lock-free level
 *                   filtering.
 *
 * Single-file STB-style C23 library. Built on summa/time/time.h.
 *
 * Define SUMMA_LOG_IMPLEMENTATION in exactly one translation unit before
 * including this header. The linked binary must also compile
 * SUMMA_TIME_IMPLEMENTATION.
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
#include <stdio.h>
#include <summa/time/time.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_LOG_MAX_SINKS 16u

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum SummaLogLevel {
    SUMMA_LOG_TRACE = 0,
    SUMMA_LOG_DEBUG,
    SUMMA_LOG_INFO,
    SUMMA_LOG_WARN,
    SUMMA_LOG_ERROR,
    SUMMA_LOG_FATAL,
    SUMMA_LOG_OFF,
} SummaLogLevel;

typedef enum SummaLogFormat {
    SUMMA_LOG_FMT_TEXT = 0,
    SUMMA_LOG_FMT_TEXT_COLOR,
    SUMMA_LOG_FMT_JSON,
} SummaLogFormat;

typedef enum SummaLogFieldKind {
    SUMMA_LOG_FIELD_STR = 0,
    SUMMA_LOG_FIELD_I64,
    SUMMA_LOG_FIELD_U64,
    SUMMA_LOG_FIELD_F64,
    SUMMA_LOG_FIELD_BOOL,
    SUMMA_LOG_FIELD_NULL,
} SummaLogFieldKind;

typedef struct SummaLogField {
    const char*       key;
    SummaLogFieldKind kind;
    union {
        struct {
            const char* data;
            size_t      len;
        } str;
        int64_t  i64;
        uint64_t u64;
        double   f64;
        bool     b;
    } as;
} SummaLogField;

typedef struct SummaLogRecord {
    SummaInstant         ts;
    SummaLogLevel        level;
    const char*          logger_name;
    const char*          file;
    int                  line;
    const char*          msg;
    const SummaLogField* fields;
    size_t               field_count;
} SummaLogRecord;

typedef struct SummaLogConfig {
    const char*   name;
    SummaLogLevel min_level;
    bool          include_source; /* include file:line source location when non-null */
    SummaInstant (*now_fn)(void* ctx);
    void* now_ctx;
} SummaLogConfig;

typedef struct SummaLogStats {
    uint64_t emitted;
    uint64_t dropped;
    uint64_t sink_errors;
    uint64_t rotations;
} SummaLogStats;

typedef struct SummaLogger  SummaLogger;
typedef struct SummaLogRing SummaLogRing;

typedef void (*SummaLogSinkFn)(const SummaLogRecord* rec, const char* formatted, size_t formatted_len, void* ctx);

/* ── Field Constructors ───────────────────────────────────────────────────── */

SummaLogField summa_log_field_str(const char* key, const char* val);
SummaLogField summa_log_field_str_n(const char* key, const char* val, size_t len);
SummaLogField summa_log_field_i64(const char* key, int64_t val);
SummaLogField summa_log_field_u64(const char* key, uint64_t val);
SummaLogField summa_log_field_f64(const char* key, double val);
SummaLogField summa_log_field_bool(const char* key, bool val);
SummaLogField summa_log_field_null(const char* key);

#define SUMMA_LOG_STR(k, v) summa_log_field_str((k), (v))
#define SUMMA_LOG_STRN(k, v, n) summa_log_field_str_n((k), (v), (n))
#define SUMMA_LOG_I64(k, v) summa_log_field_i64((k), (v))
#define SUMMA_LOG_U64(k, v) summa_log_field_u64((k), (v))
#define SUMMA_LOG_F64(k, v) summa_log_field_f64((k), (v))
#define SUMMA_LOG_BOOL(k, v) summa_log_field_bool((k), (v))
#define SUMMA_LOG_NULL(k) summa_log_field_null((k))

/* ── Core API ─────────────────────────────────────────────────────────────── */

const char*    summa_log_level_name(SummaLogLevel lvl);
bool           summa_log_level_parse(const char* name, SummaLogLevel* out);
SummaLogConfig summa_log_config_default(const char* name);

SummaLogger* summa_log_create(const SummaLogConfig* cfg);

/* Creates a child logger sharing the root sinks and stats via atomic refcount,
 * inheriting parent bound fields + optional sub-logger name and additional fields.
 * Parent and children may be destroyed in any order. */
SummaLogger*
summa_log_child(SummaLogger* parent, const char* sub_name_or_null, const SummaLogField* fields, size_t field_count);

void summa_log_destroy(SummaLogger* logger);

void          summa_log_set_level(SummaLogger* logger, SummaLogLevel min_level);
SummaLogLevel summa_log_get_level(const SummaLogger* logger);

bool summa_log_add_stream_sink(
    SummaLogger* logger, FILE* fp, SummaLogLevel min_level, SummaLogFormat fmt, bool close_on_destroy);

bool summa_log_add_rotating_file_sink(SummaLogger*   logger,
                                      const char*    path,
                                      size_t         max_bytes,
                                      uint32_t       max_backups,
                                      SummaLogLevel  min_level,
                                      SummaLogFormat fmt);

SummaLogRing* summa_log_ring_create(size_t capacity);
void          summa_log_ring_destroy(SummaLogRing* ring);
size_t        summa_log_ring_count(SummaLogRing* ring);
/* Copies the `index`-th oldest formatted line (without trailing NUL wait: always
 * NUL-terminated; caller frees `*out_line`). Returns false if out of bounds. */
bool summa_log_ring_get(SummaLogRing* ring, size_t index, char** out_line, size_t* out_len);
void summa_log_ring_clear(SummaLogRing* ring);

bool summa_log_add_ring_sink(
    SummaLogger* logger, SummaLogRing* ring, SummaLogLevel min_level, SummaLogFormat fmt, bool take_ownership);

bool summa_log_add_callback_sink(
    SummaLogger* logger, SummaLogSinkFn cb, void* ctx, SummaLogLevel min_level, SummaLogFormat fmt);

void summa_log_emit_loc(SummaLogger*         logger,
                        SummaLogLevel        lvl,
                        const char*          file,
                        int                  line,
                        const char*          msg,
                        const SummaLogField* fields,
                        size_t               field_count);

void          summa_log_flush(SummaLogger* logger);
SummaLogStats summa_log_stats(const SummaLogger* logger);

/* ── ISO C23 Variadic Macros ──────────────────────────────────────────────── */

#define SUMMA_LOG_EMIT(logger, lvl, msg, ...)                                                    \
    do {                                                                                         \
        const SummaLogField _summa_log_fields_[] = {__VA_ARGS__ __VA_OPT__(, ){.key = nullptr}}; \
        summa_log_emit_loc((logger),                                                             \
                           (lvl),                                                                \
                           __FILE__,                                                             \
                           __LINE__,                                                             \
                           (msg),                                                                \
                           _summa_log_fields_,                                                   \
                           (sizeof(_summa_log_fields_) / sizeof(_summa_log_fields_[0])) - 1u);   \
    } while (0)

#define SUMMA_LOG_TRACE_F(logger, msg, ...) SUMMA_LOG_EMIT((logger), SUMMA_LOG_TRACE, (msg)__VA_OPT__(, ) __VA_ARGS__)
#define SUMMA_LOG_DEBUG_F(logger, msg, ...) SUMMA_LOG_EMIT((logger), SUMMA_LOG_DEBUG, (msg)__VA_OPT__(, ) __VA_ARGS__)
#define SUMMA_LOG_INFO_F(logger, msg, ...) SUMMA_LOG_EMIT((logger), SUMMA_LOG_INFO, (msg)__VA_OPT__(, ) __VA_ARGS__)
#define SUMMA_LOG_WARN_F(logger, msg, ...) SUMMA_LOG_EMIT((logger), SUMMA_LOG_WARN, (msg)__VA_OPT__(, ) __VA_ARGS__)
#define SUMMA_LOG_ERROR_F(logger, msg, ...) SUMMA_LOG_EMIT((logger), SUMMA_LOG_ERROR, (msg)__VA_OPT__(, ) __VA_ARGS__)
#define SUMMA_LOG_FATAL_F(logger, msg, ...) SUMMA_LOG_EMIT((logger), SUMMA_LOG_FATAL, (msg)__VA_OPT__(, ) __VA_ARGS__)

#endif /* SUMMA_LOG_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_LOG_IMPLEMENTATION
#ifndef SUMMA_LOG_IMPLEMENTATION_ONCE
#define SUMMA_LOG_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

typedef enum SummaLogSinkKind {
    SUMMA_LOG_SINK_STREAM = 0,
    SUMMA_LOG_SINK_ROTATING,
    SUMMA_LOG_SINK_RING,
    SUMMA_LOG_SINK_CALLBACK,
} SummaLogSinkKind;

typedef struct SummaLogSink {
    SummaLogSinkKind kind;
    SummaLogLevel    min_level;
    SummaLogFormat   fmt;
    FILE*            fp;
    bool             close_on_destroy;
    char*            file_path;
    size_t           max_bytes;
    uint32_t         max_backups;
    size_t           current_bytes;
    SummaLogRing*    ring;
    bool             own_ring;
    SummaLogSinkFn   cb;
    void*            cb_ctx;
} SummaLogSink;

typedef struct SummaLogCore {
    _Atomic uint32_t refcount;
    pthread_mutex_t  mu;
    bool             mu_init;
    bool             include_source;
    SummaInstant (*now_fn)(void* ctx);
    void*            now_ctx;
    SummaLogSink     sinks[SUMMA_LOG_MAX_SINKS];
    size_t           sink_count;
    _Atomic uint64_t emitted;
    _Atomic uint64_t dropped;
    _Atomic uint64_t sink_errors;
    _Atomic uint64_t rotations;
} SummaLogCore;

typedef struct SummaLogOwnedField {
    char*             key;
    SummaLogFieldKind kind;
    char*             str_data;
    size_t            str_len;
    int64_t           i64;
    uint64_t          u64;
    double            f64;
    bool              b;
} SummaLogOwnedField;

struct SummaLogger {
    SummaLogCore*       core;
    _Atomic int         min_level;
    char*               name;
    SummaLogOwnedField* bound;
    size_t              bound_count;
};

struct SummaLogRing {
    pthread_mutex_t mu;
    bool            mu_init;
    size_t          cap;
    size_t          head;
    size_t          count;
    char**          lines;
    size_t*         lens;
};

/* ── Growable Formatting Buffer ───────────────────────────────────────────── */

typedef struct SummaLogStrBuf {
    char   inline_buf[1024];
    char*  data;
    size_t len;
    size_t cap;
    bool   oom;
} SummaLogStrBuf;

static void summa_log__buf_init(SummaLogStrBuf* b) {
    b->data    = b->inline_buf;
    b->len     = 0u;
    b->cap     = sizeof(b->inline_buf);
    b->oom     = false;
    b->data[0] = '\0';
}

static void summa_log__buf_free(SummaLogStrBuf* b) {
    if (b->data && b->data != b->inline_buf)
        free(b->data);
    b->data = nullptr;
    b->len  = 0u;
    b->cap  = 0u;
}

static void summa_log__buf_reserve(SummaLogStrBuf* b, size_t extra) {
    if (b->oom)
        return;
    if (b->len + extra + 1u <= b->cap)
        return;
    size_t ncap = b->cap * 2u;
    while (ncap < b->len + extra + 1u)
        ncap *= 2u;
    if (b->data == b->inline_buf) {
        char* p = malloc(ncap);
        if (!p) {
            b->oom = true;
            return;
        }
        memcpy(p, b->inline_buf, b->len + 1u);
        b->data = p;
    } else {
        char* p = realloc(b->data, ncap);
        if (!p) {
            b->oom = true;
            return;
        }
        b->data = p;
    }
    b->cap = ncap;
}

static void summa_log__buf_append_n(SummaLogStrBuf* b, const char* s, size_t n) {
    if (!s || n == 0u || b->oom)
        return;
    summa_log__buf_reserve(b, n);
    if (b->oom)
        return;
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
}

static void summa_log__buf_append(SummaLogStrBuf* b, const char* s) {
    if (s)
        summa_log__buf_append_n(b, s, strlen(s));
}

static void summa_log__buf_putc(SummaLogStrBuf* b, char c) {
    summa_log__buf_reserve(b, 1u);
    if (b->oom)
        return;
    b->data[b->len++] = c;
    b->data[b->len]   = '\0';
}

/* ── Small String & Level Helpers ─────────────────────────────────────────── */

static char* summa_log__strdup_n(const char* s, size_t n) {
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (n > 0u && s)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static bool summa_log__eq_ci(const char* a, const char* b) {
    if (!a || !b)
        return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static const char* summa_log__level_lower(SummaLogLevel lvl) {
    switch (lvl) {
    case SUMMA_LOG_TRACE:
        return "trace";
    case SUMMA_LOG_DEBUG:
        return "debug";
    case SUMMA_LOG_INFO:
        return "info";
    case SUMMA_LOG_WARN:
        return "warn";
    case SUMMA_LOG_ERROR:
        return "error";
    case SUMMA_LOG_FATAL:
        return "fatal";
    case SUMMA_LOG_OFF:
        return "off";
    default:
        return "unknown";
    }
}

static const char* summa_log__level_ansi(SummaLogLevel lvl) {
    switch (lvl) {
    case SUMMA_LOG_TRACE:
        return "\x1b[90mTRACE\x1b[0m";
    case SUMMA_LOG_DEBUG:
        return "\x1b[36mDEBUG\x1b[0m";
    case SUMMA_LOG_INFO:
        return "\x1b[32mINFO\x1b[0m";
    case SUMMA_LOG_WARN:
        return "\x1b[33mWARN\x1b[0m";
    case SUMMA_LOG_ERROR:
        return "\x1b[31mERROR\x1b[0m";
    case SUMMA_LOG_FATAL:
        return "\x1b[1;35mFATAL\x1b[0m";
    default:
        return "UNKNOWN";
    }
}

const char* summa_log_level_name(SummaLogLevel lvl) {
    switch (lvl) {
    case SUMMA_LOG_TRACE:
        return "TRACE";
    case SUMMA_LOG_DEBUG:
        return "DEBUG";
    case SUMMA_LOG_INFO:
        return "INFO";
    case SUMMA_LOG_WARN:
        return "WARN";
    case SUMMA_LOG_ERROR:
        return "ERROR";
    case SUMMA_LOG_FATAL:
        return "FATAL";
    case SUMMA_LOG_OFF:
        return "OFF";
    default:
        return "UNKNOWN";
    }
}

bool summa_log_level_parse(const char* name, SummaLogLevel* out) {
    if (!name || !out)
        return false;
    static const struct {
        const char*   str;
        SummaLogLevel lvl;
    } MAP[] = {
        {"trace", SUMMA_LOG_TRACE},
        {"debug", SUMMA_LOG_DEBUG},
        {"info", SUMMA_LOG_INFO},
        {"warn", SUMMA_LOG_WARN},
        {"warning", SUMMA_LOG_WARN},
        {"error", SUMMA_LOG_ERROR},
        {"fatal", SUMMA_LOG_FATAL},
        {"off", SUMMA_LOG_OFF},
    };
    for (size_t i = 0u; i < sizeof(MAP) / sizeof(MAP[0]); ++i) {
        if (summa_log__eq_ci(name, MAP[i].str)) {
            *out = MAP[i].lvl;
            return true;
        }
    }
    return false;
}

/* ── Field Constructors ───────────────────────────────────────────────────── */

SummaLogField summa_log_field_str(const char* key, const char* val) {
    return (SummaLogField){
        .key  = key,
        .kind = val ? SUMMA_LOG_FIELD_STR : SUMMA_LOG_FIELD_NULL,
        .as   = {.str = {.data = val, .len = val ? strlen(val) : 0u}},
    };
}

SummaLogField summa_log_field_str_n(const char* key, const char* val, size_t len) {
    return (SummaLogField){
        .key  = key,
        .kind = val ? SUMMA_LOG_FIELD_STR : SUMMA_LOG_FIELD_NULL,
        .as   = {.str = {.data = val, .len = val ? len : 0u}},
    };
}

SummaLogField summa_log_field_i64(const char* key, int64_t val) {
    return (SummaLogField){.key = key, .kind = SUMMA_LOG_FIELD_I64, .as = {.i64 = val}};
}

SummaLogField summa_log_field_u64(const char* key, uint64_t val) {
    return (SummaLogField){.key = key, .kind = SUMMA_LOG_FIELD_U64, .as = {.u64 = val}};
}

SummaLogField summa_log_field_f64(const char* key, double val) {
    return (SummaLogField){.key = key, .kind = SUMMA_LOG_FIELD_F64, .as = {.f64 = val}};
}

SummaLogField summa_log_field_bool(const char* key, bool val) {
    return (SummaLogField){.key = key, .kind = SUMMA_LOG_FIELD_BOOL, .as = {.b = val}};
}

SummaLogField summa_log_field_null(const char* key) {
    return (SummaLogField){.key = key, .kind = SUMMA_LOG_FIELD_NULL};
}

/* ── Record Formatting (Text & RFC 8259 JSON) ─────────────────────────────── */

static void summa_log__append_json_str(SummaLogStrBuf* b, const char* s, size_t len) {
    summa_log__buf_putc(b, '"');
    if (s) {
        for (size_t i = 0u; i < len; ++i) {
            unsigned char c = (unsigned char)s[i];
            switch (c) {
            case '"':
                summa_log__buf_append_n(b, "\\\"", 2u);
                break;
            case '\\':
                summa_log__buf_append_n(b, "\\\\", 2u);
                break;
            case '\b':
                summa_log__buf_append_n(b, "\\b", 2u);
                break;
            case '\f':
                summa_log__buf_append_n(b, "\\f", 2u);
                break;
            case '\n':
                summa_log__buf_append_n(b, "\\n", 2u);
                break;
            case '\r':
                summa_log__buf_append_n(b, "\\r", 2u);
                break;
            case '\t':
                summa_log__buf_append_n(b, "\\t", 2u);
                break;
            default:
                if (c < 0x20u) {
                    char esc[8];
                    snprintf(esc, sizeof(esc), "\\u%04x", (unsigned)c);
                    summa_log__buf_append_n(b, esc, 6u);
                } else {
                    summa_log__buf_putc(b, (char)c);
                }
                break;
            }
        }
    }
    summa_log__buf_putc(b, '"');
}

static void summa_log__append_json_field_val(SummaLogStrBuf* b, const SummaLogField* f) {
    char num[64];
    switch (f->kind) {
    case SUMMA_LOG_FIELD_STR:
        summa_log__append_json_str(b, f->as.str.data ? f->as.str.data : "", f->as.str.len);
        break;
    case SUMMA_LOG_FIELD_I64: {
        int n = snprintf(num, sizeof(num), "%lld", (long long)f->as.i64);
        if (n > 0)
            summa_log__buf_append_n(b, num, (size_t)n);
        break;
    }
    case SUMMA_LOG_FIELD_U64: {
        int n = snprintf(num, sizeof(num), "%llu", (unsigned long long)f->as.u64);
        if (n > 0)
            summa_log__buf_append_n(b, num, (size_t)n);
        break;
    }
    case SUMMA_LOG_FIELD_F64:
        if (!isfinite(f->as.f64)) {
            summa_log__buf_append_n(b, "null", 4u);
        } else {
            int n = snprintf(num, sizeof(num), "%.15g", f->as.f64);
            if (n > 0)
                summa_log__buf_append_n(b, num, (size_t)n);
        }
        break;
    case SUMMA_LOG_FIELD_BOOL:
        summa_log__buf_append(b, f->as.b ? "true" : "false");
        break;
    case SUMMA_LOG_FIELD_NULL:
    default:
        summa_log__buf_append_n(b, "null", 4u);
        break;
    }
}

static void summa_log__format_json(const SummaLogger*    logger,
                                   const SummaLogCore*   core,
                                   const SummaLogRecord* rec,
                                   SummaLogStrBuf*       out) {
    char ts_buf[SUMMA_TIME_RFC3339_BUF_SIZE];
    (void)summa_time_format_rfc3339(rec->ts, 0, 3u, ts_buf, sizeof(ts_buf));

    summa_log__buf_append_n(out, "{\"ts\":", 6u);
    summa_log__append_json_str(out, ts_buf, strlen(ts_buf));
    summa_log__buf_append_n(out, ",\"level\":", 9u);
    const char* lv = summa_log__level_lower(rec->level);
    summa_log__append_json_str(out, lv, strlen(lv));

    if (rec->logger_name && *rec->logger_name) {
        summa_log__buf_append_n(out, ",\"logger\":", 10u);
        summa_log__append_json_str(out, rec->logger_name, strlen(rec->logger_name));
    }

    if (core->include_source && rec->file && *rec->file) {
        summa_log__buf_append_n(out, ",\"src\":", 7u);
        summa_log__buf_putc(out, '"');
        /* Write JSON-escaped path + :line */
        size_t flen = strlen(rec->file);
        for (size_t i = 0u; i < flen; ++i) {
            unsigned char c = (unsigned char)rec->file[i];
            if (c == '"' || c == '\\')
                summa_log__buf_putc(out, '\\');
            if (c >= 0x20u)
                summa_log__buf_putc(out, (char)c);
        }
        char lbuf[24];
        int  ln = snprintf(lbuf, sizeof(lbuf), ":%d\"", rec->line);
        if (ln > 0)
            summa_log__buf_append_n(out, lbuf, (size_t)ln);
    }

    summa_log__buf_append_n(out, ",\"msg\":", 7u);
    summa_log__append_json_str(out, rec->msg ? rec->msg : "", rec->msg ? strlen(rec->msg) : 0u);

    for (size_t i = 0u; i < logger->bound_count; ++i) {
        const SummaLogOwnedField* bf = &logger->bound[i];
        if (!bf->key)
            continue;
        SummaLogField f = {.key = bf->key, .kind = bf->kind};
        switch (bf->kind) {
        case SUMMA_LOG_FIELD_STR:
            f.as.str.data = bf->str_data;
            f.as.str.len  = bf->str_len;
            break;
        case SUMMA_LOG_FIELD_I64:
            f.as.i64 = bf->i64;
            break;
        case SUMMA_LOG_FIELD_U64:
            f.as.u64 = bf->u64;
            break;
        case SUMMA_LOG_FIELD_F64:
            f.as.f64 = bf->f64;
            break;
        case SUMMA_LOG_FIELD_BOOL:
            f.as.b = bf->b;
            break;
        default:
            break;
        }
        summa_log__buf_putc(out, ',');
        summa_log__append_json_str(out, f.key, strlen(f.key));
        summa_log__buf_putc(out, ':');
        summa_log__append_json_field_val(out, &f);
    }

    for (size_t i = 0u; i < rec->field_count; ++i) {
        const SummaLogField* f = &rec->fields[i];
        if (!f->key)
            continue;
        summa_log__buf_putc(out, ',');
        summa_log__append_json_str(out, f->key, strlen(f->key));
        summa_log__buf_putc(out, ':');
        summa_log__append_json_field_val(out, f);
    }

    summa_log__buf_append_n(out, "}\n", 2u);
}

static bool summa_log__text_needs_quote(const char* s, size_t len) {
    if (!s || len == 0u)
        return true;
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c <= 0x20u || c >= 0x7fu || c == '=' || c == '"' || c == '\\')
            return true;
    }
    return false;
}

static void summa_log__append_text_field(SummaLogStrBuf* b, const SummaLogField* f) {
    if (!f->key || !*f->key)
        return;
    summa_log__buf_putc(b, ' ');
    summa_log__buf_append(b, f->key);
    summa_log__buf_putc(b, '=');

    char num[64];
    switch (f->kind) {
    case SUMMA_LOG_FIELD_STR:
        if (summa_log__text_needs_quote(f->as.str.data, f->as.str.len)) {
            summa_log__append_json_str(b, f->as.str.data ? f->as.str.data : "", f->as.str.len);
        } else {
            summa_log__buf_append_n(b, f->as.str.data, f->as.str.len);
        }
        break;
    case SUMMA_LOG_FIELD_I64: {
        int n = snprintf(num, sizeof(num), "%lld", (long long)f->as.i64);
        if (n > 0)
            summa_log__buf_append_n(b, num, (size_t)n);
        break;
    }
    case SUMMA_LOG_FIELD_U64: {
        int n = snprintf(num, sizeof(num), "%llu", (unsigned long long)f->as.u64);
        if (n > 0)
            summa_log__buf_append_n(b, num, (size_t)n);
        break;
    }
    case SUMMA_LOG_FIELD_F64: {
        int n = snprintf(num, sizeof(num), "%.15g", f->as.f64);
        if (n > 0)
            summa_log__buf_append_n(b, num, (size_t)n);
        break;
    }
    case SUMMA_LOG_FIELD_BOOL:
        summa_log__buf_append(b, f->as.b ? "true" : "false");
        break;
    case SUMMA_LOG_FIELD_NULL:
    default:
        summa_log__buf_append_n(b, "null", 4u);
        break;
    }
}

static void summa_log__format_text(
    const SummaLogger* logger, const SummaLogCore* core, const SummaLogRecord* rec, bool color, SummaLogStrBuf* out) {
    char ts_buf[SUMMA_TIME_RFC3339_BUF_SIZE];
    (void)summa_time_format_rfc3339(rec->ts, 0, 3u, ts_buf, sizeof(ts_buf));

    summa_log__buf_append(out, ts_buf);
    summa_log__buf_putc(out, ' ');
    summa_log__buf_append(out, color ? summa_log__level_ansi(rec->level) : summa_log_level_name(rec->level));

    if (rec->logger_name && *rec->logger_name) {
        summa_log__buf_append_n(out, " [", 2u);
        summa_log__buf_append(out, rec->logger_name);
        summa_log__buf_putc(out, ']');
    }

    if (core->include_source && rec->file && *rec->file) {
        summa_log__buf_append_n(out, " (", 2u);
        summa_log__buf_append(out, rec->file);
        char lbuf[24];
        int  ln = snprintf(lbuf, sizeof(lbuf), ":%d)", rec->line);
        if (ln > 0)
            summa_log__buf_append_n(out, lbuf, (size_t)ln);
    }

    if (rec->msg && *rec->msg) {
        summa_log__buf_putc(out, ' ');
        summa_log__buf_append(out, rec->msg);
    }

    for (size_t i = 0u; i < logger->bound_count; ++i) {
        const SummaLogOwnedField* bf = &logger->bound[i];
        if (!bf->key)
            continue;
        SummaLogField f = {.key = bf->key, .kind = bf->kind};
        switch (bf->kind) {
        case SUMMA_LOG_FIELD_STR:
            f.as.str.data = bf->str_data;
            f.as.str.len  = bf->str_len;
            break;
        case SUMMA_LOG_FIELD_I64:
            f.as.i64 = bf->i64;
            break;
        case SUMMA_LOG_FIELD_U64:
            f.as.u64 = bf->u64;
            break;
        case SUMMA_LOG_FIELD_F64:
            f.as.f64 = bf->f64;
            break;
        case SUMMA_LOG_FIELD_BOOL:
            f.as.b = bf->b;
            break;
        default:
            break;
        }
        summa_log__append_text_field(out, &f);
    }

    for (size_t i = 0u; i < rec->field_count; ++i)
        summa_log__append_text_field(out, &rec->fields[i]);

    summa_log__buf_putc(out, '\n');
}

/* ── Ring Sink Implementation ─────────────────────────────────────────────── */

SummaLogRing* summa_log_ring_create(size_t capacity) {
    if (capacity == 0u)
        return nullptr;
    SummaLogRing* r = calloc(1u, sizeof(*r));
    if (!r)
        return nullptr;
    r->lines = calloc(capacity, sizeof(*r->lines));
    r->lens  = calloc(capacity, sizeof(*r->lens));
    if (!r->lines || !r->lens || pthread_mutex_init(&r->mu, nullptr) != 0) {
        free(r->lines);
        free(r->lens);
        free(r);
        return nullptr;
    }
    r->mu_init = true;
    r->cap     = capacity;
    return r;
}

void summa_log_ring_clear(SummaLogRing* ring) {
    if (!ring)
        return;
    pthread_mutex_lock(&ring->mu);
    for (size_t i = 0u; i < ring->cap; ++i) {
        free(ring->lines[i]);
        ring->lines[i] = nullptr;
        ring->lens[i]  = 0u;
    }
    ring->head  = 0u;
    ring->count = 0u;
    pthread_mutex_unlock(&ring->mu);
}

void summa_log_ring_destroy(SummaLogRing* ring) {
    if (!ring)
        return;
    if (ring->mu_init)
        pthread_mutex_destroy(&ring->mu);
    for (size_t i = 0u; i < ring->cap; ++i)
        free(ring->lines[i]);
    free(ring->lines);
    free(ring->lens);
    free(ring);
}

size_t summa_log_ring_count(SummaLogRing* ring) {
    if (!ring)
        return 0u;
    pthread_mutex_lock(&ring->mu);
    size_t c = ring->count;
    pthread_mutex_unlock(&ring->mu);
    return c;
}

bool summa_log_ring_get(SummaLogRing* ring, size_t index, char** out_line, size_t* out_len) {
    if (out_line)
        *out_line = nullptr;
    if (out_len)
        *out_len = 0u;
    if (!ring || !out_line)
        return false;

    pthread_mutex_lock(&ring->mu);
    if (index >= ring->count) {
        pthread_mutex_unlock(&ring->mu);
        return false;
    }
    size_t slot = (ring->head + index) % ring->cap;
    size_t len  = ring->lens[slot];
    char*  copy = summa_log__strdup_n(ring->lines[slot], len);
    pthread_mutex_unlock(&ring->mu);
    if (!copy)
        return false;
    *out_line = copy;
    if (out_len)
        *out_len = len;
    return true;
}

static bool summa_log__ring_push(SummaLogRing* ring, const char* line, size_t len) {
    if (!ring || !line)
        return false;
    char* copy = summa_log__strdup_n(line, len);
    if (!copy)
        return false;

    pthread_mutex_lock(&ring->mu);
    size_t dst;
    if (ring->count < ring->cap) {
        dst = (ring->head + ring->count) % ring->cap;
        ring->count++;
    } else {
        dst = ring->head;
        free(ring->lines[dst]);
        ring->head = (ring->head + 1u) % ring->cap;
    }
    ring->lines[dst] = copy;
    ring->lens[dst]  = len;
    pthread_mutex_unlock(&ring->mu);
    return true;
}

/* ── File Rotation & Core Destruction ─────────────────────────────────────── */

static bool summa_log__rotate_file(SummaLogCore* core, SummaLogSink* s) {
    if (s->fp) {
        (void)fflush(s->fp);
        (void)fclose(s->fp);
        s->fp = nullptr;
    }

    size_t plen = strlen(s->file_path);
    char*  src  = malloc(plen + 32u);
    char*  dst  = malloc(plen + 32u);
    if (!src || !dst) {
        free(src);
        free(dst);
        s->fp = fopen(s->file_path, "ab");
        return false;
    }

    if (s->max_backups > 0u) {
        for (uint32_t i = s->max_backups; i >= 2u; --i) {
            snprintf(src, plen + 32u, "%s.%u", s->file_path, (unsigned)(i - 1u));
            snprintf(dst, plen + 32u, "%s.%u", s->file_path, (unsigned)i);
            (void)rename(src, dst);
        }
        snprintf(dst, plen + 32u, "%s.1", s->file_path);
        (void)rename(s->file_path, dst);
        s->fp = fopen(s->file_path, "ab");
    } else {
        s->fp = fopen(s->file_path, "wb");
    }

    free(src);
    free(dst);
    s->current_bytes = 0u;
    atomic_fetch_add_explicit(&core->rotations, 1u, memory_order_relaxed);
    return s->fp != nullptr;
}

static void summa_log__core_release(SummaLogCore* core) {
    if (!core)
        return;
    if (atomic_fetch_sub_explicit(&core->refcount, 1u, memory_order_acq_rel) != 1u)
        return;

    for (size_t i = 0u; i < core->sink_count; ++i) {
        SummaLogSink* s = &core->sinks[i];
        if ((s->kind == SUMMA_LOG_SINK_STREAM && s->close_on_destroy && s->fp) ||
            (s->kind == SUMMA_LOG_SINK_ROTATING && s->fp)) {
            (void)fflush(s->fp);
            (void)fclose(s->fp);
            s->fp = nullptr;
        }
        free(s->file_path);
        if (s->kind == SUMMA_LOG_SINK_RING && s->own_ring && s->ring)
            summa_log_ring_destroy(s->ring);
    }
    if (core->mu_init)
        pthread_mutex_destroy(&core->mu);
    free(core);
}

/* ── Logger Creation, Child Scopes & Sink Registration ────────────────────── */

SummaLogConfig summa_log_config_default(const char* name) {
    return (SummaLogConfig){
        .name           = name,
        .min_level      = SUMMA_LOG_INFO,
        .include_source = false,
        .now_fn         = nullptr,
        .now_ctx        = nullptr,
    };
}

SummaLogger* summa_log_create(const SummaLogConfig* cfg) {
    SummaLogConfig eff = cfg ? *cfg : summa_log_config_default(nullptr);

    SummaLogCore* core = calloc(1u, sizeof(*core));
    if (!core)
        return nullptr;
    atomic_init(&core->refcount, 1u);
    core->include_source = eff.include_source;
    core->now_fn         = eff.now_fn;
    core->now_ctx        = eff.now_ctx;
    if (pthread_mutex_init(&core->mu, nullptr) != 0) {
        free(core);
        return nullptr;
    }
    core->mu_init = true;

    SummaLogger* logger = calloc(1u, sizeof(*logger));
    if (!logger) {
        summa_log__core_release(core);
        return nullptr;
    }
    logger->core = core;
    atomic_init(&logger->min_level, (int)eff.min_level);
    if (eff.name && *eff.name) {
        logger->name = summa_log__strdup_n(eff.name, strlen(eff.name));
        if (!logger->name) {
            summa_log_destroy(logger);
            return nullptr;
        }
    }
    return logger;
}

static bool summa_log__copy_owned_field(SummaLogOwnedField* dst, const SummaLogField* src) {
    memset(dst, 0, sizeof(*dst));
    if (src->key) {
        dst->key = summa_log__strdup_n(src->key, strlen(src->key));
        if (!dst->key)
            return false;
    }
    dst->kind = src->kind;
    switch (src->kind) {
    case SUMMA_LOG_FIELD_STR:
        if (src->as.str.data) {
            dst->str_data = summa_log__strdup_n(src->as.str.data, src->as.str.len);
            if (!dst->str_data) {
                free(dst->key);
                dst->key = nullptr;
                return false;
            }
            dst->str_len = src->as.str.len;
        } else {
            dst->kind = SUMMA_LOG_FIELD_NULL;
        }
        break;
    case SUMMA_LOG_FIELD_I64:
        dst->i64 = src->as.i64;
        break;
    case SUMMA_LOG_FIELD_U64:
        dst->u64 = src->as.u64;
        break;
    case SUMMA_LOG_FIELD_F64:
        dst->f64 = src->as.f64;
        break;
    case SUMMA_LOG_FIELD_BOOL:
        dst->b = src->as.b;
        break;
    default:
        break;
    }
    return true;
}

static void summa_log__free_owned_fields(SummaLogOwnedField* arr, size_t count) {
    if (!arr)
        return;
    for (size_t i = 0u; i < count; ++i) {
        free(arr[i].key);
        free(arr[i].str_data);
    }
    free(arr);
}

SummaLogger*
summa_log_child(SummaLogger* parent, const char* sub_name_or_null, const SummaLogField* fields, size_t field_count) {
    if (!parent || !parent->core || (field_count > 0u && !fields))
        return nullptr;

    SummaLogger* child = calloc(1u, sizeof(*child));
    if (!child)
        return nullptr;

    atomic_fetch_add_explicit(&parent->core->refcount, 1u, memory_order_relaxed);
    child->core = parent->core;
    atomic_init(&child->min_level, atomic_load_explicit(&parent->min_level, memory_order_relaxed));

    if (parent->name && sub_name_or_null && *sub_name_or_null) {
        size_t nl   = strlen(parent->name) + 1u + strlen(sub_name_or_null);
        child->name = malloc(nl + 1u);
        if (!child->name) {
            summa_log_destroy(child);
            return nullptr;
        }
        snprintf(child->name, nl + 1u, "%s.%s", parent->name, sub_name_or_null);
    } else if (sub_name_or_null && *sub_name_or_null) {
        child->name = summa_log__strdup_n(sub_name_or_null, strlen(sub_name_or_null));
        if (!child->name) {
            summa_log_destroy(child);
            return nullptr;
        }
    } else if (parent->name) {
        child->name = summa_log__strdup_n(parent->name, strlen(parent->name));
        if (!child->name) {
            summa_log_destroy(child);
            return nullptr;
        }
    }

    size_t total = parent->bound_count + field_count;
    if (total > 0u) {
        child->bound = calloc(total, sizeof(*child->bound));
        if (!child->bound) {
            summa_log_destroy(child);
            return nullptr;
        }
        size_t used = 0u;
        for (size_t i = 0u; i < parent->bound_count; ++i) {
            const SummaLogOwnedField* pf = &parent->bound[i];
            SummaLogField             sf = {.key = pf->key, .kind = pf->kind};
            if (pf->kind == SUMMA_LOG_FIELD_STR) {
                sf.as.str.data = pf->str_data;
                sf.as.str.len  = pf->str_len;
            } else if (pf->kind == SUMMA_LOG_FIELD_I64) {
                sf.as.i64 = pf->i64;
            } else if (pf->kind == SUMMA_LOG_FIELD_U64) {
                sf.as.u64 = pf->u64;
            } else if (pf->kind == SUMMA_LOG_FIELD_F64) {
                sf.as.f64 = pf->f64;
            } else if (pf->kind == SUMMA_LOG_FIELD_BOOL) {
                sf.as.b = pf->b;
            }
            if (!summa_log__copy_owned_field(&child->bound[used], &sf)) {
                child->bound_count = used;
                summa_log_destroy(child);
                return nullptr;
            }
            used++;
        }
        for (size_t i = 0u; i < field_count; ++i) {
            if (!fields[i].key)
                continue;
            if (!summa_log__copy_owned_field(&child->bound[used], &fields[i])) {
                child->bound_count = used;
                summa_log_destroy(child);
                return nullptr;
            }
            used++;
        }
        child->bound_count = used;
    }

    return child;
}

void summa_log_destroy(SummaLogger* logger) {
    if (!logger)
        return;
    free(logger->name);
    summa_log__free_owned_fields(logger->bound, logger->bound_count);
    summa_log__core_release(logger->core);
    free(logger);
}

void summa_log_set_level(SummaLogger* logger, SummaLogLevel min_level) {
    if (logger)
        atomic_store_explicit(&logger->min_level, (int)min_level, memory_order_relaxed);
}

SummaLogLevel summa_log_get_level(const SummaLogger* logger) {
    if (!logger)
        return SUMMA_LOG_OFF;
    return (SummaLogLevel)atomic_load_explicit(&logger->min_level, memory_order_relaxed);
}

bool summa_log_add_stream_sink(
    SummaLogger* logger, FILE* fp, SummaLogLevel min_level, SummaLogFormat fmt, bool close_on_destroy) {
    if (!logger || !logger->core || !fp)
        return false;
    SummaLogCore* c = logger->core;
    pthread_mutex_lock(&c->mu);
    if (c->sink_count >= SUMMA_LOG_MAX_SINKS) {
        pthread_mutex_unlock(&c->mu);
        return false;
    }
    c->sinks[c->sink_count++] = (SummaLogSink){
        .kind             = SUMMA_LOG_SINK_STREAM,
        .min_level        = min_level,
        .fmt              = fmt,
        .fp               = fp,
        .close_on_destroy = close_on_destroy,
    };
    pthread_mutex_unlock(&c->mu);
    return true;
}

bool summa_log_add_rotating_file_sink(SummaLogger*   logger,
                                      const char*    path,
                                      size_t         max_bytes,
                                      uint32_t       max_backups,
                                      SummaLogLevel  min_level,
                                      SummaLogFormat fmt) {
    if (!logger || !logger->core || !path || !*path || max_bytes == 0u)
        return false;

    FILE* fp = fopen(path, "ab");
    if (!fp)
        return false;
    size_t existing = 0u;
    if (fseeko(fp, 0, SEEK_END) == 0) {
        off_t sz = ftello(fp);
        if (sz > 0)
            existing = (size_t)sz;
    }

    char* dup = summa_log__strdup_n(path, strlen(path));
    if (!dup) {
        (void)fclose(fp);
        return false;
    }

    SummaLogCore* c = logger->core;
    pthread_mutex_lock(&c->mu);
    if (c->sink_count >= SUMMA_LOG_MAX_SINKS) {
        pthread_mutex_unlock(&c->mu);
        (void)fclose(fp);
        free(dup);
        return false;
    }
    c->sinks[c->sink_count++] = (SummaLogSink){
        .kind          = SUMMA_LOG_SINK_ROTATING,
        .min_level     = min_level,
        .fmt           = fmt,
        .fp            = fp,
        .file_path     = dup,
        .max_bytes     = max_bytes,
        .max_backups   = max_backups,
        .current_bytes = existing,
    };
    pthread_mutex_unlock(&c->mu);
    return true;
}

bool summa_log_add_ring_sink(
    SummaLogger* logger, SummaLogRing* ring, SummaLogLevel min_level, SummaLogFormat fmt, bool take_ownership) {
    if (!logger || !logger->core || !ring)
        return false;
    SummaLogCore* c = logger->core;
    pthread_mutex_lock(&c->mu);
    if (c->sink_count >= SUMMA_LOG_MAX_SINKS) {
        pthread_mutex_unlock(&c->mu);
        return false;
    }
    c->sinks[c->sink_count++] = (SummaLogSink){
        .kind      = SUMMA_LOG_SINK_RING,
        .min_level = min_level,
        .fmt       = fmt,
        .ring      = ring,
        .own_ring  = take_ownership,
    };
    pthread_mutex_unlock(&c->mu);
    return true;
}

bool summa_log_add_callback_sink(
    SummaLogger* logger, SummaLogSinkFn cb, void* ctx, SummaLogLevel min_level, SummaLogFormat fmt) {
    if (!logger || !logger->core || !cb)
        return false;
    SummaLogCore* c = logger->core;
    pthread_mutex_lock(&c->mu);
    if (c->sink_count >= SUMMA_LOG_MAX_SINKS) {
        pthread_mutex_unlock(&c->mu);
        return false;
    }
    c->sinks[c->sink_count++] = (SummaLogSink){
        .kind      = SUMMA_LOG_SINK_CALLBACK,
        .min_level = min_level,
        .fmt       = fmt,
        .cb        = cb,
        .cb_ctx    = ctx,
    };
    pthread_mutex_unlock(&c->mu);
    return true;
}

/* ── Log Emission, Flushing & Stats ───────────────────────────────────────── */

void summa_log_emit_loc(SummaLogger*         logger,
                        SummaLogLevel        lvl,
                        const char*          file,
                        int                  line,
                        const char*          msg,
                        const SummaLogField* fields,
                        size_t               field_count) {
    if (!logger || !logger->core)
        return;
    SummaLogCore* core = logger->core;
    if ((int)lvl < atomic_load_explicit(&logger->min_level, memory_order_relaxed)) {
        atomic_fetch_add_explicit(&core->dropped, 1u, memory_order_relaxed);
        return;
    }

    SummaInstant   ts  = core->now_fn ? core->now_fn(core->now_ctx) : summa_time_now_utc();
    SummaLogRecord rec = {
        .ts          = ts,
        .level       = lvl,
        .logger_name = logger->name,
        .file        = file,
        .line        = line,
        .msg         = msg,
        .fields      = fields,
        .field_count = field_count,
    };

    SummaLogStrBuf fmt_bufs[3];
    bool           fmt_ready[3] = {false, false, false};

    pthread_mutex_lock(&core->mu);
    for (size_t i = 0u; i < core->sink_count; ++i) {
        SummaLogSink* s = &core->sinks[i];
        if ((int)lvl < (int)s->min_level)
            continue;

        unsigned fidx = (unsigned)s->fmt;
        if (fidx > 2u)
            fidx = 0u;
        if (!fmt_ready[fidx]) {
            summa_log__buf_init(&fmt_bufs[fidx]);
            if (fidx == (unsigned)SUMMA_LOG_FMT_JSON) {
                summa_log__format_json(logger, core, &rec, &fmt_bufs[fidx]);
            } else {
                summa_log__format_text(
                    logger, core, &rec, fidx == (unsigned)SUMMA_LOG_FMT_TEXT_COLOR, &fmt_bufs[fidx]);
            }
            fmt_ready[fidx] = true;
        }
        if (fmt_bufs[fidx].oom) {
            atomic_fetch_add_explicit(&core->sink_errors, 1u, memory_order_relaxed);
            continue;
        }

        const char* data = fmt_bufs[fidx].data;
        size_t      dlen = fmt_bufs[fidx].len;

        switch (s->kind) {
        case SUMMA_LOG_SINK_STREAM:
            if (!s->fp || fwrite(data, 1u, dlen, s->fp) != dlen) {
                atomic_fetch_add_explicit(&core->sink_errors, 1u, memory_order_relaxed);
            } else if (lvl >= SUMMA_LOG_ERROR) {
                (void)fflush(s->fp);
            }
            break;

        case SUMMA_LOG_SINK_ROTATING:
            if (s->current_bytes > 0u && s->current_bytes + dlen > s->max_bytes)
                (void)summa_log__rotate_file(core, s);
            if (!s->fp || fwrite(data, 1u, dlen, s->fp) != dlen) {
                atomic_fetch_add_explicit(&core->sink_errors, 1u, memory_order_relaxed);
            } else {
                s->current_bytes += dlen;
                if (lvl >= SUMMA_LOG_ERROR)
                    (void)fflush(s->fp);
            }
            break;

        case SUMMA_LOG_SINK_RING:
            if (!summa_log__ring_push(s->ring, data, dlen))
                atomic_fetch_add_explicit(&core->sink_errors, 1u, memory_order_relaxed);
            break;

        case SUMMA_LOG_SINK_CALLBACK:
            s->cb(&rec, data, dlen, s->cb_ctx);
            break;
        }
    }
    atomic_fetch_add_explicit(&core->emitted, 1u, memory_order_relaxed);
    pthread_mutex_unlock(&core->mu);

    for (unsigned k = 0u; k < 3u; ++k) {
        if (fmt_ready[k])
            summa_log__buf_free(&fmt_bufs[k]);
    }
}

void summa_log_flush(SummaLogger* logger) {
    if (!logger || !logger->core)
        return;
    SummaLogCore* c = logger->core;
    pthread_mutex_lock(&c->mu);
    for (size_t i = 0u; i < c->sink_count; ++i) {
        SummaLogSink* s = &c->sinks[i];
        if ((s->kind == SUMMA_LOG_SINK_STREAM || s->kind == SUMMA_LOG_SINK_ROTATING) && s->fp) {
            if (fflush(s->fp) != 0)
                atomic_fetch_add_explicit(&c->sink_errors, 1u, memory_order_relaxed);
        }
    }
    pthread_mutex_unlock(&c->mu);
}

SummaLogStats summa_log_stats(const SummaLogger* logger) {
    if (!logger || !logger->core)
        return (SummaLogStats){0};
    const SummaLogCore* c = logger->core;
    return (SummaLogStats){
        .emitted     = atomic_load_explicit(&c->emitted, memory_order_relaxed),
        .dropped     = atomic_load_explicit(&c->dropped, memory_order_relaxed),
        .sink_errors = atomic_load_explicit(&c->sink_errors, memory_order_relaxed),
        .rotations   = atomic_load_explicit(&c->rotations, memory_order_relaxed),
    };
}

#endif /* SUMMA_LOG_IMPLEMENTATION_ONCE */
#endif /* SUMMA_LOG_IMPLEMENTATION */
