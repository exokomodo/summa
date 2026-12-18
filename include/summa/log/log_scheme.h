#ifndef SUMMA_LOG_SCHEME_H
#define SUMMA_LOG_SCHEME_H

/*
 * summa/log/log_scheme.h — (summa log) R7RS Scheme bindings for summa/log.
 *
 * Exposes:
 *   make-logger, logger-child, logger-close!, logger-set-level!, logger-level,
 *   log-emit!, log-trace!, log-debug!, log-info!, log-warn!, log-error!, log-fatal!,
 *   logger-ring-lines, logger-flush!, logger-stats
 *
 * Zero external dependencies. C23.
 * Define SUMMA_SCHEME_THREADSAFE, SUMMA_TIME_IMPLEMENTATION,
 * SUMMA_LOG_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_LOG_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#ifndef SUMMA_SCHEME_THREADSAFE
#define SUMMA_SCHEME_THREADSAFE
#endif

#include <stdbool.h>
#include <summa/log/log.h>
#include <summa/scheme/scheme.h>

/* Registers (summa log) procedures into `env`. */
bool summa_log_scheme_register(SummaSchemeEnvironment env);

/* Destroys and frees all active Scheme-managed loggers at shutdown. */
void summa_log_scheme_shutdown_all(void);

#endif /* SUMMA_LOG_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_LOG_SCHEME_IMPLEMENTATION
#ifndef SUMMA_LOG_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_LOG_SCHEME_IMPLEMENTATION_ONCE

#ifndef SUMMA_SCHEME_THREADSAFE
#error "SUMMA_LOG_SCHEME_IMPLEMENTATION requires SUMMA_SCHEME_THREADSAFE before including scheme.h"
#endif

#include <ctype.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUMMA_LOG_SCM_MAX_HANDLES 64u
#define SUMMA_LOG_SCM_MAX_FIELDS 64u

typedef struct {
    bool          used;
    bool          closing;
    uint32_t      gen;
    uint32_t      active;
    SummaLogger*  logger;
    SummaLogRing* ring; /* non-owning view of logger core's ring sink, if configured */
} SummaLogScmSlot;

static pthread_mutex_t    SUMMA_LOG_SCM_MU                               = PTHREAD_MUTEX_INITIALIZER;
static SummaLogScmSlot    SUMMA_LOG_SCM_SLOTS[SUMMA_LOG_SCM_MAX_HANDLES] = {0};
static _Thread_local char SUMMA_LOG_SCM_ERR[512];

static SummaSchemeError summa_log_scm__err(const char* fn, const char* msg) {
    if (msg && *msg) {
        snprintf(SUMMA_LOG_SCM_ERR, sizeof(SUMMA_LOG_SCM_ERR), "%.120s - %.360s", fn, msg);
    } else {
        snprintf(SUMMA_LOG_SCM_ERR, sizeof(SUMMA_LOG_SCM_ERR), "%.480s", fn);
    }
    return summa_make_error(SUMMA_LOG_SCM_ERR);
}

static int64_t summa_log_scm__make_handle(size_t idx, uint32_t gen) {
    return (int64_t)(((uint64_t)(gen & 0x7fffu) << 16u) | (uint64_t)(idx + 1u));
}

static bool summa_log_scm__alloc_slot(SummaLogger* logger, SummaLogRing* ring, int64_t* out_handle) {
    bool ok = false;
    pthread_mutex_lock(&SUMMA_LOG_SCM_MU);
    for (size_t i = 0u; i < SUMMA_LOG_SCM_MAX_HANDLES; ++i) {
        if (!SUMMA_LOG_SCM_SLOTS[i].used) {
            SUMMA_LOG_SCM_SLOTS[i].used    = true;
            SUMMA_LOG_SCM_SLOTS[i].closing = false;
            SUMMA_LOG_SCM_SLOTS[i].active  = 0u;
            SUMMA_LOG_SCM_SLOTS[i].gen     = (SUMMA_LOG_SCM_SLOTS[i].gen + 1u) & 0x7fffu;
            SUMMA_LOG_SCM_SLOTS[i].logger  = logger;
            SUMMA_LOG_SCM_SLOTS[i].ring    = ring;
            *out_handle                    = summa_log_scm__make_handle(i, SUMMA_LOG_SCM_SLOTS[i].gen);
            ok                             = true;
            break;
        }
    }
    pthread_mutex_unlock(&SUMMA_LOG_SCM_MU);
    return ok;
}

