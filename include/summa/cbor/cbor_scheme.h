#ifndef SUMMA_CBOR_SCHEME_H
#define SUMMA_CBOR_SCHEME_H

/*
 * summa/cbor/cbor_scheme.h — (summa cbor) R7RS Scheme bindings for summa/cbor.
 *
 * Exposes:
 *   cbor-encode, cbor-decode, cbor-diagnostic, cbor-valid?,
 *   cbor-tag, cbor-tag?, cbor-tag-number, cbor-tag-value,
 *   cbor-map, cbor-map?
 *
 * Zero external dependencies. C23.
 * Define SUMMA_CBOR_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_CBOR_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <summa/cbor/cbor.h>
#include <summa/scheme/scheme.h>

bool summa_cbor_to_scheme(const SummaCborValue* val, SummaSchemeValue* out);
bool summa_cbor_from_scheme(const SummaSchemeValue* val, SummaCborValue* out, char* err_buf, size_t err_cap);
bool summa_cbor_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_CBOR_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_CBOR_SCHEME_IMPLEMENTATION
#ifndef SUMMA_CBOR_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_CBOR_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUMMA_CBOR_SCM__MAX_DEPTH 256u

static void summa_cbor_scm__set_err(char* buf, size_t cap, const char* msg) {
    if (!buf || cap == 0u) {
        return;
    }
    snprintf(buf, cap, "%s", msg ? msg : "CBOR conversion error");
}

static bool summa_cbor_scm__is_sym(const SummaSchemeValue* v, const char* name) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, name) == 0;
}

static bool summa_cbor_scm__is_tagged_form(const SummaSchemeValue* v) {
    if (!v || v->type != SummaSchemePairType || !v->value.pair) {
        return false;
    }
    return summa_cbor_scm__is_sym(&v->value.pair->car, "cbor-tag") ||
           summa_cbor_scm__is_sym(&v->value.pair->car, "cbor-map");
}

static bool summa_cbor_scm__is_cbor_map_form(const SummaSchemeValue* v) {
    if (!v || v->type != SummaSchemePairType || !v->value.pair) {
        return false;
    }
    if (!summa_cbor_scm__is_sym(&v->value.pair->car, "cbor-map")) {
        return false;
    }
    SummaSchemeValue cur = v->value.pair->cdr;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        if (cur.value.pair->car.type != SummaSchemePairType) {
            return false;
        }
        cur = cur.value.pair->cdr;
    }
    return cur.type == SummaSchemeNullType;
}

static bool
summa_cbor_scm__is_cbor_tag_form(const SummaSchemeValue* v, uint64_t* out_num, const SummaSchemeValue** out_val) {
    if (!v || v->type != SummaSchemePairType || !v->value.pair) {
        return false;
    }
    if (!summa_cbor_scm__is_sym(&v->value.pair->car, "cbor-tag")) {
        return false;
    }
    const SummaSchemeValue* n1 = &v->value.pair->cdr;
    if (n1->type != SummaSchemePairType || !n1->value.pair) {
        return false;
    }
    const SummaSchemeValue* num_v = &n1->value.pair->car;
    if (num_v->type != SummaSchemeIntegerType || num_v->value.integer.value < 0) {
        return false;
    }
    const SummaSchemeValue* n2 = &n1->value.pair->cdr;
    if (n2->type != SummaSchemePairType || !n2->value.pair || n2->value.pair->cdr.type != SummaSchemeNullType) {
        return false;
    }
    if (out_num) {
        *out_num = (uint64_t)num_v->value.integer.value;
    }
    if (out_val) {
        *out_val = &n2->value.pair->car;
    }
    return true;
}

static bool summa_cbor_scm__is_string_alist(const SummaSchemeValue* v) {
    if (!v || v->type != SummaSchemePairType || !v->value.pair || summa_cbor_scm__is_tagged_form(v)) {
        return false;
    }
    SummaSchemeValue cur = *v;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* elem = &cur.value.pair->car;
        if (elem->type != SummaSchemePairType || !elem->value.pair) {
            return false;
        }
        if (elem->value.pair->car.type != SummaSchemeStringType || !elem->value.pair->car.value.string.value) {
            return false;
        }
        cur = cur.value.pair->cdr;
    }
    return cur.type == SummaSchemeNullType;
}

static bool summa_cbor_scm__all_text_keys(const SummaCborValue* map) {
    if (!map || map->type != SUMMA_CBOR_MAP || map->as.map.len == 0u) {
        return false;
    }
    for (size_t i = 0u; i < map->as.map.len; ++i) {
        if (map->as.map.entries[i].key.type != SUMMA_CBOR_TEXT) {
            return false;
        }
    }
    return true;
}

static bool summa_cbor_scm__to_scheme_depth(const SummaCborValue* val, SummaSchemeValue* out, size_t depth) {
    if (!val || !out || depth > SUMMA_CBOR_SCM__MAX_DEPTH) {
        return false;
    }
    switch (val->type) {
    case SUMMA_CBOR_UINT:
        if (val->as.uint_val <= (uint64_t)INT64_MAX) {
            *out = summa_make_scheme_integer((int64_t)val->as.uint_val);
        } else {
            *out = summa_make_scheme_floating((double)val->as.uint_val);
        }
        return true;
    case SUMMA_CBOR_NINT: {
        int64_t iv = 0;
        if (summa_cbor_as_i64(val, &iv)) {
            *out = summa_make_scheme_integer(iv);
        } else {
            *out = summa_make_scheme_floating(-1.0 - (double)val->as.nint_arg);
        }
        return true;
    }
    case SUMMA_CBOR_BYTES: {
        SummaSchemeBytevectorData bv = summa_scheme_bytevector_make_from_bytes(val->as.bytes.data, val->as.bytes.len);
        if (!bv) {
            return false;
        }
        *out = summa_make_scheme_bytevector(bv);
        return true;
    }
    case SUMMA_CBOR_TEXT: {
        SummaString s = summa_scheme_string_make_n(val->as.text.data ? val->as.text.data : "", val->as.text.len);
        if (!s) {
            return false;
        }
        *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = s}};
        return true;
    }
    case SUMMA_CBOR_ARRAY: {
        SummaSchemeValue list = summa_make_scheme_null();
        for (size_t i = val->as.array.len; i > 0u; --i) {
            SummaSchemeValue elem = summa_make_scheme_null();
            if (!summa_cbor_scm__to_scheme_depth(&val->as.array.items[i - 1u], &elem, depth + 1u)) {
                summa_scheme_value_free(&list);
                return false;
            }
            list = summa_scheme_pair_make(elem, list);
        }
        *out = list;
        return true;
    }
    case SUMMA_CBOR_MAP: {
        bool             as_alist = summa_cbor_scm__all_text_keys(val);
        SummaSchemeValue list     = summa_make_scheme_null();
        for (size_t i = val->as.map.len; i > 0u; --i) {
            const SummaCborMapEntry* e  = &val->as.map.entries[i - 1u];
            SummaSchemeValue         kv = summa_make_scheme_null();
            SummaSchemeValue         vv = summa_make_scheme_null();
            if (!summa_cbor_scm__to_scheme_depth(&e->key, &kv, depth + 1u) ||
                !summa_cbor_scm__to_scheme_depth(&e->value, &vv, depth + 1u)) {
                summa_scheme_value_free(&kv);
                summa_scheme_value_free(&vv);
                summa_scheme_value_free(&list);
                return false;
            }
            SummaSchemeValue entry = summa_scheme_pair_make(kv, vv);
            list                   = summa_scheme_pair_make(entry, list);
        }
        *out = as_alist ? list : summa_scheme_pair_make(summa_make_scheme_symbol("cbor-map"), list);
        return true;
    }
    case SUMMA_CBOR_TAG: {
        if (!val->as.tag) {
            return false;
        }
        SummaSchemeValue inner = summa_make_scheme_null();
        if (!summa_cbor_scm__to_scheme_depth(&val->as.tag->value, &inner, depth + 1u)) {
            return false;
        }
        SummaSchemeValue tail = summa_scheme_pair_make(inner, summa_make_scheme_null());
        SummaSchemeValue num  = summa_make_scheme_integer((int64_t)val->as.tag->number);
        SummaSchemeValue mid  = summa_scheme_pair_make(num, tail);
        *out                  = summa_scheme_pair_make(summa_make_scheme_symbol("cbor-tag"), mid);
        return true;
    }
    case SUMMA_CBOR_BOOL:
        *out = summa_make_scheme_boolean(val->as.boolean);
        return true;
    case SUMMA_CBOR_NULL:
        *out = summa_make_scheme_symbol("null");
        return true;
    case SUMMA_CBOR_UNDEFINED:
        *out = summa_make_scheme_symbol("undefined");
        return true;
    case SUMMA_CBOR_SIMPLE: {
        SummaSchemeValue tail =
            summa_scheme_pair_make(summa_make_scheme_integer((int64_t)val->as.simple), summa_make_scheme_null());
        *out = summa_scheme_pair_make(summa_make_scheme_symbol("cbor-simple"), tail);
        return true;
    }
    case SUMMA_CBOR_FLOAT:
        *out = summa_make_scheme_floating(val->as.floating);
        return true;
    }
    return false;
}

bool summa_cbor_to_scheme(const SummaCborValue* val, SummaSchemeValue* out) {
    return summa_cbor_scm__to_scheme_depth(val, out, 0u);
}

static bool summa_cbor_scm__from_scheme_depth(
    const SummaSchemeValue* val, SummaCborValue* out, char* err_buf, size_t err_cap, size_t depth) {
    if (!val || !out) {
        summa_cbor_scm__set_err(err_buf, err_cap, "null argument");
        return false;
    }
    if (depth > SUMMA_CBOR_SCM__MAX_DEPTH) {
        summa_cbor_scm__set_err(err_buf, err_cap, "maximum CBOR encoding depth exceeded");
        return false;
    }

    switch (val->type) {
    case SummaSchemeNullType:
        *out = summa_cbor_array();
        return true;
    case SummaSchemeBooleanType:
        *out = summa_cbor_bool(val->value.boolean.value);
        return true;
    case SummaSchemeIntegerType:
        *out = summa_cbor_int(val->value.integer.value);
        return true;
    case SummaSchemeFloatingType:
        *out = summa_cbor_float(val->value.floating.value);
        return true;
    case SummaSchemeBytevectorType: {
        SummaSchemeBytevectorData bv = val->value.bytevector.value;
        *out                         = summa_cbor_bytes(bv ? bv->data : nullptr, bv ? bv->length : 0u);
        if (!out->as.bytes.data) {
            summa_cbor_scm__set_err(err_buf, err_cap, "out of memory");
            return false;
        }
        return true;
    }
    case SummaSchemeStringType: {
        SummaString s = val->value.string.value;
        *out          = summa_cbor_text_n((s && s->value) ? s->value : "", s ? s->length : 0u);
        if (!out->as.text.data) {
            summa_cbor_scm__set_err(err_buf, err_cap, "out of memory");
            return false;
        }
        return true;
    }
    case SummaSchemeSymbolType:
        if (summa_cbor_scm__is_sym(val, "null")) {
            *out = summa_cbor_null();
            return true;
        }
        if (summa_cbor_scm__is_sym(val, "undefined")) {
            *out = summa_cbor_undefined();
            return true;
        }
        summa_cbor_scm__set_err(err_buf, err_cap, "unsupported symbol in CBOR value (use 'null or 'undefined)");
        return false;
    case SummaSchemeVectorType: {
        SummaList      vec = val->value.vector.value;
        SummaCborValue arr = summa_cbor_array();
        size_t         len = vec ? vec->length : 0u;
        for (size_t i = 0u; i < len; ++i) {
            SummaCborValue item = {0};
            if (!summa_cbor_scm__from_scheme_depth(&vec->value[i], &item, err_buf, err_cap, depth + 1u)) {
                summa_cbor_free(&arr);
                return false;
            }
            if (!summa_cbor_array_push(&arr, item)) {
                summa_cbor_free(&item);
                summa_cbor_free(&arr);
                summa_cbor_scm__set_err(err_buf, err_cap, "out of memory");
                return false;
            }
        }
        *out = arr;
        return true;
    }
    case SummaSchemePairType: {
        if (!summa_scheme_is_proper_list(val, nullptr)) {
            summa_cbor_scm__set_err(err_buf, err_cap, "cannot encode improper or circular list as CBOR");
            return false;
        }
        uint64_t                tnum   = 0u;
        const SummaSchemeValue* tinner = nullptr;
        if (summa_cbor_scm__is_cbor_tag_form(val, &tnum, &tinner)) {
            SummaCborValue inner = {0};
            if (!summa_cbor_scm__from_scheme_depth(tinner, &inner, err_buf, err_cap, depth + 1u)) {
                return false;
            }
            bool ok = false;
            *out    = summa_cbor_tag(tnum, inner, &ok);
            if (!ok) {
                summa_cbor_scm__set_err(err_buf, err_cap, "out of memory");
                return false;
            }
            return true;
        }
        if (summa_cbor_scm__is_cbor_map_form(val)) {
            SummaCborValue   map = summa_cbor_map();
            SummaSchemeValue cur = val->value.pair->cdr;
            while (cur.type == SummaSchemePairType && cur.value.pair) {
                const SummaSchemeValue* entry = &cur.value.pair->car;
                SummaCborValue          k = {0}, v = {0};
                if (!summa_cbor_scm__from_scheme_depth(&entry->value.pair->car, &k, err_buf, err_cap, depth + 1u) ||
                    !summa_cbor_scm__from_scheme_depth(&entry->value.pair->cdr, &v, err_buf, err_cap, depth + 1u)) {
                    summa_cbor_free(&k);
                    summa_cbor_free(&v);
                    summa_cbor_free(&map);
                    return false;
                }
                if (!summa_cbor_map_set(&map, k, v)) {
                    summa_cbor_free(&k);
                    summa_cbor_free(&v);
                    summa_cbor_free(&map);
                    summa_cbor_scm__set_err(err_buf, err_cap, "out of memory");
                    return false;
                }
                cur = cur.value.pair->cdr;
            }
            *out = map;
            return true;
        }
        if (summa_cbor_scm__is_string_alist(val)) {
            SummaCborValue   map = summa_cbor_map();
            SummaSchemeValue cur = *val;
            while (cur.type == SummaSchemePairType && cur.value.pair) {
                const SummaSchemeValue* entry = &cur.value.pair->car;
                SummaCborValue          k = {0}, v = {0};
                if (!summa_cbor_scm__from_scheme_depth(&entry->value.pair->car, &k, err_buf, err_cap, depth + 1u) ||
                    !summa_cbor_scm__from_scheme_depth(&entry->value.pair->cdr, &v, err_buf, err_cap, depth + 1u)) {
                    summa_cbor_free(&k);
                    summa_cbor_free(&v);
                    summa_cbor_free(&map);
                    return false;
                }
                if (!summa_cbor_map_set(&map, k, v)) {
                    summa_cbor_free(&k);
                    summa_cbor_free(&v);
                    summa_cbor_free(&map);
                    summa_cbor_scm__set_err(err_buf, err_cap, "out of memory");
                    return false;
                }
                cur = cur.value.pair->cdr;
            }
            *out = map;
            return true;
        }

        SummaCborValue   arr = summa_cbor_array();
        SummaSchemeValue cur = *val;
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            SummaCborValue item = {0};
            if (!summa_cbor_scm__from_scheme_depth(&cur.value.pair->car, &item, err_buf, err_cap, depth + 1u)) {
                summa_cbor_free(&arr);
                return false;
            }
            if (!summa_cbor_array_push(&arr, item)) {
                summa_cbor_free(&item);
                summa_cbor_free(&arr);
                summa_cbor_scm__set_err(err_buf, err_cap, "out of memory");
                return false;
            }
            cur = cur.value.pair->cdr;
        }
        *out = arr;
        return true;
    }
    default:
        summa_cbor_scm__set_err(err_buf, err_cap, "unsupported Scheme value for CBOR encoding");
        return false;
    }
}

bool summa_cbor_from_scheme(const SummaSchemeValue* val, SummaCborValue* out, char* err_buf, size_t err_cap) {
    return summa_cbor_scm__from_scheme_depth(val, out, err_buf, err_cap, 0u);
}

/* ── Natives ──────────────────────────────────────────────────────────────── */

