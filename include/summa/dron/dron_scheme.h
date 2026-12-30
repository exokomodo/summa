#ifndef SUMMA_DRON_SCHEME_H
#define SUMMA_DRON_SCHEME_H

/*
 * summa/dron/dron_scheme.h — (summa dron) R7RS Scheme bindings.
 *
 * Exposes:
 *   dron-parse, dron-format, dron-encode, dron-decode, dron-read-file, dron-write-file,
 *   dron-nil, dron-nil?, dron-keyword, dron-keyword?, dron-keyword-name,
 *   dron-ref, dron-ref?, dron-ref-name, dron-map, dron-map?, dron-map-entries, dron-map-ref,
 *   dron-tagged, dron-tagged?, dron-tagged-tag, dron-tagged-value
 *
 * Booleans, numbers, strings, bytevectors, symbols, and lists are themselves. The types Scheme lacks are
 * vectors led by a symbol, which no DRON list can be mistaken for: #(dron-nil), #(dron-keyword name),
 * #(dron-ref name), #(dron-map ((key . value) ...)), and #(dron-tagged tag value).
 *
 * Zero external dependencies. C23.
 * Define SUMMA_DRON_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_DRON_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/dron/dron.h>

bool summa_dron_to_scheme(const SummaDron* val, SummaSchemeValue* out, char* err_buf, size_t err_cap);
bool summa_dron_from_scheme(const SummaSchemeValue* val, SummaDron* out, char* err_buf, size_t err_cap);
bool summa_dron_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_DRON_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_DRON_SCHEME_IMPLEMENTATION
#ifndef SUMMA_DRON_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_DRON_SCHEME_IMPLEMENTATION_ONCE

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* summa_make_error keeps the pointer, so the message must outlive the call that made it. */
static _Thread_local char SUMMA_DRON_SCM__ERR[768];

static SummaSchemeError summa_dron_scm__err(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(SUMMA_DRON_SCM__ERR, sizeof(SUMMA_DRON_SCM__ERR), fmt, args);
    va_end(args);
    return summa_make_error(SUMMA_DRON_SCM__ERR);
}

static SummaSchemeError summa_dron_scm__dron_err(const char* who, const char* path, const SummaDronError* err) {
    char text[192];
    summa_dron_error_describe(err, text, sizeof(text));
    return path ? summa_dron_scm__err("%s - %.400s: %s", who, path, text) : summa_dron_scm__err("%s - %s", who, text);
}

/* Always false, so that a failing conversion can return it. */
static bool summa_dron_scm__fail(char* buf, size_t cap, const char* fmt, ...) {
    if (buf && cap > 0u) {
        va_list args;
        va_start(args, fmt);
        vsnprintf(buf, cap, fmt, args);
        va_end(args);
    }
    return false;
}

/* ── Tagged vectors ───────────────────────────────────────────────────────── */

/* The elements after the leading symbol when `v` is #(name element ...) with `count` of them. */
static const SummaSchemeValue* summa_dron_scm__form(const SummaSchemeValue* v, const char* name, size_t count) {
    if (v->type != SummaSchemeVectorType || !v->value.vector.value || v->value.vector.value->length != count + 1u) {
        return nullptr;
    }
    const SummaSchemeValue* const items = v->value.vector.value->value;
    if (items[0].type != SummaSchemeSymbolType || strcmp(items[0].value.symbol.value->value, name) != 0) {
        return nullptr;
    }
    return items + 1;
}

/* Takes ownership of `a` and `b`. */
static SummaSchemeValue
summa_dron_scm__make_form(const char* name, size_t count, SummaSchemeValue a, SummaSchemeValue b) {
    const SummaSchemeValue items[] = {summa_make_scheme_symbol(name), a, b};
    return summa_make_scheme_vector(summa_scheme_list_make(items, count + 1u));
}

/* ── DRON to Scheme ───────────────────────────────────────────────────────── */

/* Scheme symbols are C strings, so a name with a NUL inside would come back shortened. */
static bool
summa_dron_scm__symbol(const char* name, size_t len, SummaSchemeValue* out, char* err_buf, size_t err_cap) {
    if (memchr(name, '\0', len)) {
        return summa_dron_scm__fail(err_buf, err_cap, "a name cannot contain a NUL byte");
    }
    *out = summa_make_scheme_symbol(name); /* dron.h keeps names NUL-terminated */
    return true;
}

