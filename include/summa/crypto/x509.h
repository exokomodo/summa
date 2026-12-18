#ifndef SUMMA_X509_H
#define SUMMA_X509_H

/*
 * summa/crypto/x509.h — Zero-dependency C23 ASN.1 DER, RFC 7468 PEM, RFC 8410
 *                       SPKI/PKCS#8 key codecs, and RFC 5280 X.509 v3 certificate
 *                       parser, builder, and chain/hostname verifier.
 *
 * Builds directly on <summa/crypto/crypto.h> with pure ISO C23 headers only.
 * Define SUMMA_X509_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/crypto/crypto.h>

/* ── ASN.1 Tags & Sizes ───────────────────────────────────────────────────── */

#define SUMMA_ASN1_TAG_BOOLEAN 0x01u
#define SUMMA_ASN1_TAG_INTEGER 0x02u
#define SUMMA_ASN1_TAG_BIT_STRING 0x03u
#define SUMMA_ASN1_TAG_OCTET_STRING 0x04u
#define SUMMA_ASN1_TAG_NULL 0x05u
#define SUMMA_ASN1_TAG_OID 0x06u
#define SUMMA_ASN1_TAG_UTF8_STRING 0x0Cu
#define SUMMA_ASN1_TAG_PRINTABLE_STRING 0x13u
#define SUMMA_ASN1_TAG_IA5_STRING 0x16u
#define SUMMA_ASN1_TAG_UTC_TIME 0x17u
#define SUMMA_ASN1_TAG_GENERALIZED_TIME 0x18u
#define SUMMA_ASN1_TAG_SEQUENCE 0x30u
#define SUMMA_ASN1_TAG_SET 0x31u

#define SUMMA_ASN1_CTX_CONSTRUCTED(n) ((uint8_t)(0xA0u | ((uint8_t)(n) & 0x1Fu)))
#define SUMMA_ASN1_CTX_PRIMITIVE(n) ((uint8_t)(0x80u | ((uint8_t)(n) & 0x1Fu)))

#define SUMMA_X509_ED25519_SPKI_SIZE 44u
#define SUMMA_X509_ED25519_PKCS8_SIZE 48u
#define SUMMA_X509_X25519_SPKI_SIZE 44u
#define SUMMA_X509_X25519_PKCS8_SIZE 48u

#ifndef SUMMA_X509_MAX_SANS
#define SUMMA_X509_MAX_SANS 16u
#endif

/* RFC 5280 §4.2.1.3 KeyUsage flags */
#define SUMMA_X509_KU_DIGITAL_SIGNATURE (1u << 0)
#define SUMMA_X509_KU_CONTENT_COMMITMENT (1u << 1)
#define SUMMA_X509_KU_KEY_ENCIPHERMENT (1u << 2)
#define SUMMA_X509_KU_DATA_ENCIPHERMENT (1u << 3)
#define SUMMA_X509_KU_KEY_AGREEMENT (1u << 4)
#define SUMMA_X509_KU_KEY_CERT_SIGN (1u << 5)
#define SUMMA_X509_KU_CRL_SIGN (1u << 6)
#define SUMMA_X509_KU_ENCIPHER_ONLY (1u << 7)
#define SUMMA_X509_KU_DECIPHER_ONLY (1u << 8)

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef struct {
    const uint8_t* data;
    size_t         len;
    size_t         pos;
} SummaAsn1Reader;

typedef struct {
    uint8_t        tag;
    const uint8_t* raw;
    size_t         raw_len;
    const uint8_t* content;
    size_t         content_len;
} SummaAsn1Tlv;

typedef struct {
    uint32_t arcs[16];
    size_t   count;
} SummaAsn1Oid;

typedef struct {
    uint8_t* data;
    size_t   len;
    size_t   cap;
} SummaAsn1Buf;

typedef enum {
    SUMMA_X509_ALG_UNKNOWN = 0,
    SUMMA_X509_ALG_ED25519,
    SUMMA_X509_ALG_X25519,
    SUMMA_X509_ALG_RSA_SHA256,
    SUMMA_X509_ALG_ECDSA_SHA256,
} SummaX509Alg;

typedef enum {
    SUMMA_X509_SAN_DNS = 0,
    SUMMA_X509_SAN_IP,
} SummaX509SanKind;

typedef struct {
    SummaX509SanKind kind;
    char             dns[256];
    uint8_t          ip[16];
    size_t           ip_len;
} SummaX509San;

typedef struct {
    const uint8_t* data;
    size_t         len;
} SummaX509Slice;

typedef struct {
    int            version; /* 0 = v1, 1 = v2, 2 = v3 */
    const uint8_t* der_raw;
    size_t         der_len;
    SummaX509Slice tbs_raw;
    SummaX509Slice serial;
    SummaX509Alg   sig_alg;
    SummaX509Slice issuer_raw;
    char           issuer_cn[128];
    SummaX509Slice subject_raw;
    char           subject_cn[128];
    char           subject_org[128];
    int64_t        not_before_unix;
    int64_t        not_after_unix;
    SummaX509Alg   pubkey_alg;
    SummaX509Slice pubkey_raw;
    SummaX509Slice signature;
    bool           has_basic_constraints;
    bool           is_ca;
    int32_t        path_len_constraint; /* -1 if absent */
    bool           has_key_usage;
    uint32_t       key_usage;
    SummaX509San   sans[SUMMA_X509_MAX_SANS];
    size_t         san_count;
} SummaX509Cert;

typedef enum {
    SUMMA_X509_OK = 0,
    SUMMA_X509_ERR_INVALID_ARG,
    SUMMA_X509_ERR_ASN1,
    SUMMA_X509_ERR_UNSUPPORTED_VERSION,
    SUMMA_X509_ERR_ALG_MISMATCH,
    SUMMA_X509_ERR_UNSUPPORTED_ALG,
    SUMMA_X509_ERR_UNKNOWN_CRITICAL_EXT,
    SUMMA_X509_ERR_INVALID_TIME,
    SUMMA_X509_ERR_EXPIRED,
    SUMMA_X509_ERR_NOT_YET_VALID,
    SUMMA_X509_ERR_BAD_SIGNATURE,
    SUMMA_X509_ERR_ISSUER_MISMATCH,
    SUMMA_X509_ERR_NOT_CA,
    SUMMA_X509_ERR_KEY_USAGE,
    SUMMA_X509_ERR_PATH_LEN_EXCEEDED,
    SUMMA_X509_ERR_HOSTNAME_MISMATCH,
    SUMMA_X509_ERR_UNTRUSTED_ROOT,
    SUMMA_X509_ERR_OOM,
} SummaX509Status;

typedef struct {
    const uint8_t*       subject_seed; /* required 32-byte Ed25519 private seed */
    const char*          common_name;  /* required CN */
    const char*          organization; /* optional O */
    const uint8_t*       issuer_seed;  /* nullptr -> self-signed using subject_seed */
    const SummaX509Cert* issuer_cert;  /* nullptr -> self-signed using subject subject/issuer */
    const uint8_t*       serial;       /* optional explicit positive big-endian serial bytes */
    size_t               serial_len;   /* 0 -> random 16-byte positive serial */
    int64_t              not_before_unix;
    int64_t              not_after_unix;
    bool                 is_ca;
    int32_t              path_len_constraint; /* < 0 to omit */
    uint32_t             key_usage;           /* 0 to omit KeyUsage extension */
    const char* const*   dns_sans;
    size_t               dns_san_count;
    const uint8_t (*ip4_sans)[4];
    size_t ip4_san_count;
} SummaX509BuildParams;

/* ── Strict ASN.1 DER Reader & Writer API ─────────────────────────────────── */

void            summa_asn1_reader_init(SummaAsn1Reader* r, const uint8_t* data, size_t len);
bool            summa_asn1_reader_done(const SummaAsn1Reader* r);
SummaAsn1Reader summa_asn1_tlv_reader(const SummaAsn1Tlv* tlv);

bool summa_asn1_read_tlv(SummaAsn1Reader* r, SummaAsn1Tlv* out);
bool summa_asn1_read_expect(SummaAsn1Reader* r, uint8_t expected_tag, SummaAsn1Tlv* out);
bool summa_asn1_read_boolean(SummaAsn1Reader* r, bool* out);
bool summa_asn1_read_integer_bytes(SummaAsn1Reader* r, const uint8_t** out_bytes, size_t* out_len);
bool summa_asn1_read_u64(SummaAsn1Reader* r, uint64_t* out);
bool summa_asn1_read_bit_string(SummaAsn1Reader* r, const uint8_t** out_bytes, size_t* out_len, uint8_t* out_unused);
bool summa_asn1_read_oid(SummaAsn1Reader* r, SummaAsn1Oid* out);
bool summa_asn1_oid_format(const SummaAsn1Oid* oid, char* buf, size_t cap);
bool summa_asn1_read_time(SummaAsn1Reader* r, int64_t* out_unix);

void summa_asn1_buf_free(SummaAsn1Buf* buf);
bool summa_asn1_write_tlv(SummaAsn1Buf* buf, uint8_t tag, const void* content, size_t content_len);
bool summa_asn1_write_boolean(SummaAsn1Buf* buf, bool val);
bool summa_asn1_write_u64(SummaAsn1Buf* buf, uint64_t val);
bool summa_asn1_write_integer_unsigned(SummaAsn1Buf* buf, const uint8_t* bytes, size_t len);
bool summa_asn1_write_bit_string(SummaAsn1Buf* buf, const uint8_t* bytes, size_t byte_len, uint8_t unused_bits);
bool summa_asn1_write_octet_string(SummaAsn1Buf* buf, const void* bytes, size_t len);
bool summa_asn1_write_oid_raw(SummaAsn1Buf* buf, const uint8_t* oid_bytes, size_t oid_len);
bool summa_asn1_write_utf8_string(SummaAsn1Buf* buf, const char* s, size_t len);
bool summa_asn1_write_printable_string(SummaAsn1Buf* buf, const char* s, size_t len);
bool summa_asn1_write_ia5_string(SummaAsn1Buf* buf, const char* s, size_t len);
bool summa_asn1_write_time(SummaAsn1Buf* buf, int64_t unix_sec);
bool summa_asn1_wrap_tag(SummaAsn1Buf* buf, uint8_t tag, size_t content_start_offset);

/* ── RFC 7468 PEM Codec API ───────────────────────────────────────────────── */

bool summa_pem_encode(
    const char* label, const uint8_t* der, size_t der_len, char* out, size_t out_cap, size_t* out_len);
bool summa_pem_decode_next(const char* pem,
                           size_t      pem_len,
                           size_t*     cursor,
                           char*       label_out,
                           size_t      label_cap,
                           uint8_t*    der_out,
                           size_t      der_cap,
                           size_t*     der_len);

/* ── RFC 8410 Ed25519 / X25519 Key Codecs ─────────────────────────────────── */

bool summa_x509_ed25519_encode_spki(const uint8_t pub[32], uint8_t out_der[SUMMA_X509_ED25519_SPKI_SIZE]);
bool summa_x509_ed25519_decode_spki(const uint8_t* der, size_t der_len, uint8_t out_pub[32]);
bool summa_x509_ed25519_encode_pkcs8(const uint8_t seed[32], uint8_t out_der[SUMMA_X509_ED25519_PKCS8_SIZE]);
bool summa_x509_ed25519_decode_pkcs8(const uint8_t* der, size_t der_len, uint8_t out_seed[32]);

bool summa_x509_x25519_encode_spki(const uint8_t pub[32], uint8_t out_der[SUMMA_X509_X25519_SPKI_SIZE]);
bool summa_x509_x25519_decode_spki(const uint8_t* der, size_t der_len, uint8_t out_pub[32]);
bool summa_x509_x25519_encode_pkcs8(const uint8_t scalar[32], uint8_t out_der[SUMMA_X509_X25519_PKCS8_SIZE]);
bool summa_x509_x25519_decode_pkcs8(const uint8_t* der, size_t der_len, uint8_t out_scalar[32]);

/* ── RFC 5280 / RFC 8410 X.509 Certificate API ────────────────────────────── */

const char*     summa_x509_status_str(SummaX509Status status);
SummaX509Status summa_x509_parse_der(const uint8_t* der, size_t der_len, SummaX509Cert* out);
bool            summa_x509_fingerprint_sha256(const uint8_t* der, size_t der_len, uint8_t out_sha256[32]);
SummaX509Status summa_x509_verify_signature(const SummaX509Cert* cert, const SummaX509Cert* issuer);
bool            summa_x509_match_hostname(const SummaX509Cert* cert, const char* host);
SummaX509Status summa_x509_verify_chain(const SummaX509Cert* chain,
                                        size_t               chain_len,
                                        const SummaX509Cert* roots,
                                        size_t               root_count,
                                        int64_t              now_unix,
                                        const char*          expected_host);
