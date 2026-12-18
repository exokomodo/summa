#ifndef SUMMA_TLS13_H
#define SUMMA_TLS13_H

/*
 * summa/crypto/tls13.h — Zero-dependency ISO C23 RFC 8446 TLS 1.3 engine.
 *
 * Cipher suite : TLS_CHACHA20_POLY1305_SHA256 (0x1303)
 * Key exchange : X25519 (0x001D)
 * Signature    : Ed25519 (0x0807) with X.509 v3 chain & hostname/IP verification
 * Features     : Full 1-RTT client/server handshake, SNI, ALPN, live KeyUpdate,
 *                clean close_notify shutdown, callback I/O transport.
 *
 * Builds purely on <summa/crypto/crypto.h> and <summa/crypto/x509.h>.
 * Define SUMMA_TLS13_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/crypto/crypto.h>
#include <summa/crypto/x509.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_TLS13_CIPHER_CHACHA20_POLY1305_SHA256 0x1303u
#define SUMMA_TLS13_GROUP_X25519 0x001Du
#define SUMMA_TLS13_SIG_ED25519 0x0807u
#define SUMMA_TLS13_MAX_PLAINTEXT 16384u
#define SUMMA_TLS13_MAX_CIPHERTEXT (SUMMA_TLS13_MAX_PLAINTEXT + 256u)
#define SUMMA_TLS13_MAX_ALPN_PROTOCOLS 16u
#define SUMMA_TLS13_MAX_CERT_CHAIN 16u

/* ── Types & Status ───────────────────────────────────────────────────────── */

typedef ptrdiff_t (*SummaTls13ReadFn)(void* io_ctx, uint8_t* buf, size_t len);
typedef ptrdiff_t (*SummaTls13WriteFn)(void* io_ctx, const uint8_t* buf, size_t len);

typedef enum {
    SUMMA_TLS13_OK = 0,
    SUMMA_TLS13_ERR_INVALID_ARG,
    SUMMA_TLS13_ERR_IO,
    SUMMA_TLS13_ERR_EOF,
    SUMMA_TLS13_ERR_PROTOCOL,
    SUMMA_TLS13_ERR_ALERT_RECEIVED,
    SUMMA_TLS13_ERR_BAD_MAC,
    SUMMA_TLS13_ERR_CERT_VERIFY,
    SUMMA_TLS13_ERR_BAD_SIGNATURE,
    SUMMA_TLS13_ERR_BAD_FINISHED,
    SUMMA_TLS13_ERR_UNSUPPORTED,
    SUMMA_TLS13_ERR_RECORD_OVERFLOW,
    SUMMA_TLS13_ERR_STATE,
    SUMMA_TLS13_ERR_OOM,
} SummaTls13Status;

typedef struct {
    SummaTls13ReadFn     io_read;
    SummaTls13WriteFn    io_write;
    void*                io_ctx;
    const char*          server_name;
    const SummaX509Cert* trust_roots;
    size_t               trust_root_count;
    int64_t              now_unix; /* INT64_MIN to skip certificate validity window check */
    const char* const*   alpn_protocols;
    size_t               alpn_count;
    bool                 insecure_skip_verify;
} SummaTls13ClientConfig;

typedef struct {
    SummaTls13ReadFn      io_read;
    SummaTls13WriteFn     io_write;
    void*                 io_ctx;
    const uint8_t* const* cert_chain_der;
    const size_t*         cert_chain_lens;
    size_t                cert_chain_count;
    const uint8_t*        ed25519_seed; /* 32-byte private key seed matching cert_chain_der[0] */
    const char* const*    alpn_protocols;
    size_t                alpn_count;
} SummaTls13ServerConfig;

typedef struct SummaTls13Conn SummaTls13Conn;

/* ── RFC 8446 §7.1 Key Schedule Helpers ───────────────────────────────────── */

bool summa_tls13_hkdf_expand_label(const uint8_t  secret[32],
                                   const char*    label,
                                   const uint8_t* context,
                                   size_t         context_len,
                                   uint8_t*       out,
                                   size_t         out_len);
bool summa_tls13_derive_secret(const uint8_t secret[32],
                               const char*   label,
                               const uint8_t transcript_hash[32],
                               uint8_t       out[32]);
bool summa_tls13_derive_traffic_keys(const uint8_t traffic_secret[32], uint8_t out_key[32], uint8_t out_iv[12]);
bool summa_tls13_compute_finished(const uint8_t traffic_secret[32],
                                  const uint8_t transcript_hash[32],
                                  uint8_t       out_verify_data[32]);

/* ── Connection Lifecycle & Data Plane API ────────────────────────────────── */

const char*     summa_tls13_status_str(SummaTls13Status status);
SummaTls13Conn* summa_tls13_client_create(const SummaTls13ClientConfig* cfg);
SummaTls13Conn* summa_tls13_server_create(const SummaTls13ServerConfig* cfg);
void            summa_tls13_free(SummaTls13Conn* conn);

SummaTls13Status summa_tls13_handshake(SummaTls13Conn* conn);
SummaTls13Status summa_tls13_write(SummaTls13Conn* conn, const void* data, size_t len, size_t* out_written);
SummaTls13Status summa_tls13_read(SummaTls13Conn* conn, void* buf, size_t cap, size_t* out_read);
SummaTls13Status summa_tls13_key_update(SummaTls13Conn* conn, bool request_peer_update);
SummaTls13Status summa_tls13_close(SummaTls13Conn* conn);

bool        summa_tls13_is_established(const SummaTls13Conn* conn);
const char* summa_tls13_negotiated_alpn(const SummaTls13Conn* conn);
const char* summa_tls13_peer_sni(const SummaTls13Conn* conn);
uint8_t     summa_tls13_last_alert(const SummaTls13Conn* conn);
size_t      summa_tls13_pending_read_bytes(const SummaTls13Conn* conn);

#endif /* SUMMA_TLS13_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_TLS13_IMPLEMENTATION
#ifndef SUMMA_TLS13_IMPLEMENTATION_ONCE
#define SUMMA_TLS13_IMPLEMENTATION_ONCE

#include <stdlib.h>
#include <string.h>

/* RFC 8446 record content types & handshake message types */
#define SUMMA_TLS13__CT_CCS 20u
#define SUMMA_TLS13__CT_ALERT 21u
#define SUMMA_TLS13__CT_HANDSHAKE 22u
#define SUMMA_TLS13__CT_APPDATA 23u

#define SUMMA_TLS13__HS_CLIENT_HELLO 1u
#define SUMMA_TLS13__HS_SERVER_HELLO 2u
#define SUMMA_TLS13__HS_NEW_SESSION_TICKET 4u
#define SUMMA_TLS13__HS_ENCRYPTED_EXTENSIONS 8u
#define SUMMA_TLS13__HS_CERTIFICATE 11u
#define SUMMA_TLS13__HS_CERTIFICATE_VERIFY 15u
#define SUMMA_TLS13__HS_FINISHED 20u
#define SUMMA_TLS13__HS_KEY_UPDATE 24u

#define SUMMA_TLS13__EXT_SERVER_NAME 0x0000u
#define SUMMA_TLS13__EXT_SUPPORTED_GROUPS 0x000Au
#define SUMMA_TLS13__EXT_SIG_ALGS 0x000Du
#define SUMMA_TLS13__EXT_ALPN 0x0010u
#define SUMMA_TLS13__EXT_SUPPORTED_VERSIONS 0x002Bu
#define SUMMA_TLS13__EXT_KEY_SHARE 0x0033u

#define SUMMA_TLS13__ALERT_CLOSE_NOTIFY 0u
#define SUMMA_TLS13__ALERT_UNEXPECTED_MESSAGE 10u
#define SUMMA_TLS13__ALERT_BAD_RECORD_MAC 20u
#define SUMMA_TLS13__ALERT_DECODE_ERROR 50u
#define SUMMA_TLS13__ALERT_DECRYPT_ERROR 51u

/* RFC 8446 §4.1.3 HelloRetryRequest sentinel random */
static const uint8_t SUMMA_TLS13__HRR_RANDOM[32] = {
    0xCFu, 0x21u, 0xADu, 0x74u, 0xE5u, 0x9Au, 0x61u, 0x11u, 0xBEu, 0x1Du, 0x8Cu, 0x02u, 0x1Eu, 0x65u, 0xB8u, 0x91u,
    0xC2u, 0xA2u, 0x11u, 0x16u, 0x7Au, 0xBBu, 0x8Cu, 0x5Eu, 0x07u, 0x9Eu, 0x09u, 0xE2u, 0xC8u, 0xA8u, 0x33u, 0x9Cu,
};

typedef struct {
    uint8_t  key[32];
    uint8_t  iv[12];
    uint8_t  secret[32];
    uint64_t seq;
    bool     active;
} SummaTls13KeyState;

typedef struct {
    uint8_t* data;
    size_t   len;
    size_t   cap;
} SummaTls13Buf;

struct SummaTls13Conn {
    bool              is_server;
    bool              established;
    bool              failed;
    bool              tx_closed;
    bool              rx_eof;
    uint8_t           last_alert;
    SummaTls13ReadFn  io_read;
    SummaTls13WriteFn io_write;
    void*             io_ctx;

    /* Handshake & application state */
    SummaSha256Ctx     transcript;
    SummaTls13KeyState tx;
    SummaTls13KeyState rx;
    uint8_t            client_app_secret[32];
    uint8_t            server_app_secret[32];

    /* Client config copies */
    char           server_name[256];
    int64_t        now_unix;
    bool           insecure_skip_verify;
    uint8_t**      root_ders;
    size_t*        root_lens;
    SummaX509Cert* roots;
    size_t         root_count;

    /* Server config copies */
    uint8_t** cert_ders;
    size_t*   cert_lens;
    size_t    cert_count;
    uint8_t   ed25519_seed[32];
    bool      has_seed;

    /* ALPN configuration & negotiated state */
    char   alpn_list[SUMMA_TLS13_MAX_ALPN_PROTOCOLS][128];
    size_t alpn_count;
    char   negotiated_alpn[128];
    char   peer_sni[256];

    /* Record & handshake staging buffers */
    uint8_t hs_buf[65536];
    size_t  hs_len;
    uint8_t app_buf[SUMMA_TLS13_MAX_PLAINTEXT];
    size_t  app_pos;
    size_t  app_len;
    uint8_t io_pkt[5u + SUMMA_TLS13_MAX_CIPHERTEXT];
};

