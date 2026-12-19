#ifndef SUMMA_COSE_H
#define SUMMA_COSE_H

/*
 * summa/crypto/cose.h — Zero-dependency ISO C23 RFC 9052/9053 COSE
 *                       (COSE_Sign1 Ed25519, COSE_Mac0 HMAC-SHA256/512,
 *                       COSE_Encrypt0 ChaCha20-Poly1305, COSE_Key) and
 *                       RFC 8392 CWT (CBOR Web Tokens).
 *
 * Layered directly on <summa/cbor/cbor.h> and <summa/crypto/crypto.h>.
 * Pure ISO C23 standard library only — zero external dependencies.
 * Define SUMMA_COSE_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/cbor/cbor.h>
#include <summa/crypto/crypto.h>

/* ── RFC 9052 / 9053 / 8392 Constants ─────────────────────────────────────── */

#define SUMMA_COSE_TAG_ENCRYPT0 16u
#define SUMMA_COSE_TAG_MAC0 17u
#define SUMMA_COSE_TAG_SIGN1 18u
#define SUMMA_COSE_TAG_CWT 61u

#define SUMMA_COSE_ALG_EDDSA (-8)
#define SUMMA_COSE_ALG_HMAC_256_256 5
#define SUMMA_COSE_ALG_HMAC_512_512 7
#define SUMMA_COSE_ALG_CHACHA20_POLY1305 24

#define SUMMA_COSE_HDR_ALG 1
#define SUMMA_COSE_HDR_CRIT 2
#define SUMMA_COSE_HDR_CONTENT_TYPE 3
#define SUMMA_COSE_HDR_KID 4
#define SUMMA_COSE_HDR_IV 5

#define SUMMA_COSE_KEY_KTY 1
#define SUMMA_COSE_KEY_KID 2
#define SUMMA_COSE_KEY_ALG 3
#define SUMMA_COSE_KEY_OKP_CRV (-1)
#define SUMMA_COSE_KEY_OKP_X (-2)
#define SUMMA_COSE_KEY_OKP_D (-4)
#define SUMMA_COSE_KEY_SYM_K (-1)

#define SUMMA_COSE_KTY_OKP 1
#define SUMMA_COSE_KTY_SYMMETRIC 4
#define SUMMA_COSE_CRV_ED25519 6

#define SUMMA_CWT_CLAIM_ISS 1
#define SUMMA_CWT_CLAIM_SUB 2
#define SUMMA_CWT_CLAIM_AUD 3
#define SUMMA_CWT_CLAIM_EXP 4
#define SUMMA_CWT_CLAIM_NBF 5
#define SUMMA_CWT_CLAIM_IAT 6
#define SUMMA_CWT_CLAIM_CTI 7

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum SummaCoseStatus {
    SUMMA_COSE_OK = 0,
    SUMMA_COSE_ERR_INVALID_ARG,
    SUMMA_COSE_ERR_CBOR,
    SUMMA_COSE_ERR_FORMAT,
    SUMMA_COSE_ERR_UNSUPPORTED_ALG,
    SUMMA_COSE_ERR_BAD_SIGNATURE,
    SUMMA_COSE_ERR_BAD_MAC,
    SUMMA_COSE_ERR_DECRYPT_FAILED,
    SUMMA_COSE_ERR_EXPIRED,
    SUMMA_COSE_ERR_NOT_YET_VALID,
    SUMMA_COSE_ERR_CLAIM_MISMATCH,
    SUMMA_COSE_ERR_OOM,
} SummaCoseStatus;

typedef struct SummaCoseHeaderParams {
    int64_t        alg;
    bool           has_alg;
    const uint8_t* kid;
    size_t         kid_len;
    const char*    content_type_text;
    int64_t        content_type_int;
    bool           has_content_type_int;
    const uint8_t* iv;
    size_t         iv_len;
    bool           tagged; /* caller sets explicitly; nullptr params => tagged=true */
} SummaCoseHeaderParams;

typedef struct SummaCoseResult {
    SummaCoseStatus status;
    uint8_t*        data;
    size_t          len;
    int64_t         alg;
    uint8_t*        kid;
    size_t          kid_len;
    char*           content_type;
    uint8_t         iv[12];
    bool            has_iv;
} SummaCoseResult;

typedef struct SummaCwtClaims {
    char*    iss;
    char*    sub;
    char*    aud;
    int64_t  exp;
    bool     has_exp;
    int64_t  nbf;
    bool     has_nbf;
    int64_t  iat;
    bool     has_iat;
    uint8_t* cti;
    size_t   cti_len;
} SummaCwtClaims;

typedef struct SummaCwtValidateOpts {
    int64_t     now_unix;
    int64_t     clock_skew_sec;
    const char* expected_iss;
    const char* expected_aud;
    bool        skip_time_check;
} SummaCwtValidateOpts;

/* ── API ──────────────────────────────────────────────────────────────────── */

const char* summa_cose_status_str(SummaCoseStatus st);
void        summa_cose_result_free(SummaCoseResult* r);
void        summa_cwt_claims_free(SummaCwtClaims* c);

/* COSE_Sign1 (Ed25519, RFC 9052 §4.4) */
SummaCoseStatus summa_cose_sign1_ed25519(const uint8_t*               payload,
                                         size_t                       payload_len,
                                         const uint8_t                seed[32],
                                         const uint8_t*               aad,
                                         size_t                       aad_len,
                                         const SummaCoseHeaderParams* params,
                                         uint8_t**                    out_cbor,
                                         size_t*                      out_len);
SummaCoseStatus summa_cose_verify1_ed25519(const uint8_t*   msg,
                                           size_t           msg_len,
                                           const uint8_t    pub[32],
                                           const uint8_t*   aad,
                                           size_t           aad_len,
                                           SummaCoseResult* out_res);

/* COSE_Mac0 (HMAC-SHA256 / HMAC-SHA512, RFC 9052 §6.3) */
SummaCoseStatus summa_cose_mac0_create(int64_t                      alg,
                                       const uint8_t*               payload,
                                       size_t                       payload_len,
                                       const uint8_t*               key,
                                       size_t                       key_len,
                                       const uint8_t*               aad,
                                       size_t                       aad_len,
                                       const SummaCoseHeaderParams* params,
                                       uint8_t**                    out_cbor,
                                       size_t*                      out_len);
SummaCoseStatus summa_cose_mac0_verify(const uint8_t*   msg,
                                       size_t           msg_len,
                                       const uint8_t*   key,
                                       size_t           key_len,
                                       const uint8_t*   aad,
                                       size_t           aad_len,
                                       SummaCoseResult* out_res);

/* COSE_Encrypt0 (ChaCha20-Poly1305, RFC 9052 §5.3 & RFC 9053 §4.3) */
SummaCoseStatus summa_cose_encrypt0_chacha20(const uint8_t*               plaintext,
                                             size_t                       plaintext_len,
                                             const uint8_t                key[32],
                                             const uint8_t*               nonce_or_null,
                                             const uint8_t*               aad,
                                             size_t                       aad_len,
                                             const SummaCoseHeaderParams* params,
                                             uint8_t**                    out_cbor,
                                             size_t*                      out_len);
SummaCoseStatus summa_cose_decrypt0_chacha20(const uint8_t*   msg,
                                             size_t           msg_len,
                                             const uint8_t    key[32],
                                             const uint8_t*   aad,
                                             size_t           aad_len,
                                             SummaCoseResult* out_res);

/* COSE_Key (RFC 9052 §7) */
SummaCoseStatus summa_cose_key_encode_ed25519(const uint8_t  pub[32],
                                              const uint8_t* seed_or_null,
                                              const uint8_t* kid,
                                              size_t         kid_len,
                                              uint8_t**      out_cbor,
                                              size_t*        out_len);