static SummaSchemeError summa_cbor_scm_encode([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u)) {
        return summa_make_error("cbor-encode - expects (value [deterministic?])");
    }
    SummaCborEncodeOptions opts = summa_cbor_default_encode_options();
    if (args->length == 2u) {
        if (args->value[1].type != SummaSchemeBooleanType) {
            return summa_make_error("cbor-encode - optional deterministic? must be boolean");
        }
        opts.deterministic   = args->value[1].value.boolean.value;
        opts.preferred_float = opts.deterministic;
    }
    SummaCborValue val = {0};
    char           err_buf[256];
    if (!summa_cbor_from_scheme(&args->value[0], &val, err_buf, sizeof(err_buf))) {
        char msg[320];
        snprintf(msg, sizeof(msg), "cbor-encode - %s", err_buf);
        return summa_make_error(msg);
    }
    SummaCborEncodeResult res = summa_cbor_encode_opts(&val, &opts);
    summa_cbor_free(&val);
    if (res.status != SUMMA_CBOR_OK) {
        return summa_make_error(summa_cbor_status_str(res.status));
    }
    SummaSchemeBytevectorData bv = summa_scheme_bytevector_make_from_bytes(res.data, res.len);
    summa_cbor_free_encode(&res);
    if (!bv) {
        return summa_make_error("cbor-encode - out of memory");
    }
    *out = summa_make_scheme_bytevector(bv);
    return summa_success();
}