/* ── Byte & Buffer Helpers ────────────────────────────────────────────────── */

static uint16_t summa_tls13__get_u16(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8u) | p[1]);
}

static uint32_t summa_tls13__get_u24(const uint8_t* p) {
    return ((uint32_t)p[0] << 16u) | ((uint32_t)p[1] << 8u) | (uint32_t)p[2];
}

static void summa_tls13__put_u16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8u);
    p[1] = (uint8_t)(v & 0xFFu);
}

static void summa_tls13__put_u24(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)((v >> 16u) & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
    p[2] = (uint8_t)(v & 0xFFu);
}

static bool summa_tls13__buf_reserve(SummaTls13Buf* b, size_t extra) {
    if (extra > SIZE_MAX - b->len) {
        return false;
    }
    size_t needed = b->len + extra;
    if (needed <= b->cap) {
        return true;
    }
    size_t new_cap = b->cap == 0u ? 256u : b->cap;
    while (new_cap < needed) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = needed;
            break;
        }
        new_cap *= 2u;
    }
    uint8_t* next = (uint8_t*)realloc(b->data, new_cap);
    if (!next) {
        return false;
    }
    b->data = next;
    b->cap  = new_cap;
    return true;
}

static bool summa_tls13__buf_append(SummaTls13Buf* b, const void* src, size_t n) {
    if (n == 0u) {
        return true;
    }
    if (!summa_tls13__buf_reserve(b, n)) {
        return false;
    }
    memcpy(b->data + b->len, src, n);
    b->len += n;
    return true;
}

static bool summa_tls13__buf_u8(SummaTls13Buf* b, uint8_t v) {
    return summa_tls13__buf_append(b, &v, 1u);
}

static bool summa_tls13__buf_u16(SummaTls13Buf* b, uint16_t v) {
    uint8_t raw[2];
    summa_tls13__put_u16(raw, v);
    return summa_tls13__buf_append(b, raw, 2u);
}

static void summa_tls13__buf_free(SummaTls13Buf* b) {
    if (b->data) {
        summa_crypto_wipe(b->data, b->cap);
        free(b->data);
    }
    *b = (SummaTls13Buf){0};
}

/* ── RFC 8446 §7.1 Key Schedule Implementation ────────────────────────────── */

bool summa_tls13_hkdf_expand_label(const uint8_t  secret[32],
                                   const char*    label,
                                   const uint8_t* context,
                                   size_t         context_len,
                                   uint8_t*       out,
                                   size_t         out_len) {
    if (!secret || !label || !out || out_len > 0xFFFFu || (!context && context_len > 0u) || context_len > 255u) {
        return false;
    }
    size_t llen = strlen(label);
    if (6u + llen > 255u) {
        return false;
    }

    uint8_t info[520];
    size_t  pos = 0u;
    summa_tls13__put_u16(info + pos, (uint16_t)out_len);
    pos += 2u;
    info[pos++] = (uint8_t)(6u + llen);
    memcpy(info + pos, "tls13 ", 6u);
    pos += 6u;
    memcpy(info + pos, label, llen);
    pos += llen;
    info[pos++] = (uint8_t)context_len;
    if (context_len > 0u) {
        memcpy(info + pos, context, context_len);
        pos += context_len;
    }

    bool ok = summa_hkdf_sha256_expand(secret, 32u, info, pos, out, out_len);
    summa_crypto_wipe(info, sizeof(info));
    return ok;
}

bool summa_tls13_derive_secret(const uint8_t secret[32],
                               const char*   label,
                               const uint8_t transcript_hash[32],
                               uint8_t       out[32]) {
    if (!transcript_hash) {
        return false;
    }
    return summa_tls13_hkdf_expand_label(secret, label, transcript_hash, 32u, out, 32u);
}

bool summa_tls13_derive_traffic_keys(const uint8_t traffic_secret[32], uint8_t out_key[32], uint8_t out_iv[12]) {
    if (!traffic_secret || !out_key || !out_iv) {
        return false;
    }
    return summa_tls13_hkdf_expand_label(traffic_secret, "key", nullptr, 0u, out_key, 32u) &&
           summa_tls13_hkdf_expand_label(traffic_secret, "iv", nullptr, 0u, out_iv, 12u);
}

bool summa_tls13_compute_finished(const uint8_t traffic_secret[32],
                                  const uint8_t transcript_hash[32],
                                  uint8_t       out_verify_data[32]) {
    if (!traffic_secret || !transcript_hash || !out_verify_data) {
        return false;
    }
    uint8_t fin_key[32];
    if (!summa_tls13_hkdf_expand_label(traffic_secret, "finished", nullptr, 0u, fin_key, sizeof(fin_key))) {
        return false;
    }
    summa_hmac_sha256(fin_key, sizeof(fin_key), transcript_hash, 32u, out_verify_data);
    summa_crypto_wipe(fin_key, sizeof(fin_key));
    return true;
}

static bool summa_tls13__install_key_state(SummaTls13KeyState* ks, const uint8_t secret[32]) {
    memcpy(ks->secret, secret, 32u);
    if (!summa_tls13_derive_traffic_keys(ks->secret, ks->key, ks->iv)) {
        return false;
    }
    ks->seq    = 0u;
    ks->active = true;
    return true;
}

static bool summa_tls13__rotate_key_state(SummaTls13KeyState* ks) {
    uint8_t next_secret[32];
    if (!ks->active ||
        !summa_tls13_hkdf_expand_label(ks->secret, "traffic upd", nullptr, 0u, next_secret, sizeof(next_secret))) {
        return false;
    }
    bool ok = summa_tls13__install_key_state(ks, next_secret);
    summa_crypto_wipe(next_secret, sizeof(next_secret));
    return ok;
}

static void summa_tls13__build_nonce(const SummaTls13KeyState* ks, uint8_t nonce[12]) {
    memcpy(nonce, ks->iv, 12u);
    uint64_t s = ks->seq;
    for (int i = 0; i < 8; ++i) {
        nonce[11 - i] ^= (uint8_t)(s & 0xFFu);
        s >>= 8u;
    }
}

static void summa_tls13__transcript_hash(const SummaTls13Conn* conn, uint8_t out_hash[32]) {
    SummaSha256Ctx snap = conn->transcript;
    summa_sha256_final(&snap, out_hash);
}

static void summa_tls13__transcript_update_hs(SummaTls13Conn* conn, const uint8_t* msg, size_t msg_len) {
    summa_sha256_update(&conn->transcript, msg, msg_len);
}

/* ── Status & Config Lifecycle ────────────────────────────────────────────── */

const char* summa_tls13_status_str(SummaTls13Status status) {
    switch (status) {
    case SUMMA_TLS13_OK:
        return "ok";
    case SUMMA_TLS13_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_TLS13_ERR_IO:
        return "transport I/O error";
    case SUMMA_TLS13_ERR_EOF:
        return "unexpected EOF";
    case SUMMA_TLS13_ERR_PROTOCOL:
        return "TLS 1.3 protocol violation";
    case SUMMA_TLS13_ERR_ALERT_RECEIVED:
        return "TLS alert received from peer";
    case SUMMA_TLS13_ERR_BAD_MAC:
        return "AEAD authentication failed";
    case SUMMA_TLS13_ERR_CERT_VERIFY:
        return "X.509 certificate chain or hostname verification failed";
    case SUMMA_TLS13_ERR_BAD_SIGNATURE:
        return "CertificateVerify signature verification failed";
    case SUMMA_TLS13_ERR_BAD_FINISHED:
        return "Finished verify_data mismatch";
    case SUMMA_TLS13_ERR_UNSUPPORTED:
        return "unsupported TLS version, cipher, group, or extension";
    case SUMMA_TLS13_ERR_RECORD_OVERFLOW:
        return "TLS record exceeded RFC 8446 size limit";
    case SUMMA_TLS13_ERR_STATE:
        return "invalid connection state for operation";
    case SUMMA_TLS13_ERR_OOM:
        return "out of memory";
    }
    return "unknown TLS 1.3 status";
}

SummaTls13Conn* summa_tls13_client_create(const SummaTls13ClientConfig* cfg) {
    if (!cfg || !cfg->io_read || !cfg->io_write) {
        return nullptr;
    }
    if (!cfg->insecure_skip_verify && (!cfg->trust_roots || cfg->trust_root_count == 0u)) {
        return nullptr;
    }
    if (cfg->alpn_count > SUMMA_TLS13_MAX_ALPN_PROTOCOLS) {
        return nullptr;
    }

    SummaTls13Conn* conn = (SummaTls13Conn*)calloc(1u, sizeof(SummaTls13Conn));
    if (!conn) {
        return nullptr;
    }
    conn->is_server            = false;
    conn->io_read              = cfg->io_read;
    conn->io_write             = cfg->io_write;
    conn->io_ctx               = cfg->io_ctx;
    conn->now_unix             = cfg->now_unix;
    conn->insecure_skip_verify = cfg->insecure_skip_verify;
    summa_sha256_init(&conn->transcript);

    if (cfg->server_name && cfg->server_name[0] != '\0') {
        size_t slen = strlen(cfg->server_name);
        if (slen >= sizeof(conn->server_name)) {
            summa_tls13_free(conn);
            return nullptr;
        }
        memcpy(conn->server_name, cfg->server_name, slen + 1u);
    }

    if (cfg->alpn_count > 0u && cfg->alpn_protocols) {
        for (size_t i = 0u; i < cfg->alpn_count; ++i) {
            const char* p = cfg->alpn_protocols[i];
            if (!p || p[0] == '\0' || strlen(p) >= sizeof(conn->alpn_list[0])) {
                summa_tls13_free(conn);
                return nullptr;
            }
            memcpy(conn->alpn_list[conn->alpn_count++], p, strlen(p) + 1u);
        }
    }

    if (cfg->trust_root_count > 0u && cfg->trust_roots) {
        conn->root_ders = (uint8_t**)calloc(cfg->trust_root_count, sizeof(uint8_t*));
        conn->root_lens = (size_t*)calloc(cfg->trust_root_count, sizeof(size_t));
        conn->roots     = (SummaX509Cert*)calloc(cfg->trust_root_count, sizeof(SummaX509Cert));
        if (!conn->root_ders || !conn->root_lens || !conn->roots) {
            summa_tls13_free(conn);
            return nullptr;
        }
        conn->root_count = cfg->trust_root_count;
        for (size_t i = 0u; i < cfg->trust_root_count; ++i) {
            const SummaX509Cert* src = &cfg->trust_roots[i];
            if (!src->der_raw || src->der_len == 0u) {
                summa_tls13_free(conn);
                return nullptr;
            }
            conn->root_ders[i] = (uint8_t*)malloc(src->der_len);
            if (!conn->root_ders[i]) {
                summa_tls13_free(conn);
                return nullptr;
            }
            memcpy(conn->root_ders[i], src->der_raw, src->der_len);
            conn->root_lens[i] = src->der_len;
            if (summa_x509_parse_der(conn->root_ders[i], conn->root_lens[i], &conn->roots[i]) != SUMMA_X509_OK) {
                summa_tls13_free(conn);
                return nullptr;
            }
        }
    }

    return conn;
}