bool summa_dron_to_scheme(const SummaDron* val, SummaSchemeValue* out, char* err_buf, size_t err_cap) {
    const SummaSchemeValue none = summa_make_scheme_unspecified();
    SummaSchemeValue       a    = summa_make_scheme_null();
    SummaSchemeValue       b    = none;
    switch (val->type) {
    case SummaDronNil:
        *out = summa_dron_scm__make_form("dron-nil", 0u, none, none);
        return true;
    case SummaDronBool:
        *out = summa_make_scheme_boolean(val->as.boolean);
        return true;
    case SummaDronInt:
        *out = summa_make_scheme_integer(val->as.integer);
        return true;
    case SummaDronFloat:
        *out = summa_make_scheme_floating(val->as.floating);
        return true;
    case SummaDronString:
        *out = (SummaSchemeValue){
            .type         = SummaSchemeStringType,
            .value.string = {.value = summa_scheme_string_make_n(val->as.slice.data, val->as.slice.len)},
        };
        return true;
    case SummaDronBytes:
        *out = summa_make_scheme_bytevector(
            summa_scheme_bytevector_make_from_bytes((const uint8_t*)val->as.slice.data, val->as.slice.len));
        return true;
    case SummaDronSymbol:
        return summa_dron_scm__symbol(val->as.slice.data, val->as.slice.len, out, err_buf, err_cap);
    case SummaDronKeyword:
    case SummaDronRef:
        if (!summa_dron_scm__symbol(val->as.slice.data, val->as.slice.len, &a, err_buf, err_cap)) {
            return false;
        }
        *out = summa_dron_scm__make_form(val->type == SummaDronKeyword ? "dron-keyword" : "dron-ref", 1u, a, none);
        return true;
    case SummaDronList:
        for (size_t i = val->as.list.len; i > 0u; --i) {
            if (!summa_dron_to_scheme(&val->as.list.items[i - 1u], &b, err_buf, err_cap)) {
                summa_scheme_value_free(&a);
                return false;
            }
            a = summa_scheme_pair_make(b, a);
        }
        *out = a;
        return true;
    case SummaDronMap:
        for (size_t i = val->as.map.len; i > 0u; --i) {
            SummaSchemeValue key = none;
            if (!summa_dron_to_scheme(&val->as.map.entries[i - 1u].key, &key, err_buf, err_cap)) {
                summa_scheme_value_free(&a);
                return false;
            }
            if (!summa_dron_to_scheme(&val->as.map.entries[i - 1u].value, &b, err_buf, err_cap)) {
                summa_scheme_value_free(&key);
                summa_scheme_value_free(&a);
                return false;
            }
            a = summa_scheme_pair_make(summa_scheme_pair_make(key, b), a);
        }
        *out = summa_dron_scm__make_form("dron-map", 1u, a, none);
        return true;
    case SummaDronTagged:
        if (!summa_dron_scm__symbol(val->as.tagged.tag, val->as.tagged.tag_len, &a, err_buf, err_cap) ||
            !summa_dron_to_scheme(val->as.tagged.inner, &b, err_buf, err_cap)) {
            return false;
        }
        *out = summa_dron_scm__make_form("dron-tagged", 2u, a, b);
        return true;
    }
    return summa_dron_scm__fail(err_buf, err_cap, "unknown DRON value type");
}

/* ── Scheme to DRON ───────────────────────────────────────────────────────── */

static bool summa_dron_scm__check_list(const SummaSchemeValue* list, char* err_buf, size_t err_cap) {
    const SummaSchemeValue* slow = list; /* moves at half the speed of `cur`, so a cycle makes them meet */
    size_t                  i    = 0u;
    for (const SummaSchemeValue* cur = list; cur->type != SummaSchemeNullType; cur = &cur->value.pair->cdr, i++) {
        if (cur->type != SummaSchemePairType) {
            return summa_dron_scm__fail(err_buf, err_cap, "an improper list has no DRON form");
        }
        if (i > 0u && i % 2u == 0u) {
            slow = &slow->value.pair->cdr;
        }
        if (i > 0u && cur->value.pair == slow->value.pair) {
            return summa_dron_scm__fail(err_buf, err_cap, "a circular list has no DRON form");
        }
    }
    return true;
}

static bool summa_dron_scm__own(SummaDron made, SummaDronType want, SummaDron* out, char* err_buf, size_t err_cap) {
    if (made.type != want) {
        return summa_dron_scm__fail(err_buf, err_cap, "out of memory");
    }
    *out = made;
    return true;
}