SummaCoseStatus summa_cose_key_decode_ed25519(const uint8_t* cbor,
                                              size_t         len,
                                              uint8_t        out_pub[32],
                                              uint8_t*       out_seed_or_null,
                                              bool*          out_has_seed,
                                              uint8_t**      out_kid,
                                              size_t*        out_kid_len);
SummaCoseStatus summa_cose_key_encode_symmetric(
    const uint8_t* key, size_t key_len, const uint8_t* kid, size_t kid_len, uint8_t** out_cbor, size_t* out_len);
SummaCoseStatus summa_cose_key_decode_symmetric(
    const uint8_t* cbor, size_t len, uint8_t** out_key, size_t* out_key_len, uint8_t** out_kid, size_t* out_kid_len);

/* CWT (RFC 8392) */
SummaCoseStatus summa_cwt_encode_claims(const SummaCwtClaims* claims, uint8_t** out_cbor, size_t* out_len);
SummaCoseStatus summa_cwt_decode_claims(const uint8_t* cbor, size_t len, SummaCwtClaims* out_claims);
SummaCoseStatus summa_cwt_validate_claims(const SummaCwtClaims* claims, const SummaCwtValidateOpts* opts);
SummaCoseStatus summa_cwt_sign_ed25519(const SummaCwtClaims* claims,
                                       const uint8_t         seed[32],
                                       const uint8_t*        kid,
                                       size_t                kid_len,
                                       uint8_t**             out_cwt,
                                       size_t*               out_len);
SummaCoseStatus summa_cwt_verify_ed25519(const uint8_t*              cwt,
                                         size_t                      cwt_len,
                                         const uint8_t               pub[32],
                                         const SummaCwtValidateOpts* opts,
                                         SummaCwtClaims*             out_claims);

#endif /* SUMMA_COSE_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_COSE_IMPLEMENTATION
#ifndef SUMMA_COSE_IMPLEMENTATION_ONCE
#define SUMMA_COSE_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Internal Helpers ─────────────────────────────────────────────────────── */

const char* summa_cose_status_str(SummaCoseStatus st) {
    switch (st) {
    case SUMMA_COSE_OK:
        return "ok";
    case SUMMA_COSE_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_COSE_ERR_CBOR:
        return "invalid CBOR";
    case SUMMA_COSE_ERR_FORMAT:
        return "malformed COSE structure";
    case SUMMA_COSE_ERR_UNSUPPORTED_ALG:
        return "unsupported algorithm";
    case SUMMA_COSE_ERR_BAD_SIGNATURE:
        return "invalid signature";
    case SUMMA_COSE_ERR_BAD_MAC:
        return "invalid MAC";
    case SUMMA_COSE_ERR_DECRYPT_FAILED:
        return "decryption/authentication failed";
    case SUMMA_COSE_ERR_EXPIRED:
        return "token expired";
    case SUMMA_COSE_ERR_NOT_YET_VALID:
        return "token not yet valid";
    case SUMMA_COSE_ERR_CLAIM_MISMATCH:
        return "claim mismatch";
    case SUMMA_COSE_ERR_OOM:
        return "out of memory";
    default:
        return "unknown error";
    }
}

void summa_cose_result_free(SummaCoseResult* r) {
    if (!r)
        return;
    free(r->data);
    free(r->kid);
    free(r->content_type);
    memset(r, 0, sizeof(*r));
}

void summa_cwt_claims_free(SummaCwtClaims* c) {
    if (!c)
        return;
    free(c->iss);
    free(c->sub);
    free(c->aud);
    free(c->cti);
    memset(c, 0, sizeof(*c));
}

static SummaCborValue summa_cose__bytes_safe(const uint8_t* data, size_t len) {
    static const uint8_t EMPTY = 0u;
    return summa_cbor_bytes((data && len > 0u) ? data : &EMPTY, len);
}

static SummaCoseStatus summa_cose__encode_det(const SummaCborValue* val, uint8_t** out_buf, size_t* out_len) {
    SummaCborEncodeOptions opts = {.deterministic = true, .preferred_float = true};
    SummaCborEncodeResult  er   = summa_cbor_encode_opts(val, &opts);
    if (er.status != SUMMA_CBOR_OK) {
        summa_cbor_free_encode(&er);
        return er.status == SUMMA_CBOR_ERR_OOM ? SUMMA_COSE_ERR_OOM : SUMMA_COSE_ERR_CBOR;
    }
    *out_buf = er.data;
    *out_len = er.len;
    return SUMMA_COSE_OK;
}

static SummaCoseStatus summa_cose__decode_strict(const uint8_t* data, size_t len, SummaCborValue* out_val) {
    SummaCborDecodeOptions opts = summa_cbor_default_decode_options();
    opts.strict_utf8            = true;
    opts.reject_duplicate_keys  = true;
    opts.allow_indefinite       = false;
    opts.allow_trailing_bytes   = false;
    SummaCborDecodeResult dr    = summa_cbor_decode_opts(data, len, &opts);
    if (dr.status != SUMMA_CBOR_OK) {
        summa_cbor_free(&dr.value);
        return SUMMA_COSE_ERR_CBOR;
    }
    *out_val = dr.value;
    return SUMMA_COSE_OK;
}

static bool summa_cose__dup_bytes(const uint8_t* src, size_t len, uint8_t** out_ptr, size_t* out_len) {
    uint8_t* p = (uint8_t*)malloc(len > 0u ? len : 1u);
    if (!p)
        return false;
    if (len > 0u && src)
        memcpy(p, src, len);
    *out_ptr = p;
    *out_len = len;
    return true;
}

static char* summa_cose__dup_str_n(const char* src, size_t len) {
    char* p = (char*)malloc(len + 1u);
    if (!p)
        return nullptr;
    if (len > 0u && src)
        memcpy(p, src, len);
    p[len] = '\0';
    return p;
}

static SummaCoseStatus summa_cose__build_headers(int64_t                      alg,
                                                 const SummaCoseHeaderParams* params,
                                                 bool                         include_iv_unprot,
                                                 const uint8_t                iv12[12],
                                                 uint8_t**                    out_prot_bytes,
                                                 size_t*                      out_prot_len,
                                                 SummaCborValue*              out_unprot) {
    SummaCborValue prot = summa_cbor_map();
    if (!summa_cbor_map_set_int(&prot, SUMMA_COSE_HDR_ALG, summa_cbor_int(alg))) {
        summa_cbor_free(&prot);
        return SUMMA_COSE_ERR_OOM;
    }
    if (params) {
        if (params->content_type_text) {
            SummaCborValue ct = summa_cbor_text(params->content_type_text);
            if (!summa_cbor_map_set_int(&prot, SUMMA_COSE_HDR_CONTENT_TYPE, ct)) {
                summa_cbor_free(&ct);
                summa_cbor_free(&prot);
                return SUMMA_COSE_ERR_OOM;
            }
        } else if (params->has_content_type_int) {
            if (!summa_cbor_map_set_int(
                    &prot, SUMMA_COSE_HDR_CONTENT_TYPE, summa_cbor_int(params->content_type_int))) {
                summa_cbor_free(&prot);
                return SUMMA_COSE_ERR_OOM;
            }
        }
    }

    SummaCoseStatus st = summa_cose__encode_det(&prot, out_prot_bytes, out_prot_len);
    summa_cbor_free(&prot);
    if (st != SUMMA_COSE_OK)
        return st;

    SummaCborValue unprot = summa_cbor_map();
    if (params && params->kid && params->kid_len > 0u) {
        SummaCborValue kv = summa_cose__bytes_safe(params->kid, params->kid_len);
        if (!summa_cbor_map_set_int(&unprot, SUMMA_COSE_HDR_KID, kv)) {
            summa_cbor_free(&kv);
            summa_cbor_free(&unprot);
            free(*out_prot_bytes);
            *out_prot_bytes = nullptr;
            return SUMMA_COSE_ERR_OOM;
        }
    }
    if (include_iv_unprot && iv12) {
        SummaCborValue ivv = summa_cose__bytes_safe(iv12, 12u);
        if (!summa_cbor_map_set_int(&unprot, SUMMA_COSE_HDR_IV, ivv)) {
            summa_cbor_free(&ivv);
            summa_cbor_free(&unprot);
            free(*out_prot_bytes);
            *out_prot_bytes = nullptr;
            return SUMMA_COSE_ERR_OOM;
        }
    }
    *out_unprot = unprot;
    return SUMMA_COSE_OK;
}