SummaTls13Conn* summa_tls13_server_create(const SummaTls13ServerConfig* cfg) {
    if (!cfg || !cfg->io_read || !cfg->io_write || !cfg->cert_chain_der || !cfg->cert_chain_lens ||
        cfg->cert_chain_count == 0u || cfg->cert_chain_count > SUMMA_TLS13_MAX_CERT_CHAIN || !cfg->ed25519_seed ||
        cfg->alpn_count > SUMMA_TLS13_MAX_ALPN_PROTOCOLS) {
        return nullptr;
    }

    SummaTls13Conn* conn = (SummaTls13Conn*)calloc(1u, sizeof(SummaTls13Conn));
    if (!conn) {
        return nullptr;
    }
    conn->is_server = true;
    conn->io_read   = cfg->io_read;
    conn->io_write  = cfg->io_write;
    conn->io_ctx    = cfg->io_ctx;
    conn->has_seed  = true;
    memcpy(conn->ed25519_seed, cfg->ed25519_seed, 32u);
    summa_sha256_init(&conn->transcript);

    conn->cert_ders = (uint8_t**)calloc(cfg->cert_chain_count, sizeof(uint8_t*));
    conn->cert_lens = (size_t*)calloc(cfg->cert_chain_count, sizeof(size_t));
    if (!conn->cert_ders || !conn->cert_lens) {
        summa_tls13_free(conn);
        return nullptr;
    }
    conn->cert_count = cfg->cert_chain_count;
    for (size_t i = 0u; i < cfg->cert_chain_count; ++i) {
        if (!cfg->cert_chain_der[i] || cfg->cert_chain_lens[i] == 0u) {
            summa_tls13_free(conn);
            return nullptr;
        }
        conn->cert_ders[i] = (uint8_t*)malloc(cfg->cert_chain_lens[i]);
        if (!conn->cert_ders[i]) {
            summa_tls13_free(conn);
            return nullptr;
        }
        memcpy(conn->cert_ders[i], cfg->cert_chain_der[i], cfg->cert_chain_lens[i]);
        conn->cert_lens[i] = cfg->cert_chain_lens[i];
    }

    if (cfg->alpn_count > 0u && cfg->alpn_protocols) {
        for (size_t i = 0u; i < cfg->alpn_count; ++i) {
            const char* p = cfg->alpn_protocols[i];
            if (!p || p[0] == '\0' || strlen(p) >= sizeof(conn->alpn_list[0])) {
                summa_tls13_free(conn);
                return nullptr;
            }
            memcpy(conn->alpn_list[conn->alpn_count++], p, strlen(p) + 1u);
        }
    }

    return conn;
}

void summa_tls13_free(SummaTls13Conn* conn) {
    if (!conn) {
        return;
    }
    if (conn->root_ders) {
        for (size_t i = 0u; i < conn->root_count; ++i) {
            free(conn->root_ders[i]);
        }
        free(conn->root_ders);
    }
    free(conn->root_lens);
    free(conn->roots);

    if (conn->cert_ders) {
        for (size_t i = 0u; i < conn->cert_count; ++i) {
            free(conn->cert_ders[i]);
        }
        free(conn->cert_ders);
    }
    free(conn->cert_lens);

    summa_crypto_wipe(conn, sizeof(*conn));
    free(conn);
}

/* ── Record I/O Helpers ───────────────────────────────────────────────────── */

static SummaTls13Status summa_tls13__io_read_exact(SummaTls13Conn* conn, uint8_t* dst, size_t need) {
    size_t got = 0u;
    while (got < need) {
        ptrdiff_t r = conn->io_read(conn->io_ctx, dst + got, need - got);
        if (r < 0) {
            return SUMMA_TLS13_ERR_IO;
        }
        if (r == 0) {
            return SUMMA_TLS13_ERR_EOF;
        }
        got += (size_t)r;
    }
    return SUMMA_TLS13_OK;
}

static SummaTls13Status summa_tls13__io_write_all(SummaTls13Conn* conn, const uint8_t* src, size_t len) {
    size_t sent = 0u;
    while (sent < len) {
        ptrdiff_t w = conn->io_write(conn->io_ctx, src + sent, len - sent);
        if (w <= 0) {
            return SUMMA_TLS13_ERR_IO;
        }
        sent += (size_t)w;
    }
    return SUMMA_TLS13_OK;
}

static SummaTls13Status
summa_tls13__send_record(SummaTls13Conn* conn, uint8_t content_type, const uint8_t* payload, size_t len) {
    if (len > SUMMA_TLS13_MAX_PLAINTEXT) {
        return SUMMA_TLS13_ERR_RECORD_OVERFLOW;
    }
    if (!conn->tx.active) {
        conn->io_pkt[0] = content_type;
        conn->io_pkt[1] = 0x03u;
        conn->io_pkt[2] = 0x03u;
        summa_tls13__put_u16(conn->io_pkt + 3u, (uint16_t)len);
        if (len > 0u) {
            memcpy(conn->io_pkt + 5u, payload, len);
        }
        return summa_tls13__io_write_all(conn, conn->io_pkt, 5u + len);
    }

    if (conn->tx.seq == UINT64_MAX) {
        return SUMMA_TLS13_ERR_STATE;
    }
    size_t inner_len = len + 1u;
    size_t ct_len    = inner_len + 16u;
    if (ct_len > SUMMA_TLS13_MAX_CIPHERTEXT) {
        return SUMMA_TLS13_ERR_RECORD_OVERFLOW;
    }

    uint8_t pt[SUMMA_TLS13_MAX_PLAINTEXT + 1u];
    if (len > 0u) {
        memcpy(pt, payload, len);
    }
    pt[len] = content_type;

    conn->io_pkt[0] = SUMMA_TLS13__CT_APPDATA;
    conn->io_pkt[1] = 0x03u;
    conn->io_pkt[2] = 0x03u;
    summa_tls13__put_u16(conn->io_pkt + 3u, (uint16_t)ct_len);

    uint8_t nonce[12];
    summa_tls13__build_nonce(&conn->tx, nonce);
    uint8_t tag[16];
    bool    enc_ok =
        summa_chacha20_poly1305_encrypt(conn->tx.key, nonce, conn->io_pkt, 5u, pt, inner_len, conn->io_pkt + 5u, tag);
    summa_crypto_wipe(pt, len + 1u);
    summa_crypto_wipe(nonce, sizeof(nonce));
    if (!enc_ok) {
        summa_crypto_wipe(tag, sizeof(tag));
        return SUMMA_TLS13_ERR_STATE;
    }
    memcpy(conn->io_pkt + 5u + inner_len, tag, 16u);
    summa_crypto_wipe(tag, sizeof(tag));
    conn->tx.seq++;

    return summa_tls13__io_write_all(conn, conn->io_pkt, 5u + ct_len);
}

static SummaTls13Status summa_tls13__send_handshake_msg(
    SummaTls13Conn* conn, uint8_t hs_type, const uint8_t* body, size_t body_len, bool update_transcript) {
    SummaTls13Buf msg = {0};
    uint8_t       hdr[4];
    hdr[0] = hs_type;
    summa_tls13__put_u24(hdr + 1u, (uint32_t)body_len);
    if (!summa_tls13__buf_append(&msg, hdr, 4u) || !summa_tls13__buf_append(&msg, body, body_len)) {
        summa_tls13__buf_free(&msg);
        return SUMMA_TLS13_ERR_OOM;
    }

    if (update_transcript) {
        summa_tls13__transcript_update_hs(conn, msg.data, msg.len);
    }

    size_t           off = 0u;
    SummaTls13Status st  = SUMMA_TLS13_OK;
    while (off < msg.len) {
        size_t chunk = (msg.len - off > SUMMA_TLS13_MAX_PLAINTEXT) ? SUMMA_TLS13_MAX_PLAINTEXT : (msg.len - off);
        st           = summa_tls13__send_record(conn, SUMMA_TLS13__CT_HANDSHAKE, msg.data + off, chunk);
        if (st != SUMMA_TLS13_OK) {
            break;
        }
        off += chunk;
    }
    summa_tls13__buf_free(&msg);
    return st;
}