static bool summa_log_scm__acquire(const SummaSchemeValue* hv,
                                   SummaLogger**           out_logger,
                                   SummaLogRing**          out_ring,
                                   size_t*                 out_slot) {
    int64_t id = 0;
    if (!hv || hv->type != SummaSchemeIntegerType || !summa_scheme_number_to_i64(hv, &id) || id <= 0)
        return false;
    size_t   idx = (size_t)((uint64_t)id & 0xffffu);
    uint32_t gen = (uint32_t)(((uint64_t)id >> 16u) & 0x7fffu);
    if (idx == 0u || idx > SUMMA_LOG_SCM_MAX_HANDLES)
        return false;
    size_t slot_idx = idx - 1u;

    pthread_mutex_lock(&SUMMA_LOG_SCM_MU);
    SummaLogScmSlot* s = &SUMMA_LOG_SCM_SLOTS[slot_idx];
    if (!s->used || s->closing || !s->logger || s->gen != gen) {
        pthread_mutex_unlock(&SUMMA_LOG_SCM_MU);
        return false;
    }
    s->active++;
    *out_logger = s->logger;
    if (out_ring)
        *out_ring = s->ring;
    *out_slot = slot_idx;
    pthread_mutex_unlock(&SUMMA_LOG_SCM_MU);
    return true;
}

static void summa_log_scm__release(size_t slot_idx) {
    SummaLogger* to_destroy = nullptr;
    pthread_mutex_lock(&SUMMA_LOG_SCM_MU);
    SummaLogScmSlot* s = &SUMMA_LOG_SCM_SLOTS[slot_idx];
    if (s->active > 0u)
        s->active--;
    if (s->closing && s->active == 0u) {
        to_destroy = s->logger;
        s->logger  = nullptr;
        s->ring    = nullptr;
        s->used    = false;
        s->closing = false;
    }
    pthread_mutex_unlock(&SUMMA_LOG_SCM_MU);
    if (to_destroy)
        summa_log_destroy(to_destroy);
}

/* ── Argument Conversion Helpers ──────────────────────────────────────────── */