static SummaCoseStatus summa_cose__encode_structure(const char*    context,
                                                    const uint8_t* prot_bstr,
                                                    size_t         prot_len,
                                                    const uint8_t* aad,
                                                    size_t         aad_len,
                                                    bool           has_payload,
                                                    const uint8_t* payload,
                                                    size_t         payload_len,
                                                    uint8_t**      out_buf,
                                                    size_t*        out_len) {
    SummaCborValue arr = summa_cbor_array();
    SummaCborValue v0  = summa_cbor_text(context);
    SummaCborValue v1  = summa_cose__bytes_safe(prot_bstr, prot_len);
    SummaCborValue v2  = summa_cose__bytes_safe(aad, aad_len);

    if (!summa_cbor_array_push(&arr, v0)) {
        summa_cbor_free(&v0);
        summa_cbor_free(&v1);
        summa_cbor_free(&v2);
        summa_cbor_free(&arr);
        return SUMMA_COSE_ERR_OOM;
    }
    if (!summa_cbor_array_push(&arr, v1)) {
        summa_cbor_free(&v1);
        summa_cbor_free(&v2);
        summa_cbor_free(&arr);
        return SUMMA_COSE_ERR_OOM;
    }
    if (!summa_cbor_array_push(&arr, v2)) {
        summa_cbor_free(&v2);
        summa_cbor_free(&arr);
        return SUMMA_COSE_ERR_OOM;
    }
    if (has_payload) {
        SummaCborValue v3 = summa_cose__bytes_safe(payload, payload_len);
        if (!summa_cbor_array_push(&arr, v3)) {
            summa_cbor_free(&v3);
            summa_cbor_free(&arr);
            return SUMMA_COSE_ERR_OOM;
        }
    }

    SummaCoseStatus st = summa_cose__encode_det(&arr, out_buf, out_len);
    summa_cbor_free(&arr);
    return st;
}

static SummaCoseStatus summa_cose__unwrap_arr(const SummaCborValue*  root,
                                              uint64_t               expected_tag,
                                              size_t                 expected_len,
                                              const SummaCborValue** out_arr) {
    const SummaCborValue* cur = root;
    if (cur->type == SUMMA_CBOR_TAG && cur->as.tag) {
        if (cur->as.tag->number != expected_tag)
            return SUMMA_COSE_ERR_FORMAT;
        cur = &cur->as.tag->value;
    }
    if (cur->type != SUMMA_CBOR_ARRAY || summa_cbor_array_len(cur) != expected_len)
        return SUMMA_COSE_ERR_FORMAT;
    *out_arr = cur;
    return SUMMA_COSE_OK;
}

static SummaCoseStatus summa_cose__parse_hdr_meta(const uint8_t*        prot_bytes,
                                                  size_t                prot_len,
                                                  const SummaCborValue* unprot,
                                                  int64_t*              out_alg,
                                                  uint8_t**             out_kid,
                                                  size_t*               out_kid_len,
                                                  char**                out_ct,
                                                  uint8_t               out_iv[12],
                                                  bool*                 out_has_iv) {
    if (unprot->type != SUMMA_CBOR_MAP)
        return SUMMA_COSE_ERR_FORMAT;

    SummaCborValue prot_map = summa_cbor_map();
    if (prot_len > 0u) {
        SummaCoseStatus st = summa_cose__decode_strict(prot_bytes, prot_len, &prot_map);
        if (st != SUMMA_COSE_OK || prot_map.type != SUMMA_CBOR_MAP) {
            summa_cbor_free(&prot_map);
            return SUMMA_COSE_ERR_FORMAT;
        }
    }

    const SummaCborValue* alg_v = summa_cbor_map_get_int(&prot_map, SUMMA_COSE_HDR_ALG);
    if (!alg_v || !summa_cbor_as_i64(alg_v, out_alg)) {
        summa_cbor_free(&prot_map);
        return SUMMA_COSE_ERR_FORMAT;
    }

    const SummaCborValue* kid_v = summa_cbor_map_get_int(&prot_map, SUMMA_COSE_HDR_KID);
    if (!kid_v)
        kid_v = summa_cbor_map_get_int(unprot, SUMMA_COSE_HDR_KID);
    if (kid_v && kid_v->type == SUMMA_CBOR_BYTES && out_kid && out_kid_len) {
        if (!summa_cose__dup_bytes(kid_v->as.bytes.data, kid_v->as.bytes.len, out_kid, out_kid_len)) {
            summa_cbor_free(&prot_map);
            return SUMMA_COSE_ERR_OOM;
        }
    }

    const SummaCborValue* ct_v = summa_cbor_map_get_int(&prot_map, SUMMA_COSE_HDR_CONTENT_TYPE);
    if (!ct_v)
        ct_v = summa_cbor_map_get_int(unprot, SUMMA_COSE_HDR_CONTENT_TYPE);
    if (ct_v && out_ct) {
        if (ct_v->type == SUMMA_CBOR_TEXT) {
            *out_ct = summa_cose__dup_str_n(ct_v->as.text.data, ct_v->as.text.len);
        } else {
            int64_t cti = 0;
            if (summa_cbor_as_i64(ct_v, &cti)) {
                char buf[32];
                snprintf(buf, sizeof(buf), "%lld", (long long)cti);
                *out_ct = summa_cose__dup_str_n(buf, strlen(buf));
            }
        }
    }

    if (out_iv && out_has_iv) {
        *out_has_iv                = false;
        const SummaCborValue* iv_v = summa_cbor_map_get_int(unprot, SUMMA_COSE_HDR_IV);
        if (!iv_v)
            iv_v = summa_cbor_map_get_int(&prot_map, SUMMA_COSE_HDR_IV);
        if (iv_v && iv_v->type == SUMMA_CBOR_BYTES && iv_v->as.bytes.len == 12u) {
            memcpy(out_iv, iv_v->as.bytes.data, 12u);
            *out_has_iv = true;
        }
    }

    summa_cbor_free(&prot_map);
    return SUMMA_COSE_OK;
}

static SummaCoseStatus
summa_cose__finalize_envelope(uint64_t tag_num, bool tagged, SummaCborValue arr, uint8_t** out_cbor, size_t* out_len) {
    SummaCborValue top = arr;
    if (tagged) {
        bool ok = false;
        top     = summa_cbor_tag(tag_num, arr, &ok);
        if (!ok) {
            summa_cbor_free(&arr);
            return SUMMA_COSE_ERR_OOM;
        }
    }
    SummaCoseStatus st = summa_cose__encode_det(&top, out_cbor, out_len);
    summa_cbor_free(&top);
    return st;
}

/* ── COSE_Sign1 (Ed25519) ─────────────────────────────────────────────────── */