static SummaTls13Status
summa_tls13__recv_record(SummaTls13Conn* conn, uint8_t* out_type, uint8_t* out_buf, size_t* out_len) {
    for (;;) {
        uint8_t          hdr[5];
        SummaTls13Status st = summa_tls13__io_read_exact(conn, hdr, 5u);
        if (st != SUMMA_TLS13_OK) {
            return st;
        }
        uint8_t  outer_ct  = hdr[0];
        uint16_t outer_ver = summa_tls13__get_u16(hdr + 1u);
        uint16_t rlen      = summa_tls13__get_u16(hdr + 3u);

        if (!conn->rx.active) {
            if (rlen > SUMMA_TLS13_MAX_PLAINTEXT) {
                return SUMMA_TLS13_ERR_RECORD_OVERFLOW;
            }
            if (rlen > 0u) {
                st = summa_tls13__io_read_exact(conn, out_buf, rlen);
                if (st != SUMMA_TLS13_OK) {
                    return st;
                }
            }
            if (outer_ct == SUMMA_TLS13__CT_CCS) {
                if (rlen != 1u || out_buf[0] != 0x01u) {
                    return SUMMA_TLS13_ERR_PROTOCOL;
                }
                continue;
            }
            if (outer_ct == SUMMA_TLS13__CT_ALERT) {
                if (rlen != 2u) {
                    return SUMMA_TLS13_ERR_PROTOCOL;
                }
                conn->last_alert = out_buf[1];
                return out_buf[1] == SUMMA_TLS13__ALERT_CLOSE_NOTIFY ? SUMMA_TLS13_ERR_EOF
                                                                     : SUMMA_TLS13_ERR_ALERT_RECEIVED;
            }
            if (outer_ver != 0x0301u && outer_ver != 0x0303u) {
                return SUMMA_TLS13_ERR_PROTOCOL;
            }
            *out_type = outer_ct;
            *out_len  = rlen;
            return SUMMA_TLS13_OK;
        }

        if (rlen > SUMMA_TLS13_MAX_CIPHERTEXT) {
            return SUMMA_TLS13_ERR_RECORD_OVERFLOW;
        }
        if (outer_ct == SUMMA_TLS13__CT_CCS && !conn->established) {
            if (rlen != 1u) {
                return SUMMA_TLS13_ERR_PROTOCOL;
            }
            uint8_t ccs = 0u;
            st          = summa_tls13__io_read_exact(conn, &ccs, 1u);
            if (st != SUMMA_TLS13_OK) {
                return st;
            }
            if (ccs != 0x01u) {
                return SUMMA_TLS13_ERR_PROTOCOL;
            }
            continue;
        }
        if (outer_ct != SUMMA_TLS13__CT_APPDATA || outer_ver != 0x0303u || rlen < 17u) {
            return SUMMA_TLS13_ERR_PROTOCOL;
        }
        if (conn->rx.seq == UINT64_MAX) {
            return SUMMA_TLS13_ERR_STATE;
        }

        st = summa_tls13__io_read_exact(conn, conn->io_pkt + 5u, rlen);
        if (st != SUMMA_TLS13_OK) {
            return st;
        }

        size_t  pt_len = (size_t)rlen - 16u;
        uint8_t pt[SUMMA_TLS13_MAX_CIPHERTEXT];
        uint8_t nonce[12];
        summa_tls13__build_nonce(&conn->rx, nonce);
        bool dec_ok = summa_chacha20_poly1305_decrypt(
            conn->rx.key, nonce, hdr, 5u, conn->io_pkt + 5u, pt_len, conn->io_pkt + 5u + pt_len, pt);
        summa_crypto_wipe(nonce, sizeof(nonce));
        if (!dec_ok) {
            summa_crypto_wipe(pt, pt_len);
            return SUMMA_TLS13_ERR_BAD_MAC;
        }
        conn->rx.seq++;

        /* Strip RFC 8446 §5.2 inner plaintext trailing zero padding */
        size_t end = pt_len;
        while (end > 0u && pt[end - 1u] == 0u) {
            --end;
        }
        if (end == 0u) {
            summa_crypto_wipe(pt, pt_len);
            return SUMMA_TLS13_ERR_PROTOCOL;
        }
        uint8_t inner_ct = pt[end - 1u];
        size_t  msg_len  = end - 1u;
        if (msg_len > SUMMA_TLS13_MAX_PLAINTEXT) {
            summa_crypto_wipe(pt, pt_len);
            return SUMMA_TLS13_ERR_RECORD_OVERFLOW;
        }
        if (msg_len > 0u) {
            memcpy(out_buf, pt, msg_len);
        }
        summa_crypto_wipe(pt, pt_len);

        if (inner_ct == SUMMA_TLS13__CT_ALERT) {
            if (msg_len != 2u) {
                return SUMMA_TLS13_ERR_PROTOCOL;
            }
            conn->last_alert = out_buf[1];
            if (out_buf[1] == SUMMA_TLS13__ALERT_CLOSE_NOTIFY) {
                conn->rx_eof = true;
                *out_type    = SUMMA_TLS13__CT_ALERT;
                *out_len     = 2u;
                return SUMMA_TLS13_OK;
            }
            return SUMMA_TLS13_ERR_ALERT_RECEIVED;
        }

        *out_type = inner_ct;
        *out_len  = msg_len;
        return SUMMA_TLS13_OK;
    }
}

static SummaTls13Status
summa_tls13__read_handshake_msg(SummaTls13Conn* conn, uint8_t* out_type, uint8_t** out_msg, size_t* out_total_len) {
    for (;;) {
        if (conn->hs_len >= 4u) {
            uint32_t body_len = summa_tls13__get_u24(conn->hs_buf + 1u);
            size_t   total    = 4u + (size_t)body_len;
            if (total > sizeof(conn->hs_buf)) {
                return SUMMA_TLS13_ERR_RECORD_OVERFLOW;
            }
            if (conn->hs_len >= total) {
                uint8_t* msg = (uint8_t*)malloc(total);
                if (!msg) {
                    return SUMMA_TLS13_ERR_OOM;
                }
                memcpy(msg, conn->hs_buf, total);
                size_t rem = conn->hs_len - total;
                if (rem > 0u) {
                    memmove(conn->hs_buf, conn->hs_buf + total, rem);
                }
                conn->hs_len   = rem;
                *out_type      = msg[0];
                *out_msg       = msg;
                *out_total_len = total;
                return SUMMA_TLS13_OK;
            }
        }

        uint8_t          rec[SUMMA_TLS13_MAX_PLAINTEXT];
        uint8_t          rtype = 0u;
        size_t           rlen  = 0u;
        SummaTls13Status st    = summa_tls13__recv_record(conn, &rtype, rec, &rlen);
        if (st != SUMMA_TLS13_OK) {
            return st;
        }
        if (rtype == SUMMA_TLS13__CT_ALERT) {
            return SUMMA_TLS13_ERR_EOF;
        }
        if (rtype != SUMMA_TLS13__CT_HANDSHAKE || rlen == 0u) {
            return SUMMA_TLS13_ERR_PROTOCOL;
        }
        if (conn->hs_len + rlen > sizeof(conn->hs_buf)) {
            return SUMMA_TLS13_ERR_RECORD_OVERFLOW;
        }
        memcpy(conn->hs_buf + conn->hs_len, rec, rlen);
        conn->hs_len += rlen;
    }
}

/* ── Server Handshake Implementation ──────────────────────────────────────── */

