#ifndef SUMMA_MSGPACK_SCHEME_H
#define SUMMA_MSGPACK_SCHEME_H

/*
 * summa/msgpack/msgpack_scheme.h — (summa msgpack) R7RS Scheme bindings.
 *
 * Exposes:
 *   msgpack-encode, msgpack-decode, msgpack-decode-stream, msgpack-valid?,
 *   msgpack-map, msgpack-map?, msgpack-ext, msgpack-ext?,
 *   msgpack-timestamp, msgpack-timestamp?
 *
 * Zero external dependencies. C23.
 * Define SUMMA_MSGPACK_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_MSGPACK_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/msgpack/msgpack.h>

bool summa_msgpack_to_scheme(const SummaMsgpackValue* val, SummaSchemeValue* out);
bool summa_msgpack_from_scheme(const SummaSchemeValue* val, SummaMsgpackValue* out, char* err_buf, size_t err_cap);
bool summa_msgpack_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_MSGPACK_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_MSGPACK_SCHEME_IMPLEMENTATION
#ifndef SUMMA_MSGPACK_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_MSGPACK_SCHEME_IMPLEMENTATION_ONCE

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void summa_mp_scm__set_err(char* buf, size_t cap, const char* msg) {
    if (!buf || cap == 0u) {
        return;
    }
    snprintf(buf, cap, "%.160s", msg ? msg : "msgpack conversion error");
}

static bool summa_mp_scm__is_sym(const SummaSchemeValue* v, const char* name) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, name) == 0;
}

static bool summa_mp_scm__make_str(const char* s, size_t len, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", len);
    if (!ss) {
        return false;
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return true;
}

static bool summa_mp_scm__make_bv(const uint8_t* data, size_t len, SummaSchemeValue* out) {
    static const uint8_t      EMPTY[1] = {0u};
    SummaSchemeBytevectorData bv = summa_scheme_bytevector_make_from_bytes((len > 0u && data) ? data : EMPTY, len);
    if (!bv) {
        return false;
    }
    *out = summa_make_scheme_bytevector(bv);
    return true;
}

static bool summa_mp_scm__is_map_form(const SummaSchemeValue* v) {
    if (!v || v->type != SummaSchemePairType || !v->value.pair) {
        return false;
    }
    if (!summa_mp_scm__is_sym(&v->value.pair->car, "msgpack-map")) {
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
summa_mp_scm__is_ext_form(const SummaSchemeValue* v, int8_t* out_type, const uint8_t** out_data, size_t* out_len) {
    if (!v || v->type != SummaSchemePairType || !v->value.pair ||
        !summa_mp_scm__is_sym(&v->value.pair->car, "msgpack-ext")) {
        return false;
    }
    const SummaSchemeValue* n1 = &v->value.pair->cdr;
    if (n1->type != SummaSchemePairType || !n1->value.pair || n1->value.pair->car.type != SummaSchemeIntegerType) {
        return false;
    }
    int64_t t = n1->value.pair->car.value.integer.value;
    if (t < -128 || t > 127) {
        return false;
    }
    const SummaSchemeValue* n2 = &n1->value.pair->cdr;
    if (n2->type != SummaSchemePairType || !n2->value.pair || n2->value.pair->car.type != SummaSchemeBytevectorType ||
        !n2->value.pair->car.value.bytevector.value || n2->value.pair->cdr.type != SummaSchemeNullType) {
        return false;
    }
    if (out_type) {
        *out_type = (int8_t)t;
    }
    if (out_data) {
        *out_data = n2->value.pair->car.value.bytevector.value->data;
    }
    if (out_len) {
        *out_len = n2->value.pair->car.value.bytevector.value->length;
    }
    return true;
}

static bool summa_mp_scm__is_ts_form(const SummaSchemeValue* v, int64_t* out_sec, uint32_t* out_nsec) {
    if (!v || v->type != SummaSchemePairType || !v->value.pair ||
        !summa_mp_scm__is_sym(&v->value.pair->car, "msgpack-timestamp")) {
        return false;
    }
    const SummaSchemeValue* n1 = &v->value.pair->cdr;
    if (n1->type != SummaSchemePairType || !n1->value.pair || n1->value.pair->car.type != SummaSchemeIntegerType) {
        return false;
    }
    const SummaSchemeValue* n2 = &n1->value.pair->cdr;
    if (n2->type != SummaSchemePairType || !n2->value.pair || n2->value.pair->car.type != SummaSchemeIntegerType ||
        n2->value.pair->cdr.type != SummaSchemeNullType) {
        return false;
    }
    int64_t nsec = n2->value.pair->car.value.integer.value;
    if (nsec < 0 || nsec > 999999999) {
        return false;
    }
    if (out_sec) {
        *out_sec = n1->value.pair->car.value.integer.value;
    }
    if (out_nsec) {
        *out_nsec = (uint32_t)nsec;
    }
    return true;
}

bool summa_msgpack_to_scheme(const SummaMsgpackValue* val, SummaSchemeValue* out) {
    if (!val || !out) {
        return false;
    }
    switch (val->type) {
    case SUMMA_MSGPACK_NIL:
        *out = summa_make_scheme_symbol("nil");
        return true;
    case SUMMA_MSGPACK_BOOL:
        *out = summa_make_scheme_boolean(val->as.boolean);
        return true;
    case SUMMA_MSGPACK_INT:
        *out = summa_make_scheme_integer(val->as.i64);
        return true;
    case SUMMA_MSGPACK_UINT:
        if (val->as.u64 <= (uint64_t)INT64_MAX) {
            *out = summa_make_scheme_integer((int64_t)val->as.u64);
        } else {
            *out = summa_make_scheme_floating((double)val->as.u64);
        }
        return true;
    case SUMMA_MSGPACK_FLOAT32:
        *out = summa_make_scheme_floating((double)val->as.f32);
        return true;
    case SUMMA_MSGPACK_FLOAT64:
        *out = summa_make_scheme_floating(val->as.f64);
        return true;
    case SUMMA_MSGPACK_STR:
        return summa_mp_scm__make_str(val->as.str.data, val->as.str.len, out);
    case SUMMA_MSGPACK_BIN:
        return summa_mp_scm__make_bv(val->as.bin.data, val->as.bin.len, out);
    case SUMMA_MSGPACK_EXT: {
        SummaSchemeValue bv = summa_make_scheme_unspecified();
        if (!summa_mp_scm__make_bv(val->as.ext.data, val->as.ext.len, &bv)) {
            return false;
        }
        SummaSchemeValue args = summa_scheme_pair_make(bv, summa_make_scheme_null());
        args                  = summa_scheme_pair_make(summa_make_scheme_integer((int64_t)val->as.ext.type), args);
        *out                  = summa_scheme_pair_make(summa_make_scheme_symbol("msgpack-ext"), args);
        return true;
    }
    case SUMMA_MSGPACK_TIMESTAMP: {
        SummaSchemeValue args = summa_scheme_pair_make(
            summa_make_scheme_integer((int64_t)val->as.timestamp.nanoseconds), summa_make_scheme_null());
        args = summa_scheme_pair_make(summa_make_scheme_integer(val->as.timestamp.seconds), args);
        *out = summa_scheme_pair_make(summa_make_scheme_symbol("msgpack-timestamp"), args);
        return true;
    }
    case SUMMA_MSGPACK_ARRAY: {
        SummaSchemeValue list = summa_make_scheme_null();
        for (size_t i = val->as.array.count; i > 0u; --i) {
            SummaSchemeValue item = summa_make_scheme_unspecified();
            if (!summa_msgpack_to_scheme(&val->as.array.items[i - 1u], &item)) {
                summa_scheme_value_free(&list);
                return false;
            }
            list = summa_scheme_pair_make(item, list);
        }
        *out = list;
        return true;
    }
    case SUMMA_MSGPACK_MAP: {
        SummaSchemeValue list = summa_make_scheme_null();
        for (size_t i = val->as.map.count; i > 0u; --i) {
            SummaSchemeValue k = summa_make_scheme_unspecified();
            SummaSchemeValue v = summa_make_scheme_unspecified();
            if (!summa_msgpack_to_scheme(&val->as.map.entries[i - 1u].key, &k)) {
                summa_scheme_value_free(&list);
                return false;
            }
            if (!summa_msgpack_to_scheme(&val->as.map.entries[i - 1u].val, &v)) {
                summa_scheme_value_free(&k);
                summa_scheme_value_free(&list);
                return false;
            }
            list = summa_scheme_pair_make(summa_scheme_pair_make(k, v), list);
        }
        *out = summa_scheme_pair_make(summa_make_scheme_symbol("msgpack-map"), list);
        return true;
    }
    }
    return false;
}

static bool summa_mp_scm__from_rec(
    const SummaSchemeValue* val, SummaMsgpackValue* out, size_t depth, char* err_buf, size_t err_cap) {
    if (depth > 128u) {
        summa_mp_scm__set_err(err_buf, err_cap, "nesting depth limit exceeded");
        return false;
    }
    if (!val || !out) {
        summa_mp_scm__set_err(err_buf, err_cap, "invalid argument");
        return false;
    }
    if (summa_mp_scm__is_sym(val, "nil")) {
        *out = summa_msgpack_nil();
        return true;
    }
    if (val->type == SummaSchemeBooleanType) {
        *out = summa_msgpack_bool(summa_scheme_truthy(val));
        return true;
    }
    if (val->type == SummaSchemeIntegerType) {
        *out = summa_msgpack_int(val->value.integer.value);
        return true;
    }
    if (val->type == SummaSchemeFloatingType) {
        *out = summa_msgpack_float64(val->value.floating.value);
        return true;
    }
    if (val->type == SummaSchemeStringType && val->value.string.value) {
        SummaString        s  = val->value.string.value;
        SummaMsgpackStatus st = summa_msgpack_str(s->value, s->length, out);
        if (st != SUMMA_MSGPACK_OK) {
            summa_mp_scm__set_err(err_buf, err_cap, summa_msgpack_status_str(st));
            return false;
        }
        return true;
    }
    if (val->type == SummaSchemeBytevectorType && val->value.bytevector.value) {
        SummaSchemeBytevectorData bv = val->value.bytevector.value;
        SummaMsgpackStatus        st = summa_msgpack_bin(bv->data, bv->length, out);
        if (st != SUMMA_MSGPACK_OK) {
            summa_mp_scm__set_err(err_buf, err_cap, summa_msgpack_status_str(st));
            return false;
        }
        return true;
    }
    if (val->type == SummaSchemeNullType) {
        *out = summa_msgpack_array();
        return true;
    }
    if (val->type == SummaSchemePairType && val->value.pair) {
        int8_t         etype = 0;
        const uint8_t* edata = nullptr;
        size_t         elen  = 0u;
        if (summa_mp_scm__is_ext_form(val, &etype, &edata, &elen)) {
            SummaMsgpackStatus st = summa_msgpack_ext(etype, edata, elen, out);
            if (st != SUMMA_MSGPACK_OK) {
                summa_mp_scm__set_err(err_buf, err_cap, summa_msgpack_status_str(st));
                return false;
            }
            return true;
        }
        int64_t  sec  = 0;
        uint32_t nsec = 0u;
        if (summa_mp_scm__is_ts_form(val, &sec, &nsec)) {
            SummaMsgpackStatus st = summa_msgpack_timestamp(sec, nsec, out);
            if (st != SUMMA_MSGPACK_OK) {
                summa_mp_scm__set_err(err_buf, err_cap, summa_msgpack_status_str(st));
                return false;
            }
            return true;
        }
        if (summa_mp_scm__is_map_form(val)) {
            SummaMsgpackValue map = summa_msgpack_map();
            SummaSchemeValue  cur = val->value.pair->cdr;
            while (cur.type == SummaSchemePairType && cur.value.pair) {
                const SummaSchemeValue* kv = &cur.value.pair->car;
                SummaMsgpackValue       mk = {0};
                SummaMsgpackValue       mv = {0};
                if (!summa_mp_scm__from_rec(&kv->value.pair->car, &mk, depth + 1u, err_buf, err_cap)) {
                    summa_msgpack_value_free(&map);
                    return false;
                }
                if (!summa_mp_scm__from_rec(&kv->value.pair->cdr, &mv, depth + 1u, err_buf, err_cap)) {
                    summa_msgpack_value_free(&mk);
                    summa_msgpack_value_free(&map);
                    return false;
                }
                SummaMsgpackStatus st = summa_msgpack_map_set(&map, mk, mv);
                if (st != SUMMA_MSGPACK_OK) {
                    summa_msgpack_value_free(&mk);
                    summa_msgpack_value_free(&mv);
                    summa_msgpack_value_free(&map);
                    summa_mp_scm__set_err(err_buf, err_cap, summa_msgpack_status_str(st));
                    return false;
                }
                cur = cur.value.pair->cdr;
            }
            *out = map;
            return true;
        }

        /* Otherwise treat as a proper array list */
        SummaMsgpackValue arr = summa_msgpack_array();
        SummaSchemeValue  cur = *val;
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            SummaMsgpackValue item = {0};
            if (!summa_mp_scm__from_rec(&cur.value.pair->car, &item, depth + 1u, err_buf, err_cap)) {
                summa_msgpack_value_free(&arr);
                return false;
            }
            SummaMsgpackStatus st = summa_msgpack_array_push(&arr, item);
            if (st != SUMMA_MSGPACK_OK) {
                summa_msgpack_value_free(&item);
                summa_msgpack_value_free(&arr);
                summa_mp_scm__set_err(err_buf, err_cap, summa_msgpack_status_str(st));
                return false;
            }
            cur = cur.value.pair->cdr;
        }
        if (cur.type != SummaSchemeNullType) {
            summa_msgpack_value_free(&arr);
            summa_mp_scm__set_err(err_buf, err_cap, "improper list is not valid MessagePack");
            return false;
        }
        *out = arr;
        return true;
    }

    summa_mp_scm__set_err(err_buf, err_cap, "unsupported Scheme value for MessagePack");
    return false;
}

