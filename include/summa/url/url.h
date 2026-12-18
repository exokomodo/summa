#ifndef SUMMA_URL_H
#define SUMMA_URL_H

/*
 * summa/url/url.h — Zero-dependency C23 RFC 3986 URI/URL parser, normalizer,
 *                   relative reference resolver, percent codec, and ordered
 *                   query-parameter builder.
 *
 * Pure ISO C23 standard library only.
 * Define SUMMA_URL_IMPLEMENTATION in exactly one translation unit before
 * including this header.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef struct SummaUrl {
    char*    scheme;
    bool     has_authority;
    char*    userinfo;
    char*    host;
    bool     is_ipv6;
    bool     has_port;
    uint16_t port;
    char*    path;
    bool     has_query;
    char*    query;
    bool     has_fragment;
    char*    fragment;
} SummaUrl;

typedef struct SummaUrlQueryParam {
    char* key;
    char* value;
} SummaUrlQueryParam;

typedef struct SummaUrlQuery {
    SummaUrlQueryParam* items;
    size_t              count;
    size_t              cap;
} SummaUrlQuery;

typedef enum SummaUrlEncodeMode {
    SUMMA_URL_ENCODE_COMPONENT = 0, /* unreserved only (A-Za-z0-9-._~), space -> %20 */
    SUMMA_URL_ENCODE_PATH,          /* unreserved + ! $ & ' ( ) * + , ; = : @ / */
    SUMMA_URL_ENCODE_QUERY,         /* unreserved only, space -> %20 */
    SUMMA_URL_ENCODE_QUERY_FORM,    /* application/x-www-form-urlencoded (space -> +) */
} SummaUrlEncodeMode;

/* ── Lifecycle & Comparison API ───────────────────────────────────────────── */

void summa_url_init(SummaUrl* u);
void summa_url_free(SummaUrl* u);
bool summa_url_clone(const SummaUrl* src, SummaUrl* dst);
bool summa_url_equals(const SummaUrl* a, const SummaUrl* b);

/* ── Parsing API (RFC 3986) ───────────────────────────────────────────────── */

/* `*out` must be zero-initialized (`{0}` or `summa_url_init`) or hold a
 * previously parsed `SummaUrl`. Only modified on success. */
bool summa_url_parse(const char* input, size_t len, SummaUrl* out);
bool summa_url_parse_cstr(const char* input, SummaUrl* out);
bool summa_url_parse_absolute(const char* input, size_t len, SummaUrl* out);

/* ── Formatting, Normalization, Resolution & Helpers ──────────────────────── */

char*    summa_url_format(const SummaUrl* u, size_t* out_len);
uint16_t summa_url_default_port(const char* scheme);
uint16_t summa_url_effective_port(const SummaUrl* u);
char*    summa_url_remove_dot_segments(const char* path, size_t len, size_t* out_len);
bool     summa_url_normalize(SummaUrl* u);
bool     summa_url_resolve(const SummaUrl* base, const SummaUrl* rel, SummaUrl* out);
char*    summa_url_resolve_cstr(const char* base_cstr, const char* rel_cstr, size_t* out_len);
char*    summa_url_origin(const SummaUrl* u, size_t* out_len);
bool     summa_url_userinfo_split(const SummaUrl* u, char** out_user, char** out_pass);

/* ── Percent-Encoding & Decoding API ──────────────────────────────────────── */

char* summa_url_percent_encode(const char* input, size_t len, SummaUrlEncodeMode mode, size_t* out_len);
bool  summa_url_percent_decode(const char* input, size_t len, bool plus_as_space, char** out_str, size_t* out_len);

/* ── Query Parameter Builder API ──────────────────────────────────────────── */

void        summa_url_query_init(SummaUrlQuery* q);
void        summa_url_query_free(SummaUrlQuery* q);
bool        summa_url_query_parse(const char* raw_query, size_t len, SummaUrlQuery* out);
const char* summa_url_query_get(const SummaUrlQuery* q, const char* key);
size_t      summa_url_query_get_all(const SummaUrlQuery* q, const char* key, const char** out_vals, size_t cap);
bool        summa_url_query_has(const SummaUrlQuery* q, const char* key);
bool        summa_url_query_append(SummaUrlQuery* q, const char* key, const char* value);
bool        summa_url_query_set(SummaUrlQuery* q, const char* key, const char* value);
size_t      summa_url_query_remove(SummaUrlQuery* q, const char* key);
char*       summa_url_query_encode(const SummaUrlQuery* q, size_t* out_len);
bool        summa_url_set_query(SummaUrl* u, const SummaUrlQuery* q);

#endif /* SUMMA_URL_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_URL_IMPLEMENTATION
#ifndef SUMMA_URL_IMPLEMENTATION_ONCE
#define SUMMA_URL_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Internal Helpers ─────────────────────────────────────────────────────── */

