#ifndef SUMMA_HTTP_HEADERS_H
#define SUMMA_HTTP_HEADERS_H

/*
 * summa/http/http_headers.h — structured HTTP header inspection, multi-value
 *                             headers, and RFC 9110/10008 content negotiation.
 * Zero external dependencies. C23.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/http/http.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef struct SummaHttpParam {
    char* name;  /* lowercased parameter name */
    char* value; /* unescaped parameter value (may be nullptr for flag-only directives) */
} SummaHttpParam;

typedef struct SummaHttpContentType {
    char*           type;       /* lowercased type, e.g. "multipart" */
    char*           subtype;    /* lowercased subtype, e.g. "form-data" */
    char*           media_type; /* lowercased "type/subtype" */
    SummaHttpParam* params;
    size_t          param_count;
} SummaHttpContentType;

typedef struct SummaHttpMediaRange {
    char*           type;       /* lowercased type or "*" */
    char*           subtype;    /* lowercased subtype or "*" */
    char*           media_type; /* lowercased "type/subtype" */
    double          q;          /* quality weight 0.000..1.000 (default 1.0) */
    SummaHttpParam* params;     /* media-type parameters (before ;q=...) */
    size_t          param_count;
    size_t          order; /* original position in header */
} SummaHttpMediaRange;

typedef struct SummaHttpAcceptList {
    SummaHttpMediaRange* items;
    size_t               count;
} SummaHttpAcceptList;

typedef struct SummaHttpWeightedToken {
    char*  token; /* lowercased token or "*" */
    double q;     /* quality weight 0.000..1.000 (default 1.0) */
    size_t order; /* original position in header */
} SummaHttpWeightedToken;

typedef struct SummaHttpTokenList {
    SummaHttpWeightedToken* items;
    size_t                  count;
} SummaHttpTokenList;

typedef struct SummaHttpCookie {
    char* name;
    char* value;
} SummaHttpCookie;

typedef struct SummaHttpCookieList {
    SummaHttpCookie* items;
    size_t           count;
} SummaHttpCookieList;

typedef enum SummaHttpSameSite {
    SUMMA_HTTP_SAMESITE_NONE_UNSET = 0, /* omit SameSite attribute */
    SUMMA_HTTP_SAMESITE_STRICT,         /* SameSite=Strict */
    SUMMA_HTTP_SAMESITE_LAX,            /* SameSite=Lax */
    SUMMA_HTTP_SAMESITE_NONE,           /* SameSite=None */
} SummaHttpSameSite;

typedef struct SummaHttpSetCookieOpts {
    const char*       path;
    const char*       domain;
    int64_t           max_age;
    bool              has_max_age;
    const char*       expires;
    bool              http_only;
    bool              secure;
    SummaHttpSameSite same_site;
} SummaHttpSetCookieOpts;

typedef struct SummaHttpAuthorization {
    char* scheme;     /* auth scheme token as sent, e.g. "Bearer", "Basic" */
    char* token;      /* raw parameter/credentials after scheme + whitespace */
    bool  is_basic;   /* true if scheme matches "basic" (case-insensitive) */
    bool  is_bearer;  /* true if scheme matches "bearer" (case-insensitive) */
    char* basic_user; /* decoded Basic username (nullptr unless Basic) */
    char* basic_pass; /* decoded Basic password (nullptr unless Basic) */
} SummaHttpAuthorization;

typedef enum SummaHttpRangeKind {
    SUMMA_HTTP_RANGE_EXPLICIT = 0, /* bytes=start-end */
    SUMMA_HTTP_RANGE_OPEN,         /* bytes=start- */
    SUMMA_HTTP_RANGE_SUFFIX,       /* bytes=-suffix_len */
} SummaHttpRangeKind;

typedef struct SummaHttpByteRange {
    SummaHttpRangeKind kind;
    uint64_t           start;      /* start offset for EXPLICIT / OPEN */
    uint64_t           end;        /* inclusive end offset for EXPLICIT */
    uint64_t           suffix_len; /* suffix byte count for SUFFIX */
} SummaHttpByteRange;

typedef struct SummaHttpRangeList {
    SummaHttpByteRange* items;
    size_t              count;
} SummaHttpRangeList;

typedef enum SummaHttpRangeStatus {
    SUMMA_HTTP_RANGE_OK = 0,
    SUMMA_HTTP_RANGE_MALFORMED,
    SUMMA_HTTP_RANGE_UNSATISFIABLE,
} SummaHttpRangeStatus;

typedef struct SummaHttpCacheControl {
    bool            no_cache;
    bool            no_store;
    bool            no_transform;
    bool            only_if_cached;
    bool            must_revalidate;
    bool            proxy_revalidate;
    bool            is_public;
    bool            is_private;
    bool            immutable;
    bool            has_max_age;
    uint64_t        max_age;
    bool            has_s_maxage;
    uint64_t        s_maxage;
    bool            has_max_stale;
    uint64_t        max_stale;
    bool            has_min_fresh;
    uint64_t        min_fresh;
    bool            has_stale_while_revalidate;
    uint64_t        stale_while_revalidate;
    bool            has_stale_if_error;
    uint64_t        stale_if_error;
    SummaHttpParam* directives;
    size_t          directive_count;
} SummaHttpCacheControl;

typedef struct SummaHttpETag {
    bool  weak; /* true iff prefixed with case-sensitive W/ */
    char* tag;  /* opaque-tag contents without surrounding quotes */
} SummaHttpETag;

typedef struct SummaHttpETagList {
    bool           is_wildcard; /* true iff header is "*" */
    SummaHttpETag* items;
    size_t         count;
} SummaHttpETagList;

typedef struct SummaHttpForwardedEntry {
    char*           for_val;
    char*           by_val;
    char*           host;
    char*           proto;
    SummaHttpParam* extensions;
    size_t          extension_count;
} SummaHttpForwardedEntry;

typedef struct SummaHttpForwardedList {
    SummaHttpForwardedEntry* items;
    size_t                   count;
} SummaHttpForwardedList;

typedef struct SummaHttpStringList {
    char** items;
    size_t count;
} SummaHttpStringList;

typedef struct SummaHttpClientOrigin {
    char* client_ip; /* Forwarded for=, else first X-Forwarded-For, else req->remote_addr */
    char* proto;     /* Forwarded proto=, else X-Forwarded-Proto, else nullptr */
    char* host;      /* Forwarded host=, else X-Forwarded-Host, else Host */
} SummaHttpClientOrigin;

/* ── API: Multi-value header helpers ──────────────────────────────────────── */

/* Finds all headers matching `name` (case-insensitive). Writes up to `cap`
 * value pointers into `out_vals` (when non-null) and returns the total match count. */
size_t summa_http_headers_find_all(
    const SummaHttpHeader* headers, size_t count, const char* name, const char** out_vals, size_t cap);

/* Comma-joins (", ") all headers matching `name` (case-insensitive).
 * Caller frees returned string. Returns nullptr if no matching header exists. */
char* summa_http_headers_join(const SummaHttpHeader* headers, size_t count, const char* name);

/* Appends a header entry onto `resp->headers` without overwriting existing entries. */
bool summa_http_headers_append(SummaHttpResponse* resp, const char* name, const char* value);

/* Convenience wrappers over `SummaHttpRequest`. */
size_t
summa_http_request_headers_all(const SummaHttpRequest* req, const char* name, const char** out_vals, size_t cap);
char* summa_http_request_header_joined(const SummaHttpRequest* req, const char* name);

/* ── API: Content-Type (RFC 9110 §8.3.1) ──────────────────────────────────── */

bool        summa_http_content_type_parse(const char* raw, SummaHttpContentType* out);
const char* summa_http_content_type_param(const SummaHttpContentType* ct, const char* name);
void        summa_http_content_type_free(SummaHttpContentType* ct);

/* ── API: Content Negotiation (RFC 9110 §12.5 & RFC 10008 §4) ─────────────── */

bool summa_http_accept_parse(const char* raw, SummaHttpAcceptList* out);
void summa_http_accept_free(SummaHttpAcceptList* list);
const char*
summa_http_negotiate_content_type(const char* accept_header, const char* const* supported, size_t supported_count);
bool summa_http_accepts_media_type(const char* accept_header, const char* media_type);

bool summa_http_accept_tokens_parse(const char* raw, SummaHttpTokenList* out);
void summa_http_accept_tokens_free(SummaHttpTokenList* list);
const char*
summa_http_negotiate_encoding(const char* accept_encoding, const char* const* supported, size_t supported_count);
const char*
summa_http_negotiate_language(const char* accept_language, const char* const* supported, size_t supported_count);

bool summa_http_accept_query_parse(const char* raw, SummaHttpAcceptList* out);
bool summa_http_accept_query_allows(const char* accept_query, const char* media_type);
const char*
summa_http_negotiate_accept_query(const char* accept_query, const char* const* supported, size_t supported_count);

/* ── API: Cookie & Set-Cookie (RFC 6265) ──────────────────────────────────── */

bool        summa_http_cookies_parse(const char* raw, SummaHttpCookieList* out);
bool        summa_http_cookies_parse_request(const SummaHttpRequest* req, SummaHttpCookieList* out);
const char* summa_http_cookies_get(const SummaHttpCookieList* list, const char* name);
void        summa_http_cookies_free(SummaHttpCookieList* list);

char* summa_http_set_cookie_format(const char* name, const char* value, const SummaHttpSetCookieOpts* opts);
bool  summa_http_response_set_cookie(SummaHttpResponse*            resp,
                                     const char*                   name,
                                     const char*                   value,
                                     const SummaHttpSetCookieOpts* opts);

/* ── API: Authorization & Base64 (RFC 9110 §11.6.2, RFC 7617, RFC 4648) ──── */

bool summa_http_base64_decode(const char* input, size_t input_len, uint8_t** out_bytes, size_t* out_len);
bool summa_http_authorization_parse(const char* raw, SummaHttpAuthorization* out);
void summa_http_authorization_free(SummaHttpAuthorization* auth);

/* ── API: Range & Content-Range (RFC 9110 §14) ────────────────────────────── */

bool summa_http_range_parse(const char* raw, SummaHttpRangeList* out);
void summa_http_range_free(SummaHttpRangeList* list);
SummaHttpRangeStatus
summa_http_range_resolve(const SummaHttpByteRange* range, uint64_t total_size, uint64_t* out_start, uint64_t* out_end);
SummaHttpRangeStatus
summa_http_range_parse_and_resolve(const char* raw, uint64_t total_size, uint64_t* out_start, uint64_t* out_end);
size_t summa_http_content_range_format(
    char* buf, size_t buf_cap, uint64_t start, uint64_t end, uint64_t total_size, bool known_total);
size_t summa_http_content_range_format_unsatisfiable(char* buf, size_t buf_cap, uint64_t total_size);

/* ── API: Cache-Control (RFC 9111 §5.2) ───────────────────────────────────── */

bool        summa_http_cache_control_parse(const char* raw, SummaHttpCacheControl* out);
bool        summa_http_cache_control_has(const SummaHttpCacheControl* cc, const char* name);
const char* summa_http_cache_control_get(const SummaHttpCacheControl* cc, const char* name);
void        summa_http_cache_control_free(SummaHttpCacheControl* cc);

/* ── API: ETag / If-Match / If-None-Match (RFC 9110 §8.8.3, §13.1) ────────── */

bool summa_http_etag_parse(const char* raw, SummaHttpETag* out);
void summa_http_etag_free(SummaHttpETag* etag);
bool summa_http_etag_strong_eq(const SummaHttpETag* a, const SummaHttpETag* b);
bool summa_http_etag_weak_eq(const SummaHttpETag* a, const SummaHttpETag* b);
bool summa_http_etag_list_parse(const char* raw, SummaHttpETagList* out);
void summa_http_etag_list_free(SummaHttpETagList* list);
bool summa_http_if_match(const char* if_match_header, const char* current_etag);
bool summa_http_if_none_match(const char* if_none_match_header, const char* current_etag);

/* ── API: Proxy Forwarding (RFC 7239 Forwarded & X-Forwarded-*) ───────────── */

bool summa_http_forwarded_parse(const char* raw, SummaHttpForwardedList* out);
void summa_http_forwarded_free(SummaHttpForwardedList* list);
bool summa_http_x_forwarded_for_parse(const char* raw, SummaHttpStringList* out);
void summa_http_string_list_free(SummaHttpStringList* list);
bool summa_http_request_forwarded_origin(const SummaHttpRequest* req, SummaHttpClientOrigin* out);
void summa_http_client_origin_free(SummaHttpClientOrigin* origin);

#endif /* SUMMA_HTTP_HEADERS_H */

/* ── Optional Scheme Bindings Declaration ─────────────────────────────────── */
#if (defined(SUMMA_SCHEME_H) || defined(SUMMA_HTTP_HEADERS_SCHEME_IMPLEMENTATION)) && \
    !defined(SUMMA_HTTP_HEADERS_SCHEME_DECL)
#define SUMMA_HTTP_HEADERS_SCHEME_DECL
#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif
bool summa_http_headers_scheme_register(SummaSchemeEnvironment env);
#endif

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_HTTP_HEADERS_IMPLEMENTATION
#ifndef SUMMA_HTTP_HEADERS_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_HEADERS_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Internal Helpers ─────────────────────────────────────────────────────── */

static bool summa_hdr_is_ows(char c) {
    return c == ' ' || c == '\t';
}

/* RFC 9110 §5.6.2 token character (`tchar`). */
static bool summa_hdr_is_tchar(unsigned char c) {
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))
        return true;
    switch (c) {
    case '!':
    case '#':
    case '$':
    case '%':
    case '&':
    case '\'':
    case '*':
    case '+':
    case '-':
    case '.':
    case '^':
    case '_':
    case '`':
    case '|':
    case '~':
        return true;
    default:
        return false;
    }
}

static char* summa_hdr_strdup_n(const char* s, size_t n) {
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (n > 0u && s)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static char* summa_hdr_strdup(const char* s) {
    if (!s)
        return nullptr;
    return summa_hdr_strdup_n(s, strlen(s));
}

static char* summa_hdr_strdup_lower_n(const char* s, size_t n) {
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    for (size_t i = 0u; i < n; ++i)
        p[i] = (char)tolower((unsigned char)s[i]);
    p[n] = '\0';
    return p;
}

static bool summa_hdr_eq_ci(const char* a, const char* b) {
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

static bool summa_hdr_slice_eq_ci(const char* a, size_t alen, const char* b) {
    if (!a || !b)
        return false;
    size_t blen = strlen(b);
    if (alen != blen)
        return false;
    for (size_t i = 0u; i < alen; ++i) {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i]))
            return false;
    }
    return true;
}

static void summa_hdr_skip_ows(const char** p, const char* end) {
    while (*p < end && summa_hdr_is_ows(**p))
        (*p)++;
}

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
} SummaHdrBuf;