/* On failure `out` is untouched. */
static bool
summa_dron_scm__from(const SummaSchemeValue* val, SummaDron* out, size_t depth, char* err_buf, size_t err_cap) {
    if (depth > SUMMA_DRON_MAX_DEPTH) {
        return summa_dron_scm__fail(err_buf, err_cap, "maximum nesting depth exceeded");
    }
    const SummaSchemeValue* form = nullptr;
    switch (val->type) {
    case SummaSchemeBooleanType:
        *out = summa_dron_make_bool(val->value.boolean.value);
        return true;
    case SummaSchemeIntegerType:
        *out = summa_dron_make_int(val->value.integer.value);
        return true;
    case SummaSchemeBigIntType:
        return summa_dron_scm__fail(err_buf, err_cap, "an integer does not fit in 64-bit signed range");
    case SummaSchemeFloatingType:
        *out = summa_dron_make_float(val->value.floating.value);
        return true;
    case SummaSchemeStringType: {
        const SummaString s = val->value.string.value;
        return summa_dron_scm__own(
            summa_dron_make_string_len(s->value, s->length), SummaDronString, out, err_buf, err_cap);
    }
    case SummaSchemeBytevectorType: {
        const SummaSchemeBytevectorData bv = val->value.bytevector.value;
        return summa_dron_scm__own(summa_dron_make_bytes(bv->data, bv->length), SummaDronBytes, out, err_buf, err_cap);
    }
    case SummaSchemeSymbolType:
        return summa_dron_scm__own(
            summa_dron_make_symbol(val->value.symbol.value->value), SummaDronSymbol, out, err_buf, err_cap);
    case SummaSchemeNullType:
    case SummaSchemePairType: {
        if (!summa_dron_scm__check_list(val, err_buf, err_cap)) {
            return false;
        }
        SummaDron list = summa_dron_make_list();
        for (const SummaSchemeValue* cur = val; cur->type == SummaSchemePairType; cur = &cur->value.pair->cdr) {
            SummaDron item = summa_dron_make_nil();
            if (!summa_dron_scm__from(&cur->value.pair->car, &item, depth + 1u, err_buf, err_cap)) {
                summa_dron_free(&list);
                return false;
            }
            if (!summa_dron_list_push(&list, item)) {
                summa_dron_free(&item);
                summa_dron_free(&list);
                return summa_dron_scm__fail(err_buf, err_cap, "out of memory");
            }
        }
        *out = list;
        return true;
    }
    case SummaSchemeVectorType:
        if (summa_dron_scm__form(val, "dron-nil", 0u)) {
            *out = summa_dron_make_nil();
            return true;
        }
        if ((form = summa_dron_scm__form(val, "dron-keyword", 1u)) && form->type == SummaSchemeSymbolType) {
            return summa_dron_scm__own(
                summa_dron_make_keyword(form->value.symbol.value->value), SummaDronKeyword, out, err_buf, err_cap);
        }
        if ((form = summa_dron_scm__form(val, "dron-ref", 1u)) && form->type == SummaSchemeSymbolType) {
            return summa_dron_scm__own(
                summa_dron_make_ref(form->value.symbol.value->value), SummaDronRef, out, err_buf, err_cap);
        }
        if ((form = summa_dron_scm__form(val, "dron-tagged", 2u)) && form->type == SummaSchemeSymbolType) {
            SummaDron inner = summa_dron_make_nil();
            return summa_dron_scm__from(&form[1], &inner, depth + 1u, err_buf, err_cap) &&
                   summa_dron_scm__own(summa_dron_make_tagged(form->value.symbol.value->value, inner),
                                       SummaDronTagged,
                                       out,
                                       err_buf,
                                       err_cap);
        }
        if ((form = summa_dron_scm__form(val, "dron-map", 1u))) {
            if (!summa_dron_scm__check_list(form, err_buf, err_cap)) {
                return false;
            }
            SummaDron map = summa_dron_make_map();
            for (const SummaSchemeValue* cur = form; cur->type == SummaSchemePairType; cur = &cur->value.pair->cdr) {
                const SummaSchemeValue* const entry = &cur->value.pair->car;
                if (entry->type != SummaSchemePairType) {
                    summa_dron_free(&map);
                    return summa_dron_scm__fail(err_buf, err_cap, "dron-map entries must be (key . value) pairs");
                }
                SummaDron k = summa_dron_make_nil();
                SummaDron v = summa_dron_make_nil();
                if (!summa_dron_scm__from(&entry->value.pair->car, &k, depth + 1u, err_buf, err_cap) ||
                    !summa_dron_scm__from(&entry->value.pair->cdr, &v, depth + 1u, err_buf, err_cap)) {
                    summa_dron_free(&k);
                    summa_dron_free(&map);
                    return false;
                }
                const size_t before = map.as.map.len;
                if (!summa_dron_map_set(&map, k, v)) {
                    summa_dron_free(&k);
                    summa_dron_free(&v);
                    summa_dron_free(&map);
                    return summa_dron_scm__fail(err_buf, err_cap, "out of memory");
                }
                if (map.as.map.len == before) {
                    char shown[80] = {};
                    summa_dron_free(&map);
                    summa_scheme_format_value(&entry->value.pair->car, shown, sizeof(shown), false);
                    return summa_dron_scm__fail(err_buf, err_cap, "duplicate map key %s", shown);
                }
            }
            *out = map;
            return true;
        }
        return summa_dron_scm__fail(err_buf,
                                    err_cap,
                                    "a vector has no DRON form unless dron-nil, dron-keyword, dron-ref, dron-map, or "
                                    "dron-tagged made it; use a list");
    default:
        return summa_dron_scm__fail(err_buf, err_cap, "a %s has no DRON form", summa_scheme_value_type_name(val));
    }
}