static SummaSchemeError summa_cbor_scm_decode([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u)) {
        return summa_make_error("cbor-decode - expects (bytevector [deterministic?])");
    }
    if (args->value[0].type != SummaSchemeBytevectorType || !args->value[0].value.bytevector.value) {
        return summa_make_error("cbor-decode - expected bytevector");
    }
    SummaCborDecodeOptions opts = summa_cbor_default_decode_options();
    if (args->length == 2u) {
        if (args->value[1].type != SummaSchemeBooleanType) {
            return summa_make_error("cbor-decode - optional deterministic? must be boolean");
        }
        opts.require_deterministic = args->value[1].value.boolean.value;
    }
    SummaSchemeBytevectorData bv  = args->value[0].value.bytevector.value;
    SummaCborDecodeResult     res = summa_cbor_decode_opts(bv->data, bv->length, &opts);
    if (res.status != SUMMA_CBOR_OK) {
        char msg[256];
        snprintf(msg, sizeof(msg), "cbor-decode (@%zu) - %s", res.error_offset, summa_cbor_status_str(res.status));
        return summa_make_error(msg);
    }
    bool ok = summa_cbor_to_scheme(&res.value, out);
    summa_cbor_free(&res.value);
    if (!ok) {
        return summa_make_error("cbor-decode - failed converting CBOR value to Scheme");
    }
    return summa_success();
}