SummaX509Status summa_x509_build_ed25519(const SummaX509BuildParams* params, uint8_t** out_der, size_t* out_len);

#endif /* SUMMA_X509_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_X509_IMPLEMENTATION
#ifndef SUMMA_X509_IMPLEMENTATION_ONCE
#define SUMMA_X509_IMPLEMENTATION_ONCE

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Well-known OID encodings (raw DER content octets) */
static const uint8_t SUMMA_X509__OID_ED25519[3]    = {0x2Bu, 0x65u, 0x70u}; /* 1.3.101.112 */
static const uint8_t SUMMA_X509__OID_X25519[3]     = {0x2Bu, 0x65u, 0x6Eu}; /* 1.3.101.110 */
static const uint8_t SUMMA_X509__OID_RSA_SHA256[9] = {
    0x2Au, 0x86u, 0x48u, 0x86u, 0xF7u, 0x0Du, 0x01u, 0x01u, 0x0Bu}; /* 1.2.840.113549.1.1.11 */
static const uint8_t SUMMA_X509__OID_ECDSA_SHA256[8] = {
    0x2Au, 0x86u, 0x48u, 0xCEu, 0x3Du, 0x04u, 0x03u, 0x02u};             /* 1.2.840.10045.4.3.2 */
static const uint8_t SUMMA_X509__OID_CN[3]      = {0x55u, 0x04u, 0x03u}; /* 2.5.4.3 */
static const uint8_t SUMMA_X509__OID_ORG[3]     = {0x55u, 0x04u, 0x0Au}; /* 2.5.4.10 */
static const uint8_t SUMMA_X509__OID_EXT_SKI[3] = {0x55u, 0x1Du, 0x0Eu}; /* 2.5.29.14 */
static const uint8_t SUMMA_X509__OID_EXT_KU[3]  = {0x55u, 0x1Du, 0x0Fu}; /* 2.5.29.15 */
static const uint8_t SUMMA_X509__OID_EXT_SAN[3] = {0x55u, 0x1Du, 0x11u}; /* 2.5.29.17 */
static const uint8_t SUMMA_X509__OID_EXT_BC[3]  = {0x55u, 0x1Du, 0x13u}; /* 2.5.29.19 */
static const uint8_t SUMMA_X509__OID_EXT_AKI[3] = {0x55u, 0x1Du, 0x23u}; /* 2.5.29.35 */
static const uint8_t SUMMA_X509__OID_EXT_EKU[3] = {0x55u, 0x1Du, 0x25u}; /* 2.5.29.37 */

static bool summa_x509__slice_eq_lit(const uint8_t* a, size_t a_len, const uint8_t* b, size_t b_len) {
    return a_len == b_len && (a_len == 0u || memcmp(a, b, a_len) == 0);
}

static bool summa_x509__is_ascii_printable(unsigned char c) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ') {
        return true;
    }
    switch (c) {
    case '\'':
    case '(':
    case ')':
    case '+':
    case ',':
    case '-':
    case '.':
    case '/':
    case ':':
    case '=':
    case '?':
        return true;
    default:
        return false;
    }
}

/* ── Civil Calendar <-> Unix Time (Hinnant integer math, zero OS deps) ───── */

static bool summa_x509__is_leap(int32_t y) {
    return (y % 4 == 0) && (y % 100 != 0 || y % 400 == 0);
}

static uint8_t summa_x509__days_in_month(int32_t y, uint8_t m) {
    static const uint8_t DAYS[12] = {31u, 28u, 31u, 30u, 31u, 30u, 31u, 31u, 30u, 31u, 30u, 31u};
    if (m < 1u || m > 12u) {
        return 0u;
    }
    return (m == 2u && summa_x509__is_leap(y)) ? 29u : DAYS[m - 1u];
}

static int64_t summa_x509__civil_to_unix(int32_t y, uint8_t m, uint8_t d, uint8_t hh, uint8_t mm, uint8_t ss) {
    int64_t yy   = (int64_t)y - (m <= 2u ? 1 : 0);
    int64_t era  = (yy >= 0 ? yy : yy - 399) / 400;
    int64_t yoe  = yy - era * 400;
    int64_t doy  = (153 * ((int64_t)m + (m > 2u ? -3 : 9)) + 2) / 5 + (int64_t)d - 1;
    int64_t doe  = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    int64_t days = era * 146097 + doe - 719468;
    return days * 86400LL + (int64_t)hh * 3600LL + (int64_t)mm * 60LL + (int64_t)ss;
}

static void summa_x509__unix_to_civil(int64_t  unix_sec,
                                      int32_t* out_y,
                                      uint8_t* out_m,
                                      uint8_t* out_d,
                                      uint8_t* out_hh,
                                      uint8_t* out_mm,
                                      uint8_t* out_ss) {
    int64_t days = unix_sec / 86400LL;
    int64_t rem  = unix_sec % 86400LL;
    if (rem < 0) {
        rem += 86400LL;
        --days;
    }
    *out_hh = (uint8_t)(rem / 3600LL);
    rem %= 3600LL;
    *out_mm = (uint8_t)(rem / 60LL);
    *out_ss = (uint8_t)(rem % 60LL);

    days += 719468;
    int64_t era = (days >= 0 ? days : days - 146096) / 146097;
    int64_t doe = days - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t y   = yoe + era * 400;
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int64_t mp  = (5 * doy + 2) / 153;
    int64_t d   = doy - (153 * mp + 2) / 5 + 1;
    int64_t m   = mp + (mp < 10 ? 3 : -9);
    y += (m <= 2 ? 1 : 0);

    *out_y = (int32_t)y;
    *out_m = (uint8_t)m;
    *out_d = (uint8_t)d;
}

/* ── Strict ASN.1 DER Reader ──────────────────────────────────────────────── */

void summa_asn1_reader_init(SummaAsn1Reader* r, const uint8_t* data, size_t len) {
    if (!r) {
        return;
    }
    r->data = data;
    r->len  = data ? len : 0u;
    r->pos  = 0u;
}

bool summa_asn1_reader_done(const SummaAsn1Reader* r) {
    return !r || r->pos >= r->len;
}

SummaAsn1Reader summa_asn1_tlv_reader(const SummaAsn1Tlv* tlv) {
    SummaAsn1Reader r = {0};
    if (tlv) {
        summa_asn1_reader_init(&r, tlv->content, tlv->content_len);
    }
    return r;
}

bool summa_asn1_read_tlv(SummaAsn1Reader* r, SummaAsn1Tlv* out) {
    if (!r || !out || !r->data || r->pos >= r->len) {
        return false;
    }
    size_t  start = r->pos;
    uint8_t tag   = r->data[r->pos++];
    if ((tag & 0x1Fu) == 0x1Fu) {
        return false; /* high-tag-number form unsupported / disallowed here */
    }
    if (r->pos >= r->len) {
        return false;
    }
    uint8_t lb          = r->data[r->pos++];
    size_t  content_len = 0u;
    if ((lb & 0x80u) == 0u) {
        content_len = lb;
    } else {
        uint8_t n = (uint8_t)(lb & 0x7Fu);
        if (n == 0u || n > 4u || r->pos + n > r->len) {
            return false; /* reject indefinite (0x80) and >32-bit lengths */
        }
        if (r->data[r->pos] == 0x00u) {
            return false; /* reject non-minimal leading zero length octet */
        }
        uint32_t acc = 0u;
        for (uint8_t i = 0u; i < n; ++i) {
            acc = (acc << 8u) | (uint32_t)r->data[r->pos++];
        }
        if (acc < 0x80u) {
            return false; /* DER requires short form when length < 128 */
        }
        content_len = (size_t)acc;
    }
    if (content_len > r->len - r->pos) {
        return false;
    }
    out->tag         = tag;
    out->raw         = r->data + start;
    out->content     = r->data + r->pos;
    out->content_len = content_len;
    r->pos += content_len;
    out->raw_len = r->pos - start;
    return true;
}

bool summa_asn1_read_expect(SummaAsn1Reader* r, uint8_t expected_tag, SummaAsn1Tlv* out) {
    SummaAsn1Tlv tmp = {0};
    if (!summa_asn1_read_tlv(r, &tmp) || tmp.tag != expected_tag) {
        return false;
    }
    if (out) {
        *out = tmp;
    }
    return true;
}

bool summa_asn1_read_boolean(SummaAsn1Reader* r, bool* out) {
    SummaAsn1Tlv tlv = {0};
    if (!summa_asn1_read_expect(r, SUMMA_ASN1_TAG_BOOLEAN, &tlv) || tlv.content_len != 1u) {
        return false;
    }
    uint8_t v = tlv.content[0];
    if (v != 0x00u && v != 0xFFu) {
        return false; /* strict DER BOOLEAN must be 0x00 or 0xFF */
    }
    if (out) {
        *out = (v == 0xFFu);
    }
    return true;
}

bool summa_asn1_read_integer_bytes(SummaAsn1Reader* r, const uint8_t** out_bytes, size_t* out_len) {
    SummaAsn1Tlv tlv = {0};
    if (!summa_asn1_read_expect(r, SUMMA_ASN1_TAG_INTEGER, &tlv) || tlv.content_len == 0u) {
        return false;
    }
    if (tlv.content_len > 1u) {
        if (tlv.content[0] == 0x00u && (tlv.content[1] & 0x80u) == 0u) {
            return false; /* non-minimal positive padding */
        }
        if (tlv.content[0] == 0xFFu && (tlv.content[1] & 0x80u) != 0u) {
            return false; /* non-minimal negative padding */
        }
    }
    if (out_bytes) {
        *out_bytes = tlv.content;
    }
    if (out_len) {
        *out_len = tlv.content_len;
    }
    return true;
}

bool summa_asn1_read_u64(SummaAsn1Reader* r, uint64_t* out) {
    const uint8_t* b   = nullptr;
    size_t         len = 0u;
    if (!summa_asn1_read_integer_bytes(r, &b, &len) || (b[0] & 0x80u) != 0u) {
        return false;
    }
    size_t start = (b[0] == 0x00u && len > 1u) ? 1u : 0u;
    if (len - start > 8u) {
        return false;
    }
    uint64_t v = 0u;
    for (size_t i = start; i < len; ++i) {
        v = (v << 8u) | (uint64_t)b[i];
    }
    if (out) {
        *out = v;
    }
    return true;
}

bool summa_asn1_read_bit_string(SummaAsn1Reader* r, const uint8_t** out_bytes, size_t* out_len, uint8_t* out_unused) {
    SummaAsn1Tlv tlv = {0};
    if (!summa_asn1_read_expect(r, SUMMA_ASN1_TAG_BIT_STRING, &tlv) || tlv.content_len == 0u) {
        return false;
    }
    uint8_t unused = tlv.content[0];
    if (unused > 7u) {
        return false;
    }
    if (tlv.content_len == 1u && unused != 0u) {
        return false;
    }
    if (unused > 0u) {
        uint8_t mask = (uint8_t)((1u << unused) - 1u);
        if ((tlv.content[tlv.content_len - 1u] & mask) != 0u) {
            return false; /* strict DER requires unused trailing bits to be 0 */
        }
    }
    if (out_bytes) {
        *out_bytes = tlv.content + 1u;
    }
    if (out_len) {
        *out_len = tlv.content_len - 1u;
    }
    if (out_unused) {
        *out_unused = unused;
    }
    return true;
}

bool summa_asn1_read_oid(SummaAsn1Reader* r, SummaAsn1Oid* out) {
    SummaAsn1Tlv tlv = {0};
    if (!summa_asn1_read_expect(r, SUMMA_ASN1_TAG_OID, &tlv) || tlv.content_len == 0u) {
        return false;
    }
    SummaAsn1Oid oid = {0};
    uint8_t      b0  = tlv.content[0];
    uint32_t     a0  = b0 / 40u;
    if (a0 > 2u) {
        a0 = 2u;
    }
    uint32_t a1 = (uint32_t)b0 - a0 * 40u;
    if (b0 >= 0x80u) {
        /* Support multi-byte first subidentifier if needed via VLQ, though standard OIDs are < 128 */
        size_t   pos = 0u;
        uint32_t v   = 0u;
        if (tlv.content[0] == 0x80u) {
            return false;
        }
        while (pos < tlv.content_len) {
            uint8_t b = tlv.content[pos++];
            if (v > (UINT32_MAX >> 7u)) {
                return false;
            }
            v = (v << 7u) | (b & 0x7Fu);
            if ((b & 0x80u) == 0u) {
                break;
            }
            if (pos >= tlv.content_len) {
                return false;
            }
        }
        a0                    = v >= 80u ? 2u : (v >= 40u ? 1u : 0u);
        a1                    = v - a0 * 40u;
        oid.arcs[oid.count++] = a0;
        oid.arcs[oid.count++] = a1;
        size_t i              = pos;
        while (i < tlv.content_len) {
            if (oid.count >= 16u || tlv.content[i] == 0x80u) {
                return false;
            }
            uint32_t arc = 0u;
            for (;;) {
                if (i >= tlv.content_len || arc > (UINT32_MAX >> 7u)) {
                    return false;
                }
                uint8_t b = tlv.content[i++];
                arc       = (arc << 7u) | (b & 0x7Fu);
                if ((b & 0x80u) == 0u) {
                    break;
                }
            }
            oid.arcs[oid.count++] = arc;
        }
    } else {
        oid.arcs[oid.count++] = a0;
        oid.arcs[oid.count++] = a1;
        size_t i              = 1u;
        while (i < tlv.content_len) {
            if (oid.count >= 16u || tlv.content[i] == 0x80u) {
                return false;
            }
            uint32_t arc = 0u;
            for (;;) {
                if (i >= tlv.content_len || arc > (UINT32_MAX >> 7u)) {
                    return false;
                }
                uint8_t b = tlv.content[i++];
                arc       = (arc << 7u) | (b & 0x7Fu);
                if ((b & 0x80u) == 0u) {
                    break;
                }
            }
            oid.arcs[oid.count++] = arc;
        }
    }
    if (out) {
        *out = oid;
    }
    return true;
}

