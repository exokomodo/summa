#ifndef SUMMA_TOML_SCHEME_H
#define SUMMA_TOML_SCHEME_H

/*
 * summa/toml/toml_scheme.h — (summa toml) R7RS Scheme bindings for summa/toml.
 *
 * Exposes:
 *   toml-parse, toml-parse-file, toml-stringify, toml-valid?,
 *   toml-get, toml-datetime, toml-datetime?
 *
 * Zero external dependencies. C23.
 * Define SUMMA_TOML_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_TOML_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <summa/scheme/scheme.h>
#include <summa/toml/toml.h>

/* Converts a `SummaTomlValue` tree into a Scheme value:
 * tables -> string-keyed alists (empty table -> '()), arrays -> lists,
 * datetimes -> (toml-datetime "<rfc3339>"), strings/ints/floats/bools native. */
bool summa_toml_to_scheme(const SummaTomlValue* val, SummaSchemeValue* out);

/* Converts a Scheme value (top-level alist/'()/'(toml-table)) into a
 * `SummaTomlValue` tree. Caller owns `*out` on success. */
bool summa_toml_from_scheme(const SummaSchemeValue* val, SummaTomlValue* out, char* err_buf, size_t err_cap);

/* Registers (summa toml) native procedures into `env`. */
bool summa_toml_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_TOML_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_TOML_SCHEME_IMPLEMENTATION
#ifndef SUMMA_TOML_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_TOML_SCHEME_IMPLEMENTATION_ONCE

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUMMA_TOML_SCM__MAX_DEPTH 256u

static void summa_toml_scm__set_err(char* buf, size_t cap, const char* msg) {
    if (!buf || cap == 0u) {
        return;
    }
    snprintf(buf, cap, "%s", msg ? msg : "TOML conversion error");
}

static bool summa_toml_scm__is_tag_symbol(const SummaSchemeValue* v, const char* sym) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, sym) == 0;
}

static bool summa_toml_scm__is_empty_table_tag(const SummaSchemeValue* v) {
    if (!v || v->type != SummaSchemePairType || !v->value.pair) {
        return false;
    }
    return summa_toml_scm__is_tag_symbol(&v->value.pair->car, "toml-table") &&
           v->value.pair->cdr.type == SummaSchemeNullType;
}

static bool summa_toml_scm__parse_datetime_tag(const SummaSchemeValue* v, SummaTomlDateTime* out) {
    if (!v || v->type != SummaSchemePairType || !v->value.pair) {
        return false;
    }
    if (!summa_toml_scm__is_tag_symbol(&v->value.pair->car, "toml-datetime")) {
        return false;
    }
    const SummaSchemeValue* tail = &v->value.pair->cdr;
    if (tail->type != SummaSchemePairType || !tail->value.pair || tail->value.pair->cdr.type != SummaSchemeNullType) {
        return false;
    }
    const SummaSchemeValue* arg = &tail->value.pair->car;
    if (arg->type != SummaSchemeStringType || !arg->value.string.value) {
        return false;
    }
    const char* s   = arg->value.string.value->value ? arg->value.string.value->value : "";
    size_t      len = arg->value.string.value->length;
    return summa_toml_datetime_parse(s, len, out);
}

static bool summa_toml_scm__is_tagged_atom(const SummaSchemeValue* v) {
    SummaTomlDateTime dt = {0};
    return summa_toml_scm__is_empty_table_tag(v) || summa_toml_scm__parse_datetime_tag(v, &dt);
}