bool summa_msgpack_from_scheme(const SummaSchemeValue* val, SummaMsgpackValue* out, char* err_buf, size_t err_cap) {
    return summa_mp_scm__from_rec(val, out, 0u, err_buf, err_cap);
}

static SummaSchemeError summa_mp_scm_encode([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("msgpack-encode - expects (value)");
    }
    SummaMsgpackValue mv      = {0};
    char              eb[200] = {0};
    if (!summa_msgpack_from_scheme(&args->value[0], &mv, eb, sizeof(eb))) {
        char msg[256];
        snprintf(msg, sizeof(msg), "msgpack-encode - %.160s", eb);
        return summa_make_error(msg);
    }
    SummaMsgpackBuffer buf = {0};
    SummaMsgpackStatus st  = summa_msgpack_encode(&mv, &buf);
    summa_msgpack_value_free(&mv);
    if (st != SUMMA_MSGPACK_OK) {
        char msg[256];
        snprintf(msg, sizeof(msg), "msgpack-encode - %.128s", summa_msgpack_status_str(st));
        return summa_make_error(msg);
    }
    bool ok = summa_mp_scm__make_bv(buf.data, buf.len, out);
    summa_msgpack_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("msgpack-encode - out of memory");
}

static SummaSchemeError summa_mp_scm_decode([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeBytevectorType ||
        !args->value[0].value.bytevector.value) {
        return summa_make_error("msgpack-decode - expects (bytevector)");
    }
    SummaSchemeBytevectorData bv = args->value[0].value.bytevector.value;
    SummaMsgpackValue         mv = {0};
    SummaMsgpackStatus        st = summa_msgpack_decode(bv->data, bv->length, &mv, nullptr);
    if (st != SUMMA_MSGPACK_OK) {
        char msg[256];
        snprintf(msg, sizeof(msg), "msgpack-decode - %.128s", summa_msgpack_status_str(st));
        return summa_make_error(msg);
    }
    bool ok = summa_msgpack_to_scheme(&mv, out);
    summa_msgpack_value_free(&mv);
    return ok ? summa_success() : summa_make_error("msgpack-decode - out of memory");
}