bool summa_dron_from_scheme(const SummaSchemeValue* val, SummaDron* out, char* err_buf, size_t err_cap) {
    return summa_dron_scm__from(val, out, 0u, err_buf, err_cap);
}

/* ── Codecs and files ─────────────────────────────────────────────────────── */

/* Consumes `res`. */
static SummaSchemeError
summa_dron_scm__finish_read(const char* who, const char* path, SummaDronResult res, SummaSchemeValue* out) {
    if (!res.ok) {
        return summa_dron_scm__dron_err(who, path, &res.error);
    }
    char       text[192] = {};
    const bool ok        = summa_dron_to_scheme(&res.value, out, text, sizeof(text));
    summa_dron_free(&res.value);
    return ok ? summa_success() : summa_dron_scm__err("%s - %s", who, text);
}

static bool summa_dron_scm__is_path(const SummaSchemeValue* v) {
    return v->type == SummaSchemeStringType && strlen(v->value.string.value->value) == v->value.string.value->length;
}

static SummaSchemeError summa_dron_scm_parse([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (args->length != 1u || args->value[0].type != SummaSchemeStringType) {
        return summa_make_error("dron-parse - expects (string)");
    }
    const SummaString s = args->value[0].value.string.value;
    return summa_dron_scm__finish_read("dron-parse", nullptr, summa_dron_parse_text(s->value, s->length), out);
}

static SummaSchemeError summa_dron_scm_decode([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (args->length != 1u || args->value[0].type != SummaSchemeBytevectorType) {
        return summa_make_error("dron-decode - expects (bytevector)");
    }
    const SummaSchemeBytevectorData bv = args->value[0].value.bytevector.value;
    return summa_dron_scm__finish_read("dron-decode", nullptr, summa_dron_decode_binary(bv->data, bv->length), out);
}

static SummaSchemeError summa_dron_scm_read_file([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (args->length != 1u || !summa_dron_scm__is_path(&args->value[0])) {
        return summa_make_error("dron-read-file - expects (path)");
    }
    const char* const path = args->value[0].value.string.value->value;
    return summa_dron_scm__finish_read("dron-read-file", path, summa_dron_read_file(path), out);
}

static SummaSchemeError summa_dron_scm_format([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (args->length < 1u || args->length > 2u) {
        return summa_make_error("dron-format - expects (value [pretty?])");
    }
    char      text[192] = {};
    SummaDron val       = summa_dron_make_nil();
    if (!summa_dron_from_scheme(&args->value[0], &val, text, sizeof(text))) {
        return summa_dron_scm__err("dron-format - %s", text);
    }
    const SummaDronError names = summa_dron_check_names(&val);
    if (names.code != SummaDronOk) {
        summa_dron_free(&val);
        return summa_dron_scm__dron_err("dron-format", nullptr, &names);
    }
    SummaDronBytesResult res =
        summa_dron_format_text(&val, args->length == 2u && summa_scheme_truthy(&args->value[1]));
    summa_dron_free(&val);
    if (!res.ok) {
        return summa_dron_scm__dron_err("dron-format", nullptr, &res.error);
    }
    *out = (SummaSchemeValue){
        .type         = SummaSchemeStringType,
        .value.string = {.value = summa_scheme_string_make_n((const char*)res.buffer.data, res.buffer.len)},
    };
    summa_dron_buffer_free(&res.buffer);
    return summa_success();
}

static SummaSchemeError summa_dron_scm_encode([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (args->length != 1u) {
        return summa_make_error("dron-encode - expects (value)");
    }
    char      text[192] = {};
    SummaDron val       = summa_dron_make_nil();
    if (!summa_dron_from_scheme(&args->value[0], &val, text, sizeof(text))) {
        return summa_dron_scm__err("dron-encode - %s", text);
    }
    SummaDronBytesResult res = summa_dron_encode_binary(&val);
    summa_dron_free(&val);
    if (!res.ok) {
        return summa_dron_scm__dron_err("dron-encode", nullptr, &res.error);
    }
    *out = summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(res.buffer.data, res.buffer.len));
    summa_dron_buffer_free(&res.buffer);
    return summa_success();
}

static SummaSchemeError summa_dron_scm_write_file([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    if (args->length != 2u || !summa_dron_scm__is_path(&args->value[0])) {
        return summa_make_error("dron-write-file - expects (path value)");
    }
    const char* const path      = args->value[0].value.string.value->value;
    char              text[192] = {};
    SummaDron         val       = summa_dron_make_nil();
    if (!summa_dron_from_scheme(&args->value[1], &val, text, sizeof(text))) {
        return summa_dron_scm__err("dron-write-file - %s", text);
    }
    SummaDronError err = {};
    const bool     ok  = summa_dron_write_file(path, &val, &err);
    summa_dron_free(&val);
    if (!ok) {
        return summa_dron_scm__dron_err("dron-write-file", path, &err);
    }
    *out = summa_make_scheme_unspecified();
    return summa_success();
}

/* ── Forms ────────────────────────────────────────────────────────────────── */

/* One row per form. `userdata` of the natives below points at a row. */
typedef struct {
    const char* form;
    size_t      count;
    const char* make;
    const char* pred;
    const char* get[2]; /* accessor of each element, or null */
} SummaDronScmForm;

static const SummaDronScmForm SUMMA_DRON_SCM__FORMS[] = {
    {"dron-nil", 0u, "dron-nil", "dron-nil?", {}},
    {"dron-keyword", 1u, "dron-keyword", "dron-keyword?", {"dron-keyword-name"}},
    {"dron-ref", 1u, "dron-ref", "dron-ref?", {"dron-ref-name"}},
    {"dron-map", 1u, nullptr, "dron-map?", {"dron-map-entries"}},
    {"dron-tagged", 2u, "dron-tagged", "dron-tagged?", {"dron-tagged-tag", "dron-tagged-value"}},
};

static SummaSchemeError summa_dron_scm_make([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            void*                                         userdata,
                                            SummaSchemeValue*                             out) {
    const SummaDronScmForm* const f = userdata;
    if (args->length != f->count) {
        return summa_dron_scm__err("%s - expects %zu argument%s", f->make, f->count, f->count == 1u ? "" : "s");
    }
    SummaSchemeValue items[2] = {};
    if (f->count > 0u) {
        const SummaSchemeValue* const name = &args->value[0];
        if (name->type == SummaSchemeSymbolType) {
            items[0] = summa_make_scheme_symbol_name(name->value.symbol.value);
        } else if (name->type == SummaSchemeStringType) {
            char text[64] = {};
            if (!summa_dron_scm__symbol(name->value.string.value->value,
                                        name->value.string.value->length,
                                        &items[0],
                                        text,
                                        sizeof(text))) {
                return summa_dron_scm__err("%s - %s", f->make, text);
            }
        } else {
            return summa_dron_scm__err("%s - the name must be a symbol or string", f->make);
        }
    }
    if (f->count > 1u) {
        const SummaSchemeError err = summa_scheme_value_copy(&items[1], &args->value[1]);
        if (err.had) {
            return err;
        }
    }
    *out = summa_dron_scm__make_form(f->form, f->count, items[0], items[1]);
    return summa_success();
}

static SummaSchemeError summa_dron_scm_pred([[maybe_unused]] const SummaSchemeEnvironment env,
                                            const SummaList                               args,
                                            void*                                         userdata,
                                            SummaSchemeValue*                             out) {
    const SummaDronScmForm* const f = userdata;
    if (args->length != 1u) {
        return summa_dron_scm__err("%s - expects 1 argument", f->pred);
    }
    *out = summa_make_scheme_boolean(summa_dron_scm__form(&args->value[0], f->form, f->count) != nullptr);
    return summa_success();
}

static SummaSchemeError
summa_dron_scm__get(const SummaList args, const SummaDronScmForm* f, size_t index, SummaSchemeValue* out) {
    const SummaSchemeValue* const items =
        args->length == 1u ? summa_dron_scm__form(&args->value[0], f->form, f->count) : nullptr;
    if (!items) {
        return summa_dron_scm__err("%s - expects a %s", f->get[index], f->form);
    }
    return summa_scheme_value_copy(out, &items[index]);
}

static SummaSchemeError summa_dron_scm_get_first([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 void*                                         userdata,
                                                 SummaSchemeValue*                             out) {
    return summa_dron_scm__get(args, userdata, 0u, out);
}

static SummaSchemeError summa_dron_scm_get_second([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  void*                                         userdata,
                                                  SummaSchemeValue*                             out) {
    return summa_dron_scm__get(args, userdata, 1u, out);
}

static SummaSchemeError summa_dron_scm_map([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    SummaSchemeValue entries = summa_make_scheme_null();
    for (size_t i = args->length; i > 0u; --i) {
        if (args->value[i - 1u].type != SummaSchemePairType) {
            summa_scheme_value_free(&entries);
            return summa_make_error("dron-map - expects (key . value) pairs");
        }
        SummaSchemeValue       copy = summa_make_scheme_unspecified();
        const SummaSchemeError err  = summa_scheme_value_copy(&copy, &args->value[i - 1u]);
        if (err.had) {
            summa_scheme_value_free(&entries);
            return err;
        }
        entries = summa_scheme_pair_make(copy, entries);
    }
    *out = summa_dron_scm__make_form("dron-map", 1u, entries, summa_make_scheme_unspecified());
    return summa_success();
}

static SummaSchemeError summa_dron_scm_map_ref([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    const SummaSchemeValue* const entries =
        args->length == 2u || args->length == 3u ? summa_dron_scm__form(&args->value[0], "dron-map", 1u) : nullptr;
    char text[64] = {};
    if (!entries || !summa_dron_scm__check_list(entries, text, sizeof(text))) {
        return summa_make_error("dron-map-ref - expects (dron-map key [default])");
    }
    for (const SummaSchemeValue* cur = entries; cur->type == SummaSchemePairType; cur = &cur->value.pair->cdr) {
        const SummaSchemeValue* const entry = &cur->value.pair->car;
        if (entry->type == SummaSchemePairType &&
            summa_scheme_value_equals(&entry->value.pair->car, &args->value[1])) {
            return summa_scheme_value_copy(out, &entry->value.pair->cdr);
        }
    }
    if (args->length == 3u) {
        return summa_scheme_value_copy(out, &args->value[2]);
    }
    *out = summa_make_scheme_boolean(false);
    return summa_success();
}

bool summa_dron_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"dron-parse", summa_dron_scm_parse},
        {"dron-format", summa_dron_scm_format},
        {"dron-encode", summa_dron_scm_encode},
        {"dron-decode", summa_dron_scm_decode},
        {"dron-read-file", summa_dron_scm_read_file},
        {"dron-write-file", summa_dron_scm_write_file},
        {"dron-map", summa_dron_scm_map},
        {"dron-map-ref", summa_dron_scm_map_ref},
    };
    bool ok = true;
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        ok = ok && !summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr).had;
    }
    for (size_t i = 0u; i < sizeof(SUMMA_DRON_SCM__FORMS) / sizeof(SUMMA_DRON_SCM__FORMS[0]); ++i) {
        const SummaDronScmForm* const f  = &SUMMA_DRON_SCM__FORMS[i];
        void* const                   ud = (void*)f;
        ok = ok && (!f->make || !summa_scheme_environment_define_native(env, f->make, summa_dron_scm_make, ud).had);
        ok = ok && !summa_scheme_environment_define_native(env, f->pred, summa_dron_scm_pred, ud).had;
        ok = ok &&
             (!f->get[0] || !summa_scheme_environment_define_native(env, f->get[0], summa_dron_scm_get_first, ud).had);
        ok = ok && (!f->get[1] ||
                    !summa_scheme_environment_define_native(env, f->get[1], summa_dron_scm_get_second, ud).had);
    }
    return ok;
}

#endif /* SUMMA_DRON_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_DRON_SCHEME_IMPLEMENTATION */