static bool summa_toml_scm__to_scheme_depth(const SummaTomlValue* val, SummaSchemeValue* out, size_t depth) {
    if (!val || !out || depth > SUMMA_TOML_SCM__MAX_DEPTH) {
        return false;
    }
    switch (val->type) {
    case SUMMA_TOML_STRING: {
        SummaString s = summa_scheme_string_make_n(val->as.string.data ? val->as.string.data : "", val->as.string.len);
        if (!s) {
            return false;
        }
        *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = s}};
        return true;
    }
    case SUMMA_TOML_INT:
        *out = summa_make_scheme_integer(val->as.integer);
        return true;
    case SUMMA_TOML_FLOAT:
        *out = summa_make_scheme_floating(val->as.floating);
        return true;
    case SUMMA_TOML_BOOL:
        *out = summa_make_scheme_boolean(val->as.boolean);
        return true;
    case SUMMA_TOML_DATETIME: {
        char   dt_buf[64];
        size_t n = summa_toml_datetime_format(&val->as.datetime, dt_buf, sizeof(dt_buf));
        if (n == 0u) {
            return false;
        }
        SummaString s = summa_scheme_string_make_n(dt_buf, n);
        if (!s) {
            return false;
        }
        SummaSchemeValue str_val = {.type = SummaSchemeStringType, .value.string = {.value = s}};
        SummaSchemeValue tail    = summa_scheme_pair_make(str_val, summa_make_scheme_null());
        *out                     = summa_scheme_pair_make(summa_make_scheme_symbol("toml-datetime"), tail);
        return true;
    }
    case SUMMA_TOML_ARRAY: {
        SummaSchemeValue list = summa_make_scheme_null();
        for (size_t i = val->as.array.len; i > 0u; --i) {
            SummaSchemeValue elem = summa_make_scheme_null();
            if (!summa_toml_scm__to_scheme_depth(&val->as.array.items[i - 1u], &elem, depth + 1u)) {
                summa_scheme_value_free(&list);
                return false;
            }
            list = summa_scheme_pair_make(elem, list);
        }
        *out = list;
        return true;
    }
    case SUMMA_TOML_TABLE: {
        SummaSchemeValue alist = summa_make_scheme_null();
        for (size_t i = val->as.table.len; i > 0u; --i) {
            const SummaTomlMember* m    = &val->as.table.entries[i - 1u];
            SummaString            kstr = summa_scheme_string_make_n(m->key ? m->key : "", m->key_len);
            if (!kstr) {
                summa_scheme_value_free(&alist);
                return false;
            }
            SummaSchemeValue vval = summa_make_scheme_null();
            if (!summa_toml_scm__to_scheme_depth(&m->value, &vval, depth + 1u)) {
                summa_scheme_string_release(kstr);
                summa_scheme_value_free(&alist);
                return false;
            }
            SummaSchemeValue kval  = {.type = SummaSchemeStringType, .value.string = {.value = kstr}};
            SummaSchemeValue entry = summa_scheme_pair_make(kval, vval);
            alist                  = summa_scheme_pair_make(entry, alist);
        }
        *out = alist;
        return true;
    }
    }
    return false;
}

bool summa_toml_to_scheme(const SummaTomlValue* val, SummaSchemeValue* out) {
    return summa_toml_scm__to_scheme_depth(val, out, 0u);
}

static bool summa_toml_scm__is_alist(const SummaSchemeValue* val) {
    if (!val || val->type != SummaSchemePairType || !val->value.pair) {
        return false;
    }
    if (summa_toml_scm__is_tagged_atom(val)) {
        return false;
    }
    SummaSchemeValue cur = *val;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* elem = &cur.value.pair->car;
        if (elem->type != SummaSchemePairType || !elem->value.pair) {
            return false;
        }
        if (summa_toml_scm__is_tagged_atom(elem)) {
            return false;
        }
        const SummaSchemeValue* k         = &elem->value.pair->car;
        bool                    valid_key = (k->type == SummaSchemeStringType && k->value.string.value) ||
                                            (k->type == SummaSchemeSymbolType && k->value.symbol.value);
        if (!valid_key) {
            return false;
        }
        cur = cur.value.pair->cdr;
    }
    return cur.type == SummaSchemeNullType;
}

