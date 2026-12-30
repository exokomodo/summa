#ifndef SUMMA_DRON_SCHEME_H
#define SUMMA_DRON_SCHEME_H

/*
 * summa/dron/dron_scheme.h — (summa dron) R7RS Scheme bindings and DRON files.
 *
 * Exposes:
 *   dron-parse, dron-format, dron-encode, dron-decode, dron-read-file,
 *   dron-write-file, dron-ref, dron-map?, dron-tag?, dron-tag-name,
 *   dron-tag-value
 *
 * Every DRON value has one Scheme form, so reading and writing back changes
 * nothing:
 *   nil -> the symbol nil            #x"00ff" -> #u8(0 255)
 *   :hp -> the symbol :hp            @hero/1 -> the symbol @hero/1
 *   {:a 1} -> #((:a . 1))            ^Entity v -> #(^Entity v)
 * Lists, numbers, strings, booleans, and symbols are themselves.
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

typedef enum {
    SUMMA_DRON_FILE_TEXT = 0,
    SUMMA_DRON_FILE_PRETTY,
    SUMMA_DRON_FILE_BINARY,
} SummaDronFileFormat;

/* On failure `out` is left alone and `err_buf` says what is wrong. */
bool summa_dron_to_scheme(const SummaDron* val, SummaSchemeValue* out, char* err_buf, size_t err_cap);
bool summa_dron_from_scheme(const SummaSchemeValue* val, SummaDron* out, char* err_buf, size_t err_cap);

/* Reads a text or binary file, told apart by its first bytes. Caller frees `*out`. An error has a line for text, only
 * an offset for binary, and the code SummaDronErrInvalidArg when the file itself could not be read. */
SummaDronError summa_dron_read_file(const char* path, SummaDron* out);
/* Writes `path`.tmp, reads it back to check it, and then renames it to `path`. */
SummaDronError summa_dron_write_file(const char* path, const SummaDron* val, SummaDronFileFormat format);
/* "path:line:col: message", or "path: message (byte N)" for binary. `path` may be null. */
void summa_dron_error_string(const char* path, const SummaDronError* err, char* buf, size_t cap);

bool summa_dron_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_DRON_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_DRON_SCHEME_IMPLEMENTATION
#ifndef SUMMA_DRON_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_DRON_SCHEME_IMPLEMENTATION_ONCE
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void summa_dron_scm__set_err(char* buf, size_t cap, const char* msg) {
    if (buf && cap > 0u) {
        snprintf(buf, cap, "%s", msg);
    }
}

/* ── DRON files ───────────────────────────────────────────────────────────── */

static SummaDronError summa_dron_scm__os_error(void) {
    SummaDronError err = {.code = SummaDronErrInvalidArg};
    snprintf(err.message, sizeof(err.message), "%.120s", errno != 0 ? strerror(errno) : "input/output error");
    return err;
}

static SummaDronError summa_dron_scm__oom(void) {
    return (SummaDronError){.code = SummaDronErrAlloc, .message = "out of memory"};
}

static SummaDronError summa_dron_scm__slurp(const char* path, uint8_t** out, size_t* out_len) {
    errno   = 0;
    FILE* f = fopen(path, "rb");
    if (!f) {
        return summa_dron_scm__os_error();
    }
    uint8_t*       data = nullptr;
    size_t         len  = 0u;
    size_t         cap  = 0u;
    SummaDronError err  = {.code = SummaDronOk};
    for (;;) {
        if (len == cap) {
            const size_t next  = cap == 0u ? 65536u : cap * 2u;
            uint8_t*     grown = next > cap ? (uint8_t*)realloc(data, next) : nullptr;
            if (!grown) {
                err = summa_dron_scm__oom();
                break;
            }
            data = grown;
            cap  = next;
        }
        const size_t n = fread(data + len, 1u, cap - len, f);
        if (n == 0u) {
            if (ferror(f)) {
                err = summa_dron_scm__os_error();
            }
            break;
        }
        len += n;
    }
    fclose(f);
    if (err.code != SummaDronOk) {
        free(data);
        return err;
    }
    *out     = data;
    *out_len = len;
    return err;
}