static bool summa_hdr_buf_append_n(SummaHdrBuf* sb, const char* s, size_t n) {
    if (sb->len + n + 1u > sb->cap) {
        size_t ncap = sb->cap ? sb->cap * 2u : 64u;
        while (ncap < sb->len + n + 1u)
            ncap *= 2u;
        char* np = realloc(sb->data, ncap);
        if (!np)
            return false;
        sb->data = np;
        sb->cap  = ncap;
    }
    if (n > 0u && s)
        memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
    return true;
}

static bool summa_hdr_buf_append(SummaHdrBuf* sb, const char* s) {
    return summa_hdr_buf_append_n(sb, s ? s : "", s ? strlen(s) : 0u);
}

static bool summa_hdr_buf_putc(SummaHdrBuf* sb, char c) {
    return summa_hdr_buf_append_n(sb, &c, 1u);
}

static bool summa_hdr_params_push(SummaHttpParam** arr, size_t* count, char* name, char* value) {
    SummaHttpParam* na = realloc(*arr, (*count + 1u) * sizeof(*na));
    if (!na)
        return false;
    *arr                 = na;
    (*arr)[*count].name  = name;
    (*arr)[*count].value = value;
    (*count)++;
    return true;
}

static void summa_hdr_params_free(SummaHttpParam* arr, size_t count) {
    for (size_t i = 0u; i < count; ++i) {
        free(arr[i].name);
        free(arr[i].value);
    }
    free(arr);
}

/* Parses an RFC 9110 §5.6.4 quoted-string starting at `"`. Advances *p past closing `"`. */
static bool summa_hdr_parse_quoted_string(const char** p, const char* end, char** out_val) {
    const char* cur = *p;
    if (cur >= end || *cur != '"')
        return false;
    cur++; /* skip opening quote */

    SummaHdrBuf sb = {0};
    if (!summa_hdr_buf_append_n(&sb, "", 0u))
        return false;

    while (cur < end) {
        unsigned char c = (unsigned char)*cur;
        if (c == '\\') {
            cur++;
            if (cur >= end) {
                free(sb.data);
                return false;
            }
            unsigned char esc = (unsigned char)*cur;
            if (esc == '\r' || esc == '\n' || esc == '\0') {
                free(sb.data);
                return false;
            }
            if (!summa_hdr_buf_putc(&sb, (char)esc)) {
                free(sb.data);
                return false;
            }
            cur++;
        } else if (c == '"') {
            cur++;
            *p       = cur;
            *out_val = sb.data;
            return true;
        } else if (c == '\r' || c == '\n' || c == '\0') {
            free(sb.data);
            return false;
        } else {
            if (!summa_hdr_buf_putc(&sb, (char)c)) {
                free(sb.data);
                return false;
            }
            cur++;
        }
    }

    free(sb.data);
    return false; /* unterminated quoted string */
}

/* Parses a non-empty RFC 9110 token (`1*tchar`). */
static bool summa_hdr_parse_token(const char** p, const char* end, const char** out_start, size_t* out_len) {
    const char* s = *p;
    const char* c = s;
    while (c < end && summa_hdr_is_tchar((unsigned char)*c))
        c++;
    if (c == s)
        return false;
    *out_start = s;
    *out_len   = (size_t)(c - s);
    *p         = c;
    return true;
}

/* Parses strict unsigned 64-bit decimal integer (at least 1 digit, no sign, no overflow). */
static bool summa_hdr_parse_u64(const char* s, size_t len, uint64_t* out) {
    if (!s || len == 0u || !out)
        return false;
    uint64_t val = 0u;
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c < '0' || c > '9')
            return false;
        uint64_t d = (uint64_t)(c - '0');
        if (val > (UINT64_MAX - d) / 10u)
            return false;
        val = val * 10u + d;
    }
    *out = val;
    return true;
}

/* RFC 9110 §12.4.2: qvalue = ( "0" [ "." 0*3DIGIT ] ) / ( "1" [ "." 0*3("0") ] ) */
static bool summa_hdr_parse_qvalue(const char* s, size_t len, double* out_q) {
    if (!s || len == 0u || !out_q)
        return false;
    if (s[0] == '0') {
        if (len == 1u) {
            *out_q = 0.0;
            return true;
        }
        if (s[1] != '.' || len > 5u)
            return false;
        double frac  = 0.0;
        double scale = 0.1;
        for (size_t i = 2u; i < len; ++i) {
            if (s[i] < '0' || s[i] > '9')
                return false;
            frac += (double)(s[i] - '0') * scale;
            scale *= 0.1;
        }
        *out_q = frac;
        return true;
    }
    if (s[0] == '1') {
        if (len == 1u) {
            *out_q = 1.0;
            return true;
        }
        if (s[1] != '.' || len > 5u)
            return false;
        for (size_t i = 2u; i < len; ++i) {
            if (s[i] != '0')
                return false;
        }
        *out_q = 1.0;
        return true;
    }
    return false;
}

/* Finds the next delimiter char outside double-quoted strings. Returns end if not found. */
static const char* summa_hdr_find_unquoted(const char* p, const char* end, char delim) {
    bool in_quote = false;
    while (p < end) {
        if (in_quote) {
            if (*p == '\\' && p + 1 < end) {
                p += 2;
                continue;
            }
            if (*p == '"')
                in_quote = false;
        } else {
            if (*p == '"')
                in_quote = true;
            else if (*p == delim)
                return p;
        }
        p++;
    }
    return end;
}

/* ── Multi-value Header Helpers ───────────────────────────────────────────── */

size_t summa_http_headers_find_all(
    const SummaHttpHeader* headers, size_t count, const char* name, const char** out_vals, size_t cap) {
    if (!headers || !name || !*name)
        return 0u;
    size_t found = 0u;
    for (size_t i = 0u; i < count; ++i) {
        if (headers[i].name && summa_hdr_eq_ci(headers[i].name, name)) {
            if (out_vals && found < cap)
                out_vals[found] = headers[i].value ? headers[i].value : "";
            found++;
        }
    }
    return found;
}

char* summa_http_headers_join(const SummaHttpHeader* headers, size_t count, const char* name) {
    if (!headers || !name || !*name)
        return nullptr;
    SummaHdrBuf sb    = {0};
    size_t      found = 0u;
    for (size_t i = 0u; i < count; ++i) {
        if (headers[i].name && summa_hdr_eq_ci(headers[i].name, name)) {
            if (found > 0u && !summa_hdr_buf_append(&sb, ", ")) {
                free(sb.data);
                return nullptr;
            }
            if (!summa_hdr_buf_append(&sb, headers[i].value ? headers[i].value : "")) {
                free(sb.data);
                return nullptr;
            }
            found++;
        }
    }
    if (found == 0u) {
        free(sb.data);
        return nullptr;
    }
    return sb.data;
}

bool summa_http_headers_append(SummaHttpResponse* resp, const char* name, const char* value) {
    if (!resp || !name || !*name || !value)
        return false;
    SummaHttpHeader* nh = realloc(resp->headers, (resp->header_count + 1u) * sizeof(*nh));
    if (!nh)
        return false;
    resp->headers = nh;
    char* nk      = summa_hdr_strdup(name);
    char* nv      = summa_hdr_strdup(value);
    if (!nk || !nv) {
        free(nk);
        free(nv);
        return false;
    }
    resp->headers[resp->header_count].name  = nk;
    resp->headers[resp->header_count].value = nv;
    resp->header_count++;
    return true;
}

size_t
summa_http_request_headers_all(const SummaHttpRequest* req, const char* name, const char** out_vals, size_t cap) {
    if (!req)
        return 0u;
    return summa_http_headers_find_all(req->headers, req->header_count, name, out_vals, cap);
}

char* summa_http_request_header_joined(const SummaHttpRequest* req, const char* name) {
    if (!req)
        return nullptr;
    return summa_http_headers_join(req->headers, req->header_count, name);
}

/* ── Content-Type Parser ──────────────────────────────────────────────────── */

bool summa_http_content_type_parse(const char* raw, SummaHttpContentType* out) {
    if (!raw || !out)
        return false;
    memset(out, 0, sizeof(*out));

    const char* p   = raw;
    const char* end = raw + strlen(raw);
    summa_hdr_skip_ows(&p, end);

    const char* t_s = nullptr;
    size_t      t_n = 0u;
    if (!summa_hdr_parse_token(&p, end, &t_s, &t_n))
        return false;
    if (p >= end || *p != '/')
        return false;
    p++;
    const char* st_s = nullptr;
    size_t      st_n = 0u;
    if (!summa_hdr_parse_token(&p, end, &st_s, &st_n))
        return false;

    out->type       = summa_hdr_strdup_lower_n(t_s, t_n);
    out->subtype    = summa_hdr_strdup_lower_n(st_s, st_n);
    out->media_type = malloc(t_n + 1u + st_n + 1u);
    if (!out->type || !out->subtype || !out->media_type) {
        summa_http_content_type_free(out);
        return false;
    }
    memcpy(out->media_type, out->type, t_n);
    out->media_type[t_n] = '/';
    memcpy(out->media_type + t_n + 1u, out->subtype, st_n);
    out->media_type[t_n + 1u + st_n] = '\0';

    summa_hdr_skip_ows(&p, end);
    while (p < end) {
        if (*p != ';') {
            summa_http_content_type_free(out);
            return false;
        }
        p++;
        summa_hdr_skip_ows(&p, end);
        if (p >= end)
            break;
        if (*p == ';')
            continue;

        const char* k_s = nullptr;
        size_t      k_n = 0u;
        if (!summa_hdr_parse_token(&p, end, &k_s, &k_n)) {
            summa_http_content_type_free(out);
            return false;
        }
        summa_hdr_skip_ows(&p, end);
        if (p >= end || *p != '=') {
            summa_http_content_type_free(out);
            return false;
        }
        p++;
        summa_hdr_skip_ows(&p, end);

        char* val = nullptr;
        if (p < end && *p == '"') {
            if (!summa_hdr_parse_quoted_string(&p, end, &val)) {
                summa_http_content_type_free(out);
                return false;
            }
        } else {
            const char* v_s = nullptr;
            size_t      v_n = 0u;
            if (!summa_hdr_parse_token(&p, end, &v_s, &v_n)) {
                summa_http_content_type_free(out);
                return false;
            }
            val = summa_hdr_strdup_n(v_s, v_n);
            if (!val) {
                summa_http_content_type_free(out);
                return false;
            }
        }
        char* key = summa_hdr_strdup_lower_n(k_s, k_n);
        if (!key || !summa_hdr_params_push(&out->params, &out->param_count, key, val)) {
            free(key);
            free(val);
            summa_http_content_type_free(out);
            return false;
        }
        summa_hdr_skip_ows(&p, end);
    }

    return true;
}

const char* summa_http_content_type_param(const SummaHttpContentType* ct, const char* name) {
    if (!ct || !name || !*name)
        return nullptr;
    for (size_t i = 0u; i < ct->param_count; ++i) {
        if (ct->params[i].name && summa_hdr_eq_ci(ct->params[i].name, name))
            return ct->params[i].value;
    }
    return nullptr;
}

void summa_http_content_type_free(SummaHttpContentType* ct) {
    if (!ct)
        return;
    free(ct->type);
    free(ct->subtype);
    free(ct->media_type);
    summa_hdr_params_free(ct->params, ct->param_count);
    memset(ct, 0, sizeof(*ct));
}

/* ── Content Negotiation (Accept, Accept-Encoding, Accept-Language, Accept-Query) ── */

static void summa_hdr_media_range_free(SummaHttpMediaRange* r) {
    if (!r)
        return;
    free(r->type);
    free(r->subtype);
    free(r->media_type);
    summa_hdr_params_free(r->params, r->param_count);
    memset(r, 0, sizeof(*r));
}

bool summa_http_accept_parse(const char* raw, SummaHttpAcceptList* out) {
    if (!out)
        return false;
    memset(out, 0, sizeof(*out));
    if (!raw)
        return true;

    const char* p     = raw;
    const char* end   = raw + strlen(raw);
    size_t      order = 0u;

    while (p < end) {
        const char* seg_end = summa_hdr_find_unquoted(p, end, ',');
        const char* s       = p;
        const char* e       = seg_end;
        summa_hdr_skip_ows(&s, e);
        while (e > s && summa_hdr_is_ows(*(e - 1)))
            e--;

        if (s < e) {
            const char* cur = s;
            const char* t_s = nullptr;
            size_t      t_n = 0u;
            if (!summa_hdr_parse_token(&cur, e, &t_s, &t_n) || cur >= e || *cur != '/') {
                summa_http_accept_free(out);
                return false;
            }
            cur++;
            const char* st_s = nullptr;
            size_t      st_n = 0u;
            if (!summa_hdr_parse_token(&cur, e, &st_s, &st_n)) {
                summa_http_accept_free(out);
                return false;
            }
            /* RFC 9110 §12.5.1: "* / concrete" is invalid (wildcard type requires wildcard subtype). */
            if (t_n == 1u && t_s[0] == '*' && !(st_n == 1u && st_s[0] == '*')) {
                summa_http_accept_free(out);
                return false;
            }

            SummaHttpMediaRange item = {0};
            item.q                   = 1.0;
            item.order               = order++;
            item.type                = summa_hdr_strdup_lower_n(t_s, t_n);
            item.subtype             = summa_hdr_strdup_lower_n(st_s, st_n);
            item.media_type          = malloc(t_n + 1u + st_n + 1u);
            if (!item.type || !item.subtype || !item.media_type) {
                summa_hdr_media_range_free(&item);
                summa_http_accept_free(out);
                return false;
            }
            memcpy(item.media_type, item.type, t_n);
            item.media_type[t_n] = '/';
            memcpy(item.media_type + t_n + 1u, item.subtype, st_n);
            item.media_type[t_n + 1u + st_n] = '\0';

            bool seen_q = false;
            summa_hdr_skip_ows(&cur, e);
            while (cur < e) {
                if (*cur != ';') {
                    summa_hdr_media_range_free(&item);
                    summa_http_accept_free(out);
                    return false;
                }
                cur++;
                summa_hdr_skip_ows(&cur, e);
                if (cur >= e)
                    break;
                if (*cur == ';')
                    continue;

                const char* k_s = nullptr;
                size_t      k_n = 0u;
                if (!summa_hdr_parse_token(&cur, e, &k_s, &k_n)) {
                    summa_hdr_media_range_free(&item);
                    summa_http_accept_free(out);
                    return false;
                }
                summa_hdr_skip_ows(&cur, e);
                if (cur >= e || *cur != '=') {
                    /* Accept extensions after q may be bare tokens; before q, '=' is required. */
                    if (seen_q) {
                        summa_hdr_skip_ows(&cur, e);
                        continue;
                    }
                    summa_hdr_media_range_free(&item);
                    summa_http_accept_free(out);
                    return false;
                }
                cur++;
                summa_hdr_skip_ows(&cur, e);

                char* val = nullptr;
                if (cur < e && *cur == '"') {
                    if (!summa_hdr_parse_quoted_string(&cur, e, &val)) {
                        summa_hdr_media_range_free(&item);
                        summa_http_accept_free(out);
                        return false;
                    }
                } else {
                    const char* v_s = nullptr;
                    size_t      v_n = 0u;
                    if (!summa_hdr_parse_token(&cur, e, &v_s, &v_n)) {
                        summa_hdr_media_range_free(&item);
                        summa_http_accept_free(out);
                        return false;
                    }
                    val = summa_hdr_strdup_n(v_s, v_n);
                    if (!val) {
                        summa_hdr_media_range_free(&item);
                        summa_http_accept_free(out);
                        return false;
                    }
                }

                if (!seen_q && summa_hdr_slice_eq_ci(k_s, k_n, "q")) {
                    double qv = 1.0;
                    if (!summa_hdr_parse_qvalue(val, strlen(val), &qv)) {
                        free(val);
                        summa_hdr_media_range_free(&item);
                        summa_http_accept_free(out);
                        return false;
                    }
                    item.q = qv;
                    seen_q = true;
                    free(val);
                } else if (!seen_q) {
                    char* key = summa_hdr_strdup_lower_n(k_s, k_n);
                    if (!key || !summa_hdr_params_push(&item.params, &item.param_count, key, val)) {
                        free(key);
                        free(val);
                        summa_hdr_media_range_free(&item);
                        summa_http_accept_free(out);
                        return false;
                    }
                } else {
                    /* Accept-ext after q: ignore for media-range matching */
                    free(val);
                }
                summa_hdr_skip_ows(&cur, e);
            }

            SummaHttpMediaRange* ni = realloc(out->items, (out->count + 1u) * sizeof(*ni));
            if (!ni) {
                summa_hdr_media_range_free(&item);
                summa_http_accept_free(out);
                return false;
            }
            out->items             = ni;
            out->items[out->count] = item;
            out->count++;
        }

        p = (seg_end < end) ? (seg_end + 1) : end;
    }

    return true;
}