static bool summa_toml_scm__from_scheme_depth(
    const SummaSchemeValue* val, SummaTomlValue* out, char* err_buf, size_t err_cap, size_t depth, bool is_root) {
    if (!val || !out) {
        summa_toml_scm__set_err(err_buf, err_cap, "null argument");
        return false;
    }
    if (depth > SUMMA_TOML_SCM__MAX_DEPTH) {
        summa_toml_scm__set_err(err_buf, err_cap, "maximum TOML encoding depth exceeded");
        return false;
    }

    if (is_root) {
        if (val->type == SummaSchemeNullType || summa_toml_scm__is_empty_table_tag(val)) {
            *out = summa_toml_table();
            return true;
        }
        if (val->type != SummaSchemePairType || !summa_scheme_is_proper_list(val, nullptr) ||
            !summa_toml_scm__is_alist(val)) {
            summa_toml_scm__set_err(err_buf, err_cap, "top-level TOML value must be an alist table");
            return false;
        }
    }

    switch (val->type) {
    case SummaSchemeNullType:
        *out = summa_toml_array();
        return true;

    case SummaSchemeBooleanType:
        *out = summa_toml_bool(val->value.boolean.value);
        return true;

    case SummaSchemeIntegerType:
        *out = summa_toml_int(val->value.integer.value);
        return true;

    case SummaSchemeFloatingType:
        *out = summa_toml_float(val->value.floating.value);
        return true;

    case SummaSchemeBigIntType:
    case SummaSchemeRationalType: {
        double d = 0.0;
        if (!summa_scheme_number_to_double(val, &d)) {
            summa_toml_scm__set_err(err_buf, err_cap, "cannot convert numeric value to TOML float");
            return false;
        }
        *out = summa_toml_float(d);
        return true;
    }

    case SummaSchemeStringType: {
        SummaString    s    = val->value.string.value;
        SummaTomlValue tstr = summa_toml_string_n((s && s->value) ? s->value : "", s ? s->length : 0u);
        if (!tstr.as.string.data) {
            summa_toml_scm__set_err(err_buf, err_cap, "out of memory");
            return false;
        }
        *out = tstr;
        return true;
    }

    case SummaSchemeVectorType: {
        SummaList      vec = val->value.vector.value;
        SummaTomlValue arr = summa_toml_array();
        size_t         len = vec ? vec->length : 0u;
        for (size_t i = 0u; i < len; ++i) {
            SummaTomlValue item = {0};
            if (!summa_toml_scm__from_scheme_depth(&vec->value[i], &item, err_buf, err_cap, depth + 1u, false)) {
                summa_toml_free(&arr);
                return false;
            }
            if (!summa_toml_array_push(&arr, item)) {
                summa_toml_free(&item);
                summa_toml_free(&arr);
                summa_toml_scm__set_err(err_buf, err_cap, "out of memory");
                return false;
            }
        }
        *out = arr;
        return true;
    }

    case SummaSchemePairType: {
        if (!summa_scheme_is_proper_list(val, nullptr)) {
            summa_toml_scm__set_err(err_buf, err_cap, "cannot encode improper or circular list as TOML");
            return false;
        }
        if (summa_toml_scm__is_empty_table_tag(val)) {
            *out = summa_toml_table();
            return true;
        }
        SummaTomlDateTime dt = {0};
        if (summa_toml_scm__parse_datetime_tag(val, &dt)) {
            *out = summa_toml_datetime(dt);
            return true;
        }
        if (summa_toml_scm__is_tag_symbol(&val->value.pair->car, "toml-datetime")) {
            summa_toml_scm__set_err(err_buf, err_cap, "invalid (toml-datetime ...) representation");
            return false;
        }
        if (summa_toml_scm__is_alist(val)) {
            SummaTomlValue   tbl = summa_toml_table();
            SummaSchemeValue cur = *val;
            while (cur.type == SummaSchemePairType && cur.value.pair) {
                const SummaSchemeValue* entry = &cur.value.pair->car;
                const SummaSchemeValue* k     = &entry->value.pair->car;
                const SummaSchemeValue* v     = &entry->value.pair->cdr;
                const char*             kdata = "";
                size_t                  klen  = 0u;
                if (k->type == SummaSchemeStringType && k->value.string.value) {
                    kdata = k->value.string.value->value ? k->value.string.value->value : "";
                    klen  = k->value.string.value->length;
                } else if (k->type == SummaSchemeSymbolType && k->value.symbol.value) {
                    kdata = k->value.symbol.value->value;
                    klen  = k->value.symbol.value->length;
                }
                SummaTomlValue tv = {0};
                if (!summa_toml_scm__from_scheme_depth(v, &tv, err_buf, err_cap, depth + 1u, false)) {
                    summa_toml_free(&tbl);
                    return false;
                }
                if (!summa_toml_table_set_n(&tbl, kdata, klen, tv)) {
                    summa_toml_free(&tv);
                    summa_toml_free(&tbl);
                    summa_toml_scm__set_err(err_buf, err_cap, "out of memory");
                    return false;
                }
                cur = cur.value.pair->cdr;
            }
            *out = tbl;
            return true;
        }

        SummaTomlValue   arr = summa_toml_array();
        SummaSchemeValue cur = *val;
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            SummaTomlValue item = {0};
            if (!summa_toml_scm__from_scheme_depth(&cur.value.pair->car, &item, err_buf, err_cap, depth + 1u, false)) {
                summa_toml_free(&arr);
                return false;
            }
            if (!summa_toml_array_push(&arr, item)) {
                summa_toml_free(&item);
                summa_toml_free(&arr);
                summa_toml_scm__set_err(err_buf, err_cap, "out of memory");
                return false;
            }
            cur = cur.value.pair->cdr;
        }
        *out = arr;
        return true;
    }

    default:
        summa_toml_scm__set_err(err_buf, err_cap, "unsupported Scheme value for TOML encoding");
        return false;
    }
}