static SummaTls13Status summa_tls13__server_handshake(SummaTls13Conn* conn) {
    uint8_t  hs_type = 0u;
    uint8_t* msg     = nullptr;
    size_t   msg_len = 0u;

    SummaTls13Status st = summa_tls13__read_handshake_msg(conn, &hs_type, &msg, &msg_len);
    if (st != SUMMA_TLS13_OK) {
        return st;
    }
    if (hs_type != SUMMA_TLS13__HS_CLIENT_HELLO || msg_len < 4u + 38u) {
        free(msg);
        return SUMMA_TLS13_ERR_PROTOCOL;
    }

    summa_tls13__transcript_update_hs(conn, msg, msg_len);

    const uint8_t* p   = msg + 4u;
    size_t         rem = msg_len - 4u;
    if (rem < 35u || summa_tls13__get_u16(p) != 0x0303u) {
        free(msg);
        return SUMMA_TLS13_ERR_PROTOCOL;
    }
    p += 34u; /* version + random */
    rem -= 34u;

    uint8_t sid_len = *p++;
    --rem;
    if (sid_len > 32u || sid_len > rem) {
        free(msg);
        return SUMMA_TLS13_ERR_PROTOCOL;
    }
    uint8_t echo_sid[32] = {0};
    if (sid_len > 0u) {
        memcpy(echo_sid, p, sid_len);
    }
    p += sid_len;
    rem -= sid_len;

    if (rem < 2u) {
        free(msg);
        return SUMMA_TLS13_ERR_PROTOCOL;
    }
    uint16_t cs_len = summa_tls13__get_u16(p);
    p += 2u;
    rem -= 2u;
    if (cs_len == 0u || (cs_len % 2u) != 0u || cs_len > rem) {
        free(msg);
        return SUMMA_TLS13_ERR_PROTOCOL;
    }
    bool has_chacha = false;
    for (size_t i = 0u; i < cs_len; i += 2u) {
        if (summa_tls13__get_u16(p + i) == SUMMA_TLS13_CIPHER_CHACHA20_POLY1305_SHA256) {
            has_chacha = true;
        }
    }
    p += cs_len;
    rem -= cs_len;

    if (rem < 1u) {
        free(msg);
        return SUMMA_TLS13_ERR_PROTOCOL;
    }
    uint8_t comp_len = *p++;
    --rem;
    if (comp_len == 0u || comp_len > rem) {
        free(msg);
        return SUMMA_TLS13_ERR_PROTOCOL;
    }
    p += comp_len;
    rem -= comp_len;

    if (!has_chacha) {
        free(msg);
        return SUMMA_TLS13_ERR_UNSUPPORTED;
    }
    if (rem < 2u) {
        free(msg);
        return SUMMA_TLS13_ERR_PROTOCOL;
    }
    uint16_t ext_total = summa_tls13__get_u16(p);
    p += 2u;
    rem -= 2u;
    if (ext_total != rem) {
        free(msg);
        return SUMMA_TLS13_ERR_PROTOCOL;
    }

    bool    has_tls13     = false;
    bool    has_ed25519   = false;
    bool    has_x25519    = false;
    uint8_t client_ks[32] = {0};

    while (rem > 0u) {
        if (rem < 4u) {
            free(msg);
            return SUMMA_TLS13_ERR_PROTOCOL;
        }
        uint16_t etype = summa_tls13__get_u16(p);
        uint16_t elen  = summa_tls13__get_u16(p + 2u);
        p += 4u;
        rem -= 4u;
        if (elen > rem) {
            free(msg);
            return SUMMA_TLS13_ERR_PROTOCOL;
        }
        const uint8_t* ep = p;
        p += elen;
        rem -= elen;

        if (etype == SUMMA_TLS13__EXT_SUPPORTED_VERSIONS) {
            if (elen < 3u || ep[0] + 1u != elen || (ep[0] % 2u) != 0u) {
                free(msg);
                return SUMMA_TLS13_ERR_PROTOCOL;
            }
            for (size_t i = 1u; i < elen; i += 2u) {
                if (summa_tls13__get_u16(ep + i) == 0x0304u) {
                    has_tls13 = true;
                }
            }
        } else if (etype == SUMMA_TLS13__EXT_SIG_ALGS) {
            if (elen < 4u || summa_tls13__get_u16(ep) + 2u != elen) {
                free(msg);
                return SUMMA_TLS13_ERR_PROTOCOL;
            }
            for (size_t i = 2u; i < elen; i += 2u) {
                if (summa_tls13__get_u16(ep + i) == SUMMA_TLS13_SIG_ED25519) {
                    has_ed25519 = true;
                }
            }
        } else if (etype == SUMMA_TLS13__EXT_KEY_SHARE) {
            if (elen < 2u || summa_tls13__get_u16(ep) + 2u != elen) {
                free(msg);
                return SUMMA_TLS13_ERR_PROTOCOL;
            }
            size_t off = 2u;
            while (off + 4u <= elen) {
                uint16_t grp  = summa_tls13__get_u16(ep + off);
                uint16_t klen = summa_tls13__get_u16(ep + off + 2u);
                off += 4u;
                if (off + klen > elen) {
                    free(msg);
                    return SUMMA_TLS13_ERR_PROTOCOL;
                }
                if (grp == SUMMA_TLS13_GROUP_X25519 && klen == 32u) {
                    memcpy(client_ks, ep + off, 32u);
                    has_x25519 = true;
                }
                off += klen;
            }
        } else if (etype == SUMMA_TLS13__EXT_SERVER_NAME) {
            if (elen >= 5u && summa_tls13__get_u16(ep) + 2u == elen && ep[2] == 0u) {
                uint16_t nlen = summa_tls13__get_u16(ep + 3u);
                if (5u + nlen <= elen && nlen > 0u && nlen < sizeof(conn->peer_sni)) {
                    memcpy(conn->peer_sni, ep + 5u, nlen);
                    conn->peer_sni[nlen] = '\0';
                }
            }
        } else if (etype == SUMMA_TLS13__EXT_ALPN && conn->alpn_count > 0u) {
            if (elen >= 3u && summa_tls13__get_u16(ep) + 2u == elen) {
                bool matched = false;
                for (size_t s = 0u; s < conn->alpn_count && !matched; ++s) {
                    size_t slen = strlen(conn->alpn_list[s]);
                    size_t off  = 2u;
                    while (off < elen) {
                        uint8_t plen = ep[off++];
                        if (plen == 0u || off + plen > elen) {
                            break;
                        }
                        if (plen == slen && memcmp(ep + off, conn->alpn_list[s], slen) == 0) {
                            memcpy(conn->negotiated_alpn, conn->alpn_list[s], slen + 1u);
                            matched = true;
                            break;
                        }
                        off += plen;
                    }
                }
            }
        }
    }
    free(msg);

    if (!has_tls13 || !has_ed25519 || !has_x25519) {
        return SUMMA_TLS13_ERR_UNSUPPORTED;
    }

    /* Generate ServerHello with ephemeral X25519 key share */
    uint8_t srv_priv[32], srv_pub[32], srv_rand[32], shared[32];
    if (!summa_crypto_random_bytes(srv_priv, 32u) || !summa_crypto_random_bytes(srv_rand, 32u)) {
        return SUMMA_TLS13_ERR_OOM;
    }
    summa_x25519_public_key(srv_pub, srv_priv);
    if (!summa_x25519(shared, srv_priv, client_ks)) {
        summa_crypto_wipe(srv_priv, 32u);
        return SUMMA_TLS13_ERR_PROTOCOL;
    }
    summa_crypto_wipe(srv_priv, 32u);

    SummaTls13Buf sh = {0};
    bool ok = summa_tls13__buf_u16(&sh, 0x0303u) && summa_tls13__buf_append(&sh, srv_rand, 32u) &&
              summa_tls13__buf_u8(&sh, sid_len) && summa_tls13__buf_append(&sh, echo_sid, sid_len) &&
              summa_tls13__buf_u16(&sh, SUMMA_TLS13_CIPHER_CHACHA20_POLY1305_SHA256) &&
              summa_tls13__buf_u8(&sh, 0x00u) &&
              /* extensions_len = (4 + 2) + (4 + 36) = 46 */
              summa_tls13__buf_u16(&sh, 46u) && summa_tls13__buf_u16(&sh, SUMMA_TLS13__EXT_SUPPORTED_VERSIONS) &&
              summa_tls13__buf_u16(&sh, 2u) && summa_tls13__buf_u16(&sh, 0x0304u) &&
              summa_tls13__buf_u16(&sh, SUMMA_TLS13__EXT_KEY_SHARE) && summa_tls13__buf_u16(&sh, 36u) &&
              summa_tls13__buf_u16(&sh, SUMMA_TLS13_GROUP_X25519) && summa_tls13__buf_u16(&sh, 32u) &&
              summa_tls13__buf_append(&sh, srv_pub, 32u);
    if (!ok) {
        summa_tls13__buf_free(&sh);
        summa_crypto_wipe(shared, 32u);
        return SUMMA_TLS13_ERR_OOM;
    }

    st = summa_tls13__send_handshake_msg(conn, SUMMA_TLS13__HS_SERVER_HELLO, sh.data, sh.len, true);
    summa_tls13__buf_free(&sh);
    if (st != SUMMA_TLS13_OK) {
        summa_crypto_wipe(shared, 32u);
        return st;
    }

    /* Key schedule through handshake_secret */
    uint8_t zeros[32] = {0}, empty_hash[32], early[32], derived[32], hs_secret[32], ch_sh_hash[32];
    uint8_t c_hs[32], s_hs[32];
    summa_sha256(nullptr, 0u, empty_hash);
    summa_hkdf_sha256_extract(zeros, 32u, zeros, 32u, early);
    summa_tls13_derive_secret(early, "derived", empty_hash, derived);
    summa_hkdf_sha256_extract(derived, 32u, shared, 32u, hs_secret);
    summa_crypto_wipe(shared, 32u);
    summa_tls13__transcript_hash(conn, ch_sh_hash);
    summa_tls13_derive_secret(hs_secret, "c hs traffic", ch_sh_hash, c_hs);
    summa_tls13_derive_secret(hs_secret, "s hs traffic", ch_sh_hash, s_hs);
    summa_tls13__install_key_state(&conn->tx, s_hs);
    summa_tls13__install_key_state(&conn->rx, c_hs);

    /* EncryptedExtensions */
    SummaTls13Buf ee = {0};
    if (conn->negotiated_alpn[0] != '\0') {
        size_t alen = strlen(conn->negotiated_alpn);
        ok          = summa_tls13__buf_u16(&ee, (uint16_t)(4u + 2u + 1u + alen)) &&
                      summa_tls13__buf_u16(&ee, SUMMA_TLS13__EXT_ALPN) &&
                      summa_tls13__buf_u16(&ee, (uint16_t)(2u + 1u + alen)) &&
                      summa_tls13__buf_u16(&ee, (uint16_t)(1u + alen)) && summa_tls13__buf_u8(&ee, (uint8_t)alen) &&
                      summa_tls13__buf_append(&ee, conn->negotiated_alpn, alen);
    } else {
        ok = summa_tls13__buf_u16(&ee, 0u);
    }
    if (!ok) {
        summa_tls13__buf_free(&ee);
        summa_crypto_wipe(hs_secret, 32u);
        return SUMMA_TLS13_ERR_OOM;
    }
    st = summa_tls13__send_handshake_msg(conn, SUMMA_TLS13__HS_ENCRYPTED_EXTENSIONS, ee.data, ee.len, true);
    summa_tls13__buf_free(&ee);
    if (st != SUMMA_TLS13_OK) {
        summa_crypto_wipe(hs_secret, 32u);
        return st;
    }

    /* Certificate chain */
    SummaTls13Buf cert_msg   = {0};
    size_t        entries_sz = 0u;
    for (size_t i = 0u; i < conn->cert_count; ++i) {
        entries_sz += 3u + conn->cert_lens[i] + 2u;
    }
    uint8_t u24[3];
    summa_tls13__put_u24(u24, (uint32_t)entries_sz);
    ok = summa_tls13__buf_u8(&cert_msg, 0x00u) && summa_tls13__buf_append(&cert_msg, u24, 3u);
    for (size_t i = 0u; i < conn->cert_count && ok; ++i) {
        summa_tls13__put_u24(u24, (uint32_t)conn->cert_lens[i]);
        ok = summa_tls13__buf_append(&cert_msg, u24, 3u) &&
             summa_tls13__buf_append(&cert_msg, conn->cert_ders[i], conn->cert_lens[i]) &&
             summa_tls13__buf_u16(&cert_msg, 0u);
    }
    if (!ok) {
        summa_tls13__buf_free(&cert_msg);
        summa_crypto_wipe(hs_secret, 32u);
        return SUMMA_TLS13_ERR_OOM;
    }
    st = summa_tls13__send_handshake_msg(conn, SUMMA_TLS13__HS_CERTIFICATE, cert_msg.data, cert_msg.len, true);
    summa_tls13__buf_free(&cert_msg);
    if (st != SUMMA_TLS13_OK) {
        summa_crypto_wipe(hs_secret, 32u);
        return st;
    }

    /* CertificateVerify (Ed25519 over RFC 8446 §4.4.3 server context) */
    uint8_t cv_th[32], signed_ctx[130], sig[64];
    summa_tls13__transcript_hash(conn, cv_th);
    memset(signed_ctx, 0x20, 64u);
    memcpy(signed_ctx + 64u, "TLS 1.3, server CertificateVerify\0", 34u);
    memcpy(signed_ctx + 98u, cv_th, 32u);
    summa_ed25519_sign(sig, signed_ctx, sizeof(signed_ctx), conn->ed25519_seed);
    summa_crypto_wipe(signed_ctx, sizeof(signed_ctx));

    uint8_t cv_body[4u + 64u];
    summa_tls13__put_u16(cv_body, SUMMA_TLS13_SIG_ED25519);
    summa_tls13__put_u16(cv_body + 2u, 64u);
    memcpy(cv_body + 4u, sig, 64u);
    st = summa_tls13__send_handshake_msg(conn, SUMMA_TLS13__HS_CERTIFICATE_VERIFY, cv_body, sizeof(cv_body), true);
    if (st != SUMMA_TLS13_OK) {
        summa_crypto_wipe(hs_secret, 32u);
        return st;
    }

    /* Server Finished */
    uint8_t sf_th[32], sf_verify[32];
    summa_tls13__transcript_hash(conn, sf_th);
    summa_tls13_compute_finished(s_hs, sf_th, sf_verify);
    st = summa_tls13__send_handshake_msg(conn, SUMMA_TLS13__HS_FINISHED, sf_verify, 32u, true);
    if (st != SUMMA_TLS13_OK) {
        summa_crypto_wipe(hs_secret, 32u);
        return st;
    }

    /* Derive application traffic keys from transcript CH..SF */
    uint8_t derived_hs[32], master[32], app_th[32];
    summa_tls13_derive_secret(hs_secret, "derived", empty_hash, derived_hs);
    summa_crypto_wipe(hs_secret, 32u);
    summa_hkdf_sha256_extract(derived_hs, 32u, zeros, 32u, master);
    summa_crypto_wipe(derived_hs, 32u);
    summa_tls13__transcript_hash(conn, app_th);
    summa_tls13_derive_secret(master, "c ap traffic", app_th, conn->client_app_secret);
    summa_tls13_derive_secret(master, "s ap traffic", app_th, conn->server_app_secret);
    summa_crypto_wipe(master, 32u);

    /* Server write switches immediately to server_app_secret */
    summa_tls13__install_key_state(&conn->tx, conn->server_app_secret);

    /* Receive & verify client Finished */
    uint8_t* cf_msg = nullptr;
    size_t   cf_len = 0u;
    st              = summa_tls13__read_handshake_msg(conn, &hs_type, &cf_msg, &cf_len);
    if (st != SUMMA_TLS13_OK) {
        return st;
    }
    if (hs_type != SUMMA_TLS13__HS_FINISHED || cf_len != 36u) {
        free(cf_msg);
        return SUMMA_TLS13_ERR_PROTOCOL;
    }
    uint8_t expected_cf[32];
    summa_tls13_compute_finished(c_hs, app_th, expected_cf);
    bool cf_ok = summa_crypto_ct_eq(cf_msg + 4u, expected_cf, 32u);
    free(cf_msg);
    summa_crypto_wipe(c_hs, 32u);
    summa_crypto_wipe(s_hs, 32u);
    if (!cf_ok) {
        return SUMMA_TLS13_ERR_BAD_FINISHED;
    }

    /* Server read switches to client_app_secret */
    summa_tls13__install_key_state(&conn->rx, conn->client_app_secret);
    conn->established = true;
    return SUMMA_TLS13_OK;
}

