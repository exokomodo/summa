#ifndef SUMMA_CIDR_H
#define SUMMA_CIDR_H

/*
 * summa/cidr/cidr.h — IPv4/IPv6 RFC 5952 codec & 128-bit CIDR subnet algebra.
 *
 * Includes:
 *   - Strict IPv4/IPv6 parsing (including IPv4-embedded IPv6)
 *   - RFC 5952 canonical IPv6 formatting (lowercase, leftmost zero-run >= 2,
 *     IPv4-mapped dotted tail)
 *   - Portable 128-bit {hi, lo} arithmetic (no __uint128_t extension)
 *   - RFC address classification (unspecified, loopback, private/ULA,
 *     link-local, multicast, CGNAT, documentation, global unicast)
 *   - CIDR parse (strict/non-strict), format, network/first/last/netmask,
 *     contains, overlaps, supernet, split (capped at 2^20), range-to-CIDR,
 *     coalesce, exclude, and longest-prefix match
 *
 * Zero external dependencies. No <math.h>. C23.
 * Define SUMMA_CIDR_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum SummaCidrStatus {
    SUMMA_CIDR_OK = 0,
    SUMMA_CIDR_ERR_INVALID_ARG,
    SUMMA_CIDR_ERR_INVALID_ADDR,
    SUMMA_CIDR_ERR_INVALID_PREFIX,
    SUMMA_CIDR_ERR_FAMILY_MISMATCH,
    SUMMA_CIDR_ERR_BUFFER_TOO_SMALL,
    SUMMA_CIDR_ERR_OUT_OF_MEMORY,
} SummaCidrStatus;

typedef enum SummaIpFamily {
    SUMMA_IP_V4 = 4,
    SUMMA_IP_V6 = 6,
} SummaIpFamily;

typedef struct SummaIpAddr {
    SummaIpFamily family;
    uint8_t       bytes[16]; /* IPv4 uses bytes[0..3] in network byte order */
} SummaIpAddr;

typedef struct SummaCidr {
    SummaIpAddr addr;
    uint8_t     prefix_len; /* 0..32 for v4, 0..128 for v6 */
} SummaCidr;

typedef struct SummaCidrList {
    SummaCidr* items;
    size_t     count;
    size_t     cap;
} SummaCidrList;

/* ── API ──────────────────────────────────────────────────────────────────── */

const char* summa_cidr_status_str(SummaCidrStatus status);
void        summa_cidr_list_free(SummaCidrList* list);

/* IP address parse, format, compare, and arithmetic */
SummaCidrStatus summa_ip_parse(const char* str, size_t len, SummaIpAddr* out);
SummaCidrStatus summa_ip_parse_cstr(const char* str, SummaIpAddr* out);
SummaCidrStatus summa_ip_format(const SummaIpAddr* addr, char* out_buf, size_t out_cap, size_t* out_len);
int             summa_ip_compare(const SummaIpAddr* a, const SummaIpAddr* b);
bool            summa_ip_equal(const SummaIpAddr* a, const SummaIpAddr* b);
SummaCidrStatus summa_ip_add(const SummaIpAddr* addr, uint64_t delta, SummaIpAddr* out, bool* out_overflow);
SummaCidrStatus summa_ip_sub(const SummaIpAddr* addr, uint64_t delta, SummaIpAddr* out, bool* out_underflow);
SummaIpAddr     summa_ip_to_v6_mapped(const SummaIpAddr* v4);
bool            summa_ip_is_v4_mapped(const SummaIpAddr* addr, SummaIpAddr* out_v4);

/* RFC address classification */
bool summa_ip_is_unspecified(const SummaIpAddr* a);
bool summa_ip_is_loopback(const SummaIpAddr* a);
bool summa_ip_is_private(const SummaIpAddr* a);
bool summa_ip_is_link_local(const SummaIpAddr* a);
bool summa_ip_is_multicast(const SummaIpAddr* a);
bool summa_ip_is_cgnat(const SummaIpAddr* a);
bool summa_ip_is_documentation(const SummaIpAddr* a);
bool summa_ip_is_global_unicast(const SummaIpAddr* a);

/* CIDR operations & subnet algebra */
SummaCidrStatus summa_cidr_parse(const char* str, size_t len, bool strict_host_bits, SummaCidr* out);
SummaCidrStatus summa_cidr_parse_cstr(const char* str, bool strict_host_bits, SummaCidr* out);
SummaCidrStatus summa_cidr_format(const SummaCidr* cidr, char* out_buf, size_t out_cap, size_t* out_len);
SummaCidr       summa_cidr_network(const SummaCidr* cidr);
SummaIpAddr     summa_cidr_first_addr(const SummaCidr* cidr);
SummaIpAddr     summa_cidr_last_addr(const SummaCidr* cidr);
SummaIpAddr     summa_cidr_netmask(SummaIpFamily family, uint8_t prefix_len);
bool            summa_cidr_contains_ip(const SummaCidr* cidr, const SummaIpAddr* addr);
bool            summa_cidr_contains_cidr(const SummaCidr* outer, const SummaCidr* inner);
bool            summa_cidr_overlaps(const SummaCidr* a, const SummaCidr* b);
bool            summa_cidr_equal(const SummaCidr* a, const SummaCidr* b);
int             summa_cidr_compare(const SummaCidr* a, const SummaCidr* b);
SummaCidrStatus summa_cidr_supernet(const SummaCidr* cidr, uint8_t new_prefix_len, SummaCidr* out);
SummaCidrStatus summa_cidr_split(const SummaCidr* cidr, uint8_t new_prefix_len, SummaCidrList* out);
SummaCidrStatus summa_cidr_range_to_cidrs(const SummaIpAddr* start, const SummaIpAddr* end, SummaCidrList* out);
SummaCidrStatus summa_cidr_coalesce(const SummaCidr* cidrs, size_t count, SummaCidrList* out);
SummaCidrStatus summa_cidr_exclude(const SummaCidr* base, const SummaCidr* remove, SummaCidrList* out);
bool summa_cidr_longest_match(const SummaCidr* table, size_t count, const SummaIpAddr* addr, size_t* out_index);