static bool summa_log_scm__eq_ci(const char* a, const char* b) {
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

static bool summa_log_scm__str_or_sym(const SummaSchemeValue* v, const char** out_s) {
    if (!v || !out_s)
        return false;
    if (v->type == SummaSchemeStringType && v->value.string.value) {
        *out_s = v->value.string.value->value ? v->value.string.value->value : "";
        return true;
    }
    if (v->type == SummaSchemeSymbolType && v->value.symbol.value) {
        *out_s = v->value.symbol.value->value;
        return true;
    }
    return false;
}

static const SummaSchemeValue* summa_log_scm__entry_val(const SummaSchemeValue* entry, SummaSchemeValue* storage) {
    if (!entry || entry->type != SummaSchemePairType || !entry->value.pair)
        return nullptr;
    const SummaSchemeValue* cdr = &entry->value.pair->cdr;
    if (cdr->type == SummaSchemePairType && cdr->value.pair && cdr->value.pair->cdr.type == SummaSchemeNullType) {
        *storage = cdr->value.pair->car;
        return storage;
    }
    *storage = *cdr;
    return storage;
}

static bool summa_log_scm__parse_level(const SummaSchemeValue* v, SummaLogLevel* out) {
    const char* s = nullptr;
    return summa_log_scm__str_or_sym(v, &s) && summa_log_level_parse(s, out);
}

static bool summa_log_scm__parse_format(const SummaSchemeValue* v, SummaLogFormat* out) {
    const char* s = nullptr;
    if (!summa_log_scm__str_or_sym(v, &s))
        return false;
    if (summa_log_scm__eq_ci(s, "text")) {
        *out = SUMMA_LOG_FMT_TEXT;
        return true;
    }
    if (summa_log_scm__eq_ci(s, "text-color") || summa_log_scm__eq_ci(s, "color")) {
        *out = SUMMA_LOG_FMT_TEXT_COLOR;
        return true;
    }
    if (summa_log_scm__eq_ci(s, "json")) {
        *out = SUMMA_LOG_FMT_JSON;
        return true;
    }
    return false;
}

static bool summa_log_scm__parse_fields(const SummaSchemeValue* alist,
                                        SummaLogField*          out_fields,
                                        size_t                  max_fields,
                                        size_t*                 out_count) {
    *out_count = 0u;
    if (!alist || alist->type == SummaSchemeNullType ||
        (alist->type == SummaSchemeBooleanType && !summa_scheme_truthy(alist))) {
        return true;
    }
    if (alist->type != SummaSchemePairType || !summa_scheme_is_proper_list(alist, nullptr))
        return false;

    SummaSchemeValue cur = *alist;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        if (*out_count >= max_fields)
            return false;
        const SummaSchemeValue* entry = &cur.value.pair->car;
        const char*             k     = nullptr;
        SummaSchemeValue        tmp   = {0};
        const SummaSchemeValue* v     = summa_log_scm__entry_val(entry, &tmp);
        if (!entry || entry->type != SummaSchemePairType || !summa_log_scm__str_or_sym(&entry->value.pair->car, &k) ||
            !v) {
            return false;
        }

        SummaLogField f = {0};
        switch (v->type) {
        case SummaSchemeStringType: {
            SummaString s = v->value.string.value;
            f             = summa_log_field_str_n(k, (s && s->value) ? s->value : "", s ? s->length : 0u);
            break;
        }
        case SummaSchemeSymbolType:
            if (strcmp(v->value.symbol.value->value, "null") == 0) {
                f = summa_log_field_null(k);
            } else {
                f = summa_log_field_str(k, v->value.symbol.value->value);
            }
            break;
        case SummaSchemeIntegerType: {
            int64_t iv = 0;
            (void)summa_scheme_number_to_i64(v, &iv);
            f = summa_log_field_i64(k, iv);
            break;
        }
        case SummaSchemeFloatingType:
        case SummaSchemeBigIntType:
        case SummaSchemeRationalType: {
            double dv = 0.0;
            if (!summa_scheme_number_to_double(v, &dv))
                return false;
            f = summa_log_field_f64(k, dv);
            break;
        }
        case SummaSchemeBooleanType:
            f = summa_log_field_bool(k, summa_scheme_truthy(v));
            break;
        default:
            return false;
        }
        out_fields[(*out_count)++] = f;
        cur                        = cur.value.pair->cdr;
    }
    return true;
}

/* ── Native Scheme Procedures ─────────────────────────────────────────────── */