void summa_http_accept_free(SummaHttpAcceptList* list) {
    if (!list)
        return;
    for (size_t i = 0u; i < list->count; ++i)
        summa_hdr_media_range_free(&list->items[i]);
    free(list->items);
    memset(list, 0, sizeof(*list));
}

/* Matches candidate Content-Type against an Accept list.
 * Returns specificity (>0 if matched, 0 if no range matches) and sets *out_q. */
static int
summa_hdr_match_accept_list(const SummaHttpAcceptList* list, const SummaHttpContentType* cand, double* out_q) {
    int    best_spec = 0;
    double best_q    = 0.0;

    for (size_t i = 0u; i < list->count; ++i) {
        const SummaHttpMediaRange* r    = &list->items[i];
        int                        spec = 0;

        if (strcmp(r->type, "*") == 0 && strcmp(r->subtype, "*") == 0) {
            spec = 100;
        } else if (strcmp(r->type, cand->type) == 0 && strcmp(r->subtype, "*") == 0) {
            spec = 200;
        } else if (strcmp(r->type, cand->type) == 0 && strcmp(r->subtype, cand->subtype) == 0) {
            spec = 300;
        } else {
            continue;
        }

        /* Every parameter specified on the media range must match the candidate. */
        bool params_ok = true;
        for (size_t pi = 0u; pi < r->param_count; ++pi) {
            const char* cv = summa_http_content_type_param(cand, r->params[pi].name);
            if (!cv || !r->params[pi].value || !summa_hdr_eq_ci(cv, r->params[pi].value)) {
                params_ok = false;
                break;
            }
            spec++;
        }
        if (!params_ok)
            continue;

        /* Most specific range governs q; on equal specificity take highest q. */
        if (spec > best_spec || (spec == best_spec && r->q > best_q)) {
            best_spec = spec;
            best_q    = r->q;
        }
    }

    if (out_q)
        *out_q = best_q;
    return best_spec;
}

static int summa_hdr_q_milli(double q) {
    if (q <= 0.0)
        return 0;
    if (q >= 1.0)
        return 1000;
    return (int)(q * 1000.0 + 0.5);
}

const char*
summa_http_negotiate_content_type(const char* accept_header, const char* const* supported, size_t supported_count) {
    if (!supported || supported_count == 0u)
        return nullptr;

    /* RFC 9110 §12.5.1: missing/empty Accept header implies no preference (* / *). */
    if (!accept_header)
        return supported[0];
    const char* p   = accept_header;
    const char* end = accept_header + strlen(accept_header);
    summa_hdr_skip_ows(&p, end);
    if (p == end)
        return supported[0];

    SummaHttpAcceptList list = {0};
    if (!summa_http_accept_parse(accept_header, &list))
        return nullptr;
    if (list.count == 0u) {
        summa_http_accept_free(&list);
        return supported[0];
    }

    const char* best_candidate = nullptr;
    int         best_qm        = 0;
    int         best_spec      = 0;

    for (size_t i = 0u; i < supported_count; ++i) {
        if (!supported[i])
            continue;
        SummaHttpContentType cand = {0};
        if (!summa_http_content_type_parse(supported[i], &cand))
            continue;
        double q    = 0.0;
        int    spec = summa_hdr_match_accept_list(&list, &cand, &q);
        int    qm   = summa_hdr_q_milli(q);
        summa_http_content_type_free(&cand);

        if (spec > 0 && qm > 0) {
            if (!best_candidate || qm > best_qm || (qm == best_qm && spec > best_spec)) {
                best_candidate = supported[i];
                best_qm        = qm;
                best_spec      = spec;
            }
        }
    }

    summa_http_accept_free(&list);
    return best_candidate;
}

bool summa_http_accepts_media_type(const char* accept_header, const char* media_type) {
    if (!media_type || !*media_type)
        return false;
    const char* one[1] = {media_type};
    return summa_http_negotiate_content_type(accept_header, one, 1u) != nullptr;
}

bool summa_http_accept_tokens_parse(const char* raw, SummaHttpTokenList* out) {
    if (!out)
        return false;
    memset(out, 0, sizeof(*out));
    if (!raw)
        return true;

    const char* p     = raw;
    const char* end   = raw + strlen(raw);
    size_t      order = 0u;

    while (p < end) {
        const char* seg_end = summa_hdr_find_unquoted(p, end, ',');
        const char* s       = p;
        const char* e       = seg_end;
        summa_hdr_skip_ows(&s, e);
        while (e > s && summa_hdr_is_ows(*(e - 1)))
            e--;

        if (s < e) {
            const char* cur   = s;
            const char* tok_s = nullptr;
            size_t      tok_n = 0u;
            if (!summa_hdr_parse_token(&cur, e, &tok_s, &tok_n)) {
                summa_http_accept_tokens_free(out);
                return false;
            }
            double q = 1.0;
            summa_hdr_skip_ows(&cur, e);
            while (cur < e) {
                if (*cur != ';') {
                    summa_http_accept_tokens_free(out);
                    return false;
                }
                cur++;
                summa_hdr_skip_ows(&cur, e);
                if (cur >= e)
                    break;
                const char* k_s = nullptr;
                size_t      k_n = 0u;
                if (!summa_hdr_parse_token(&cur, e, &k_s, &k_n)) {
                    summa_http_accept_tokens_free(out);
                    return false;
                }
                summa_hdr_skip_ows(&cur, e);
                if (cur >= e || *cur != '=') {
                    summa_http_accept_tokens_free(out);
                    return false;
                }
                cur++;
                summa_hdr_skip_ows(&cur, e);
                const char* v_s = nullptr;
                size_t      v_n = 0u;
                if (!summa_hdr_parse_token(&cur, e, &v_s, &v_n)) {
                    summa_http_accept_tokens_free(out);
                    return false;
                }
                if (summa_hdr_slice_eq_ci(k_s, k_n, "q")) {
                    if (!summa_hdr_parse_qvalue(v_s, v_n, &q)) {
                        summa_http_accept_tokens_free(out);
                        return false;
                    }
                }
                summa_hdr_skip_ows(&cur, e);
            }

            char*                   tok = summa_hdr_strdup_lower_n(tok_s, tok_n);
            SummaHttpWeightedToken* ni  = realloc(out->items, (out->count + 1u) * sizeof(*ni));
            if (!tok || !ni) {
                free(tok);
                if (ni)
                    out->items = ni;
                summa_http_accept_tokens_free(out);
                return false;
            }
            out->items                   = ni;
            out->items[out->count].token = tok;
            out->items[out->count].q     = q;
            out->items[out->count].order = order++;
            out->count++;
        }

        p = (seg_end < end) ? (seg_end + 1) : end;
    }
    return true;
}

void summa_http_accept_tokens_free(SummaHttpTokenList* list) {
    if (!list)
        return;
    for (size_t i = 0u; i < list->count; ++i)
        free(list->items[i].token);
    free(list->items);
    memset(list, 0, sizeof(*list));
}

const char*
summa_http_negotiate_encoding(const char* accept_encoding, const char* const* supported, size_t supported_count) {
    if (!supported || supported_count == 0u)
        return nullptr;

    /* Missing or empty Accept-Encoding: only "identity" is acceptable per RFC 9110 §12.5.3. */
    if (!accept_encoding) {
        for (size_t i = 0u; i < supported_count; ++i) {
            if (supported[i] && summa_hdr_eq_ci(supported[i], "identity"))
                return supported[i];
        }
        return nullptr;
    }
    const char* p   = accept_encoding;
    const char* end = accept_encoding + strlen(accept_encoding);
    summa_hdr_skip_ows(&p, end);
    if (p == end) {
        for (size_t i = 0u; i < supported_count; ++i) {
            if (supported[i] && summa_hdr_eq_ci(supported[i], "identity"))
                return supported[i];
        }
        return nullptr;
    }

    SummaHttpTokenList list = {0};
    if (!summa_http_accept_tokens_parse(accept_encoding, &list))
        return nullptr;

    const char* best_cand = nullptr;
    int         best_qm   = -1;
    int         best_spec = 0;

    for (size_t i = 0u; i < supported_count; ++i) {
        if (!supported[i])
            continue;
        int    spec = 0;
        double q    = 0.0;
        for (size_t j = 0u; j < list.count; ++j) {
            int cur_spec = 0;
            if (summa_hdr_eq_ci(list.items[j].token, supported[i]))
                cur_spec = 200;
            else if (strcmp(list.items[j].token, "*") == 0)
                cur_spec = 100;
            else
                continue;

            if (cur_spec > spec || (cur_spec == spec && list.items[j].q > q)) {
                spec = cur_spec;
                q    = list.items[j].q;
            }
        }
        int qm = summa_hdr_q_milli(q);
        /* RFC 9110 §12.5.3: identity is implicitly acceptable unless explicitly excluded (identity;q=0 or *;q=0). */
        if (spec == 0 && summa_hdr_eq_ci(supported[i], "identity")) {
            spec = 1;
            qm   = 1; /* lower than explicit q > 0.001, higher than rejected */
        }
        if (spec > 0 && qm > 0) {
            if (!best_cand || qm > best_qm || (qm == best_qm && spec > best_spec)) {
                best_cand = supported[i];
                best_qm   = qm;
                best_spec = spec;
            }
        }
    }

    summa_http_accept_tokens_free(&list);
    return best_cand;
}

static bool summa_hdr_lang_prefix_ci(const char* tag, const char* prefix) {
    size_t plen = strlen(prefix);
    size_t tlen = strlen(tag);
    if (tlen <= plen)
        return false;
    for (size_t i = 0u; i < plen; ++i) {
        if (tolower((unsigned char)tag[i]) != tolower((unsigned char)prefix[i]))
            return false;
    }
    return tag[plen] == '-';
}

const char*
summa_http_negotiate_language(const char* accept_language, const char* const* supported, size_t supported_count) {
    if (!supported || supported_count == 0u)
        return nullptr;

    if (!accept_language)
        return supported[0];
    const char* p   = accept_language;
    const char* end = accept_language + strlen(accept_language);
    summa_hdr_skip_ows(&p, end);
    if (p == end)
        return supported[0];

    SummaHttpTokenList list = {0};
    if (!summa_http_accept_tokens_parse(accept_language, &list))
        return nullptr;
    if (list.count == 0u) {
        summa_http_accept_tokens_free(&list);
        return supported[0];
    }

    const char* best_cand = nullptr;
    int         best_qm   = 0;
    int         best_spec = 0;

    for (size_t i = 0u; i < supported_count; ++i) {
        if (!supported[i])
            continue;
        int    spec = 0;
        double q    = 0.0;
        for (size_t j = 0u; j < list.count; ++j) {
            const char* range    = list.items[j].token;
            int         cur_spec = 0;
            if (strcmp(range, "*") == 0) {
                cur_spec = 1;
            } else if (summa_hdr_eq_ci(supported[i], range)) {
                cur_spec = 300 + (int)strlen(range);
            } else if (summa_hdr_lang_prefix_ci(supported[i], range)) {
                /* RFC 4647 basic filtering: client range "en" matches "en-US". */
                cur_spec = 200 + (int)strlen(range);
            } else if (summa_hdr_lang_prefix_ci(range, supported[i])) {
                /* Fallback primary subtag match: client "en-US" matches server "en". */
                cur_spec = 100 + (int)strlen(supported[i]);
            } else {
                continue;
            }

            if (cur_spec > spec || (cur_spec == spec && list.items[j].q > q)) {
                spec = cur_spec;
                q    = list.items[j].q;
            }
        }
        int qm = summa_hdr_q_milli(q);
        if (spec > 0 && qm > 0) {
            if (!best_cand || qm > best_qm || (qm == best_qm && spec > best_spec)) {
                best_cand = supported[i];
                best_qm   = qm;
                best_spec = spec;
            }
        }
    }

    summa_http_accept_tokens_free(&list);
    return best_cand;
}

bool summa_http_accept_query_parse(const char* raw, SummaHttpAcceptList* out) {
    return summa_http_accept_parse(raw, out);
}

bool summa_http_accept_query_allows(const char* accept_query, const char* media_type) {
    if (!accept_query || !media_type || !*media_type)
        return false;
    const char* one[1] = {media_type};
    return summa_http_negotiate_accept_query(accept_query, one, 1u) != nullptr;
}