bool summa_asn1_oid_format(const SummaAsn1Oid* oid, char* buf, size_t cap) {
    if (!oid || oid->count < 2u || !buf || cap == 0u) {
        return false;
    }
    size_t pos = 0u;
    for (size_t i = 0u; i < oid->count; ++i) {
        int n = snprintf(buf + pos, cap - pos, i == 0u ? "%u" : ".%u", oid->arcs[i]);
        if (n < 0 || (size_t)n >= cap - pos) {
            return false;
        }
        pos += (size_t)n;
    }
    return true;
}

static bool summa_asn1__parse_dec(const uint8_t* s, size_t n, uint32_t* out) {
    uint32_t v = 0u;
    for (size_t i = 0u; i < n; ++i) {
        if (s[i] < '0' || s[i] > '9') {
            return false;
        }
        v = v * 10u + (uint32_t)(s[i] - '0');
    }
    *out = v;
    return true;
}

bool summa_asn1_read_time(SummaAsn1Reader* r, int64_t* out_unix) {
    SummaAsn1Tlv tlv = {0};
    if (!summa_asn1_read_tlv(r, &tlv)) {
        return false;
    }
    uint32_t year = 0u, mo = 0u, dd = 0u, hh = 0u, mm = 0u, ss = 0u;
    if (tlv.tag == SUMMA_ASN1_TAG_UTC_TIME) {
        if (tlv.content_len != 13u || tlv.content[12] != 'Z') {
            return false;
        }
        uint32_t yy = 0u;
        if (!summa_asn1__parse_dec(tlv.content, 2u, &yy) || !summa_asn1__parse_dec(tlv.content + 2u, 2u, &mo) ||
            !summa_asn1__parse_dec(tlv.content + 4u, 2u, &dd) || !summa_asn1__parse_dec(tlv.content + 6u, 2u, &hh) ||
            !summa_asn1__parse_dec(tlv.content + 8u, 2u, &mm) || !summa_asn1__parse_dec(tlv.content + 10u, 2u, &ss)) {
            return false;
        }
        year = (yy >= 50u) ? (1900u + yy) : (2000u + yy);
    } else if (tlv.tag == SUMMA_ASN1_TAG_GENERALIZED_TIME) {
        if (tlv.content_len != 15u || tlv.content[14] != 'Z') {
            return false;
        }
        if (!summa_asn1__parse_dec(tlv.content, 4u, &year) || !summa_asn1__parse_dec(tlv.content + 4u, 2u, &mo) ||
            !summa_asn1__parse_dec(tlv.content + 6u, 2u, &dd) || !summa_asn1__parse_dec(tlv.content + 8u, 2u, &hh) ||
            !summa_asn1__parse_dec(tlv.content + 10u, 2u, &mm) || !summa_asn1__parse_dec(tlv.content + 12u, 2u, &ss)) {
            return false;
        }
    } else {
        return false;
    }

    uint8_t dim = summa_x509__days_in_month((int32_t)year, (uint8_t)mo);
    if (dim == 0u || dd < 1u || dd > dim || hh > 23u || mm > 59u || ss > 59u) {
        return false;
    }
    if (out_unix) {
        *out_unix =
            summa_x509__civil_to_unix((int32_t)year, (uint8_t)mo, (uint8_t)dd, (uint8_t)hh, (uint8_t)mm, (uint8_t)ss);
    }
    return true;
}

/* ── Strict ASN.1 DER Writer ──────────────────────────────────────────────── */

static bool summa_asn1__buf_reserve(SummaAsn1Buf* buf, size_t extra) {
    if (!buf || extra > SIZE_MAX - buf->len) {
        return false;
    }
    size_t needed = buf->len + extra;
    if (needed <= buf->cap) {
        return true;
    }
    size_t new_cap = buf->cap == 0u ? 128u : buf->cap;
    while (new_cap < needed) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = needed;
            break;
        }
        new_cap *= 2u;
    }
    uint8_t* next = (uint8_t*)realloc(buf->data, new_cap);
    if (!next) {
        return false;
    }
    buf->data = next;
    buf->cap  = new_cap;
    return true;
}

void summa_asn1_buf_free(SummaAsn1Buf* buf) {
    if (!buf) {
        return;
    }
    free(buf->data);
    *buf = (SummaAsn1Buf){0};
}

static size_t summa_asn1__encode_len(size_t len, uint8_t out[5]) {
    if (len < 0x80u) {
        out[0] = (uint8_t)len;
        return 1u;
    }
    if (len <= 0xFFu) {
        out[0] = 0x81u;
        out[1] = (uint8_t)len;
        return 2u;
    }
    if (len <= 0xFFFFu) {
        out[0] = 0x82u;
        out[1] = (uint8_t)(len >> 8u);
        out[2] = (uint8_t)(len & 0xFFu);
        return 3u;
    }
    if (len <= 0xFFFFFFu) {
        out[0] = 0x83u;
        out[1] = (uint8_t)(len >> 16u);
        out[2] = (uint8_t)((len >> 8u) & 0xFFu);
        out[3] = (uint8_t)(len & 0xFFu);
        return 4u;
    }
    out[0] = 0x84u;
    out[1] = (uint8_t)(len >> 24u);
    out[2] = (uint8_t)((len >> 16u) & 0xFFu);
    out[3] = (uint8_t)((len >> 8u) & 0xFFu);
    out[4] = (uint8_t)(len & 0xFFu);
    return 5u;
}

bool summa_asn1_write_tlv(SummaAsn1Buf* buf, uint8_t tag, const void* content, size_t content_len) {
    if (!buf || (!content && content_len > 0u) || content_len > UINT32_MAX) {
        return false;
    }
    uint8_t lbuf[5];
    size_t  llen = summa_asn1__encode_len(content_len, lbuf);
    if (!summa_asn1__buf_reserve(buf, 1u + llen + content_len)) {
        return false;
    }
    buf->data[buf->len++] = tag;
    memcpy(buf->data + buf->len, lbuf, llen);
    buf->len += llen;
    if (content_len > 0u) {
        memcpy(buf->data + buf->len, content, content_len);
        buf->len += content_len;
    }
    return true;
}

bool summa_asn1_wrap_tag(SummaAsn1Buf* buf, uint8_t tag, size_t content_start_offset) {
    if (!buf || content_start_offset > buf->len) {
        return false;
    }
    size_t content_len = buf->len - content_start_offset;
    if (content_len > UINT32_MAX) {
        return false;
    }
    uint8_t lbuf[5];
    size_t  llen = summa_asn1__encode_len(content_len, lbuf);
    size_t  hdr  = 1u + llen;
    if (!summa_asn1__buf_reserve(buf, hdr)) {
        return false;
    }
    if (content_len > 0u) {
        memmove(buf->data + content_start_offset + hdr, buf->data + content_start_offset, content_len);
    }
    buf->data[content_start_offset] = tag;
    memcpy(buf->data + content_start_offset + 1u, lbuf, llen);
    buf->len += hdr;
    return true;
}

bool summa_asn1_write_boolean(SummaAsn1Buf* buf, bool val) {
    uint8_t b = val ? 0xFFu : 0x00u;
    return summa_asn1_write_tlv(buf, SUMMA_ASN1_TAG_BOOLEAN, &b, 1u);
}

bool summa_asn1_write_u64(SummaAsn1Buf* buf, uint64_t val) {
    uint8_t raw[9];
    size_t  n = 0u;
    if (val == 0u) {
        raw[0] = 0u;
        n      = 1u;
    } else {
        uint8_t tmp[8];
        while (val > 0u) {
            tmp[n++] = (uint8_t)(val & 0xFFu);
            val >>= 8u;
        }
        size_t pos = 0u;
        if ((tmp[n - 1u] & 0x80u) != 0u) {
            raw[pos++] = 0x00u;
        }
        for (size_t i = n; i > 0u; --i) {
            raw[pos++] = tmp[i - 1u];
        }
        n = pos;
    }
    return summa_asn1_write_tlv(buf, SUMMA_ASN1_TAG_INTEGER, raw, n);
}

bool summa_asn1_write_integer_unsigned(SummaAsn1Buf* buf, const uint8_t* bytes, size_t len) {
    if (!bytes || len == 0u) {
        return summa_asn1_write_u64(buf, 0u);
    }
    size_t start = 0u;
    while (start + 1u < len && bytes[start] == 0x00u) {
        ++start;
    }
    size_t  rem      = len - start;
    bool    need_pad = (bytes[start] & 0x80u) != 0u;
    uint8_t lbuf[5];
    size_t  content_len = rem + (need_pad ? 1u : 0u);
    size_t  llen        = summa_asn1__encode_len(content_len, lbuf);
    if (!summa_asn1__buf_reserve(buf, 1u + llen + content_len)) {
        return false;
    }
    buf->data[buf->len++] = SUMMA_ASN1_TAG_INTEGER;
    memcpy(buf->data + buf->len, lbuf, llen);
    buf->len += llen;
    if (need_pad) {
        buf->data[buf->len++] = 0x00u;
    }
    memcpy(buf->data + buf->len, bytes + start, rem);
    buf->len += rem;
    return true;
}

bool summa_asn1_write_bit_string(SummaAsn1Buf* buf, const uint8_t* bytes, size_t byte_len, uint8_t unused_bits) {
    if (unused_bits > 7u || (byte_len == 0u && unused_bits != 0u) || (!bytes && byte_len > 0u)) {
        return false;
    }
    if (unused_bits > 0u) {
        uint8_t mask = (uint8_t)((1u << unused_bits) - 1u);
        if ((bytes[byte_len - 1u] & mask) != 0u) {
            return false;
        }
    }
    uint8_t lbuf[5];
    size_t  content_len = 1u + byte_len;
    size_t  llen        = summa_asn1__encode_len(content_len, lbuf);
    if (!summa_asn1__buf_reserve(buf, 1u + llen + content_len)) {
        return false;
    }
    buf->data[buf->len++] = SUMMA_ASN1_TAG_BIT_STRING;
    memcpy(buf->data + buf->len, lbuf, llen);
    buf->len += llen;
    buf->data[buf->len++] = unused_bits;
    if (byte_len > 0u) {
        memcpy(buf->data + buf->len, bytes, byte_len);
        buf->len += byte_len;
    }
    return true;
}

bool summa_asn1_write_octet_string(SummaAsn1Buf* buf, const void* bytes, size_t len) {
    return summa_asn1_write_tlv(buf, SUMMA_ASN1_TAG_OCTET_STRING, bytes, len);
}

bool summa_asn1_write_oid_raw(SummaAsn1Buf* buf, const uint8_t* oid_bytes, size_t oid_len) {
    return oid_len > 0u && summa_asn1_write_tlv(buf, SUMMA_ASN1_TAG_OID, oid_bytes, oid_len);
}

bool summa_asn1_write_utf8_string(SummaAsn1Buf* buf, const char* s, size_t len) {
    return summa_asn1_write_tlv(buf, SUMMA_ASN1_TAG_UTF8_STRING, s, len);
}

bool summa_asn1_write_printable_string(SummaAsn1Buf* buf, const char* s, size_t len) {
    return summa_asn1_write_tlv(buf, SUMMA_ASN1_TAG_PRINTABLE_STRING, s, len);
}

bool summa_asn1_write_ia5_string(SummaAsn1Buf* buf, const char* s, size_t len) {
    return summa_asn1_write_tlv(buf, SUMMA_ASN1_TAG_IA5_STRING, s, len);
}