static char* summa_url__strdup_n(const char* s, size_t n) {
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (n > 0u && s)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static char* summa_url__strdup(const char* s) {
    return s ? summa_url__strdup_n(s, strlen(s)) : nullptr;
}

static bool summa_url__str_eq(const char* a, const char* b) {
    if (!a || !b)
        return a == b;
    return strcmp(a, b) == 0;
}

static bool summa_url__ci_eq(const char* a, const char* b) {
    if (!a || !b)
        return a == b;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static bool summa_url__is_unreserved(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.' ||
           c == '_' || c == '~';
}

static bool summa_url__is_subdelim(unsigned char c) {
    switch (c) {
    case '!':
    case '$':
    case '&':
    case '\'':
    case '(':
    case ')':
    case '*':
    case '+':
    case ',':
    case ';':
    case '=':
        return true;
    default:
        return false;
    }
}

static int summa_url__hex_val(char ch) {
    if (ch >= '0' && ch <= '9')
        return ch - '0';
    if (ch >= 'a' && ch <= 'f')
        return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F')
        return ch - 'A' + 10;
    return -1;
}

static bool summa_url__is_valid_scheme(const char* s, size_t n) {
    if (n == 0u)
        return false;
    unsigned char c0 = (unsigned char)s[0];
    if (!((c0 >= 'A' && c0 <= 'Z') || (c0 >= 'a' && c0 <= 'z')))
        return false;
    for (size_t i = 1u; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];
        bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '+' || c == '-' ||
                  c == '.';
        if (!ok)
            return false;
    }
    return true;
}

static bool summa_url__is_valid_ipv6_interior(const char* s, size_t n) {
    if (n == 0u)
        return false;
    for (size_t i = 0u; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];
        bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') || c == ':' || c == '.' ||
                  c == '%' || c == 'v' || c == 'V';
        if (!ok)
            return false;
    }
    return true;
}

static bool summa_url__parse_port(const char* s, size_t n, bool* out_has_port, uint16_t* out_port) {
    *out_has_port = false;
    *out_port     = 0u;
    if (n == 0u)
        return true;

    uint32_t acc = 0u;
    for (size_t i = 0u; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c < '0' || c > '9')
            return false;
        acc = acc * 10u + (uint32_t)(c - '0');
        if (acc > 65535u)
            return false;
    }
    *out_has_port = true;
    *out_port     = (uint16_t)acc;
    return true;
}

static void summa_url__lowercase_ascii(char* s) {
    if (!s)
        return;
    for (; *s; ++s) {
        if (*s >= 'A' && *s <= 'Z')
            *s = (char)(*s + ('a' - 'A'));
    }
}

static char* summa_url__normalize_pct(const char* s, bool lowercase_ascii) {
    static const char HEX_UPPER[] = "0123456789ABCDEF";
    if (!s)
        return nullptr;
    size_t len = strlen(s);
    char*  out = malloc(len + 1u);
    if (!out)
        return nullptr;

    size_t pos = 0u;
    for (size_t i = 0u; i < len;) {
        if (s[i] == '%' && i + 2u < len) {
            int hi = summa_url__hex_val(s[i + 1u]);
            int lo = summa_url__hex_val(s[i + 2u]);
            if (hi >= 0 && lo >= 0) {
                unsigned char dec = (unsigned char)(((unsigned)hi << 4u) | (unsigned)lo);
                if (summa_url__is_unreserved(dec)) {
                    if (lowercase_ascii && dec >= 'A' && dec <= 'Z')
                        dec = (unsigned char)(dec + ('a' - 'A'));
                    out[pos++] = (char)dec;
                } else {
                    out[pos++] = '%';
                    out[pos++] = HEX_UPPER[(unsigned)hi];
                    out[pos++] = HEX_UPPER[(unsigned)lo];
                }
                i += 3u;
                continue;
            }
        }
        unsigned char c = (unsigned char)s[i++];
        if (lowercase_ascii && c >= 'A' && c <= 'Z')
            c = (unsigned char)(c + ('a' - 'A'));
        out[pos++] = (char)c;
    }
    out[pos] = '\0';
    return out;
}

static bool summa_url__copy_authority(SummaUrl* dst, const SummaUrl* src) {
    dst->has_authority = src->has_authority;
    dst->is_ipv6       = src->is_ipv6;
    dst->has_port      = src->has_port;
    dst->port          = src->port;
    if (src->userinfo) {
        dst->userinfo = summa_url__strdup(src->userinfo);
        if (!dst->userinfo)
            return false;
    }
    if (src->host) {
        dst->host = summa_url__strdup(src->host);
        if (!dst->host)
            return false;
    }
    return true;
}

static bool summa_url__starts_with_n(const char* s, size_t n, const char* prefix, size_t plen) {
    return n >= plen && memcmp(s, prefix, plen) == 0;
}

static void summa_url__pop_segment(char* out, size_t* out_len) {
    while (*out_len > 0u && out[*out_len - 1u] != '/')
        (*out_len)--;
    if (*out_len > 0u && out[*out_len - 1u] == '/')
        (*out_len)--;
}

static char* summa_url__merge_paths(bool base_has_auth, const char* base_path, const char* rel_path) {
    size_t rlen = rel_path ? strlen(rel_path) : 0u;
    if (base_has_auth && (!base_path || base_path[0] == '\0')) {
        char* merged = malloc(1u + rlen + 1u);
        if (!merged)
            return nullptr;
        merged[0] = '/';
        if (rlen > 0u)
            memcpy(merged + 1u, rel_path, rlen);
        merged[1u + rlen] = '\0';
        return merged;
    }

    size_t prefix_len = 0u;
    if (base_path) {
        const char* last_slash = strrchr(base_path, '/');
        if (last_slash)
            prefix_len = (size_t)(last_slash - base_path) + 1u;
    }

    char* merged = malloc(prefix_len + rlen + 1u);
    if (!merged)
        return nullptr;
    if (prefix_len > 0u)
        memcpy(merged, base_path, prefix_len);
    if (rlen > 0u)
        memcpy(merged + prefix_len, rel_path, rlen);
    merged[prefix_len + rlen] = '\0';
    return merged;
}