SummaDronError summa_dron_read_file(const char* path, SummaDron* out) {
    uint8_t*             data = nullptr;
    size_t               len  = 0u;
    const SummaDronError err  = summa_dron_scm__slurp(path, &data, &len);
    if (err.code != SummaDronOk) {
        return err;
    }
    /* No text has a control character this low after "DRON", so other versions reach the decoder's own check. */
    const bool            binary = len > 4u && memcmp(data, "DRON", 4u) == 0 && data[4] < 0x09u;
    const SummaDronResult res =
        binary ? summa_dron_decode_binary(data, len) : summa_dron_parse_text((const char*)data, len);
    free(data);
    if (res.ok) {
        *out = res.value;
    }
    return res.ok ? err : res.error;
}

SummaDronError summa_dron_write_file(const char* path, const SummaDron* val, SummaDronFileFormat format) {
    SummaDronBytesResult bytes = format == SUMMA_DRON_FILE_BINARY
                                     ? summa_dron_encode_binary(val)
                                     : summa_dron_format_text(val, format == SUMMA_DRON_FILE_PRETTY);
    if (!bytes.ok) {
        return bytes.error;
    }
    const size_t tmp_cap = strlen(path) + sizeof(".tmp");
    char*        tmp     = (char*)malloc(tmp_cap);
    if (!tmp) {
        summa_dron_buffer_free(&bytes.buffer);
        return summa_dron_scm__oom();
    }
    snprintf(tmp, tmp_cap, "%s.tmp", path);

    errno   = 0;
    FILE* f = fopen(tmp, "wb");
    if (!f) {
        const SummaDronError err = summa_dron_scm__os_error();
        summa_dron_buffer_free(&bytes.buffer);
        free(tmp);
        return err;
    }
    bool ok = fwrite(bytes.buffer.data, 1u, bytes.buffer.len, f) == bytes.buffer.len;
    ok      = (format == SUMMA_DRON_FILE_BINARY || fputc('\n', f) != EOF) && ok;
    ok      = fclose(f) == 0 && ok;
    summa_dron_buffer_free(&bytes.buffer);
    SummaDronError err = ok ? (SummaDronError){.code = SummaDronOk} : summa_dron_scm__os_error();

    if (ok) {
        SummaDron back = summa_dron_make_nil();
        err            = summa_dron_read_file(tmp, &back);
        if (err.code == SummaDronOk && !summa_dron_equals(&back, val)) {
            err = (SummaDronError){.code    = SummaDronErrInvalidFormat,
                                   .message = "the written file does not read back as the same value"};
        }
        summa_dron_free(&back);
    }
    if (err.code == SummaDronOk && rename(tmp, path) != 0) {
        err = summa_dron_scm__os_error();
    }
    if (err.code != SummaDronOk) {
        remove(tmp);
    }
    free(tmp);
    return err;
}

void summa_dron_error_string(const char* path, const SummaDronError* err, char* buf, size_t cap) {
    char at[48] = "";
    char in[48] = "";
    if (err->line > 0u) {
        snprintf(at, sizeof(at), "%zu:%zu: ", err->line, err->column);
    } else if (err->offset > 0u) {
        snprintf(in, sizeof(in), " (byte %zu)", err->offset);
    }
    snprintf(buf, cap, "%s%s%s%s%s", path ? path : "", path ? (at[0] ? ":" : ": ") : "", at, err->message, in);
}

/* ── Values ───────────────────────────────────────────────────────────────── */

/* True when `s` can be written as a bare name in DRON text; `sigil` when a ':', '@', or '^' goes before it. */
static bool summa_dron_scm__is_name(const char* s, const size_t len, const bool sigil) {
    if (len == 0u || strchr(":@^#", s[0])) {
        return false;
    }
    if (!sigil) {
        const char digit = len > 1u && (s[0] == '-' || s[0] == '+') ? s[1] : s[0];
        if (digit >= '0' && digit <= '9') {
            return false;
        }
    }
    for (size_t i = 0u; i < len; ++i) {
        const unsigned char c = (unsigned char)s[i];
        if (c <= 0x20u || c == 0x7Fu || strchr("(){}\";", (char)c)) {
            return false;
        }
    }
    return true;
}

static bool summa_dron_scm__bad_name(const char* sigil, const char* name, char* err_buf, size_t err_cap) {
    char msg[256];
    snprintf(msg, sizeof(msg), "'%s%.120s' is not a name that DRON text can hold", sigil, name);
    summa_dron_scm__set_err(err_buf, err_cap, msg);
    return false;
}