bool summa_toml_from_scheme(const SummaSchemeValue* val, SummaTomlValue* out, char* err_buf, size_t err_cap) {
    return summa_toml_scm__from_scheme_depth(val, out, err_buf, err_cap, 0u, true);
}

/* ── Natives ──────────────────────────────────────────────────────────────── */

static bool summa_toml_scm__str_arg(const SummaSchemeValue* v, const char** out_ptr, size_t* out_len) {
    if (!v || v->type != SummaSchemeStringType || !v->value.string.value) {
        return false;
    }
    *out_ptr = v->value.string.value->value ? v->value.string.value->value : "";
    *out_len = v->value.string.value->length;
    return true;
}

static bool summa_toml_scm__str_or_sym(const SummaSchemeValue* v, const char** out_ptr, size_t* out_len) {
    if (!v) {
        return false;
    }
    if (v->type == SummaSchemeStringType && v->value.string.value) {
        *out_ptr = v->value.string.value->value ? v->value.string.value->value : "";
        *out_len = v->value.string.value->length;
        return true;
    }
    if (v->type == SummaSchemeSymbolType && v->value.symbol.value) {
        *out_ptr = v->value.symbol.value->value;
        *out_len = v->value.symbol.value->length;
        return true;
    }
    return false;
}

static SummaSchemeError summa_toml_scm_parse([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("toml-parse - expects 1 string argument");
    }
    const char* s   = nullptr;
    size_t      len = 0u;
    if (!summa_toml_scm__str_arg(&args->value[0], &s, &len)) {
        return summa_make_error("toml-parse - expected string");
    }
    SummaTomlResult res = summa_toml_parse(s, len);
    if (!res.ok) {
        char msg[256];
        snprintf(msg, sizeof(msg), "toml-parse (%zu:%zu) - %s", res.error.line, res.error.col, res.error.message);
        return summa_make_error(msg);
    }
    bool conv_ok = summa_toml_to_scheme(&res.value, out);
    summa_toml_free(&res.value);
    if (!conv_ok) {
        return summa_make_error("toml-parse - failed converting parsed TOML to Scheme");
    }
    return summa_success();
}