/* ── Lifecycle & Comparison ───────────────────────────────────────────────── */

void summa_url_init(SummaUrl* u) {
    if (!u)
        return;
    memset(u, 0, sizeof(*u));
}

void summa_url_free(SummaUrl* u) {
    if (!u)
        return;
    free(u->scheme);
    free(u->userinfo);
    free(u->host);
    free(u->path);
    free(u->query);
    free(u->fragment);
    memset(u, 0, sizeof(*u));
}

bool summa_url_clone(const SummaUrl* src, SummaUrl* dst) {
    if (!src || !dst)
        return false;

    SummaUrl tmp = {0};
    if (src->scheme) {
        tmp.scheme = summa_url__strdup(src->scheme);
        if (!tmp.scheme)
            goto fail;
    }
    if (!summa_url__copy_authority(&tmp, src))
        goto fail;
    if (src->path) {
        tmp.path = summa_url__strdup(src->path);
        if (!tmp.path)
            goto fail;
    }
    tmp.has_query = src->has_query;
    if (src->query) {
        tmp.query = summa_url__strdup(src->query);
        if (!tmp.query)
            goto fail;
    }
    tmp.has_fragment = src->has_fragment;
    if (src->fragment) {
        tmp.fragment = summa_url__strdup(src->fragment);
        if (!tmp.fragment)
            goto fail;
    }

    summa_url_free(dst);
    *dst = tmp;
    return true;

fail:
    summa_url_free(&tmp);
    return false;
}

bool summa_url_equals(const SummaUrl* a, const SummaUrl* b) {
    if (!a || !b)
        return a == b;
    return summa_url__str_eq(a->scheme, b->scheme) && a->has_authority == b->has_authority &&
           summa_url__str_eq(a->userinfo, b->userinfo) && summa_url__str_eq(a->host, b->host) &&
           a->is_ipv6 == b->is_ipv6 && a->has_port == b->has_port && a->port == b->port &&
           summa_url__str_eq(a->path, b->path) && a->has_query == b->has_query &&
           summa_url__str_eq(a->query, b->query) && a->has_fragment == b->has_fragment &&
           summa_url__str_eq(a->fragment, b->fragment);
}

/* ── Parsing (RFC 3986) ───────────────────────────────────────────────────── */

bool summa_url_parse(const char* input, size_t len, SummaUrl* out) {
    if (!out || (!input && len > 0u))
        return false;

    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)input[i];
        if (c <= 0x1Fu || c == 0x7Fu)
            return false;
    }

    SummaUrl tmp = {0};
    size_t   pos = 0u;

    /* 1. Optional `scheme:` when `:` precedes any `/`, `?`, `#`. */
    size_t delim_pos = len;
    for (size_t i = 0u; i < len; ++i) {
        char ch = input[i];
        if (ch == ':' || ch == '/' || ch == '?' || ch == '#') {
            delim_pos = i;
            break;
        }
    }
    if (delim_pos < len && input[delim_pos] == ':') {
        if (!summa_url__is_valid_scheme(input, delim_pos))
            goto fail;
        tmp.scheme = summa_url__strdup_n(input, delim_pos);
        if (!tmp.scheme)
            goto fail;
        pos = delim_pos + 1u;
    }

    /* 2. Optional `//authority`. */
    if (pos + 2u <= len && input[pos] == '/' && input[pos + 1u] == '/') {
        tmp.has_authority = true;
        pos += 2u;

        size_t auth_end = pos;
        while (auth_end < len && input[auth_end] != '/' && input[auth_end] != '?' && input[auth_end] != '#')
            auth_end++;

        const char* at         = memchr(input + pos, '@', auth_end - pos);
        size_t      host_start = pos;
        if (at) {
            size_t ui_len = (size_t)(at - (input + pos));
            tmp.userinfo  = summa_url__strdup_n(input + pos, ui_len);
            if (!tmp.userinfo)
                goto fail;
            host_start = (size_t)(at - input) + 1u;
        }

        if (host_start < auth_end && input[host_start] == '[') {
            const char* rb = memchr(input + host_start + 1u, ']', auth_end - host_start - 1u);
            if (!rb)
                goto fail;
            size_t ip_len = (size_t)(rb - (input + host_start + 1u));
            if (!summa_url__is_valid_ipv6_interior(input + host_start + 1u, ip_len))
                goto fail;
            tmp.is_ipv6 = true;
            tmp.host    = summa_url__strdup_n(input + host_start + 1u, ip_len);
            if (!tmp.host)
                goto fail;

            size_t after_rb = (size_t)(rb - input) + 1u;
            if (after_rb < auth_end) {
                if (input[after_rb] != ':')
                    goto fail;
                if (!summa_url__parse_port(
                        input + after_rb + 1u, auth_end - (after_rb + 1u), &tmp.has_port, &tmp.port)) {
                    goto fail;
                }
            }
        } else {
            const char* first_colon = memchr(input + host_start, ':', auth_end - host_start);
            size_t      host_end    = auth_end;
            if (first_colon) {
                size_t port_start = (size_t)(first_colon - input) + 1u;
                if (memchr(input + port_start, ':', auth_end - port_start) != nullptr)
                    goto fail;
                host_end = (size_t)(first_colon - input);
                if (!summa_url__parse_port(input + port_start, auth_end - port_start, &tmp.has_port, &tmp.port))
                    goto fail;
            }
            for (size_t i = host_start; i < host_end; ++i) {
                if (input[i] == '[' || input[i] == ']')
                    goto fail;
            }
            tmp.host = summa_url__strdup_n(input + host_start, host_end - host_start);
            if (!tmp.host)
                goto fail;
        }
        pos = auth_end;
    }

    /* 3. Path (always non-null). */
    size_t path_end = pos;
    while (path_end < len && input[path_end] != '?' && input[path_end] != '#')
        path_end++;
    for (size_t i = pos; i < path_end; ++i) {
        if (input[i] == '[' || input[i] == ']')
            goto fail;
    }
    tmp.path = summa_url__strdup_n(input + pos, path_end - pos);
    if (!tmp.path)
        goto fail;
    pos = path_end;

    /* 4. Optional `?query`. */
    if (pos < len && input[pos] == '?') {
        tmp.has_query = true;
        pos++;
        size_t q_end = pos;
        while (q_end < len && input[q_end] != '#')
            q_end++;
        tmp.query = summa_url__strdup_n(input + pos, q_end - pos);
        if (!tmp.query)
            goto fail;
        pos = q_end;
    }

    /* 5. Optional `#fragment`. */
    if (pos < len && input[pos] == '#') {
        tmp.has_fragment = true;
        pos++;
        tmp.fragment = summa_url__strdup_n(input + pos, len - pos);
        if (!tmp.fragment)
            goto fail;
    }

    summa_url_free(out);
    *out = tmp;
    return true;