SummaCoseStatus summa_cose_sign1_ed25519(const uint8_t*               payload,
                                         size_t                       payload_len,
                                         const uint8_t                seed[32],
                                         const uint8_t*               aad,
                                         size_t                       aad_len,
                                         const SummaCoseHeaderParams* params,
                                         uint8_t**                    out_cbor,
                                         size_t*                      out_len) {
    if ((!payload && payload_len > 0u) || !seed || (!aad && aad_len > 0u) || !out_cbor || !out_len)
        return SUMMA_COSE_ERR_INVALID_ARG;

    uint8_t*        prot_bytes = nullptr;
    size_t          prot_len   = 0u;
    SummaCborValue  unprot     = summa_cbor_map();
    SummaCoseStatus st =
        summa_cose__build_headers(SUMMA_COSE_ALG_EDDSA, params, false, nullptr, &prot_bytes, &prot_len, &unprot);
    if (st != SUMMA_COSE_OK)
        return st;

    uint8_t* to_sign     = nullptr;
    size_t   to_sign_len = 0u;
    st                   = summa_cose__encode_structure(
        "Signature1", prot_bytes, prot_len, aad, aad_len, true, payload, payload_len, &to_sign, &to_sign_len);
    if (st != SUMMA_COSE_OK) {
        free(prot_bytes);
        summa_cbor_free(&unprot);
        return st;
    }

    uint8_t sig[64];
    summa_ed25519_sign(sig, to_sign, to_sign_len, seed);
    free(to_sign);

    SummaCborValue arr = summa_cbor_array();
    SummaCborValue v0  = summa_cose__bytes_safe(prot_bytes, prot_len);
    SummaCborValue v2  = summa_cose__bytes_safe(payload, payload_len);
    SummaCborValue v3  = summa_cose__bytes_safe(sig, sizeof(sig));
    free(prot_bytes);

    if (!summa_cbor_array_push(&arr, v0) || !summa_cbor_array_push(&arr, unprot) || !summa_cbor_array_push(&arr, v2) ||
        !summa_cbor_array_push(&arr, v3)) {
        summa_cbor_free(&arr);
        return SUMMA_COSE_ERR_OOM;
    }
    bool tagged = params ? params->tagged : true;
    return summa_cose__finalize_envelope(SUMMA_COSE_TAG_SIGN1, tagged, arr, out_cbor, out_len);
}

SummaCoseStatus summa_cose_verify1_ed25519(const uint8_t*   msg,
                                           size_t           msg_len,
                                           const uint8_t    pub[32],
                                           const uint8_t*   aad,
                                           size_t           aad_len,
                                           SummaCoseResult* out_res) {
    if (!msg || !pub || (!aad && aad_len > 0u) || !out_res)
        return SUMMA_COSE_ERR_INVALID_ARG;
    memset(out_res, 0, sizeof(*out_res));

    SummaCborValue  root = summa_cbor_null();
    SummaCoseStatus st   = summa_cose__decode_strict(msg, msg_len, &root);
    if (st != SUMMA_COSE_OK)
        return st;

    const SummaCborValue* arr = nullptr;
    st                        = summa_cose__unwrap_arr(&root, SUMMA_COSE_TAG_SIGN1, 4u, &arr);
    if (st != SUMMA_COSE_OK) {
        summa_cbor_free(&root);
        return st;
    }

    const SummaCborValue* prot_v    = summa_cbor_array_get(arr, 0u);
    const SummaCborValue* unprot_v  = summa_cbor_array_get(arr, 1u);
    const SummaCborValue* payload_v = summa_cbor_array_get(arr, 2u);
    const SummaCborValue* sig_v     = summa_cbor_array_get(arr, 3u);
    if (!prot_v || prot_v->type != SUMMA_CBOR_BYTES || !unprot_v || !payload_v ||
        payload_v->type != SUMMA_CBOR_BYTES || !sig_v || sig_v->type != SUMMA_CBOR_BYTES ||
        sig_v->as.bytes.len != 64u) {
        summa_cbor_free(&root);
        return SUMMA_COSE_ERR_FORMAT;
    }

    st = summa_cose__parse_hdr_meta(prot_v->as.bytes.data,
                                    prot_v->as.bytes.len,
                                    unprot_v,
                                    &out_res->alg,
                                    &out_res->kid,
                                    &out_res->kid_len,
                                    &out_res->content_type,
                                    nullptr,
                                    nullptr);
    if (st != SUMMA_COSE_OK || out_res->alg != SUMMA_COSE_ALG_EDDSA) {
        summa_cose_result_free(out_res);
        summa_cbor_free(&root);
        return st != SUMMA_COSE_OK ? st : SUMMA_COSE_ERR_UNSUPPORTED_ALG;
    }

    uint8_t* to_verify     = nullptr;
    size_t   to_verify_len = 0u;
    st                     = summa_cose__encode_structure("Signature1",
                                                          prot_v->as.bytes.data,
                                                          prot_v->as.bytes.len,
                                                          aad,
                                                          aad_len,
                                                          true,
                                                          payload_v->as.bytes.data,
                                                          payload_v->as.bytes.len,
                                                          &to_verify,
                                                          &to_verify_len);
    if (st != SUMMA_COSE_OK) {
        summa_cose_result_free(out_res);
        summa_cbor_free(&root);
        return st;
    }

    bool ok = summa_ed25519_verify(sig_v->as.bytes.data, to_verify, to_verify_len, pub);
    free(to_verify);
    if (!ok) {
        summa_cose_result_free(out_res);
        summa_cbor_free(&root);
        return SUMMA_COSE_ERR_BAD_SIGNATURE;
    }

    if (!summa_cose__dup_bytes(payload_v->as.bytes.data, payload_v->as.bytes.len, &out_res->data, &out_res->len)) {
        summa_cose_result_free(out_res);
        summa_cbor_free(&root);
        return SUMMA_COSE_ERR_OOM;
    }
    summa_cbor_free(&root);
    out_res->status = SUMMA_COSE_OK;
    return SUMMA_COSE_OK;
}

/* ── COSE_Mac0 (HMAC-SHA256 / HMAC-SHA512) ────────────────────────────────── */

SummaCoseStatus summa_cose_mac0_create(int64_t                      alg,
                                       const uint8_t*               payload,
                                       size_t                       payload_len,
                                       const uint8_t*               key,
                                       size_t                       key_len,
                                       const uint8_t*               aad,
                                       size_t                       aad_len,
                                       const SummaCoseHeaderParams* params,
                                       uint8_t**                    out_cbor,
                                       size_t*                      out_len) {
    if ((alg != SUMMA_COSE_ALG_HMAC_256_256 && alg != SUMMA_COSE_ALG_HMAC_512_512) || (!payload && payload_len > 0u) ||
        !key || (!aad && aad_len > 0u) || !out_cbor || !out_len) {
        return alg != SUMMA_COSE_ALG_HMAC_256_256 && alg != SUMMA_COSE_ALG_HMAC_512_512
                   ? SUMMA_COSE_ERR_UNSUPPORTED_ALG
                   : SUMMA_COSE_ERR_INVALID_ARG;
    }

    uint8_t*        prot_bytes = nullptr;
    size_t          prot_len   = 0u;
    SummaCborValue  unprot     = summa_cbor_map();
    SummaCoseStatus st = summa_cose__build_headers(alg, params, false, nullptr, &prot_bytes, &prot_len, &unprot);
    if (st != SUMMA_COSE_OK)
        return st;

    uint8_t* mac_in     = nullptr;
    size_t   mac_in_len = 0u;
    st                  = summa_cose__encode_structure(
        "MAC0", prot_bytes, prot_len, aad, aad_len, true, payload, payload_len, &mac_in, &mac_in_len);
    if (st != SUMMA_COSE_OK) {
        free(prot_bytes);
        summa_cbor_free(&unprot);
        return st;
    }

    uint8_t tag[64];
    size_t  tag_len = (alg == SUMMA_COSE_ALG_HMAC_256_256) ? 32u : 64u;
    if (alg == SUMMA_COSE_ALG_HMAC_256_256)
        summa_hmac_sha256(key, key_len, mac_in, mac_in_len, tag);
    else
        summa_hmac_sha512(key, key_len, mac_in, mac_in_len, tag);
    free(mac_in);

    SummaCborValue arr = summa_cbor_array();
    SummaCborValue v0  = summa_cose__bytes_safe(prot_bytes, prot_len);
    SummaCborValue v2  = summa_cose__bytes_safe(payload, payload_len);
    SummaCborValue v3  = summa_cose__bytes_safe(tag, tag_len);
    free(prot_bytes);

    if (!summa_cbor_array_push(&arr, v0) || !summa_cbor_array_push(&arr, unprot) || !summa_cbor_array_push(&arr, v2) ||
        !summa_cbor_array_push(&arr, v3)) {
        summa_cbor_free(&arr);
        return SUMMA_COSE_ERR_OOM;
    }
    bool tagged = params ? params->tagged : true;
    return summa_cose__finalize_envelope(SUMMA_COSE_TAG_MAC0, tagged, arr, out_cbor, out_len);
}

