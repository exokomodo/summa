#ifndef SUMMA_COSE_SCHEME_H
#define SUMMA_COSE_SCHEME_H

/*
 * summa/crypto/cose_scheme.h — (summa crypto cose) R7RS Scheme bindings for
 *                              RFC 9052/9053 COSE and RFC 8392 CWT.
 *
 * Single-file STB-style C23 header. Zero external dependencies.
 * Define SUMMA_COSE_SCHEME_IMPLEMENTATION in one translation unit before
 * including this header.
 */

#include <stdbool.h>
#include <summa/crypto/cose.h>
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif

/* Registers COSE and CWT Scheme procedures into `env`. */
bool summa_cose_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_COSE_SCHEME_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_COSE_SCHEME_IMPLEMENTATION
#ifndef SUMMA_COSE_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_COSE_SCHEME_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static _Thread_local char SUMMA_COSE_SCM__ERR[384];

static bool summa_cose_scm__eq_ci(const char* a, const char* b) {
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

static bool summa_cose_scm__key_matches(const SummaSchemeValue* k, const char* target) {
    if (!k || !target)
        return false;
    if (k->type == SummaSchemeSymbolType && k->value.symbol.value)
        return summa_cose_scm__eq_ci(k->value.symbol.value->value, target);
    if (k->type == SummaSchemeStringType && k->value.string.value && k->value.string.value->value)
        return summa_cose_scm__eq_ci(k->value.string.value->value, target);
    return false;
}

static const SummaSchemeValue* summa_cose_scm__entry_val(const SummaSchemeValue* entry, SummaSchemeValue* storage) {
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

static SummaSchemeValue summa_cose_scm__make_assoc(const char* key, SummaSchemeValue val) {
    return summa_scheme_pair_make(summa_make_scheme_symbol(key), val);
}

static bool summa_cose_scm__get_bytes(const SummaSchemeValue* v, const uint8_t** out_ptr, size_t* out_len) {
    if (!v)
        return false;
    if (v->type == SummaSchemeBytevectorType && v->value.bytevector.value) {
        *out_ptr = v->value.bytevector.value->data;
        *out_len = v->value.bytevector.value->length;
        return true;
    }
    if (v->type == SummaSchemeStringType && v->value.string.value) {
        *out_ptr = (const uint8_t*)(v->value.string.value->value ? v->value.string.value->value : "");
        *out_len = v->value.string.value->length;
        return true;
    }
    return false;
}

static SummaSchemeValue summa_cose_scm__result_to_alist(const SummaCoseResult* r) {
    SummaSchemeValue kid_val =
        r->kid ? summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(r->kid, r->kid_len))
               : summa_make_scheme_boolean(false);
    SummaSchemeValue ct_val =
        r->content_type ? summa_make_scheme_string(r->content_type) : summa_make_scheme_boolean(false);
    SummaSchemeValue items[4] = {
        summa_cose_scm__make_assoc(
            "payload", summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(r->data, r->len))),
        summa_cose_scm__make_assoc("alg", summa_make_scheme_integer(r->alg)),
        summa_cose_scm__make_assoc("kid", kid_val),
        summa_cose_scm__make_assoc("content-type", ct_val),
    };
    return summa_scheme_list_from_array(items, 4u);
}

static void summa_cose_scm__parse_opts(const SummaSchemeValue* opts,
                                       SummaCoseHeaderParams*  params,
                                       const uint8_t**         out_aad,
                                       size_t*                 out_aad_len,
                                       int64_t*                out_mac_alg) {
    if (!opts || opts->type != SummaSchemePairType)
        return;
    SummaSchemeValue cur = *opts;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        SummaSchemeValue        tmp   = {0};
        const SummaSchemeValue* v     = summa_cose_scm__entry_val(entry, &tmp);
        if (entry->type == SummaSchemePairType && v) {
            const SummaSchemeValue* k = &entry->value.pair->car;
            if (params && summa_cose_scm__key_matches(k, "kid")) {
                (void)summa_cose_scm__get_bytes(v, &params->kid, &params->kid_len);
            } else if (out_aad && out_aad_len && summa_cose_scm__key_matches(k, "aad")) {
                (void)summa_cose_scm__get_bytes(v, out_aad, out_aad_len);
            } else if (params && summa_cose_scm__key_matches(k, "content-type") && v->type == SummaSchemeStringType &&
                       v->value.string.value) {
                params->content_type_text = v->value.string.value->value;
            } else if (params && summa_cose_scm__key_matches(k, "tagged?")) {
                params->tagged = summa_scheme_truthy(v);
            } else if (params && summa_cose_scm__key_matches(k, "iv")) {
                (void)summa_cose_scm__get_bytes(v, &params->iv, &params->iv_len);
            } else if (out_mac_alg && summa_cose_scm__key_matches(k, "alg")) {
                if (v->type == SummaSchemeSymbolType && v->value.symbol.value) {
                    if (summa_cose_scm__eq_ci(v->value.symbol.value->value, "hmac-512"))
                        *out_mac_alg = SUMMA_COSE_ALG_HMAC_512_512;
                    else if (summa_cose_scm__eq_ci(v->value.symbol.value->value, "hmac-256"))
                        *out_mac_alg = SUMMA_COSE_ALG_HMAC_256_256;
                }
            }
        }
        cur = cur.value.pair->cdr;
    }
}