fail:
    summa_url_free(&tmp);
    return false;
}

bool summa_url_parse_cstr(const char* input, SummaUrl* out) {
    if (!input || !out)
        return false;
    return summa_url_parse(input, strlen(input), out);
}

bool summa_url_parse_absolute(const char* input, size_t len, SummaUrl* out) {
    if (!summa_url_parse(input, len, out))
        return false;
    if (!out->scheme || out->scheme[0] == '\0') {
        summa_url_free(out);
        return false;
    }
    return true;
}

/* ── Formatting, Normalization, Dot Segments & Resolution ─────────────────── */

char* summa_url_format(const SummaUrl* u, size_t* out_len) {
    if (out_len)
        *out_len = 0u;
    if (!u)
        return nullptr;

    char   port_buf[16];
    size_t port_len = 0u;
    if (u->has_port) {
        int n    = snprintf(port_buf, sizeof(port_buf), ":%u", (unsigned)u->port);
        port_len = n > 0 ? (size_t)n : 0u;
    }

    size_t cap = 1u;
    if (u->scheme && u->scheme[0])
        cap += strlen(u->scheme) + 1u;
    if (u->has_authority) {
        cap += 2u;
        if (u->userinfo)
            cap += strlen(u->userinfo) + 1u;
        if (u->host)
            cap += strlen(u->host) + (u->is_ipv6 ? 2u : 0u);
        cap += port_len;
    }
    if (u->path)
        cap += strlen(u->path);
    if (u->has_query)
        cap += 1u + (u->query ? strlen(u->query) : 0u);
    if (u->has_fragment)
        cap += 1u + (u->fragment ? strlen(u->fragment) : 0u);

    char* out = malloc(cap);
    if (!out)
        return nullptr;

    size_t pos = 0u;
    if (u->scheme && u->scheme[0]) {
        size_t n = strlen(u->scheme);
        memcpy(out + pos, u->scheme, n);
        pos += n;
        out[pos++] = ':';
    }
    if (u->has_authority) {
        out[pos++] = '/';
        out[pos++] = '/';
        if (u->userinfo) {
            size_t n = strlen(u->userinfo);
            if (n > 0u)
                memcpy(out + pos, u->userinfo, n);
            pos += n;
            out[pos++] = '@';
        }
        if (u->host) {
            if (u->is_ipv6)
                out[pos++] = '[';
            size_t n = strlen(u->host);
            if (n > 0u)
                memcpy(out + pos, u->host, n);
            pos += n;
            if (u->is_ipv6)
                out[pos++] = ']';
        }
        if (u->has_port && port_len > 0u) {
            memcpy(out + pos, port_buf, port_len);
            pos += port_len;
        }
    }
    if (u->path) {
        size_t n = strlen(u->path);
        if (n > 0u) {
            memcpy(out + pos, u->path, n);
            pos += n;
        }
    }
    if (u->has_query) {
        out[pos++] = '?';
        if (u->query) {
            size_t n = strlen(u->query);
            if (n > 0u) {
                memcpy(out + pos, u->query, n);
                pos += n;
            }
        }
    }
    if (u->has_fragment) {
        out[pos++] = '#';
        if (u->fragment) {
            size_t n = strlen(u->fragment);
            if (n > 0u) {
                memcpy(out + pos, u->fragment, n);
                pos += n;
            }
        }
    }

    out[pos] = '\0';
    if (out_len)
        *out_len = pos;
    return out;
}