const char*
summa_http_negotiate_accept_query(const char* accept_query, const char* const* supported, size_t supported_count) {
    if (!accept_query || !supported || supported_count == 0u)
        return nullptr;

    SummaHttpAcceptList list = {0};
    if (!summa_http_accept_parse(accept_query, &list) || list.count == 0u) {
        summa_http_accept_free(&list);
        return nullptr;
    }

    const char* best_cand = nullptr;
    int         best_qm   = 0;
    int         best_spec = 0;

    for (size_t i = 0u; i < supported_count; ++i) {
        if (!supported[i])
            continue;
        SummaHttpContentType cand = {0};
        if (!summa_http_content_type_parse(supported[i], &cand))
            continue;
        double q    = 0.0;
        int    spec = summa_hdr_match_accept_list(&list, &cand, &q);
        int    qm   = summa_hdr_q_milli(q);
        summa_http_content_type_free(&cand);

        if (spec > 0 && qm > 0) {
            if (!best_cand || qm > best_qm || (qm == best_qm && spec > best_spec)) {
                best_cand = supported[i];
                best_qm   = qm;
                best_spec = spec;
            }
        }
    }

    summa_http_accept_free(&list);
    return best_cand;
}

/* ── Cookie & Set-Cookie (RFC 6265) ───────────────────────────────────────── */

static bool summa_hdr_cookies_parse_append(const char* raw, SummaHttpCookieList* out) {
    if (!raw)
        return true;
    const char* p   = raw;
    const char* end = raw + strlen(raw);

    while (p < end) {
        const char* seg_end = summa_hdr_find_unquoted(p, end, ';');
        const char* s       = p;
        const char* e       = seg_end;
        summa_hdr_skip_ows(&s, e);
        while (e > s && summa_hdr_is_ows(*(e - 1)))
            e--;

        if (s < e) {
            const char* eq = memchr(s, '=', (size_t)(e - s));
            if (eq && eq > s) {
                const char* ne = eq;
                while (ne > s && summa_hdr_is_ows(*(ne - 1)))
                    ne--;
                const char* vs = eq + 1;
                summa_hdr_skip_ows(&vs, e);
                const char* ve = e;
                while (ve > vs && summa_hdr_is_ows(*(ve - 1)))
                    ve--;

                if (ne > s) {
                    char* cname = summa_hdr_strdup_n(s, (size_t)(ne - s));
                    char* cval  = nullptr;
                    if (ve - vs >= 2 && *vs == '"' && *(ve - 1) == '"') {
                        const char* qp = vs;
                        if (!summa_hdr_parse_quoted_string(&qp, ve, &cval)) {
                            /* Fallback: strip outer quotes literally */
                            cval = summa_hdr_strdup_n(vs + 1, (size_t)(ve - vs - 2));
                        }
                    } else {
                        cval = summa_hdr_strdup_n(vs, (size_t)(ve - vs));
                    }

                    SummaHttpCookie* ni = realloc(out->items, (out->count + 1u) * sizeof(*ni));
                    if (!cname || !cval || !ni) {
                        free(cname);
                        free(cval);
                        if (ni)
                            out->items = ni;
                        return false;
                    }
                    out->items                   = ni;
                    out->items[out->count].name  = cname;
                    out->items[out->count].value = cval;
                    out->count++;
                }
            }
        }
        p = (seg_end < end) ? (seg_end + 1) : end;
    }
    return true;
}

bool summa_http_cookies_parse(const char* raw, SummaHttpCookieList* out) {
    if (!out)
        return false;
    memset(out, 0, sizeof(*out));
    if (!summa_hdr_cookies_parse_append(raw, out)) {
        summa_http_cookies_free(out);
        return false;
    }
    return true;
}

bool summa_http_cookies_parse_request(const SummaHttpRequest* req, SummaHttpCookieList* out) {
    if (!out)
        return false;
    memset(out, 0, sizeof(*out));
    if (!req)
        return true;
    for (size_t i = 0u; i < req->header_count; ++i) {
        if (req->headers[i].name && summa_hdr_eq_ci(req->headers[i].name, "cookie") && req->headers[i].value) {
            if (!summa_hdr_cookies_parse_append(req->headers[i].value, out)) {
                summa_http_cookies_free(out);
                return false;
            }
        }
    }
    return true;
}

const char* summa_http_cookies_get(const SummaHttpCookieList* list, const char* name) {
    if (!list || !name || !*name)
        return nullptr;
    for (size_t i = 0u; i < list->count; ++i) {
        if (list->items[i].name && strcmp(list->items[i].name, name) == 0)
            return list->items[i].value;
    }
    return nullptr;
}

void summa_http_cookies_free(SummaHttpCookieList* list) {
    if (!list)
        return;
    for (size_t i = 0u; i < list->count; ++i) {
        free(list->items[i].name);
        free(list->items[i].value);
    }
    free(list->items);
    memset(list, 0, sizeof(*list));
}

static bool summa_hdr_valid_cookie_name(const char* s) {
    if (!s || !*s)
        return false;
    for (; *s; ++s) {
        if (!summa_hdr_is_tchar((unsigned char)*s))
            return false;
    }
    return true;
}

static bool summa_hdr_valid_cookie_attr(const char* s) {
    if (!s)
        return false;
    for (; *s; ++s) {
        unsigned char c = (unsigned char)*s;
        if (c < 0x20u || c == 0x7fu || c == ';')
            return false;
    }
    return true;
}

char* summa_http_set_cookie_format(const char* name, const char* value, const SummaHttpSetCookieOpts* opts) {
    if (!summa_hdr_valid_cookie_name(name) || !value || !summa_hdr_valid_cookie_attr(value))
        return nullptr;

    SummaHdrBuf sb = {0};
    if (!summa_hdr_buf_append(&sb, name) || !summa_hdr_buf_putc(&sb, '=') || !summa_hdr_buf_append(&sb, value)) {
        free(sb.data);
        return nullptr;
    }

    if (opts) {
        if (opts->expires && *opts->expires) {
            if (!summa_hdr_valid_cookie_attr(opts->expires) || !summa_hdr_buf_append(&sb, "; Expires=") ||
                !summa_hdr_buf_append(&sb, opts->expires)) {
                free(sb.data);
                return nullptr;
            }
        }
        if (opts->has_max_age) {
            char num[48];
            snprintf(num, sizeof(num), "; Max-Age=%" PRId64, opts->max_age);
            if (!summa_hdr_buf_append(&sb, num)) {
                free(sb.data);
                return nullptr;
            }
        }
        if (opts->domain && *opts->domain) {
            if (!summa_hdr_valid_cookie_attr(opts->domain) || !summa_hdr_buf_append(&sb, "; Domain=") ||
                !summa_hdr_buf_append(&sb, opts->domain)) {
                free(sb.data);
                return nullptr;
            }
        }
        if (opts->path && *opts->path) {
            if (!summa_hdr_valid_cookie_attr(opts->path) || !summa_hdr_buf_append(&sb, "; Path=") ||
                !summa_hdr_buf_append(&sb, opts->path)) {
                free(sb.data);
                return nullptr;
            }
        }
        if (opts->secure && !summa_hdr_buf_append(&sb, "; Secure")) {
            free(sb.data);
            return nullptr;
        }
        if (opts->http_only && !summa_hdr_buf_append(&sb, "; HttpOnly")) {
            free(sb.data);
            return nullptr;
        }
        const char* ss = nullptr;
        switch (opts->same_site) {
        case SUMMA_HTTP_SAMESITE_STRICT:
            ss = "; SameSite=Strict";
            break;
        case SUMMA_HTTP_SAMESITE_LAX:
            ss = "; SameSite=Lax";
            break;
        case SUMMA_HTTP_SAMESITE_NONE:
            ss = "; SameSite=None";
            break;
        case SUMMA_HTTP_SAMESITE_NONE_UNSET:
        default:
            break;
        }
        if (ss && !summa_hdr_buf_append(&sb, ss)) {
            free(sb.data);
            return nullptr;
        }
    }

    return sb.data;
}

bool summa_http_response_set_cookie(SummaHttpResponse*            resp,
                                    const char*                   name,
                                    const char*                   value,
                                    const SummaHttpSetCookieOpts* opts) {
    if (!resp)
        return false;
    char* formatted = summa_http_set_cookie_format(name, value, opts);
    if (!formatted)
        return false;
    bool ok = summa_http_headers_append(resp, "Set-Cookie", formatted);
    free(formatted);
    return ok;
}

/* ── Authorization & Base64 (RFC 9110 §11.6.2, RFC 7617, RFC 4648) ───────── */

static int summa_hdr_b64_val(unsigned char c) {
    if (c >= 'A' && c <= 'Z')
        return (int)(c - 'A');
    if (c >= 'a' && c <= 'z')
        return (int)(c - 'a' + 26);
    if (c >= '0' && c <= '9')
        return (int)(c - '0' + 52);
    if (c == '+')
        return 62;
    if (c == '/')
        return 63;
    return -1;
}

bool summa_http_base64_decode(const char* input, size_t input_len, uint8_t** out_bytes, size_t* out_len) {
    if (!input || !out_bytes || !out_len)
        return false;
    *out_bytes = nullptr;
    *out_len   = 0u;

    if (input_len == 0u) {
        uint8_t* empty = malloc(1u);
        if (!empty)
            return false;
        empty[0]   = 0u;
        *out_bytes = empty;
        *out_len   = 0u;
        return true;
    }
    if ((input_len % 4u) != 0u)
        return false;

    size_t pad = 0u;
    if (input[input_len - 1u] == '=')
        pad++;
    if (input_len >= 2u && input[input_len - 2u] == '=')
        pad++;

    size_t   decoded_len = (input_len / 4u) * 3u - pad;
    uint8_t* buf         = malloc(decoded_len + 1u);
    if (!buf)
        return false;

    size_t out_pos = 0u;
    for (size_t i = 0u; i < input_len; i += 4u) {
        bool is_last = (i + 4u == input_len);
        int  v0      = summa_hdr_b64_val((unsigned char)input[i]);
        int  v1      = summa_hdr_b64_val((unsigned char)input[i + 1u]);
        int  v2      = (input[i + 2u] == '=') ? -2 : summa_hdr_b64_val((unsigned char)input[i + 2u]);
        int  v3      = (input[i + 3u] == '=') ? -2 : summa_hdr_b64_val((unsigned char)input[i + 3u]);

        if (v0 < 0 || v1 < 0 || v2 == -1 || v3 == -1) {
            free(buf);
            return false;
        }
        if ((v2 == -2 || v3 == -2) && !is_last) {
            free(buf);
            return false;
        }
        if (v2 == -2 && v3 != -2) {
            free(buf);
            return false;
        }

        buf[out_pos++] = (uint8_t)((v0 << 2) | (v1 >> 4));
        if (v2 != -2) {
            buf[out_pos++] = (uint8_t)(((v1 & 0x0f) << 4) | (v2 >> 2));
            if (v3 != -2)
                buf[out_pos++] = (uint8_t)(((v2 & 0x03) << 6) | v3);
        }
    }

    buf[out_pos] = 0u;
    *out_bytes   = buf;
    *out_len     = out_pos;
    return true;
}

bool summa_http_authorization_parse(const char* raw, SummaHttpAuthorization* out) {
    if (!raw || !out)
        return false;
    memset(out, 0, sizeof(*out));

    const char* p   = raw;
    const char* end = raw + strlen(raw);
    summa_hdr_skip_ows(&p, end);

    const char* s_s = nullptr;
    size_t      s_n = 0u;
    if (!summa_hdr_parse_token(&p, end, &s_s, &s_n))
        return false;

    /* Must be separated from credentials by at least one SP/HTAB. */
    if (p >= end || !summa_hdr_is_ows(*p))
        return false;
    summa_hdr_skip_ows(&p, end);
    while (end > p && summa_hdr_is_ows(*(end - 1)))
        end--;
    if (p >= end)
        return false;

    out->scheme    = summa_hdr_strdup_n(s_s, s_n);
    out->token     = summa_hdr_strdup_n(p, (size_t)(end - p));
    out->is_basic  = summa_hdr_slice_eq_ci(s_s, s_n, "basic");
    out->is_bearer = summa_hdr_slice_eq_ci(s_s, s_n, "bearer");
    if (!out->scheme || !out->token) {
        summa_http_authorization_free(out);
        return false;
    }

    if (out->is_basic) {
        uint8_t* decoded     = nullptr;
        size_t   decoded_len = 0u;
        if (!summa_http_base64_decode(out->token, strlen(out->token), &decoded, &decoded_len)) {
            summa_http_authorization_free(out);
            return false;
        }
        /* Reject embedded NUL bytes in Basic user:pass credentials. */
        if (memchr(decoded, '\0', decoded_len) != nullptr) {
            free(decoded);
            summa_http_authorization_free(out);
            return false;
        }
        const uint8_t* colon = memchr(decoded, ':', decoded_len);
        if (!colon) {
            free(decoded);
            summa_http_authorization_free(out);
            return false;
        }
        size_t ulen     = (size_t)(colon - decoded);
        size_t plen     = decoded_len - ulen - 1u;
        out->basic_user = summa_hdr_strdup_n((const char*)decoded, ulen);
        out->basic_pass = summa_hdr_strdup_n((const char*)(colon + 1), plen);
        free(decoded);
        if (!out->basic_user || !out->basic_pass) {
            summa_http_authorization_free(out);
            return false;
        }
    }

    return true;
}

void summa_http_authorization_free(SummaHttpAuthorization* auth) {
    if (!auth)
        return;
    free(auth->scheme);
    free(auth->token);
    free(auth->basic_user);
    free(auth->basic_pass);
    memset(auth, 0, sizeof(*auth));
}

/* ── Range & Content-Range (RFC 9110 §14) ─────────────────────────────────── */

