#ifndef SUMMA_DNS_H
#define SUMMA_DNS_H

#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

/*
 * summa/dns/dns.h — Zero-dependency C23 RFC 1035/3596/2782/6891 DNS wire codec,
 *                   UDP/TCP stub resolver with TC->TCP fallback, and
 *                   /etc/resolv.conf parser.
 *
 * Single-file STB-style C23 header. Zero external dependencies (C23 + POSIX).
 * Define SUMMA_DNS_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Constants & Enums ────────────────────────────────────────────────────── */

#define SUMMA_DNS_HEADER_SIZE 12u
#define SUMMA_DNS_MAX_NAME_LEN 255u
#define SUMMA_DNS_MAX_LABEL_LEN 63u
#define SUMMA_DNS_MAX_JUMPS 64u
#define SUMMA_DNS_MAX_UDP_PAYLOAD 65535u
#define SUMMA_DNS_DEFAULT_PORT 53u
#define SUMMA_DNS_DEFAULT_EDNS_SIZE 1232u

typedef enum SummaDnsStatus {
    SUMMA_DNS_OK = 0,
    SUMMA_DNS_ERR_INVALID_ARG,
    SUMMA_DNS_ERR_NAME_TOO_LONG,
    SUMMA_DNS_ERR_LABEL_TOO_LONG,
    SUMMA_DNS_ERR_TRUNCATED,
    SUMMA_DNS_ERR_FORMAT,
    SUMMA_DNS_ERR_COMPRESSION_LOOP,
    SUMMA_DNS_ERR_BUFFER_TOO_SMALL,
    SUMMA_DNS_ERR_TIMEOUT,
    SUMMA_DNS_ERR_IO,
    SUMMA_DNS_ERR_ID_MISMATCH,
    SUMMA_DNS_ERR_OOM,
} SummaDnsStatus;

typedef enum SummaDnsType {
    SUMMA_DNS_TYPE_A     = 1,
    SUMMA_DNS_TYPE_NS    = 2,
    SUMMA_DNS_TYPE_CNAME = 5,
    SUMMA_DNS_TYPE_SOA   = 6,
    SUMMA_DNS_TYPE_PTR   = 12,
    SUMMA_DNS_TYPE_MX    = 15,
    SUMMA_DNS_TYPE_TXT   = 16,
    SUMMA_DNS_TYPE_AAAA  = 28,
    SUMMA_DNS_TYPE_SRV   = 33,
    SUMMA_DNS_TYPE_OPT   = 41,
    SUMMA_DNS_TYPE_ANY   = 255,
    SUMMA_DNS_TYPE_CAA   = 257,
} SummaDnsType;

typedef enum SummaDnsClass {
    SUMMA_DNS_CLASS_IN  = 1,
    SUMMA_DNS_CLASS_CH  = 3,
    SUMMA_DNS_CLASS_HS  = 4,
    SUMMA_DNS_CLASS_ANY = 255,
} SummaDnsClass;

typedef enum SummaDnsRcode {
    SUMMA_DNS_RCODE_NOERROR  = 0,
    SUMMA_DNS_RCODE_FORMERR  = 1,
    SUMMA_DNS_RCODE_SERVFAIL = 2,
    SUMMA_DNS_RCODE_NXDOMAIN = 3,
    SUMMA_DNS_RCODE_NOTIMP   = 4,
    SUMMA_DNS_RCODE_REFUSED  = 5,
} SummaDnsRcode;

typedef enum SummaDnsSection {
    SUMMA_DNS_SECTION_ANSWER = 0,
    SUMMA_DNS_SECTION_AUTHORITY,
    SUMMA_DNS_SECTION_ADDITIONAL,
} SummaDnsSection;

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef struct SummaDnsHeader {
    uint16_t id;
    bool     qr;
    uint8_t  opcode;
    bool     aa;
    bool     tc;
    bool     rd;
    bool     ra;
    bool     ad;
    bool     cd;
    uint8_t  rcode;
    uint16_t qdcount;
    uint16_t ancount;
    uint16_t nscount;
    uint16_t arcount;
} SummaDnsHeader;

typedef struct SummaDnsQuestion {
    char     name[256];
    uint16_t qtype;
    uint16_t qclass;
} SummaDnsQuestion;

typedef struct SummaDnsRecord {
    char     name[256];
    uint16_t rtype;
    uint16_t rclass;
    uint32_t ttl;
    uint16_t rdlength;
    uint8_t* rdata;
    union {
        struct {
            uint8_t addr[4];
        } a;
        struct {
            uint8_t addr[16];
        } aaaa;
        struct {
            char target[256];
        } name_target;
        struct {
            uint16_t preference;
            char     exchange[256];
        } mx;
        struct {
            uint16_t priority;
            uint16_t weight;
            uint16_t port;
            char     target[256];
        } srv;
        struct {
            char     mname[256];
            char     rname[256];
            uint32_t serial;
            uint32_t refresh;
            uint32_t retry;
            uint32_t expire;
            uint32_t minimum;
        } soa;
        struct {
            char*  text;
            size_t text_len;
            size_t chunk_count;
        } txt;
        struct {
            uint8_t  flags;
            char     tag[64];
            uint8_t* value;
            size_t   value_len;
        } caa;
        struct {
            uint16_t udp_payload_size;
            uint8_t  ext_rcode;
            uint8_t  version;
            uint16_t flags;
        } opt;
    } as;
} SummaDnsRecord;

typedef struct SummaDnsMessage {
    SummaDnsHeader    header;
    SummaDnsQuestion* questions;
    size_t            question_count;
    size_t            question_cap;
    SummaDnsRecord*   answers;
    size_t            answer_count;
    size_t            answer_cap;
    SummaDnsRecord*   authorities;
    size_t            authority_count;
    size_t            authority_cap;
    SummaDnsRecord*   additionals;
    size_t            additional_count;
    size_t            additional_cap;
} SummaDnsMessage;

typedef struct SummaDnsResolverConfig {
    const char* server_host; /* nullptr => read /etc/resolv.conf, fallback 127.0.0.1 */
    uint16_t    server_port; /* 0 => 53 */
    int         timeout_ms;  /* <= 0 => 2000 */
    int         retries;     /* < 0 => 0 */
    bool        use_tcp;
    bool        edns0;
    uint16_t    edns_udp_size; /* 0 => 1232 */
    bool        recursion_desired;
} SummaDnsResolverConfig;

/* ── API: Formatting & Lookup Helpers ─────────────────────────────────────── */

const char* summa_dns_status_str(SummaDnsStatus st);
const char* summa_dns_type_name(uint16_t rtype);
uint16_t    summa_dns_type_from_name(const char* name); /* 0 if unknown */
const char* summa_dns_rcode_name(uint8_t rcode);
bool        summa_dns_record_format_rdata(const SummaDnsRecord* rr, char* out, size_t out_cap);

/* ── API: Message Lifecycle & Builders ────────────────────────────────────── */

void           summa_dns_message_init(SummaDnsMessage* msg);
void           summa_dns_message_free(SummaDnsMessage* msg);
SummaDnsStatus summa_dns_message_add_question(SummaDnsMessage* msg, const char* name, uint16_t qtype, uint16_t qclass);
SummaDnsStatus summa_dns_message_add_a(
    SummaDnsMessage* msg, SummaDnsSection section, const char* name, uint32_t ttl, const uint8_t addr[4]);
SummaDnsStatus summa_dns_message_add_aaaa(
    SummaDnsMessage* msg, SummaDnsSection section, const char* name, uint32_t ttl, const uint8_t addr[16]);
SummaDnsStatus summa_dns_message_add_name_rr(
    SummaDnsMessage* msg, SummaDnsSection section, const char* name, uint16_t rtype, uint32_t ttl, const char* target);
SummaDnsStatus summa_dns_message_add_mx(SummaDnsMessage* msg,
                                        SummaDnsSection  section,
                                        const char*      name,
                                        uint32_t         ttl,
                                        uint16_t         preference,
                                        const char*      exchange);
SummaDnsStatus summa_dns_message_add_srv(SummaDnsMessage* msg,
                                         SummaDnsSection  section,
                                         const char*      name,
                                         uint32_t         ttl,
                                         uint16_t         priority,
                                         uint16_t         weight,
                                         uint16_t         port,
                                         const char*      target);
SummaDnsStatus summa_dns_message_add_txt(
    SummaDnsMessage* msg, SummaDnsSection section, const char* name, uint32_t ttl, const char* text, size_t text_len);
SummaDnsStatus summa_dns_message_add_soa(SummaDnsMessage* msg,
                                         SummaDnsSection  section,
                                         const char*      name,
                                         uint32_t         ttl,
                                         const char*      mname,
                                         const char*      rname,
                                         uint32_t         serial,
                                         uint32_t         refresh,
                                         uint32_t         retry,
                                         uint32_t         expire,
                                         uint32_t         minimum);
SummaDnsStatus summa_dns_message_add_caa(SummaDnsMessage* msg,
                                         SummaDnsSection  section,
                                         const char*      name,
                                         uint32_t         ttl,
                                         uint8_t          flags,
                                         const char*      tag,
                                         const uint8_t*   value,
                                         size_t           value_len);
SummaDnsStatus
summa_dns_message_add_opt(SummaDnsMessage* msg, uint16_t udp_payload_size, uint8_t ext_rcode, uint16_t flags);

/* ── API: Wire Codec ──────────────────────────────────────────────────────── */

SummaDnsStatus summa_dns_name_encode(const char* name, uint8_t* out, size_t out_cap, size_t* out_len);
SummaDnsStatus
summa_dns_name_decode(const uint8_t* pkt, size_t pkt_len, size_t offset, char out[256], size_t* out_next_offset);
SummaDnsStatus summa_dns_build_query(const char* name,
                                     uint16_t    qtype,
                                     uint16_t    id,
                                     bool        rd,
                                     uint16_t    edns_udp_size, /* 0 disables EDNS0 OPT */
                                     uint8_t**   out_buf,
                                     size_t*     out_len);
SummaDnsStatus summa_dns_encode_message(const SummaDnsMessage* msg, bool compress, uint8_t** out_buf, size_t* out_len);
SummaDnsStatus summa_dns_decode_message(const uint8_t* buf, size_t len, SummaDnsMessage* out_msg);

/* ── API: Stub Resolver & /etc/resolv.conf ────────────────────────────────── */