uint16_t summa_url_default_port(const char* scheme) {
    if (!scheme || !*scheme)
        return 0u;
    if (summa_url__ci_eq(scheme, "http") || summa_url__ci_eq(scheme, "ws"))
        return 80u;
    if (summa_url__ci_eq(scheme, "https") || summa_url__ci_eq(scheme, "wss"))
        return 443u;
    if (summa_url__ci_eq(scheme, "ftp"))
        return 21u;
    if (summa_url__ci_eq(scheme, "ssh"))
        return 22u;
    if (summa_url__ci_eq(scheme, "gopher"))
        return 70u;
    return 0u;
}

uint16_t summa_url_effective_port(const SummaUrl* u) {
    if (!u)
        return 0u;
    if (u->has_port)
        return u->port;
    return summa_url_default_port(u->scheme);
}

char* summa_url_remove_dot_segments(const char* path, size_t len, size_t* out_len) {
    if (out_len)
        *out_len = 0u;
    if (!path && len > 0u)
        return nullptr;

    char* work = malloc(len + 1u);
    char* out  = malloc(len + 1u);
    if (!work || !out) {
        free(work);
        free(out);
        return nullptr;
    }
    if (len > 0u)
        memcpy(work, path, len);
    work[len] = '\0';

    char*  in     = work;
    size_t in_len = len;
    size_t olen   = 0u;

    /* RFC 3986 §5.2.4 5-step remove_dot_segments state machine */
    while (in_len > 0u) {
        if (summa_url__starts_with_n(in, in_len, "../", 3u)) {
            in += 3u;
            in_len -= 3u;
        } else if (summa_url__starts_with_n(in, in_len, "./", 2u)) {
            in += 2u;
            in_len -= 2u;
        } else if (summa_url__starts_with_n(in, in_len, "/./", 3u)) {
            in += 2u;
            in_len -= 2u;
        } else if (in_len == 2u && memcmp(in, "/.", 2u) == 0) {
            in += 1u;
            *in    = '/';
            in_len = 1u;
        } else if (summa_url__starts_with_n(in, in_len, "/../", 4u)) {
            summa_url__pop_segment(out, &olen);
            in += 3u;
            in_len -= 3u;
        } else if (in_len == 3u && memcmp(in, "/..", 3u) == 0) {
            summa_url__pop_segment(out, &olen);
            in += 2u;
            *in    = '/';
            in_len = 1u;
        } else if ((in_len == 1u && in[0] == '.') || (in_len == 2u && memcmp(in, "..", 2u) == 0)) {
            in += in_len;
            in_len = 0u;
        } else {
            size_t seg_len = 0u;
            if (in[0] == '/')
                seg_len = 1u;
            while (seg_len < in_len && in[seg_len] != '/')
                seg_len++;
            memcpy(out + olen, in, seg_len);
            olen += seg_len;
            in += seg_len;
            in_len -= seg_len;
        }
    }

    out[olen] = '\0';
    free(work);
    if (out_len)
        *out_len = olen;
    return out;
}

bool summa_url_normalize(SummaUrl* u) {
    if (!u)
        return false;

    if (u->scheme)
        summa_url__lowercase_ascii(u->scheme);

    if (u->userinfo) {
        char* norm = summa_url__normalize_pct(u->userinfo, false);
        if (!norm)
            return false;
        free(u->userinfo);
        u->userinfo = norm;
    }

    if (u->host) {
        char* norm = summa_url__normalize_pct(u->host, true);
        if (!norm)
            return false;
        free(u->host);
        u->host = norm;
    }

    if (u->has_port && u->port == summa_url_default_port(u->scheme)) {
        u->has_port = false;
        u->port     = 0u;
    }

    if (u->path && u->path[0] != '\0') {
        char* pct = summa_url__normalize_pct(u->path, false);
        if (!pct)
            return false;
        char* clean = summa_url_remove_dot_segments(pct, strlen(pct), nullptr);
        free(pct);
        if (!clean)
            return false;
        free(u->path);
        u->path = clean;
    }

    if (u->has_authority && (!u->path || u->path[0] == '\0') && u->scheme &&
        (summa_url__ci_eq(u->scheme, "http") || summa_url__ci_eq(u->scheme, "https") ||
         summa_url__ci_eq(u->scheme, "ws") || summa_url__ci_eq(u->scheme, "wss"))) {
        char* root = summa_url__strdup("/");
        if (!root)
            return false;
        free(u->path);
        u->path = root;
    }

    if (u->query) {
        char* norm = summa_url__normalize_pct(u->query, false);
        if (!norm)
            return false;
        free(u->query);
        u->query = norm;
    }

    if (u->fragment) {
        char* norm = summa_url__normalize_pct(u->fragment, false);
        if (!norm)
            return false;
        free(u->fragment);
        u->fragment = norm;
    }

    return true;
}