bool summa_http_range_parse(const char* raw, SummaHttpRangeList* out) {
    if (!raw || !out)
        return false;
    memset(out, 0, sizeof(*out));

    const char* p   = raw;
    const char* end = raw + strlen(raw);
    summa_hdr_skip_ows(&p, end);
    while (end > p && summa_hdr_is_ows(*(end - 1)))
        end--;

    /* Expect "bytes=" (case-insensitive unit). */
    if ((size_t)(end - p) < 6u || !summa_hdr_slice_eq_ci(p, 5u, "bytes") || p[5] != '=')
        return false;
    p += 6;
    if (p >= end)
        return false;

    while (p < end) {
        const char* comma = memchr(p, ',', (size_t)(end - p));
        const char* s     = p;
        const char* e     = comma ? comma : end;
        summa_hdr_skip_ows(&s, e);
        while (e > s && summa_hdr_is_ows(*(e - 1)))
            e--;

        const char* dash = memchr(s, '-', (size_t)(e - s));
        if (!dash || s == e) {
            summa_http_range_free(out);
            return false;
        }
        /* Ensure there is only a single '-' in the spec. */
        if (memchr(dash + 1, '-', (size_t)(e - (dash + 1))) != nullptr) {
            summa_http_range_free(out);
            return false;
        }

        size_t             left_len  = (size_t)(dash - s);
        size_t             right_len = (size_t)(e - (dash + 1));
        SummaHttpByteRange r         = {0};

        if (left_len == 0u && right_len == 0u) {
            summa_http_range_free(out);
            return false;
        } else if (left_len == 0u) {
            /* Suffix range: -N */
            r.kind = SUMMA_HTTP_RANGE_SUFFIX;
            if (!summa_hdr_parse_u64(dash + 1, right_len, &r.suffix_len)) {
                summa_http_range_free(out);
                return false;
            }
        } else if (right_len == 0u) {
            /* Open range: start- */
            r.kind = SUMMA_HTTP_RANGE_OPEN;
            if (!summa_hdr_parse_u64(s, left_len, &r.start)) {
                summa_http_range_free(out);
                return false;
            }
        } else {
            /* Explicit range: start-end */
            r.kind = SUMMA_HTTP_RANGE_EXPLICIT;
            if (!summa_hdr_parse_u64(s, left_len, &r.start) || !summa_hdr_parse_u64(dash + 1, right_len, &r.end)) {
                summa_http_range_free(out);
                return false;
            }
            if (r.start > r.end) {
                summa_http_range_free(out);
                return false;
            }
        }

        SummaHttpByteRange* ni = realloc(out->items, (out->count + 1u) * sizeof(*ni));
        if (!ni) {
            summa_http_range_free(out);
            return false;
        }
        out->items             = ni;
        out->items[out->count] = r;
        out->count++;

        if (!comma)
            break;
        p = comma + 1;
        if (p >= end) {
            /* Trailing comma with empty spec */
            summa_http_range_free(out);
            return false;
        }
    }

    return out->count > 0u;
}

void summa_http_range_free(SummaHttpRangeList* list) {
    if (!list)
        return;
    free(list->items);
    memset(list, 0, sizeof(*list));
}

SummaHttpRangeStatus summa_http_range_resolve(const SummaHttpByteRange* range,
                                              uint64_t                  total_size,
                                              uint64_t*                 out_start,
                                              uint64_t*                 out_end) {
    if (!range)
        return SUMMA_HTTP_RANGE_MALFORMED;

    if (range->kind == SUMMA_HTTP_RANGE_EXPLICIT && range->start > range->end)
        return SUMMA_HTTP_RANGE_MALFORMED;

    if (total_size == 0u)
        return SUMMA_HTTP_RANGE_UNSATISFIABLE;

    uint64_t rs = 0u;
    uint64_t re = 0u;

    switch (range->kind) {
    case SUMMA_HTTP_RANGE_EXPLICIT:
        if (range->start >= total_size)
            return SUMMA_HTTP_RANGE_UNSATISFIABLE;
        rs = range->start;
        re = (range->end >= total_size) ? (total_size - 1u) : range->end;
        break;
    case SUMMA_HTTP_RANGE_OPEN:
        if (range->start >= total_size)
            return SUMMA_HTTP_RANGE_UNSATISFIABLE;
        rs = range->start;
        re = total_size - 1u;
        break;
    case SUMMA_HTTP_RANGE_SUFFIX:
        if (range->suffix_len == 0u)
            return SUMMA_HTTP_RANGE_UNSATISFIABLE;
        rs = (range->suffix_len >= total_size) ? 0u : (total_size - range->suffix_len);
        re = total_size - 1u;
        break;
    default:
        return SUMMA_HTTP_RANGE_MALFORMED;
    }

    if (out_start)
        *out_start = rs;
    if (out_end)
        *out_end = re;
    return SUMMA_HTTP_RANGE_OK;
}

SummaHttpRangeStatus
summa_http_range_parse_and_resolve(const char* raw, uint64_t total_size, uint64_t* out_start, uint64_t* out_end) {
    SummaHttpRangeList list = {0};
    if (!summa_http_range_parse(raw, &list) || list.count == 0u) {
        summa_http_range_free(&list);
        return SUMMA_HTTP_RANGE_MALFORMED;
    }
    SummaHttpRangeStatus st = summa_http_range_resolve(&list.items[0], total_size, out_start, out_end);
    summa_http_range_free(&list);
    return st;
}

size_t summa_http_content_range_format(
    char* buf, size_t buf_cap, uint64_t start, uint64_t end, uint64_t total_size, bool known_total) {
    if (start > end)
        return 0u;
    if (known_total && end >= total_size)
        return 0u;
    int n = known_total ? snprintf(buf, buf_cap, "bytes %" PRIu64 "-%" PRIu64 "/%" PRIu64, start, end, total_size)
                        : snprintf(buf, buf_cap, "bytes %" PRIu64 "-%" PRIu64 "/*", start, end);
    return n > 0 ? (size_t)n : 0u;
}

size_t summa_http_content_range_format_unsatisfiable(char* buf, size_t buf_cap, uint64_t total_size) {
    int n = snprintf(buf, buf_cap, "bytes */%" PRIu64, total_size);
    return n > 0 ? (size_t)n : 0u;
}

/* ── Cache-Control Directive Parser (RFC 9111 §5.2) ───────────────────────── */

bool summa_http_cache_control_parse(const char* raw, SummaHttpCacheControl* out) {
    if (!out)
        return false;
    memset(out, 0, sizeof(*out));
    if (!raw)
        return true;

    const char* p   = raw;
    const char* end = raw + strlen(raw);

    while (p < end) {
        const char* seg_end = summa_hdr_find_unquoted(p, end, ',');
        const char* s       = p;
        const char* e       = seg_end;
        summa_hdr_skip_ows(&s, e);
        while (e > s && summa_hdr_is_ows(*(e - 1)))
            e--;

        if (s < e) {
            const char* cur = s;
            const char* k_s = nullptr;
            size_t      k_n = 0u;
            if (!summa_hdr_parse_token(&cur, e, &k_s, &k_n)) {
                summa_http_cache_control_free(out);
                return false;
            }
            summa_hdr_skip_ows(&cur, e);
            char* val = nullptr;
            if (cur < e) {
                if (*cur != '=') {
                    summa_http_cache_control_free(out);
                    return false;
                }
                cur++;
                summa_hdr_skip_ows(&cur, e);
                if (cur < e && *cur == '"') {
                    if (!summa_hdr_parse_quoted_string(&cur, e, &val)) {
                        summa_http_cache_control_free(out);
                        return false;
                    }
                } else {
                    const char* v_s = nullptr;
                    size_t      v_n = 0u;
                    if (!summa_hdr_parse_token(&cur, e, &v_s, &v_n)) {
                        summa_http_cache_control_free(out);
                        return false;
                    }
                    val = summa_hdr_strdup_n(v_s, v_n);
                    if (!val) {
                        summa_http_cache_control_free(out);
                        return false;
                    }
                }
                summa_hdr_skip_ows(&cur, e);
                if (cur != e) {
                    free(val);
                    summa_http_cache_control_free(out);
                    return false;
                }
            }

            char* key = summa_hdr_strdup_lower_n(k_s, k_n);
            if (!key || !summa_hdr_params_push(&out->directives, &out->directive_count, key, val)) {
                free(key);
                free(val);
                summa_http_cache_control_free(out);
                return false;
            }

            uint64_t secs = 0u;
            if (strcmp(key, "no-cache") == 0) {
                out->no_cache = true;
            } else if (strcmp(key, "no-store") == 0) {
                out->no_store = true;
            } else if (strcmp(key, "no-transform") == 0) {
                out->no_transform = true;
            } else if (strcmp(key, "only-if-cached") == 0) {
                out->only_if_cached = true;
            } else if (strcmp(key, "must-revalidate") == 0) {
                out->must_revalidate = true;
            } else if (strcmp(key, "proxy-revalidate") == 0) {
                out->proxy_revalidate = true;
            } else if (strcmp(key, "public") == 0) {
                out->is_public = true;
            } else if (strcmp(key, "private") == 0) {
                out->is_private = true;
            } else if (strcmp(key, "immutable") == 0) {
                out->immutable = true;
            } else if (strcmp(key, "max-age") == 0 && val && summa_hdr_parse_u64(val, strlen(val), &secs)) {
                out->has_max_age = true;
                out->max_age     = secs;
            } else if (strcmp(key, "s-maxage") == 0 && val && summa_hdr_parse_u64(val, strlen(val), &secs)) {
                out->has_s_maxage = true;
                out->s_maxage     = secs;
            } else if (strcmp(key, "max-stale") == 0) {
                out->has_max_stale = true;
                if (val && summa_hdr_parse_u64(val, strlen(val), &secs))
                    out->max_stale = secs;
                else
                    out->max_stale = UINT64_MAX;
            } else if (strcmp(key, "min-fresh") == 0 && val && summa_hdr_parse_u64(val, strlen(val), &secs)) {
                out->has_min_fresh = true;
                out->min_fresh     = secs;
            } else if (strcmp(key, "stale-while-revalidate") == 0 && val &&
                       summa_hdr_parse_u64(val, strlen(val), &secs)) {
                out->has_stale_while_revalidate = true;
                out->stale_while_revalidate     = secs;
            } else if (strcmp(key, "stale-if-error") == 0 && val && summa_hdr_parse_u64(val, strlen(val), &secs)) {
                out->has_stale_if_error = true;
                out->stale_if_error     = secs;
            }
        }

        p = (seg_end < end) ? (seg_end + 1) : end;
    }

    return true;
}

bool summa_http_cache_control_has(const SummaHttpCacheControl* cc, const char* name) {
    if (!cc || !name || !*name)
        return false;
    for (size_t i = 0u; i < cc->directive_count; ++i) {
        if (cc->directives[i].name && summa_hdr_eq_ci(cc->directives[i].name, name))
            return true;
    }
    return false;
}

const char* summa_http_cache_control_get(const SummaHttpCacheControl* cc, const char* name) {
    if (!cc || !name || !*name)
        return nullptr;
    for (size_t i = 0u; i < cc->directive_count; ++i) {
        if (cc->directives[i].name && summa_hdr_eq_ci(cc->directives[i].name, name))
            return cc->directives[i].value;
    }
    return nullptr;
}

void summa_http_cache_control_free(SummaHttpCacheControl* cc) {
    if (!cc)
        return;
    summa_hdr_params_free(cc->directives, cc->directive_count);
    memset(cc, 0, sizeof(*cc));
}

/* ── ETag / If-Match / If-None-Match (RFC 9110 §8.8.3, §13.1) ─────────────── */

static bool summa_hdr_parse_etag_slice(const char* s, const char* e, SummaHttpETag* out) {
    memset(out, 0, sizeof(*out));
    summa_hdr_skip_ows(&s, e);
    while (e > s && summa_hdr_is_ows(*(e - 1)))
        e--;

    if ((size_t)(e - s) < 2u)
        return false;

    /* RFC 9110 §8.8.3.1: weak indicator W/ is case-sensitive. */
    bool weak = false;
    if ((size_t)(e - s) >= 4u && s[0] == 'W' && s[1] == '/') {
        weak = true;
        s += 2;
    }

    if ((size_t)(e - s) < 2u || *s != '"' || *(e - 1) != '"')
        return false;

    const char* inner_s = s + 1;
    const char* inner_e = e - 1;
    for (const char* c = inner_s; c < inner_e; ++c) {
        unsigned char uc = (unsigned char)*c;
        /* RFC 9110 §8.8.3: etagc = %x21 / %x23-7E / obs-text (no DQUOTE or CTLs) */
        if (uc == '"' || uc < 0x21u || uc == 0x7fu) {
            /* Allow SP? Actually RFC 9110 forbids SP inside etagc, though some servers emit it; reject CTL & '"' */
            if (uc != ' ')
                return false;
        }
    }

    out->weak = weak;
    out->tag  = summa_hdr_strdup_n(inner_s, (size_t)(inner_e - inner_s));
    return out->tag != nullptr;
}

bool summa_http_etag_parse(const char* raw, SummaHttpETag* out) {
    if (!raw || !out)
        return false;
    return summa_hdr_parse_etag_slice(raw, raw + strlen(raw), out);
}

void summa_http_etag_free(SummaHttpETag* etag) {
    if (!etag)
        return;
    free(etag->tag);
    memset(etag, 0, sizeof(*etag));
}

bool summa_http_etag_strong_eq(const SummaHttpETag* a, const SummaHttpETag* b) {
    if (!a || !b || !a->tag || !b->tag)
        return false;
    if (a->weak || b->weak)
        return false;
    return strcmp(a->tag, b->tag) == 0;
}

bool summa_http_etag_weak_eq(const SummaHttpETag* a, const SummaHttpETag* b) {
    if (!a || !b || !a->tag || !b->tag)
        return false;
    return strcmp(a->tag, b->tag) == 0;
}

bool summa_http_etag_list_parse(const char* raw, SummaHttpETagList* out) {
    if (!raw || !out)
        return false;
    memset(out, 0, sizeof(*out));

    const char* p   = raw;
    const char* end = raw + strlen(raw);
    summa_hdr_skip_ows(&p, end);
    while (end > p && summa_hdr_is_ows(*(end - 1)))
        end--;
    if (p == end)
        return false;

    if ((size_t)(end - p) == 1u && *p == '*') {
        out->is_wildcard = true;
        return true;
    }

    while (p < end) {
        const char* seg_end = summa_hdr_find_unquoted(p, end, ',');
        const char* s       = p;
        const char* e       = seg_end;
        summa_hdr_skip_ows(&s, e);
        while (e > s && summa_hdr_is_ows(*(e - 1)))
            e--;

        if (s < e) {
            SummaHttpETag tag = {0};
            if (!summa_hdr_parse_etag_slice(s, e, &tag)) {
                summa_http_etag_list_free(out);
                return false;
            }
            SummaHttpETag* ni = realloc(out->items, (out->count + 1u) * sizeof(*ni));
            if (!ni) {
                summa_http_etag_free(&tag);
                summa_http_etag_list_free(out);
                return false;
            }
            out->items             = ni;
            out->items[out->count] = tag;
            out->count++;
        }
        p = (seg_end < end) ? (seg_end + 1) : end;
    }

    return out->count > 0u;
}

void summa_http_etag_list_free(SummaHttpETagList* list) {
    if (!list)
        return;
    for (size_t i = 0u; i < list->count; ++i)
        summa_http_etag_free(&list->items[i]);
    free(list->items);
    memset(list, 0, sizeof(*list));
}

bool summa_http_if_match(const char* if_match_header, const char* current_etag) {
    if (!if_match_header || !current_etag)
        return false;
    SummaHttpETag cur = {0};
    if (!summa_http_etag_parse(current_etag, &cur))
        return false;
    SummaHttpETagList list = {0};
    if (!summa_http_etag_list_parse(if_match_header, &list)) {
        summa_http_etag_free(&cur);
        return false;
    }
    bool matched = list.is_wildcard;
    for (size_t i = 0u; !matched && i < list.count; ++i) {
        if (summa_http_etag_strong_eq(&list.items[i], &cur))
            matched = true;
    }
    summa_http_etag_list_free(&list);
    summa_http_etag_free(&cur);
    return matched;
}