SummaDnsResolverConfig summa_dns_resolver_config_default(void);
size_t                 summa_dns_parse_resolv_conf(const char* text, char out_servers[][64], size_t max_servers);
size_t                 summa_dns_system_nameservers(char out_servers[][64], size_t max_servers);
SummaDnsStatus         summa_dns_exchange_udp(const char*    server_host,
                                              uint16_t       server_port,
                                              const uint8_t* query,
                                              size_t         query_len,
                                              int            timeout_ms,
                                              uint8_t**      out_resp,
                                              size_t*        out_resp_len);
SummaDnsStatus         summa_dns_exchange_tcp(const char*    server_host,
                                              uint16_t       server_port,
                                              const uint8_t* query,
                                              size_t         query_len,
                                              int            timeout_ms,
                                              uint8_t**      out_resp,
                                              size_t*        out_resp_len);
SummaDnsStatus
summa_dns_resolve(const SummaDnsResolverConfig* cfg, const char* name, uint16_t qtype, SummaDnsMessage* out_resp);

#endif /* SUMMA_DNS_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_DNS_IMPLEMENTATION
#ifndef SUMMA_DNS_IMPLEMENTATION_ONCE
#define SUMMA_DNS_IMPLEMENTATION_ONCE

#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

/* ── Byte Buffer & Endianness Helpers ─────────────────────────────────────── */

typedef struct SummaDnsBuf {
    uint8_t* data;
    size_t   len;
    size_t   cap;
} SummaDnsBuf;

static void summa_dns__buf_free(SummaDnsBuf* b) {
    if (!b)
        return;
    free(b->data);
    b->data = nullptr;
    b->len  = 0u;
    b->cap  = 0u;
}

static bool summa_dns__buf_reserve(SummaDnsBuf* b, size_t extra) {
    if (extra > SIZE_MAX - b->len)
        return false;
    size_t need = b->len + extra;
    if (need <= b->cap)
        return true;
    size_t ncap = b->cap ? b->cap * 2u : 256u;
    while (ncap < need) {
        if (ncap > SIZE_MAX / 2u) {
            ncap = need;
            break;
        }
        ncap *= 2u;
    }
    uint8_t* np = (uint8_t*)realloc(b->data, ncap);
    if (!np)
        return false;
    b->data = np;
    b->cap  = ncap;
    return true;
}

static bool summa_dns__buf_append(SummaDnsBuf* b, const void* src, size_t n) {
    if (!summa_dns__buf_reserve(b, n))
        return false;
    if (n > 0u && src)
        memcpy(b->data + b->len, src, n);
    b->len += n;
    return true;
}

static bool summa_dns__buf_u8(SummaDnsBuf* b, uint8_t v) {
    return summa_dns__buf_append(b, &v, 1u);
}

static bool summa_dns__buf_u16(SummaDnsBuf* b, uint16_t v) {
    uint8_t tmp[2] = {(uint8_t)(v >> 8u), (uint8_t)(v & 0xFFu)};
    return summa_dns__buf_append(b, tmp, 2u);
}

static bool summa_dns__buf_u32(SummaDnsBuf* b, uint32_t v) {
    uint8_t tmp[4] = {
        (uint8_t)(v >> 24u),
        (uint8_t)((v >> 16u) & 0xFFu),
        (uint8_t)((v >> 8u) & 0xFFu),
        (uint8_t)(v & 0xFFu),
    };
    return summa_dns__buf_append(b, tmp, 4u);
}

static uint16_t summa_dns__get_u16(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8u) | (uint16_t)p[1]);
}

static uint32_t summa_dns__get_u32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24u) | ((uint32_t)p[1] << 16u) | ((uint32_t)p[2] << 8u) | (uint32_t)p[3];
}

static void summa_dns__put_u16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8u);
    p[1] = (uint8_t)(v & 0xFFu);
}

static bool summa_dns__eq_ci(const char* a, const char* b) {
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

static void summa_dns__copy_name(char dst[256], const char* src) {
    if (!src || src[0] == '\0' || (src[0] == '.' && src[1] == '\0')) {
        dst[0] = '.';
        dst[1] = '\0';
        return;
    }
    size_t n = strlen(src);
    if (n > 0u && src[n - 1u] == '.')
        n--;
    if (n > 255u)
        n = 255u;
    if (n > 0u)
        memcpy(dst, src, n);
    dst[n] = '\0';
}

static uint64_t summa_dns__now_ms(void) {
    struct timespec ts = {0};
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0u;
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000L);
}

/* ── String & Lookup Helpers ──────────────────────────────────────────────── */

const char* summa_dns_status_str(SummaDnsStatus st) {
    switch (st) {
    case SUMMA_DNS_OK:
        return "ok";
    case SUMMA_DNS_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_DNS_ERR_NAME_TOO_LONG:
        return "domain name too long";
    case SUMMA_DNS_ERR_LABEL_TOO_LONG:
        return "domain label too long";
    case SUMMA_DNS_ERR_TRUNCATED:
        return "truncated packet";
    case SUMMA_DNS_ERR_FORMAT:
        return "malformed wire format";
    case SUMMA_DNS_ERR_COMPRESSION_LOOP:
        return "compression pointer loop";
    case SUMMA_DNS_ERR_BUFFER_TOO_SMALL:
        return "buffer too small";
    case SUMMA_DNS_ERR_TIMEOUT:
        return "timeout";
    case SUMMA_DNS_ERR_IO:
        return "I/O error";
    case SUMMA_DNS_ERR_ID_MISMATCH:
        return "response ID mismatch";
    case SUMMA_DNS_ERR_OOM:
        return "out of memory";
    default:
        return "unknown error";
    }
}

const char* summa_dns_type_name(uint16_t rtype) {
    switch (rtype) {
    case SUMMA_DNS_TYPE_A:
        return "A";
    case SUMMA_DNS_TYPE_NS:
        return "NS";
    case SUMMA_DNS_TYPE_CNAME:
        return "CNAME";
    case SUMMA_DNS_TYPE_SOA:
        return "SOA";
    case SUMMA_DNS_TYPE_PTR:
        return "PTR";
    case SUMMA_DNS_TYPE_MX:
        return "MX";
    case SUMMA_DNS_TYPE_TXT:
        return "TXT";
    case SUMMA_DNS_TYPE_AAAA:
        return "AAAA";
    case SUMMA_DNS_TYPE_SRV:
        return "SRV";
    case SUMMA_DNS_TYPE_OPT:
        return "OPT";
    case SUMMA_DNS_TYPE_ANY:
        return "ANY";
    case SUMMA_DNS_TYPE_CAA:
        return "CAA";
    default:
        return "UNKNOWN";
    }
}

uint16_t summa_dns_type_from_name(const char* name) {
    if (!name || !*name)
        return 0u;
    if (summa_dns__eq_ci(name, "A"))
        return SUMMA_DNS_TYPE_A;
    if (summa_dns__eq_ci(name, "NS"))
        return SUMMA_DNS_TYPE_NS;
    if (summa_dns__eq_ci(name, "CNAME"))
        return SUMMA_DNS_TYPE_CNAME;
    if (summa_dns__eq_ci(name, "SOA"))
        return SUMMA_DNS_TYPE_SOA;
    if (summa_dns__eq_ci(name, "PTR"))
        return SUMMA_DNS_TYPE_PTR;
    if (summa_dns__eq_ci(name, "MX"))
        return SUMMA_DNS_TYPE_MX;
    if (summa_dns__eq_ci(name, "TXT"))
        return SUMMA_DNS_TYPE_TXT;
    if (summa_dns__eq_ci(name, "AAAA"))
        return SUMMA_DNS_TYPE_AAAA;
    if (summa_dns__eq_ci(name, "SRV"))
        return SUMMA_DNS_TYPE_SRV;
    if (summa_dns__eq_ci(name, "OPT"))
        return SUMMA_DNS_TYPE_OPT;
    if (summa_dns__eq_ci(name, "ANY"))
        return SUMMA_DNS_TYPE_ANY;
    if (summa_dns__eq_ci(name, "CAA"))
        return SUMMA_DNS_TYPE_CAA;
    return 0u;
}

const char* summa_dns_rcode_name(uint8_t rcode) {
    switch (rcode) {
    case SUMMA_DNS_RCODE_NOERROR:
        return "NOERROR";
    case SUMMA_DNS_RCODE_FORMERR:
        return "FORMERR";
    case SUMMA_DNS_RCODE_SERVFAIL:
        return "SERVFAIL";
    case SUMMA_DNS_RCODE_NXDOMAIN:
        return "NXDOMAIN";
    case SUMMA_DNS_RCODE_NOTIMP:
        return "NOTIMP";
    case SUMMA_DNS_RCODE_REFUSED:
        return "REFUSED";
    default:
        return "UNKNOWN";
    }
}

bool summa_dns_record_format_rdata(const SummaDnsRecord* rr, char* out, size_t out_cap) {
    if (!rr || !out || out_cap == 0u)
        return false;
    out[0] = '\0';

    switch (rr->rtype) {
    case SUMMA_DNS_TYPE_A:
        return inet_ntop(AF_INET, rr->as.a.addr, out, (socklen_t)out_cap) != nullptr;
    case SUMMA_DNS_TYPE_AAAA:
        return inet_ntop(AF_INET6, rr->as.aaaa.addr, out, (socklen_t)out_cap) != nullptr;
    case SUMMA_DNS_TYPE_NS:
    case SUMMA_DNS_TYPE_CNAME:
    case SUMMA_DNS_TYPE_PTR:
        snprintf(out, out_cap, "%s", rr->as.name_target.target);
        return true;
    case SUMMA_DNS_TYPE_MX:
        snprintf(out, out_cap, "%u %s", (unsigned)rr->as.mx.preference, rr->as.mx.exchange);
        return true;
    case SUMMA_DNS_TYPE_SRV:
        snprintf(out,
                 out_cap,
                 "%u %u %u %s",
                 (unsigned)rr->as.srv.priority,
                 (unsigned)rr->as.srv.weight,
                 (unsigned)rr->as.srv.port,
                 rr->as.srv.target);
        return true;
    case SUMMA_DNS_TYPE_SOA:
        snprintf(out,
                 out_cap,
                 "%s %s %u %u %u %u %u",
                 rr->as.soa.mname,
                 rr->as.soa.rname,
                 (unsigned)rr->as.soa.serial,
                 (unsigned)rr->as.soa.refresh,
                 (unsigned)rr->as.soa.retry,
                 (unsigned)rr->as.soa.expire,
                 (unsigned)rr->as.soa.minimum);
        return true;
    case SUMMA_DNS_TYPE_TXT:
        snprintf(out, out_cap, "%s", rr->as.txt.text ? rr->as.txt.text : "");
        return true;
    case SUMMA_DNS_TYPE_CAA: {
        int n = snprintf(out, out_cap, "%u %s \"", (unsigned)rr->as.caa.flags, rr->as.caa.tag);
        if (n < 0 || (size_t)n >= out_cap)
            return false;
        size_t pos = (size_t)n;
        for (size_t i = 0u; i < rr->as.caa.value_len && pos + 2u < out_cap; ++i)
            out[pos++] = (char)rr->as.caa.value[i];
        if (pos + 1u < out_cap)
            out[pos++] = '"';
        out[pos] = '\0';
        return true;
    }
    case SUMMA_DNS_TYPE_OPT:
        snprintf(out,
                 out_cap,
                 "udp=%u ext-rcode=%u ver=%u flags=0x%04x",
                 (unsigned)rr->as.opt.udp_payload_size,
                 (unsigned)rr->as.opt.ext_rcode,
                 (unsigned)rr->as.opt.version,
                 (unsigned)rr->as.opt.flags);
        return true;
    default:
        snprintf(out, out_cap, "(%u bytes)", (unsigned)rr->rdlength);
        return true;
    }
}