#endif /* SUMMA_CIDR_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_CIDR_IMPLEMENTATION
#ifndef SUMMA_CIDR_IMPLEMENTATION_ONCE
#define SUMMA_CIDR_IMPLEMENTATION_ONCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUMMA_CIDR__MAX_SPLIT_BITS 20u

/* ── Status & List Helpers ────────────────────────────────────────────────── */

const char* summa_cidr_status_str(SummaCidrStatus status) {
    switch (status) {
    case SUMMA_CIDR_OK:
        return "ok";
    case SUMMA_CIDR_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_CIDR_ERR_INVALID_ADDR:
        return "invalid IP address";
    case SUMMA_CIDR_ERR_INVALID_PREFIX:
        return "invalid CIDR prefix";
    case SUMMA_CIDR_ERR_FAMILY_MISMATCH:
        return "IP address family mismatch";
    case SUMMA_CIDR_ERR_BUFFER_TOO_SMALL:
        return "output buffer too small";
    case SUMMA_CIDR_ERR_OUT_OF_MEMORY:
        return "out of memory";
    }
    return "unknown error";
}

void summa_cidr_list_free(SummaCidrList* list) {
    if (!list) {
        return;
    }
    free(list->items);
    memset(list, 0, sizeof(*list));
}

static bool summa_cidr__list_push(SummaCidrList* list, SummaCidr item) {
    if (list->count == list->cap) {
        size_t     ncap  = list->cap == 0u ? 8u : list->cap * 2u;
        SummaCidr* grown = (SummaCidr*)realloc(list->items, ncap * sizeof(SummaCidr));
        if (!grown) {
            return false;
        }
        list->items = grown;
        list->cap   = ncap;
    }
    list->items[list->count++] = item;
    return true;
}

/* ── Portable 128-bit Helpers (No __uint128_t) ────────────────────────────── */

typedef struct SummaCidr__U128 {
    uint64_t hi;
    uint64_t lo;
} SummaCidr__U128;

static uint32_t summa_cidr__rd_be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint64_t summa_cidr__rd_be64(const uint8_t* p) {
    return ((uint64_t)p[0] << 56) | ((uint64_t)p[1] << 48) | ((uint64_t)p[2] << 40) | ((uint64_t)p[3] << 32) |
           ((uint64_t)p[4] << 24) | ((uint64_t)p[5] << 16) | ((uint64_t)p[6] << 8) | (uint64_t)p[7];
}

static void summa_cidr__wr_be32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)((v >> 16) & 0xffu);
    p[2] = (uint8_t)((v >> 8) & 0xffu);
    p[3] = (uint8_t)(v & 0xffu);
}

static void summa_cidr__wr_be64(uint8_t* p, uint64_t v) {
    p[0] = (uint8_t)(v >> 56);
    p[1] = (uint8_t)((v >> 48) & 0xffu);
    p[2] = (uint8_t)((v >> 40) & 0xffu);
    p[3] = (uint8_t)((v >> 32) & 0xffu);
    p[4] = (uint8_t)((v >> 24) & 0xffu);
    p[5] = (uint8_t)((v >> 16) & 0xffu);
    p[6] = (uint8_t)((v >> 8) & 0xffu);
    p[7] = (uint8_t)(v & 0xffu);
}

static SummaCidr__U128 summa_cidr__u128_from_addr(const SummaIpAddr* a) {
    if (a->family == SUMMA_IP_V4) {
        return (SummaCidr__U128){.hi = 0u, .lo = (uint64_t)summa_cidr__rd_be32(a->bytes)};
    }
    return (SummaCidr__U128){.hi = summa_cidr__rd_be64(a->bytes), .lo = summa_cidr__rd_be64(a->bytes + 8u)};
}

static SummaIpAddr summa_cidr__u128_to_addr(SummaCidr__U128 v, SummaIpFamily fam) {
    SummaIpAddr out;
    memset(&out, 0, sizeof(out));
    out.family = fam;
    if (fam == SUMMA_IP_V4) {
        summa_cidr__wr_be32(out.bytes, (uint32_t)(v.lo & 0xffffffffull));
    } else {
        summa_cidr__wr_be64(out.bytes, v.hi);
        summa_cidr__wr_be64(out.bytes + 8u, v.lo);
    }
    return out;
}

static int summa_cidr__u128_cmp(SummaCidr__U128 a, SummaCidr__U128 b) {
    if (a.hi != b.hi) {
        return a.hi < b.hi ? -1 : 1;
    }
    if (a.lo != b.lo) {
        return a.lo < b.lo ? -1 : 1;
    }
    return 0;
}

static bool summa_cidr__u128_eq(SummaCidr__U128 a, SummaCidr__U128 b) {
    return a.hi == b.hi && a.lo == b.lo;
}

static SummaCidr__U128 summa_cidr__u128_add(SummaCidr__U128 a, SummaCidr__U128 b, bool* out_ovf) {
    uint64_t lo    = a.lo + b.lo;
    uint64_t carry = (lo < a.lo) ? 1u : 0u;
    uint64_t hi1   = a.hi + b.hi;
    bool     ovf   = (hi1 < a.hi);
    uint64_t hi    = hi1 + carry;
    if (hi < hi1) {
        ovf = true;
    }
    if (out_ovf) {
        *out_ovf = ovf;
    }
    return (SummaCidr__U128){.hi = hi, .lo = lo};
}

static SummaCidr__U128 summa_cidr__u128_sub(SummaCidr__U128 a, SummaCidr__U128 b, bool* out_udf) {
    uint64_t borrow = (a.lo < b.lo) ? 1u : 0u;
    uint64_t lo     = a.lo - b.lo;
    uint64_t hi1    = a.hi - b.hi;
    bool     udf    = (a.hi < b.hi);
    uint64_t hi     = hi1 - borrow;
    if (hi1 < borrow) {
        udf = true;
    }
    if (out_udf) {
        *out_udf = udf;
    }
    return (SummaCidr__U128){.hi = hi, .lo = lo};
}