bool summa_url_resolve(const SummaUrl* base, const SummaUrl* rel, SummaUrl* out) {
    if (!base || !rel || !out || !base->scheme || base->scheme[0] == '\0')
        return false;

    SummaUrl target = {0};

    if (rel->scheme && rel->scheme[0] != '\0') {
        target.scheme = summa_url__strdup(rel->scheme);
        if (!target.scheme || !summa_url__copy_authority(&target, rel))
            goto fail;
        const char* rp = rel->path ? rel->path : "";
        target.path    = summa_url_remove_dot_segments(rp, strlen(rp), nullptr);
        if (!target.path)
            goto fail;
        target.has_query = rel->has_query;
        if (rel->query) {
            target.query = summa_url__strdup(rel->query);
            if (!target.query)
                goto fail;
        }
    } else {
        target.scheme = summa_url__strdup(base->scheme);
        if (!target.scheme)
            goto fail;

        if (rel->has_authority) {
            if (!summa_url__copy_authority(&target, rel))
                goto fail;
            const char* rp = rel->path ? rel->path : "";
            target.path    = summa_url_remove_dot_segments(rp, strlen(rp), nullptr);
            if (!target.path)
                goto fail;
            target.has_query = rel->has_query;
            if (rel->query) {
                target.query = summa_url__strdup(rel->query);
                if (!target.query)
                    goto fail;
            }
        } else {
            if (!rel->path || rel->path[0] == '\0') {
                target.path = summa_url__strdup(base->path ? base->path : "");
                if (!target.path)
                    goto fail;
                if (rel->has_query) {
                    target.has_query = true;
                    if (rel->query) {
                        target.query = summa_url__strdup(rel->query);
                        if (!target.query)
                            goto fail;
                    }
                } else {
                    target.has_query = base->has_query;
                    if (base->query) {
                        target.query = summa_url__strdup(base->query);
                        if (!target.query)
                            goto fail;
                    }
                }
            } else {
                if (rel->path[0] == '/') {
                    target.path = summa_url_remove_dot_segments(rel->path, strlen(rel->path), nullptr);
                    if (!target.path)
                        goto fail;
                } else {
                    char* merged = summa_url__merge_paths(base->has_authority, base->path, rel->path);
                    if (!merged)
                        goto fail;
                    target.path = summa_url_remove_dot_segments(merged, strlen(merged), nullptr);
                    free(merged);
                    if (!target.path)
                        goto fail;
                }
                target.has_query = rel->has_query;
                if (rel->query) {
                    target.query = summa_url__strdup(rel->query);
                    if (!target.query)
                        goto fail;
                }
            }

            if (!summa_url__copy_authority(&target, base))
                goto fail;
        }
    }

    target.has_fragment = rel->has_fragment;
    if (rel->fragment) {
        target.fragment = summa_url__strdup(rel->fragment);
        if (!target.fragment)
            goto fail;
    }

    summa_url_free(out);
    *out = target;
    return true;

fail:
    summa_url_free(&target);
    return false;
}

char* summa_url_resolve_cstr(const char* base_cstr, const char* rel_cstr, size_t* out_len) {
    if (out_len)
        *out_len = 0u;
    if (!base_cstr || !rel_cstr)
        return nullptr;

    SummaUrl base = {0};
    SummaUrl rel  = {0};
    SummaUrl res  = {0};
    if (!summa_url_parse_cstr(base_cstr, &base) || !summa_url_parse_cstr(rel_cstr, &rel) ||
        !summa_url_resolve(&base, &rel, &res)) {
        summa_url_free(&base);
        summa_url_free(&rel);
        summa_url_free(&res);
        return nullptr;
    }
    char* formatted = summa_url_format(&res, out_len);
    summa_url_free(&base);
    summa_url_free(&rel);
    summa_url_free(&res);
    return formatted;
}

char* summa_url_origin(const SummaUrl* u, size_t* out_len) {
    if (out_len)
        *out_len = 0u;
    if (!u || !u->scheme || !u->scheme[0] || !u->has_authority || !u->host || !u->host[0])
        return nullptr;

    SummaUrl tmp      = {0};
    tmp.scheme        = summa_url__strdup(u->scheme);
    tmp.host          = summa_url__strdup(u->host);
    tmp.is_ipv6       = u->is_ipv6;
    tmp.has_authority = true;
    tmp.has_port      = u->has_port && u->port != summa_url_default_port(u->scheme);
    tmp.port          = tmp.has_port ? u->port : 0u;

    if (!tmp.scheme || !tmp.host) {
        summa_url_free(&tmp);
        return nullptr;
    }
    summa_url__lowercase_ascii(tmp.scheme);
    summa_url__lowercase_ascii(tmp.host);

    char* orig = summa_url_format(&tmp, out_len);
    summa_url_free(&tmp);
    return orig;
}

bool summa_url_userinfo_split(const SummaUrl* u, char** out_user, char** out_pass) {
    if (out_user)
        *out_user = nullptr;
    if (out_pass)
        *out_pass = nullptr;
    if (!u || !u->userinfo)
        return false;

    const char* colon = strchr(u->userinfo, ':');
    size_t      ulen  = colon ? (size_t)(colon - u->userinfo) : strlen(u->userinfo);

    char* user = nullptr;
    if (!summa_url_percent_decode(u->userinfo, ulen, false, &user, nullptr))
        return false;

    char* pass = nullptr;
    if (colon) {
        if (!summa_url_percent_decode(colon + 1u, strlen(colon + 1u), false, &pass, nullptr)) {
            free(user);
            return false;
        }
    }

    if (out_user)
        *out_user = user;
    else
        free(user);

    if (out_pass)
        *out_pass = pass;
    else
        free(pass);

    return true;
}