/* ── Domain Name Codec & Compression ──────────────────────────────────────── */

#define SUMMA_DNS__MAX_COMP_ENTRIES 128u

typedef struct SummaDnsCompEntry {
    char     name[256];
    uint16_t offset;
} SummaDnsCompEntry;

static SummaDnsStatus summa_dns__normalize_name(const char* raw, char out[256], bool* out_is_root) {
    if (!raw)
        return SUMMA_DNS_ERR_INVALID_ARG;
    size_t len = strlen(raw);
    if (len == 0u || (len == 1u && raw[0] == '.')) {
        out[0]       = '.';
        out[1]       = '\0';
        *out_is_root = true;
        return SUMMA_DNS_OK;
    }
    if (raw[len - 1u] == '.')
        len--;
    if (len == 0u)
        return SUMMA_DNS_ERR_FORMAT;
    if (len > SUMMA_DNS_MAX_NAME_LEN - 2u)
        return SUMMA_DNS_ERR_NAME_TOO_LONG;

    size_t label_len = 0u;
    for (size_t i = 0u; i < len; ++i) {
        if (raw[i] == '.') {
            if (label_len == 0u)
                return SUMMA_DNS_ERR_FORMAT;
            label_len = 0u;
        } else {
            label_len++;
            if (label_len > SUMMA_DNS_MAX_LABEL_LEN)
                return SUMMA_DNS_ERR_LABEL_TOO_LONG;
        }
    }
    if (label_len == 0u)
        return SUMMA_DNS_ERR_FORMAT;

    memcpy(out, raw, len);
    out[len]     = '\0';
    *out_is_root = false;
    return SUMMA_DNS_OK;
}

static SummaDnsStatus summa_dns__name_write_buf(
    SummaDnsBuf* b, const char* name, bool compress, SummaDnsCompEntry* comp_table, size_t* comp_count) {
    char           norm[256];
    bool           is_root = false;
    SummaDnsStatus st      = summa_dns__normalize_name(name, norm, &is_root);
    if (st != SUMMA_DNS_OK)
        return st;
    if (is_root)
        return summa_dns__buf_u8(b, 0u) ? SUMMA_DNS_OK : SUMMA_DNS_ERR_OOM;

    const char* p = norm;
    while (*p != '\0') {
        if (compress && comp_table && comp_count) {
            for (size_t i = 0u; i < *comp_count; ++i) {
                if (summa_dns__eq_ci(comp_table[i].name, p)) {
                    uint16_t ptr = (uint16_t)(0xC000u | (comp_table[i].offset & 0x3FFFu));
                    return summa_dns__buf_u16(b, ptr) ? SUMMA_DNS_OK : SUMMA_DNS_ERR_OOM;
                }
            }
            if (b->len < 0x4000u && *comp_count < SUMMA_DNS__MAX_COMP_ENTRIES) {
                size_t slen = strlen(p);
                if (slen < sizeof(comp_table[*comp_count].name)) {
                    memcpy(comp_table[*comp_count].name, p, slen + 1u);
                    comp_table[*comp_count].offset = (uint16_t)b->len;
                    (*comp_count)++;
                }
            }
        }

        const char* dot = strchr(p, '.');
        size_t      ll  = dot ? (size_t)(dot - p) : strlen(p);
        if (ll == 0u)
            return SUMMA_DNS_ERR_FORMAT;
        if (ll > SUMMA_DNS_MAX_LABEL_LEN)
            return SUMMA_DNS_ERR_LABEL_TOO_LONG;
        if (!summa_dns__buf_u8(b, (uint8_t)ll) || !summa_dns__buf_append(b, p, ll))
            return SUMMA_DNS_ERR_OOM;
        p = dot ? (dot + 1) : (p + ll);
    }

    return summa_dns__buf_u8(b, 0u) ? SUMMA_DNS_OK : SUMMA_DNS_ERR_OOM;
}

SummaDnsStatus summa_dns_name_encode(const char* name, uint8_t* out, size_t out_cap, size_t* out_len) {
    if (!name || !out || !out_len)
        return SUMMA_DNS_ERR_INVALID_ARG;
    SummaDnsBuf    b  = {0};
    SummaDnsStatus st = summa_dns__name_write_buf(&b, name, false, nullptr, nullptr);
    if (st != SUMMA_DNS_OK) {
        summa_dns__buf_free(&b);
        return st;
    }
    if (b.len > out_cap) {
        summa_dns__buf_free(&b);
        return SUMMA_DNS_ERR_BUFFER_TOO_SMALL;
    }
    memcpy(out, b.data, b.len);
    *out_len = b.len;
    summa_dns__buf_free(&b);
    return SUMMA_DNS_OK;
}

SummaDnsStatus
summa_dns_name_decode(const uint8_t* pkt, size_t pkt_len, size_t offset, char out[256], size_t* out_next_offset) {
    if (!pkt || !out || offset >= pkt_len)
        return SUMMA_DNS_ERR_TRUNCATED;

    size_t pos      = offset;
    size_t out_pos  = 0u;
    size_t wire_len = 0u;
    size_t next_off = offset;
    size_t jumps    = 0u;
    bool   jumped   = false;

    for (;;) {
        if (pos >= pkt_len)
            return SUMMA_DNS_ERR_TRUNCATED;
        uint8_t lb = pkt[pos];

        if (lb == 0u) {
            wire_len++;
            if (wire_len > SUMMA_DNS_MAX_NAME_LEN)
                return SUMMA_DNS_ERR_NAME_TOO_LONG;
            if (!jumped)
                next_off = pos + 1u;
            break;
        }

        uint8_t tag = (uint8_t)(lb & 0xC0u);
        if (tag == 0xC0u) {
            if (pos + 1u >= pkt_len)
                return SUMMA_DNS_ERR_TRUNCATED;
            uint16_t ptr = (uint16_t)(((uint16_t)(lb & 0x3Fu) << 8u) | (uint16_t)pkt[pos + 1u]);
            if (ptr >= pkt_len)
                return SUMMA_DNS_ERR_FORMAT;
            if (!jumped) {
                next_off = pos + 2u;
                jumped   = true;
            }
            jumps++;
            if (jumps > SUMMA_DNS_MAX_JUMPS)
                return SUMMA_DNS_ERR_COMPRESSION_LOOP;
            pos = ptr;
            continue;
        }
        if (tag != 0u)
            return SUMMA_DNS_ERR_FORMAT;

        size_t ll = (size_t)lb;
        if (pos + 1u + ll > pkt_len)
            return SUMMA_DNS_ERR_TRUNCATED;
        wire_len += 1u + ll;
        if (wire_len > SUMMA_DNS_MAX_NAME_LEN)
            return SUMMA_DNS_ERR_NAME_TOO_LONG;
        if (out_pos > 0u) {
            if (out_pos + 1u >= 256u)
                return SUMMA_DNS_ERR_NAME_TOO_LONG;
            out[out_pos++] = '.';
        }
        if (out_pos + ll >= 256u)
            return SUMMA_DNS_ERR_NAME_TOO_LONG;
        memcpy(out + out_pos, pkt + pos + 1u, ll);
        out_pos += ll;
        pos += 1u + ll;
    }

    if (out_pos == 0u) {
        out[0] = '.';
        out[1] = '\0';
    } else {
        out[out_pos] = '\0';
    }
    if (out_next_offset)
        *out_next_offset = next_off;
    return SUMMA_DNS_OK;
}

/* ── Message Lifecycle & Builders ─────────────────────────────────────────── */

static void summa_dns__record_free(SummaDnsRecord* rr) {
    if (!rr)
        return;
    free(rr->rdata);
    rr->rdata = nullptr;
    if (rr->rtype == SUMMA_DNS_TYPE_TXT) {
        free(rr->as.txt.text);
        rr->as.txt.text     = nullptr;
        rr->as.txt.text_len = 0u;
    } else if (rr->rtype == SUMMA_DNS_TYPE_CAA) {
        free(rr->as.caa.value);
        rr->as.caa.value     = nullptr;
        rr->as.caa.value_len = 0u;
    }
}

void summa_dns_message_init(SummaDnsMessage* msg) {
    if (!msg)
        return;
    memset(msg, 0, sizeof(*msg));
}

void summa_dns_message_free(SummaDnsMessage* msg) {
    if (!msg)
        return;
    free(msg->questions);
    for (size_t i = 0u; i < msg->answer_count; ++i)
        summa_dns__record_free(&msg->answers[i]);
    free(msg->answers);
    for (size_t i = 0u; i < msg->authority_count; ++i)
        summa_dns__record_free(&msg->authorities[i]);
    free(msg->authorities);
    for (size_t i = 0u; i < msg->additional_count; ++i)
        summa_dns__record_free(&msg->additionals[i]);
    free(msg->additionals);
    memset(msg, 0, sizeof(*msg));
}

static void summa_dns__section_arrays(
    SummaDnsMessage* msg, SummaDnsSection section, SummaDnsRecord*** out_arr, size_t** out_cnt, size_t** out_cap) {
    switch (section) {
    case SUMMA_DNS_SECTION_AUTHORITY:
        *out_arr = &msg->authorities;
        *out_cnt = &msg->authority_count;
        *out_cap = &msg->authority_cap;
        break;
    case SUMMA_DNS_SECTION_ADDITIONAL:
        *out_arr = &msg->additionals;
        *out_cnt = &msg->additional_count;
        *out_cap = &msg->additional_cap;
        break;
    default:
        *out_arr = &msg->answers;
        *out_cnt = &msg->answer_count;
        *out_cap = &msg->answer_cap;
        break;
    }
}