SummaCoseStatus summa_cose_mac0_verify(const uint8_t*   msg,
                                       size_t           msg_len,
                                       const uint8_t*   key,
                                       size_t           key_len,
                                       const uint8_t*   aad,
                                       size_t           aad_len,
                                       SummaCoseResult* out_res) {
    if (!msg || !key || (!aad && aad_len > 0u) || !out_res)
        return SUMMA_COSE_ERR_INVALID_ARG;
    memset(out_res, 0, sizeof(*out_res));

    SummaCborValue  root = summa_cbor_null();
    SummaCoseStatus st   = summa_cose__decode_strict(msg, msg_len, &root);
    if (st != SUMMA_COSE_OK)
        return st;

    const SummaCborValue* arr = nullptr;
    st                        = summa_cose__unwrap_arr(&root, SUMMA_COSE_TAG_MAC0, 4u, &arr);
    if (st != SUMMA_COSE_OK) {
        summa_cbor_free(&root);
        return st;
    }

    const SummaCborValue* prot_v    = summa_cbor_array_get(arr, 0u);
    const SummaCborValue* unprot_v  = summa_cbor_array_get(arr, 1u);
    const SummaCborValue* payload_v = summa_cbor_array_get(arr, 2u);
    const SummaCborValue* tag_v     = summa_cbor_array_get(arr, 3u);
    if (!prot_v || prot_v->type != SUMMA_CBOR_BYTES || !unprot_v || !payload_v ||
        payload_v->type != SUMMA_CBOR_BYTES || !tag_v || tag_v->type != SUMMA_CBOR_BYTES) {
        summa_cbor_free(&root);
        return SUMMA_COSE_ERR_FORMAT;
    }

    st = summa_cose__parse_hdr_meta(prot_v->as.bytes.data,
                                    prot_v->as.bytes.len,
                                    unprot_v,
                                    &out_res->alg,
                                    &out_res->kid,
                                    &out_res->kid_len,
                                    &out_res->content_type,
                                    nullptr,
                                    nullptr);
    if (st != SUMMA_COSE_OK) {
        summa_cose_result_free(out_res);
        summa_cbor_free(&root);
        return st;
    }
    if ((out_res->alg != SUMMA_COSE_ALG_HMAC_256_256 && out_res->alg != SUMMA_COSE_ALG_HMAC_512_512)) {
        summa_cose_result_free(out_res);
        summa_cbor_free(&root);
        return SUMMA_COSE_ERR_UNSUPPORTED_ALG;
    }
    size_t want_tag_len = (out_res->alg == SUMMA_COSE_ALG_HMAC_256_256) ? 32u : 64u;
    if (tag_v->as.bytes.len != want_tag_len) {
        summa_cose_result_free(out_res);
        summa_cbor_free(&root);
        return SUMMA_COSE_ERR_FORMAT;
    }

    uint8_t* mac_in     = nullptr;
    size_t   mac_in_len = 0u;
    st                  = summa_cose__encode_structure("MAC0",
                                                       prot_v->as.bytes.data,
                                                       prot_v->as.bytes.len,
                                                       aad,
                                                       aad_len,
                                                       true,
                                                       payload_v->as.bytes.data,
                                                       payload_v->as.bytes.len,
                                                       &mac_in,
                                                       &mac_in_len);
    if (st != SUMMA_COSE_OK) {
        summa_cose_result_free(out_res);
        summa_cbor_free(&root);
        return st;
    }

    bool ok = (out_res->alg == SUMMA_COSE_ALG_HMAC_256_256)
                  ? summa_hmac_sha256_verify(key, key_len, mac_in, mac_in_len, tag_v->as.bytes.data)
                  : summa_hmac_sha512_verify(key, key_len, mac_in, mac_in_len, tag_v->as.bytes.data);
    free(mac_in);
    if (!ok) {
        summa_cose_result_free(out_res);
        summa_cbor_free(&root);
        return SUMMA_COSE_ERR_BAD_MAC;
    }
    if (!summa_cose__dup_bytes(payload_v->as.bytes.data, payload_v->as.bytes.len, &out_res->data, &out_res->len)) {
        summa_cose_result_free(out_res);
        summa_cbor_free(&root);
        return SUMMA_COSE_ERR_OOM;
    }
    summa_cbor_free(&root);
    out_res->status = SUMMA_COSE_OK;
    return SUMMA_COSE_OK;
}

/* ── COSE_Encrypt0 (ChaCha20-Poly1305) ────────────────────────────────────── */

SummaCoseStatus summa_cose_encrypt0_chacha20(const uint8_t*               plaintext,
                                             size_t                       plaintext_len,
                                             const uint8_t                key[32],
                                             const uint8_t*               nonce_or_null,
                                             const uint8_t*               aad,
                                             size_t                       aad_len,
                                             const SummaCoseHeaderParams* params,
                                             uint8_t**                    out_cbor,
                                             size_t*                      out_len) {
    if ((!plaintext && plaintext_len > 0u) || !key || (!aad && aad_len > 0u) || !out_cbor || !out_len)
        return SUMMA_COSE_ERR_INVALID_ARG;

    uint8_t iv[12];
    if (nonce_or_null) {
        memcpy(iv, nonce_or_null, 12u);
    } else if (params && params->iv && params->iv_len == 12u) {
        memcpy(iv, params->iv, 12u);
    } else if (!summa_crypto_random_bytes(iv, sizeof(iv))) {
        return SUMMA_COSE_ERR_INVALID_ARG;
    }

    uint8_t*        prot_bytes = nullptr;
    size_t          prot_len   = 0u;
    SummaCborValue  unprot     = summa_cbor_map();
    SummaCoseStatus st =
        summa_cose__build_headers(SUMMA_COSE_ALG_CHACHA20_POLY1305, params, true, iv, &prot_bytes, &prot_len, &unprot);
    if (st != SUMMA_COSE_OK)
        return st;

    uint8_t* enc_aad     = nullptr;
    size_t   enc_aad_len = 0u;
    st                   = summa_cose__encode_structure(
        "Encrypt0", prot_bytes, prot_len, aad, aad_len, false, nullptr, 0u, &enc_aad, &enc_aad_len);
    if (st != SUMMA_COSE_OK) {
        free(prot_bytes);
        summa_cbor_free(&unprot);
        return st;
    }

    uint8_t* ct = (uint8_t*)malloc(plaintext_len + 16u);
    if (!ct) {
        free(enc_aad);
        free(prot_bytes);
        summa_cbor_free(&unprot);
        return SUMMA_COSE_ERR_OOM;
    }
    bool ok = summa_chacha20_poly1305_encrypt(
        key, iv, enc_aad, enc_aad_len, plaintext, plaintext_len, ct, ct + plaintext_len);
    free(enc_aad);
    if (!ok) {
        free(ct);
        free(prot_bytes);
        summa_cbor_free(&unprot);
        return SUMMA_COSE_ERR_FORMAT;
    }

    SummaCborValue arr = summa_cbor_array();
    SummaCborValue v0  = summa_cose__bytes_safe(prot_bytes, prot_len);
    SummaCborValue v2  = summa_cose__bytes_safe(ct, plaintext_len + 16u);
    free(prot_bytes);
    free(ct);

    if (!summa_cbor_array_push(&arr, v0) || !summa_cbor_array_push(&arr, unprot) || !summa_cbor_array_push(&arr, v2)) {
        summa_cbor_free(&arr);
        return SUMMA_COSE_ERR_OOM;
    }
    bool tagged = params ? params->tagged : true;
    return summa_cose__finalize_envelope(SUMMA_COSE_TAG_ENCRYPT0, tagged, arr, out_cbor, out_len);
}