static SummaCidr__U128 summa_cidr__u128_bit(unsigned bit_pos) {
    if (bit_pos < 64u) {
        return (SummaCidr__U128){.hi = 0u, .lo = 1ull << bit_pos};
    }
    if (bit_pos < 128u) {
        return (SummaCidr__U128){.hi = 1ull << (bit_pos - 64u), .lo = 0u};
    }
    return (SummaCidr__U128){.hi = 0u, .lo = 0u};
}

static unsigned summa_cidr__u64_ctz(uint64_t v) {
    unsigned n = 0u;
    while ((v & 1ull) == 0ull && n < 64u) {
        v >>= 1u;
        ++n;
    }
    return n;
}

static unsigned summa_cidr__u128_ctz(SummaCidr__U128 v) {
    if (v.lo != 0u) {
        return summa_cidr__u64_ctz(v.lo);
    }
    if (v.hi != 0u) {
        return 64u + summa_cidr__u64_ctz(v.hi);
    }
    return 128u;
}

static unsigned summa_cidr__u64_bitlen(uint64_t v) {
    unsigned n = 0u;
    while (v != 0u) {
        v >>= 1u;
        ++n;
    }
    return n;
}

static unsigned summa_cidr__u128_bitlen(SummaCidr__U128 v) {
    if (v.hi != 0u) {
        return 64u + summa_cidr__u64_bitlen(v.hi);
    }
    return summa_cidr__u64_bitlen(v.lo);
}

static SummaCidr__U128 summa_cidr__u128_netmask(SummaIpFamily fam, uint8_t prefix_len) {
    if (fam == SUMMA_IP_V4) {
        if (prefix_len == 0u) {
            return (SummaCidr__U128){0u, 0u};
        }
        if (prefix_len >= 32u) {
            return (SummaCidr__U128){0u, 0xffffffffull};
        }
        uint32_t m = (~0u) << (32u - prefix_len);
        return (SummaCidr__U128){0u, (uint64_t)m};
    }
    if (prefix_len == 0u) {
        return (SummaCidr__U128){0u, 0u};
    }
    if (prefix_len < 64u) {
        return (SummaCidr__U128){(~0ull) << (64u - prefix_len), 0u};
    }
    if (prefix_len == 64u) {
        return (SummaCidr__U128){~0ull, 0u};
    }
    if (prefix_len < 128u) {
        return (SummaCidr__U128){~0ull, (~0ull) << (128u - prefix_len)};
    }
    return (SummaCidr__U128){~0ull, ~0ull};
}

static SummaCidr__U128 summa_cidr__u128_hostmask(SummaIpFamily fam, uint8_t prefix_len) {
    SummaCidr__U128 nm = summa_cidr__u128_netmask(fam, prefix_len);
    if (fam == SUMMA_IP_V4) {
        return (SummaCidr__U128){0u, (~nm.lo) & 0xffffffffull};
    }
    return (SummaCidr__U128){~nm.hi, ~nm.lo};
}

static uint8_t summa_cidr__max_bits(SummaIpFamily fam) {
    return fam == SUMMA_IP_V4 ? 32u : 128u;
}

static SummaCidr__U128 summa_cidr__max_val(SummaIpFamily fam) {
    return fam == SUMMA_IP_V4 ? (SummaCidr__U128){0u, 0xffffffffull} : (SummaCidr__U128){~0ull, ~0ull};
}

static SummaCidr__U128 summa_cidr__mask_addr(SummaCidr__U128 v, SummaIpFamily fam, uint8_t prefix_len) {
    SummaCidr__U128 nm = summa_cidr__u128_netmask(fam, prefix_len);
    return (SummaCidr__U128){v.hi & nm.hi, v.lo & nm.lo};
}

/* ── IPv4 & IPv6 Parsing ──────────────────────────────────────────────────── */

static int summa_cidr__hex_val(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return 10 + (c - 'a');
    }
    if (c >= 'A' && c <= 'F') {
        return 10 + (c - 'A');
    }
    return -1;
}

static bool summa_cidr__parse_v4_bytes(const char* s, size_t len, uint8_t out[4]) {
    size_t pos = 0u;
    for (int oct = 0; oct < 4; ++oct) {
        if (pos >= len) {
            return false;
        }
        size_t start = pos;
        int    val   = 0;
        while (pos < len && s[pos] >= '0' && s[pos] <= '9') {
            val = val * 10 + (s[pos] - '0');
            if (val > 255) {
                return false;
            }
            ++pos;
        }
        size_t dlen = pos - start;
        if (dlen == 0u || (dlen > 1u && s[start] == '0')) {
            return false;
        }
        out[oct] = (uint8_t)val;
        if (oct < 3) {
            if (pos >= len || s[pos] != '.') {
                return false;
            }
            ++pos;
        }
    }
    return pos == len;
}