static SummaDnsRecord* summa_dns__push_record(SummaDnsMessage* msg, SummaDnsSection section) {
    SummaDnsRecord** arr = nullptr;
    size_t*          cnt = nullptr;
    size_t*          cap = nullptr;
    summa_dns__section_arrays(msg, section, &arr, &cnt, &cap);
    if (*cnt == *cap) {
        size_t          ncap = *cap ? *cap * 2u : 4u;
        SummaDnsRecord* narr = (SummaDnsRecord*)realloc(*arr, ncap * sizeof(*narr));
        if (!narr)
            return nullptr;
        *arr = narr;
        *cap = ncap;
    }
    SummaDnsRecord* rr = &(*arr)[*cnt];
    memset(rr, 0, sizeof(*rr));
    (*cnt)++;
    if (section == SUMMA_DNS_SECTION_ANSWER)
        msg->header.ancount = (uint16_t)msg->answer_count;
    else if (section == SUMMA_DNS_SECTION_AUTHORITY)
        msg->header.nscount = (uint16_t)msg->authority_count;
    else
        msg->header.arcount = (uint16_t)msg->additional_count;
    return rr;
}

static void summa_dns__pop_record(SummaDnsMessage* msg, SummaDnsSection section) {
    SummaDnsRecord** arr = nullptr;
    size_t*          cnt = nullptr;
    size_t*          cap = nullptr;
    summa_dns__section_arrays(msg, section, &arr, &cnt, &cap);
    if (*cnt > 0u) {
        (*cnt)--;
        summa_dns__record_free(&(*arr)[*cnt]);
        if (section == SUMMA_DNS_SECTION_ANSWER)
            msg->header.ancount = (uint16_t)msg->answer_count;
        else if (section == SUMMA_DNS_SECTION_AUTHORITY)
            msg->header.nscount = (uint16_t)msg->authority_count;
        else
            msg->header.arcount = (uint16_t)msg->additional_count;
    }
}

SummaDnsStatus
summa_dns_message_add_question(SummaDnsMessage* msg, const char* name, uint16_t qtype, uint16_t qclass) {
    if (!msg || !name)
        return SUMMA_DNS_ERR_INVALID_ARG;
    char           norm[256];
    bool           is_root = false;
    SummaDnsStatus st      = summa_dns__normalize_name(name, norm, &is_root);
    if (st != SUMMA_DNS_OK)
        return st;
    if (msg->question_count == msg->question_cap) {
        size_t            ncap = msg->question_cap ? msg->question_cap * 2u : 4u;
        SummaDnsQuestion* nq   = (SummaDnsQuestion*)realloc(msg->questions, ncap * sizeof(*nq));
        if (!nq)
            return SUMMA_DNS_ERR_OOM;
        msg->questions    = nq;
        msg->question_cap = ncap;
    }
    SummaDnsQuestion* q = &msg->questions[msg->question_count++];
    memset(q, 0, sizeof(*q));
    memcpy(q->name, norm, strlen(norm) + 1u);
    q->qtype            = qtype;
    q->qclass           = qclass;
    msg->header.qdcount = (uint16_t)msg->question_count;
    return SUMMA_DNS_OK;
}

SummaDnsStatus summa_dns_message_add_a(
    SummaDnsMessage* msg, SummaDnsSection section, const char* name, uint32_t ttl, const uint8_t addr[4]) {
    if (!msg || !name || !addr)
        return SUMMA_DNS_ERR_INVALID_ARG;
    SummaDnsRecord* rr = summa_dns__push_record(msg, section);
    if (!rr)
        return SUMMA_DNS_ERR_OOM;
    summa_dns__copy_name(rr->name, name);
    rr->rtype    = SUMMA_DNS_TYPE_A;
    rr->rclass   = SUMMA_DNS_CLASS_IN;
    rr->ttl      = ttl;
    rr->rdlength = 4u;
    rr->rdata    = (uint8_t*)malloc(4u);
    if (!rr->rdata) {
        summa_dns__pop_record(msg, section);
        return SUMMA_DNS_ERR_OOM;
    }
    memcpy(rr->rdata, addr, 4u);
    memcpy(rr->as.a.addr, addr, 4u);
    return SUMMA_DNS_OK;
}

SummaDnsStatus summa_dns_message_add_aaaa(
    SummaDnsMessage* msg, SummaDnsSection section, const char* name, uint32_t ttl, const uint8_t addr[16]) {
    if (!msg || !name || !addr)
        return SUMMA_DNS_ERR_INVALID_ARG;
    SummaDnsRecord* rr = summa_dns__push_record(msg, section);
    if (!rr)
        return SUMMA_DNS_ERR_OOM;
    summa_dns__copy_name(rr->name, name);
    rr->rtype    = SUMMA_DNS_TYPE_AAAA;
    rr->rclass   = SUMMA_DNS_CLASS_IN;
    rr->ttl      = ttl;
    rr->rdlength = 16u;
    rr->rdata    = (uint8_t*)malloc(16u);
    if (!rr->rdata) {
        summa_dns__pop_record(msg, section);
        return SUMMA_DNS_ERR_OOM;
    }
    memcpy(rr->rdata, addr, 16u);
    memcpy(rr->as.aaaa.addr, addr, 16u);
    return SUMMA_DNS_OK;
}

SummaDnsStatus summa_dns_message_add_name_rr(SummaDnsMessage* msg,
                                             SummaDnsSection  section,
                                             const char*      name,
                                             uint16_t         rtype,
                                             uint32_t         ttl,
                                             const char*      target) {
    if (!msg || !name || !target)
        return SUMMA_DNS_ERR_INVALID_ARG;
    SummaDnsRecord* rr = summa_dns__push_record(msg, section);
    if (!rr)
        return SUMMA_DNS_ERR_OOM;
    summa_dns__copy_name(rr->name, name);
    rr->rtype  = rtype;
    rr->rclass = SUMMA_DNS_CLASS_IN;
    rr->ttl    = ttl;
    summa_dns__copy_name(rr->as.name_target.target, target);
    uint8_t        wire[256];
    size_t         wlen = 0u;
    SummaDnsStatus st   = summa_dns_name_encode(target, wire, sizeof(wire), &wlen);
    if (st != SUMMA_DNS_OK) {
        summa_dns__pop_record(msg, section);
        return st;
    }
    rr->rdata = (uint8_t*)malloc(wlen);
    if (!rr->rdata) {
        summa_dns__pop_record(msg, section);
        return SUMMA_DNS_ERR_OOM;
    }
    memcpy(rr->rdata, wire, wlen);
    rr->rdlength = (uint16_t)wlen;
    return SUMMA_DNS_OK;
}

SummaDnsStatus summa_dns_message_add_mx(SummaDnsMessage* msg,
                                        SummaDnsSection  section,
                                        const char*      name,
                                        uint32_t         ttl,
                                        uint16_t         preference,
                                        const char*      exchange) {
    if (!msg || !name || !exchange)
        return SUMMA_DNS_ERR_INVALID_ARG;
    SummaDnsRecord* rr = summa_dns__push_record(msg, section);
    if (!rr)
        return SUMMA_DNS_ERR_OOM;
    summa_dns__copy_name(rr->name, name);
    rr->rtype            = SUMMA_DNS_TYPE_MX;
    rr->rclass           = SUMMA_DNS_CLASS_IN;
    rr->ttl              = ttl;
    rr->as.mx.preference = preference;
    summa_dns__copy_name(rr->as.mx.exchange, exchange);
    SummaDnsBuf b = {0};
    if (!summa_dns__buf_u16(&b, preference) ||
        summa_dns__name_write_buf(&b, exchange, false, nullptr, nullptr) != SUMMA_DNS_OK) {
        summa_dns__buf_free(&b);
        summa_dns__pop_record(msg, section);
        return SUMMA_DNS_ERR_FORMAT;
    }
    rr->rdata    = b.data;
    rr->rdlength = (uint16_t)b.len;
    return SUMMA_DNS_OK;
}

SummaDnsStatus summa_dns_message_add_srv(SummaDnsMessage* msg,
                                         SummaDnsSection  section,
                                         const char*      name,
                                         uint32_t         ttl,
                                         uint16_t         priority,
                                         uint16_t         weight,
                                         uint16_t         port,
                                         const char*      target) {
    if (!msg || !name || !target)
        return SUMMA_DNS_ERR_INVALID_ARG;
    SummaDnsRecord* rr = summa_dns__push_record(msg, section);
    if (!rr)
        return SUMMA_DNS_ERR_OOM;
    summa_dns__copy_name(rr->name, name);
    rr->rtype           = SUMMA_DNS_TYPE_SRV;
    rr->rclass          = SUMMA_DNS_CLASS_IN;
    rr->ttl             = ttl;
    rr->as.srv.priority = priority;
    rr->as.srv.weight   = weight;
    rr->as.srv.port     = port;
    summa_dns__copy_name(rr->as.srv.target, target);
    SummaDnsBuf b = {0};
    if (!summa_dns__buf_u16(&b, priority) || !summa_dns__buf_u16(&b, weight) || !summa_dns__buf_u16(&b, port) ||
        summa_dns__name_write_buf(&b, target, false, nullptr, nullptr) != SUMMA_DNS_OK) {
        summa_dns__buf_free(&b);
        summa_dns__pop_record(msg, section);
        return SUMMA_DNS_ERR_FORMAT;
    }
    rr->rdata    = b.data;
    rr->rdlength = (uint16_t)b.len;
    return SUMMA_DNS_OK;
}