bool summa_http_if_none_match(const char* if_none_match_header, const char* current_etag) {
    if (!if_none_match_header || !current_etag)
        return false;
    SummaHttpETag cur = {0};
    if (!summa_http_etag_parse(current_etag, &cur))
        return false;
    SummaHttpETagList list = {0};
    if (!summa_http_etag_list_parse(if_none_match_header, &list)) {
        summa_http_etag_free(&cur);
        return false;
    }
    bool matched = list.is_wildcard;
    for (size_t i = 0u; !matched && i < list.count; ++i) {
        if (summa_http_etag_weak_eq(&list.items[i], &cur))
            matched = true;
    }
    summa_http_etag_list_free(&list);
    summa_http_etag_free(&cur);
    return matched;
}

/* ── Proxy Forwarding (RFC 7239 Forwarded & X-Forwarded-*) ────────────────── */

static void summa_hdr_forwarded_entry_free(SummaHttpForwardedEntry* e) {
    if (!e)
        return;
    free(e->for_val);
    free(e->by_val);
    free(e->host);
    free(e->proto);
    summa_hdr_params_free(e->extensions, e->extension_count);
    memset(e, 0, sizeof(*e));
}

bool summa_http_forwarded_parse(const char* raw, SummaHttpForwardedList* out) {
    if (!out)
        return false;
    memset(out, 0, sizeof(*out));
    if (!raw)
        return true;

    const char* p   = raw;
    const char* end = raw + strlen(raw);

    while (p < end) {
        const char* elem_end = summa_hdr_find_unquoted(p, end, ',');
        const char* s        = p;
        const char* e        = elem_end;
        summa_hdr_skip_ows(&s, e);
        while (e > s && summa_hdr_is_ows(*(e - 1)))
            e--;

        if (s < e) {
            SummaHttpForwardedEntry entry = {0};
            const char*             cur   = s;
            bool                    any   = false;

            while (cur < e) {
                const char* pair_end = summa_hdr_find_unquoted(cur, e, ';');
                const char* ps       = cur;
                const char* pe       = pair_end;
                summa_hdr_skip_ows(&ps, pe);
                while (pe > ps && summa_hdr_is_ows(*(pe - 1)))
                    pe--;

                if (ps < pe) {
                    const char* k_s = nullptr;
                    size_t      k_n = 0u;
                    if (!summa_hdr_parse_token(&ps, pe, &k_s, &k_n)) {
                        summa_hdr_forwarded_entry_free(&entry);
                        summa_http_forwarded_free(out);
                        return false;
                    }
                    summa_hdr_skip_ows(&ps, pe);
                    if (ps >= pe || *ps != '=') {
                        summa_hdr_forwarded_entry_free(&entry);
                        summa_http_forwarded_free(out);
                        return false;
                    }
                    ps++;
                    summa_hdr_skip_ows(&ps, pe);

                    char* val = nullptr;
                    if (ps < pe && *ps == '"') {
                        if (!summa_hdr_parse_quoted_string(&ps, pe, &val)) {
                            summa_hdr_forwarded_entry_free(&entry);
                            summa_http_forwarded_free(out);
                            return false;
                        }
                    } else {
                        const char* v_s = nullptr;
                        size_t      v_n = 0u;
                        if (!summa_hdr_parse_token(&ps, pe, &v_s, &v_n)) {
                            summa_hdr_forwarded_entry_free(&entry);
                            summa_http_forwarded_free(out);
                            return false;
                        }
                        val = summa_hdr_strdup_n(v_s, v_n);
                        if (!val) {
                            summa_hdr_forwarded_entry_free(&entry);
                            summa_http_forwarded_free(out);
                            return false;
                        }
                    }
                    summa_hdr_skip_ows(&ps, pe);
                    if (ps != pe) {
                        free(val);
                        summa_hdr_forwarded_entry_free(&entry);
                        summa_http_forwarded_free(out);
                        return false;
                    }

                    if (summa_hdr_slice_eq_ci(k_s, k_n, "for")) {
                        free(entry.for_val);
                        entry.for_val = val;
                    } else if (summa_hdr_slice_eq_ci(k_s, k_n, "by")) {
                        free(entry.by_val);
                        entry.by_val = val;
                    } else if (summa_hdr_slice_eq_ci(k_s, k_n, "host")) {
                        free(entry.host);
                        entry.host = val;
                    } else if (summa_hdr_slice_eq_ci(k_s, k_n, "proto")) {
                        free(entry.proto);
                        entry.proto = val;
                    } else {
                        char* key = summa_hdr_strdup_lower_n(k_s, k_n);
                        if (!key || !summa_hdr_params_push(&entry.extensions, &entry.extension_count, key, val)) {
                            free(key);
                            free(val);
                            summa_hdr_forwarded_entry_free(&entry);
                            summa_http_forwarded_free(out);
                            return false;
                        }
                    }
                    any = true;
                }
                cur = (pair_end < e) ? (pair_end + 1) : e;
            }

            if (any) {
                SummaHttpForwardedEntry* ni = realloc(out->items, (out->count + 1u) * sizeof(*ni));
                if (!ni) {
                    summa_hdr_forwarded_entry_free(&entry);
                    summa_http_forwarded_free(out);
                    return false;
                }
                out->items             = ni;
                out->items[out->count] = entry;
                out->count++;
            } else {
                summa_hdr_forwarded_entry_free(&entry);
            }
        }

        p = (elem_end < end) ? (elem_end + 1) : end;
    }

    return true;
}

void summa_http_forwarded_free(SummaHttpForwardedList* list) {
    if (!list)
        return;
    for (size_t i = 0u; i < list->count; ++i)
        summa_hdr_forwarded_entry_free(&list->items[i]);
    free(list->items);
    memset(list, 0, sizeof(*list));
}

bool summa_http_x_forwarded_for_parse(const char* raw, SummaHttpStringList* out) {
    if (!out)
        return false;
    memset(out, 0, sizeof(*out));
    if (!raw)
        return true;

    const char* p   = raw;
    const char* end = raw + strlen(raw);
    while (p < end) {
        const char* comma = memchr(p, ',', (size_t)(end - p));
        const char* s     = p;
        const char* e     = comma ? comma : end;
        summa_hdr_skip_ows(&s, e);
        while (e > s && summa_hdr_is_ows(*(e - 1)))
            e--;

        if (s < e) {
            char*  copy = summa_hdr_strdup_n(s, (size_t)(e - s));
            char** ni   = realloc(out->items, (out->count + 1u) * sizeof(*ni));
            if (!copy || !ni) {
                free(copy);
                if (ni)
                    out->items = ni;
                summa_http_string_list_free(out);
                return false;
            }
            out->items             = ni;
            out->items[out->count] = copy;
            out->count++;
        }
        p = comma ? (comma + 1) : end;
    }
    return true;
}

void summa_http_string_list_free(SummaHttpStringList* list) {
    if (!list)
        return;
    for (size_t i = 0u; i < list->count; ++i)
        free(list->items[i]);
    free(list->items);
    memset(list, 0, sizeof(*list));
}

static char* summa_hdr_first_csv_token(const char* raw) {
    if (!raw)
        return nullptr;
    const char* p     = raw;
    const char* end   = raw + strlen(raw);
    const char* comma = memchr(p, ',', (size_t)(end - p));
    if (comma)
        end = comma;
    summa_hdr_skip_ows(&p, end);
    while (end > p && summa_hdr_is_ows(*(end - 1)))
        end--;
    if (p >= end)
        return nullptr;
    return summa_hdr_strdup_n(p, (size_t)(end - p));
}

bool summa_http_request_forwarded_origin(const SummaHttpRequest* req, SummaHttpClientOrigin* out) {
    if (!req || !out)
        return false;
    memset(out, 0, sizeof(*out));

    /* 1. RFC 7239 Forwarded (preferred) */
    char* fwd_raw = summa_http_request_header_joined(req, "forwarded");
    if (fwd_raw) {
        SummaHttpForwardedList flist = {0};
        if (summa_http_forwarded_parse(fwd_raw, &flist) && flist.count > 0u) {
            if (flist.items[0].for_val)
                out->client_ip = summa_hdr_strdup(flist.items[0].for_val);
            if (flist.items[0].proto)
                out->proto = summa_hdr_strdup(flist.items[0].proto);
            if (flist.items[0].host)
                out->host = summa_hdr_strdup(flist.items[0].host);
        }
        summa_http_forwarded_free(&flist);
        free(fwd_raw);
    }

    /* 2. X-Forwarded-For / remote_addr fallback */
    if (!out->client_ip) {
        char* xff_raw = summa_http_request_header_joined(req, "x-forwarded-for");
        if (xff_raw) {
            SummaHttpStringList ips = {0};
            if (summa_http_x_forwarded_for_parse(xff_raw, &ips) && ips.count > 0u)
                out->client_ip = summa_hdr_strdup(ips.items[0]);
            summa_http_string_list_free(&ips);
            free(xff_raw);
        }
    }
    if (!out->client_ip && req->remote_addr[0] != '\0')
        out->client_ip = summa_hdr_strdup(req->remote_addr);

    /* 3. X-Forwarded-Proto fallback */
    if (!out->proto) {
        const char* xfp = summa_http_request_header(req, "x-forwarded-proto");
        if (xfp)
            out->proto = summa_hdr_first_csv_token(xfp);
    }

    /* 4. X-Forwarded-Host / Host fallback */
    if (!out->host) {
        const char* xfh = summa_http_request_header(req, "x-forwarded-host");
        if (xfh)
            out->host = summa_hdr_first_csv_token(xfh);
    }
    if (!out->host) {
        const char* h = summa_http_request_header(req, "host");
        if (h && *h)
            out->host = summa_hdr_strdup(h);
    }

    return true;
}

void summa_http_client_origin_free(SummaHttpClientOrigin* origin) {
    if (!origin)
        return;
    free(origin->client_ip);
    free(origin->proto);
    free(origin->host);
    memset(origin, 0, sizeof(*origin));
}

#endif /* SUMMA_HTTP_HEADERS_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_HEADERS_IMPLEMENTATION */

/* ── Optional Scheme Bindings Implementation ──────────────────────────────── */
#ifdef SUMMA_HTTP_HEADERS_SCHEME_IMPLEMENTATION
#ifndef SUMMA_HTTP_HEADERS_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_HEADERS_SCHEME_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

/* ── Scheme Alist Inspection Helpers ──────────────────────────────────────── */

static bool summa_http_hdrs_scm_eq_ci(const char* a, const char* b) {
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

static bool summa_http_hdrs_scm_key_matches(const SummaSchemeValue* k, const char* target) {
    if (!k)
        return false;
    if (k->type == SummaSchemeSymbolType && k->value.symbol.value)
        return summa_http_hdrs_scm_eq_ci(k->value.symbol.value->value, target);
    if (k->type == SummaSchemeStringType && k->value.string.value && k->value.string.value->value)
        return summa_http_hdrs_scm_eq_ci(k->value.string.value->value, target);
    return false;
}

static const char* summa_http_hdrs_scm_as_cstr(const SummaSchemeValue* v) {
    if (!v)
        return nullptr;
    if (v->type == SummaSchemeStringType && v->value.string.value)
        return v->value.string.value->value ? v->value.string.value->value : "";
    if (v->type == SummaSchemeSymbolType && v->value.symbol.value)
        return v->value.symbol.value->value;
    return nullptr;
}

static const SummaSchemeValue* summa_http_hdrs_scm_entry_val(const SummaSchemeValue* entry,
                                                             SummaSchemeValue*       storage) {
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

static SummaSchemeValue summa_http_hdrs_scm_make_assoc(const char* key, SummaSchemeValue val) {
    return summa_scheme_pair_make(summa_make_scheme_symbol(key), val);
}

/* Extracts the `headers` list from a Scheme request alist into a temporary SummaHttpHeader array.
 * The `name` and `value` pointers borrow directly from the Scheme strings (do NOT free individual strings;
 * only free `*out_headers`). */
static bool
summa_http_hdrs_scm_extract_headers(const SummaSchemeValue* req, SummaHttpHeader** out_headers, size_t* out_count) {
    *out_headers = nullptr;
    *out_count   = 0u;
    if (!req || req->type != SummaSchemePairType)
        return false;

    SummaSchemeValue hdrs_val = summa_make_scheme_null();
    bool             found    = false;
    SummaSchemeValue cur      = *req;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type == SummaSchemePairType && entry->value.pair &&
            summa_http_hdrs_scm_key_matches(&entry->value.pair->car, "headers")) {
            SummaSchemeValue hc = entry->value.pair->cdr;
            if (hc.type == SummaSchemePairType && hc.value.pair && hc.value.pair->cdr.type == SummaSchemeNullType &&
                (hc.value.pair->car.type == SummaSchemeNullType ||
                 (hc.value.pair->car.type == SummaSchemePairType && hc.value.pair->car.value.pair &&
                  hc.value.pair->car.value.pair->car.type == SummaSchemePairType))) {
                hc = hc.value.pair->car;
            }
            hdrs_val = hc;
            found    = true;
            break;
        }
        cur = cur.value.pair->cdr;
    }
    if (!found)
        return true;

    SummaHttpHeader* arr   = nullptr;
    size_t           count = 0u;
    size_t           cap   = 0u;

    while (hdrs_val.type == SummaSchemePairType && hdrs_val.value.pair) {
        const SummaSchemeValue* he = &hdrs_val.value.pair->car;
        if (he->type == SummaSchemePairType && he->value.pair) {
            const char*             hk  = summa_http_hdrs_scm_as_cstr(&he->value.pair->car);
            SummaSchemeValue        tmp = {0};
            const SummaSchemeValue* hv  = summa_http_hdrs_scm_entry_val(he, &tmp);
            const char*             hvs = summa_http_hdrs_scm_as_cstr(hv);
            if (hk && hvs) {
                if (count == cap) {
                    size_t           nc = cap ? cap * 2u : 8u;
                    SummaHttpHeader* na = realloc(arr, nc * sizeof(*na));
                    if (!na) {
                        free(arr);
                        return false;
                    }
                    arr = na;
                    cap = nc;
                }
                arr[count].name  = (char*)(uintptr_t)hk;
                arr[count].value = (char*)(uintptr_t)hvs;
                count++;
            }
        }
        hdrs_val = hdrs_val.value.pair->cdr;
    }

    *out_headers = arr;
    *out_count   = count;
    return true;
}

static const char* summa_http_hdrs_scm_first_header(const SummaHttpHeader* hdrs, size_t count, const char* name) {
    const char* val = nullptr;
    if (summa_http_headers_find_all(hdrs, count, name, &val, 1u) > 0u)
        return val;
    return nullptr;
}