/* Makes the symbol sigil + name. The name must be one that comes back as the same DRON value. */
static bool summa_dron_scm__make_name(
    const char* sigil, const char* name, const size_t len, SummaSchemeValue* out, char* err_buf, size_t err_cap) {
    if (!summa_dron_scm__is_name(name, len, sigil[0] != '\0') || (sigil[0] == '\0' && strcmp(name, "nil") == 0)) {
        return summa_dron_scm__bad_name(sigil, name, err_buf, err_cap);
    }
    if (sigil[0] == '\0') {
        *out = summa_make_scheme_symbol(name);
        return true;
    }
    char* full = (char*)malloc(len + 2u);
    if (!full) {
        summa_dron_scm__set_err(err_buf, err_cap, "out of memory");
        return false;
    }
    snprintf(full, len + 2u, "%s%s", sigil, name);
    *out = summa_make_scheme_symbol(full);
    free(full);
    return true;
}

bool summa_dron_to_scheme(const SummaDron* val, SummaSchemeValue* out, char* err_buf, size_t err_cap) {
    switch (val->type) {
    case SummaDronNil:
        *out = summa_make_scheme_symbol("nil");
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
            .value.string = {.value = summa_scheme_string_make_n(val->as.slice.data, val->as.slice.len)}};
        return true;
    case SummaDronBytes:
        *out = summa_make_scheme_bytevector(
            summa_scheme_bytevector_make_from_bytes((const uint8_t*)val->as.slice.data, val->as.slice.len));
        return true;
    case SummaDronSymbol:
        return summa_dron_scm__make_name("", val->as.slice.data, val->as.slice.len, out, err_buf, err_cap);
    case SummaDronKeyword:
        return summa_dron_scm__make_name(":", val->as.slice.data, val->as.slice.len, out, err_buf, err_cap);
    case SummaDronRef:
        return summa_dron_scm__make_name("@", val->as.slice.data, val->as.slice.len, out, err_buf, err_cap);
    case SummaDronList: {
        SummaSchemeValue list = summa_make_scheme_null();
        for (size_t i = val->as.list.len; i > 0u; --i) {
            SummaSchemeValue item = summa_make_scheme_unspecified();
            if (!summa_dron_to_scheme(&val->as.list.items[i - 1u], &item, err_buf, err_cap)) {
                summa_scheme_value_free(&list);
                return false;
            }
            list = summa_scheme_pair_make(item, list);
        }
        *out = list;
        return true;
    }
    case SummaDronMap: {
        SummaSchemeValue map = summa_make_scheme_vector(summa_scheme_list_make_with_capacity(val->as.map.len));
        for (size_t i = 0u; i < val->as.map.len; ++i) {
            SummaSchemeValue key  = summa_make_scheme_unspecified();
            SummaSchemeValue item = summa_make_scheme_unspecified();
            if (!summa_dron_to_scheme(&val->as.map.entries[i].key, &key, err_buf, err_cap) ||
                !summa_dron_to_scheme(&val->as.map.entries[i].value, &item, err_buf, err_cap)) {
                summa_scheme_value_free(&key);
                summa_scheme_value_free(&map);
                return false;
            }
            SummaSchemeValue entry = summa_scheme_pair_make(key, item);
            summa_list_push(map.value.vector.value, &entry);
        }
        *out = map;
        return true;
    }
    case SummaDronTagged: {
        SummaSchemeValue parts[2] = {summa_make_scheme_unspecified(), summa_make_scheme_unspecified()};
        if (!summa_dron_scm__make_name("^", val->as.tagged.tag, val->as.tagged.tag_len, &parts[0], err_buf, err_cap) ||
            !summa_dron_to_scheme(val->as.tagged.inner, &parts[1], err_buf, err_cap)) {
            return false;
        }
        *out = summa_make_scheme_vector(summa_scheme_list_make(parts, 2u));
        return true;
    }
    }
    summa_dron_scm__set_err(err_buf, err_cap, "unknown DRON value type");
    return false;
}

static bool summa_dron_scm__is_map(const SummaSchemeValue* v) {
    if (v->type != SummaSchemeVectorType) {
        return false;
    }
    const SummaList items = v->value.vector.value;
    for (size_t i = 0u; i < items->length; ++i) {
        if (items->value[i].type != SummaSchemePairType) {
            return false;
        }
    }
    return true;
}

