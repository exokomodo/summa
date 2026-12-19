#ifndef SUMMA_BASE_SCHEME_H
#define SUMMA_BASE_SCHEME_H

/*
 * summa/base/base_scheme.h — (summa base) pure functional R7RS Scheme bindings.
 *
 * Exposes:
 *   base16-encode, base16-decode,
 *   base32-encode, base32-decode,
 *   base64-encode, base64-decode,
 *   base58-encode, base58-decode,
 *   base85-encode, base85-decode,
 *   z85-encode, z85-decode,
 *   bech32-encode, bech32-decode
 *
 * Zero external dependencies. C23.
 * Define SUMMA_BASE_IMPLEMENTATION, SUMMA_SCHEME_IMPLEMENTATION, and
 * SUMMA_BASE_SCHEME_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
#include <summa/base/base.h>

bool summa_base_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_BASE_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_BASE_SCHEME_IMPLEMENTATION
#ifndef SUMMA_BASE_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_BASE_SCHEME_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <string.h>

static bool summa_base_scm__make_str(const char* s, size_t len, SummaSchemeValue* out) {
    SummaString ss = summa_scheme_string_make_n(s ? s : "", len);
    if (!ss) {
        return false;
    }
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = ss}};
    return true;
}

static bool summa_base_scm__make_bv(const uint8_t* data, size_t len, SummaSchemeValue* out) {
    SummaSchemeBytevectorData bv = summa_scheme_bytevector_make_from_bytes(data, len);
    if (!bv) {
        return false;
    }
    *out = summa_make_scheme_bytevector(bv);
    return true;
}

static bool summa_base_scm__extract_bytes(const SummaSchemeValue* v, const uint8_t** out_data, size_t* out_len) {
    if (!v || !out_data || !out_len) {
        return false;
    }
    if (v->type == SummaSchemeStringType && v->value.string.value) {
        *out_data = (const uint8_t*)(v->value.string.value->value ? v->value.string.value->value : "");
        *out_len  = v->value.string.value->length;
        return true;
    }
    if (v->type == SummaSchemeBytevectorType && v->value.bytevector.value) {
        *out_data = v->value.bytevector.value->data;
        *out_len  = v->value.bytevector.value->length;
        return true;
    }
    return false;
}

static bool summa_base_scm__is_sym(const SummaSchemeValue* v, const char* name) {
    return v && v->type == SummaSchemeSymbolType && v->value.symbol.value &&
           strcmp(v->value.symbol.value->value, name) == 0;
}

static void summa_base_scm__push_kv(SummaSchemeValue* alist, const char* key, SummaSchemeValue val) {
    *alist = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_symbol(key), val), *alist);
}

static SummaSchemeError summa_base_scm__err(const char* fn, SummaBaseStatus st) {
    char msg[256];
    snprintf(msg, sizeof(msg), "%s - %.128s", fn, summa_base_status_str(st));
    return summa_make_error(msg);
}

static bool summa_base_scm__parse_b32_variant(const SummaSchemeValue* v, SummaBase32Variant* out) {
    if (summa_base_scm__is_sym(v, "standard")) {
        *out = SUMMA_BASE32_STANDARD;
        return true;
    }
    if (summa_base_scm__is_sym(v, "hex")) {
        *out = SUMMA_BASE32_HEX;
        return true;
    }
    if (summa_base_scm__is_sym(v, "crockford")) {
        *out = SUMMA_BASE32_CROCKFORD;
        return true;
    }
    return false;
}

/* ── Natives ──────────────────────────────────────────────────────────────── */