/* ── Client Handshake Implementation ──────────────────────────────────────── */

static SummaTls13Status summa_tls13__client_handshake(SummaTls13Conn* conn) {
    uint8_t cli_priv[32], cli_pub[32], cli_rand[32], cli_sid[32];
    if (!summa_crypto_random_bytes(cli_priv, 32u) || !summa_crypto_random_bytes(cli_rand, 32u) ||
        !summa_crypto_random_bytes(cli_sid, 32u)) {
        return SUMMA_TLS13_ERR_OOM;
    }
    summa_x25519_public_key(cli_pub, cli_priv);

    /* Build extensions sub-buffer */
    SummaTls13Buf exts = {0};
    bool          ok   = true;
    if (conn->server_name[0] != '\0') {
        size_t slen = strlen(conn->server_name);
        ok = ok && summa_tls13__buf_u16(&exts, SUMMA_TLS13__EXT_SERVER_NAME) &&
             summa_tls13__buf_u16(&exts, (uint16_t)(5u + slen)) &&
             summa_tls13__buf_u16(&exts, (uint16_t)(3u + slen)) && summa_tls13__buf_u8(&exts, 0x00u) &&
             summa_tls13__buf_u16(&exts, (uint16_t)slen) && summa_tls13__buf_append(&exts, conn->server_name, slen);
    }
    ok = ok && summa_tls13__buf_u16(&exts, SUMMA_TLS13__EXT_SUPPORTED_VERSIONS) && summa_tls13__buf_u16(&exts, 3u) &&
         summa_tls13__buf_u8(&exts, 2u) && summa_tls13__buf_u16(&exts, 0x0304u) &&
         summa_tls13__buf_u16(&exts, SUMMA_TLS13__EXT_SUPPORTED_GROUPS) && summa_tls13__buf_u16(&exts, 4u) &&
         summa_tls13__buf_u16(&exts, 2u) && summa_tls13__buf_u16(&exts, SUMMA_TLS13_GROUP_X25519) &&
         summa_tls13__buf_u16(&exts, SUMMA_TLS13__EXT_SIG_ALGS) && summa_tls13__buf_u16(&exts, 4u) &&
         summa_tls13__buf_u16(&exts, 2u) && summa_tls13__buf_u16(&exts, SUMMA_TLS13_SIG_ED25519) &&
         summa_tls13__buf_u16(&exts, SUMMA_TLS13__EXT_KEY_SHARE) && summa_tls13__buf_u16(&exts, 38u) &&
         summa_tls13__buf_u16(&exts, 36u) && summa_tls13__buf_u16(&exts, SUMMA_TLS13_GROUP_X25519) &&
         summa_tls13__buf_u16(&exts, 32u) && summa_tls13__buf_append(&exts, cli_pub, 32u);

    if (ok && conn->alpn_count > 0u) {
        size_t plist_sz = 0u;
        for (size_t i = 0u; i < conn->alpn_count; ++i) {
            plist_sz += 1u + strlen(conn->alpn_list[i]);
        }
        ok = summa_tls13__buf_u16(&exts, SUMMA_TLS13__EXT_ALPN) &&
             summa_tls13__buf_u16(&exts, (uint16_t)(2u + plist_sz)) && summa_tls13__buf_u16(&exts, (uint16_t)plist_sz);
        for (size_t i = 0u; i < conn->alpn_count && ok; ++i) {
            size_t plen = strlen(conn->alpn_list[i]);
            ok = summa_tls13__buf_u8(&exts, (uint8_t)plen) && summa_tls13__buf_append(&exts, conn->alpn_list[i], plen);
        }
    }

    SummaTls13Buf ch = {0};
    ok = ok && summa_tls13__buf_u16(&ch, 0x0303u) && summa_tls13__buf_append(&ch, cli_rand, 32u) &&
         summa_tls13__buf_u8(&ch, 32u) && summa_tls13__buf_append(&ch, cli_sid, 32u) &&
         summa_tls13__buf_u16(&ch, 2u) && summa_tls13__buf_u16(&ch, SUMMA_TLS13_CIPHER_CHACHA20_POLY1305_SHA256) &&
         summa_tls13__buf_u8(&ch, 1u) && summa_tls13__buf_u8(&ch, 0x00u) &&
         summa_tls13__buf_u16(&ch, (uint16_t)exts.len) && summa_tls13__buf_append(&ch, exts.data, exts.len);
    summa_tls13__buf_free(&exts);

    if (!ok) {
        summa_tls13__buf_free(&ch);
        summa_crypto_wipe(cli_priv, 32u);
        return SUMMA_TLS13_ERR_OOM;
    }

    SummaTls13Status st = summa_tls13__send_handshake_msg(conn, SUMMA_TLS13__HS_CLIENT_HELLO, ch.data, ch.len, true);
    summa_tls13__buf_free(&ch);
    if (st != SUMMA_TLS13_OK) {
        summa_crypto_wipe(cli_priv, 32u);
        return st;
    }

    /* Receive ServerHello */
    uint8_t  hs_type = 0u;
    uint8_t* sh_msg  = nullptr;
    size_t   sh_len  = 0u;
    st               = summa_tls13__read_handshake_msg(conn, &hs_type, &sh_msg, &sh_len);
    if (st != SUMMA_TLS13_OK) {
        summa_crypto_wipe(cli_priv, 32u);
        return st;
    }
    if (hs_type != SUMMA_TLS13__HS_SERVER_HELLO || sh_len < 4u + 38u) {
        free(sh_msg);
        summa_crypto_wipe(cli_priv, 32u);
        return SUMMA_TLS13_ERR_PROTOCOL;
    }
    summa_tls13__transcript_update_hs(conn, sh_msg, sh_len);

    const uint8_t* p   = sh_msg + 4u;
    size_t         rem = sh_len - 4u;
    if (summa_tls13__get_u16(p) != 0x0303u) {
        free(sh_msg);
        summa_crypto_wipe(cli_priv, 32u);
        return SUMMA_TLS13_ERR_PROTOCOL;
    }
    if (memcmp(p + 2u, SUMMA_TLS13__HRR_RANDOM, 32u) == 0) {
        free(sh_msg);
        summa_crypto_wipe(cli_priv, 32u);
        return SUMMA_TLS13_ERR_UNSUPPORTED;
    }
    p += 34u;
    rem -= 34u;

    uint8_t echo_sid_len = *p++;
    --rem;
    if (echo_sid_len != 32u || echo_sid_len > rem || memcmp(p, cli_sid, 32u) != 0) {
        free(sh_msg);
        summa_crypto_wipe(cli_priv, 32u);
        return SUMMA_TLS13_ERR_PROTOCOL;
    }
    p += 32u;
    rem -= 32u;
    if (rem < 5u || summa_tls13__get_u16(p) != SUMMA_TLS13_CIPHER_CHACHA20_POLY1305_SHA256 || p[2] != 0x00u) {
        free(sh_msg);
        summa_crypto_wipe(cli_priv, 32u);
        return SUMMA_TLS13_ERR_UNSUPPORTED;
    }
    p += 3u;
    rem -= 3u;

    uint16_t ext_len = summa_tls13__get_u16(p);
    p += 2u;
    rem -= 2u;
    if (ext_len != rem) {
        free(sh_msg);
        summa_crypto_wipe(cli_priv, 32u);
        return SUMMA_TLS13_ERR_PROTOCOL;
    }

    bool    sh_ver_ok   = false;
    bool    sh_ks_ok    = false;
    uint8_t srv_pub[32] = {0};
    while (rem > 0u) {
        if (rem < 4u) {
            free(sh_msg);
            summa_crypto_wipe(cli_priv, 32u);
            return SUMMA_TLS13_ERR_PROTOCOL;
        }
        uint16_t etype = summa_tls13__get_u16(p);
        uint16_t elen  = summa_tls13__get_u16(p + 2u);
        p += 4u;
        rem -= 4u;
        if (elen > rem) {
            free(sh_msg);
            summa_crypto_wipe(cli_priv, 32u);
            return SUMMA_TLS13_ERR_PROTOCOL;
        }
        if (etype == SUMMA_TLS13__EXT_SUPPORTED_VERSIONS && elen == 2u && summa_tls13__get_u16(p) == 0x0304u) {
            sh_ver_ok = true;
        } else if (etype == SUMMA_TLS13__EXT_KEY_SHARE && elen == 36u &&
                   summa_tls13__get_u16(p) == SUMMA_TLS13_GROUP_X25519 && summa_tls13__get_u16(p + 2u) == 32u) {
            memcpy(srv_pub, p + 4u, 32u);
            sh_ks_ok = true;
        }
        p += elen;
        rem -= elen;
    }
    free(sh_msg);

    if (!sh_ver_ok || !sh_ks_ok) {
        summa_crypto_wipe(cli_priv, 32u);
        return SUMMA_TLS13_ERR_UNSUPPORTED;
    }

    uint8_t shared[32];
    if (!summa_x25519(shared, cli_priv, srv_pub)) {
        summa_crypto_wipe(cli_priv, 32u);
        return SUMMA_TLS13_ERR_PROTOCOL;
    }
    summa_crypto_wipe(cli_priv, 32u);

    uint8_t zeros[32] = {0}, empty_hash[32], early[32], derived[32], hs_secret[32], ch_sh_hash[32];
    uint8_t c_hs[32], s_hs[32];
    summa_sha256(nullptr, 0u, empty_hash);
    summa_hkdf_sha256_extract(zeros, 32u, zeros, 32u, early);
    summa_tls13_derive_secret(early, "derived", empty_hash, derived);
    summa_hkdf_sha256_extract(derived, 32u, shared, 32u, hs_secret);
    summa_crypto_wipe(shared, 32u);
    summa_tls13__transcript_hash(conn, ch_sh_hash);
    summa_tls13_derive_secret(hs_secret, "c hs traffic", ch_sh_hash, c_hs);
    summa_tls13_derive_secret(hs_secret, "s hs traffic", ch_sh_hash, s_hs);
    summa_tls13__install_key_state(&conn->tx, c_hs);
    summa_tls13__install_key_state(&conn->rx, s_hs);

    /* Receive EncryptedExtensions */
    uint8_t* ee_msg = nullptr;
    size_t   ee_len = 0u;
    st              = summa_tls13__read_handshake_msg(conn, &hs_type, &ee_msg, &ee_len);
    if (st != SUMMA_TLS13_OK) {
        summa_crypto_wipe(hs_secret, 32u);
        return st;
    }
    if (hs_type != SUMMA_TLS13__HS_ENCRYPTED_EXTENSIONS || ee_len < 6u) {
        free(ee_msg);
        summa_crypto_wipe(hs_secret, 32u);
        return SUMMA_TLS13_ERR_PROTOCOL;
    }
    summa_tls13__transcript_update_hs(conn, ee_msg, ee_len);
    {
        const uint8_t* ep   = ee_msg + 4u;
        size_t         erem = ee_len - 4u;
        uint16_t       el   = summa_tls13__get_u16(ep);
        ep += 2u;
        erem -= 2u;
        if (el != erem) {
            free(ee_msg);
            summa_crypto_wipe(hs_secret, 32u);
            return SUMMA_TLS13_ERR_PROTOCOL;
        }
        while (erem > 0u) {
            if (erem < 4u) {
                free(ee_msg);
                summa_crypto_wipe(hs_secret, 32u);
                return SUMMA_TLS13_ERR_PROTOCOL;
            }
            uint16_t et = summa_tls13__get_u16(ep);
            uint16_t ez = summa_tls13__get_u16(ep + 2u);
            ep += 4u;
            erem -= 4u;
            if (ez > erem) {
                free(ee_msg);
                summa_crypto_wipe(hs_secret, 32u);
                return SUMMA_TLS13_ERR_PROTOCOL;
            }
            if (et == SUMMA_TLS13__EXT_ALPN && ez >= 4u && summa_tls13__get_u16(ep) + 2u == ez) {
                uint8_t plen = ep[2];
                if (3u + plen == ez && plen < sizeof(conn->negotiated_alpn)) {
                    memcpy(conn->negotiated_alpn, ep + 3u, plen);
                    conn->negotiated_alpn[plen] = '\0';
                }
            }
            ep += ez;
            erem -= ez;
        }
    }
    free(ee_msg);

    /* Receive Certificate */
    uint8_t* cert_msg = nullptr;
    size_t   cert_len = 0u;
    st                = summa_tls13__read_handshake_msg(conn, &hs_type, &cert_msg, &cert_len);
    if (st != SUMMA_TLS13_OK) {
        summa_crypto_wipe(hs_secret, 32u);
        return st;
    }
    if (hs_type != SUMMA_TLS13__HS_CERTIFICATE || cert_len < 8u) {
        free(cert_msg);
        summa_crypto_wipe(hs_secret, 32u);
        return SUMMA_TLS13_ERR_PROTOCOL;
    }
    summa_tls13__transcript_update_hs(conn, cert_msg, cert_len);

    SummaX509Cert parsed_chain[SUMMA_TLS13_MAX_CERT_CHAIN];
    size_t        parsed_count = 0u;
    {
        const uint8_t* cp      = cert_msg + 4u;
        size_t         crem    = cert_len - 4u;
        uint8_t        ctx_len = *cp++;
        --crem;
        if (ctx_len > crem || crem < 3u) {
            free(cert_msg);
            summa_crypto_wipe(hs_secret, 32u);
            return SUMMA_TLS13_ERR_PROTOCOL;
        }
        cp += ctx_len;
        crem -= ctx_len;
        uint32_t list_len = summa_tls13__get_u24(cp);
        cp += 3u;
        crem -= 3u;
        if (list_len == 0u || list_len != crem) {
            free(cert_msg);
            summa_crypto_wipe(hs_secret, 32u);
            return SUMMA_TLS13_ERR_CERT_VERIFY;
        }
        while (crem > 0u) {
            if (crem < 3u || parsed_count >= SUMMA_TLS13_MAX_CERT_CHAIN) {
                free(cert_msg);
                summa_crypto_wipe(hs_secret, 32u);
                return SUMMA_TLS13_ERR_CERT_VERIFY;
            }
            uint32_t clen = summa_tls13__get_u24(cp);
            cp += 3u;
            crem -= 3u;
            if (clen == 0u || clen + 2u > crem) {
                free(cert_msg);
                summa_crypto_wipe(hs_secret, 32u);
                return SUMMA_TLS13_ERR_CERT_VERIFY;
            }
            if (summa_x509_parse_der(cp, clen, &parsed_chain[parsed_count]) != SUMMA_X509_OK) {
                free(cert_msg);
                summa_crypto_wipe(hs_secret, 32u);
                return SUMMA_TLS13_ERR_CERT_VERIFY;
            }
            ++parsed_count;
            cp += clen;
            crem -= clen;
            uint16_t extz = summa_tls13__get_u16(cp);
            cp += 2u;
            crem -= 2u;
            if (extz > crem) {
                free(cert_msg);
                summa_crypto_wipe(hs_secret, 32u);
                return SUMMA_TLS13_ERR_CERT_VERIFY;
            }
            cp += extz;
            crem -= extz;
        }
    }

    if (parsed_count == 0u || parsed_chain[0].pubkey_alg != SUMMA_X509_ALG_ED25519 ||
        parsed_chain[0].pubkey_raw.len != 32u) {
        free(cert_msg);
        summa_crypto_wipe(hs_secret, 32u);
        return SUMMA_TLS13_ERR_CERT_VERIFY;
    }

    uint8_t leaf_pub[32];
    memcpy(leaf_pub, parsed_chain[0].pubkey_raw.data, 32u);
    if (!conn->insecure_skip_verify) {
        const char*     host_check = conn->server_name[0] != '\0' ? conn->server_name : nullptr;
        SummaX509Status vst        = summa_x509_verify_chain(
            parsed_chain, parsed_count, conn->roots, conn->root_count, conn->now_unix, host_check);
        if (vst != SUMMA_X509_OK) {
            free(cert_msg);
            summa_crypto_wipe(hs_secret, 32u);
            return SUMMA_TLS13_ERR_CERT_VERIFY;
        }
    }
    free(cert_msg);

    /* Transcript hash right BEFORE CertificateVerify */
    uint8_t cv_th[32];
    summa_tls13__transcript_hash(conn, cv_th);

    /* Receive CertificateVerify */
    uint8_t* cv_msg = nullptr;
    size_t   cv_len = 0u;
    st              = summa_tls13__read_handshake_msg(conn, &hs_type, &cv_msg, &cv_len);
    if (st != SUMMA_TLS13_OK) {
        summa_crypto_wipe(hs_secret, 32u);
        return st;
    }
    if (hs_type != SUMMA_TLS13__HS_CERTIFICATE_VERIFY || cv_len != 4u + 4u + 64u ||
        summa_tls13__get_u16(cv_msg + 4u) != SUMMA_TLS13_SIG_ED25519 || summa_tls13__get_u16(cv_msg + 6u) != 64u) {
        free(cv_msg);
        summa_crypto_wipe(hs_secret, 32u);
        return SUMMA_TLS13_ERR_BAD_SIGNATURE;
    }
    uint8_t signed_ctx[130];
    memset(signed_ctx, 0x20, 64u);
    memcpy(signed_ctx + 64u, "TLS 1.3, server CertificateVerify\0", 34u);
    memcpy(signed_ctx + 98u, cv_th, 32u);
    bool sig_ok = summa_ed25519_verify(cv_msg + 8u, signed_ctx, sizeof(signed_ctx), leaf_pub);
    summa_crypto_wipe(signed_ctx, sizeof(signed_ctx));
    if (!sig_ok) {
        free(cv_msg);
        summa_crypto_wipe(hs_secret, 32u);
        return SUMMA_TLS13_ERR_BAD_SIGNATURE;
    }
    summa_tls13__transcript_update_hs(conn, cv_msg, cv_len);
    free(cv_msg);

    /* Receive & verify Server Finished */
    uint8_t sf_th[32];
    summa_tls13__transcript_hash(conn, sf_th);

    uint8_t* sf_msg = nullptr;
    size_t   sf_len = 0u;
    st              = summa_tls13__read_handshake_msg(conn, &hs_type, &sf_msg, &sf_len);
    if (st != SUMMA_TLS13_OK) {
        summa_crypto_wipe(hs_secret, 32u);
        return st;
    }
    if (hs_type != SUMMA_TLS13__HS_FINISHED || sf_len != 36u) {
        free(sf_msg);
        summa_crypto_wipe(hs_secret, 32u);
        return SUMMA_TLS13_ERR_PROTOCOL;
    }
    uint8_t expected_sf[32];
    summa_tls13_compute_finished(s_hs, sf_th, expected_sf);
    bool sf_ok = summa_crypto_ct_eq(sf_msg + 4u, expected_sf, 32u);
    if (!sf_ok) {
        free(sf_msg);
        summa_crypto_wipe(hs_secret, 32u);
        return SUMMA_TLS13_ERR_BAD_FINISHED;
    }
    summa_tls13__transcript_update_hs(conn, sf_msg, sf_len);
    free(sf_msg);

    /* Derive application secrets BEFORE sending client Finished */
    uint8_t derived_hs[32], master[32], app_th[32];
    summa_tls13_derive_secret(hs_secret, "derived", empty_hash, derived_hs);
    summa_crypto_wipe(hs_secret, 32u);
    summa_hkdf_sha256_extract(derived_hs, 32u, zeros, 32u, master);
    summa_crypto_wipe(derived_hs, 32u);
    summa_tls13__transcript_hash(conn, app_th);
    summa_tls13_derive_secret(master, "c ap traffic", app_th, conn->client_app_secret);
    summa_tls13_derive_secret(master, "s ap traffic", app_th, conn->server_app_secret);
    summa_crypto_wipe(master, 32u);

    /* Client Finished (encrypted under client_handshake_traffic_secret) */
    uint8_t cf_verify[32];
    summa_tls13_compute_finished(c_hs, app_th, cf_verify);
    st = summa_tls13__send_handshake_msg(conn, SUMMA_TLS13__HS_FINISHED, cf_verify, 32u, false);
    summa_crypto_wipe(c_hs, 32u);
    summa_crypto_wipe(s_hs, 32u);
    if (st != SUMMA_TLS13_OK) {
        return st;
    }

    summa_tls13__install_key_state(&conn->tx, conn->client_app_secret);
    summa_tls13__install_key_state(&conn->rx, conn->server_app_secret);
    conn->established = true;
    return SUMMA_TLS13_OK;
}