static SummaSchemeError summa_cbor_scm_diagnostic([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeBytevectorType ||
        !args->value[0].value.bytevector.value) {
        return summa_make_error("cbor-diagnostic - expects 1 bytevector argument");
    }
    SummaSchemeBytevectorData bv  = args->value[0].value.bytevector.value;
    SummaCborDecodeResult     res = summa_cbor_decode(bv->data, bv->length);
    if (res.status != SUMMA_CBOR_OK) {
        return summa_make_error(summa_cbor_status_str(res.status));
    }
    char*  diag = nullptr;
    size_t dlen = 0u;
    bool   ok   = summa_cbor_to_diagnostic(&res.value, &diag, &dlen);
    summa_cbor_free(&res.value);
    if (!ok) {
        return summa_make_error("cbor-diagnostic - formatting failed");
    }
    SummaString ss = summa_scheme_string_make_n(diag, dlen);
    free(diag);
    if (!ss) {
        return summa_make_error("cbor-diagnostic - out of memory");
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return summa_success();
}

static SummaSchemeError summa_cbor_scm_valid_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u)) {
        return summa_make_error("cbor-valid? - expects (bytevector [deterministic?])");
    }
    if (args->value[0].type != SummaSchemeBytevectorType || !args->value[0].value.bytevector.value) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaCborDecodeOptions opts = summa_cbor_default_decode_options();
    if (args->length == 2u && args->value[1].type == SummaSchemeBooleanType) {
        opts.require_deterministic = args->value[1].value.boolean.value;
    }
    SummaSchemeBytevectorData bv  = args->value[0].value.bytevector.value;
    SummaCborDecodeResult     res = summa_cbor_decode_opts(bv->data, bv->length, &opts);
    bool                      ok  = (res.status == SUMMA_CBOR_OK);
    if (ok) {
        summa_cbor_free(&res.value);
    }
    *out = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError summa_cbor_scm_tag([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[0].type != SummaSchemeIntegerType ||
        args->value[0].value.integer.value < 0) {
        return summa_make_error("cbor-tag - expects (non-negative-integer value)");
    }
    SummaSchemeValue val_copy = summa_make_scheme_unspecified();
    SummaSchemeError err      = summa_scheme_value_copy(&val_copy, &args->value[1]);
    if (err.had) {
        return err;
    }
    SummaSchemeValue tail = summa_scheme_pair_make(val_copy, summa_make_scheme_null());
    SummaSchemeValue num  = summa_make_scheme_integer(args->value[0].value.integer.value);
    *out = summa_scheme_pair_make(summa_make_scheme_symbol("cbor-tag"), summa_scheme_pair_make(num, tail));
    return summa_success();
}