static bool summa_dron_scm__is_tag(const SummaSchemeValue* v) {
    if (v->type != SummaSchemeVectorType || v->value.vector.value->length != 2u) {
        return false;
    }
    const SummaSchemeValue* name = &v->value.vector.value->value[0];
    return name->type == SummaSchemeSymbolType && name->value.symbol.value->value[0] == '^' &&
           summa_dron_scm__is_name(name->value.symbol.value->value + 1, name->value.symbol.value->length - 1u, true);
}

static bool
summa_dron_scm__from(const SummaSchemeValue* v, SummaDron* out, size_t depth, char* err_buf, size_t err_cap);

static bool
summa_dron_scm__list_from(const SummaSchemeValue* v, SummaDron* out, size_t depth, char* err_buf, size_t err_cap) {
    SummaDron               list = summa_dron_make_list();
    const SummaSchemeValue* slow = v;
    for (bool odd = false; v->type == SummaSchemePairType; odd = !odd) {
        SummaDron item = summa_dron_make_nil();
        if (!summa_dron_scm__from(&v->value.pair->car, &item, depth + 1u, err_buf, err_cap)) {
            summa_dron_free(&list);
            return false;
        }
        if (!summa_dron_list_push(&list, item)) {
            summa_dron_free(&item);
            summa_dron_free(&list);
            summa_dron_scm__set_err(err_buf, err_cap, "out of memory");
            return false;
        }
        v = &v->value.pair->cdr;
        if (odd) {
            slow = &slow->value.pair->cdr;
        }
        if (v->type == SummaSchemePairType && slow->type == SummaSchemePairType && v->value.pair == slow->value.pair) {
            summa_dron_free(&list);
            summa_dron_scm__set_err(err_buf, err_cap, "a circular list has no DRON form");
            return false;
        }
    }
    if (v->type != SummaSchemeNullType) {
        summa_dron_free(&list);
        summa_dron_scm__set_err(err_buf, err_cap, "an improper list has no DRON form");
        return false;
    }
    *out = list;
    return true;
}

static bool
summa_dron_scm__map_from(const SummaList items, SummaDron* out, size_t depth, char* err_buf, size_t err_cap) {
    SummaDron map = summa_dron_make_map();
    for (size_t i = 0u; i < items->length; ++i) {
        const SummaSchemePair entry = items->value[i].value.pair;
        SummaDron             key   = summa_dron_make_nil();
        SummaDron             item  = summa_dron_make_nil();
        bool                  ok    = summa_dron_scm__from(&entry->car, &key, depth + 1u, err_buf, err_cap) &&
                                      summa_dron_scm__from(&entry->cdr, &item, depth + 1u, err_buf, err_cap);
        if (ok && summa_dron_map_get(&map, &key)) {
            SummaDronBytesResult text = summa_dron_format_text(&key, false);
            char                 msg[160];
            snprintf(msg, sizeof(msg), "duplicate map key %.120s", text.ok ? (const char*)text.buffer.data : "");
            summa_dron_buffer_free(&text.buffer);
            summa_dron_scm__set_err(err_buf, err_cap, msg);
            ok = false;
        }
        if (ok && !summa_dron_map_set(&map, key, item)) {
            summa_dron_scm__set_err(err_buf, err_cap, "out of memory");
            ok = false;
        }
        if (!ok) {
            summa_dron_free(&key);
            summa_dron_free(&item);
            summa_dron_free(&map);
            return false;
        }
    }
    *out = map;
    return true;
}

/* What the types without a DRON form are called in errors. */
static const char* summa_dron_scm__unsupported(const SummaSchemeValueType type) {
    switch (type) {
    case SummaSchemeCharacterType:
        return "a character has no DRON form; use a string";
    case SummaSchemeProcedureType:
        return "a procedure has no DRON form";
    case SummaSchemeBigIntType:
        return "an integer beyond 64 bits has no DRON form";
    case SummaSchemeRationalType:
        return "an exact fraction has no DRON form; use (inexact x)";
    default:
        return "a value of this type has no DRON form";
    }
}