static void summa_asn1__write_2d(char* dst, uint32_t v) {
    dst[0] = (char)('0' + (v / 10u) % 10u);
    dst[1] = (char)('0' + (v % 10u));
}

bool summa_asn1_write_time(SummaAsn1Buf* buf, int64_t unix_sec) {
    int32_t y  = 0;
    uint8_t mo = 0u, dd = 0u, hh = 0u, mm = 0u, ss = 0u;
    summa_x509__unix_to_civil(unix_sec, &y, &mo, &dd, &hh, &mm, &ss);
    if (y >= 1950 && y <= 2049) {
        char ts[13];
        summa_asn1__write_2d(ts, (uint32_t)(y % 100));
        summa_asn1__write_2d(ts + 2, mo);
        summa_asn1__write_2d(ts + 4, dd);
        summa_asn1__write_2d(ts + 6, hh);
        summa_asn1__write_2d(ts + 8, mm);
        summa_asn1__write_2d(ts + 10, ss);
        ts[12] = 'Z';
        return summa_asn1_write_tlv(buf, SUMMA_ASN1_TAG_UTC_TIME, ts, 13u);
    }
    if (y < 0 || y > 9999) {
        return false;
    }
    char ts[15];
    summa_asn1__write_2d(ts, (uint32_t)(y / 100));
    summa_asn1__write_2d(ts + 2, (uint32_t)(y % 100));
    summa_asn1__write_2d(ts + 4, mo);
    summa_asn1__write_2d(ts + 6, dd);
    summa_asn1__write_2d(ts + 8, hh);
    summa_asn1__write_2d(ts + 10, mm);
    summa_asn1__write_2d(ts + 12, ss);
    ts[14] = 'Z';
    return summa_asn1_write_tlv(buf, SUMMA_ASN1_TAG_GENERALIZED_TIME, ts, 15u);
}

/* ── RFC 7468 PEM Codec ───────────────────────────────────────────────────── */

static bool summa_pem__valid_label(const char* label, size_t* out_len) {
    if (!label || label[0] == '\0') {
        return false;
    }
    size_t len = strlen(label);
    if (len > 64u) {
        return false;
    }
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)label[i];
        if (c < 0x20u || c > 0x7Eu || c == '-') {
            if (!(c == ' ' || c == '-')) {
                return false;
            }
        }
    }
    *out_len = len;
    return true;
}

bool summa_pem_encode(
    const char* label, const uint8_t* der, size_t der_len, char* out, size_t out_cap, size_t* out_len) {
    size_t label_len = 0u;
    if (!summa_pem__valid_label(label, &label_len) || (!der && der_len > 0u)) {
        return false;
    }
    size_t b64_len = ((der_len + 2u) / 3u) * 4u;
    size_t lines   = b64_len == 0u ? 0u : ((b64_len + 63u) / 64u);
    size_t hdr_len = 11u + label_len + 6u; /* "-----BEGIN " + label + "-----\n" */
    size_t ftr_len = 9u + label_len + 6u;  /* "-----END "   + label + "-----\n" */
    size_t needed  = hdr_len + b64_len + lines + ftr_len;

    if (out_len) {
        *out_len = needed;
    }
    if (!out) {
        return true;
    }
    if (out_cap < needed + 1u) {
        return false;
    }

    char* b64 = b64_len > 0u ? (char*)malloc(b64_len + 1u) : nullptr;
    if (b64_len > 0u && !b64) {
        return false;
    }
    if (b64_len > 0u) {
        size_t got = summa_crypto_base64_encode(der, der_len, b64, b64_len + 1u);
        if (got != b64_len) {
            free(b64);
            return false;
        }
    }

    size_t pos = 0u;
    memcpy(out + pos, "-----BEGIN ", 11u);
    pos += 11u;
    memcpy(out + pos, label, label_len);
    pos += label_len;
    memcpy(out + pos, "-----\n", 6u);
    pos += 6u;

    for (size_t off = 0u; off < b64_len; off += 64u) {
        size_t chunk = (b64_len - off < 64u) ? (b64_len - off) : 64u;
        memcpy(out + pos, b64 + off, chunk);
        pos += chunk;
        out[pos++] = '\n';
    }
    free(b64);

    memcpy(out + pos, "-----END ", 9u);
    pos += 9u;
    memcpy(out + pos, label, label_len);
    pos += label_len;
    memcpy(out + pos, "-----\n", 6u);
    pos += 6u;
    out[pos] = '\0';
    return true;
}

static size_t summa_pem__find_sub(const char* hay, size_t hay_len, size_t start, const char* needle, size_t nlen) {
    if (nlen == 0u || start + nlen > hay_len) {
        return SIZE_MAX;
    }
    for (size_t i = start; i + nlen <= hay_len; ++i) {
        if (hay[i] == needle[0] && memcmp(hay + i, needle, nlen) == 0) {
            return i;
        }
    }
    return SIZE_MAX;
}

bool summa_pem_decode_next(const char* pem,
                           size_t      pem_len,
                           size_t*     cursor,
                           char*       label_out,
                           size_t      label_cap,
                           uint8_t*    der_out,
                           size_t      der_cap,
                           size_t*     der_len) {
    if (!pem || !cursor || !der_len || *cursor > pem_len) {
        return false;
    }
    size_t bpos = summa_pem__find_sub(pem, pem_len, *cursor, "-----BEGIN ", 11u);
    if (bpos == SIZE_MAX) {
        return false;
    }
    size_t label_start = bpos + 11u;
    size_t label_end   = summa_pem__find_sub(pem, pem_len, label_start, "-----", 5u);
    if (label_end == SIZE_MAX) {
        return false;
    }
    size_t label_len = label_end - label_start;
    if (label_len == 0u || label_len > 64u) {
        return false;
    }
    size_t body_start = label_end + 5u;
    while (body_start < pem_len && (pem[body_start] == ' ' || pem[body_start] == '\t' || pem[body_start] == '\r')) {
        ++body_start;
    }
    if (body_start >= pem_len || pem[body_start] != '\n') {
        return false;
    }
    ++body_start;

    char footer[80];
    memcpy(footer, "-----END ", 9u);
    memcpy(footer + 9u, pem + label_start, label_len);
    memcpy(footer + 9u + label_len, "-----", 5u);
    size_t flen = 9u + label_len + 5u;

    size_t fpos = summa_pem__find_sub(pem, pem_len, body_start, footer, flen);
    if (fpos == SIZE_MAX) {
        return false;
    }

    size_t after_footer = fpos + flen;
    while (after_footer < pem_len && (pem[after_footer] == ' ' || pem[after_footer] == '\t' ||
                                      pem[after_footer] == '\r' || pem[after_footer] == '\n')) {
        ++after_footer;
    }

    size_t max_b64 = fpos - body_start;
    char*  clean   = max_b64 > 0u ? (char*)malloc(max_b64 + 1u) : nullptr;
    if (max_b64 > 0u && !clean) {
        return false;
    }
    size_t clen = 0u;
    for (size_t i = body_start; i < fpos; ++i) {
        char c = pem[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            continue;
        }
        clean[clen++] = c;
    }

    if (clen == 0u) {
        free(clean);
        return false;
    }
    clean[clen] = '\0';

    size_t needed = ((clen + 3u) / 4u) * 3u;
    if (!der_out) {
        uint8_t* tmp = (uint8_t*)malloc(needed);
        if (!tmp) {
            free(clean);
            return false;
        }
        size_t got = 0u;
        bool   ok  = summa_crypto_base64_decode(clean, clen, tmp, needed, &got);
        summa_crypto_wipe(tmp, needed);
        free(tmp);
        summa_crypto_wipe(clean, max_b64 + 1u);
        free(clean);
        if (!ok) {
            return false;
        }
        *der_len = got;
        if (label_out && label_cap > 0u) {
            size_t copy = label_len < label_cap - 1u ? label_len : label_cap - 1u;
            memcpy(label_out, pem + label_start, copy);
            label_out[copy] = '\0';
        }
        return true;
    }

    size_t got = 0u;
    if (!summa_crypto_base64_decode(clean, clen, der_out, der_cap, &got)) {
        summa_crypto_wipe(clean, max_b64 + 1u);
        free(clean);
        return false;
    }
    summa_crypto_wipe(clean, max_b64 + 1u);
    free(clean);

    if (label_out && label_cap > 0u) {
        size_t copy = label_len < label_cap - 1u ? label_len : label_cap - 1u;
        memcpy(label_out, pem + label_start, copy);
        label_out[copy] = '\0';
    }
    *der_len = got;
    *cursor  = after_footer;
    return true;
}

/* ── RFC 8410 Ed25519 / X25519 SPKI & PKCS#8 Codecs ──────────────────────── */

static bool summa_x509__encode_curve25519_spki(const uint8_t oid[3], const uint8_t pub[32], uint8_t out_der[44]) {
    if (!pub || !out_der) {
        return false;
    }
    static const uint8_t HDR[9] = {0x30u, 0x2Au, 0x30u, 0x05u, 0x06u, 0x03u, 0x00u, 0x00u, 0x00u};
    memcpy(out_der, HDR, 9u);
    memcpy(out_der + 6u, oid, 3u);
    out_der[9]  = 0x03u;
    out_der[10] = 0x21u;
    out_der[11] = 0x00u;
    memcpy(out_der + 12u, pub, 32u);
    return true;
}

static bool
summa_x509__decode_curve25519_spki(const uint8_t oid[3], const uint8_t* der, size_t der_len, uint8_t out_pub[32]) {
    if (!der || !out_pub) {
        return false;
    }
    SummaAsn1Reader r;
    summa_asn1_reader_init(&r, der, der_len);
    SummaAsn1Tlv top = {0}, alg = {0}, alg_oid = {0};
    if (!summa_asn1_read_expect(&r, SUMMA_ASN1_TAG_SEQUENCE, &top) || !summa_asn1_reader_done(&r)) {
        return false;
    }
    SummaAsn1Reader tr = summa_asn1_tlv_reader(&top);
    if (!summa_asn1_read_expect(&tr, SUMMA_ASN1_TAG_SEQUENCE, &alg)) {
        return false;
    }
    SummaAsn1Reader ar = summa_asn1_tlv_reader(&alg);
    if (!summa_asn1_read_expect(&ar, SUMMA_ASN1_TAG_OID, &alg_oid) || !summa_asn1_reader_done(&ar) ||
        !summa_x509__slice_eq_lit(alg_oid.content, alg_oid.content_len, oid, 3u)) {
        return false;
    }
    const uint8_t* pk     = nullptr;
    size_t         pk_len = 0u;
    uint8_t        unused = 0u;
    if (!summa_asn1_read_bit_string(&tr, &pk, &pk_len, &unused) || !summa_asn1_reader_done(&tr) || unused != 0u ||
        pk_len != 32u) {
        return false;
    }
    memcpy(out_pub, pk, 32u);
    return true;
}

static bool summa_x509__encode_curve25519_pkcs8(const uint8_t oid[3], const uint8_t priv[32], uint8_t out_der[48]) {
    if (!priv || !out_der) {
        return false;
    }
    static const uint8_t HDR[16] = {0x30u,
                                    0x2Eu,
                                    0x02u,
                                    0x01u,
                                    0x00u,
                                    0x30u,
                                    0x05u,
                                    0x06u,
                                    0x03u,
                                    0x00u,
                                    0x00u,
                                    0x00u,
                                    0x04u,
                                    0x22u,
                                    0x04u,
                                    0x20u};
    memcpy(out_der, HDR, 16u);
    memcpy(out_der + 9u, oid, 3u);
    memcpy(out_der + 16u, priv, 32u);
    return true;
}

static bool
summa_x509__decode_curve25519_pkcs8(const uint8_t oid[3], const uint8_t* der, size_t der_len, uint8_t out_priv[32]) {
    if (!der || !out_priv) {
        return false;
    }
    SummaAsn1Reader r;
    summa_asn1_reader_init(&r, der, der_len);
    SummaAsn1Tlv top = {0}, alg = {0}, alg_oid = {0}, outer_oct = {0}, inner_oct = {0};
    if (!summa_asn1_read_expect(&r, SUMMA_ASN1_TAG_SEQUENCE, &top) || !summa_asn1_reader_done(&r)) {
        return false;
    }
    SummaAsn1Reader tr  = summa_asn1_tlv_reader(&top);
    uint64_t        ver = 0u;
    if (!summa_asn1_read_u64(&tr, &ver) || (ver != 0u && ver != 1u)) {
        return false;
    }
    if (!summa_asn1_read_expect(&tr, SUMMA_ASN1_TAG_SEQUENCE, &alg)) {
        return false;
    }
    SummaAsn1Reader ar = summa_asn1_tlv_reader(&alg);
    if (!summa_asn1_read_expect(&ar, SUMMA_ASN1_TAG_OID, &alg_oid) || !summa_asn1_reader_done(&ar) ||
        !summa_x509__slice_eq_lit(alg_oid.content, alg_oid.content_len, oid, 3u)) {
        return false;
    }
    if (!summa_asn1_read_expect(&tr, SUMMA_ASN1_TAG_OCTET_STRING, &outer_oct)) {
        return false;
    }
    SummaAsn1Reader okr = summa_asn1_tlv_reader(&outer_oct);
    if (!summa_asn1_read_expect(&okr, SUMMA_ASN1_TAG_OCTET_STRING, &inner_oct) || !summa_asn1_reader_done(&okr) ||
        inner_oct.content_len != 32u) {
        return false;
    }
    /* Optional v1 attributes [0] / publicKey [1] may follow; validate TLV framing cleanly if present */
    while (!summa_asn1_reader_done(&tr)) {
        SummaAsn1Tlv extra = {0};
        if (!summa_asn1_read_tlv(&tr, &extra)) {
            return false;
        }
    }
    memcpy(out_priv, inner_oct.content, 32u);
    return true;
}