/* ── Percent-Encoding & Decoding ──────────────────────────────────────────── */

static bool summa_url__should_preserve(unsigned char c, SummaUrlEncodeMode mode) {
    if (summa_url__is_unreserved(c))
        return true;
    switch (mode) {
    case SUMMA_URL_ENCODE_PATH:
        return summa_url__is_subdelim(c) || c == ':' || c == '@' || c == '/';
    case SUMMA_URL_ENCODE_QUERY_FORM:
        return c == '*';
    case SUMMA_URL_ENCODE_COMPONENT:
    case SUMMA_URL_ENCODE_QUERY:
    default:
        return false;
    }
}

char* summa_url_percent_encode(const char* input, size_t len, SummaUrlEncodeMode mode, size_t* out_len) {
    static const char HEX_UPPER[] = "0123456789ABCDEF";
    if (out_len)
        *out_len = 0u;
    if (!input && len > 0u)
        return nullptr;
    if (len > (SIZE_MAX - 1u) / 3u)
        return nullptr;

    char* out = malloc(len * 3u + 1u);
    if (!out)
        return nullptr;

    size_t pos = 0u;
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)input[i];
        if (mode == SUMMA_URL_ENCODE_QUERY_FORM && c == ' ') {
            out[pos++] = '+';
        } else if (summa_url__should_preserve(c, mode)) {
            out[pos++] = (char)c;
        } else {
            out[pos++] = '%';
            out[pos++] = HEX_UPPER[(c >> 4u) & 0x0Fu];
            out[pos++] = HEX_UPPER[c & 0x0Fu];
        }
    }

    out[pos] = '\0';
    if (out_len)
        *out_len = pos;
    return out;
}

bool summa_url_percent_decode(const char* input, size_t len, bool plus_as_space, char** out_str, size_t* out_len) {
    if (out_str)
        *out_str = nullptr;
    if (out_len)
        *out_len = 0u;
    if (!out_str || (!input && len > 0u))
        return false;

    char* out = malloc(len + 1u);
    if (!out)
        return false;

    size_t pos = 0u;
    for (size_t i = 0u; i < len; ++i) {
        if (input[i] == '%') {
            if (i + 2u >= len) {
                free(out);
                return false;
            }
            int hi = summa_url__hex_val(input[i + 1u]);
            int lo = summa_url__hex_val(input[i + 2u]);
            if (hi < 0 || lo < 0) {
                free(out);
                return false;
            }
            out[pos++] = (char)(((unsigned)hi << 4u) | (unsigned)lo);
            i += 2u;
        } else if (plus_as_space && input[i] == '+') {
            out[pos++] = ' ';
        } else {
            out[pos++] = input[i];
        }
    }

    out[pos] = '\0';
    *out_str = out;
    if (out_len)
        *out_len = pos;
    return true;
}

/* ── Ordered Query Parameter Builder ──────────────────────────────────────── */

void summa_url_query_init(SummaUrlQuery* q) {
    if (!q)
        return;
    memset(q, 0, sizeof(*q));
}

void summa_url_query_free(SummaUrlQuery* q) {
    if (!q)
        return;
    for (size_t i = 0u; i < q->count; ++i) {
        free(q->items[i].key);
        free(q->items[i].value);
    }
    free(q->items);
    memset(q, 0, sizeof(*q));
}

static bool summa_url_query__push(SummaUrlQuery* q, char* owned_key, char* owned_val) {
    if (q->count == q->cap) {
        size_t              ncap = q->cap ? q->cap * 2u : 8u;
        SummaUrlQueryParam* ni   = realloc(q->items, ncap * sizeof(*ni));
        if (!ni)
            return false;
        q->items = ni;
        q->cap   = ncap;
    }
    q->items[q->count++] = (SummaUrlQueryParam){.key = owned_key, .value = owned_val};
    return true;
}

bool summa_url_query_parse(const char* raw_query, size_t len, SummaUrlQuery* out) {
    if (!out || (!raw_query && len > 0u))
        return false;

    if (len > 0u && raw_query[0] == '?') {
        raw_query++;
        len--;
    }

    SummaUrlQuery tmp = {0};
    size_t        pos = 0u;
    while (pos < len) {
        size_t end = pos;
        while (end < len && raw_query[end] != '&')
            end++;
        size_t seg_len = end - pos;
        if (seg_len > 0u) {
            const char* seg  = raw_query + pos;
            const char* eq   = memchr(seg, '=', seg_len);
            size_t      klen = eq ? (size_t)(eq - seg) : seg_len;
            char*       dk   = nullptr;
            char*       dv   = nullptr;
            if (!summa_url_percent_decode(seg, klen, true, &dk, nullptr)) {
                summa_url_query_free(&tmp);
                return false;
            }
            if (eq) {
                size_t vlen = seg_len - klen - 1u;
                if (!summa_url_percent_decode(eq + 1u, vlen, true, &dv, nullptr)) {
                    free(dk);
                    summa_url_query_free(&tmp);
                    return false;
                }
            } else {
                dv = summa_url__strdup("");
                if (!dv) {
                    free(dk);
                    summa_url_query_free(&tmp);
                    return false;
                }
            }
            if (!summa_url_query__push(&tmp, dk, dv)) {
                free(dk);
                free(dv);
                summa_url_query_free(&tmp);
                return false;
            }
        }
        pos = end + 1u;
    }

    summa_url_query_free(out);
    *out = tmp;
    return true;
}