static SummaSchemeError summa_cbor_scm_tag_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("cbor-tag? - expects 1 argument");
    }
    *out = summa_make_scheme_boolean(summa_cbor_scm__is_cbor_tag_form(&args->value[0], nullptr, nullptr));
    return summa_success();
}

static SummaSchemeError summa_cbor_scm_tag_number([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    uint64_t num = 0u;
    if (!args || args->length != 1u || !summa_cbor_scm__is_cbor_tag_form(&args->value[0], &num, nullptr)) {
        return summa_make_error("cbor-tag-number - expected cbor-tag value");
    }
    *out = summa_make_scheme_integer((int64_t)num);
    return summa_success();
}

static SummaSchemeError summa_cbor_scm_tag_value([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    const SummaSchemeValue* inner = nullptr;
    if (!args || args->length != 1u || !summa_cbor_scm__is_cbor_tag_form(&args->value[0], nullptr, &inner)) {
        return summa_make_error("cbor-tag-value - expected cbor-tag value");
    }
    return summa_scheme_value_copy(out, inner);
}

static SummaSchemeError summa_cbor_scm_map([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    SummaSchemeValue list = summa_make_scheme_null();
    if (args) {
        for (size_t i = args->length; i > 0u; --i) {
            if (args->value[i - 1u].type != SummaSchemePairType) {
                summa_scheme_value_free(&list);
                return summa_make_error("cbor-map - arguments must be (key . value) pairs");
            }
            SummaSchemeValue copy = summa_make_scheme_unspecified();
            SummaSchemeError err  = summa_scheme_value_copy(&copy, &args->value[i - 1u]);
            if (err.had) {
                summa_scheme_value_free(&list);
                return err;
            }
            list = summa_scheme_pair_make(copy, list);
        }
    }
    *out = summa_scheme_pair_make(summa_make_scheme_symbol("cbor-map"), list);
    return summa_success();
}

static SummaSchemeError summa_cbor_scm_map_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("cbor-map? - expects 1 argument");
    }
    bool ok = summa_cbor_scm__is_cbor_map_form(&args->value[0]) || summa_cbor_scm__is_string_alist(&args->value[0]);
    *out    = summa_make_scheme_boolean(ok);
    return summa_success();
}

bool summa_cbor_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"cbor-encode", summa_cbor_scm_encode},
        {"cbor-decode", summa_cbor_scm_decode},
        {"cbor-diagnostic", summa_cbor_scm_diagnostic},
        {"cbor-valid?", summa_cbor_scm_valid_p},
        {"cbor-tag", summa_cbor_scm_tag},
        {"cbor-tag?", summa_cbor_scm_tag_p},
        {"cbor-tag-number", summa_cbor_scm_tag_number},
        {"cbor-tag-value", summa_cbor_scm_tag_value},
        {"cbor-map", summa_cbor_scm_map},
        {"cbor-map?", summa_cbor_scm_map_p},
    };

    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_CBOR_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_CBOR_SCHEME_IMPLEMENTATION */