bool summa_x509_ed25519_encode_spki(const uint8_t pub[32], uint8_t out_der[SUMMA_X509_ED25519_SPKI_SIZE]) {
    return summa_x509__encode_curve25519_spki(SUMMA_X509__OID_ED25519, pub, out_der);
}

bool summa_x509_ed25519_decode_spki(const uint8_t* der, size_t der_len, uint8_t out_pub[32]) {
    return summa_x509__decode_curve25519_spki(SUMMA_X509__OID_ED25519, der, der_len, out_pub);
}

bool summa_x509_ed25519_encode_pkcs8(const uint8_t seed[32], uint8_t out_der[SUMMA_X509_ED25519_PKCS8_SIZE]) {
    return summa_x509__encode_curve25519_pkcs8(SUMMA_X509__OID_ED25519, seed, out_der);
}

bool summa_x509_ed25519_decode_pkcs8(const uint8_t* der, size_t der_len, uint8_t out_seed[32]) {
    return summa_x509__decode_curve25519_pkcs8(SUMMA_X509__OID_ED25519, der, der_len, out_seed);
}

bool summa_x509_x25519_encode_spki(const uint8_t pub[32], uint8_t out_der[SUMMA_X509_X25519_SPKI_SIZE]) {
    return summa_x509__encode_curve25519_spki(SUMMA_X509__OID_X25519, pub, out_der);
}

bool summa_x509_x25519_decode_spki(const uint8_t* der, size_t der_len, uint8_t out_pub[32]) {
    return summa_x509__decode_curve25519_spki(SUMMA_X509__OID_X25519, der, der_len, out_pub);
}

bool summa_x509_x25519_encode_pkcs8(const uint8_t scalar[32], uint8_t out_der[SUMMA_X509_X25519_PKCS8_SIZE]) {
    return summa_x509__encode_curve25519_pkcs8(SUMMA_X509__OID_X25519, scalar, out_der);
}

bool summa_x509_x25519_decode_pkcs8(const uint8_t* der, size_t der_len, uint8_t out_scalar[32]) {
    return summa_x509__decode_curve25519_pkcs8(SUMMA_X509__OID_X25519, der, der_len, out_scalar);
}

/* ── RFC 5280 / RFC 8410 X.509 Certificate Parser ─────────────────────────── */

const char* summa_x509_status_str(SummaX509Status status) {
    switch (status) {
    case SUMMA_X509_OK:
        return "ok";
    case SUMMA_X509_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_X509_ERR_ASN1:
        return "malformed ASN.1 DER";
    case SUMMA_X509_ERR_UNSUPPORTED_VERSION:
        return "unsupported X.509 version";
    case SUMMA_X509_ERR_ALG_MISMATCH:
        return "TBS and outer signature algorithms differ";
    case SUMMA_X509_ERR_UNSUPPORTED_ALG:
        return "unsupported signature or public key algorithm";
    case SUMMA_X509_ERR_UNKNOWN_CRITICAL_EXT:
        return "unrecognized critical X.509 extension";
    case SUMMA_X509_ERR_INVALID_TIME:
        return "invalid X.509 validity timestamp";
    case SUMMA_X509_ERR_EXPIRED:
        return "certificate has expired";
    case SUMMA_X509_ERR_NOT_YET_VALID:
        return "certificate is not yet valid";
    case SUMMA_X509_ERR_BAD_SIGNATURE:
        return "signature verification failed";
    case SUMMA_X509_ERR_ISSUER_MISMATCH:
        return "certificate issuer does not match parent subject";
    case SUMMA_X509_ERR_NOT_CA:
        return "issuer certificate is not permitted to sign CA/leaf certs";
    case SUMMA_X509_ERR_KEY_USAGE:
        return "issuer KeyUsage lacks keyCertSign";
    case SUMMA_X509_ERR_PATH_LEN_EXCEEDED:
        return "basicConstraints pathLenConstraint exceeded";
    case SUMMA_X509_ERR_HOSTNAME_MISMATCH:
        return "certificate hostname/IP does not match";
    case SUMMA_X509_ERR_UNTRUSTED_ROOT:
        return "certificate chain does not terminate at a trusted root";
    case SUMMA_X509_ERR_OOM:
        return "out of memory";
    }
    return "unknown X.509 error";
}

static bool summa_x509__parse_alg_id(const SummaAsn1Tlv* seq, SummaX509Alg* out_alg) {
    SummaAsn1Reader r   = summa_asn1_tlv_reader(seq);
    SummaAsn1Tlv    oid = {0};
    if (!summa_asn1_read_expect(&r, SUMMA_ASN1_TAG_OID, &oid)) {
        return false;
    }
    if (summa_x509__slice_eq_lit(oid.content, oid.content_len, SUMMA_X509__OID_ED25519, 3u)) {
        if (!summa_asn1_reader_done(&r)) {
            return false; /* RFC 8410 forbids parameters on Ed25519 */
        }
        *out_alg = SUMMA_X509_ALG_ED25519;
        return true;
    }
    if (summa_x509__slice_eq_lit(oid.content, oid.content_len, SUMMA_X509__OID_X25519, 3u)) {
        if (!summa_asn1_reader_done(&r)) {
            return false;
        }
        *out_alg = SUMMA_X509_ALG_X25519;
        return true;
    }
    if (summa_x509__slice_eq_lit(oid.content, oid.content_len, SUMMA_X509__OID_RSA_SHA256, 9u)) {
        *out_alg = SUMMA_X509_ALG_RSA_SHA256;
    } else if (summa_x509__slice_eq_lit(oid.content, oid.content_len, SUMMA_X509__OID_ECDSA_SHA256, 8u)) {
        *out_alg = SUMMA_X509_ALG_ECDSA_SHA256;
    } else {
        *out_alg = SUMMA_X509_ALG_UNKNOWN;
    }
    while (!summa_asn1_reader_done(&r)) {
        SummaAsn1Tlv param = {0};
        if (!summa_asn1_read_tlv(&r, &param)) {
            return false;
        }
    }
    return true;
}

static bool
summa_x509__parse_name(const SummaAsn1Tlv* name_seq, char* cn_buf, size_t cn_cap, char* org_buf, size_t org_cap) {
    SummaAsn1Reader r = summa_asn1_tlv_reader(name_seq);
    while (!summa_asn1_reader_done(&r)) {
        SummaAsn1Tlv rdn = {0};
        if (!summa_asn1_read_expect(&r, SUMMA_ASN1_TAG_SET, &rdn)) {
            return false;
        }
        SummaAsn1Reader rr = summa_asn1_tlv_reader(&rdn);
        if (summa_asn1_reader_done(&rr)) {
            return false;
        }
        while (!summa_asn1_reader_done(&rr)) {
            SummaAsn1Tlv atv = {0}, oid = {0}, val = {0};
            if (!summa_asn1_read_expect(&rr, SUMMA_ASN1_TAG_SEQUENCE, &atv)) {
                return false;
            }
            SummaAsn1Reader ar = summa_asn1_tlv_reader(&atv);
            if (!summa_asn1_read_expect(&ar, SUMMA_ASN1_TAG_OID, &oid) || !summa_asn1_read_tlv(&ar, &val) ||
                !summa_asn1_reader_done(&ar)) {
                return false;
            }
            bool is_str = (val.tag == SUMMA_ASN1_TAG_UTF8_STRING || val.tag == SUMMA_ASN1_TAG_PRINTABLE_STRING ||
                           val.tag == SUMMA_ASN1_TAG_IA5_STRING);
            if (!is_str || memchr(val.content, '\0', val.content_len) != nullptr) {
                continue;
            }
            if (cn_buf && cn_cap > 0u && cn_buf[0] == '\0' &&
                summa_x509__slice_eq_lit(oid.content, oid.content_len, SUMMA_X509__OID_CN, 3u)) {
                size_t copy = val.content_len < cn_cap - 1u ? val.content_len : cn_cap - 1u;
                memcpy(cn_buf, val.content, copy);
                cn_buf[copy] = '\0';
            } else if (org_buf && org_cap > 0u && org_buf[0] == '\0' &&
                       summa_x509__slice_eq_lit(oid.content, oid.content_len, SUMMA_X509__OID_ORG, 3u)) {
                size_t copy = val.content_len < org_cap - 1u ? val.content_len : org_cap - 1u;
                memcpy(org_buf, val.content, copy);
                org_buf[copy] = '\0';
            }
        }
    }
    return true;
}