SummaTls13Status summa_tls13_handshake(SummaTls13Conn* conn) {
    if (!conn) {
        return SUMMA_TLS13_ERR_INVALID_ARG;
    }
    if (conn->failed) {
        return SUMMA_TLS13_ERR_STATE;
    }
    if (conn->established) {
        return SUMMA_TLS13_OK;
    }
    SummaTls13Status st = conn->is_server ? summa_tls13__server_handshake(conn) : summa_tls13__client_handshake(conn);
    if (st != SUMMA_TLS13_OK) {
        conn->failed = true;
    }
    return st;
}

/* ── Application Data Plane & Post-Handshake KeyUpdate ───────────────────── */

SummaTls13Status summa_tls13_write(SummaTls13Conn* conn, const void* data, size_t len, size_t* out_written) {
    if (out_written) {
        *out_written = 0u;
    }
    if (!conn || (!data && len > 0u)) {
        return SUMMA_TLS13_ERR_INVALID_ARG;
    }
    if (!conn->established || conn->failed || conn->tx_closed) {
        return SUMMA_TLS13_ERR_STATE;
    }
    const uint8_t* bytes = (const uint8_t*)data;
    size_t         off   = 0u;
    while (off < len) {
        size_t           chunk = (len - off > SUMMA_TLS13_MAX_PLAINTEXT) ? SUMMA_TLS13_MAX_PLAINTEXT : (len - off);
        SummaTls13Status st    = summa_tls13__send_record(conn, SUMMA_TLS13__CT_APPDATA, bytes + off, chunk);
        if (st != SUMMA_TLS13_OK) {
            conn->failed = true;
            if (out_written) {
                *out_written = off;
            }
            return st;
        }
        off += chunk;
    }
    if (out_written) {
        *out_written = off;
    }
    return SUMMA_TLS13_OK;
}