SummaCoseStatus summa_cose_decrypt0_chacha20(const uint8_t*   msg,
                                             size_t           msg_len,
                                             const uint8_t    key[32],
                                             const uint8_t*   aad,
                                             size_t           aad_len,
                                             SummaCoseResult* out_res) {
    if (!msg || !key || (!aad && aad_len > 0u) || !out_res)
        return SUMMA_COSE_ERR_INVALID_ARG;
    memset(out_res, 0, sizeof(*out_res));

    SummaCborValue  root = summa_cbor_null();
    SummaCoseStatus st   = summa_cose__decode_strict(msg, msg_len, &root);
    if (st != SUMMA_COSE_OK)
        return st;

    const SummaCborValue* arr = nullptr;
    st                        = summa_cose__unwrap_arr(&root, SUMMA_COSE_TAG_ENCRYPT0, 3u, &arr);
    if (st != SUMMA_COSE_OK) {
        summa_cbor_free(&root);
        return st;
    }

    const SummaCborValue* prot_v   = summa_cbor_array_get(arr, 0u);
    const SummaCborValue* unprot_v = summa_cbor_array_get(arr, 1u);
    const SummaCborValue* ct_v     = summa_cbor_array_get(arr, 2u);
    if (!prot_v || prot_v->type != SUMMA_CBOR_BYTES || !unprot_v || !ct_v || ct_v->type != SUMMA_CBOR_BYTES ||
        ct_v->as.bytes.len < 16u) {
        summa_cbor_free(&root);
        return SUMMA_COSE_ERR_FORMAT;
    }

    st = summa_cose__parse_hdr_meta(prot_v->as.bytes.data,
                                    prot_v->as.bytes.len,
                                    unprot_v,
                                    &out_res->alg,
                                    &out_res->kid,
                                    &out_res->kid_len,
                                    &out_res->content_type,
                                    out_res->iv,
                                    &out_res->has_iv);
    if (st != SUMMA_COSE_OK || out_res->alg != SUMMA_COSE_ALG_CHACHA20_POLY1305 || !out_res->has_iv) {
        int64_t got_alg = out_res->alg;
        summa_cose_result_free(out_res);
        summa_cbor_free(&root);
        if (st != SUMMA_COSE_OK)
            return st;
        return got_alg != SUMMA_COSE_ALG_CHACHA20_POLY1305 ? SUMMA_COSE_ERR_UNSUPPORTED_ALG : SUMMA_COSE_ERR_FORMAT;
    }

    uint8_t* enc_aad     = nullptr;
    size_t   enc_aad_len = 0u;
    st                   = summa_cose__encode_structure("Encrypt0",
                                                        prot_v->as.bytes.data,
                                                        prot_v->as.bytes.len,
                                                        aad,
                                                        aad_len,
                                                        false,
                                                        nullptr,
                                                        0u,
                                                        &enc_aad,
                                                        &enc_aad_len);
    if (st != SUMMA_COSE_OK) {
        summa_cose_result_free(out_res);
        summa_cbor_free(&root);
        return st;
    }

    size_t   pt_len = ct_v->as.bytes.len - 16u;
    uint8_t* pt     = (uint8_t*)malloc(pt_len > 0u ? pt_len : 1u);
    if (!pt) {
        free(enc_aad);
        summa_cose_result_free(out_res);
        summa_cbor_free(&root);
        return SUMMA_COSE_ERR_OOM;
    }

    bool ok = summa_chacha20_poly1305_decrypt(
        key, out_res->iv, enc_aad, enc_aad_len, ct_v->as.bytes.data, pt_len, ct_v->as.bytes.data + pt_len, pt);
    free(enc_aad);
    summa_cbor_free(&root);
    if (!ok) {
        summa_crypto_wipe(pt, pt_len);
        free(pt);
        summa_cose_result_free(out_res);
        return SUMMA_COSE_ERR_DECRYPT_FAILED;
    }
    out_res->data   = pt;
    out_res->len    = pt_len;
    out_res->status = SUMMA_COSE_OK;
    return SUMMA_COSE_OK;
}

/* ── COSE_Key (OKP Ed25519 & Symmetric) ───────────────────────────────────── */

SummaCoseStatus summa_cose_key_encode_ed25519(const uint8_t  pub[32],
                                              const uint8_t* seed_or_null,
                                              const uint8_t* kid,
                                              size_t         kid_len,
                                              uint8_t**      out_cbor,
                                              size_t*        out_len) {
    if (!pub || !out_cbor || !out_len)
        return SUMMA_COSE_ERR_INVALID_ARG;
    SummaCborValue m = summa_cbor_map();
    if (!summa_cbor_map_set_int(&m, SUMMA_COSE_KEY_KTY, summa_cbor_int(SUMMA_COSE_KTY_OKP)) ||
        !summa_cbor_map_set_int(&m, SUMMA_COSE_KEY_ALG, summa_cbor_int(SUMMA_COSE_ALG_EDDSA)) ||
        !summa_cbor_map_set_int(&m, SUMMA_COSE_KEY_OKP_CRV, summa_cbor_int(SUMMA_COSE_CRV_ED25519)) ||
        !summa_cbor_map_set_int(&m, SUMMA_COSE_KEY_OKP_X, summa_cose__bytes_safe(pub, 32u))) {
        summa_cbor_free(&m);
        return SUMMA_COSE_ERR_OOM;
    }
    if (seed_or_null && !summa_cbor_map_set_int(&m, SUMMA_COSE_KEY_OKP_D, summa_cose__bytes_safe(seed_or_null, 32u))) {
        summa_cbor_free(&m);
        return SUMMA_COSE_ERR_OOM;
    }
    if (kid && kid_len > 0u && !summa_cbor_map_set_int(&m, SUMMA_COSE_KEY_KID, summa_cose__bytes_safe(kid, kid_len))) {
        summa_cbor_free(&m);
        return SUMMA_COSE_ERR_OOM;
    }
    SummaCoseStatus st = summa_cose__encode_det(&m, out_cbor, out_len);
    summa_cbor_free(&m);
    return st;
}