static SummaX509Status summa_x509__parse_extensions(const SummaAsn1Tlv* ext_wrap, SummaX509Cert* out) {
    SummaAsn1Reader wr  = summa_asn1_tlv_reader(ext_wrap);
    SummaAsn1Tlv    seq = {0};
    if (!summa_asn1_read_expect(&wr, SUMMA_ASN1_TAG_SEQUENCE, &seq) || !summa_asn1_reader_done(&wr)) {
        return SUMMA_X509_ERR_ASN1;
    }
    SummaAsn1Reader r = summa_asn1_tlv_reader(&seq);
    if (summa_asn1_reader_done(&r)) {
        return SUMMA_X509_ERR_ASN1; /* RFC 5280 Extensions SEQUENCE SIZE (1..MAX) */
    }
    while (!summa_asn1_reader_done(&r)) {
        SummaAsn1Tlv ext = {0}, oid = {0}, next = {0}, val_oct = {0};
        if (!summa_asn1_read_expect(&r, SUMMA_ASN1_TAG_SEQUENCE, &ext)) {
            return SUMMA_X509_ERR_ASN1;
        }
        SummaAsn1Reader er = summa_asn1_tlv_reader(&ext);
        if (!summa_asn1_read_expect(&er, SUMMA_ASN1_TAG_OID, &oid) || !summa_asn1_read_tlv(&er, &next)) {
            return SUMMA_X509_ERR_ASN1;
        }
        bool critical = false;
        if (next.tag == SUMMA_ASN1_TAG_BOOLEAN) {
            if (next.content_len != 1u || (next.content[0] != 0x00u && next.content[0] != 0xFFu)) {
                return SUMMA_X509_ERR_ASN1;
            }
            if (next.content[0] == 0x00u) {
                return SUMMA_X509_ERR_ASN1; /* DER forbids explicitly encoding DEFAULT FALSE */
            }
            critical = true;
            if (!summa_asn1_read_expect(&er, SUMMA_ASN1_TAG_OCTET_STRING, &val_oct)) {
                return SUMMA_X509_ERR_ASN1;
            }
        } else if (next.tag == SUMMA_ASN1_TAG_OCTET_STRING) {
            val_oct = next;
        } else {
            return SUMMA_X509_ERR_ASN1;
        }
        if (!summa_asn1_reader_done(&er)) {
            return SUMMA_X509_ERR_ASN1;
        }

        if (summa_x509__slice_eq_lit(oid.content, oid.content_len, SUMMA_X509__OID_EXT_BC, 3u)) {
            if (out->has_basic_constraints) {
                return SUMMA_X509_ERR_ASN1;
            }
            SummaAsn1Reader vr = summa_asn1_tlv_reader(&val_oct);
            SummaAsn1Tlv    bc = {0};
            if (!summa_asn1_read_expect(&vr, SUMMA_ASN1_TAG_SEQUENCE, &bc) || !summa_asn1_reader_done(&vr)) {
                return SUMMA_X509_ERR_ASN1;
            }
            out->has_basic_constraints = true;
            out->is_ca                 = false;
            out->path_len_constraint   = -1;
            SummaAsn1Reader bcr        = summa_asn1_tlv_reader(&bc);
            if (!summa_asn1_reader_done(&bcr)) {
                SummaAsn1Tlv item = {0};
                if (!summa_asn1_read_tlv(&bcr, &item)) {
                    return SUMMA_X509_ERR_ASN1;
                }
                if (item.tag == SUMMA_ASN1_TAG_BOOLEAN) {
                    if (item.content_len != 1u || (item.content[0] != 0x00u && item.content[0] != 0xFFu)) {
                        return SUMMA_X509_ERR_ASN1;
                    }
                    out->is_ca = (item.content[0] == 0xFFu);
                    if (!summa_asn1_reader_done(&bcr)) {
                        SummaAsn1Reader ir = {0};
                        summa_asn1_reader_init(&ir, bcr.data + bcr.pos, bcr.len - bcr.pos);
                        uint64_t plen = 0u;
                        if (!summa_asn1_read_u64(&ir, &plen) || !summa_asn1_reader_done(&ir) || plen > INT32_MAX) {
                            return SUMMA_X509_ERR_ASN1;
                        }
                        out->path_len_constraint = (int32_t)plen;
                    }
                } else if (item.tag == SUMMA_ASN1_TAG_INTEGER) {
                    SummaAsn1Reader ir;
                    summa_asn1_reader_init(&ir, item.raw, item.raw_len);
                    uint64_t plen = 0u;
                    if (!summa_asn1_read_u64(&ir, &plen) || !summa_asn1_reader_done(&bcr) || plen > INT32_MAX) {
                        return SUMMA_X509_ERR_ASN1;
                    }
                    out->path_len_constraint = (int32_t)plen;
                } else {
                    return SUMMA_X509_ERR_ASN1;
                }
            }
        } else if (summa_x509__slice_eq_lit(oid.content, oid.content_len, SUMMA_X509__OID_EXT_KU, 3u)) {
            if (out->has_key_usage) {
                return SUMMA_X509_ERR_ASN1;
            }
            SummaAsn1Reader vr     = summa_asn1_tlv_reader(&val_oct);
            const uint8_t*  bs     = nullptr;
            size_t          bs_len = 0u;
            uint8_t         unused = 0u;
            if (!summa_asn1_read_bit_string(&vr, &bs, &bs_len, &unused) || !summa_asn1_reader_done(&vr) ||
                bs_len == 0u) {
                return SUMMA_X509_ERR_ASN1;
            }
            size_t   total_bits = bs_len * 8u - unused;
            uint32_t mask       = 0u;
            for (size_t bi = 0u; bi < 9u && bi < total_bits; ++bi) {
                if ((bs[bi / 8u] & (uint8_t)(0x80u >> (bi % 8u))) != 0u) {
                    mask |= (1u << bi);
                }
            }
            out->has_key_usage = true;
            out->key_usage     = mask;
        } else if (summa_x509__slice_eq_lit(oid.content, oid.content_len, SUMMA_X509__OID_EXT_SAN, 3u)) {
            SummaAsn1Reader vr  = summa_asn1_tlv_reader(&val_oct);
            SummaAsn1Tlv    san = {0};
            if (!summa_asn1_read_expect(&vr, SUMMA_ASN1_TAG_SEQUENCE, &san) || !summa_asn1_reader_done(&vr)) {
                return SUMMA_X509_ERR_ASN1;
            }
            SummaAsn1Reader sr = summa_asn1_tlv_reader(&san);
            while (!summa_asn1_reader_done(&sr)) {
                SummaAsn1Tlv gn = {0};
                if (!summa_asn1_read_tlv(&sr, &gn)) {
                    return SUMMA_X509_ERR_ASN1;
                }
                if (gn.tag == SUMMA_ASN1_CTX_PRIMITIVE(2u)) {
                    if (gn.content_len == 0u || gn.content_len >= sizeof(out->sans[0].dns) ||
                        memchr(gn.content, '\0', gn.content_len) != nullptr) {
                        return SUMMA_X509_ERR_ASN1;
                    }
                    if (out->san_count < SUMMA_X509_MAX_SANS) {
                        SummaX509San* entry = &out->sans[out->san_count++];
                        entry->kind         = SUMMA_X509_SAN_DNS;
                        memcpy(entry->dns, gn.content, gn.content_len);
                        entry->dns[gn.content_len] = '\0';
                    }
                } else if (gn.tag == SUMMA_ASN1_CTX_PRIMITIVE(7u)) {
                    if (gn.content_len != 4u && gn.content_len != 16u) {
                        return SUMMA_X509_ERR_ASN1;
                    }
                    if (out->san_count < SUMMA_X509_MAX_SANS) {
                        SummaX509San* entry = &out->sans[out->san_count++];
                        entry->kind         = SUMMA_X509_SAN_IP;
                        memcpy(entry->ip, gn.content, gn.content_len);
                        entry->ip_len = gn.content_len;
                    }
                }
            }
        } else if (summa_x509__slice_eq_lit(oid.content, oid.content_len, SUMMA_X509__OID_EXT_SKI, 3u) ||
                   summa_x509__slice_eq_lit(oid.content, oid.content_len, SUMMA_X509__OID_EXT_AKI, 3u) ||
                   summa_x509__slice_eq_lit(oid.content, oid.content_len, SUMMA_X509__OID_EXT_EKU, 3u)) {
            SummaAsn1Reader vr    = summa_asn1_tlv_reader(&val_oct);
            SummaAsn1Tlv    inner = {0};
            if (!summa_asn1_read_tlv(&vr, &inner) || !summa_asn1_reader_done(&vr)) {
                return SUMMA_X509_ERR_ASN1;
            }
        } else if (critical) {
            return SUMMA_X509_ERR_UNKNOWN_CRITICAL_EXT;
        }
    }
    return SUMMA_X509_OK;
}

SummaX509Status summa_x509_parse_der(const uint8_t* der, size_t der_len, SummaX509Cert* out) {
    if (!der || der_len == 0u || !out) {
        return SUMMA_X509_ERR_INVALID_ARG;
    }
    *out = (SummaX509Cert){.der_raw = der, .der_len = der_len, .path_len_constraint = -1};

    SummaAsn1Reader r;
    summa_asn1_reader_init(&r, der, der_len);
    SummaAsn1Tlv cert_seq = {0}, tbs = {0}, outer_alg = {0};
    if (!summa_asn1_read_expect(&r, SUMMA_ASN1_TAG_SEQUENCE, &cert_seq) || !summa_asn1_reader_done(&r)) {
        return SUMMA_X509_ERR_ASN1;
    }

    SummaAsn1Reader cr         = summa_asn1_tlv_reader(&cert_seq);
    const uint8_t*  sig_bytes  = nullptr;
    size_t          sig_len    = 0u;
    uint8_t         sig_unused = 0u;
    if (!summa_asn1_read_expect(&cr, SUMMA_ASN1_TAG_SEQUENCE, &tbs) ||
        !summa_asn1_read_expect(&cr, SUMMA_ASN1_TAG_SEQUENCE, &outer_alg) ||
        !summa_asn1_read_bit_string(&cr, &sig_bytes, &sig_len, &sig_unused) || !summa_asn1_reader_done(&cr)) {
        return SUMMA_X509_ERR_ASN1;
    }
    if (sig_unused != 0u) {
        return SUMMA_X509_ERR_ASN1;
    }

    SummaX509Alg parsed_outer_alg = SUMMA_X509_ALG_UNKNOWN;
    if (!summa_x509__parse_alg_id(&outer_alg, &parsed_outer_alg)) {
        return SUMMA_X509_ERR_ASN1;
    }
    out->tbs_raw   = (SummaX509Slice){.data = tbs.raw, .len = tbs.raw_len};
    out->signature = (SummaX509Slice){.data = sig_bytes, .len = sig_len};

    SummaAsn1Reader tr   = summa_asn1_tlv_reader(&tbs);
    SummaAsn1Tlv    next = {0};
    if (!summa_asn1_read_tlv(&tr, &next)) {
        return SUMMA_X509_ERR_ASN1;
    }
    if (next.tag == SUMMA_ASN1_CTX_CONSTRUCTED(0u)) {
        SummaAsn1Reader vr  = summa_asn1_tlv_reader(&next);
        uint64_t        ver = 0u;
        if (!summa_asn1_read_u64(&vr, &ver) || !summa_asn1_reader_done(&vr)) {
            return SUMMA_X509_ERR_ASN1;
        }
        if (ver == 0u || ver > 2u) {
            return SUMMA_X509_ERR_UNSUPPORTED_VERSION; /* DER v1 must omit version [0] */
        }
        out->version = (int)ver;
        if (!summa_asn1_read_tlv(&tr, &next)) {
            return SUMMA_X509_ERR_ASN1;
        }
    } else {
        out->version = 0;
    }

    /* Serial number */
    if (next.tag != SUMMA_ASN1_TAG_INTEGER) {
        return SUMMA_X509_ERR_ASN1;
    }
    SummaAsn1Reader sr_chk;
    summa_asn1_reader_init(&sr_chk, next.raw, next.raw_len);
    const uint8_t* ser_bytes = nullptr;
    size_t         ser_len   = 0u;
    if (!summa_asn1_read_integer_bytes(&sr_chk, &ser_bytes, &ser_len)) {
        return SUMMA_X509_ERR_ASN1;
    }
    out->serial = (SummaX509Slice){.data = ser_bytes, .len = ser_len};

    /* TBS signature algorithm */
    SummaAsn1Tlv tbs_alg = {0}, issuer = {0}, validity = {0}, subject = {0}, spki = {0};
    if (!summa_asn1_read_expect(&tr, SUMMA_ASN1_TAG_SEQUENCE, &tbs_alg) ||
        !summa_asn1_read_expect(&tr, SUMMA_ASN1_TAG_SEQUENCE, &issuer) ||
        !summa_asn1_read_expect(&tr, SUMMA_ASN1_TAG_SEQUENCE, &validity) ||
        !summa_asn1_read_expect(&tr, SUMMA_ASN1_TAG_SEQUENCE, &subject) ||
        !summa_asn1_read_expect(&tr, SUMMA_ASN1_TAG_SEQUENCE, &spki)) {
        return SUMMA_X509_ERR_ASN1;
    }

    SummaX509Alg parsed_tbs_alg = SUMMA_X509_ALG_UNKNOWN;
    if (!summa_x509__parse_alg_id(&tbs_alg, &parsed_tbs_alg)) {
        return SUMMA_X509_ERR_ASN1;
    }
    if (!summa_x509__slice_eq_lit(tbs_alg.raw, tbs_alg.raw_len, outer_alg.raw, outer_alg.raw_len) ||
        parsed_tbs_alg != parsed_outer_alg) {
        return SUMMA_X509_ERR_ALG_MISMATCH;
    }
    out->sig_alg = parsed_outer_alg;

    out->issuer_raw  = (SummaX509Slice){.data = issuer.raw, .len = issuer.raw_len};
    out->subject_raw = (SummaX509Slice){.data = subject.raw, .len = subject.raw_len};
    if (!summa_x509__parse_name(&issuer, out->issuer_cn, sizeof(out->issuer_cn), nullptr, 0u) ||
        !summa_x509__parse_name(
            &subject, out->subject_cn, sizeof(out->subject_cn), out->subject_org, sizeof(out->subject_org))) {
        return SUMMA_X509_ERR_ASN1;
    }

    SummaAsn1Reader valr = summa_asn1_tlv_reader(&validity);
    if (!summa_asn1_read_time(&valr, &out->not_before_unix) || !summa_asn1_read_time(&valr, &out->not_after_unix) ||
        !summa_asn1_reader_done(&valr)) {
        return SUMMA_X509_ERR_INVALID_TIME;
    }
    if (out->not_before_unix > out->not_after_unix) {
        return SUMMA_X509_ERR_INVALID_TIME;
    }

    /* SubjectPublicKeyInfo */
    SummaAsn1Reader spkir     = summa_asn1_tlv_reader(&spki);
    SummaAsn1Tlv    pk_alg    = {0};
    const uint8_t*  pk_bits   = nullptr;
    size_t          pk_len    = 0u;
    uint8_t         pk_unused = 0u;
    if (!summa_asn1_read_expect(&spkir, SUMMA_ASN1_TAG_SEQUENCE, &pk_alg) ||
        !summa_asn1_read_bit_string(&spkir, &pk_bits, &pk_len, &pk_unused) || !summa_asn1_reader_done(&spkir) ||
        pk_unused != 0u) {
        return SUMMA_X509_ERR_ASN1;
    }
    if (!summa_x509__parse_alg_id(&pk_alg, &out->pubkey_alg)) {
        return SUMMA_X509_ERR_ASN1;
    }
    out->pubkey_raw = (SummaX509Slice){.data = pk_bits, .len = pk_len};

    /* Optional unique IDs [1], [2] and extensions [3] */
    bool seen_uid1 = false, seen_uid2 = false;
    while (!summa_asn1_reader_done(&tr)) {
        SummaAsn1Tlv opt = {0};
        if (!summa_asn1_read_tlv(&tr, &opt)) {
            return SUMMA_X509_ERR_ASN1;
        }
        if (opt.tag == SUMMA_ASN1_CTX_PRIMITIVE(1u) && !seen_uid1 && out->version >= 1) {
            seen_uid1 = true;
        } else if (opt.tag == SUMMA_ASN1_CTX_PRIMITIVE(2u) && !seen_uid2 && out->version >= 1) {
            seen_uid2 = true;
        } else if (opt.tag == SUMMA_ASN1_CTX_CONSTRUCTED(3u) && out->version == 2 && summa_asn1_reader_done(&tr)) {
            SummaX509Status st = summa_x509__parse_extensions(&opt, out);
            if (st != SUMMA_X509_OK) {
                return st;
            }
        } else {
            return SUMMA_X509_ERR_ASN1;
        }
    }

    return SUMMA_X509_OK;
}