SummaDnsStatus summa_dns_message_add_txt(
    SummaDnsMessage* msg, SummaDnsSection section, const char* name, uint32_t ttl, const char* text, size_t text_len) {
    if (!msg || !name || (!text && text_len > 0u))
        return SUMMA_DNS_ERR_INVALID_ARG;
    SummaDnsRecord* rr = summa_dns__push_record(msg, section);
    if (!rr)
        return SUMMA_DNS_ERR_OOM;
    summa_dns__copy_name(rr->name, name);
    rr->rtype  = SUMMA_DNS_TYPE_TXT;
    rr->rclass = SUMMA_DNS_CLASS_IN;
    rr->ttl    = ttl;

    rr->as.txt.text = (char*)malloc(text_len + 1u);
    if (!rr->as.txt.text) {
        summa_dns__pop_record(msg, section);
        return SUMMA_DNS_ERR_OOM;
    }
    if (text_len > 0u)
        memcpy(rr->as.txt.text, text, text_len);
    rr->as.txt.text[text_len] = '\0';
    rr->as.txt.text_len       = text_len;

    SummaDnsBuf b      = {0};
    size_t      off    = 0u;
    size_t      chunks = 0u;
    if (text_len == 0u) {
        if (!summa_dns__buf_u8(&b, 0u)) {
            summa_dns__buf_free(&b);
            summa_dns__pop_record(msg, section);
            return SUMMA_DNS_ERR_OOM;
        }
        chunks = 1u;
    } else {
        while (off < text_len) {
            size_t clen = text_len - off;
            if (clen > 255u)
                clen = 255u;
            if (!summa_dns__buf_u8(&b, (uint8_t)clen) || !summa_dns__buf_append(&b, text + off, clen)) {
                summa_dns__buf_free(&b);
                summa_dns__pop_record(msg, section);
                return SUMMA_DNS_ERR_OOM;
            }
            off += clen;
            chunks++;
        }
    }
    if (b.len > UINT16_MAX) {
        summa_dns__buf_free(&b);
        summa_dns__pop_record(msg, section);
        return SUMMA_DNS_ERR_FORMAT;
    }
    rr->as.txt.chunk_count = chunks;
    rr->rdata              = b.data;
    rr->rdlength           = (uint16_t)b.len;
    return SUMMA_DNS_OK;
}

SummaDnsStatus summa_dns_message_add_soa(SummaDnsMessage* msg,
                                         SummaDnsSection  section,
                                         const char*      name,
                                         uint32_t         ttl,
                                         const char*      mname,
                                         const char*      rname,
                                         uint32_t         serial,
                                         uint32_t         refresh,
                                         uint32_t         retry,
                                         uint32_t         expire,
                                         uint32_t         minimum) {
    if (!msg || !name || !mname || !rname)
        return SUMMA_DNS_ERR_INVALID_ARG;
    SummaDnsRecord* rr = summa_dns__push_record(msg, section);
    if (!rr)
        return SUMMA_DNS_ERR_OOM;
    summa_dns__copy_name(rr->name, name);
    rr->rtype  = SUMMA_DNS_TYPE_SOA;
    rr->rclass = SUMMA_DNS_CLASS_IN;
    rr->ttl    = ttl;
    summa_dns__copy_name(rr->as.soa.mname, mname);
    summa_dns__copy_name(rr->as.soa.rname, rname);
    rr->as.soa.serial  = serial;
    rr->as.soa.refresh = refresh;
    rr->as.soa.retry   = retry;
    rr->as.soa.expire  = expire;
    rr->as.soa.minimum = minimum;

    SummaDnsBuf b = {0};
    if (summa_dns__name_write_buf(&b, mname, false, nullptr, nullptr) != SUMMA_DNS_OK ||
        summa_dns__name_write_buf(&b, rname, false, nullptr, nullptr) != SUMMA_DNS_OK ||
        !summa_dns__buf_u32(&b, serial) || !summa_dns__buf_u32(&b, refresh) || !summa_dns__buf_u32(&b, retry) ||
        !summa_dns__buf_u32(&b, expire) || !summa_dns__buf_u32(&b, minimum)) {
        summa_dns__buf_free(&b);
        summa_dns__pop_record(msg, section);
        return SUMMA_DNS_ERR_FORMAT;
    }
    rr->rdata    = b.data;
    rr->rdlength = (uint16_t)b.len;
    return SUMMA_DNS_OK;
}

SummaDnsStatus summa_dns_message_add_caa(SummaDnsMessage* msg,
                                         SummaDnsSection  section,
                                         const char*      name,
                                         uint32_t         ttl,
                                         uint8_t          flags,
                                         const char*      tag,
                                         const uint8_t*   value,
                                         size_t           value_len) {
    if (!msg || !name || !tag || (!value && value_len > 0u))
        return SUMMA_DNS_ERR_INVALID_ARG;
    size_t tlen = strlen(tag);
    if (tlen == 0u || tlen >= 64u || tlen + value_len + 2u > UINT16_MAX)
        return SUMMA_DNS_ERR_FORMAT;

    SummaDnsRecord* rr = summa_dns__push_record(msg, section);
    if (!rr)
        return SUMMA_DNS_ERR_OOM;
    summa_dns__copy_name(rr->name, name);
    rr->rtype        = SUMMA_DNS_TYPE_CAA;
    rr->rclass       = SUMMA_DNS_CLASS_IN;
    rr->ttl          = ttl;
    rr->as.caa.flags = flags;
    memcpy(rr->as.caa.tag, tag, tlen + 1u);
    rr->as.caa.value = (uint8_t*)malloc(value_len + 1u);
    if (!rr->as.caa.value) {
        summa_dns__pop_record(msg, section);
        return SUMMA_DNS_ERR_OOM;
    }
    if (value_len > 0u)
        memcpy(rr->as.caa.value, value, value_len);
    rr->as.caa.value[value_len] = '\0';
    rr->as.caa.value_len        = value_len;

    SummaDnsBuf b = {0};
    if (!summa_dns__buf_u8(&b, flags) || !summa_dns__buf_u8(&b, (uint8_t)tlen) ||
        !summa_dns__buf_append(&b, tag, tlen) || !summa_dns__buf_append(&b, value, value_len)) {
        summa_dns__buf_free(&b);
        summa_dns__pop_record(msg, section);
        return SUMMA_DNS_ERR_OOM;
    }
    rr->rdata    = b.data;
    rr->rdlength = (uint16_t)b.len;
    return SUMMA_DNS_OK;
}

SummaDnsStatus
summa_dns_message_add_opt(SummaDnsMessage* msg, uint16_t udp_payload_size, uint8_t ext_rcode, uint16_t flags) {
    if (!msg)
        return SUMMA_DNS_ERR_INVALID_ARG;
    SummaDnsRecord* rr = summa_dns__push_record(msg, SUMMA_DNS_SECTION_ADDITIONAL);
    if (!rr)
        return SUMMA_DNS_ERR_OOM;
    rr->name[0]                 = '.';
    rr->name[1]                 = '\0';
    rr->rtype                   = SUMMA_DNS_TYPE_OPT;
    rr->rclass                  = udp_payload_size;
    rr->ttl                     = ((uint32_t)ext_rcode << 24u) | (uint32_t)flags;
    rr->rdlength                = 0u;
    rr->rdata                   = nullptr;
    rr->as.opt.udp_payload_size = udp_payload_size;
    rr->as.opt.ext_rcode        = ext_rcode;
    rr->as.opt.version          = 0u;
    rr->as.opt.flags            = flags;
    return SUMMA_DNS_OK;
}

/* ── Message Encode / Decode ──────────────────────────────────────────────── */

static SummaDnsStatus summa_dns__encode_record(
    SummaDnsBuf* b, const SummaDnsRecord* rr, bool compress, SummaDnsCompEntry* comp_table, size_t* comp_count) {
    SummaDnsStatus st = summa_dns__name_write_buf(b, rr->name, compress, comp_table, comp_count);
    if (st != SUMMA_DNS_OK)
        return st;
    if (!summa_dns__buf_u16(b, rr->rtype) || !summa_dns__buf_u16(b, rr->rclass) || !summa_dns__buf_u32(b, rr->ttl))
        return SUMMA_DNS_ERR_OOM;

    size_t rdlen_off = b->len;
    if (!summa_dns__buf_u16(b, 0u))
        return SUMMA_DNS_ERR_OOM;
    size_t rdata_start = b->len;

    if (compress) {
        switch (rr->rtype) {
        case SUMMA_DNS_TYPE_NS:
        case SUMMA_DNS_TYPE_CNAME:
        case SUMMA_DNS_TYPE_PTR:
            st = summa_dns__name_write_buf(b, rr->as.name_target.target, true, comp_table, comp_count);
            break;
        case SUMMA_DNS_TYPE_MX:
            if (!summa_dns__buf_u16(b, rr->as.mx.preference))
                return SUMMA_DNS_ERR_OOM;
            st = summa_dns__name_write_buf(b, rr->as.mx.exchange, true, comp_table, comp_count);
            break;
        case SUMMA_DNS_TYPE_SOA:
            st = summa_dns__name_write_buf(b, rr->as.soa.mname, true, comp_table, comp_count);
            if (st == SUMMA_DNS_OK)
                st = summa_dns__name_write_buf(b, rr->as.soa.rname, true, comp_table, comp_count);
            if (st == SUMMA_DNS_OK &&
                (!summa_dns__buf_u32(b, rr->as.soa.serial) || !summa_dns__buf_u32(b, rr->as.soa.refresh) ||
                 !summa_dns__buf_u32(b, rr->as.soa.retry) || !summa_dns__buf_u32(b, rr->as.soa.expire) ||
                 !summa_dns__buf_u32(b, rr->as.soa.minimum))) {
                return SUMMA_DNS_ERR_OOM;
            }
            break;
        case SUMMA_DNS_TYPE_SRV:
            /* RFC 3597 §4: SRV target MUST NOT be compressed. */
            if (!summa_dns__buf_u16(b, rr->as.srv.priority) || !summa_dns__buf_u16(b, rr->as.srv.weight) ||
                !summa_dns__buf_u16(b, rr->as.srv.port)) {
                return SUMMA_DNS_ERR_OOM;
            }
            st = summa_dns__name_write_buf(b, rr->as.srv.target, false, nullptr, nullptr);
            break;
        default:
            if (rr->rdlength > 0u && !summa_dns__buf_append(b, rr->rdata, rr->rdlength))
                return SUMMA_DNS_ERR_OOM;
            st = SUMMA_DNS_OK;
            break;
        }
    } else {
        if (rr->rdlength > 0u && !summa_dns__buf_append(b, rr->rdata, rr->rdlength))
            return SUMMA_DNS_ERR_OOM;
        st = SUMMA_DNS_OK;
    }

    if (st != SUMMA_DNS_OK)
        return st;
    size_t rdata_len = b->len - rdata_start;
    if (rdata_len > UINT16_MAX)
        return SUMMA_DNS_ERR_FORMAT;
    summa_dns__put_u16(b->data + rdlen_off, (uint16_t)rdata_len);
    return SUMMA_DNS_OK;
}

