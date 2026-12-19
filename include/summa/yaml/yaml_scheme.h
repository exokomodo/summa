#ifndef SUMMA_YAML_SCHEME_H
#define SUMMA_YAML_SCHEME_H

/*
 * summa/yaml/yaml_scheme.h — (summa yaml) R7RS Scheme bindings for summa/yaml.
 *
 * Exposes:
 *   yaml-parse, yaml-parse-all, yaml-emit, yaml-valid?
 *
 * Zero external dependencies. C23.
 * Define SUMMA_YAML_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_YAML_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/yaml/yaml.h>

bool summa_yaml_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_YAML_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_YAML_SCHEME_IMPLEMENTATION
#ifndef SUMMA_YAML_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_YAML_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <string.h>

static bool summa_yaml_scm__is_sym(const SummaSchemeValue* v, const char* name) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, name) == 0;
}

static bool summa_yaml_scm__to_scheme(const SummaYamlValue* v, SummaSchemeValue* out) {
    switch (v->type) {
    case SUMMA_YAML_NULL:
        *out = summa_make_scheme_symbol("null");
        return true;
    case SUMMA_YAML_BOOL:
        *out = summa_make_scheme_boolean(v->as.b);
        return true;
    case SUMMA_YAML_INT:
        *out = summa_make_scheme_integer(v->as.i);
        return true;
    case SUMMA_YAML_FLOAT:
        *out = summa_make_scheme_floating(v->as.f);
        return true;
    case SUMMA_YAML_STRING: {
        SummaString s = summa_scheme_string_make_n(v->as.str.data ? v->as.str.data : "", v->as.str.len);
        if (!s) {
            return false;
        }
        *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = s}};
        return true;
    }
    case SUMMA_YAML_SEQ: {
        SummaList vec = summa_scheme_list_make_with_capacity(v->as.seq.len);
        if (!vec) {
            return false;
        }
        for (size_t i = 0u; i < v->as.seq.len; ++i) {
            SummaSchemeValue item = summa_make_scheme_unspecified();
            if (!summa_yaml_scm__to_scheme(&v->as.seq.items[i], &item)) {
                SummaSchemeValue wrap = summa_make_scheme_vector(vec);
                summa_scheme_value_free(&wrap);
                return false;
            }
            summa_list_push(vec, &item);
        }
        *out = summa_make_scheme_vector(vec);
        return true;
    }
    case SUMMA_YAML_MAP: {
        SummaSchemeValue list = summa_make_scheme_null();
        for (size_t i = v->as.map.len; i > 0u; --i) {
            const SummaYamlMapEntry* e  = &v->as.map.entries[i - 1u];
            SummaString              k  = summa_scheme_string_make_n(e->key ? e->key : "", e->key_len);
            SummaSchemeValue         vv = summa_make_scheme_unspecified();
            if (!k || !summa_yaml_scm__to_scheme(&e->val, &vv)) {
                if (k) {
                    SummaSchemeValue kw =
                        (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = k}};
                    summa_scheme_value_free(&kw);
                }
                summa_scheme_value_free(&vv);
                summa_scheme_value_free(&list);
                return false;
            }
            SummaSchemeValue kv = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = k}};
            list                = summa_scheme_pair_make(summa_scheme_pair_make(kv, vv), list);
        }
        *out = list;
        return true;
    }
    }
    return false;
}

static bool summa_yaml_scm__is_string_alist(const SummaSchemeValue* v) {
    if (!v || v->type != SummaSchemePairType || !v->value.pair) {
        return false;
    }
    SummaSchemeValue cur = *v;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* e = &cur.value.pair->car;
        if (e->type != SummaSchemePairType || !e->value.pair || e->value.pair->car.type != SummaSchemeStringType ||
            !e->value.pair->car.value.string.value) {
            return false;
        }
        cur = cur.value.pair->cdr;
    }
    return cur.type == SummaSchemeNullType;
}

static bool summa_yaml_scm__from_scheme(const SummaSchemeValue* sv, SummaYamlValue* out, size_t depth) {
    *out = summa_yaml_null();
    if (!sv || depth > SUMMA_YAML_DEFAULT_MAX_DEPTH) {
        return false;
    }
    switch (sv->type) {
    case SummaSchemeNullType:
        *out = summa_yaml_map();
        return true;
    case SummaSchemeSymbolType:
        if (summa_yaml_scm__is_sym(sv, "null")) {
            *out = summa_yaml_null();
            return true;
        }
        return false;
    case SummaSchemeBooleanType:
        *out = summa_yaml_bool(sv->value.boolean.value);
        return true;
    case SummaSchemeIntegerType:
        *out = summa_yaml_int(sv->value.integer.value);
        return true;
    case SummaSchemeFloatingType:
        *out = summa_yaml_float(sv->value.floating.value);
        return true;
    case SummaSchemeStringType:
        if (!sv->value.string.value) {
            return false;
        }
        *out = summa_yaml_string(sv->value.string.value->value, sv->value.string.value->length);
        return true;
    case SummaSchemeVectorType: {
        SummaList vec = sv->value.vector.value;
        if (!vec) {
            return false;
        }
        SummaYamlValue seq = summa_yaml_seq();
        for (size_t i = 0u; i < vec->length; ++i) {
            SummaYamlValue item = summa_yaml_null();
            if (!summa_yaml_scm__from_scheme(&vec->value[i], &item, depth + 1u) || !summa_yaml_seq_push(&seq, item)) {
                summa_yaml_value_free(&item);
                summa_yaml_value_free(&seq);
                return false;
            }
        }
        *out = seq;
        return true;
    }
    case SummaSchemePairType: {
        if (summa_yaml_scm__is_string_alist(sv)) {
            SummaYamlValue   map = summa_yaml_map();
            SummaSchemeValue cur = *sv;
            while (cur.type == SummaSchemePairType && cur.value.pair) {
                const SummaSchemeValue* kv = &cur.value.pair->car;
                SummaString             ks = kv->value.pair->car.value.string.value;
                SummaYamlValue          vv = summa_yaml_null();
                if (!summa_yaml_scm__from_scheme(&kv->value.pair->cdr, &vv, depth + 1u) ||
                    !summa_yaml_map_set(&map, ks->value, ks->length, vv)) {
                    summa_yaml_value_free(&vv);
                    summa_yaml_value_free(&map);
                    return false;
                }
                cur = cur.value.pair->cdr;
            }
            *out = map;
            return true;
        }
        SummaYamlValue   seq = summa_yaml_seq();
        SummaSchemeValue cur = *sv;
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            SummaYamlValue item = summa_yaml_null();
            if (!summa_yaml_scm__from_scheme(&cur.value.pair->car, &item, depth + 1u) ||
                !summa_yaml_seq_push(&seq, item)) {
                summa_yaml_value_free(&item);
                summa_yaml_value_free(&seq);
                return false;
            }
            cur = cur.value.pair->cdr;
        }
        if (cur.type != SummaSchemeNullType) {
            summa_yaml_value_free(&seq);
            return false;
        }
        *out = seq;
        return true;
    }
    default:
        return false;
    }
}

static bool summa_yaml_scm__parse_emit_opts(const SummaSchemeValue* v, SummaYamlEmitOptions* out) {
    *out                 = summa_yaml_emit_options_default();
    SummaSchemeValue cur = *v;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* kv = &cur.value.pair->car;
        if (kv->type != SummaSchemePairType || !kv->value.pair) {
            return false;
        }
        if (summa_yaml_scm__is_sym(&kv->value.pair->car, "indent") &&
            kv->value.pair->cdr.type == SummaSchemeIntegerType && kv->value.pair->cdr.value.integer.value > 0) {
            out->indent = (size_t)kv->value.pair->cdr.value.integer.value;
        } else if (summa_yaml_scm__is_sym(&kv->value.pair->car, "flow?") &&
                   kv->value.pair->cdr.type == SummaSchemeBooleanType) {
            out->flow_style = kv->value.pair->cdr.value.boolean.value;
        }
        cur = cur.value.pair->cdr;
    }
    return cur.type == SummaSchemeNullType;
}

static SummaSchemeError summa_yaml_scm_parse([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("yaml-parse - expects (string)");
    }
    SummaString             s   = args->value[0].value.string.value;
    SummaYamlValue          val = summa_yaml_null();
    SummaYamlParseErrorInfo ei  = {0};
    SummaYamlError          err = summa_yaml_parse(s->value, s->length, nullptr, &val, &ei);
    if (err != SUMMA_YAML_OK) {
        char msg[192];
        snprintf(msg,
                 sizeof(msg),
                 "yaml-parse (%zu:%zu) - %s",
                 ei.line,
                 ei.col,
                 ei.message[0] ? ei.message : summa_yaml_error_str(err));
        return summa_make_error(msg);
    }
    bool ok = summa_yaml_scm__to_scheme(&val, out);
    summa_yaml_value_free(&val);
    return ok ? summa_success() : summa_make_error("yaml-parse - out of memory");
}

static SummaSchemeError summa_yaml_scm_parse_all([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("yaml-parse-all - expects (string)");
    }
    SummaString             s      = args->value[0].value.string.value;
    SummaYamlStream         stream = {0};
    SummaYamlParseErrorInfo ei     = {0};
    SummaYamlError          err    = summa_yaml_parse_all(s->value, s->length, nullptr, &stream, &ei);
    if (err != SUMMA_YAML_OK) {
        return summa_make_error(ei.message[0] ? ei.message : summa_yaml_error_str(err));
    }
    SummaSchemeValue list = summa_make_scheme_null();
    for (size_t i = stream.count; i > 0u; --i) {
        SummaSchemeValue dv = summa_make_scheme_unspecified();
        if (!summa_yaml_scm__to_scheme(&stream.docs[i - 1u], &dv)) {
            summa_scheme_value_free(&list);
            summa_yaml_stream_free(&stream);
            return summa_make_error("yaml-parse-all - out of memory");
        }
        list = summa_scheme_pair_make(dv, list);
    }
    summa_yaml_stream_free(&stream);
    *out = list;
    return summa_success();
}

static SummaSchemeError summa_yaml_scm_emit([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            [[maybe_unused]] void*                        userdata,
                                            SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u)) {
        return summa_make_error("yaml-emit - expects (value [opts])");
    }
    SummaYamlEmitOptions opts = summa_yaml_emit_options_default();
    if (args->length == 2u && !summa_yaml_scm__parse_emit_opts(&args->value[1], &opts)) {
        return summa_make_error("yaml-emit - invalid opts alist");
    }
    SummaYamlValue val = summa_yaml_null();
    if (!summa_yaml_scm__from_scheme(&args->value[0], &val, 0u)) {
        return summa_make_error("yaml-emit - unsupported Scheme value");
    }
    SummaYamlBuffer buf = {0};
    SummaYamlError  err = summa_yaml_emit(&val, &opts, &buf);
    summa_yaml_value_free(&val);
    if (err != SUMMA_YAML_OK) {
        return summa_make_error(summa_yaml_error_str(err));
    }
    SummaString s = summa_scheme_string_make_n(buf.data ? buf.data : "", buf.len);
    summa_yaml_buffer_free(&buf);
    if (!s) {
        return summa_make_error("yaml-emit - out of memory");
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = s}};
    return summa_success();
}

static SummaSchemeError summa_yaml_scm_valid_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("yaml-valid? - expects 1 argument");
    }
    if (args->value[0].type != SummaSchemeStringType || !args->value[0].value.string.value) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    SummaString     s      = args->value[0].value.string.value;
    SummaYamlStream stream = {0};
    bool            ok     = summa_yaml_parse_all(s->value, s->length, nullptr, &stream, nullptr) == SUMMA_YAML_OK;
    summa_yaml_stream_free(&stream);
    *out = summa_make_scheme_boolean(ok);
    return summa_success();
}

bool summa_yaml_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"yaml-parse", summa_yaml_scm_parse},
        {"yaml-parse-all", summa_yaml_scm_parse_all},
        {"yaml-emit", summa_yaml_scm_emit},
        {"yaml-valid?", summa_yaml_scm_valid_p},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_YAML_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_YAML_SCHEME_IMPLEMENTATION */