static bool
summa_dron_scm__from(const SummaSchemeValue* v, SummaDron* out, size_t depth, char* err_buf, size_t err_cap) {
    if (depth > SUMMA_DRON_MAX_DEPTH) {
        summa_dron_scm__set_err(err_buf, err_cap, "the value is nested too deep, or contains itself");
        return false;
    }
    switch (v->type) {
    case SummaSchemeBooleanType:
        *out = summa_dron_make_bool(v->value.boolean.value);
        return true;
    case SummaSchemeIntegerType:
        *out = summa_dron_make_int(v->value.integer.value);
        return true;
    case SummaSchemeFloatingType:
        if (!isfinite(v->value.floating.value)) {
            summa_dron_scm__set_err(err_buf, err_cap, "a number that is infinite or not a number has no DRON form");
            return false;
        }
        *out = summa_dron_make_float(v->value.floating.value);
        return true;
    case SummaSchemeStringType:
        *out = summa_dron_make_string_len(v->value.string.value->value, v->value.string.value->length);
        break;
    case SummaSchemeBytevectorType:
        *out = summa_dron_make_bytes(v->value.bytevector.value->data, v->value.bytevector.value->length);
        break;
    case SummaSchemeSymbolType: {
        const SummaSchemeSymbolName sym = v->value.symbol.value;
        if (strcmp(sym->value, "nil") == 0) {
            *out = summa_dron_make_nil();
            return true;
        }
        const bool sigil = sym->value[0] == ':' || sym->value[0] == '@';
        if (!summa_dron_scm__is_name(sym->value + sigil, sym->length - sigil, sigil)) {
            return summa_dron_scm__bad_name("", sym->value, err_buf, err_cap);
        }
        *out = sym->value[0] == ':'   ? summa_dron_make_keyword_len(sym->value + 1, sym->length - 1u)
               : sym->value[0] == '@' ? summa_dron_make_ref_len(sym->value + 1, sym->length - 1u)
                                      : summa_dron_make_symbol_len(sym->value, sym->length);
        break;
    }
    case SummaSchemeNullType:
    case SummaSchemePairType:
        return summa_dron_scm__list_from(v, out, depth, err_buf, err_cap);
    case SummaSchemeVectorType: {
        const SummaList items = v->value.vector.value;
        if (summa_dron_scm__is_map(v)) {
            return summa_dron_scm__map_from(items, out, depth, err_buf, err_cap);
        }
        if (!summa_dron_scm__is_tag(v)) {
            summa_dron_scm__set_err(
                err_buf, err_cap, "a vector is neither a map, #((key . value) ...), nor a tag, #(^Name value)");
            return false;
        }
        SummaDron inner = summa_dron_make_nil();
        if (!summa_dron_scm__from(&items->value[1], &inner, depth + 1u, err_buf, err_cap)) {
            return false;
        }
        const SummaSchemeSymbolName name = items->value[0].value.symbol.value;
        *out                             = summa_dron_make_tagged_len(name->value + 1, name->length - 1u, inner);
        break;
    }
    default:
        summa_dron_scm__set_err(err_buf, err_cap, summa_dron_scm__unsupported(v->type));
        return false;
    }
    /* The constructors that allocate give nil when they cannot. */
    if (out->type == SummaDronNil) {
        summa_dron_scm__set_err(err_buf, err_cap, "out of memory");
        return false;
    }
    return true;
}

bool summa_dron_from_scheme(const SummaSchemeValue* val, SummaDron* out, char* err_buf, size_t err_cap) {
    return summa_dron_scm__from(val, out, 0u, err_buf, err_cap);
}

/* ── Procedures ───────────────────────────────────────────────────────────── */

/* An error keeps a pointer to its message, so messages built here need storage that outlives the call. */
static thread_local char summa_dron_scm__message[1024];

static SummaSchemeError summa_dron_scm__fail(const char* proc, const char* why) {
    snprintf(summa_dron_scm__message, sizeof(summa_dron_scm__message), "%s - %.900s", proc, why);
    return summa_make_error(summa_dron_scm__message);
}

static SummaSchemeError summa_dron_scm__fail_dron(const char* proc, const char* path, const SummaDronError* err) {
    char why[900];
    summa_dron_error_string(path, err, why, sizeof(why));
    return summa_dron_scm__fail(proc, why);
}