SummaDnsStatus
summa_dns_encode_message(const SummaDnsMessage* msg, bool compress, uint8_t** out_buf, size_t* out_len) {
    if (!msg || !out_buf || !out_len)
        return SUMMA_DNS_ERR_INVALID_ARG;
    *out_buf = nullptr;
    *out_len = 0u;

    SummaDnsBuf b     = {0};
    uint16_t    flags = (uint16_t)((msg->header.qr ? 0x8000u : 0u) | (((uint16_t)msg->header.opcode & 0x0Fu) << 11u) |
                                   (msg->header.aa ? 0x0400u : 0u) | (msg->header.tc ? 0x0200u : 0u) |
                                   (msg->header.rd ? 0x0100u : 0u) | (msg->header.ra ? 0x0080u : 0u) |
                                   (msg->header.ad ? 0x0020u : 0u) | (msg->header.cd ? 0x0010u : 0u) |
                                   ((uint16_t)msg->header.rcode & 0x0Fu));

    if (!summa_dns__buf_u16(&b, msg->header.id) || !summa_dns__buf_u16(&b, flags) ||
        !summa_dns__buf_u16(&b, (uint16_t)msg->question_count) ||
        !summa_dns__buf_u16(&b, (uint16_t)msg->answer_count) ||
        !summa_dns__buf_u16(&b, (uint16_t)msg->authority_count) ||
        !summa_dns__buf_u16(&b, (uint16_t)msg->additional_count)) {
        summa_dns__buf_free(&b);
        return SUMMA_DNS_ERR_OOM;
    }

    SummaDnsCompEntry* comp       = nullptr;
    size_t             comp_count = 0u;
    if (compress) {
        comp = (SummaDnsCompEntry*)calloc(SUMMA_DNS__MAX_COMP_ENTRIES, sizeof(*comp));
        if (!comp) {
            summa_dns__buf_free(&b);
            return SUMMA_DNS_ERR_OOM;
        }
    }

    SummaDnsStatus st = SUMMA_DNS_OK;
    for (size_t i = 0u; i < msg->question_count && st == SUMMA_DNS_OK; ++i) {
        st = summa_dns__name_write_buf(&b, msg->questions[i].name, compress, comp, &comp_count);
        if (st == SUMMA_DNS_OK &&
            (!summa_dns__buf_u16(&b, msg->questions[i].qtype) || !summa_dns__buf_u16(&b, msg->questions[i].qclass))) {
            st = SUMMA_DNS_ERR_OOM;
        }
    }
    for (size_t i = 0u; i < msg->answer_count && st == SUMMA_DNS_OK; ++i)
        st = summa_dns__encode_record(&b, &msg->answers[i], compress, comp, &comp_count);
    for (size_t i = 0u; i < msg->authority_count && st == SUMMA_DNS_OK; ++i)
        st = summa_dns__encode_record(&b, &msg->authorities[i], compress, comp, &comp_count);
    for (size_t i = 0u; i < msg->additional_count && st == SUMMA_DNS_OK; ++i)
        st = summa_dns__encode_record(&b, &msg->additionals[i], compress, comp, &comp_count);

    free(comp);
    if (st != SUMMA_DNS_OK) {
        summa_dns__buf_free(&b);
        return st;
    }
    *out_buf = b.data;
    *out_len = b.len;
    return SUMMA_DNS_OK;
}

SummaDnsStatus summa_dns_build_query(const char* name,
                                     uint16_t    qtype,
                                     uint16_t    id,
                                     bool        rd,
                                     uint16_t    edns_udp_size,
                                     uint8_t**   out_buf,
                                     size_t*     out_len) {
    if (!name || !out_buf || !out_len)
        return SUMMA_DNS_ERR_INVALID_ARG;
    SummaDnsMessage msg;
    summa_dns_message_init(&msg);
    msg.header.id     = id;
    msg.header.rd     = rd;
    SummaDnsStatus st = summa_dns_message_add_question(&msg, name, qtype, SUMMA_DNS_CLASS_IN);
    if (st == SUMMA_DNS_OK && edns_udp_size > 0u)
        st = summa_dns_message_add_opt(&msg, edns_udp_size, 0u, 0u);
    if (st == SUMMA_DNS_OK)
        st = summa_dns_encode_message(&msg, true, out_buf, out_len);
    summa_dns_message_free(&msg);
    return st;
}

static SummaDnsStatus
summa_dns__parse_rdata(const uint8_t* pkt, size_t pkt_len, size_t rdata_off, SummaDnsRecord* rr) {
    size_t rdata_end = rdata_off + rr->rdlength;
    if (rdata_end > pkt_len)
        return SUMMA_DNS_ERR_TRUNCATED;

    switch (rr->rtype) {
    case SUMMA_DNS_TYPE_A:
        if (rr->rdlength != 4u)
            return SUMMA_DNS_ERR_FORMAT;
        memcpy(rr->as.a.addr, pkt + rdata_off, 4u);
        return SUMMA_DNS_OK;

    case SUMMA_DNS_TYPE_AAAA:
        if (rr->rdlength != 16u)
            return SUMMA_DNS_ERR_FORMAT;
        memcpy(rr->as.aaaa.addr, pkt + rdata_off, 16u);
        return SUMMA_DNS_OK;

    case SUMMA_DNS_TYPE_NS:
    case SUMMA_DNS_TYPE_CNAME:
    case SUMMA_DNS_TYPE_PTR: {
        size_t         next = rdata_off;
        SummaDnsStatus st   = summa_dns_name_decode(pkt, pkt_len, rdata_off, rr->as.name_target.target, &next);
        if (st != SUMMA_DNS_OK)
            return st;
        return (next == rdata_end) ? SUMMA_DNS_OK : SUMMA_DNS_ERR_FORMAT;
    }

    case SUMMA_DNS_TYPE_MX: {
        if (rr->rdlength < 3u)
            return SUMMA_DNS_ERR_TRUNCATED;
        rr->as.mx.preference = summa_dns__get_u16(pkt + rdata_off);
        size_t         next  = rdata_off + 2u;
        SummaDnsStatus st    = summa_dns_name_decode(pkt, pkt_len, next, rr->as.mx.exchange, &next);
        if (st != SUMMA_DNS_OK)
            return st;
        return (next == rdata_end) ? SUMMA_DNS_OK : SUMMA_DNS_ERR_FORMAT;
    }

    case SUMMA_DNS_TYPE_SRV: {
        if (rr->rdlength < 7u)
            return SUMMA_DNS_ERR_TRUNCATED;
        rr->as.srv.priority = summa_dns__get_u16(pkt + rdata_off);
        rr->as.srv.weight   = summa_dns__get_u16(pkt + rdata_off + 2u);
        rr->as.srv.port     = summa_dns__get_u16(pkt + rdata_off + 4u);
        size_t         next = rdata_off + 6u;
        SummaDnsStatus st   = summa_dns_name_decode(pkt, pkt_len, next, rr->as.srv.target, &next);
        if (st != SUMMA_DNS_OK)
            return st;
        return (next == rdata_end) ? SUMMA_DNS_OK : SUMMA_DNS_ERR_FORMAT;
    }

    case SUMMA_DNS_TYPE_SOA: {
        size_t         pos = rdata_off;
        SummaDnsStatus st  = summa_dns_name_decode(pkt, pkt_len, pos, rr->as.soa.mname, &pos);
        if (st != SUMMA_DNS_OK)
            return st;
        st = summa_dns_name_decode(pkt, pkt_len, pos, rr->as.soa.rname, &pos);
        if (st != SUMMA_DNS_OK)
            return st;
        if (pos + 20u != rdata_end)
            return SUMMA_DNS_ERR_FORMAT;
        rr->as.soa.serial  = summa_dns__get_u32(pkt + pos);
        rr->as.soa.refresh = summa_dns__get_u32(pkt + pos + 4u);
        rr->as.soa.retry   = summa_dns__get_u32(pkt + pos + 8u);
        rr->as.soa.expire  = summa_dns__get_u32(pkt + pos + 12u);
        rr->as.soa.minimum = summa_dns__get_u32(pkt + pos + 16u);
        return SUMMA_DNS_OK;
    }

    case SUMMA_DNS_TYPE_TXT: {
        size_t      pos    = rdata_off;
        size_t      chunks = 0u;
        SummaDnsBuf tb     = {0};
        while (pos < rdata_end) {
            size_t clen = (size_t)pkt[pos++];
            if (pos + clen > rdata_end) {
                summa_dns__buf_free(&tb);
                return SUMMA_DNS_ERR_TRUNCATED;
            }
            if (!summa_dns__buf_append(&tb, pkt + pos, clen)) {
                summa_dns__buf_free(&tb);
                return SUMMA_DNS_ERR_OOM;
            }
            pos += clen;
            chunks++;
        }
        if (!summa_dns__buf_u8(&tb, 0u)) {
            summa_dns__buf_free(&tb);
            return SUMMA_DNS_ERR_OOM;
        }
        rr->as.txt.text        = (char*)tb.data;
        rr->as.txt.text_len    = tb.len - 1u;
        rr->as.txt.chunk_count = chunks;
        return SUMMA_DNS_OK;
    }

    case SUMMA_DNS_TYPE_CAA: {
        if (rr->rdlength < 2u)
            return SUMMA_DNS_ERR_TRUNCATED;
        uint8_t flags = pkt[rdata_off];
        size_t  tlen  = (size_t)pkt[rdata_off + 1u];
        if (tlen == 0u || tlen >= 64u || rdata_off + 2u + tlen > rdata_end)
            return SUMMA_DNS_ERR_FORMAT;
        size_t vlen      = rdata_end - (rdata_off + 2u + tlen);
        rr->as.caa.flags = flags;
        memcpy(rr->as.caa.tag, pkt + rdata_off + 2u, tlen);
        rr->as.caa.tag[tlen] = '\0';
        rr->as.caa.value     = (uint8_t*)malloc(vlen + 1u);
        if (!rr->as.caa.value)
            return SUMMA_DNS_ERR_OOM;
        if (vlen > 0u)
            memcpy(rr->as.caa.value, pkt + rdata_off + 2u + tlen, vlen);
        rr->as.caa.value[vlen] = '\0';
        rr->as.caa.value_len   = vlen;
        return SUMMA_DNS_OK;
    }

    case SUMMA_DNS_TYPE_OPT:
        rr->as.opt.udp_payload_size = rr->rclass;
        rr->as.opt.ext_rcode        = (uint8_t)(rr->ttl >> 24u);
        rr->as.opt.version          = (uint8_t)((rr->ttl >> 16u) & 0xFFu);
        rr->as.opt.flags            = (uint16_t)(rr->ttl & 0xFFFFu);
        return SUMMA_DNS_OK;

    default:
        return SUMMA_DNS_OK;
    }
}