static SummaSchemeError summa_mp_scm_decode_stream([[maybe_unused]] const SummaSchemeEnvironment env,
                                                   const SummaList                               args,
                                                   [[maybe_unused]] void*                        userdata,
                                                   SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeBytevectorType ||
        !args->value[0].value.bytevector.value) {
        return summa_make_error("msgpack-decode-stream - expects (bytevector)");
    }
    SummaSchemeBytevectorData bv    = args->value[0].value.bytevector.value;
    SummaMsgpackValue*        items = nullptr;
    size_t                    count = 0u;
    size_t                    cap   = 0u;
    size_t                    pos   = 0u;
    while (pos < bv->length) {
        SummaMsgpackValue  mv       = {0};
        size_t             consumed = 0u;
        SummaMsgpackStatus st       = summa_msgpack_decode(bv->data + pos, bv->length - pos, &mv, &consumed);
        if (st != SUMMA_MSGPACK_OK || consumed == 0u) {
            summa_msgpack_value_free(&mv);
            for (size_t i = 0u; i < count; ++i) {
                summa_msgpack_value_free(&items[i]);
            }
            free(items);
            char msg[256];
            snprintf(msg, sizeof(msg), "msgpack-decode-stream - %.128s", summa_msgpack_status_str(st));
            return summa_make_error(msg);
        }
        if (count == cap) {
            size_t             ncap  = cap == 0u ? 8u : cap * 2u;
            SummaMsgpackValue* grown = (SummaMsgpackValue*)realloc(items, ncap * sizeof(SummaMsgpackValue));
            if (!grown) {
                summa_msgpack_value_free(&mv);
                for (size_t i = 0u; i < count; ++i) {
                    summa_msgpack_value_free(&items[i]);
                }
                free(items);
                return summa_make_error("msgpack-decode-stream - out of memory");
            }
            items = grown;
            cap   = ncap;
        }
        items[count++] = mv;
        pos += consumed;
    }

    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t i = count; i > 0u; --i) {
        SummaSchemeValue sv = summa_make_scheme_unspecified();
        if (!summa_msgpack_to_scheme(&items[i - 1u], &sv)) {
            summa_scheme_value_free(&list);
            for (size_t j = 0u; j < count; ++j) {
                summa_msgpack_value_free(&items[j]);
            }
            free(items);
            return summa_make_error("msgpack-decode-stream - out of memory");
        }
        list = summa_scheme_pair_make(sv, list);
    }
    for (size_t i = 0u; i < count; ++i) {
        summa_msgpack_value_free(&items[i]);
    }
    free(items);
    *out = list;
    return summa_success();
}