const char* summa_url_query_get(const SummaUrlQuery* q, const char* key) {
    if (!q || !key)
        return nullptr;
    for (size_t i = 0u; i < q->count; ++i) {
        if (q->items[i].key && strcmp(q->items[i].key, key) == 0)
            return q->items[i].value ? q->items[i].value : "";
    }
    return nullptr;
}

size_t summa_url_query_get_all(const SummaUrlQuery* q, const char* key, const char** out_vals, size_t cap) {
    if (!q || !key)
        return 0u;
    size_t matched = 0u;
    for (size_t i = 0u; i < q->count; ++i) {
        if (q->items[i].key && strcmp(q->items[i].key, key) == 0) {
            if (out_vals && matched < cap)
                out_vals[matched] = q->items[i].value ? q->items[i].value : "";
            matched++;
        }
    }
    return matched;
}

bool summa_url_query_has(const SummaUrlQuery* q, const char* key) {
    return summa_url_query_get(q, key) != nullptr;
}

bool summa_url_query_append(SummaUrlQuery* q, const char* key, const char* value) {
    if (!q || !key)
        return false;
    char* kc = summa_url__strdup(key);
    char* vc = summa_url__strdup(value ? value : "");
    if (!kc || !vc || !summa_url_query__push(q, kc, vc)) {
        free(kc);
        free(vc);
        return false;
    }
    return true;
}

bool summa_url_query_set(SummaUrlQuery* q, const char* key, const char* value) {
    if (!q || !key)
        return false;
    char* vc = summa_url__strdup(value ? value : "");
    if (!vc)
        return false;

    bool   found = false;
    size_t keep  = 0u;
    for (size_t i = 0u; i < q->count; ++i) {
        if (q->items[i].key && strcmp(q->items[i].key, key) == 0) {
            if (!found) {
                free(q->items[i].value);
                q->items[i].value = vc;
                q->items[keep++]  = q->items[i];
                found             = true;
            } else {
                free(q->items[i].key);
                free(q->items[i].value);
            }
        } else {
            q->items[keep++] = q->items[i];
        }
    }
    q->count = keep;
    if (found)
        return true;

    char* kc = summa_url__strdup(key);
    if (!kc || !summa_url_query__push(q, kc, vc)) {
        free(kc);
        free(vc);
        return false;
    }
    return true;
}

size_t summa_url_query_remove(SummaUrlQuery* q, const char* key) {
    if (!q || !key)
        return 0u;
    size_t removed = 0u;
    size_t keep    = 0u;
    for (size_t i = 0u; i < q->count; ++i) {
        if (q->items[i].key && strcmp(q->items[i].key, key) == 0) {
            free(q->items[i].key);
            free(q->items[i].value);
            removed++;
        } else {
            q->items[keep++] = q->items[i];
        }
    }
    q->count = keep;
    return removed;
}

char* summa_url_query_encode(const SummaUrlQuery* q, size_t* out_len) {
    if (out_len)
        *out_len = 0u;
    if (!q)
        return nullptr;
    if (q->count == 0u)
        return summa_url__strdup("");

    size_t cap = 64u;
    char*  buf = malloc(cap);
    if (!buf)
        return nullptr;
    size_t len = 0u;

    for (size_t i = 0u; i < q->count; ++i) {
        const char* k   = q->items[i].key ? q->items[i].key : "";
        const char* v   = q->items[i].value ? q->items[i].value : "";
        size_t      ekl = 0u, evl = 0u;
        char*       ek = summa_url_percent_encode(k, strlen(k), SUMMA_URL_ENCODE_QUERY_FORM, &ekl);
        char*       ev = summa_url_percent_encode(v, strlen(v), SUMMA_URL_ENCODE_QUERY_FORM, &evl);
        if (!ek || !ev) {
            free(ek);
            free(ev);
            free(buf);
            return nullptr;
        }
        size_t add  = (i > 0u ? 1u : 0u) + ekl + 1u + evl;
        size_t need = len + add + 1u;
        if (need > cap) {
            size_t ncap = cap;
            while (ncap < need)
                ncap *= 2u;
            char* nb = realloc(buf, ncap);
            if (!nb) {
                free(ek);
                free(ev);
                free(buf);
                return nullptr;
            }
            buf = nb;
            cap = ncap;
        }
        if (i > 0u)
            buf[len++] = '&';
        memcpy(buf + len, ek, ekl);
        len += ekl;
        buf[len++] = '=';
        memcpy(buf + len, ev, evl);
        len += evl;
        free(ek);
        free(ev);
    }

    buf[len] = '\0';
    if (out_len)
        *out_len = len;
    return buf;
}

bool summa_url_set_query(SummaUrl* u, const SummaUrlQuery* q) {
    if (!u)
        return false;
    if (!q || q->count == 0u) {
        free(u->query);
        u->query     = nullptr;
        u->has_query = false;
        return true;
    }
    char* enc = summa_url_query_encode(q, nullptr);
    if (!enc)
        return false;
    free(u->query);
    u->query     = enc;
    u->has_query = true;
    return true;
}

#endif /* SUMMA_URL_IMPLEMENTATION_ONCE */
#endif /* SUMMA_URL_IMPLEMENTATION */