static SummaDnsStatus summa_dns__decode_rr_section(const uint8_t*   buf,
                                                   size_t           len,
                                                   size_t*          io_pos,
                                                   uint16_t         count,
                                                   SummaDnsMessage* out_msg,
                                                   SummaDnsSection  section) {
    for (uint16_t i = 0u; i < count; ++i) {
        char           name[256];
        SummaDnsStatus st = summa_dns_name_decode(buf, len, *io_pos, name, io_pos);
        if (st != SUMMA_DNS_OK)
            return st;
        if (*io_pos + 10u > len)
            return SUMMA_DNS_ERR_TRUNCATED;

        uint16_t rtype    = summa_dns__get_u16(buf + *io_pos);
        uint16_t rclass   = summa_dns__get_u16(buf + *io_pos + 2u);
        uint32_t ttl      = summa_dns__get_u32(buf + *io_pos + 4u);
        uint16_t rdlength = summa_dns__get_u16(buf + *io_pos + 8u);
        *io_pos += 10u;

        if (*io_pos + rdlength > len)
            return SUMMA_DNS_ERR_TRUNCATED;

        SummaDnsRecord* rr = summa_dns__push_record(out_msg, section);
        if (!rr)
            return SUMMA_DNS_ERR_OOM;
        memcpy(rr->name, name, strlen(name) + 1u);
        rr->rtype    = rtype;
        rr->rclass   = rclass;
        rr->ttl      = ttl;
        rr->rdlength = rdlength;
        if (rdlength > 0u) {
            rr->rdata = (uint8_t*)malloc(rdlength);
            if (!rr->rdata)
                return SUMMA_DNS_ERR_OOM;
            memcpy(rr->rdata, buf + *io_pos, rdlength);
        }

        st = summa_dns__parse_rdata(buf, len, *io_pos, rr);
        if (st != SUMMA_DNS_OK)
            return st;
        *io_pos += rdlength;
    }
    return SUMMA_DNS_OK;
}

SummaDnsStatus summa_dns_decode_message(const uint8_t* buf, size_t len, SummaDnsMessage* out_msg) {
    if (!buf || !out_msg)
        return SUMMA_DNS_ERR_INVALID_ARG;
    summa_dns_message_init(out_msg);
    if (len < SUMMA_DNS_HEADER_SIZE)
        return SUMMA_DNS_ERR_TRUNCATED;

    uint16_t flags         = summa_dns__get_u16(buf + 2u);
    out_msg->header.id     = summa_dns__get_u16(buf);
    out_msg->header.qr     = (flags & 0x8000u) != 0u;
    out_msg->header.opcode = (uint8_t)((flags >> 11u) & 0x0Fu);
    out_msg->header.aa     = (flags & 0x0400u) != 0u;
    out_msg->header.tc     = (flags & 0x0200u) != 0u;
    out_msg->header.rd     = (flags & 0x0100u) != 0u;
    out_msg->header.ra     = (flags & 0x0080u) != 0u;
    out_msg->header.ad     = (flags & 0x0020u) != 0u;
    out_msg->header.cd     = (flags & 0x0010u) != 0u;
    out_msg->header.rcode  = (uint8_t)(flags & 0x0Fu);

    uint16_t qdcount = summa_dns__get_u16(buf + 4u);
    uint16_t ancount = summa_dns__get_u16(buf + 6u);
    uint16_t nscount = summa_dns__get_u16(buf + 8u);
    uint16_t arcount = summa_dns__get_u16(buf + 10u);

    size_t         pos = SUMMA_DNS_HEADER_SIZE;
    SummaDnsStatus st  = SUMMA_DNS_OK;

    for (uint16_t i = 0u; i < qdcount; ++i) {
        char name[256];
        st = summa_dns_name_decode(buf, len, pos, name, &pos);
        if (st != SUMMA_DNS_OK)
            goto fail;
        if (pos + 4u > len) {
            st = SUMMA_DNS_ERR_TRUNCATED;
            goto fail;
        }
        uint16_t qtype  = summa_dns__get_u16(buf + pos);
        uint16_t qclass = summa_dns__get_u16(buf + pos + 2u);
        pos += 4u;
        st = summa_dns_message_add_question(out_msg, name, qtype, qclass);
        if (st != SUMMA_DNS_OK)
            goto fail;
    }

    st = summa_dns__decode_rr_section(buf, len, &pos, ancount, out_msg, SUMMA_DNS_SECTION_ANSWER);
    if (st != SUMMA_DNS_OK)
        goto fail;
    st = summa_dns__decode_rr_section(buf, len, &pos, nscount, out_msg, SUMMA_DNS_SECTION_AUTHORITY);
    if (st != SUMMA_DNS_OK)
        goto fail;
    st = summa_dns__decode_rr_section(buf, len, &pos, arcount, out_msg, SUMMA_DNS_SECTION_ADDITIONAL);
    if (st != SUMMA_DNS_OK)
        goto fail;
    return SUMMA_DNS_OK;

fail:
    summa_dns_message_free(out_msg);
    return st;
}

/* ── /etc/resolv.conf Parser & Stub Resolver ──────────────────────────────── */

SummaDnsResolverConfig summa_dns_resolver_config_default(void) {
    return (SummaDnsResolverConfig){
        .server_host       = nullptr,
        .server_port       = SUMMA_DNS_DEFAULT_PORT,
        .timeout_ms        = 2000,
        .retries           = 2,
        .use_tcp           = false,
        .edns0             = true,
        .edns_udp_size     = SUMMA_DNS_DEFAULT_EDNS_SIZE,
        .recursion_desired = true,
    };
}

size_t summa_dns_parse_resolv_conf(const char* text, char out_servers[][64], size_t max_servers) {
    if (!text || !out_servers || max_servers == 0u)
        return 0u;
    size_t      count = 0u;
    const char* p     = text;
    while (*p != '\0' && count < max_servers) {
        while (*p == ' ' || *p == '\t' || *p == '\r')
            ++p;
        if (*p == '\n') {
            ++p;
            continue;
        }
        if (*p == '#' || *p == ';') {
            while (*p != '\0' && *p != '\n')
                ++p;
            continue;
        }
        const char* line_end = p;
        while (*line_end != '\0' && *line_end != '\n' && *line_end != '#' && *line_end != ';')
            ++line_end;

        if ((size_t)(line_end - p) > 11u && strncmp(p, "nameserver", 10u) == 0 && (p[10] == ' ' || p[10] == '\t')) {
            const char* ip = p + 10;
            while (ip < line_end && (*ip == ' ' || *ip == '\t'))
                ++ip;
            const char* ip_end = ip;
            while (ip_end < line_end && *ip_end != ' ' && *ip_end != '\t' && *ip_end != '\r')
                ++ip_end;
            size_t iplen = (size_t)(ip_end - ip);
            if (iplen > 0u && iplen < 64u) {
                char cand[64];
                memcpy(cand, ip, iplen);
                cand[iplen] = '\0';
                uint8_t bin[16];
                if (inet_pton(AF_INET, cand, bin) == 1 || inet_pton(AF_INET6, cand, bin) == 1) {
                    memcpy(out_servers[count], cand, iplen + 1u);
                    count++;
                }
            }
        }
        p = line_end;
        while (*p != '\0' && *p != '\n')
            ++p;
        if (*p == '\n')
            ++p;
    }
    return count;
}

size_t summa_dns_system_nameservers(char out_servers[][64], size_t max_servers) {
    if (!out_servers || max_servers == 0u)
        return 0u;
    FILE* fp = fopen("/etc/resolv.conf", "rb");
    if (!fp)
        return 0u;
    char   buf[4096];
    size_t n = fread(buf, 1u, sizeof(buf) - 1u, fp);
    fclose(fp);
    buf[n] = '\0';
    return summa_dns_parse_resolv_conf(buf, out_servers, max_servers);
}

static uint16_t summa_dns__random_id(void) {
    static atomic_uint_fast32_t seq = 1u;
    uint16_t                    id  = 0u;
    int                         fd  = open("/dev/urandom", O_RDONLY);
    if (fd >= 0) {
        ssize_t got = read(fd, &id, sizeof(id));
        close(fd);
        if (got == (ssize_t)sizeof(id))
            return id;
    }
    uint64_t t = summa_dns__now_ms();
    uint32_t s = (uint32_t)atomic_fetch_add(&seq, 1u);
    return (uint16_t)(t ^ (t >> 16u) ^ (uint64_t)getpid() ^ ((uint64_t)s * 2654435761u));
}

static bool summa_dns__resolve_sockaddr(const char*              server_host,
                                        uint16_t                 server_port,
                                        int                      socktype,
                                        struct sockaddr_storage* out_ss,
                                        socklen_t*               out_len,
                                        int*                     out_family) {
    char        host_buf[64] = "127.0.0.1";
    char        sys[4][64];
    const char* host = server_host;
    if (!host || host[0] == '\0') {
        if (summa_dns_system_nameservers(sys, 4u) > 0u) {
            memcpy(host_buf, sys[0], strlen(sys[0]) + 1u);
        }
        host = host_buf;
    }
    uint16_t port = server_port > 0u ? server_port : SUMMA_DNS_DEFAULT_PORT;
    char     port_str[16];
    snprintf(port_str, sizeof(port_str), "%u", (unsigned)port);

    struct addrinfo  hints = {.ai_family = AF_UNSPEC, .ai_socktype = socktype};
    struct addrinfo* res   = nullptr;
    if (getaddrinfo(host, port_str, &hints, &res) != 0 || !res)
        return false;
    memcpy(out_ss, res->ai_addr, res->ai_addrlen);
    *out_len    = (socklen_t)res->ai_addrlen;
    *out_family = res->ai_family;
    freeaddrinfo(res);
    return true;
}

static int summa_dns__poll_deadline(int fd, short events, uint64_t deadline_ms) {
    for (;;) {
        uint64_t now = summa_dns__now_ms();
        if (now >= deadline_ms)
            return 0;
        uint64_t      rem     = deadline_ms - now;
        int           wait_ms = rem > 60000u ? 60000 : (int)rem;
        struct pollfd pfd     = {.fd = fd, .events = events};
        int           pr      = poll(&pfd, 1u, wait_ms);
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (pr > 0)
            return 1;
    }
}