static bool summa_cidr__parse_v6_bytes(const char* s, size_t len, uint8_t out[16]) {
    if (len < 2u) {
        return false;
    }
    uint16_t left[8]     = {0};
    uint16_t right[8]    = {0};
    size_t   left_count  = 0u;
    size_t   right_count = 0u;
    bool     has_dc      = false;
    size_t   pos         = 0u;

    if (s[0] == ':' && s[1] == ':') {
        has_dc = true;
        pos    = 2u;
        if (pos == len) {
            memset(out, 0, 16u);
            return true;
        }
        if (s[pos] == ':') {
            return false;
        }
    } else if (s[0] == ':') {
        return false;
    }

    while (pos < len) {
        size_t   gstart  = pos;
        uint32_t gval    = 0u;
        size_t   digits  = 0u;
        bool     saw_dot = false;
        while (pos < len && s[pos] != ':') {
            if (s[pos] == '.') {
                saw_dot = true;
                break;
            }
            int hv = summa_cidr__hex_val(s[pos]);
            if (hv < 0 || digits >= 4u) {
                return false;
            }
            gval = (gval << 4) | (uint32_t)hv;
            ++digits;
            ++pos;
        }
        if (saw_dot) {
            uint8_t v4[4];
            if (!summa_cidr__parse_v4_bytes(s + gstart, len - gstart, v4)) {
                return false;
            }
            uint16_t hi16 = (uint16_t)(((uint16_t)v4[0] << 8) | v4[1]);
            uint16_t lo16 = (uint16_t)(((uint16_t)v4[2] << 8) | v4[3]);
            if (has_dc) {
                if (right_count + 2u > 8u) {
                    return false;
                }
                right[right_count++] = hi16;
                right[right_count++] = lo16;
            } else {
                if (left_count + 2u > 8u) {
                    return false;
                }
                left[left_count++] = hi16;
                left[left_count++] = lo16;
            }
            pos = len;
            break;
        }
        if (digits == 0u) {
            return false;
        }
        if (has_dc) {
            if (right_count >= 8u) {
                return false;
            }
            right[right_count++] = (uint16_t)gval;
        } else {
            if (left_count >= 8u) {
                return false;
            }
            left[left_count++] = (uint16_t)gval;
        }

        if (pos == len) {
            break;
        }
        /* s[pos] == ':' */
        ++pos;
        if (pos == len) {
            return false; /* trailing single ':' */
        }
        if (s[pos] == ':') {
            if (has_dc) {
                return false; /* second '::' */
            }
            has_dc = true;
            ++pos;
            if (pos < len && s[pos] == ':') {
                return false; /* ':::' */
            }
        }
    }

    uint16_t groups[8] = {0};
    if (has_dc) {
        if (left_count + right_count >= 8u) {
            return false;
        }
        for (size_t i = 0u; i < left_count; ++i) {
            groups[i] = left[i];
        }
        for (size_t i = 0u; i < right_count; ++i) {
            groups[8u - right_count + i] = right[i];
        }
    } else {
        if (left_count != 8u) {
            return false;
        }
        for (size_t i = 0u; i < 8u; ++i) {
            groups[i] = left[i];
        }
    }

    for (size_t i = 0u; i < 8u; ++i) {
        out[i * 2u]      = (uint8_t)(groups[i] >> 8);
        out[i * 2u + 1u] = (uint8_t)(groups[i] & 0xffu);
    }
    return true;
}

SummaCidrStatus summa_ip_parse(const char* str, size_t len, SummaIpAddr* out) {
    if (!str || !out || len == 0u) {
        return SUMMA_CIDR_ERR_INVALID_ADDR;
    }
    memset(out, 0, sizeof(*out));
    if (memchr(str, ':', len) != nullptr) {
        if (!summa_cidr__parse_v6_bytes(str, len, out->bytes)) {
            return SUMMA_CIDR_ERR_INVALID_ADDR;
        }
        out->family = SUMMA_IP_V6;
        return SUMMA_CIDR_OK;
    }
    if (!summa_cidr__parse_v4_bytes(str, len, out->bytes)) {
        return SUMMA_CIDR_ERR_INVALID_ADDR;
    }
    out->family = SUMMA_IP_V4;
    return SUMMA_CIDR_OK;
}

SummaCidrStatus summa_ip_parse_cstr(const char* str, SummaIpAddr* out) {
    if (!str) {
        return SUMMA_CIDR_ERR_INVALID_ADDR;
    }
    return summa_ip_parse(str, strlen(str), out);
}

SummaCidrStatus summa_ip_format(const SummaIpAddr* addr, char* out_buf, size_t out_cap, size_t* out_len) {
    if (!addr || (addr->family != SUMMA_IP_V4 && addr->family != SUMMA_IP_V6)) {
        return SUMMA_CIDR_ERR_INVALID_ARG;
    }
    char tmp[64];
    int  n = 0;

    if (addr->family == SUMMA_IP_V4) {
        n = snprintf(tmp, sizeof(tmp), "%u.%u.%u.%u", addr->bytes[0], addr->bytes[1], addr->bytes[2], addr->bytes[3]);
    } else {
        SummaIpAddr mapped_v4;
        if (summa_ip_is_v4_mapped(addr, &mapped_v4)) {
            n = snprintf(tmp,
                         sizeof(tmp),
                         "::ffff:%u.%u.%u.%u",
                         mapped_v4.bytes[0],
                         mapped_v4.bytes[1],
                         mapped_v4.bytes[2],
                         mapped_v4.bytes[3]);
        } else {
            uint16_t g[8];
            for (size_t i = 0u; i < 8u; ++i) {
                g[i] = (uint16_t)(((uint16_t)addr->bytes[i * 2u] << 8) | addr->bytes[i * 2u + 1u]);
            }
            /* RFC 5952: longest run of >= 2 zero hextets, ties break leftmost */
            size_t best_start = 8u;
            size_t best_len   = 0u;
            size_t i          = 0u;
            while (i < 8u) {
                if (g[i] == 0u) {
                    size_t j = i;
                    while (j < 8u && g[j] == 0u) {
                        ++j;
                    }
                    if (j - i >= 2u && j - i > best_len) {
                        best_start = i;
                        best_len   = j - i;
                    }
                    i = j;
                } else {
                    ++i;
                }
            }

            size_t pos = 0u;
            i          = 0u;
            while (i < 8u) {
                if (i == best_start) {
                    tmp[pos++] = ':';
                    tmp[pos++] = ':';
                    i += best_len;
                    continue;
                }
                if (i > 0u && i != best_start + best_len) {
                    tmp[pos++] = ':';
                }
                pos += (size_t)snprintf(tmp + pos, sizeof(tmp) - pos, "%x", (unsigned)g[i]);
                ++i;
            }
            tmp[pos] = '\0';
            n        = (int)pos;
        }
    }

    size_t slen = n > 0 ? (size_t)n : 0u;
    if (out_len) {
        *out_len = slen;
    }
    if (!out_buf || out_cap < slen + 1u) {
        return SUMMA_CIDR_ERR_BUFFER_TOO_SMALL;
    }
    memcpy(out_buf, tmp, slen + 1u);
    return SUMMA_CIDR_OK;
}