SummaCoseStatus summa_cose_key_decode_ed25519(const uint8_t* cbor,
                                              size_t         len,
                                              uint8_t        out_pub[32],
                                              uint8_t*       out_seed_or_null,
                                              bool*          out_has_seed,
                                              uint8_t**      out_kid,
                                              size_t*        out_kid_len) {
    if (!cbor || !out_pub)
        return SUMMA_COSE_ERR_INVALID_ARG;
    if (out_has_seed)
        *out_has_seed = false;
    if (out_kid)
        *out_kid = nullptr;
    if (out_kid_len)
        *out_kid_len = 0u;

    SummaCborValue  m  = summa_cbor_null();
    SummaCoseStatus st = summa_cose__decode_strict(cbor, len, &m);
    if (st != SUMMA_COSE_OK || m.type != SUMMA_CBOR_MAP) {
        summa_cbor_free(&m);
        return st != SUMMA_COSE_OK ? st : SUMMA_COSE_ERR_FORMAT;
    }

    int64_t               kty = 0, crv = 0;
    const SummaCborValue* kv = summa_cbor_map_get_int(&m, SUMMA_COSE_KEY_KTY);
    const SummaCborValue* cv = summa_cbor_map_get_int(&m, SUMMA_COSE_KEY_OKP_CRV);
    const SummaCborValue* xv = summa_cbor_map_get_int(&m, SUMMA_COSE_KEY_OKP_X);
    if (!kv || !summa_cbor_as_i64(kv, &kty) || kty != SUMMA_COSE_KTY_OKP || !cv || !summa_cbor_as_i64(cv, &crv) ||
        crv != SUMMA_COSE_CRV_ED25519 || !xv || xv->type != SUMMA_CBOR_BYTES || xv->as.bytes.len != 32u) {
        summa_cbor_free(&m);
        return SUMMA_COSE_ERR_FORMAT;
    }
    memcpy(out_pub, xv->as.bytes.data, 32u);

    const SummaCborValue* dv = summa_cbor_map_get_int(&m, SUMMA_COSE_KEY_OKP_D);
    if (dv) {
        if (dv->type != SUMMA_CBOR_BYTES || dv->as.bytes.len != 32u) {
            summa_cbor_free(&m);
            return SUMMA_COSE_ERR_FORMAT;
        }
        if (out_seed_or_null)
            memcpy(out_seed_or_null, dv->as.bytes.data, 32u);
        if (out_has_seed)
            *out_has_seed = true;
    }

    const SummaCborValue* idv = summa_cbor_map_get_int(&m, SUMMA_COSE_KEY_KID);
    if (idv && idv->type == SUMMA_CBOR_BYTES && out_kid && out_kid_len) {
        if (!summa_cose__dup_bytes(idv->as.bytes.data, idv->as.bytes.len, out_kid, out_kid_len)) {
            if (out_seed_or_null)
                summa_crypto_wipe(out_seed_or_null, 32u);
            summa_cbor_free(&m);
            return SUMMA_COSE_ERR_OOM;
        }
    }
    summa_cbor_free(&m);
    return SUMMA_COSE_OK;
}

SummaCoseStatus summa_cose_key_encode_symmetric(
    const uint8_t* key, size_t key_len, const uint8_t* kid, size_t kid_len, uint8_t** out_cbor, size_t* out_len) {
    if (!key || key_len == 0u || !out_cbor || !out_len)
        return SUMMA_COSE_ERR_INVALID_ARG;
    SummaCborValue m = summa_cbor_map();
    if (!summa_cbor_map_set_int(&m, SUMMA_COSE_KEY_KTY, summa_cbor_int(SUMMA_COSE_KTY_SYMMETRIC)) ||
        !summa_cbor_map_set_int(&m, SUMMA_COSE_KEY_SYM_K, summa_cose__bytes_safe(key, key_len))) {
        summa_cbor_free(&m);
        return SUMMA_COSE_ERR_OOM;
    }
    if (kid && kid_len > 0u && !summa_cbor_map_set_int(&m, SUMMA_COSE_KEY_KID, summa_cose__bytes_safe(kid, kid_len))) {
        summa_cbor_free(&m);
        return SUMMA_COSE_ERR_OOM;
    }
    SummaCoseStatus st = summa_cose__encode_det(&m, out_cbor, out_len);
    summa_cbor_free(&m);
    return st;
}

SummaCoseStatus summa_cose_key_decode_symmetric(
    const uint8_t* cbor, size_t len, uint8_t** out_key, size_t* out_key_len, uint8_t** out_kid, size_t* out_kid_len) {
    if (!cbor || !out_key || !out_key_len)
        return SUMMA_COSE_ERR_INVALID_ARG;
    *out_key     = nullptr;
    *out_key_len = 0u;
    if (out_kid)
        *out_kid = nullptr;
    if (out_kid_len)
        *out_kid_len = 0u;

    SummaCborValue  m  = summa_cbor_null();
    SummaCoseStatus st = summa_cose__decode_strict(cbor, len, &m);
    if (st != SUMMA_COSE_OK || m.type != SUMMA_CBOR_MAP) {
        summa_cbor_free(&m);
        return st != SUMMA_COSE_OK ? st : SUMMA_COSE_ERR_FORMAT;
    }

    int64_t               kty = 0;
    const SummaCborValue* kv  = summa_cbor_map_get_int(&m, SUMMA_COSE_KEY_KTY);
    const SummaCborValue* skv = summa_cbor_map_get_int(&m, SUMMA_COSE_KEY_SYM_K);
    if (!kv || !summa_cbor_as_i64(kv, &kty) || kty != SUMMA_COSE_KTY_SYMMETRIC || !skv ||
        skv->type != SUMMA_CBOR_BYTES || skv->as.bytes.len == 0u) {
        summa_cbor_free(&m);
        return SUMMA_COSE_ERR_FORMAT;
    }
    if (!summa_cose__dup_bytes(skv->as.bytes.data, skv->as.bytes.len, out_key, out_key_len)) {
        summa_cbor_free(&m);
        return SUMMA_COSE_ERR_OOM;
    }
    const SummaCborValue* idv = summa_cbor_map_get_int(&m, SUMMA_COSE_KEY_KID);
    if (idv && idv->type == SUMMA_CBOR_BYTES && out_kid && out_kid_len) {
        if (!summa_cose__dup_bytes(idv->as.bytes.data, idv->as.bytes.len, out_kid, out_kid_len)) {
            summa_crypto_wipe(*out_key, *out_key_len);
            free(*out_key);
            *out_key     = nullptr;
            *out_key_len = 0u;
            summa_cbor_free(&m);
            return SUMMA_COSE_ERR_OOM;
        }
    }
    summa_cbor_free(&m);
    return SUMMA_COSE_OK;
}

/* ── CWT (RFC 8392) ───────────────────────────────────────────────────────── */

SummaCoseStatus summa_cwt_encode_claims(const SummaCwtClaims* claims, uint8_t** out_cbor, size_t* out_len) {
    if (!claims || !out_cbor || !out_len)
        return SUMMA_COSE_ERR_INVALID_ARG;
    SummaCborValue m = summa_cbor_map();
    if ((claims->iss && !summa_cbor_map_set_int(&m, SUMMA_CWT_CLAIM_ISS, summa_cbor_text(claims->iss))) ||
        (claims->sub && !summa_cbor_map_set_int(&m, SUMMA_CWT_CLAIM_SUB, summa_cbor_text(claims->sub))) ||
        (claims->aud && !summa_cbor_map_set_int(&m, SUMMA_CWT_CLAIM_AUD, summa_cbor_text(claims->aud))) ||
        (claims->has_exp && !summa_cbor_map_set_int(&m, SUMMA_CWT_CLAIM_EXP, summa_cbor_int(claims->exp))) ||
        (claims->has_nbf && !summa_cbor_map_set_int(&m, SUMMA_CWT_CLAIM_NBF, summa_cbor_int(claims->nbf))) ||
        (claims->has_iat && !summa_cbor_map_set_int(&m, SUMMA_CWT_CLAIM_IAT, summa_cbor_int(claims->iat))) ||
        (claims->cti && claims->cti_len > 0u &&
         !summa_cbor_map_set_int(&m, SUMMA_CWT_CLAIM_CTI, summa_cose__bytes_safe(claims->cti, claims->cti_len)))) {
        summa_cbor_free(&m);
        return SUMMA_COSE_ERR_OOM;
    }
    SummaCoseStatus st = summa_cose__encode_det(&m, out_cbor, out_len);
    summa_cbor_free(&m);
    return st;
}