static SummaSchemeError summa_base_scm_b16_enc([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    const uint8_t* data = nullptr;
    size_t         len  = 0u;
    if (!args || (args->length != 1u && args->length != 2u) ||
        !summa_base_scm__extract_bytes(&args->value[0], &data, &len)) {
        return summa_make_error("base16-encode - expects (data [upper?])");
    }
    bool            upper = (args->length == 2u) && summa_scheme_truthy(&args->value[1]);
    SummaBaseBuffer buf   = {0};
    SummaBaseStatus st    = summa_base_hex_encode(data, len, upper, &buf);
    if (st != SUMMA_BASE_OK) {
        return summa_base_scm__err("base16-encode", st);
    }
    bool ok = summa_base_scm__make_str((const char*)buf.data, buf.len, out);
    summa_base_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("base16-encode - out of memory");
}

static SummaSchemeError summa_base_scm_b16_dec([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("base16-decode - expects (str)");
    }
    SummaString     s   = args->value[0].value.string.value;
    SummaBaseBuffer buf = {0};
    SummaBaseStatus st  = summa_base_hex_decode(s->value, s->length, &buf);
    if (st != SUMMA_BASE_OK) {
        return summa_base_scm__err("base16-decode", st);
    }
    bool ok = summa_base_scm__make_bv(buf.data, buf.len, out);
    summa_base_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("base16-decode - out of memory");
}

static SummaSchemeError summa_base_scm_b32_enc([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    const uint8_t* data = nullptr;
    size_t         len  = 0u;
    if (!args || args->length < 1u || args->length > 3u ||
        !summa_base_scm__extract_bytes(&args->value[0], &data, &len)) {
        return summa_make_error("base32-encode - expects (data [variant [pad?]])");
    }
    SummaBase32Variant var = SUMMA_BASE32_STANDARD;
    if (args->length >= 2u && !summa_base_scm__parse_b32_variant(&args->value[1], &var)) {
        return summa_make_error("base32-encode - variant must be 'standard, 'hex, or 'crockford");
    }
    bool            pad = (args->length == 3u) ? summa_scheme_truthy(&args->value[2]) : true;
    SummaBaseBuffer buf = {0};
    SummaBaseStatus st  = summa_base32_encode(data, len, var, pad, &buf);
    if (st != SUMMA_BASE_OK) {
        return summa_base_scm__err("base32-encode", st);
    }
    bool ok = summa_base_scm__make_str((const char*)buf.data, buf.len, out);
    summa_base_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("base32-encode - out of memory");
}

static SummaSchemeError summa_base_scm_b32_dec([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("base32-decode - expects (str [variant])");
    }
    SummaBase32Variant var = SUMMA_BASE32_STANDARD;
    if (args->length == 2u && !summa_base_scm__parse_b32_variant(&args->value[1], &var)) {
        return summa_make_error("base32-decode - variant must be 'standard, 'hex, or 'crockford");
    }
    SummaString     s   = args->value[0].value.string.value;
    SummaBaseBuffer buf = {0};
    SummaBaseStatus st  = summa_base32_decode(s->value, s->length, var, &buf);
    if (st != SUMMA_BASE_OK) {
        return summa_base_scm__err("base32-decode", st);
    }
    bool ok = summa_base_scm__make_bv(buf.data, buf.len, out);
    summa_base_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("base32-decode - out of memory");
}

static SummaSchemeError summa_base_scm_b64_enc([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    const uint8_t* data = nullptr;
    size_t         len  = 0u;
    if (!args || args->length < 1u || args->length > 3u ||
        !summa_base_scm__extract_bytes(&args->value[0], &data, &len)) {
        return summa_make_error("base64-encode - expects (data [url? [pad?]])");
    }
    uint32_t flags = SUMMA_BASE64_STD;
    if (args->length >= 2u && summa_scheme_truthy(&args->value[1])) {
        flags |= SUMMA_BASE64_URL;
    }
    if (args->length == 3u && !summa_scheme_truthy(&args->value[2])) {
        flags |= SUMMA_BASE64_NO_PAD;
    }
    SummaBaseBuffer buf = {0};
    SummaBaseStatus st  = summa_base64_encode(data, len, flags, &buf);
    if (st != SUMMA_BASE_OK) {
        return summa_base_scm__err("base64-encode", st);
    }
    bool ok = summa_base_scm__make_str((const char*)buf.data, buf.len, out);
    summa_base_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("base64-encode - out of memory");
}

static SummaSchemeError summa_base_scm_b64_dec([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("base64-decode - expects (str [url?])");
    }
    uint32_t flags = SUMMA_BASE64_IGNORE_WS;
    if (args->length == 2u && summa_scheme_truthy(&args->value[1])) {
        flags |= SUMMA_BASE64_URL;
    }
    SummaString     s   = args->value[0].value.string.value;
    SummaBaseBuffer buf = {0};
    SummaBaseStatus st  = summa_base64_decode(s->value, s->length, flags, &buf);
    if (st != SUMMA_BASE_OK) {
        return summa_base_scm__err("base64-decode", st);
    }
    bool ok = summa_base_scm__make_bv(buf.data, buf.len, out);
    summa_base_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("base64-decode - out of memory");
}

static SummaSchemeError summa_base_scm_b58_enc([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    const uint8_t* data = nullptr;
    size_t         len  = 0u;
    if (!args || args->length != 1u || !summa_base_scm__extract_bytes(&args->value[0], &data, &len)) {
        return summa_make_error("base58-encode - expects (data)");
    }
    SummaBaseBuffer buf = {0};
    SummaBaseStatus st  = summa_base58_encode(data, len, &buf);
    if (st != SUMMA_BASE_OK) {
        return summa_base_scm__err("base58-encode", st);
    }
    bool ok = summa_base_scm__make_str((const char*)buf.data, buf.len, out);
    summa_base_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("base58-encode - out of memory");
}

static SummaSchemeError summa_base_scm_b58_dec([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("base58-decode - expects (str)");
    }
    SummaString     s   = args->value[0].value.string.value;
    SummaBaseBuffer buf = {0};
    SummaBaseStatus st  = summa_base58_decode(s->value, s->length, &buf);
    if (st != SUMMA_BASE_OK) {
        return summa_base_scm__err("base58-decode", st);
    }
    bool ok = summa_base_scm__make_bv(buf.data, buf.len, out);
    summa_base_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("base58-decode - out of memory");
}

static SummaSchemeError summa_base_scm_b85_enc([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    const uint8_t* data = nullptr;
    size_t         len  = 0u;
    if (!args || (args->length != 1u && args->length != 2u) ||
        !summa_base_scm__extract_bytes(&args->value[0], &data, &len)) {
        return summa_make_error("base85-encode - expects (data [adobe?])");
    }
    bool            adobe = (args->length == 2u) && summa_scheme_truthy(&args->value[1]);
    SummaBaseBuffer buf   = {0};
    SummaBaseStatus st    = summa_base85_encode(data, len, adobe, &buf);
    if (st != SUMMA_BASE_OK) {
        return summa_base_scm__err("base85-encode", st);
    }
    bool ok = summa_base_scm__make_str((const char*)buf.data, buf.len, out);
    summa_base_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("base85-encode - out of memory");
}

static SummaSchemeError summa_base_scm_b85_dec([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("base85-decode - expects (str)");
    }
    SummaString     s   = args->value[0].value.string.value;
    SummaBaseBuffer buf = {0};
    SummaBaseStatus st  = summa_base85_decode(s->value, s->length, &buf);
    if (st != SUMMA_BASE_OK) {
        return summa_base_scm__err("base85-decode", st);
    }
    bool ok = summa_base_scm__make_bv(buf.data, buf.len, out);
    summa_base_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("base85-decode - out of memory");
}

static SummaSchemeError summa_base_scm_z85_enc([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    const uint8_t* data = nullptr;
    size_t         len  = 0u;
    if (!args || args->length != 1u || !summa_base_scm__extract_bytes(&args->value[0], &data, &len)) {
        return summa_make_error("z85-encode - expects (data)");
    }
    SummaBaseBuffer buf = {0};
    SummaBaseStatus st  = summa_z85_encode(data, len, &buf);
    if (st != SUMMA_BASE_OK) {
        return summa_base_scm__err("z85-encode", st);
    }
    bool ok = summa_base_scm__make_str((const char*)buf.data, buf.len, out);
    summa_base_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("z85-encode - out of memory");
}

static SummaSchemeError summa_base_scm_z85_dec([[maybe_unused]] const SummaSchemeEnvironment env,
                                               const SummaList                               args,
                                               [[maybe_unused]] void*                        userdata,
                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("z85-decode - expects (str)");
    }
    SummaString     s   = args->value[0].value.string.value;
    SummaBaseBuffer buf = {0};
    SummaBaseStatus st  = summa_z85_decode(s->value, s->length, &buf);
    if (st != SUMMA_BASE_OK) {
        return summa_base_scm__err("z85-decode", st);
    }
    bool ok = summa_base_scm__make_bv(buf.data, buf.len, out);
    summa_base_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("z85-decode - out of memory");
}

static SummaSchemeError summa_base_scm_bech32_enc([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    const uint8_t* data = nullptr;
    size_t         len  = 0u;
    if (!args || (args->length != 2u && args->length != 3u) || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value || !summa_base_scm__extract_bytes(&args->value[1], &data, &len)) {
        return summa_make_error("bech32-encode - expects (hrp data [variant])");
    }
    SummaBech32Variant var = SUMMA_BECH32_M;
    if (args->length == 3u) {
        if (summa_base_scm__is_sym(&args->value[2], "bech32")) {
            var = SUMMA_BECH32_ORIG;
        } else if (summa_base_scm__is_sym(&args->value[2], "bech32m")) {
            var = SUMMA_BECH32_M;
        } else {
            return summa_make_error("bech32-encode - variant must be 'bech32 or 'bech32m");
        }
    }
    SummaBaseBuffer buf = {0};
    SummaBaseStatus st  = summa_bech32_encode(args->value[0].value.string.value->value, data, len, var, &buf);
    if (st != SUMMA_BASE_OK) {
        return summa_base_scm__err("bech32-encode", st);
    }
    bool ok = summa_base_scm__make_str((const char*)buf.data, buf.len, out);
    summa_base_buffer_free(&buf);
    return ok ? summa_success() : summa_make_error("bech32-encode - out of memory");
}

static SummaSchemeError summa_base_scm_bech32_dec([[maybe_unused]] const SummaSchemeEnvironment env,
                                                  const SummaList                               args,
                                                  [[maybe_unused]] void*                        userdata,
                                                  SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("bech32-decode - expects (str)");
    }
    SummaString        s       = args->value[0].value.string.value;
    char               hrp[84] = {0};
    SummaBaseBuffer    buf     = {0};
    SummaBech32Variant var     = SUMMA_BECH32_ORIG;
    SummaBaseStatus    st      = summa_bech32_decode(s->value, s->length, hrp, sizeof(hrp), &buf, &var);
    if (st != SUMMA_BASE_OK) {
        return summa_base_scm__err("bech32-decode", st);
    }
    SummaSchemeValue hv = summa_make_scheme_unspecified();
    SummaSchemeValue dv = summa_make_scheme_unspecified();
    bool ok = summa_base_scm__make_str(hrp, strlen(hrp), &hv) && summa_base_scm__make_bv(buf.data, buf.len, &dv);
    summa_base_buffer_free(&buf);
    if (!ok) {
        summa_scheme_value_free(&hv);
        summa_scheme_value_free(&dv);
        return summa_make_error("bech32-decode - out of memory");
    }
    SummaSchemeValue alist = summa_make_scheme_null();
    summa_base_scm__push_kv(&alist, "variant", summa_make_scheme_symbol(var == SUMMA_BECH32_M ? "bech32m" : "bech32"));
    summa_base_scm__push_kv(&alist, "data", dv);
    summa_base_scm__push_kv(&alist, "hrp", hv);
    *out = alist;
    return summa_success();
}

bool summa_base_scheme_register(SummaSchemeEnvironment env) {
    if (!env) {
        return false;
    }
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"base16-encode", summa_base_scm_b16_enc},
        {"base16-decode", summa_base_scm_b16_dec},
        {"base32-encode", summa_base_scm_b32_enc},
        {"base32-decode", summa_base_scm_b32_dec},
        {"base64-encode", summa_base_scm_b64_enc},
        {"base64-decode", summa_base_scm_b64_dec},
        {"base58-encode", summa_base_scm_b58_enc},
        {"base58-decode", summa_base_scm_b58_dec},
        {"base85-encode", summa_base_scm_b85_enc},
        {"base85-decode", summa_base_scm_b85_dec},
        {"z85-encode", summa_base_scm_z85_enc},
        {"z85-decode", summa_base_scm_z85_dec},
        {"bech32-encode", summa_base_scm_bech32_enc},
        {"bech32-decode", summa_base_scm_bech32_dec},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had) {
            return false;
        }
    }
    return true;
}

#endif /* SUMMA_BASE_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_BASE_SCHEME_IMPLEMENTATION */