static SummaSchemeError summa_toml_scm_parse_file([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("toml-parse-file - expects 1 path string argument");
    }
    const char* path = nullptr;
    size_t      len  = 0u;
    if (!summa_toml_scm__str_arg(&args->value[0], &path, &len) || len != strlen(path)) {
        return summa_make_error("toml-parse-file - expected valid path string");
    }
    SummaTomlResult res = summa_toml_parse_file(path, nullptr);
    if (!res.ok) {
        char msg[256];
        snprintf(msg, sizeof(msg), "toml-parse-file (%zu:%zu) - %s", res.error.line, res.error.col, res.error.message);
        return summa_make_error(msg);
    }
    bool conv_ok = summa_toml_to_scheme(&res.value, out);
    summa_toml_free(&res.value);
    if (!conv_ok) {
        return summa_make_error("toml-parse-file - failed converting parsed TOML to Scheme");
    }
    return summa_success();
}

static SummaSchemeError summa_toml_scm_stringify([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("toml-stringify - expects 1 alist table argument");
    }
    SummaTomlValue doc = {0};
    char           err_buf[256];
    if (!summa_toml_from_scheme(&args->value[0], &doc, err_buf, sizeof(err_buf))) {
        char msg[320];
        snprintf(msg, sizeof(msg), "toml-stringify - %s", err_buf);
        return summa_make_error(msg);
    }
    SummaTomlStringResult sres = summa_toml_stringify(&doc);
    summa_toml_free(&doc);
    if (!sres.ok) {
        return summa_make_error("toml-stringify - serialization failed");
    }
    SummaString ss = summa_scheme_string_make_n(sres.data ? sres.data : "", sres.len);
    summa_toml_free_string(&sres);
    if (!ss) {
        return summa_make_error("toml-stringify - out of memory");
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return summa_success();
}

static SummaSchemeError summa_toml_scm_valid([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("toml-valid? - expects 1 string argument");
    }
    const char* s   = nullptr;
    size_t      len = 0u;
    if (!summa_toml_scm__str_arg(&args->value[0], &s, &len)) {
        return summa_make_error("toml-valid? - expected string");
    }
    SummaTomlResult res = summa_toml_parse(s, len);
    bool            ok  = res.ok;
    if (res.ok) {
        summa_toml_free(&res.value);
    }
    *out = summa_make_scheme_boolean(ok);
    return summa_success();
}

static const SummaSchemeValue*
summa_toml_scm__alist_get(const SummaSchemeValue* alist, const char* key, size_t key_len) {
    if (!alist || alist->type != SummaSchemePairType) {
        return nullptr;
    }
    SummaSchemeValue cur = *alist;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type == SummaSchemePairType && entry->value.pair) {
            const char* kdata = nullptr;
            size_t      klen  = 0u;
            if (summa_toml_scm__str_or_sym(&entry->value.pair->car, &kdata, &klen) && klen == key_len &&
                (key_len == 0u || memcmp(kdata, key, key_len) == 0)) {
                return &entry->value.pair->cdr;
            }
        }
        cur = cur.value.pair->cdr;
    }
    return nullptr;
}