static SummaSchemeError summa_mp_scm_valid_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeBytevectorType ||
        !args->value[0].value.bytevector.value) {
        return summa_make_error("msgpack-valid? - expects (bytevector)");
    }
    SummaSchemeBytevectorData bv = args->value[0].value.bytevector.value;
    *out                         = summa_make_scheme_boolean(summa_msgpack_validate(bv->data, bv->length));
    return summa_success();
}

static SummaSchemeError summa_mp_scm_map([[maybe_unused]] const SummaSchemeEnvironment env,
                                         const SummaList                               args,
                                         [[maybe_unused]] void*                        userdata,
                                         SummaSchemeValue*                             out) {
    if (!args) {
        return summa_make_error("msgpack-map - invalid args");
    }
    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t i = args->length; i > 0u; --i) {
        if (args->value[i - 1u].type != SummaSchemePairType) {
            summa_scheme_value_free(&list);
            return summa_make_error("msgpack-map - expects (key . value) pairs");
        }
        SummaSchemeValue copy = summa_make_scheme_unspecified();
        SummaSchemeError err  = summa_scheme_value_copy(&copy, &args->value[i - 1u]);
        if (err.had) {
            summa_scheme_value_free(&list);
            return err;
        }
        list = summa_scheme_pair_make(copy, list);
    }
    *out = summa_scheme_pair_make(summa_make_scheme_symbol("msgpack-map"), list);
    return summa_success();
}