static SummaTls13Status summa_tls13__handle_post_hs_msg(SummaTls13Conn* conn, const uint8_t* msg, size_t len) {
    uint8_t hs_type = msg[0];
    if (hs_type == SUMMA_TLS13__HS_NEW_SESSION_TICKET) {
        return SUMMA_TLS13_OK;
    }
    if (hs_type == SUMMA_TLS13__HS_KEY_UPDATE) {
        if (len != 5u || (msg[4] != 0u && msg[4] != 1u)) {
            return SUMMA_TLS13_ERR_PROTOCOL;
        }
        if (!summa_tls13__rotate_key_state(&conn->rx)) {
            return SUMMA_TLS13_ERR_STATE;
        }
        if (msg[4] == 1u) {
            uint8_t          reply = 0u;
            SummaTls13Status st = summa_tls13__send_handshake_msg(conn, SUMMA_TLS13__HS_KEY_UPDATE, &reply, 1u, false);
            if (st != SUMMA_TLS13_OK) {
                return st;
            }
            if (!summa_tls13__rotate_key_state(&conn->tx)) {
                return SUMMA_TLS13_ERR_STATE;
            }
        }
        return SUMMA_TLS13_OK;
    }
    return SUMMA_TLS13_ERR_PROTOCOL;
}

SummaTls13Status summa_tls13_read(SummaTls13Conn* conn, void* buf, size_t cap, size_t* out_read) {
    if (out_read) {
        *out_read = 0u;
    }
    if (!conn || (!buf && cap > 0u)) {
        return SUMMA_TLS13_ERR_INVALID_ARG;
    }
    if (!conn->established || conn->failed) {
        return SUMMA_TLS13_ERR_STATE;
    }
    if (cap == 0u) {
        return SUMMA_TLS13_OK;
    }

    if (conn->app_pos < conn->app_len) {
        size_t avail = conn->app_len - conn->app_pos;
        size_t copy  = avail < cap ? avail : cap;
        memcpy(buf, conn->app_buf + conn->app_pos, copy);
        conn->app_pos += copy;
        if (conn->app_pos == conn->app_len) {
            conn->app_pos = 0u;
            conn->app_len = 0u;
        }
        if (out_read) {
            *out_read = copy;
        }
        return SUMMA_TLS13_OK;
    }

    if (conn->rx_eof) {
        return SUMMA_TLS13_OK;
    }

    for (;;) {
        uint8_t          rec[SUMMA_TLS13_MAX_PLAINTEXT];
        uint8_t          rtype = 0u;
        size_t           rlen  = 0u;
        SummaTls13Status st    = summa_tls13__recv_record(conn, &rtype, rec, &rlen);
        if (st != SUMMA_TLS13_OK) {
            conn->failed = true;
            return st;
        }
        if (rtype == SUMMA_TLS13__CT_ALERT) {
            return SUMMA_TLS13_OK; /* clean close_notify -> *out_read = 0 */
        }
        if (rtype == SUMMA_TLS13__CT_HANDSHAKE) {
            if (rlen == 0u || conn->hs_len + rlen > sizeof(conn->hs_buf)) {
                conn->failed = true;
                return SUMMA_TLS13_ERR_PROTOCOL;
            }
            memcpy(conn->hs_buf + conn->hs_len, rec, rlen);
            conn->hs_len += rlen;
            while (conn->hs_len >= 4u) {
                uint32_t blen  = summa_tls13__get_u24(conn->hs_buf + 1u);
                size_t   total = 4u + (size_t)blen;
                if (total > sizeof(conn->hs_buf)) {
                    conn->failed = true;
                    return SUMMA_TLS13_ERR_RECORD_OVERFLOW;
                }
                if (conn->hs_len < total) {
                    break;
                }
                SummaTls13Status pst = summa_tls13__handle_post_hs_msg(conn, conn->hs_buf, total);
                size_t           rem = conn->hs_len - total;
                if (rem > 0u) {
                    memmove(conn->hs_buf, conn->hs_buf + total, rem);
                }
                conn->hs_len = rem;
                if (pst != SUMMA_TLS13_OK) {
                    conn->failed = true;
                    return pst;
                }
            }
            continue;
        }
        if (rtype != SUMMA_TLS13__CT_APPDATA) {
            conn->failed = true;
            return SUMMA_TLS13_ERR_PROTOCOL;
        }
        if (rlen == 0u) {
            continue;
        }
        size_t copy = rlen < cap ? rlen : cap;
        memcpy(buf, rec, copy);
        if (copy < rlen) {
            memcpy(conn->app_buf, rec + copy, rlen - copy);
            conn->app_pos = 0u;
            conn->app_len = rlen - copy;
        }
        summa_crypto_wipe(rec, rlen);
        if (out_read) {
            *out_read = copy;
        }
        return SUMMA_TLS13_OK;
    }
}

SummaTls13Status summa_tls13_key_update(SummaTls13Conn* conn, bool request_peer_update) {
    if (!conn) {
        return SUMMA_TLS13_ERR_INVALID_ARG;
    }
    if (!conn->established || conn->failed || conn->tx_closed) {
        return SUMMA_TLS13_ERR_STATE;
    }
    uint8_t          req = request_peer_update ? 1u : 0u;
    SummaTls13Status st  = summa_tls13__send_handshake_msg(conn, SUMMA_TLS13__HS_KEY_UPDATE, &req, 1u, false);
    if (st != SUMMA_TLS13_OK) {
        conn->failed = true;
        return st;
    }
    if (!summa_tls13__rotate_key_state(&conn->tx)) {
        conn->failed = true;
        return SUMMA_TLS13_ERR_STATE;
    }
    return SUMMA_TLS13_OK;
}

SummaTls13Status summa_tls13_close(SummaTls13Conn* conn) {
    if (!conn) {
        return SUMMA_TLS13_ERR_INVALID_ARG;
    }
    if (conn->tx_closed) {
        return SUMMA_TLS13_OK;
    }
    if (!conn->established || conn->failed) {
        return SUMMA_TLS13_ERR_STATE;
    }
    const uint8_t alert[2] = {1u /* warning */, SUMMA_TLS13__ALERT_CLOSE_NOTIFY};
    conn->tx_closed        = true;
    return summa_tls13__send_record(conn, SUMMA_TLS13__CT_ALERT, alert, sizeof(alert));
}

bool summa_tls13_is_established(const SummaTls13Conn* conn) {
    return conn && conn->established;
}

const char* summa_tls13_negotiated_alpn(const SummaTls13Conn* conn) {
    return conn ? conn->negotiated_alpn : "";
}

const char* summa_tls13_peer_sni(const SummaTls13Conn* conn) {
    return conn ? conn->peer_sni : "";
}

uint8_t summa_tls13_last_alert(const SummaTls13Conn* conn) {
    return conn ? conn->last_alert : 0u;
}

size_t summa_tls13_pending_read_bytes(const SummaTls13Conn* conn) {
    return (conn && conn->app_len > conn->app_pos) ? (conn->app_len - conn->app_pos) : 0u;
}

#endif /* SUMMA_TLS13_IMPLEMENTATION_ONCE */
#endif /* SUMMA_TLS13_IMPLEMENTATION */