static SummaSchemeError summa_cose_scm__native_sign1([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     [[maybe_unused]] void*                        userdata,
                                                     SummaSchemeValue*                             out) {
    const uint8_t *payload = nullptr, *seed = nullptr, *aad = nullptr;
    size_t         plen = 0u, slen = 0u, alen = 0u;
    if (!args || args->length < 2u || args->length > 3u ||
        !summa_cose_scm__get_bytes(&args->value[0], &payload, &plen) ||
        !summa_cose_scm__get_bytes(&args->value[1], &seed, &slen) || slen != 32u) {
        return summa_make_error("cose-sign1-ed25519 - expects (payload seed-32b [opts])");
    }
    SummaCoseHeaderParams params = {.tagged = true};
    if (args->length == 3u)
        summa_cose_scm__parse_opts(&args->value[2], &params, &aad, &alen, nullptr);

    uint8_t*        cbor = nullptr;
    size_t          clen = 0u;
    SummaCoseStatus st   = summa_cose_sign1_ed25519(payload, plen, seed, aad, alen, &params, &cbor, &clen);
    if (st != SUMMA_COSE_OK) {
        snprintf(
            SUMMA_COSE_SCM__ERR, sizeof(SUMMA_COSE_SCM__ERR), "cose-sign1-ed25519 - %s", summa_cose_status_str(st));
        return summa_make_error(SUMMA_COSE_SCM__ERR);
    }
    *out = summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(cbor, clen));
    free(cbor);
    return summa_success();
}