static SummaSchemeError summa_mp_scm_map_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("msgpack-map? - expects 1 argument");
    }
    *out = summa_make_scheme_boolean(summa_mp_scm__is_map_form(&args->value[0]));
    return summa_success();
}

static SummaSchemeError summa_mp_scm_ext([[maybe_unused]] const SummaSchemeEnvironment env,
                                         const SummaList                               args,
                                         [[maybe_unused]] void*                        userdata,
                                         SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[0].type != SummaSchemeIntegerType ||
        args->value[1].type != SummaSchemeBytevectorType || !args->value[1].value.bytevector.value) {
        return summa_make_error("msgpack-ext - expects (int8-type bytevector)");
    }
    int64_t t = args->value[0].value.integer.value;
    if (t < -128 || t > 127) {
        return summa_make_error("msgpack-ext - type must be in [-128, 127]");
    }
    SummaSchemeValue bv_copy = summa_make_scheme_unspecified();
    SummaSchemeError err     = summa_scheme_value_copy(&bv_copy, &args->value[1]);
    if (err.had) {
        return err;
    }
    SummaSchemeValue rest = summa_scheme_pair_make(bv_copy, summa_make_scheme_null());
    rest                  = summa_scheme_pair_make(summa_make_scheme_integer(t), rest);
    *out                  = summa_scheme_pair_make(summa_make_scheme_symbol("msgpack-ext"), rest);
    return summa_success();
}