/* Hands a freshly read DRON value to Scheme and frees it. */
static SummaSchemeError summa_dron_scm__give(const char* proc, SummaDron* val, SummaSchemeValue* out) {
    char       why[256] = "";
    const bool ok       = summa_dron_to_scheme(val, out, why, sizeof(why));
    summa_dron_free(val);
    return ok ? summa_success() : summa_dron_scm__fail(proc, why);
}

static bool summa_dron_scm__is_string(const SummaList args, const size_t i) {
    return args->length > i && args->value[i].type == SummaSchemeStringType;
}

static SummaSchemeError summa_dron_scm_parse([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || !summa_dron_scm__is_string(args, 0u)) {
        return summa_make_error("dron-parse - expects (string)");
    }
    const SummaString text = args->value[0].value.string.value;
    SummaDronResult   res  = summa_dron_parse_text(text->value, text->length);
    return res.ok ? summa_dron_scm__give("dron-parse", &res.value, out)
                  : summa_dron_scm__fail_dron("dron-parse", nullptr, &res.error);
}

static SummaSchemeError summa_dron_scm_format([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length < 1u || args->length > 2u) {
        return summa_make_error("dron-format - expects (value [pretty?])");
    }
    char      why[256] = "";
    SummaDron val      = summa_dron_make_nil();
    if (!summa_dron_from_scheme(&args->value[0], &val, why, sizeof(why))) {
        return summa_dron_scm__fail("dron-format", why);
    }
    SummaDronBytesResult text =
        summa_dron_format_text(&val, args->length == 2u && summa_scheme_truthy(&args->value[1]));
    summa_dron_free(&val);
    if (!text.ok) {
        return summa_dron_scm__fail_dron("dron-format", nullptr, &text.error);
    }
    *out = (SummaSchemeValue){
        .type         = SummaSchemeStringType,
        .value.string = {.value = summa_scheme_string_make_n((const char*)text.buffer.data, text.buffer.len)}};
    summa_dron_buffer_free(&text.buffer);
    return summa_success();
}

static SummaSchemeError summa_dron_scm_encode([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("dron-encode - expects (value)");
    }
    char      why[256] = "";
    SummaDron val      = summa_dron_make_nil();
    if (!summa_dron_from_scheme(&args->value[0], &val, why, sizeof(why))) {
        return summa_dron_scm__fail("dron-encode", why);
    }
    SummaDronBytesResult bytes = summa_dron_encode_binary(&val);
    summa_dron_free(&val);
    if (!bytes.ok) {
        return summa_dron_scm__fail_dron("dron-encode", nullptr, &bytes.error);
    }
    *out = summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(bytes.buffer.data, bytes.buffer.len));
    summa_dron_buffer_free(&bytes.buffer);
    return summa_success();
}

static SummaSchemeError summa_dron_scm_decode([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeBytevectorType) {
        return summa_make_error("dron-decode - expects (bytevector)");
    }
    const SummaSchemeBytevectorData bv  = args->value[0].value.bytevector.value;
    SummaDronResult                 res = summa_dron_decode_binary(bv->data, bv->length);
    return res.ok ? summa_dron_scm__give("dron-decode", &res.value, out)
                  : summa_dron_scm__fail_dron("dron-decode", nullptr, &res.error);
}

static SummaSchemeError summa_dron_scm_read_file([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || !summa_dron_scm__is_string(args, 0u)) {
        return summa_make_error("dron-read-file - expects (path)");
    }
    const char*          path = args->value[0].value.string.value->value;
    SummaDron            val  = summa_dron_make_nil();
    const SummaDronError err  = summa_dron_read_file(path, &val);
    if (err.code != SummaDronOk) {
        return summa_dron_scm__fail_dron("dron-read-file", path, &err);
    }
    return summa_dron_scm__give("dron-read-file", &val, out);
}