int summa_ip_compare(const SummaIpAddr* a, const SummaIpAddr* b) {
    if (!a || !b) {
        return 0;
    }
    if (a->family != b->family) {
        return a->family < b->family ? -1 : 1;
    }
    size_t n = a->family == SUMMA_IP_V4 ? 4u : 16u;
    return memcmp(a->bytes, b->bytes, n);
}

bool summa_ip_equal(const SummaIpAddr* a, const SummaIpAddr* b) {
    return a && b && a->family == b->family && summa_ip_compare(a, b) == 0;
}

SummaCidrStatus summa_ip_add(const SummaIpAddr* addr, uint64_t delta, SummaIpAddr* out, bool* out_overflow) {
    if (!addr || !out) {
        return SUMMA_CIDR_ERR_INVALID_ARG;
    }
    bool            ovf = false;
    SummaCidr__U128 v   = summa_cidr__u128_add(summa_cidr__u128_from_addr(addr), (SummaCidr__U128){0u, delta}, &ovf);
    if (addr->family == SUMMA_IP_V4 && (v.hi != 0u || v.lo > 0xffffffffull)) {
        ovf = true;
    }
    *out = summa_cidr__u128_to_addr(v, addr->family);
    if (out_overflow) {
        *out_overflow = ovf;
    }
    return SUMMA_CIDR_OK;
}

SummaCidrStatus summa_ip_sub(const SummaIpAddr* addr, uint64_t delta, SummaIpAddr* out, bool* out_underflow) {
    if (!addr || !out) {
        return SUMMA_CIDR_ERR_INVALID_ARG;
    }
    bool            udf = false;
    SummaCidr__U128 v   = summa_cidr__u128_sub(summa_cidr__u128_from_addr(addr), (SummaCidr__U128){0u, delta}, &udf);
    *out                = summa_cidr__u128_to_addr(v, addr->family);
    if (out_underflow) {
        *out_underflow = udf;
    }
    return SUMMA_CIDR_OK;
}

SummaIpAddr summa_ip_to_v6_mapped(const SummaIpAddr* v4) {
    SummaIpAddr out;
    memset(&out, 0, sizeof(out));
    out.family    = SUMMA_IP_V6;
    out.bytes[10] = 0xffu;
    out.bytes[11] = 0xffu;
    if (v4) {
        memcpy(out.bytes + 12u, v4->bytes, 4u);
    }
    return out;
}

bool summa_ip_is_v4_mapped(const SummaIpAddr* addr, SummaIpAddr* out_v4) {
    if (!addr || addr->family != SUMMA_IP_V6) {
        return false;
    }
    for (size_t i = 0u; i < 10u; ++i) {
        if (addr->bytes[i] != 0u) {
            return false;
        }
    }
    if (addr->bytes[10] != 0xffu || addr->bytes[11] != 0xffu) {
        return false;
    }
    if (out_v4) {
        memset(out_v4, 0, sizeof(*out_v4));
        out_v4->family = SUMMA_IP_V4;
        memcpy(out_v4->bytes, addr->bytes + 12u, 4u);
    }
    return true;
}

/* ── Address Classification ───────────────────────────────────────────────── */

bool summa_ip_is_unspecified(const SummaIpAddr* a) {
    if (!a) {
        return false;
    }
    SummaCidr__U128 v = summa_cidr__u128_from_addr(a);
    return v.hi == 0u && v.lo == 0u;
}

bool summa_ip_is_loopback(const SummaIpAddr* a) {
    if (!a) {
        return false;
    }
    if (a->family == SUMMA_IP_V4) {
        return a->bytes[0] == 127u;
    }
    SummaCidr__U128 v = summa_cidr__u128_from_addr(a);
    return v.hi == 0u && v.lo == 1u;
}

bool summa_ip_is_private(const SummaIpAddr* a) {
    if (!a) {
        return false;
    }
    if (a->family == SUMMA_IP_V4) {
        return a->bytes[0] == 10u || (a->bytes[0] == 172u && a->bytes[1] >= 16u && a->bytes[1] <= 31u) ||
               (a->bytes[0] == 192u && a->bytes[1] == 168u);
    }
    return (a->bytes[0] & 0xfeu) == 0xfcu; /* fc00::/7 */
}

bool summa_ip_is_link_local(const SummaIpAddr* a) {
    if (!a) {
        return false;
    }
    if (a->family == SUMMA_IP_V4) {
        return a->bytes[0] == 169u && a->bytes[1] == 254u;
    }
    return a->bytes[0] == 0xfeu && (a->bytes[1] & 0xc0u) == 0x80u; /* fe80::/10 */
}

bool summa_ip_is_multicast(const SummaIpAddr* a) {
    if (!a) {
        return false;
    }
    if (a->family == SUMMA_IP_V4) {
        return (a->bytes[0] & 0xf0u) == 224u;
    }
    return a->bytes[0] == 0xffu;
}

bool summa_ip_is_cgnat(const SummaIpAddr* a) {
    return a && a->family == SUMMA_IP_V4 && a->bytes[0] == 100u && (a->bytes[1] & 0xc0u) == 64u;
}

bool summa_ip_is_documentation(const SummaIpAddr* a) {
    if (!a) {
        return false;
    }
    if (a->family == SUMMA_IP_V4) {
        return (a->bytes[0] == 192u && a->bytes[1] == 0u && a->bytes[2] == 2u) ||
               (a->bytes[0] == 198u && a->bytes[1] == 51u && a->bytes[2] == 100u) ||
               (a->bytes[0] == 203u && a->bytes[1] == 0u && a->bytes[2] == 113u);
    }
    return a->bytes[0] == 0x20u && a->bytes[1] == 0x01u && a->bytes[2] == 0x0du && a->bytes[3] == 0xb8u;
}