static SummaSchemeError summa_mp_scm_ext_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("msgpack-ext? - expects 1 argument");
    }
    *out = summa_make_scheme_boolean(summa_mp_scm__is_ext_form(&args->value[0], nullptr, nullptr, nullptr));
    return summa_success();
}

static SummaSchemeError summa_mp_scm_timestamp([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 2u || args->value[0].type != SummaSchemeIntegerType ||
        args->value[1].type != SummaSchemeIntegerType) {
        return summa_make_error("msgpack-timestamp - expects (seconds nanoseconds)");
    }
    int64_t sec  = args->value[0].value.integer.value;
    int64_t nsec = args->value[1].value.integer.value;
    if (nsec < 0 || nsec > 999999999) {
        return summa_make_error("msgpack-timestamp - nanoseconds must be in [0, 999999999]");
    }
    SummaSchemeValue rest = summa_scheme_pair_make(summa_make_scheme_integer(nsec), summa_make_scheme_null());
    rest                  = summa_scheme_pair_make(summa_make_scheme_integer(sec), rest);
    *out                  = summa_scheme_pair_make(summa_make_scheme_symbol("msgpack-timestamp"), rest);
    return summa_success();
}

static SummaSchemeError summa_mp_scm_timestamp_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("msgpack-timestamp? - expects 1 argument");
    }
    *out = summa_make_scheme_boolean(summa_mp_scm__is_ts_form(&args->value[0], nullptr, nullptr));
    return summa_success();
}

bool summa_msgpack_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"msgpack-encode", summa_mp_scm_encode},
        {"msgpack-decode", summa_mp_scm_decode},
        {"msgpack-decode-stream", summa_mp_scm_decode_stream},
        {"msgpack-valid?", summa_mp_scm_valid_p},
        {"msgpack-map", summa_mp_scm_map},
        {"msgpack-map?", summa_mp_scm_map_p},
        {"msgpack-ext", summa_mp_scm_ext},
        {"msgpack-ext?", summa_mp_scm_ext_p},
        {"msgpack-timestamp", summa_mp_scm_timestamp},
        {"msgpack-timestamp?", summa_mp_scm_timestamp_p},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_MSGPACK_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_MSGPACK_SCHEME_IMPLEMENTATION */