SummaCoseStatus summa_cwt_decode_claims(const uint8_t* cbor, size_t len, SummaCwtClaims* out_claims) {
    if (!cbor || !out_claims)
        return SUMMA_COSE_ERR_INVALID_ARG;
    memset(out_claims, 0, sizeof(*out_claims));

    SummaCborValue  m  = summa_cbor_null();
    SummaCoseStatus st = summa_cose__decode_strict(cbor, len, &m);
    if (st != SUMMA_COSE_OK || m.type != SUMMA_CBOR_MAP) {
        summa_cbor_free(&m);
        return st != SUMMA_COSE_OK ? st : SUMMA_COSE_ERR_FORMAT;
    }

    const SummaCborValue* v;
    if ((v = summa_cbor_map_get_int(&m, SUMMA_CWT_CLAIM_ISS)) && v->type == SUMMA_CBOR_TEXT)
        out_claims->iss = summa_cose__dup_str_n(v->as.text.data, v->as.text.len);
    if ((v = summa_cbor_map_get_int(&m, SUMMA_CWT_CLAIM_SUB)) && v->type == SUMMA_CBOR_TEXT)
        out_claims->sub = summa_cose__dup_str_n(v->as.text.data, v->as.text.len);
    if ((v = summa_cbor_map_get_int(&m, SUMMA_CWT_CLAIM_AUD)) && v->type == SUMMA_CBOR_TEXT)
        out_claims->aud = summa_cose__dup_str_n(v->as.text.data, v->as.text.len);
    if ((v = summa_cbor_map_get_int(&m, SUMMA_CWT_CLAIM_EXP)) && summa_cbor_as_i64(v, &out_claims->exp))
        out_claims->has_exp = true;
    if ((v = summa_cbor_map_get_int(&m, SUMMA_CWT_CLAIM_NBF)) && summa_cbor_as_i64(v, &out_claims->nbf))
        out_claims->has_nbf = true;
    if ((v = summa_cbor_map_get_int(&m, SUMMA_CWT_CLAIM_IAT)) && summa_cbor_as_i64(v, &out_claims->iat))
        out_claims->has_iat = true;
    if ((v = summa_cbor_map_get_int(&m, SUMMA_CWT_CLAIM_CTI)) && v->type == SUMMA_CBOR_BYTES)
        (void)summa_cose__dup_bytes(v->as.bytes.data, v->as.bytes.len, &out_claims->cti, &out_claims->cti_len);

    summa_cbor_free(&m);
    return SUMMA_COSE_OK;
}

SummaCoseStatus summa_cwt_validate_claims(const SummaCwtClaims* claims, const SummaCwtValidateOpts* opts) {
    if (!claims)
        return SUMMA_COSE_ERR_INVALID_ARG;
    if (!opts)
        return SUMMA_COSE_OK;
    if (!opts->skip_time_check) {
        if (claims->has_exp && opts->now_unix >= claims->exp + opts->clock_skew_sec)
            return SUMMA_COSE_ERR_EXPIRED;
        if (claims->has_nbf && opts->now_unix + opts->clock_skew_sec < claims->nbf)
            return SUMMA_COSE_ERR_NOT_YET_VALID;
    }
    if (opts->expected_iss && (!claims->iss || strcmp(claims->iss, opts->expected_iss) != 0))
        return SUMMA_COSE_ERR_CLAIM_MISMATCH;
    if (opts->expected_aud && (!claims->aud || strcmp(claims->aud, opts->expected_aud) != 0))
        return SUMMA_COSE_ERR_CLAIM_MISMATCH;
    return SUMMA_COSE_OK;
}

SummaCoseStatus summa_cwt_sign_ed25519(const SummaCwtClaims* claims,
                                       const uint8_t         seed[32],
                                       const uint8_t*        kid,
                                       size_t                kid_len,
                                       uint8_t**             out_cwt,
                                       size_t*               out_len) {
    if (!claims || !seed || !out_cwt || !out_len)
        return SUMMA_COSE_ERR_INVALID_ARG;

    uint8_t*        payload     = nullptr;
    size_t          payload_len = 0u;
    SummaCoseStatus st          = summa_cwt_encode_claims(claims, &payload, &payload_len);
    if (st != SUMMA_COSE_OK)
        return st;

    SummaCoseHeaderParams params = {
        .kid     = kid,
        .kid_len = kid_len,
        .tagged  = true,
    };
    uint8_t* s1_bytes = nullptr;
    size_t   s1_len   = 0u;
    st                = summa_cose_sign1_ed25519(payload, payload_len, seed, nullptr, 0u, &params, &s1_bytes, &s1_len);
    free(payload);
    if (st != SUMMA_COSE_OK)
        return st;

    SummaCborValue s1_val = summa_cbor_null();
    st                    = summa_cose__decode_strict(s1_bytes, s1_len, &s1_val);
    free(s1_bytes);
    if (st != SUMMA_COSE_OK)
        return st;

    return summa_cose__finalize_envelope(SUMMA_COSE_TAG_CWT, true, s1_val, out_cwt, out_len);
}

SummaCoseStatus summa_cwt_verify_ed25519(const uint8_t*              cwt,
                                         size_t                      cwt_len,
                                         const uint8_t               pub[32],
                                         const SummaCwtValidateOpts* opts,
                                         SummaCwtClaims*             out_claims) {
    if (!cwt || !pub || !out_claims)
        return SUMMA_COSE_ERR_INVALID_ARG;
    memset(out_claims, 0, sizeof(*out_claims));

    SummaCborValue  root = summa_cbor_null();
    SummaCoseStatus st   = summa_cose__decode_strict(cwt, cwt_len, &root);
    if (st != SUMMA_COSE_OK)
        return st;

    uint8_t* s1_bytes = nullptr;
    size_t   s1_len   = 0u;
    if (root.type == SUMMA_CBOR_TAG && root.as.tag && root.as.tag->number == SUMMA_COSE_TAG_CWT) {
        st = summa_cose__encode_det(&root.as.tag->value, &s1_bytes, &s1_len);
        summa_cbor_free(&root);
        if (st != SUMMA_COSE_OK)
            return st;
    } else {
        summa_cbor_free(&root);
        if (!summa_cose__dup_bytes(cwt, cwt_len, &s1_bytes, &s1_len))
            return SUMMA_COSE_ERR_OOM;
    }

    SummaCoseResult vr = {0};
    st                 = summa_cose_verify1_ed25519(s1_bytes, s1_len, pub, nullptr, 0u, &vr);
    free(s1_bytes);
    if (st != SUMMA_COSE_OK)
        return st;

    st = summa_cwt_decode_claims(vr.data, vr.len, out_claims);
    summa_cose_result_free(&vr);
    if (st != SUMMA_COSE_OK)
        return st;

    st = summa_cwt_validate_claims(out_claims, opts);
    if (st != SUMMA_COSE_OK)
        summa_cwt_claims_free(out_claims);
    return st;
}

#endif /* SUMMA_COSE_IMPLEMENTATION_ONCE */
#endif /* SUMMA_COSE_IMPLEMENTATION */