static SummaSchemeError summa_toml_scm_get([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u)) {
        return summa_make_error("toml-get - expects 2 or 3 arguments (doc path [default])");
    }
    const SummaSchemeValue* cur      = &args->value[0];
    const SummaSchemeValue* path_arg = &args->value[1];
    SummaSchemeValue        fallback = args->length == 3u ? args->value[2] : summa_make_scheme_boolean(false);

    if (cur->type != SummaSchemePairType && cur->type != SummaSchemeNullType) {
        return summa_make_error("toml-get - doc must be an alist table");
    }

    bool found = true;
    if (path_arg->type == SummaSchemeStringType && path_arg->value.string.value) {
        const char* p   = path_arg->value.string.value->value ? path_arg->value.string.value->value : "";
        size_t      len = path_arg->value.string.value->length;
        if (len == 0u) {
            found = false;
        } else {
            size_t pos = 0u;
            while (pos < len) {
                const char* dot  = (const char*)memchr(p + pos, '.', len - pos);
                size_t      slen = dot ? (size_t)(dot - (p + pos)) : (len - pos);
                if (slen == 0u) {
                    found = false;
                    break;
                }
                const SummaSchemeValue* next = summa_toml_scm__alist_get(cur, p + pos, slen);
                if (!next) {
                    found = false;
                    break;
                }
                cur = next;
                if (!dot) {
                    pos = len;
                } else {
                    pos += slen + 1u;
                    if (pos == len) {
                        found = false;
                        break;
                    }
                }
            }
        }
    } else if (path_arg->type == SummaSchemePairType && summa_scheme_is_proper_list(path_arg, nullptr)) {
        SummaSchemeValue node = *path_arg;
        while (node.type == SummaSchemePairType && node.value.pair) {
            const char* kdata = nullptr;
            size_t      klen  = 0u;
            if (!summa_toml_scm__str_or_sym(&node.value.pair->car, &kdata, &klen)) {
                return summa_make_error("toml-get - path list elements must be strings or symbols");
            }
            const SummaSchemeValue* next = summa_toml_scm__alist_get(cur, kdata, klen);
            if (!next) {
                found = false;
                break;
            }
            cur  = next;
            node = node.value.pair->cdr;
        }
    } else {
        return summa_make_error("toml-get - path must be a dotted string or key list");
    }

    const SummaSchemeValue* src = found ? cur : &fallback;
    return summa_scheme_value_copy(out, src);
}

static SummaSchemeError summa_toml_scm_datetime([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("toml-datetime - expects 1 RFC 3339 date/time string argument");
    }
    const char* s   = nullptr;
    size_t      len = 0u;
    if (!summa_toml_scm__str_arg(&args->value[0], &s, &len)) {
        return summa_make_error("toml-datetime - expected string");
    }
    SummaTomlDateTime dt = {0};
    if (!summa_toml_datetime_parse(s, len, &dt)) {
        return summa_make_error("toml-datetime - invalid TOML date/time literal");
    }
    char   dt_buf[64];
    size_t fmt_len = summa_toml_datetime_format(&dt, dt_buf, sizeof(dt_buf));
    if (fmt_len == 0u) {
        return summa_make_error("toml-datetime - failed formatting date/time");
    }
    SummaString ss = summa_scheme_string_make_n(dt_buf, fmt_len);
    if (!ss) {
        return summa_make_error("toml-datetime - out of memory");
    }
    SummaSchemeValue str_val = {.type = SummaSchemeStringType, .value.string = {.value = ss}};
    SummaSchemeValue tail    = summa_scheme_pair_make(str_val, summa_make_scheme_null());
    *out                     = summa_scheme_pair_make(summa_make_scheme_symbol("toml-datetime"), tail);
    return summa_success();
}

static SummaSchemeError summa_toml_scm_datetime_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("toml-datetime? - expects 1 argument");
    }
    SummaTomlDateTime dt = {0};
    *out                 = summa_make_scheme_boolean(summa_toml_scm__parse_datetime_tag(&args->value[0], &dt));
    return summa_success();
}

bool summa_toml_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"toml-parse", summa_toml_scm_parse},
        {"toml-parse-file", summa_toml_scm_parse_file},
        {"toml-stringify", summa_toml_scm_stringify},
        {"toml-valid?", summa_toml_scm_valid},
        {"toml-get", summa_toml_scm_get},
        {"toml-datetime", summa_toml_scm_datetime},
        {"toml-datetime?", summa_toml_scm_datetime_p},
    };

    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_TOML_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_TOML_SCHEME_IMPLEMENTATION */