static SummaSchemeError summa_dron_scm_write_file([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    static const char* const FORMATS[] = {
        [SUMMA_DRON_FILE_TEXT]   = "text",
        [SUMMA_DRON_FILE_PRETTY] = "pretty",
        [SUMMA_DRON_FILE_BINARY] = "binary",
    };
    size_t format = 0u;
    if (args && args->length == 3u && args->value[2].type == SummaSchemeSymbolType) {
        while (format < 3u && strcmp(args->value[2].value.symbol.value->value, FORMATS[format]) != 0) {
            format++;
        }
    } else {
        format = 3u;
    }
    if (format == 3u || !summa_dron_scm__is_string(args, 0u)) {
        return summa_make_error(
            "dron-write-file - expects (path value format), with the format 'binary, 'text, or 'pretty");
    }
    const char* path     = args->value[0].value.string.value->value;
    char        why[256] = "";
    SummaDron   val      = summa_dron_make_nil();
    if (!summa_dron_from_scheme(&args->value[1], &val, why, sizeof(why))) {
        return summa_dron_scm__fail("dron-write-file", why);
    }
    const SummaDronError err = summa_dron_write_file(path, &val, (SummaDronFileFormat)format);
    summa_dron_free(&val);
    if (err.code != SummaDronOk) {
        return summa_dron_scm__fail_dron("dron-write-file", path, &err);
    }
    *out = summa_make_scheme_unspecified();
    return summa_success();
}

static SummaSchemeError summa_dron_scm_ref([[maybe_unused]] const SummaSchemeEnvironment env,
                                           const SummaList                               args,
                                           [[maybe_unused]] void*                        userdata,
                                           SummaSchemeValue*                             out) {
    if (!args || args->length < 2u || args->length > 3u || !summa_dron_scm__is_map(&args->value[0])) {
        return summa_make_error("dron-ref - expects (map key [default])");
    }
    const SummaList entries = args->value[0].value.vector.value;
    for (size_t i = 0u; i < entries->length; ++i) {
        const SummaSchemePair entry = entries->value[i].value.pair;
        if (summa_scheme_value_equals(&entry->car, &args->value[1])) {
            return summa_scheme_value_copy(out, &entry->cdr);
        }
    }
    if (args->length == 3u) {
        return summa_scheme_value_copy(out, &args->value[2]);
    }
    char      why[256] = "no such key";
    SummaDron key      = summa_dron_make_nil();
    if (summa_dron_from_scheme(&args->value[1], &key, why, sizeof(why))) {
        SummaDronBytesResult text = summa_dron_format_text(&key, false);
        snprintf(why, sizeof(why), "the map has no key %.200s", text.ok ? (const char*)text.buffer.data : "");
        summa_dron_buffer_free(&text.buffer);
        summa_dron_free(&key);
    }
    return summa_dron_scm__fail("dron-ref", why);
}

static SummaSchemeError summa_dron_scm_map_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("dron-map? - expects (value)");
    }
    *out = summa_make_scheme_boolean(summa_dron_scm__is_map(&args->value[0]));
    return summa_success();
}

static SummaSchemeError summa_dron_scm_tag_p([[maybe_unused]] const SummaSchemeEnvironment env,
                                             const SummaList                               args,
                                             [[maybe_unused]] void*                        userdata,
                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u) {
        return summa_make_error("dron-tag? - expects (value)");
    }
    *out = summa_make_scheme_boolean(summa_dron_scm__is_tag(&args->value[0]));
    return summa_success();
}

static SummaSchemeError summa_dron_scm_tag_name([[maybe_unused]] const SummaSchemeEnvironment env,
                                                const SummaList                               args,
                                                [[maybe_unused]] void*                        userdata,
                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || !summa_dron_scm__is_tag(&args->value[0])) {
        return summa_make_error("dron-tag-name - expects (tagged)");
    }
    *out = summa_make_scheme_symbol(args->value[0].value.vector.value->value[0].value.symbol.value->value + 1);
    return summa_success();
}

static SummaSchemeError summa_dron_scm_tag_value([[maybe_unused]] const SummaSchemeEnvironment env,
                                                 const SummaList                               args,
                                                 [[maybe_unused]] void*                        userdata,
                                                 SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || !summa_dron_scm__is_tag(&args->value[0])) {
        return summa_make_error("dron-tag-value - expects (tagged)");
    }
    return summa_scheme_value_copy(out, &args->value[0].value.vector.value->value[1]);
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
        {"dron-ref", summa_dron_scm_ref},
        {"dron-map?", summa_dron_scm_map_p},
        {"dron-tag?", summa_dron_scm_tag_p},
        {"dron-tag-name", summa_dron_scm_tag_name},
        {"dron-tag-value", summa_dron_scm_tag_value},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        const SummaSchemeError err =
            summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_DRON_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_DRON_SCHEME_IMPLEMENTATION */