static SummaSchemeError summa_log_scm_make([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || args->length > 1u)
        return summa_log_scm__err("make-logger", "expects ([opts-alist])");

    SummaLogConfig cfg         = summa_log_config_default(nullptr);
    SummaLogFormat fmt         = SUMMA_LOG_FMT_TEXT;
    const char*    file_path   = nullptr;
    int64_t        max_bytes   = 1048576;
    int64_t        max_backups = 3;
    int64_t        ring_cap    = 0;
    bool           console_set = false;
    bool           console_on  = true;

    if (args->length == 1u) {
        const SummaSchemeValue* opts = &args->value[0];
        if (opts->type != SummaSchemeNullType &&
            !(opts->type == SummaSchemeBooleanType && !summa_scheme_truthy(opts))) {
            if (opts->type != SummaSchemePairType || !summa_scheme_is_proper_list(opts, nullptr))
                return summa_log_scm__err("make-logger", "opts must be an alist");

            SummaSchemeValue cur = *opts;
            while (cur.type == SummaSchemePairType && cur.value.pair) {
                const SummaSchemeValue* entry = &cur.value.pair->car;
                const char*             k     = nullptr;
                SummaSchemeValue        tmp   = {0};
                const SummaSchemeValue* v     = summa_log_scm__entry_val(entry, &tmp);
                if (!entry || entry->type != SummaSchemePairType ||
                    !summa_log_scm__str_or_sym(&entry->value.pair->car, &k) || !v) {
                    return summa_log_scm__err("make-logger", "malformed option entry");
                }
                if (summa_log_scm__eq_ci(k, "name")) {
                    if (!summa_log_scm__str_or_sym(v, &cfg.name))
                        return summa_log_scm__err("make-logger", "name must be string or symbol");
                } else if (summa_log_scm__eq_ci(k, "level")) {
                    if (!summa_log_scm__parse_level(v, &cfg.min_level))
                        return summa_log_scm__err("make-logger", "invalid log level");
                } else if (summa_log_scm__eq_ci(k, "format")) {
                    if (!summa_log_scm__parse_format(v, &fmt))
                        return summa_log_scm__err("make-logger", "format must be 'text, 'text-color, or 'json");
                } else if (summa_log_scm__eq_ci(k, "file")) {
                    if (!summa_log_scm__str_or_sym(v, &file_path) || !*file_path)
                        return summa_log_scm__err("make-logger", "file must be non-empty string");
                } else if (summa_log_scm__eq_ci(k, "max-bytes")) {
                    if (!summa_scheme_number_to_i64(v, &max_bytes) || max_bytes <= 0)
                        return summa_log_scm__err("make-logger", "max-bytes must be positive integer");
                } else if (summa_log_scm__eq_ci(k, "max-backups")) {
                    if (!summa_scheme_number_to_i64(v, &max_backups) || max_backups < 0)
                        return summa_log_scm__err("make-logger", "max-backups must be non-negative integer");
                } else if (summa_log_scm__eq_ci(k, "ring-capacity")) {
                    if (!summa_scheme_number_to_i64(v, &ring_cap) || ring_cap < 0)
                        return summa_log_scm__err("make-logger", "ring-capacity must be non-negative integer");
                } else if (summa_log_scm__eq_ci(k, "include-source?") || summa_log_scm__eq_ci(k, "include-source")) {
                    cfg.include_source = summa_scheme_truthy(v);
                } else if (summa_log_scm__eq_ci(k, "console?") || summa_log_scm__eq_ci(k, "console")) {
                    console_set = true;
                    console_on  = summa_scheme_truthy(v);
                }
                cur = cur.value.pair->cdr;
            }
        }
    }

    if (!console_set && (file_path || ring_cap > 0))
        console_on = false;

    SummaLogger* logger = summa_log_create(&cfg);
    if (!logger)
        return summa_log_scm__err("make-logger", "out of memory");

    if (console_on && !summa_log_add_stream_sink(logger, stdout, SUMMA_LOG_TRACE, fmt, false)) {
        summa_log_destroy(logger);
        return summa_log_scm__err("make-logger", "failed attaching console sink");
    }

    if (file_path && !summa_log_add_rotating_file_sink(
                         logger, file_path, (size_t)max_bytes, (uint32_t)max_backups, SUMMA_LOG_TRACE, fmt)) {
        summa_log_destroy(logger);
        return summa_log_scm__err("make-logger", "failed opening log file");
    }

    SummaLogRing* ring = nullptr;
    if (ring_cap > 0) {
        ring = summa_log_ring_create((size_t)ring_cap);
        if (!ring || !summa_log_add_ring_sink(logger, ring, SUMMA_LOG_TRACE, fmt, true)) {
            if (ring)
                summa_log_ring_destroy(ring);
            summa_log_destroy(logger);
            return summa_log_scm__err("make-logger", "failed attaching ring sink");
        }
    }

    int64_t handle = 0;
    if (!summa_log_scm__alloc_slot(logger, ring, &handle)) {
        summa_log_destroy(logger);
        return summa_log_scm__err("make-logger", "maximum open Scheme logger handles exceeded");
    }

    *out = summa_make_scheme_integer(handle);
    return summa_success();
}