static SummaSchemeError summa_cose_scm__native_verify1([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       [[maybe_unused]] void*                        userdata,
                                                       SummaSchemeValue*                             out) {
    const uint8_t *msg = nullptr, *pub = nullptr, *aad = nullptr;
    size_t         mlen = 0u, publen = 0u, alen = 0u;
    if (!args || args->length < 2u || args->length > 3u || !summa_cose_scm__get_bytes(&args->value[0], &msg, &mlen) ||
        !summa_cose_scm__get_bytes(&args->value[1], &pub, &publen) || publen != 32u) {
        return summa_make_error("cose-verify1-ed25519 - expects (msg pub-32b [opts])");
    }
    if (args->length == 3u)
        summa_cose_scm__parse_opts(&args->value[2], nullptr, &aad, &alen, nullptr);

    SummaCoseResult res = {0};
    SummaCoseStatus st  = summa_cose_verify1_ed25519(msg, mlen, pub, aad, alen, &res);
    if (st != SUMMA_COSE_OK) {
        snprintf(
            SUMMA_COSE_SCM__ERR, sizeof(SUMMA_COSE_SCM__ERR), "cose-verify1-ed25519 - %s", summa_cose_status_str(st));
        return summa_make_error(SUMMA_COSE_SCM__ERR);
    }
    *out = summa_cose_scm__result_to_alist(&res);
    summa_cose_result_free(&res);
    return summa_success();
}

static SummaSchemeError summa_cose_scm__native_mac0_create([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           [[maybe_unused]] void*                        userdata,
                                                           SummaSchemeValue*                             out) {
    const uint8_t *payload = nullptr, *key = nullptr, *aad = nullptr;
    size_t         plen = 0u, klen = 0u, alen = 0u;
    if (!args || args->length < 2u || args->length > 3u ||
        !summa_cose_scm__get_bytes(&args->value[0], &payload, &plen) ||
        !summa_cose_scm__get_bytes(&args->value[1], &key, &klen)) {
        return summa_make_error("cose-mac0-create - expects (payload key [opts])");
    }
    SummaCoseHeaderParams params = {.tagged = true};
    int64_t               alg    = SUMMA_COSE_ALG_HMAC_256_256;
    if (args->length == 3u)
        summa_cose_scm__parse_opts(&args->value[2], &params, &aad, &alen, &alg);

    uint8_t*        cbor = nullptr;
    size_t          clen = 0u;
    SummaCoseStatus st   = summa_cose_mac0_create(alg, payload, plen, key, klen, aad, alen, &params, &cbor, &clen);
    if (st != SUMMA_COSE_OK) {
        snprintf(SUMMA_COSE_SCM__ERR, sizeof(SUMMA_COSE_SCM__ERR), "cose-mac0-create - %s", summa_cose_status_str(st));
        return summa_make_error(SUMMA_COSE_SCM__ERR);
    }
    *out = summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(cbor, clen));
    free(cbor);
    return summa_success();
}

static SummaSchemeError summa_cose_scm__native_mac0_verify([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           [[maybe_unused]] void*                        userdata,
                                                           SummaSchemeValue*                             out) {
    const uint8_t *msg = nullptr, *key = nullptr, *aad = nullptr;
    size_t         mlen = 0u, klen = 0u, alen = 0u;
    if (!args || args->length < 2u || args->length > 3u || !summa_cose_scm__get_bytes(&args->value[0], &msg, &mlen) ||
        !summa_cose_scm__get_bytes(&args->value[1], &key, &klen)) {
        return summa_make_error("cose-mac0-verify - expects (msg key [opts])");
    }
    if (args->length == 3u)
        summa_cose_scm__parse_opts(&args->value[2], nullptr, &aad, &alen, nullptr);

    SummaCoseResult res = {0};
    SummaCoseStatus st  = summa_cose_mac0_verify(msg, mlen, key, klen, aad, alen, &res);
    if (st != SUMMA_COSE_OK) {
        snprintf(SUMMA_COSE_SCM__ERR, sizeof(SUMMA_COSE_SCM__ERR), "cose-mac0-verify - %s", summa_cose_status_str(st));
        return summa_make_error(SUMMA_COSE_SCM__ERR);
    }
    *out = summa_cose_scm__result_to_alist(&res);
    summa_cose_result_free(&res);
    return summa_success();
}

static SummaSchemeError summa_cose_scm__native_encrypt0([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        [[maybe_unused]] void*                        userdata,
                                                        SummaSchemeValue*                             out) {
    const uint8_t *pt = nullptr, *key = nullptr, *aad = nullptr;
    size_t         ptlen = 0u, klen = 0u, alen = 0u;
    if (!args || args->length < 2u || args->length > 3u || !summa_cose_scm__get_bytes(&args->value[0], &pt, &ptlen) ||
        !summa_cose_scm__get_bytes(&args->value[1], &key, &klen) || klen != 32u) {
        return summa_make_error("cose-encrypt0-chacha20 - expects (payload key-32b [opts])");
    }
    SummaCoseHeaderParams params = {.tagged = true};
    if (args->length == 3u)
        summa_cose_scm__parse_opts(&args->value[2], &params, &aad, &alen, nullptr);

    uint8_t*        cbor = nullptr;
    size_t          clen = 0u;
    SummaCoseStatus st   = summa_cose_encrypt0_chacha20(pt, ptlen, key, nullptr, aad, alen, &params, &cbor, &clen);
    if (st != SUMMA_COSE_OK) {
        snprintf(SUMMA_COSE_SCM__ERR,
                 sizeof(SUMMA_COSE_SCM__ERR),
                 "cose-encrypt0-chacha20 - %s",
                 summa_cose_status_str(st));
        return summa_make_error(SUMMA_COSE_SCM__ERR);
    }
    *out = summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(cbor, clen));
    free(cbor);
    return summa_success();
}

static SummaSchemeError summa_cose_scm__native_decrypt0([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        [[maybe_unused]] void*                        userdata,
                                                        SummaSchemeValue*                             out) {
    const uint8_t *msg = nullptr, *key = nullptr, *aad = nullptr;
    size_t         mlen = 0u, klen = 0u, alen = 0u;
    if (!args || args->length < 2u || args->length > 3u || !summa_cose_scm__get_bytes(&args->value[0], &msg, &mlen) ||
        !summa_cose_scm__get_bytes(&args->value[1], &key, &klen) || klen != 32u) {
        return summa_make_error("cose-decrypt0-chacha20 - expects (msg key-32b [opts])");
    }
    if (args->length == 3u)
        summa_cose_scm__parse_opts(&args->value[2], nullptr, &aad, &alen, nullptr);

    SummaCoseResult res = {0};
    SummaCoseStatus st  = summa_cose_decrypt0_chacha20(msg, mlen, key, aad, alen, &res);
    if (st != SUMMA_COSE_OK) {
        snprintf(SUMMA_COSE_SCM__ERR,
                 sizeof(SUMMA_COSE_SCM__ERR),
                 "cose-decrypt0-chacha20 - %s",
                 summa_cose_status_str(st));
        return summa_make_error(SUMMA_COSE_SCM__ERR);
    }
    *out = summa_cose_scm__result_to_alist(&res);
    summa_cose_result_free(&res);
    return summa_success();
}

static SummaSchemeError summa_cose_scm__native_cwt_sign([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        [[maybe_unused]] void*                        userdata,
                                                        SummaSchemeValue*                             out) {
    const uint8_t* seed = nullptr;
    size_t         slen = 0u;
    if (!args || args->length < 2u || args->length > 3u || args->value[0].type != SummaSchemePairType ||
        !summa_cose_scm__get_bytes(&args->value[1], &seed, &slen) || slen != 32u) {
        return summa_make_error("cwt-sign-ed25519 - expects (claims-alist seed-32b [opts])");
    }

    SummaCwtClaims   claims = {0};
    SummaSchemeValue cur    = args->value[0];
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        SummaSchemeValue        tmp   = {0};
        const SummaSchemeValue* v     = summa_cose_scm__entry_val(entry, &tmp);
        if (entry->type == SummaSchemePairType && v) {
            const SummaSchemeValue* k = &entry->value.pair->car;
            if (summa_cose_scm__key_matches(k, "iss") && v->type == SummaSchemeStringType && v->value.string.value)
                claims.iss = v->value.string.value->value;
            else if (summa_cose_scm__key_matches(k, "sub") && v->type == SummaSchemeStringType &&
                     v->value.string.value)
                claims.sub = v->value.string.value->value;
            else if (summa_cose_scm__key_matches(k, "aud") && v->type == SummaSchemeStringType &&
                     v->value.string.value)
                claims.aud = v->value.string.value->value;
            else if (summa_cose_scm__key_matches(k, "exp") && summa_scheme_number_to_i64(v, &claims.exp))
                claims.has_exp = true;
            else if (summa_cose_scm__key_matches(k, "nbf") && summa_scheme_number_to_i64(v, &claims.nbf))
                claims.has_nbf = true;
            else if (summa_cose_scm__key_matches(k, "iat") && summa_scheme_number_to_i64(v, &claims.iat))
                claims.has_iat = true;
            else if (summa_cose_scm__key_matches(k, "cti")) {
                const uint8_t* p = nullptr;
                size_t         n = 0u;
                if (summa_cose_scm__get_bytes(v, &p, &n)) {
                    claims.cti     = (uint8_t*)p;
                    claims.cti_len = n;
                }
            }
        }
        cur = cur.value.pair->cdr;
    }

    SummaCoseHeaderParams params = {.tagged = true};
    if (args->length == 3u)
        summa_cose_scm__parse_opts(&args->value[2], &params, nullptr, nullptr, nullptr);

    uint8_t*        cwt  = nullptr;
    size_t          clen = 0u;
    SummaCoseStatus st   = summa_cwt_sign_ed25519(&claims, seed, params.kid, params.kid_len, &cwt, &clen);
    if (st != SUMMA_COSE_OK) {
        snprintf(SUMMA_COSE_SCM__ERR, sizeof(SUMMA_COSE_SCM__ERR), "cwt-sign-ed25519 - %s", summa_cose_status_str(st));
        return summa_make_error(SUMMA_COSE_SCM__ERR);
    }
    *out = summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(cwt, clen));
    free(cwt);
    return summa_success();
}

static SummaSchemeError summa_cose_scm__native_cwt_verify([[maybe_unused]] const SummaSchemeEnvironment env,
                                                          const SummaList                               args,
                                                          [[maybe_unused]] void*                        userdata,
                                                          SummaSchemeValue*                             out) {
    const uint8_t *cwt = nullptr, *pub = nullptr;
    size_t         clen = 0u, publen = 0u;
    if (!args || args->length < 2u || args->length > 3u || !summa_cose_scm__get_bytes(&args->value[0], &cwt, &clen) ||
        !summa_cose_scm__get_bytes(&args->value[1], &pub, &publen) || publen != 32u) {
        return summa_make_error("cwt-verify-ed25519 - expects (token pub-32b [opts])");
    }

    SummaCwtValidateOpts opts = {0};
    if (args->length == 3u && args->value[2].type == SummaSchemePairType) {
        SummaSchemeValue cur = args->value[2];
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            const SummaSchemeValue* entry = &cur.value.pair->car;
            SummaSchemeValue        tmp   = {0};
            const SummaSchemeValue* v     = summa_cose_scm__entry_val(entry, &tmp);
            if (entry->type == SummaSchemePairType && v) {
                const SummaSchemeValue* k = &entry->value.pair->car;
                if (summa_cose_scm__key_matches(k, "now-unix"))
                    (void)summa_scheme_number_to_i64(v, &opts.now_unix);
                else if (summa_cose_scm__key_matches(k, "clock-skew"))
                    (void)summa_scheme_number_to_i64(v, &opts.clock_skew_sec);
                else if (summa_cose_scm__key_matches(k, "iss") && v->type == SummaSchemeStringType &&
                         v->value.string.value)
                    opts.expected_iss = v->value.string.value->value;
                else if (summa_cose_scm__key_matches(k, "aud") && v->type == SummaSchemeStringType &&
                         v->value.string.value)
                    opts.expected_aud = v->value.string.value->value;
                else if (summa_cose_scm__key_matches(k, "skip-time-check?"))
                    opts.skip_time_check = summa_scheme_truthy(v);
            }
            cur = cur.value.pair->cdr;
        }
    }

    SummaCwtClaims  claims = {0};
    SummaCoseStatus st     = summa_cwt_verify_ed25519(cwt, clen, pub, args->length == 3u ? &opts : nullptr, &claims);
    if (st != SUMMA_COSE_OK) {
        snprintf(
            SUMMA_COSE_SCM__ERR, sizeof(SUMMA_COSE_SCM__ERR), "cwt-verify-ed25519 - %s", summa_cose_status_str(st));
        return summa_make_error(SUMMA_COSE_SCM__ERR);
    }

    SummaSchemeValue items[7];
    size_t           n = 0u;
    if (claims.iss)
        items[n++] = summa_cose_scm__make_assoc("iss", summa_make_scheme_string(claims.iss));
    if (claims.sub)
        items[n++] = summa_cose_scm__make_assoc("sub", summa_make_scheme_string(claims.sub));
    if (claims.aud)
        items[n++] = summa_cose_scm__make_assoc("aud", summa_make_scheme_string(claims.aud));
    if (claims.has_exp)
        items[n++] = summa_cose_scm__make_assoc("exp", summa_make_scheme_integer(claims.exp));
    if (claims.has_nbf)
        items[n++] = summa_cose_scm__make_assoc("nbf", summa_make_scheme_integer(claims.nbf));
    if (claims.has_iat)
        items[n++] = summa_cose_scm__make_assoc("iat", summa_make_scheme_integer(claims.iat));
    if (claims.cti)
        items[n++] = summa_cose_scm__make_assoc(
            "cti", summa_make_scheme_bytevector(summa_scheme_bytevector_make_from_bytes(claims.cti, claims.cti_len)));

    *out = summa_scheme_list_from_array(items, n);
    summa_cwt_claims_free(&claims);
    return summa_success();
}

bool summa_cose_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;
    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"cose-sign1-ed25519", summa_cose_scm__native_sign1},
        {"cose-verify1-ed25519", summa_cose_scm__native_verify1},
        {"cose-mac0-create", summa_cose_scm__native_mac0_create},
        {"cose-mac0-verify", summa_cose_scm__native_mac0_verify},
        {"cose-encrypt0-chacha20", summa_cose_scm__native_encrypt0},
        {"cose-decrypt0-chacha20", summa_cose_scm__native_decrypt0},
        {"cwt-sign-ed25519", summa_cose_scm__native_cwt_sign},
        {"cwt-verify-ed25519", summa_cose_scm__native_cwt_verify},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }
    return true;
}

#endif /* SUMMA_COSE_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_COSE_SCHEME_IMPLEMENTATION */