bool summa_ip_is_global_unicast(const SummaIpAddr* a) {
    if (!a) {
        return false;
    }
    if (summa_ip_is_unspecified(a) || summa_ip_is_loopback(a) || summa_ip_is_private(a) || summa_ip_is_link_local(a) ||
        summa_ip_is_multicast(a) || summa_ip_is_cgnat(a) || summa_ip_is_documentation(a)) {
        return false;
    }
    if (a->family == SUMMA_IP_V4) {
        if (a->bytes[0] == 0u || a->bytes[0] >= 240u) {
            return false;
        }
        return true;
    }
    if (summa_ip_is_v4_mapped(a, nullptr)) {
        return false;
    }
    return true;
}

/* ── CIDR Operations & Subnet Algebra ─────────────────────────────────────── */

SummaCidrStatus summa_cidr_parse(const char* str, size_t len, bool strict_host_bits, SummaCidr* out) {
    if (!str || !out || len == 0u) {
        return SUMMA_CIDR_ERR_INVALID_ARG;
    }
    const char* slash = (const char*)memchr(str, '/', len);
    if (!slash) {
        return SUMMA_CIDR_ERR_INVALID_PREFIX;
    }
    size_t          alen = (size_t)(slash - str);
    size_t          plen = len - alen - 1u;
    const char*     pstr = slash + 1;
    SummaIpAddr     addr;
    SummaCidrStatus st = summa_ip_parse(str, alen, &addr);
    if (st != SUMMA_CIDR_OK) {
        return st;
    }
    if (plen == 0u || (plen > 1u && pstr[0] == '0')) {
        return SUMMA_CIDR_ERR_INVALID_PREFIX;
    }
    uint32_t prefix = 0u;
    for (size_t i = 0u; i < plen; ++i) {
        if (pstr[i] < '0' || pstr[i] > '9') {
            return SUMMA_CIDR_ERR_INVALID_PREFIX;
        }
        prefix = prefix * 10u + (uint32_t)(pstr[i] - '0');
        if (prefix > 128u) {
            return SUMMA_CIDR_ERR_INVALID_PREFIX;
        }
    }
    if (prefix > summa_cidr__max_bits(addr.family)) {
        return SUMMA_CIDR_ERR_INVALID_PREFIX;
    }
    SummaCidr__U128 raw    = summa_cidr__u128_from_addr(&addr);
    SummaCidr__U128 masked = summa_cidr__mask_addr(raw, addr.family, (uint8_t)prefix);
    if (strict_host_bits && !summa_cidr__u128_eq(raw, masked)) {
        return SUMMA_CIDR_ERR_INVALID_PREFIX;
    }
    out->addr       = summa_cidr__u128_to_addr(masked, addr.family);
    out->prefix_len = (uint8_t)prefix;
    return SUMMA_CIDR_OK;
}

SummaCidrStatus summa_cidr_parse_cstr(const char* str, bool strict_host_bits, SummaCidr* out) {
    if (!str) {
        return SUMMA_CIDR_ERR_INVALID_ARG;
    }
    return summa_cidr_parse(str, strlen(str), strict_host_bits, out);
}

SummaCidrStatus summa_cidr_format(const SummaCidr* cidr, char* out_buf, size_t out_cap, size_t* out_len) {
    if (!cidr || (cidr->addr.family != SUMMA_IP_V4 && cidr->addr.family != SUMMA_IP_V6)) {
        return SUMMA_CIDR_ERR_INVALID_ARG;
    }
    char            ipbuf[64];
    size_t          iplen = 0u;
    SummaCidrStatus st    = summa_ip_format(&cidr->addr, ipbuf, sizeof(ipbuf), &iplen);
    if (st != SUMMA_CIDR_OK) {
        return st;
    }
    char   tmp[80];
    int    n  = snprintf(tmp, sizeof(tmp), "%.48s/%u", ipbuf, (unsigned)cidr->prefix_len);
    size_t sl = n > 0 ? (size_t)n : 0u;
    if (out_len) {
        *out_len = sl;
    }
    if (!out_buf || out_cap < sl + 1u) {
        return SUMMA_CIDR_ERR_BUFFER_TOO_SMALL;
    }
    memcpy(out_buf, tmp, sl + 1u);
    return SUMMA_CIDR_OK;
}

SummaCidr summa_cidr_network(const SummaCidr* cidr) {
    SummaCidr       out = *cidr;
    SummaCidr__U128 masked =
        summa_cidr__mask_addr(summa_cidr__u128_from_addr(&cidr->addr), cidr->addr.family, cidr->prefix_len);
    out.addr = summa_cidr__u128_to_addr(masked, cidr->addr.family);
    return out;
}

SummaIpAddr summa_cidr_first_addr(const SummaCidr* cidr) {
    return summa_cidr_network(cidr).addr;
}

SummaIpAddr summa_cidr_last_addr(const SummaCidr* cidr) {
    SummaCidr__U128 net =
        summa_cidr__mask_addr(summa_cidr__u128_from_addr(&cidr->addr), cidr->addr.family, cidr->prefix_len);
    SummaCidr__U128 hm = summa_cidr__u128_hostmask(cidr->addr.family, cidr->prefix_len);
    return summa_cidr__u128_to_addr((SummaCidr__U128){net.hi | hm.hi, net.lo | hm.lo}, cidr->addr.family);
}

SummaIpAddr summa_cidr_netmask(SummaIpFamily family, uint8_t prefix_len) {
    return summa_cidr__u128_to_addr(summa_cidr__u128_netmask(family, prefix_len), family);
}

bool summa_cidr_contains_ip(const SummaCidr* cidr, const SummaIpAddr* addr) {
    if (!cidr || !addr || cidr->addr.family != addr->family) {
        return false;
    }
    SummaCidr__U128 n =
        summa_cidr__mask_addr(summa_cidr__u128_from_addr(&cidr->addr), cidr->addr.family, cidr->prefix_len);
    SummaCidr__U128 a = summa_cidr__mask_addr(summa_cidr__u128_from_addr(addr), addr->family, cidr->prefix_len);
    return summa_cidr__u128_eq(n, a);
}

bool summa_cidr_contains_cidr(const SummaCidr* outer, const SummaCidr* inner) {
    if (!outer || !inner || outer->addr.family != inner->addr.family) {
        return false;
    }
    if (inner->prefix_len < outer->prefix_len) {
        return false;
    }
    return summa_cidr_contains_ip(outer, &inner->addr);
}