static bool
summa_http_hdrs_scm_string_list_to_c(const SummaSchemeValue* list_val, const char*** out_arr, size_t* out_count) {
    *out_arr           = nullptr;
    *out_count         = 0u;
    const char** arr   = nullptr;
    size_t       count = 0u;
    size_t       cap   = 0u;

    SummaSchemeValue cur = *list_val;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const char* s = summa_http_hdrs_scm_as_cstr(&cur.value.pair->car);
        if (!s) {
            free(arr);
            return false;
        }
        if (count == cap) {
            size_t       nc = cap ? cap * 2u : 8u;
            const char** na = realloc(arr, nc * sizeof(*na));
            if (!na) {
                free(arr);
                return false;
            }
            arr = na;
            cap = nc;
        }
        arr[count++] = s;
        cur          = cur.value.pair->cdr;
    }
    if (cur.type != SummaSchemeNullType) {
        free(arr);
        return false;
    }
    *out_arr   = arr;
    *out_count = count;
    return true;
}

/* ── Scheme Native Primitives ─────────────────────────────────────────────── */

static SummaSchemeError summa_http_hdrs_native_headers_all([[maybe_unused]] const SummaSchemeEnvironment env,
                                                           const SummaList                               args,
                                                           [[maybe_unused]] void*                        userdata,
                                                           SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_make_error("http-request-headers-all - expects 2 arguments (req name)");
    const char* name = summa_http_hdrs_scm_as_cstr(&args->value[1]);
    if (!name)
        return summa_make_error("http-request-headers-all - header name must be a string");

    SummaHttpHeader* hdrs  = nullptr;
    size_t           count = 0u;
    if (!summa_http_hdrs_scm_extract_headers(&args->value[0], &hdrs, &count))
        return summa_make_error("http-request-headers-all - invalid request alist");

    size_t total = summa_http_headers_find_all(hdrs, count, name, nullptr, 0u);
    if (total == 0u) {
        free(hdrs);
        *out = summa_make_scheme_null();
        return summa_success();
    }

    const char** vals = malloc(total * sizeof(*vals));
    if (!vals) {
        free(hdrs);
        return summa_make_error("http-request-headers-all - out of memory");
    }
    summa_http_headers_find_all(hdrs, count, name, vals, total);

    SummaSchemeValue acc = summa_make_scheme_null();
    for (size_t i = total; i > 0u; --i)
        acc = summa_scheme_pair_make(summa_make_scheme_string(vals[i - 1u]), acc);

    free(vals);
    free(hdrs);
    *out = acc;
    return summa_success();
}

static SummaSchemeError summa_http_hdrs_native_content_type_parsed([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                   const SummaList                               args,
                                                                   [[maybe_unused]] void* userdata,
                                                                   SummaSchemeValue*      out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-request-content-type-parsed - expects 1 argument (req)");

    SummaHttpHeader* hdrs  = nullptr;
    size_t           count = 0u;
    if (!summa_http_hdrs_scm_extract_headers(&args->value[0], &hdrs, &count))
        return summa_make_error("http-request-content-type-parsed - invalid request alist");

    const char* raw = summa_http_hdrs_scm_first_header(hdrs, count, "content-type");
    if (!raw) {
        free(hdrs);
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    SummaHttpContentType ct = {0};
    bool                 ok = summa_http_content_type_parse(raw, &ct);
    free(hdrs);
    if (!ok) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    SummaSchemeValue params_list = summa_make_scheme_null();
    for (size_t i = ct.param_count; i > 0u; --i) {
        const SummaHttpParam* pm    = &ct.params[i - 1u];
        SummaSchemeValue      entry = summa_scheme_pair_make(summa_make_scheme_string(pm->name ? pm->name : ""),
                                                             summa_make_scheme_string(pm->value ? pm->value : ""));
        params_list                 = summa_scheme_pair_make(entry, params_list);
    }

    SummaSchemeValue items[4] = {
        summa_http_hdrs_scm_make_assoc("type", summa_make_scheme_string(ct.type)),
        summa_http_hdrs_scm_make_assoc("subtype", summa_make_scheme_string(ct.subtype)),
        summa_http_hdrs_scm_make_assoc("media-type", summa_make_scheme_string(ct.media_type)),
        summa_http_hdrs_scm_make_assoc("params", params_list),
    };
    summa_http_content_type_free(&ct);
    *out = summa_scheme_list_from_array(items, 4u);
    return summa_success();
}

static SummaSchemeError summa_http_hdrs_native_accepts([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       [[maybe_unused]] void*                        userdata,
                                                       SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_make_error("http-request-accepts? - expects 2 arguments (req media-type)");
    const char* media_type = summa_http_hdrs_scm_as_cstr(&args->value[1]);
    if (!media_type)
        return summa_make_error("http-request-accepts? - media-type must be a string");

    SummaHttpHeader* hdrs  = nullptr;
    size_t           count = 0u;
    if (!summa_http_hdrs_scm_extract_headers(&args->value[0], &hdrs, &count))
        return summa_make_error("http-request-accepts? - invalid request alist");

    char* joined = summa_http_headers_join(hdrs, count, "accept");
    bool  ok     = summa_http_accepts_media_type(joined, media_type);
    free(joined);
    free(hdrs);

    *out = summa_make_scheme_boolean(ok);
    return summa_success();
}

static SummaSchemeError summa_http_hdrs_native_negotiate([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         [[maybe_unused]] void*                        userdata,
                                                         SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u))
        return summa_make_error("http-request-negotiate - expects 2 or 3 arguments (req supported [kind])");

    SummaHttpHeader* hdrs  = nullptr;
    size_t           count = 0u;
    if (!summa_http_hdrs_scm_extract_headers(&args->value[0], &hdrs, &count))
        return summa_make_error("http-request-negotiate - invalid request alist");

    const char** supported = nullptr;
    size_t       sup_count = 0u;
    if (!summa_http_hdrs_scm_string_list_to_c(&args->value[1], &supported, &sup_count)) {
        free(hdrs);
        return summa_make_error("http-request-negotiate - supported must be a proper list of strings");
    }

    const char* kind = (args->length == 3u) ? summa_http_hdrs_scm_as_cstr(&args->value[2]) : "accept";
    if (!kind) {
        free(supported);
        free(hdrs);
        return summa_make_error("http-request-negotiate - kind must be a symbol or string");
    }

    const char* winner = nullptr;
    char*       joined = nullptr;
    if (summa_http_hdrs_scm_eq_ci(kind, "encoding") || summa_http_hdrs_scm_eq_ci(kind, "accept-encoding")) {
        joined = summa_http_headers_join(hdrs, count, "accept-encoding");
        winner = summa_http_negotiate_encoding(joined, supported, sup_count);
    } else if (summa_http_hdrs_scm_eq_ci(kind, "language") || summa_http_hdrs_scm_eq_ci(kind, "accept-language")) {
        joined = summa_http_headers_join(hdrs, count, "accept-language");
        winner = summa_http_negotiate_language(joined, supported, sup_count);
    } else if (summa_http_hdrs_scm_eq_ci(kind, "accept-query") || summa_http_hdrs_scm_eq_ci(kind, "query")) {
        joined = summa_http_headers_join(hdrs, count, "accept-query");
        winner = summa_http_negotiate_accept_query(joined, supported, sup_count);
    } else {
        joined = summa_http_headers_join(hdrs, count, "accept");
        winner = summa_http_negotiate_content_type(joined, supported, sup_count);
    }

    *out = winner ? summa_make_scheme_string(winner) : summa_make_scheme_boolean(false);
    free(joined);
    free(supported);
    free(hdrs);
    return summa_success();
}

static SummaSchemeError summa_http_hdrs_native_cookies([[maybe_unused]] const SummaSchemeEnvironment env,
                                                       const SummaList                               args,
                                                       [[maybe_unused]] void*                        userdata,
                                                       SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-request-cookies - expects 1 argument (req)");

    SummaHttpHeader* hdrs  = nullptr;
    size_t           count = 0u;
    if (!summa_http_hdrs_scm_extract_headers(&args->value[0], &hdrs, &count))
        return summa_make_error("http-request-cookies - invalid request alist");

    SummaHttpRequest    tmp_req = {.headers = hdrs, .header_count = count};
    SummaHttpCookieList list    = {0};
    bool                ok      = summa_http_cookies_parse_request(&tmp_req, &list);
    free(hdrs);
    if (!ok)
        return summa_make_error("http-request-cookies - out of memory");

    SummaSchemeValue acc = summa_make_scheme_null();
    for (size_t i = list.count; i > 0u; --i) {
        SummaSchemeValue pair = summa_scheme_pair_make(summa_make_scheme_string(list.items[i - 1u].name),
                                                       summa_make_scheme_string(list.items[i - 1u].value));
        acc                   = summa_scheme_pair_make(pair, acc);
    }
    summa_http_cookies_free(&list);
    *out = acc;
    return summa_success();
}

static SummaSchemeError summa_http_hdrs_native_cookie([[maybe_unused]] const SummaSchemeEnvironment env,
                                                      const SummaList                               args,
                                                      [[maybe_unused]] void*                        userdata,
                                                      SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_make_error("http-request-cookie - expects 2 arguments (req name)");
    const char* name = summa_http_hdrs_scm_as_cstr(&args->value[1]);
    if (!name)
        return summa_make_error("http-request-cookie - cookie name must be a string");

    SummaHttpHeader* hdrs  = nullptr;
    size_t           count = 0u;
    if (!summa_http_hdrs_scm_extract_headers(&args->value[0], &hdrs, &count))
        return summa_make_error("http-request-cookie - invalid request alist");

    SummaHttpRequest    tmp_req = {.headers = hdrs, .header_count = count};
    SummaHttpCookieList list    = {0};
    bool                ok      = summa_http_cookies_parse_request(&tmp_req, &list);
    free(hdrs);
    if (!ok)
        return summa_make_error("http-request-cookie - out of memory");

    const char* val = summa_http_cookies_get(&list, name);
    *out            = val ? summa_make_scheme_string(val) : summa_make_scheme_boolean(false);
    summa_http_cookies_free(&list);
    return summa_success();
}

static SummaSchemeError summa_http_hdrs_native_bearer_token([[maybe_unused]] const SummaSchemeEnvironment env,
                                                            const SummaList                               args,
                                                            [[maybe_unused]] void*                        userdata,
                                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-request-bearer-token - expects 1 argument (req)");

    SummaHttpHeader* hdrs  = nullptr;
    size_t           count = 0u;
    if (!summa_http_hdrs_scm_extract_headers(&args->value[0], &hdrs, &count))
        return summa_make_error("http-request-bearer-token - invalid request alist");

    const char*            raw  = summa_http_hdrs_scm_first_header(hdrs, count, "authorization");
    SummaHttpAuthorization auth = {0};
    bool                   ok   = raw && summa_http_authorization_parse(raw, &auth) && auth.is_bearer;
    free(hdrs);

    *out = ok ? summa_make_scheme_string(auth.token) : summa_make_scheme_boolean(false);
    summa_http_authorization_free(&auth);
    return summa_success();
}

static SummaSchemeError summa_http_hdrs_native_authorization([[maybe_unused]] const SummaSchemeEnvironment env,
                                                             const SummaList                               args,
                                                             [[maybe_unused]] void*                        userdata,
                                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-request-authorization - expects 1 argument (req)");

    SummaHttpHeader* hdrs  = nullptr;
    size_t           count = 0u;
    if (!summa_http_hdrs_scm_extract_headers(&args->value[0], &hdrs, &count))
        return summa_make_error("http-request-authorization - invalid request alist");

    const char*            raw  = summa_http_hdrs_scm_first_header(hdrs, count, "authorization");
    SummaHttpAuthorization auth = {0};
    bool                   ok   = raw && summa_http_authorization_parse(raw, &auth);
    free(hdrs);
    if (!ok) {
        summa_http_authorization_free(&auth);
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    if (auth.is_basic) {
        SummaSchemeValue items[4] = {
            summa_http_hdrs_scm_make_assoc("scheme", summa_make_scheme_string(auth.scheme)),
            summa_http_hdrs_scm_make_assoc("token", summa_make_scheme_string(auth.token)),
            summa_http_hdrs_scm_make_assoc("user", summa_make_scheme_string(auth.basic_user)),
            summa_http_hdrs_scm_make_assoc("password", summa_make_scheme_string(auth.basic_pass)),
        };
        *out = summa_scheme_list_from_array(items, 4u);
    } else {
        SummaSchemeValue items[2] = {
            summa_http_hdrs_scm_make_assoc("scheme", summa_make_scheme_string(auth.scheme)),
            summa_http_hdrs_scm_make_assoc("token", summa_make_scheme_string(auth.token)),
        };
        *out = summa_scheme_list_from_array(items, 2u);
    }
    summa_http_authorization_free(&auth);
    return summa_success();
}

static SummaSchemeError summa_http_hdrs_native_range([[maybe_unused]] const SummaSchemeEnvironment env,
                                                     const SummaList                               args,
                                                     [[maybe_unused]] void*                        userdata,
                                                     SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u))
        return summa_make_error("http-request-range - expects 1 or 2 arguments (req [total-size])");

    SummaHttpHeader* hdrs  = nullptr;
    size_t           count = 0u;
    if (!summa_http_hdrs_scm_extract_headers(&args->value[0], &hdrs, &count))
        return summa_make_error("http-request-range - invalid request alist");

    const char* raw = summa_http_hdrs_scm_first_header(hdrs, count, "range");
    if (!raw) {
        free(hdrs);
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    if (args->length == 1u) {
        SummaHttpRangeList list = {0};
        bool               ok   = summa_http_range_parse(raw, &list);
        free(hdrs);
        if (!ok) {
            *out = summa_make_scheme_boolean(false);
            return summa_success();
        }
        SummaSchemeValue acc = summa_make_scheme_null();
        for (size_t i = list.count; i > 0u; --i) {
            const SummaHttpByteRange* r = &list.items[i - 1u];
            SummaSchemeValue          entry;
            if (r->kind == SUMMA_HTTP_RANGE_EXPLICIT) {
                SummaSchemeValue items[3] = {
                    summa_http_hdrs_scm_make_assoc("kind", summa_make_scheme_symbol("explicit")),
                    summa_http_hdrs_scm_make_assoc("start", summa_make_scheme_integer((int64_t)r->start)),
                    summa_http_hdrs_scm_make_assoc("end", summa_make_scheme_integer((int64_t)r->end)),
                };
                entry = summa_scheme_list_from_array(items, 3u);
            } else if (r->kind == SUMMA_HTTP_RANGE_OPEN) {
                SummaSchemeValue items[2] = {
                    summa_http_hdrs_scm_make_assoc("kind", summa_make_scheme_symbol("open")),
                    summa_http_hdrs_scm_make_assoc("start", summa_make_scheme_integer((int64_t)r->start)),
                };
                entry = summa_scheme_list_from_array(items, 2u);
            } else {
                SummaSchemeValue items[2] = {
                    summa_http_hdrs_scm_make_assoc("kind", summa_make_scheme_symbol("suffix")),
                    summa_http_hdrs_scm_make_assoc("suffix", summa_make_scheme_integer((int64_t)r->suffix_len)),
                };
                entry = summa_scheme_list_from_array(items, 2u);
            }
            acc = summa_scheme_pair_make(entry, acc);
        }
        summa_http_range_free(&list);
        *out = acc;
        return summa_success();
    }

    int64_t total_i64 = 0;
    if (!summa_scheme_number_to_i64(&args->value[1], &total_i64) || total_i64 < 0) {
        free(hdrs);
        return summa_make_error("http-request-range - total-size must be a non-negative integer");
    }

    uint64_t             rs = 0u;
    uint64_t             re = 0u;
    SummaHttpRangeStatus st = summa_http_range_parse_and_resolve(raw, (uint64_t)total_i64, &rs, &re);
    free(hdrs);

    if (st == SUMMA_HTTP_RANGE_OK) {
        char cr[96];
        summa_http_content_range_format(cr, sizeof(cr), rs, re, (uint64_t)total_i64, true);
        SummaSchemeValue items[6] = {
            summa_http_hdrs_scm_make_assoc("status", summa_make_scheme_symbol("ok")),
            summa_http_hdrs_scm_make_assoc("start", summa_make_scheme_integer((int64_t)rs)),
            summa_http_hdrs_scm_make_assoc("end", summa_make_scheme_integer((int64_t)re)),
            summa_http_hdrs_scm_make_assoc("length", summa_make_scheme_integer((int64_t)(re - rs + 1u))),
            summa_http_hdrs_scm_make_assoc("total", summa_make_scheme_integer(total_i64)),
            summa_http_hdrs_scm_make_assoc("content-range", summa_make_scheme_string(cr)),
        };
        *out = summa_scheme_list_from_array(items, 6u);
    } else if (st == SUMMA_HTTP_RANGE_UNSATISFIABLE) {
        char cr[96];
        summa_http_content_range_format_unsatisfiable(cr, sizeof(cr), (uint64_t)total_i64);
        SummaSchemeValue items[3] = {
            summa_http_hdrs_scm_make_assoc("status", summa_make_scheme_symbol("unsatisfiable")),
            summa_http_hdrs_scm_make_assoc("total", summa_make_scheme_integer(total_i64)),
            summa_http_hdrs_scm_make_assoc("content-range", summa_make_scheme_string(cr)),
        };
        *out = summa_scheme_list_from_array(items, 3u);
    } else {
        SummaSchemeValue items[1] = {
            summa_http_hdrs_scm_make_assoc("status", summa_make_scheme_symbol("malformed")),
        };
        *out = summa_scheme_list_from_array(items, 1u);
    }
    return summa_success();
}

static SummaSchemeError summa_http_hdrs_native_format_set_cookie([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                 const SummaList                               args,
                                                                 [[maybe_unused]] void* userdata,
                                                                 SummaSchemeValue*      out) {
    if (!args || (args->length != 2u && args->length != 3u))
        return summa_make_error("%summa-http-format-set-cookie - expects 2 or 3 arguments (name value [opts])");

    const char* name  = summa_http_hdrs_scm_as_cstr(&args->value[0]);
    const char* value = summa_http_hdrs_scm_as_cstr(&args->value[1]);
    if (!name || !value)
        return summa_make_error("http-response-set-cookie - name and value must be strings");

    SummaHttpSetCookieOpts opts = {0};
    if (args->length == 3u && args->value[2].type == SummaSchemePairType) {
        SummaSchemeValue cur = args->value[2];
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            const SummaSchemeValue* entry = &cur.value.pair->car;
            if (entry->type == SummaSchemePairType && entry->value.pair) {
                const SummaSchemeValue* key = &entry->value.pair->car;
                SummaSchemeValue        tmp = {0};
                const SummaSchemeValue* v   = summa_http_hdrs_scm_entry_val(entry, &tmp);
                if (v) {
                    if (summa_http_hdrs_scm_key_matches(key, "path")) {
                        opts.path = summa_http_hdrs_scm_as_cstr(v);
                    } else if (summa_http_hdrs_scm_key_matches(key, "domain")) {
                        opts.domain = summa_http_hdrs_scm_as_cstr(v);
                    } else if (summa_http_hdrs_scm_key_matches(key, "expires")) {
                        opts.expires = summa_http_hdrs_scm_as_cstr(v);
                    } else if (summa_http_hdrs_scm_key_matches(key, "max-age")) {
                        int64_t ma = 0;
                        if (summa_scheme_number_to_i64(v, &ma)) {
                            opts.has_max_age = true;
                            opts.max_age     = ma;
                        }
                    } else if (summa_http_hdrs_scm_key_matches(key, "http-only")) {
                        opts.http_only = (v->type != SummaSchemeBooleanType || v->value.boolean.value);
                    } else if (summa_http_hdrs_scm_key_matches(key, "secure")) {
                        opts.secure = (v->type != SummaSchemeBooleanType || v->value.boolean.value);
                    } else if (summa_http_hdrs_scm_key_matches(key, "same-site")) {
                        const char* ss = summa_http_hdrs_scm_as_cstr(v);
                        if (ss) {
                            if (summa_http_hdrs_scm_eq_ci(ss, "strict"))
                                opts.same_site = SUMMA_HTTP_SAMESITE_STRICT;
                            else if (summa_http_hdrs_scm_eq_ci(ss, "lax"))
                                opts.same_site = SUMMA_HTTP_SAMESITE_LAX;
                            else if (summa_http_hdrs_scm_eq_ci(ss, "none"))
                                opts.same_site = SUMMA_HTTP_SAMESITE_NONE;
                        }
                    }
                }
            }
            cur = cur.value.pair->cdr;
        }
    }

    char* formatted = summa_http_set_cookie_format(name, value, (args->length == 3u) ? &opts : nullptr);
    if (!formatted)
        return summa_make_error("http-response-set-cookie - invalid cookie name, value, or attribute");
    *out = summa_make_scheme_string(formatted);
    free(formatted);
    return summa_success();
}

static SummaSchemeError summa_http_hdrs_native_cache_control([[maybe_unused]] const SummaSchemeEnvironment env,
                                                             const SummaList                               args,
                                                             [[maybe_unused]] void*                        userdata,
                                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-request-cache-control - expects 1 argument (req)");

    SummaHttpHeader* hdrs  = nullptr;
    size_t           count = 0u;
    if (!summa_http_hdrs_scm_extract_headers(&args->value[0], &hdrs, &count))
        return summa_make_error("http-request-cache-control - invalid request alist");

    char*                 joined = summa_http_headers_join(hdrs, count, "cache-control");
    SummaHttpCacheControl cc     = {0};
    bool                  ok     = joined && summa_http_cache_control_parse(joined, &cc);
    free(joined);
    free(hdrs);
    if (!ok) {
        summa_http_cache_control_free(&cc);
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }

    SummaSchemeValue acc = summa_make_scheme_null();
    for (size_t i = cc.directive_count; i > 0u; --i) {
        const SummaHttpParam* d = &cc.directives[i - 1u];
        SummaSchemeValue      v = d->value ? summa_make_scheme_string(d->value) : summa_make_scheme_boolean(true);
        acc = summa_scheme_pair_make(summa_scheme_pair_make(summa_make_scheme_string(d->name), v), acc);
    }
    summa_http_cache_control_free(&cc);
    *out = acc;
    return summa_success();
}

static SummaSchemeError summa_http_hdrs_native_if_none_match([[maybe_unused]] const SummaSchemeEnvironment env,
                                                             const SummaList                               args,
                                                             [[maybe_unused]] void*                        userdata,
                                                             SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_make_error("http-request-if-none-match? - expects 2 arguments (req current-etag)");
    const char* cur_etag = summa_http_hdrs_scm_as_cstr(&args->value[1]);
    if (!cur_etag)
        return summa_make_error("http-request-if-none-match? - current-etag must be a string");

    SummaHttpHeader* hdrs  = nullptr;
    size_t           count = 0u;
    if (!summa_http_hdrs_scm_extract_headers(&args->value[0], &hdrs, &count))
        return summa_make_error("http-request-if-none-match? - invalid request alist");

    char* joined = summa_http_headers_join(hdrs, count, "if-none-match");
    bool  res    = joined && summa_http_if_none_match(joined, cur_etag);
    free(joined);
    free(hdrs);
    *out = summa_make_scheme_boolean(res);
    return summa_success();
}

static SummaSchemeError summa_http_hdrs_native_if_match([[maybe_unused]] const SummaSchemeEnvironment env,
                                                        const SummaList                               args,
                                                        [[maybe_unused]] void*                        userdata,
                                                        SummaSchemeValue*                             out) {
    if (!args || args->length != 2u)
        return summa_make_error("http-request-if-match? - expects 2 arguments (req current-etag)");
    const char* cur_etag = summa_http_hdrs_scm_as_cstr(&args->value[1]);
    if (!cur_etag)
        return summa_make_error("http-request-if-match? - current-etag must be a string");

    SummaHttpHeader* hdrs  = nullptr;
    size_t           count = 0u;
    if (!summa_http_hdrs_scm_extract_headers(&args->value[0], &hdrs, &count))
        return summa_make_error("http-request-if-match? - invalid request alist");

    char* joined = summa_http_headers_join(hdrs, count, "if-match");
    bool  res    = joined && summa_http_if_match(joined, cur_etag);
    free(joined);
    free(hdrs);
    *out = summa_make_scheme_boolean(res);
    return summa_success();
}

static SummaSchemeError summa_http_hdrs_native_forwarded([[maybe_unused]] const SummaSchemeEnvironment env,
                                                         const SummaList                               args,
                                                         [[maybe_unused]] void*                        userdata,
                                                         SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-request-forwarded - expects 1 argument (req)");

    SummaHttpHeader* hdrs  = nullptr;
    size_t           count = 0u;
    if (!summa_http_hdrs_scm_extract_headers(&args->value[0], &hdrs, &count))
        return summa_make_error("http-request-forwarded - invalid request alist");

    SummaHttpRequest tmp_req = {.headers = hdrs, .header_count = count};
    /* Also copy `remote` field if present on request alist. */
    SummaSchemeValue cur = args->value[0];
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type == SummaSchemePairType && entry->value.pair &&
            summa_http_hdrs_scm_key_matches(&entry->value.pair->car, "remote")) {
            SummaSchemeValue        tmp = {0};
            const SummaSchemeValue* v   = summa_http_hdrs_scm_entry_val(entry, &tmp);
            const char*             rs  = summa_http_hdrs_scm_as_cstr(v);
            if (rs) {
                size_t n = strlen(rs);
                if (n >= sizeof(tmp_req.remote_addr))
                    n = sizeof(tmp_req.remote_addr) - 1u;
                memcpy(tmp_req.remote_addr, rs, n);
                tmp_req.remote_addr[n] = '\0';
            }
            break;
        }
        cur = cur.value.pair->cdr;
    }

    SummaHttpClientOrigin origin = {0};
    summa_http_request_forwarded_origin(&tmp_req, &origin);
    free(hdrs);

    SummaSchemeValue items[3] = {
        summa_http_hdrs_scm_make_assoc("client-ip",
                                       origin.client_ip ? summa_make_scheme_string(origin.client_ip)
                                                        : summa_make_scheme_boolean(false)),
        summa_http_hdrs_scm_make_assoc(
            "proto", origin.proto ? summa_make_scheme_string(origin.proto) : summa_make_scheme_boolean(false)),
        summa_http_hdrs_scm_make_assoc(
            "host", origin.host ? summa_make_scheme_string(origin.host) : summa_make_scheme_boolean(false)),
    };
    summa_http_client_origin_free(&origin);
    *out = summa_scheme_list_from_array(items, 3u);
    return summa_success();
}