static SummaSchemeError summa_log_scm_child([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length < 2u || args->length > 3u)
        return summa_log_scm__err("logger-child", "expects (parent name-or-#f [fields-alist])");

    const char* name = nullptr;
    if (!(args->value[1].type == SummaSchemeBooleanType && !summa_scheme_truthy(&args->value[1]))) {
        if (!summa_log_scm__str_or_sym(&args->value[1], &name))
            return summa_log_scm__err("logger-child", "sub-name must be string, symbol, or #f");
    }

    SummaLogField fields[SUMMA_LOG_SCM_MAX_FIELDS];
    size_t        fcount = 0u;
    if (args->length == 3u &&
        !summa_log_scm__parse_fields(&args->value[2], fields, SUMMA_LOG_SCM_MAX_FIELDS, &fcount)) {
        return summa_log_scm__err("logger-child", "fields must be an alist of primitive values");
    }

    SummaLogger*  parent = nullptr;
    SummaLogRing* ring   = nullptr;
    size_t        slot   = 0u;
    if (!summa_log_scm__acquire(&args->value[0], &parent, &ring, &slot))
        return summa_log_scm__err("logger-child", "invalid or closed logger handle");

    SummaLogger* child = summa_log_child(parent, name, fields, fcount);
    summa_log_scm__release(slot);
    if (!child)
        return summa_log_scm__err("logger-child", "out of memory creating child logger");

    int64_t handle = 0;
    if (!summa_log_scm__alloc_slot(child, ring, &handle)) {
        summa_log_destroy(child);
        return summa_log_scm__err("logger-child", "maximum open Scheme logger handles exceeded");
    }

    *out = summa_make_scheme_integer(handle);
    return summa_success();
}

static SummaSchemeError summa_log_scm_close([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeIntegerType)
        return summa_log_scm__err("logger-close!", "expects 1 logger handle");
    int64_t id = 0;
    if (!summa_scheme_number_to_i64(&args->value[0], &id) || id <= 0) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    size_t   idx = (size_t)((uint64_t)id & 0xffffu);
    uint32_t gen = (uint32_t)(((uint64_t)id >> 16u) & 0x7fffu);
    if (idx == 0u || idx > SUMMA_LOG_SCM_MAX_HANDLES) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    SummaLogger* to_destroy = nullptr;
    bool         found      = false;
    pthread_mutex_lock(&SUMMA_LOG_SCM_MU);
    SummaLogScmSlot* s = &SUMMA_LOG_SCM_SLOTS[idx - 1u];
    if (s->used && !s->closing && s->gen == gen) {
        found = true;
        if (s->active == 0u) {
            to_destroy = s->logger;
            s->logger  = nullptr;
            s->ring    = nullptr;
            s->used    = false;
        } else {
            s->closing = true;
        }
    }
    pthread_mutex_unlock(&SUMMA_LOG_SCM_MU);
    if (to_destroy)
        summa_log_destroy(to_destroy);

    *out = summa_make_scheme_boolean(found);
    return summa_success();
}