bool summa_cidr_overlaps(const SummaCidr* a, const SummaCidr* b) {
    return summa_cidr_contains_cidr(a, b) || summa_cidr_contains_cidr(b, a);
}

bool summa_cidr_equal(const SummaCidr* a, const SummaCidr* b) {
    if (!a || !b || a->addr.family != b->addr.family || a->prefix_len != b->prefix_len) {
        return false;
    }
    SummaCidr na = summa_cidr_network(a);
    SummaCidr nb = summa_cidr_network(b);
    return summa_ip_equal(&na.addr, &nb.addr);
}

int summa_cidr_compare(const SummaCidr* a, const SummaCidr* b) {
    if (a->addr.family != b->addr.family) {
        return a->addr.family < b->addr.family ? -1 : 1;
    }
    SummaCidr na  = summa_cidr_network(a);
    SummaCidr nb  = summa_cidr_network(b);
    int       cmp = summa_ip_compare(&na.addr, &nb.addr);
    if (cmp != 0) {
        return cmp;
    }
    if (a->prefix_len != b->prefix_len) {
        return a->prefix_len < b->prefix_len ? -1 : 1;
    }
    return 0;
}

static int summa_cidr__qsort_cmp(const void* a, const void* b) {
    return summa_cidr_compare((const SummaCidr*)a, (const SummaCidr*)b);
}

SummaCidrStatus summa_cidr_supernet(const SummaCidr* cidr, uint8_t new_prefix_len, SummaCidr* out) {
    if (!cidr || !out || new_prefix_len > cidr->prefix_len) {
        return SUMMA_CIDR_ERR_INVALID_PREFIX;
    }
    SummaCidr__U128 masked =
        summa_cidr__mask_addr(summa_cidr__u128_from_addr(&cidr->addr), cidr->addr.family, new_prefix_len);
    out->addr       = summa_cidr__u128_to_addr(masked, cidr->addr.family);
    out->prefix_len = new_prefix_len;
    return SUMMA_CIDR_OK;
}