bool summa_x509_fingerprint_sha256(const uint8_t* der, size_t der_len, uint8_t out_sha256[32]) {
    if (!der || der_len == 0u || !out_sha256) {
        return false;
    }
    summa_sha256(der, der_len, out_sha256);
    return true;
}

SummaX509Status summa_x509_verify_signature(const SummaX509Cert* cert, const SummaX509Cert* issuer) {
    if (!cert || !issuer) {
        return SUMMA_X509_ERR_INVALID_ARG;
    }
    if (cert->sig_alg != SUMMA_X509_ALG_ED25519 || issuer->pubkey_alg != SUMMA_X509_ALG_ED25519) {
        return SUMMA_X509_ERR_UNSUPPORTED_ALG;
    }
    if (cert->signature.len != 64u || issuer->pubkey_raw.len != 32u || !cert->tbs_raw.data) {
        return SUMMA_X509_ERR_ASN1;
    }
    if (!summa_ed25519_verify(cert->signature.data, cert->tbs_raw.data, cert->tbs_raw.len, issuer->pubkey_raw.data)) {
        return SUMMA_X509_ERR_BAD_SIGNATURE;
    }
    return SUMMA_X509_OK;
}

/* ── Strict Hostname / IPv4 / IPv6 Matching (RFC 6125 / RFC 9525) ─────────── */

static char summa_x509__ascii_lower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static bool summa_x509__eq_ci_n(const char* a, const char* b, size_t len) {
    for (size_t i = 0u; i < len; ++i) {
        if (summa_x509__ascii_lower(a[i]) != summa_x509__ascii_lower(b[i])) {
            return false;
        }
    }
    return true;
}

static bool summa_x509__parse_ipv4(const char* s, uint8_t out[4]) {
    if (!s || s[0] == '\0') {
        return false;
    }
    size_t pos = 0u;
    for (int oct = 0; oct < 4; ++oct) {
        if (s[pos] < '0' || s[pos] > '9') {
            return false;
        }
        uint32_t v   = 0u;
        size_t   len = 0u;
        while (s[pos] >= '0' && s[pos] <= '9') {
            if (len > 0u && v == 0u) {
                return false; /* forbid leading zero */
            }
            v = v * 10u + (uint32_t)(s[pos] - '0');
            if (v > 255u) {
                return false;
            }
            ++pos;
            ++len;
        }
        out[oct] = (uint8_t)v;
        if (oct < 3) {
            if (s[pos] != '.') {
                return false;
            }
            ++pos;
        }
    }
    return s[pos] == '\0';
}