static SummaSchemeError summa_log_scm_set_level([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_log_scm__err("logger-set-level!", "expects (logger level)");
    SummaLogLevel lvl = SUMMA_LOG_INFO;
    if (!summa_log_scm__parse_level(&args->value[1], &lvl))
        return summa_log_scm__err("logger-set-level!", "invalid log level");

    SummaLogger* logger = nullptr;
    size_t       slot   = 0u;
    if (!summa_log_scm__acquire(&args->value[0], &logger, nullptr, &slot))
        return summa_log_scm__err("logger-set-level!", "invalid or closed logger handle");
    summa_log_set_level(logger, lvl);
    summa_log_scm__release(slot);

    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_log_scm_get_level([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_log_scm__err("logger-level", "expects (logger)");
    SummaLogger* logger = nullptr;
    size_t       slot   = 0u;
    if (!summa_log_scm__acquire(&args->value[0], &logger, nullptr, &slot))
        return summa_log_scm__err("logger-level", "invalid or closed logger handle");
    SummaLogLevel lvl = summa_log_get_level(logger);
    summa_log_scm__release(slot);

    *out = summa_make_scheme_symbol(summa_log__level_lower(lvl));
    return summa_success();
}

static SummaSchemeError summa_log_scm__emit_impl(const char*             fn,
                                                 const SummaSchemeValue* handle_val,
                                                 SummaLogLevel           lvl,
                                                 const SummaSchemeValue* msg_val,
                                                 const SummaSchemeValue* fields_val,
                                                 SummaSchemeValue*       out) {
    if (!msg_val || msg_val->type != SummaSchemeStringType || !msg_val->value.string.value)
        return summa_log_scm__err(fn, "msg must be a string");

    SummaLogField fields[SUMMA_LOG_SCM_MAX_FIELDS];
    size_t        fcount = 0u;
    if (fields_val && !summa_log_scm__parse_fields(fields_val, fields, SUMMA_LOG_SCM_MAX_FIELDS, &fcount))
        return summa_log_scm__err(fn, "fields must be an alist of primitive values");

    SummaLogger* logger = nullptr;
    size_t       slot   = 0u;
    if (!summa_log_scm__acquire(handle_val, &logger, nullptr, &slot))
        return summa_log_scm__err(fn, "invalid or closed logger handle");
    summa_log_emit_loc(logger,
                       lvl,
                       nullptr,
                       0,
                       msg_val->value.string.value->value ? msg_val->value.string.value->value : "",
                       fields,
                       fcount);
    summa_log_scm__release(slot);

    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_log_scm_emit([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || args->length < 3u || args->length > 4u)
        return summa_log_scm__err("log-emit!", "expects (logger level msg [fields-alist])");
    SummaLogLevel lvl = SUMMA_LOG_INFO;
    if (!summa_log_scm__parse_level(&args->value[1], &lvl))
        return summa_log_scm__err("log-emit!", "invalid log level");
    return summa_log_scm__emit_impl(
        "log-emit!", &args->value[0], lvl, &args->value[2], args->length == 4u ? &args->value[3] : nullptr, out);
}

#define SUMMA_LOG_SCM_DEF_LEVEL(fn_sym, c_suffix, lvl_enum)                                                  \
    static SummaSchemeError summa_log_scm_##c_suffix([[maybe_unused]] const SummaSchemeEnvironment env,      \
                                                     const SummaList                               args,     \
                                                     [[maybe_unused]] void*                        userdata, \
                                                     SummaSchemeValue*                             out) {    \
        if (!args || args->length < 2u || args->length > 3u)                                                 \
            return summa_log_scm__err((fn_sym), "expects (logger msg [fields-alist])");                      \
        return summa_log_scm__emit_impl((fn_sym),                                                            \
                                        &args->value[0],                                                     \
                                        (lvl_enum),                                                          \
                                        &args->value[1],                                                     \
                                        args->length == 3u ? &args->value[2] : nullptr,                      \
                                        out);                                                                \
    }

SUMMA_LOG_SCM_DEF_LEVEL("log-trace!", trace, SUMMA_LOG_TRACE)
SUMMA_LOG_SCM_DEF_LEVEL("log-debug!", debug, SUMMA_LOG_DEBUG)
SUMMA_LOG_SCM_DEF_LEVEL("log-info!", info, SUMMA_LOG_INFO)
SUMMA_LOG_SCM_DEF_LEVEL("log-warn!", warn, SUMMA_LOG_WARN)
SUMMA_LOG_SCM_DEF_LEVEL("log-error!", error, SUMMA_LOG_ERROR)
SUMMA_LOG_SCM_DEF_LEVEL("log-fatal!", fatal, SUMMA_LOG_FATAL)

static SummaSchemeError summa_log_scm_ring_lines([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_log_scm__err("logger-ring-lines", "expects (logger)");

    SummaLogger*  logger = nullptr;
    SummaLogRing* ring   = nullptr;
    size_t        slot   = 0u;
    if (!summa_log_scm__acquire(&args->value[0], &logger, &ring, &slot))
        return summa_log_scm__err("logger-ring-lines", "invalid or closed logger handle");

    SummaSchemeValue list = summa_make_scheme_null();
    if (ring) {
        size_t count = summa_log_ring_count(ring);
        for (size_t i = count; i > 0u; --i) {
            char*  line = nullptr;
            size_t len  = 0u;
            if (!summa_log_ring_get(ring, i - 1u, &line, &len))
                continue;
            while (len > 0u && line[len - 1u] == '\n')
                len--;
            SummaString s = summa_scheme_string_make_n(line, len);
            free(line);
            if (!s) {
                summa_scheme_value_free(&list);
                summa_log_scm__release(slot);
                return summa_log_scm__err("logger-ring-lines", "out of memory");
            }
            SummaSchemeValue sv = {.type = SummaSchemeStringType, .value.string = {.value = s}};
            list                = summa_scheme_pair_make(sv, list);
        }
    }

    summa_log_scm__release(slot);
    *out = list;
    return summa_success();
}

static SummaSchemeError summa_log_scm_flush([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_log_scm__err("logger-flush!", "expects (logger)");
    SummaLogger* logger = nullptr;
    size_t       slot   = 0u;
    if (!summa_log_scm__acquire(&args->value[0], &logger, nullptr, &slot))
        return summa_log_scm__err("logger-flush!", "invalid or closed logger handle");
    summa_log_flush(logger);
    summa_log_scm__release(slot);
    *out = summa_make_scheme_boolean(true);
    return summa_success();
}

static SummaSchemeError summa_log_scm_stats([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_log_scm__err("logger-stats", "expects (logger)");
    SummaLogger* logger = nullptr;
    size_t       slot   = 0u;
    if (!summa_log_scm__acquire(&args->value[0], &logger, nullptr, &slot))
        return summa_log_scm__err("logger-stats", "invalid or closed logger handle");
    SummaLogStats st = summa_log_stats(logger);
    summa_log_scm__release(slot);

    SummaSchemeValue res = summa_make_scheme_null();
    res = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol("rotations"),
                                                        summa_make_scheme_integer((int64_t)st.rotations)),
                                 res);
    res = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol("sink-errors"),
                                                        summa_make_scheme_integer((int64_t)st.sink_errors)),
                                 res);
    res = summa_scheme_pair_make(
        summa_scheme_pair_make(summa_make_scheme_symbol("dropped"), summa_make_scheme_integer((int64_t)st.dropped)),
        res);
    res = summa_scheme_pair_make(
        summa_scheme_pair_make(summa_make_scheme_symbol("emitted"), summa_make_scheme_integer((int64_t)st.emitted)),
        res);

    *out = res;
    return summa_success();
}

/* ── Registration & Shutdown ──────────────────────────────────────────────── */

bool summa_log_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"make-logger", summa_log_scm_make},
        {"logger-child", summa_log_scm_child},
        {"logger-close!", summa_log_scm_close},
        {"logger-set-level!", summa_log_scm_set_level},
        {"logger-level", summa_log_scm_get_level},
        {"log-emit!", summa_log_scm_emit},
        {"log-trace!", summa_log_scm_trace},
        {"log-debug!", summa_log_scm_debug},
        {"log-info!", summa_log_scm_info},
        {"log-warn!", summa_log_scm_warn},
        {"log-error!", summa_log_scm_error},
        {"log-fatal!", summa_log_scm_fatal},
        {"logger-ring-lines", summa_log_scm_ring_lines},
        {"logger-flush!", summa_log_scm_flush},
        {"logger-stats", summa_log_scm_stats},
    };

    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }
    return true;
}