static const char* const SUMMA_HTTP_HEADERS_SCHEME_PRELUDES[] = {
    "(define (summa-http-hdrs-assoc-ref alist key default)\n"
    "  (let ((p (assq key alist)))\n"
    "    (if p (cdr p) default)))\n"
    "\n"
    "(define (http-response-add-header resp name value)\n"
    "  (list (cons 'status (summa-http-hdrs-assoc-ref resp 'status 200))\n"
    "        (cons 'headers (append (summa-http-hdrs-assoc-ref resp 'headers '())\n"
    "                               (list (cons name value))))\n"
    "        (cons 'body (summa-http-hdrs-assoc-ref resp 'body \"\"))))\n"
    "\n"
    "(define (http-response-set-cookie resp name value . rest)\n"
    "  (let ((cookie-val (if (null? rest)\n"
    "                        (%summa-http-format-set-cookie name value)\n"
    "                        (%summa-http-format-set-cookie name value (car rest)))))\n"
    "    (http-response-add-header resp \"Set-Cookie\" cookie-val)))\n",
};

bool summa_http_headers_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"http-request-headers-all", summa_http_hdrs_native_headers_all},
        {"http-request-content-type-parsed", summa_http_hdrs_native_content_type_parsed},
        {"http-request-accepts?", summa_http_hdrs_native_accepts},
        {"http-request-negotiate", summa_http_hdrs_native_negotiate},
        {"http-request-cookies", summa_http_hdrs_native_cookies},
        {"http-request-cookie", summa_http_hdrs_native_cookie},
        {"http-request-bearer-token", summa_http_hdrs_native_bearer_token},
        {"http-request-authorization", summa_http_hdrs_native_authorization},
        {"http-request-range", summa_http_hdrs_native_range},
        {"http-request-cache-control", summa_http_hdrs_native_cache_control},
        {"http-request-if-none-match?", summa_http_hdrs_native_if_none_match},
        {"http-request-if-match?", summa_http_hdrs_native_if_match},
        {"http-request-forwarded", summa_http_hdrs_native_forwarded},
        {"%summa-http-format-set-cookie", summa_http_hdrs_native_format_set_cookie},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }

    for (size_t i = 0u; i < sizeof(SUMMA_HTTP_HEADERS_SCHEME_PRELUDES) / sizeof(SUMMA_HTTP_HEADERS_SCHEME_PRELUDES[0]);
         ++i) {
        SummaSchemeValue res = summa_make_scheme_unspecified();
        SummaSchemeError err = summa_scheme_eval_cstr(env, SUMMA_HTTP_HEADERS_SCHEME_PRELUDES[i], &res);
        summa_scheme_value_free(&res);
        if (err.had)
            return false;
    }
    return true;
}

#endif /* SUMMA_HTTP_HEADERS_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_HEADERS_SCHEME_IMPLEMENTATION */