static bool summa_x509__parse_ipv6(const char* s, uint8_t out[16]) {
    if (!s || !strchr(s, ':')) {
        return false;
    }
    uint16_t words[8]     = {0};
    size_t   count        = 0u;
    size_t   compress_idx = SIZE_MAX;
    size_t   pos          = 0u;

    if (s[0] == ':' && s[1] == ':') {
        compress_idx = 0u;
        pos          = 2u;
    } else if (s[0] == ':') {
        return false;
    }

    while (s[pos] != '\0') {
        if (count >= 8u) {
            return false;
        }
        /* Embedded trailing IPv4 e.g. ::ffff:127.0.0.1 */
        uint8_t v4[4];
        if (summa_x509__parse_ipv4(s + pos, v4)) {
            if (count + 2u > 8u) {
                return false;
            }
            words[count++] = (uint16_t)(((uint16_t)v4[0] << 8u) | v4[1]);
            words[count++] = (uint16_t)(((uint16_t)v4[2] << 8u) | v4[3]);
            pos += strlen(s + pos);
            break;
        }

        uint32_t val    = 0u;
        size_t   digits = 0u;
        while (digits < 4u) {
            char c = s[pos];
            if (c >= '0' && c <= '9') {
                val = (val << 4u) | (uint32_t)(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                val = (val << 4u) | (uint32_t)(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                val = (val << 4u) | (uint32_t)(c - 'A' + 10);
            } else {
                break;
            }
            ++pos;
            ++digits;
        }
        if (digits == 0u) {
            return false;
        }
        words[count++] = (uint16_t)val;
        if (s[pos] == '\0') {
            break;
        }
        if (s[pos] != ':') {
            return false;
        }
        ++pos;
        if (s[pos] == ':') {
            if (compress_idx != SIZE_MAX) {
                return false;
            }
            compress_idx = count;
            ++pos;
        } else if (s[pos] == '\0') {
            return false;
        }
    }

    if (compress_idx == SIZE_MAX) {
        if (count != 8u) {
            return false;
        }
    } else {
        if (count >= 8u) {
            return false;
        }
        size_t tail = count - compress_idx;
        if (tail > 0u) {
            memmove(words + (8u - tail), words + compress_idx, tail * sizeof(uint16_t));
        }
        memset(words + compress_idx, 0, (8u - count) * sizeof(uint16_t));
    }

    for (size_t i = 0u; i < 8u; ++i) {
        out[i * 2u]      = (uint8_t)(words[i] >> 8u);
        out[i * 2u + 1u] = (uint8_t)(words[i] & 0xFFu);
    }
    return true;
}

static bool summa_x509__match_dns_pattern(const char* pattern, const char* host) {
    size_t plen = strlen(pattern);
    size_t hlen = strlen(host);
    if (plen == 0u || hlen == 0u) {
        return false;
    }
    if (strchr(pattern, '*') == nullptr) {
        return plen == hlen && summa_x509__eq_ci_n(pattern, host, plen);
    }
    /* Wildcard only valid as entire leftmost label: "*.rest" with at least one dot in rest */
    if (plen < 5u || pattern[0] != '*' || pattern[1] != '.') {
        return false;
    }
    const char* rest = pattern + 2;
    if (strchr(rest, '*') != nullptr || strchr(rest, '.') == nullptr || rest[0] == '.') {
        return false;
    }
    const char* hdot = strchr(host, '.');
    if (!hdot || hdot == host) {
        return false;
    }
    const char* hrest = hdot + 1;
    size_t      rlen  = strlen(rest);
    return strlen(hrest) == rlen && summa_x509__eq_ci_n(rest, hrest, rlen);
}

bool summa_x509_match_hostname(const SummaX509Cert* cert, const char* host) {
    if (!cert || !host || host[0] == '\0') {
        return false;
    }
    uint8_t ip_bytes[16];
    if (summa_x509__parse_ipv4(host, ip_bytes)) {
        for (size_t i = 0u; i < cert->san_count; ++i) {
            if (cert->sans[i].kind == SUMMA_X509_SAN_IP && cert->sans[i].ip_len == 4u &&
                memcmp(cert->sans[i].ip, ip_bytes, 4u) == 0) {
                return true;
            }
        }
        return false;
    }
    if (summa_x509__parse_ipv6(host, ip_bytes)) {
        for (size_t i = 0u; i < cert->san_count; ++i) {
            if (cert->sans[i].kind == SUMMA_X509_SAN_IP && cert->sans[i].ip_len == 16u &&
                memcmp(cert->sans[i].ip, ip_bytes, 16u) == 0) {
                return true;
            }
        }
        return false;
    }

    bool has_dns_san = false;
    for (size_t i = 0u; i < cert->san_count; ++i) {
        if (cert->sans[i].kind == SUMMA_X509_SAN_DNS) {
            has_dns_san = true;
            if (summa_x509__match_dns_pattern(cert->sans[i].dns, host)) {
                return true;
            }
        }
    }
    if (!has_dns_san && cert->san_count == 0u && cert->subject_cn[0] != '\0') {
        return summa_x509__match_dns_pattern(cert->subject_cn, host);
    }
    return false;
}

/* ── Certificate Chain Verification ───────────────────────────────────────── */

static SummaX509Status summa_x509__check_time(const SummaX509Cert* c, int64_t now_unix) {
    if (now_unix == INT64_MIN) {
        return SUMMA_X509_OK;
    }
    if (now_unix < c->not_before_unix) {
        return SUMMA_X509_ERR_NOT_YET_VALID;
    }
    if (now_unix > c->not_after_unix) {
        return SUMMA_X509_ERR_EXPIRED;
    }
    return SUMMA_X509_OK;
}

static bool summa_x509__same_cert(const SummaX509Cert* a, const SummaX509Cert* b) {
    return a->der_len == b->der_len && a->der_len > 0u && memcmp(a->der_raw, b->der_raw, a->der_len) == 0;
}

SummaX509Status summa_x509_verify_chain(const SummaX509Cert* chain,
                                        size_t               chain_len,
                                        const SummaX509Cert* roots,
                                        size_t               root_count,
                                        int64_t              now_unix,
                                        const char*          expected_host) {
    if (!chain || chain_len == 0u || !roots || root_count == 0u) {
        return SUMMA_X509_ERR_INVALID_ARG;
    }

    if (expected_host && expected_host[0] != '\0' && !summa_x509_match_hostname(&chain[0], expected_host)) {
        return SUMMA_X509_ERR_HOSTNAME_MISMATCH;
    }

    for (size_t i = 0u; i < chain_len; ++i) {
        SummaX509Status tst = summa_x509__check_time(&chain[i], now_unix);
        if (tst != SUMMA_X509_OK) {
            return tst;
        }
    }

    size_t sub_ca_count = 0u;
    for (size_t i = 0u; i + 1u < chain_len; ++i) {
        const SummaX509Cert* cert   = &chain[i];
        const SummaX509Cert* issuer = &chain[i + 1u];

        if (!summa_x509__slice_eq_lit(
                cert->issuer_raw.data, cert->issuer_raw.len, issuer->subject_raw.data, issuer->subject_raw.len)) {
            return SUMMA_X509_ERR_ISSUER_MISMATCH;
        }
        if (!issuer->has_basic_constraints || !issuer->is_ca) {
            return SUMMA_X509_ERR_NOT_CA;
        }
        if (issuer->has_key_usage && (issuer->key_usage & SUMMA_X509_KU_KEY_CERT_SIGN) == 0u) {
            return SUMMA_X509_ERR_KEY_USAGE;
        }
        if (issuer->path_len_constraint >= 0 && sub_ca_count > (size_t)issuer->path_len_constraint) {
            return SUMMA_X509_ERR_PATH_LEN_EXCEEDED;
        }
        SummaX509Status sst = summa_x509_verify_signature(cert, issuer);
        if (sst != SUMMA_X509_OK) {
            return sst;
        }
        bool is_self_issued = summa_x509__slice_eq_lit(
            issuer->issuer_raw.data, issuer->issuer_raw.len, issuer->subject_raw.data, issuer->subject_raw.len);
        if (!is_self_issued) {
            ++sub_ca_count;
        }
    }

    const SummaX509Cert* top = &chain[chain_len - 1u];
    for (size_t r = 0u; r < root_count; ++r) {
        const SummaX509Cert* root = &roots[r];
        if (summa_x509__same_cert(top, root)) {
            if (summa_x509__check_time(root, now_unix) != SUMMA_X509_OK) {
                return summa_x509__check_time(root, now_unix);
            }
            if (summa_x509__slice_eq_lit(
                    top->issuer_raw.data, top->issuer_raw.len, root->subject_raw.data, root->subject_raw.len)) {
                SummaX509Status self_st = summa_x509_verify_signature(top, root);
                if (self_st != SUMMA_X509_OK) {
                    return self_st;
                }
            }
            return SUMMA_X509_OK;
        }
    }

    SummaX509Status last_err = SUMMA_X509_ERR_UNTRUSTED_ROOT;
    for (size_t r = 0u; r < root_count; ++r) {
        const SummaX509Cert* root = &roots[r];
        if (!summa_x509__slice_eq_lit(
                top->issuer_raw.data, top->issuer_raw.len, root->subject_raw.data, root->subject_raw.len)) {
            continue;
        }
        SummaX509Status rtime = summa_x509__check_time(root, now_unix);
        if (rtime != SUMMA_X509_OK) {
            last_err = rtime;
            continue;
        }
        if (!root->has_basic_constraints || !root->is_ca) {
            last_err = SUMMA_X509_ERR_NOT_CA;
            continue;
        }
        if (root->has_key_usage && (root->key_usage & SUMMA_X509_KU_KEY_CERT_SIGN) == 0u) {
            last_err = SUMMA_X509_ERR_KEY_USAGE;
            continue;
        }
        if (root->path_len_constraint >= 0 && sub_ca_count > (size_t)root->path_len_constraint) {
            last_err = SUMMA_X509_ERR_PATH_LEN_EXCEEDED;
            continue;
        }
        SummaX509Status sst = summa_x509_verify_signature(top, root);
        if (sst == SUMMA_X509_OK) {
            return SUMMA_X509_OK;
        }
        last_err = sst;
    }

    return last_err;
}

/* ── Ed25519 X.509 v3 Certificate Builder ─────────────────────────────────── */

static bool summa_x509__write_rdn_attr(SummaAsn1Buf* buf, const uint8_t oid[3], const char* val) {
    size_t len      = strlen(val);
    bool   all_prnt = true;
    for (size_t i = 0u; i < len; ++i) {
        if (!summa_x509__is_ascii_printable((unsigned char)val[i])) {
            all_prnt = false;
            break;
        }
    }
    size_t set_mark = buf->len;
    size_t seq_mark = buf->len;
    bool   ok =
        summa_asn1_write_oid_raw(buf, oid, 3u) &&
        (all_prnt ? summa_asn1_write_printable_string(buf, val, len) : summa_asn1_write_utf8_string(buf, val, len)) &&
        summa_asn1_wrap_tag(buf, SUMMA_ASN1_TAG_SEQUENCE, seq_mark) &&
        summa_asn1_wrap_tag(buf, SUMMA_ASN1_TAG_SET, set_mark);
    return ok;
}

static bool summa_x509__write_name(SummaAsn1Buf* buf, const char* org, const char* cn) {
    size_t mark = buf->len;
    if (org && org[0] != '\0') {
        if (!summa_x509__write_rdn_attr(buf, SUMMA_X509__OID_ORG, org)) {
            return false;
        }
    }
    if (!summa_x509__write_rdn_attr(buf, SUMMA_X509__OID_CN, cn)) {
        return false;
    }
    return summa_asn1_wrap_tag(buf, SUMMA_ASN1_TAG_SEQUENCE, mark);
}

static bool summa_x509__write_ed25519_alg_id(SummaAsn1Buf* buf) {
    size_t mark = buf->len;
    return summa_asn1_write_oid_raw(buf, SUMMA_X509__OID_ED25519, 3u) &&
           summa_asn1_wrap_tag(buf, SUMMA_ASN1_TAG_SEQUENCE, mark);
}

static bool summa_x509__write_extension(
    SummaAsn1Buf* buf, const uint8_t* oid, size_t oid_len, bool critical, const uint8_t* val, size_t val_len) {
    size_t mark = buf->len;
    if (!summa_asn1_write_oid_raw(buf, oid, oid_len)) {
        return false;
    }
    if (critical && !summa_asn1_write_boolean(buf, true)) {
        return false;
    }
    return summa_asn1_write_octet_string(buf, val, val_len) && summa_asn1_wrap_tag(buf, SUMMA_ASN1_TAG_SEQUENCE, mark);
}

SummaX509Status summa_x509_build_ed25519(const SummaX509BuildParams* params, uint8_t** out_der, size_t* out_len) {
    if (!params || !params->subject_seed || !params->common_name || params->common_name[0] == '\0' || !out_der ||
        !out_len || params->not_before_unix > params->not_after_unix) {
        return SUMMA_X509_ERR_INVALID_ARG;
    }
    if ((params->issuer_cert == nullptr) != (params->issuer_seed == nullptr)) {
        return SUMMA_X509_ERR_INVALID_ARG;
    }
    *out_der = nullptr;
    *out_len = 0u;

    uint8_t subj_pub[32];
    summa_ed25519_public_key(subj_pub, params->subject_seed);
    uint8_t spki[SUMMA_X509_ED25519_SPKI_SIZE];
    summa_x509_ed25519_encode_spki(subj_pub, spki);

    uint8_t        ser_buf[16];
    const uint8_t* ser_ptr = params->serial;
    size_t         ser_len = params->serial_len;
    if (!ser_ptr || ser_len == 0u) {
        if (!summa_crypto_random_bytes(ser_buf, sizeof(ser_buf))) {
            return SUMMA_X509_ERR_OOM;
        }
        ser_buf[0] &= 0x7Fu;
        if (ser_buf[0] == 0u) {
            ser_buf[0] = 0x01u;
        }
        ser_ptr = ser_buf;
        ser_len = sizeof(ser_buf);
    }

    SummaAsn1Buf tbs = {0};
    bool         ok  = true;

    /* Version [0] EXPLICIT INTEGER 2 (v3) */
    size_t ver_mark = tbs.len;
    ok = ok && summa_asn1_write_u64(&tbs, 2u) && summa_asn1_wrap_tag(&tbs, SUMMA_ASN1_CTX_CONSTRUCTED(0u), ver_mark);

    /* SerialNumber */
    ok = ok && summa_asn1_write_integer_unsigned(&tbs, ser_ptr, ser_len);

    /* Signature AlgorithmIdentifier */
    ok = ok && summa_x509__write_ed25519_alg_id(&tbs);

    /* Issuer Name */
    if (params->issuer_cert) {
        if (!params->issuer_cert->subject_raw.data || params->issuer_cert->subject_raw.len == 0u) {
            summa_asn1_buf_free(&tbs);
            return SUMMA_X509_ERR_INVALID_ARG;
        }
        size_t before = tbs.len;
        if (!summa_asn1__buf_reserve(&tbs, params->issuer_cert->subject_raw.len)) {
            summa_asn1_buf_free(&tbs);
            return SUMMA_X509_ERR_OOM;
        }
        memcpy(tbs.data + before, params->issuer_cert->subject_raw.data, params->issuer_cert->subject_raw.len);
        tbs.len += params->issuer_cert->subject_raw.len;
    } else {
        ok = ok && summa_x509__write_name(&tbs, params->organization, params->common_name);
    }

    /* Validity */
    size_t val_mark = tbs.len;
    ok              = ok && summa_asn1_write_time(&tbs, params->not_before_unix) &&
                      summa_asn1_write_time(&tbs, params->not_after_unix) &&
                      summa_asn1_wrap_tag(&tbs, SUMMA_ASN1_TAG_SEQUENCE, val_mark);

    /* Subject Name */
    ok = ok && summa_x509__write_name(&tbs, params->organization, params->common_name);

    /* SubjectPublicKeyInfo */
    if (ok) {
        if (!summa_asn1__buf_reserve(&tbs, sizeof(spki))) {
            ok = false;
        } else {
            memcpy(tbs.data + tbs.len, spki, sizeof(spki));
            tbs.len += sizeof(spki);
        }
    }

    /* Extensions [3] EXPLICIT SEQUENCE */
    size_t ext_wrap_mark = tbs.len;
    size_t ext_seq_mark  = tbs.len;
    bool   wrote_any_ext = false;

    /* BasicConstraints (always encode for CAs, or when pathLen set) */
    if (ok && (params->is_ca || params->path_len_constraint >= 0)) {
        SummaAsn1Buf bc      = {0};
        size_t       bc_mark = bc.len;
        bool         bc_ok   = true;
        if (params->is_ca) {
            bc_ok = bc_ok && summa_asn1_write_boolean(&bc, true);
        }
        if (params->path_len_constraint >= 0) {
            bc_ok = bc_ok && summa_asn1_write_u64(&bc, (uint64_t)params->path_len_constraint);
        }
        bc_ok = bc_ok && summa_asn1_wrap_tag(&bc, SUMMA_ASN1_TAG_SEQUENCE, bc_mark);
        ok    = bc_ok && summa_x509__write_extension(&tbs, SUMMA_X509__OID_EXT_BC, 3u, true, bc.data, bc.len);
        summa_asn1_buf_free(&bc);
        wrote_any_ext = true;
    }

    /* KeyUsage */
    if (ok && params->key_usage != 0u) {
        uint8_t bytes[2] = {0u, 0u};
        int     highest  = -1;
        for (int bi = 0; bi < 9; ++bi) {
            if ((params->key_usage & (1u << bi)) != 0u) {
                bytes[bi / 8] |= (uint8_t)(0x80u >> (bi % 8));
                highest = bi;
            }
        }
        if (highest >= 0) {
            size_t       nbytes = (highest >= 8) ? 2u : 1u;
            uint8_t      unused = (uint8_t)(nbytes * 8u - (size_t)(highest + 1));
            SummaAsn1Buf ku     = {0};
            if (summa_asn1_write_bit_string(&ku, bytes, nbytes, unused)) {
                ok = summa_x509__write_extension(&tbs, SUMMA_X509__OID_EXT_KU, 3u, true, ku.data, ku.len);
            } else {
                ok = false;
            }
            summa_asn1_buf_free(&ku);
            wrote_any_ext = true;
        }
    }

    /* SubjectAltName (DNS + IPv4) */
    if (ok && (params->dns_san_count > 0u || params->ip4_san_count > 0u)) {
        SummaAsn1Buf san      = {0};
        size_t       san_mark = san.len;
        bool         san_ok   = true;
        for (size_t i = 0u; i < params->dns_san_count && san_ok; ++i) {
            const char* dns = params->dns_sans ? params->dns_sans[i] : nullptr;
            if (!dns || dns[0] == '\0') {
                san_ok = false;
                break;
            }
            san_ok = summa_asn1_write_tlv(&san, SUMMA_ASN1_CTX_PRIMITIVE(2u), dns, strlen(dns));
        }
        for (size_t i = 0u; i < params->ip4_san_count && san_ok; ++i) {
            if (!params->ip4_sans) {
                san_ok = false;
                break;
            }
            san_ok = summa_asn1_write_tlv(&san, SUMMA_ASN1_CTX_PRIMITIVE(7u), params->ip4_sans[i], 4u);
        }
        san_ok = san_ok && summa_asn1_wrap_tag(&san, SUMMA_ASN1_TAG_SEQUENCE, san_mark);
        ok     = san_ok && summa_x509__write_extension(&tbs, SUMMA_X509__OID_EXT_SAN, 3u, false, san.data, san.len);
        summa_asn1_buf_free(&san);
        wrote_any_ext = true;
    }

    if (ok && !wrote_any_ext) {
        /* Still emit non-CA BasicConstraints so extensions SEQUENCE is non-empty for v3 */
        SummaAsn1Buf bc      = {0};
        size_t       bc_mark = bc.len;
        ok                   = summa_asn1_wrap_tag(&bc, SUMMA_ASN1_TAG_SEQUENCE, bc_mark) &&
                               summa_x509__write_extension(&tbs, SUMMA_X509__OID_EXT_BC, 3u, true, bc.data, bc.len);
        summa_asn1_buf_free(&bc);
    }

    ok = ok && summa_asn1_wrap_tag(&tbs, SUMMA_ASN1_TAG_SEQUENCE, ext_seq_mark) &&
         summa_asn1_wrap_tag(&tbs, SUMMA_ASN1_CTX_CONSTRUCTED(3u), ext_wrap_mark) &&
         summa_asn1_wrap_tag(&tbs, SUMMA_ASN1_TAG_SEQUENCE, 0u);

    if (!ok) {
        summa_asn1_buf_free(&tbs);
        return SUMMA_X509_ERR_OOM;
    }

    const uint8_t* sign_seed = params->issuer_seed ? params->issuer_seed : params->subject_seed;
    uint8_t        sig[64];
    summa_ed25519_sign(sig, tbs.data, tbs.len, sign_seed);

    SummaAsn1Buf cert = {0};
    ok                = summa_asn1__buf_reserve(&cert, tbs.len + 80u);
    if (ok) {
        memcpy(cert.data, tbs.data, tbs.len);
        cert.len = tbs.len;
    }
    summa_asn1_buf_free(&tbs);

    ok = ok && summa_x509__write_ed25519_alg_id(&cert) && summa_asn1_write_bit_string(&cert, sig, 64u, 0u) &&
         summa_asn1_wrap_tag(&cert, SUMMA_ASN1_TAG_SEQUENCE, 0u);

    summa_crypto_wipe(sig, sizeof(sig));

    if (!ok) {
        summa_asn1_buf_free(&cert);
        return SUMMA_X509_ERR_OOM;
    }

    *out_der = cert.data;
    *out_len = cert.len;
    return SUMMA_X509_OK;
}

#endif /* SUMMA_X509_IMPLEMENTATION_ONCE */
#endif /* SUMMA_X509_IMPLEMENTATION */