SummaDnsStatus summa_dns_exchange_udp(const char*    server_host,
                                      uint16_t       server_port,
                                      const uint8_t* query,
                                      size_t         query_len,
                                      int            timeout_ms,
                                      uint8_t**      out_resp,
                                      size_t*        out_resp_len) {
    if (!query || query_len == 0u || !out_resp || !out_resp_len)
        return SUMMA_DNS_ERR_INVALID_ARG;
    *out_resp     = nullptr;
    *out_resp_len = 0u;

    struct sockaddr_storage ss;
    socklen_t               slen   = 0;
    int                     family = 0;
    if (!summa_dns__resolve_sockaddr(server_host, server_port, SOCK_DGRAM, &ss, &slen, &family))
        return SUMMA_DNS_ERR_IO;

    int fd = socket(family, SOCK_DGRAM, 0);
    if (fd < 0)
        return SUMMA_DNS_ERR_IO;

    int      to       = timeout_ms > 0 ? timeout_ms : 2000;
    uint64_t deadline = summa_dns__now_ms() + (uint64_t)to;

    ssize_t sent = sendto(fd, query, query_len, 0, (const struct sockaddr*)&ss, slen);
    if (sent != (ssize_t)query_len) {
        close(fd);
        return SUMMA_DNS_ERR_IO;
    }

    uint8_t* rx = (uint8_t*)malloc(SUMMA_DNS_MAX_UDP_PAYLOAD);
    if (!rx) {
        close(fd);
        return SUMMA_DNS_ERR_OOM;
    }

    for (;;) {
        int pr = summa_dns__poll_deadline(fd, POLLIN, deadline);
        if (pr == 0) {
            free(rx);
            close(fd);
            return SUMMA_DNS_ERR_TIMEOUT;
        }
        if (pr < 0) {
            free(rx);
            close(fd);
            return SUMMA_DNS_ERR_IO;
        }
        ssize_t got = recvfrom(fd, rx, SUMMA_DNS_MAX_UDP_PAYLOAD, 0, nullptr, nullptr);
        if (got < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;
            free(rx);
            close(fd);
            return SUMMA_DNS_ERR_IO;
        }
        close(fd);
        *out_resp     = rx;
        *out_resp_len = (size_t)got;
        return SUMMA_DNS_OK;
    }
}

static SummaDnsStatus summa_dns__tcp_write_all(int fd, const uint8_t* buf, size_t len, uint64_t deadline) {
    size_t off   = 0u;
    int    flags = 0;
#ifdef MSG_NOSIGNAL
    flags |= MSG_NOSIGNAL;
#endif
    while (off < len) {
        int pr = summa_dns__poll_deadline(fd, POLLOUT, deadline);
        if (pr == 0)
            return SUMMA_DNS_ERR_TIMEOUT;
        if (pr < 0)
            return SUMMA_DNS_ERR_IO;
        ssize_t n = send(fd, buf + off, len - off, flags);
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;
            return SUMMA_DNS_ERR_IO;
        }
        if (n == 0)
            return SUMMA_DNS_ERR_IO;
        off += (size_t)n;
    }
    return SUMMA_DNS_OK;
}

static SummaDnsStatus summa_dns__tcp_read_exact(int fd, uint8_t* buf, size_t len, uint64_t deadline) {
    size_t off = 0u;
    while (off < len) {
        int pr = summa_dns__poll_deadline(fd, POLLIN, deadline);
        if (pr == 0)
            return SUMMA_DNS_ERR_TIMEOUT;
        if (pr < 0)
            return SUMMA_DNS_ERR_IO;
        ssize_t n = recv(fd, buf + off, len - off, 0);
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;
            return SUMMA_DNS_ERR_IO;
        }
        if (n == 0)
            return SUMMA_DNS_ERR_TRUNCATED;
        off += (size_t)n;
    }
    return SUMMA_DNS_OK;
}

SummaDnsStatus summa_dns_exchange_tcp(const char*    server_host,
                                      uint16_t       server_port,
                                      const uint8_t* query,
                                      size_t         query_len,
                                      int            timeout_ms,
                                      uint8_t**      out_resp,
                                      size_t*        out_resp_len) {
    if (!query || query_len == 0u || query_len > UINT16_MAX || !out_resp || !out_resp_len)
        return SUMMA_DNS_ERR_INVALID_ARG;
    *out_resp     = nullptr;
    *out_resp_len = 0u;

    struct sockaddr_storage ss;
    socklen_t               slen   = 0;
    int                     family = 0;
    if (!summa_dns__resolve_sockaddr(server_host, server_port, SOCK_STREAM, &ss, &slen, &family))
        return SUMMA_DNS_ERR_IO;

    int fd = socket(family, SOCK_STREAM, 0);
    if (fd < 0)
        return SUMMA_DNS_ERR_IO;

#ifdef SO_NOSIGPIPE
    int one = 1;
    (void)setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0)
        (void)fcntl(fd, F_SETFL, fl | O_NONBLOCK);

    int      to       = timeout_ms > 0 ? timeout_ms : 2000;
    uint64_t deadline = summa_dns__now_ms() + (uint64_t)to;

    int rc = connect(fd, (const struct sockaddr*)&ss, slen);
    if (rc < 0) {
        if (errno != EINPROGRESS) {
            close(fd);
            return SUMMA_DNS_ERR_IO;
        }
        int pr = summa_dns__poll_deadline(fd, POLLOUT, deadline);
        if (pr <= 0) {
            close(fd);
            return pr == 0 ? SUMMA_DNS_ERR_TIMEOUT : SUMMA_DNS_ERR_IO;
        }
        int       so_err  = 0;
        socklen_t err_len = sizeof(so_err);
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &err_len) != 0 || so_err != 0) {
            close(fd);
            return SUMMA_DNS_ERR_IO;
        }
    }

    uint8_t        pfx[2] = {(uint8_t)(query_len >> 8u), (uint8_t)(query_len & 0xFFu)};
    SummaDnsStatus st     = summa_dns__tcp_write_all(fd, pfx, 2u, deadline);
    if (st == SUMMA_DNS_OK)
        st = summa_dns__tcp_write_all(fd, query, query_len, deadline);
    if (st == SUMMA_DNS_OK)
        st = summa_dns__tcp_read_exact(fd, pfx, 2u, deadline);
    if (st != SUMMA_DNS_OK) {
        close(fd);
        return st;
    }

    size_t rlen = (size_t)summa_dns__get_u16(pfx);
    if (rlen == 0u) {
        close(fd);
        return SUMMA_DNS_ERR_TRUNCATED;
    }
    uint8_t* rx = (uint8_t*)malloc(rlen);
    if (!rx) {
        close(fd);
        return SUMMA_DNS_ERR_OOM;
    }
    st = summa_dns__tcp_read_exact(fd, rx, rlen, deadline);
    close(fd);
    if (st != SUMMA_DNS_OK) {
        free(rx);
        return st;
    }
    *out_resp     = rx;
    *out_resp_len = rlen;
    return SUMMA_DNS_OK;
}

SummaDnsStatus
summa_dns_resolve(const SummaDnsResolverConfig* cfg, const char* name, uint16_t qtype, SummaDnsMessage* out_resp) {
    if (!name || !out_resp)
        return SUMMA_DNS_ERR_INVALID_ARG;
    SummaDnsResolverConfig eff = cfg ? *cfg : summa_dns_resolver_config_default();
    if (eff.server_port == 0u)
        eff.server_port = SUMMA_DNS_DEFAULT_PORT;
    if (eff.timeout_ms <= 0)
        eff.timeout_ms = 2000;
    if (eff.retries < 0)
        eff.retries = 0;
    uint16_t edns_size = eff.edns0 ? (eff.edns_udp_size > 0u ? eff.edns_udp_size : SUMMA_DNS_DEFAULT_EDNS_SIZE) : 0u;

    uint16_t       id    = summa_dns__random_id();
    uint8_t*       query = nullptr;
    size_t         qlen  = 0u;
    SummaDnsStatus st    = summa_dns_build_query(name, qtype, id, eff.recursion_desired, edns_size, &query, &qlen);
    if (st != SUMMA_DNS_OK)
        return st;

    uint8_t* raw  = nullptr;
    size_t   rlen = 0u;

    if (eff.use_tcp) {
        st = summa_dns_exchange_tcp(eff.server_host, eff.server_port, query, qlen, eff.timeout_ms, &raw, &rlen);
    } else {
        for (int attempt = 0; attempt <= eff.retries; ++attempt) {
            st = summa_dns_exchange_udp(eff.server_host, eff.server_port, query, qlen, eff.timeout_ms, &raw, &rlen);
            if (st == SUMMA_DNS_OK)
                break;
            if (st != SUMMA_DNS_ERR_TIMEOUT)
                break;
        }
    }

    if (st != SUMMA_DNS_OK) {
        free(query);
        return st;
    }

    summa_dns_message_init(out_resp);
    st = summa_dns_decode_message(raw, rlen, out_resp);
    free(raw);
    if (st != SUMMA_DNS_OK) {
        free(query);
        return st;
    }
    if (out_resp->header.id != id || !out_resp->header.qr) {
        summa_dns_message_free(out_resp);
        free(query);
        return SUMMA_DNS_ERR_ID_MISMATCH;
    }

    /* RFC 1035 / RFC 7766: retry over TCP automatically if truncated (TC=1). */
    if (!eff.use_tcp && out_resp->header.tc) {
        summa_dns_message_free(out_resp);
        uint8_t* tcp_raw  = nullptr;
        size_t   tcp_rlen = 0u;
        st =
            summa_dns_exchange_tcp(eff.server_host, eff.server_port, query, qlen, eff.timeout_ms, &tcp_raw, &tcp_rlen);
        if (st == SUMMA_DNS_OK) {
            st = summa_dns_decode_message(tcp_raw, tcp_rlen, out_resp);
            free(tcp_raw);
            if (st == SUMMA_DNS_OK && (out_resp->header.id != id || !out_resp->header.qr)) {
                summa_dns_message_free(out_resp);
                st = SUMMA_DNS_ERR_ID_MISMATCH;
            }
        }
    }

    free(query);
    return st;
}

#endif /* SUMMA_DNS_IMPLEMENTATION_ONCE */
#endif /* SUMMA_DNS_IMPLEMENTATION */