SummaCidrStatus summa_cidr_split(const SummaCidr* cidr, uint8_t new_prefix_len, SummaCidrList* out) {
    if (!out) {
        return SUMMA_CIDR_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    if (!cidr) {
        return SUMMA_CIDR_ERR_INVALID_ARG;
    }
    uint8_t max_b = summa_cidr__max_bits(cidr->addr.family);
    if (new_prefix_len < cidr->prefix_len || new_prefix_len > max_b) {
        return SUMMA_CIDR_ERR_INVALID_PREFIX;
    }
    unsigned diff = (unsigned)(new_prefix_len - cidr->prefix_len);
    if (diff > SUMMA_CIDR__MAX_SPLIT_BITS) {
        return SUMMA_CIDR_ERR_INVALID_PREFIX;
    }
    size_t count = (size_t)1u << diff;
    out->items   = (SummaCidr*)malloc(count * sizeof(SummaCidr));
    if (!out->items) {
        return SUMMA_CIDR_ERR_OUT_OF_MEMORY;
    }
    out->cap = count;
    SummaCidr__U128 base =
        summa_cidr__mask_addr(summa_cidr__u128_from_addr(&cidr->addr), cidr->addr.family, cidr->prefix_len);
    SummaCidr__U128 step = summa_cidr__u128_bit((unsigned)(max_b - new_prefix_len));
    SummaCidr__U128 cur  = base;
    for (size_t i = 0u; i < count; ++i) {
        out->items[i].addr       = summa_cidr__u128_to_addr(cur, cidr->addr.family);
        out->items[i].prefix_len = new_prefix_len;
        out->count += 1u;
        cur = summa_cidr__u128_add(cur, step, nullptr);
    }
    return SUMMA_CIDR_OK;
}

SummaCidrStatus summa_cidr_range_to_cidrs(const SummaIpAddr* start, const SummaIpAddr* end, SummaCidrList* out) {
    if (!out) {
        return SUMMA_CIDR_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    if (!start || !end) {
        return SUMMA_CIDR_ERR_INVALID_ARG;
    }
    if (start->family != end->family) {
        return SUMMA_CIDR_ERR_FAMILY_MISMATCH;
    }
    if (summa_ip_compare(start, end) > 0) {
        return SUMMA_CIDR_ERR_INVALID_ARG;
    }

    SummaIpFamily   fam    = start->family;
    uint8_t         max_b  = summa_cidr__max_bits(fam);
    SummaCidr__U128 max_v  = summa_cidr__max_val(fam);
    SummaCidr__U128 zero_v = {0u, 0u};
    SummaCidr__U128 cur    = summa_cidr__u128_from_addr(start);
    SummaCidr__U128 hi     = summa_cidr__u128_from_addr(end);

    for (;;) {
        if (summa_cidr__u128_eq(cur, zero_v) && summa_cidr__u128_eq(hi, max_v)) {
            SummaCidr full = {.addr = summa_cidr__u128_to_addr(zero_v, fam), .prefix_len = 0u};
            if (!summa_cidr__list_push(out, full)) {
                summa_cidr_list_free(out);
                return SUMMA_CIDR_ERR_OUT_OF_MEMORY;
            }
            break;
        }
        unsigned        tz        = summa_cidr__u128_eq(cur, zero_v) ? max_b : summa_cidr__u128_ctz(cur);
        unsigned        max_align = tz > max_b ? max_b : tz;
        SummaCidr__U128 diff      = summa_cidr__u128_sub(hi, cur, nullptr);
        SummaCidr__U128 rem       = summa_cidr__u128_add(diff, (SummaCidr__U128){0u, 1u}, nullptr);
        unsigned        blen      = summa_cidr__u128_bitlen(rem);
        unsigned        max_size  = blen > 0u ? (blen - 1u) : 0u;
        unsigned        bits      = max_align < max_size ? max_align : max_size;
        uint8_t         plen      = (uint8_t)(max_b - bits);
        SummaCidr       item      = {.addr = summa_cidr__u128_to_addr(cur, fam), .prefix_len = plen};
        if (!summa_cidr__list_push(out, item)) {
            summa_cidr_list_free(out);
            return SUMMA_CIDR_ERR_OUT_OF_MEMORY;
        }
        bool            ovf  = false;
        SummaCidr__U128 step = summa_cidr__u128_bit(bits);
        cur                  = summa_cidr__u128_add(cur, step, &ovf);
        if (ovf || (fam == SUMMA_IP_V4 && cur.lo > 0xffffffffull) || summa_cidr__u128_cmp(cur, hi) > 0) {
            break;
        }
    }
    return SUMMA_CIDR_OK;
}

SummaCidrStatus summa_cidr_coalesce(const SummaCidr* cidrs, size_t count, SummaCidrList* out) {
    if (!out) {
        return SUMMA_CIDR_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    if (count == 0u) {
        return SUMMA_CIDR_OK;
    }
    if (!cidrs) {
        return SUMMA_CIDR_ERR_INVALID_ARG;
    }
    SummaCidr* sorted = (SummaCidr*)malloc(count * sizeof(SummaCidr));
    if (!sorted) {
        return SUMMA_CIDR_ERR_OUT_OF_MEMORY;
    }
    for (size_t i = 0u; i < count; ++i) {
        sorted[i] = summa_cidr_network(&cidrs[i]);
    }
    qsort(sorted, count, sizeof(SummaCidr), summa_cidr__qsort_cmp);

    for (size_t i = 0u; i < count; ++i) {
        SummaCidr cur = sorted[i];
        if (out->count > 0u && summa_cidr_contains_cidr(&out->items[out->count - 1u], &cur)) {
            continue;
        }
        if (!summa_cidr__list_push(out, cur)) {
            free(sorted);
            summa_cidr_list_free(out);
            return SUMMA_CIDR_ERR_OUT_OF_MEMORY;
        }
        while (out->count >= 2u) {
            SummaCidr* a = &out->items[out->count - 2u];
            SummaCidr* b = &out->items[out->count - 1u];
            if (a->addr.family != b->addr.family || a->prefix_len != b->prefix_len || a->prefix_len == 0u) {
                break;
            }
            uint8_t         pp = (uint8_t)(a->prefix_len - 1u);
            SummaCidr__U128 pa = summa_cidr__mask_addr(summa_cidr__u128_from_addr(&a->addr), a->addr.family, pp);
            SummaCidr__U128 pb = summa_cidr__mask_addr(summa_cidr__u128_from_addr(&b->addr), b->addr.family, pp);
            if (!summa_cidr__u128_eq(pa, pb)) {
                break;
            }
            a->addr       = summa_cidr__u128_to_addr(pa, a->addr.family);
            a->prefix_len = pp;
            out->count -= 1u;
        }
    }
    free(sorted);
    return SUMMA_CIDR_OK;
}

SummaCidrStatus summa_cidr_exclude(const SummaCidr* base, const SummaCidr* remove, SummaCidrList* out) {
    if (!out) {
        return SUMMA_CIDR_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    if (!base || !remove) {
        return SUMMA_CIDR_ERR_INVALID_ARG;
    }
    if (base->addr.family != remove->addr.family) {
        return SUMMA_CIDR_ERR_FAMILY_MISMATCH;
    }
    SummaCidr b = summa_cidr_network(base);
    SummaCidr r = summa_cidr_network(remove);
    if (!summa_cidr_overlaps(&b, &r)) {
        if (!summa_cidr__list_push(out, b)) {
            return SUMMA_CIDR_ERR_OUT_OF_MEMORY;
        }
        return SUMMA_CIDR_OK;
    }
    if (summa_cidr_contains_cidr(&r, &b)) {
        return SUMMA_CIDR_OK;
    }

    uint8_t   max_b = summa_cidr__max_bits(b.addr.family);
    SummaCidr cur   = b;
    while (cur.prefix_len < r.prefix_len) {
        uint8_t         np    = (uint8_t)(cur.prefix_len + 1u);
        SummaCidr__U128 lv    = summa_cidr__u128_from_addr(&cur.addr);
        SummaCidr__U128 rv    = summa_cidr__u128_add(lv, summa_cidr__u128_bit((unsigned)(max_b - np)), nullptr);
        SummaCidr       left  = {.addr = cur.addr, .prefix_len = np};
        SummaCidr       right = {.addr = summa_cidr__u128_to_addr(rv, b.addr.family), .prefix_len = np};
        if (summa_cidr_contains_cidr(&left, &r)) {
            if (!summa_cidr__list_push(out, right)) {
                summa_cidr_list_free(out);
                return SUMMA_CIDR_ERR_OUT_OF_MEMORY;
            }
            cur = left;
        } else {
            if (!summa_cidr__list_push(out, left)) {
                summa_cidr_list_free(out);
                return SUMMA_CIDR_ERR_OUT_OF_MEMORY;
            }
            cur = right;
        }
    }
    if (out->count > 1u) {
        qsort(out->items, out->count, sizeof(SummaCidr), summa_cidr__qsort_cmp);
    }
    return SUMMA_CIDR_OK;
}

bool summa_cidr_longest_match(const SummaCidr* table, size_t count, const SummaIpAddr* addr, size_t* out_index) {
    if (!table || !addr || count == 0u) {
        return false;
    }
    bool    found    = false;
    size_t  best_idx = 0u;
    uint8_t best_len = 0u;
    for (size_t i = 0u; i < count; ++i) {
        if (summa_cidr_contains_ip(&table[i], addr)) {
            if (!found || table[i].prefix_len > best_len) {
                found    = true;
                best_idx = i;
                best_len = table[i].prefix_len;
            }
        }
    }
    if (found && out_index) {
        *out_index = best_idx;
    }
    return found;
}

#endif /* SUMMA_CIDR_IMPLEMENTATION_ONCE */
#endif /* SUMMA_CIDR_IMPLEMENTATION */