void summa_log_scheme_shutdown_all(void) {
    SummaLogger* to_destroy[SUMMA_LOG_SCM_MAX_HANDLES] = {0};
    size_t       n                                     = 0u;

    pthread_mutex_lock(&SUMMA_LOG_SCM_MU);
    for (size_t i = 0u; i < SUMMA_LOG_SCM_MAX_HANDLES; ++i) {
        if (SUMMA_LOG_SCM_SLOTS[i].used && SUMMA_LOG_SCM_SLOTS[i].logger && SUMMA_LOG_SCM_SLOTS[i].active == 0u) {
            to_destroy[n++]                = SUMMA_LOG_SCM_SLOTS[i].logger;
            SUMMA_LOG_SCM_SLOTS[i].logger  = nullptr;
            SUMMA_LOG_SCM_SLOTS[i].ring    = nullptr;
            SUMMA_LOG_SCM_SLOTS[i].used    = false;
            SUMMA_LOG_SCM_SLOTS[i].closing = false;
        }
    }
    pthread_mutex_unlock(&SUMMA_LOG_SCM_MU);

    for (size_t i = 0u; i < n; ++i)
        summa_log_destroy(to_destroy[i]);
}

#endif /* SUMMA_LOG_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_LOG_SCHEME_IMPLEMENTATION */
