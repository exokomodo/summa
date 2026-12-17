#ifndef SUMMA_HTTP_FORM_H
#define SUMMA_HTTP_FORM_H

/*
 * summa/http/http_form.h — Percent-encoding, application/x-www-form-urlencoded,
 *                          and RFC 7578 multipart/form-data buffered/streaming codec & serializer.
 * Single-file STB-style C23 library. Zero external dependencies.
 *
 * Define SUMMA_HTTP_FORM_IMPLEMENTATION in exactly one translation unit before including.
 * Optionally define SUMMA_HTTP_FORM_SCHEME_IMPLEMENTATION to expose R7RS Scheme bindings
 * via `summa_http_form_scheme_register(SummaSchemeEnvironment env)`.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/http/http.h>

/* ── Constants ────────────────────────────────────────────────────────────── */

#define SUMMA_HTTP_FORM_DEFAULT_MAX_FIELDS 1024u
#define SUMMA_HTTP_MULTIPART_MAX_BOUNDARY_LEN 70u
#define SUMMA_HTTP_MULTIPART_DEFAULT_MAX_PARTS 128u
#define SUMMA_HTTP_MULTIPART_DEFAULT_MAX_FIELD_BYTES (1024u * 1024u)
#define SUMMA_HTTP_MULTIPART_DEFAULT_MAX_FILE_BYTES (16u * 1024u * 1024u)
#define SUMMA_HTTP_MULTIPART_DEFAULT_MAX_HEADERS_PER_PART 32u
#define SUMMA_HTTP_MULTIPART_DEFAULT_MAX_HEADER_BYTES 8192u

/* ── URL-Encoded Form Types ───────────────────────────────────────────────── */

typedef struct SummaHttpFormField {
    char*  name;
    size_t name_len;
    char*  value;
    size_t value_len;
} SummaHttpFormField;

typedef struct SummaHttpFormParams {
    SummaHttpFormField* fields;
    size_t              count;
    size_t              capacity;
} SummaHttpFormParams;

/* ── Multipart Types ──────────────────────────────────────────────────────── */

typedef enum SummaHttpMultipartStatus {
    SUMMA_HTTP_MULTIPART_OK = 0,
    SUMMA_HTTP_MULTIPART_ERR_INVALID_CONTENT_TYPE,
    SUMMA_HTTP_MULTIPART_ERR_MALFORMED,
    SUMMA_HTTP_MULTIPART_ERR_INCOMPLETE,
    SUMMA_HTTP_MULTIPART_ERR_TOO_MANY_PARTS,
    SUMMA_HTTP_MULTIPART_ERR_TOO_MANY_HEADERS,
    SUMMA_HTTP_MULTIPART_ERR_HEADER_TOO_LARGE,
    SUMMA_HTTP_MULTIPART_ERR_FIELD_TOO_LARGE,
    SUMMA_HTTP_MULTIPART_ERR_FILE_TOO_LARGE,
    SUMMA_HTTP_MULTIPART_ERR_ABORTED,
    SUMMA_HTTP_MULTIPART_ERR_MEM,
} SummaHttpMultipartStatus;

typedef struct SummaHttpMultipartOptions {
    size_t max_parts;
    size_t max_field_bytes;
    size_t max_file_bytes;
    size_t max_headers_per_part;
    size_t max_header_bytes;
} SummaHttpMultipartOptions;

typedef struct SummaHttpMultipartPartMeta {
    const char*            name;
    const char*            filename;      /* nullable */
    const char*            filename_star; /* nullable (RFC 5987 decoded) */
    const char*            content_type;  /* nullable */
    const SummaHttpHeader* headers;
    size_t                 header_count;
} SummaHttpMultipartPartMeta;

typedef struct SummaHttpMultipartPart {
    char*            name;
    char*            filename;      /* nullable */
    char*            filename_star; /* nullable */
    char*            content_type;  /* nullable */
    SummaHttpHeader* headers;
    size_t           header_count;
    char*            data;
    size_t           data_len;
} SummaHttpMultipartPart;

typedef struct SummaHttpMultipartForm {
    SummaHttpMultipartPart* parts;
    size_t                  part_count;
    size_t                  part_capacity;
} SummaHttpMultipartForm;

typedef struct SummaHttpMultipartCallbacks {
    bool (*on_part_begin)(const SummaHttpMultipartPartMeta* meta, void* ctx);
    bool (*on_part_data)(const char* bytes, size_t len, void* ctx);
    bool (*on_part_end)(void* ctx);
    void* ctx;
} SummaHttpMultipartCallbacks;

typedef struct SummaHttpMultipartStream {
    char                        dash_boundary[SUMMA_HTTP_MULTIPART_MAX_BOUNDARY_LEN + 3u];
    size_t                      dash_len;
    SummaHttpMultipartOptions   opts;
    SummaHttpMultipartCallbacks callbacks;
    SummaHttpMultipartStatus    status;
    int                         state;
    int                         substate;
    bool                        preamble_at_line_start;
    size_t                      preamble_match_pos;
    size_t                      part_count;
    bool                        current_part_is_file;
    size_t                      current_part_bytes;
    char*                       hdr_buf;
    size_t                      hdr_len;
    size_t                      hdr_cap;
    size_t                      hdr_line_start;
    char                        hold[256];
    size_t                      hold_len;
    size_t                      hold_dash_off;
    size_t                      hold_ws_count;
} SummaHttpMultipartStream;

/* ── Percent-Encoding & Form API ──────────────────────────────────────────── */

/* Strictly percent-decodes `in[0..in_len)`. Rejects malformed `%` sequences.
 * Allocates a NUL-terminated buffer into `*out_str` (caller frees with `free()`)
 * and writes exact binary-safe length to `*out_len` if non-null. */
bool summa_http_percent_decode(const char* in, size_t in_len, bool plus_as_space, char** out_str, size_t* out_len);

/* Percent-encodes `in[0..in_len)` leaving RFC 3986 unreserved characters intact.
 * Encodes space as `+` when `space_as_plus` is true, or `%20` otherwise.
 * Caller frees `*out_str` with `free()`. */
bool summa_http_percent_encode(const char* in, size_t in_len, bool space_as_plus, char** out_str, size_t* out_len);

void summa_http_form_params_init(SummaHttpFormParams* params);
void summa_http_form_params_free(SummaHttpFormParams* params);

/* Parses `application/x-www-form-urlencoded` input into `out`.
 * `max_fields == 0` imposes no field count cap; otherwise fails if exceeded. */
bool summa_http_form_parse(const char* input, size_t len, size_t max_fields, SummaHttpFormParams* out);

/* Parses `req->query` into `out`. */
bool summa_http_request_query_params(const SummaHttpRequest* req, size_t max_fields, SummaHttpFormParams* out);

/* Validates `Content-Type` media type is `application/x-www-form-urlencoded` and parses `req->body`. */
bool summa_http_request_form_params(const SummaHttpRequest* req, size_t max_fields, SummaHttpFormParams* out);

/* Returns the first value matching `name`, or nullptr if absent. */
const char* summa_http_form_get(const SummaHttpFormParams* p, const char* name);

/* Collects all values matching `name` in order. Writes up to `max_out` pointers into `out_values`
 * (when non-null) and returns the total number of matching entries. */
size_t
summa_http_form_get_all(const SummaHttpFormParams* p, const char* name, const char** out_values, size_t max_out);

/* Serializes `fields[0..count-1]` as `application/x-www-form-urlencoded`. Caller frees `*out_str`. */
bool summa_http_form_encode(const SummaHttpFormField* fields, size_t count, char** out_str, size_t* out_len);

/* ── Multipart API ────────────────────────────────────────────────────────── */

const char*               summa_http_multipart_status_name(SummaHttpMultipartStatus status);
SummaHttpMultipartOptions summa_http_multipart_options_default(void);

/* Extracts and validates RFC 2046/7578 boundary from a `multipart/form-data` Content-Type header. */
bool summa_http_multipart_extract_boundary(const char* content_type,
                                           char*       out_boundary,
                                           size_t      out_cap,
                                           size_t*     out_len);

void summa_http_multipart_form_init(SummaHttpMultipartForm* form);
void summa_http_multipart_form_free(SummaHttpMultipartForm* form);

const SummaHttpMultipartPart* summa_http_multipart_find(const SummaHttpMultipartForm* form, const char* name);
const char*                   summa_http_multipart_part_header(const SummaHttpMultipartPart* part, const char* name);

/* Buffered RFC 7578 multipart/form-data parser. */
SummaHttpMultipartStatus summa_http_multipart_parse(const char*                      content_type,
                                                    const char*                      body,
                                                    size_t                           body_len,
                                                    const SummaHttpMultipartOptions* opts,
                                                    SummaHttpMultipartForm*          out);

/* Convenience wrapper reading `Content-Type` and `body` from `req`. */
SummaHttpMultipartStatus summa_http_request_multipart(const SummaHttpRequest*          req,
                                                      const SummaHttpMultipartOptions* opts,
                                                      SummaHttpMultipartForm*          out);

/* Streaming chunk-fed RFC 7578 multipart/form-data push parser. */
SummaHttpMultipartStatus summa_http_multipart_stream_init(SummaHttpMultipartStream*          stream,
                                                          const char*                        content_type,
                                                          const SummaHttpMultipartOptions*   opts,
                                                          const SummaHttpMultipartCallbacks* callbacks);
SummaHttpMultipartStatus
summa_http_multipart_stream_feed(SummaHttpMultipartStream* stream, const char* data, size_t len);
SummaHttpMultipartStatus summa_http_multipart_stream_finish(SummaHttpMultipartStream* stream);
void                     summa_http_multipart_stream_free(SummaHttpMultipartStream* stream);

/* Serializes text and binary parts into RFC 7578 multipart/form-data wire format.
 * If `boundary_opt` is null or empty, generates a collision-free boundary automatically.
 * Caller frees `*out_boundary` (if requested) and `*out_body` with `free()`. */
bool summa_http_multipart_encode(const SummaHttpMultipartPart* parts,
                                 size_t                        part_count,
                                 const char*                   boundary_opt,
                                 char**                        out_boundary,
                                 char**                        out_body,
                                 size_t*                       out_body_len);

#endif /* SUMMA_HTTP_FORM_H */

/* ── Optional Scheme Binding Declaration ──────────────────────────────────── */
#if (defined(SUMMA_SCHEME_H) || defined(SUMMA_HTTP_FORM_SCHEME_IMPLEMENTATION)) && !defined(SUMMA_HTTP_FORM_SCHEME_H)
#define SUMMA_HTTP_FORM_SCHEME_H
#ifndef SUMMA_SCHEME_H
#ifndef SUMMA_SCHEME_THREADSAFE
#define SUMMA_SCHEME_THREADSAFE
#endif
#include <summa/scheme/scheme.h>
#endif
/* Registers query/form/multipart procedures into `env`. */
bool summa_http_form_scheme_register(SummaSchemeEnvironment env);
#endif

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_HTTP_FORM_IMPLEMENTATION
#ifndef SUMMA_HTTP_FORM_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_FORM_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ── Internal Helpers ─────────────────────────────────────────────────────── */

static char* summa_http_form__strdup_n(const char* s, size_t n) {
    if (n == SIZE_MAX)
        return nullptr;
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    if (n > 0u && s)
        memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static char* summa_http_form__strdup_lower_n(const char* s, size_t n) {
    if (n == SIZE_MAX)
        return nullptr;
    char* p = malloc(n + 1u);
    if (!p)
        return nullptr;
    for (size_t i = 0u; i < n; ++i)
        p[i] = (char)tolower((unsigned char)s[i]);
    p[n] = '\0';
    return p;
}

static bool summa_http_form__eq_ci(const char* a, const char* b) {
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

static bool summa_http_form__slice_eq_ci(const char* a, size_t alen, const char* b) {
    size_t blen = strlen(b);
    if (alen != blen)
        return false;
    for (size_t i = 0u; i < alen; ++i) {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i]))
            return false;
    }
    return true;
}

static int summa_http_form__hex_val(unsigned char c) {
    if (c >= '0' && c <= '9')
        return (int)(c - '0');
    if (c >= 'a' && c <= 'f')
        return (int)(c - 'a' + 10);
    if (c >= 'A' && c <= 'F')
        return (int)(c - 'A' + 10);
    return -1;
}

static bool summa_http_form__is_unreserved(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
           c == '.' || c == '~';
}

static bool summa_http_form__is_ows(char c) {
    return c == ' ' || c == '\t';
}

typedef struct SummaHttpFormBuf {
    char*  data;
    size_t len;
    size_t cap;
} SummaHttpFormBuf;

static bool summa_http_form__buf_reserve(SummaHttpFormBuf* b, size_t extra) {
    if (extra > SIZE_MAX - b->len - 1u)
        return false;
    size_t needed = b->len + extra + 1u;
    if (needed <= b->cap)
        return true;
    size_t ncap = b->cap ? b->cap : 128u;
    while (ncap < needed) {
        if (ncap > SIZE_MAX / 2u) {
            ncap = needed;
            break;
        }
        ncap *= 2u;
    }
    char* np = realloc(b->data, ncap);
    if (!np)
        return false;
    b->data = np;
    b->cap  = ncap;
    return true;
}

static bool summa_http_form__buf_append_n(SummaHttpFormBuf* b, const char* s, size_t n) {
    if (!summa_http_form__buf_reserve(b, n))
        return false;
    if (n > 0u && s)
        memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
    return true;
}

static bool summa_http_form__buf_append(SummaHttpFormBuf* b, const char* s) {
    return summa_http_form__buf_append_n(b, s ? s : "", s ? strlen(s) : 0u);
}

static bool summa_http_form__buf_putc(SummaHttpFormBuf* b, char c) {
    return summa_http_form__buf_append_n(b, &c, 1u);
}

/* Validates that `content_type` has media type `expected_type` (case-insensitive),
 * optionally followed by `; params`, and returns pointer to first `;` (or end) in `*out_params`. */
static bool
summa_http_form__match_media_type(const char* content_type, const char* expected_type, const char** out_params) {
    if (!content_type || !expected_type)
        return false;
    const char* p = content_type;
    while (*p && summa_http_form__is_ows(*p))
        ++p;
    const char* start = p;
    while (*p && *p != ';')
        ++p;
    const char* end = p;
    while (end > start && summa_http_form__is_ows(end[-1]))
        --end;
    if (!summa_http_form__slice_eq_ci(start, (size_t)(end - start), expected_type))
        return false;
    if (out_params)
        *out_params = p;
    return true;
}

/* ── Percent-Encoding & Form Implementation ───────────────────────────────── */

bool summa_http_percent_decode(const char* in, size_t in_len, bool plus_as_space, char** out_str, size_t* out_len) {
    if (out_str)
        *out_str = nullptr;
    if (out_len)
        *out_len = 0u;
    if (!out_str || (!in && in_len > 0u))
        return false;

    char* buf = malloc(in_len + 1u);
    if (!buf)
        return false;

    size_t w = 0u;
    for (size_t i = 0u; i < in_len; ++i) {
        unsigned char c = (unsigned char)in[i];
        if (c == '%') {
            if (i + 2u >= in_len) {
                free(buf);
                return false;
            }
            int hi = summa_http_form__hex_val((unsigned char)in[i + 1u]);
            int lo = summa_http_form__hex_val((unsigned char)in[i + 2u]);
            if (hi < 0 || lo < 0) {
                free(buf);
                return false;
            }
            buf[w++] = (char)((hi << 4) | lo);
            i += 2u;
        } else if (c == '+' && plus_as_space) {
            buf[w++] = ' ';
        } else {
            buf[w++] = (char)c;
        }
    }
    buf[w]   = '\0';
    *out_str = buf;
    if (out_len)
        *out_len = w;
    return true;
}

bool summa_http_percent_encode(const char* in, size_t in_len, bool space_as_plus, char** out_str, size_t* out_len) {
    if (out_str)
        *out_str = nullptr;
    if (out_len)
        *out_len = 0u;
    if (!out_str || (!in && in_len > 0u))
        return false;
    if (in_len > (SIZE_MAX - 1u) / 3u)
        return false;

    static const char HEX[] = "0123456789ABCDEF";
    char*             buf   = malloc(in_len * 3u + 1u);
    if (!buf)
        return false;

    size_t w = 0u;
    for (size_t i = 0u; i < in_len; ++i) {
        unsigned char c = (unsigned char)in[i];
        if (summa_http_form__is_unreserved(c)) {
            buf[w++] = (char)c;
        } else if (c == ' ' && space_as_plus) {
            buf[w++] = '+';
        } else {
            buf[w++] = '%';
            buf[w++] = HEX[(c >> 4) & 0x0Fu];
            buf[w++] = HEX[c & 0x0Fu];
        }
    }
    buf[w]   = '\0';
    *out_str = buf;
    if (out_len)
        *out_len = w;
    return true;
}

void summa_http_form_params_init(SummaHttpFormParams* params) {
    if (!params)
        return;
    memset(params, 0, sizeof(*params));
}

void summa_http_form_params_free(SummaHttpFormParams* params) {
    if (!params)
        return;
    for (size_t i = 0u; i < params->count; ++i) {
        free(params->fields[i].name);
        free(params->fields[i].value);
    }
    free(params->fields);
    memset(params, 0, sizeof(*params));
}

static bool
summa_http_form__params_push(SummaHttpFormParams* p, char* name, size_t name_len, char* value, size_t value_len) {
    if (p->count == p->capacity) {
        size_t ncap = p->capacity ? p->capacity * 2u : 8u;
        if (ncap > SIZE_MAX / sizeof(*p->fields))
            return false;
        SummaHttpFormField* nf = realloc(p->fields, ncap * sizeof(*nf));
        if (!nf)
            return false;
        p->fields   = nf;
        p->capacity = ncap;
    }
    p->fields[p->count].name      = name;
    p->fields[p->count].name_len  = name_len;
    p->fields[p->count].value     = value;
    p->fields[p->count].value_len = value_len;
    p->count++;
    return true;
}

bool summa_http_form_parse(const char* input, size_t len, size_t max_fields, SummaHttpFormParams* out) {
    if (!out)
        return false;
    summa_http_form_params_init(out);
    if (!input && len > 0u)
        return false;
    if (len == 0u)
        return true;

    size_t pos = 0u;
    while (pos < len) {
        size_t seg_start = pos;
        while (pos < len && input[pos] != '&')
            ++pos;
        size_t seg_len = pos - seg_start;
        if (pos < len && input[pos] == '&')
            ++pos;

        if (seg_len == 0u)
            continue;

        if (max_fields > 0u && out->count >= max_fields) {
            summa_http_form_params_free(out);
            return false;
        }

        const char* seg     = input + seg_start;
        const char* eq      = memchr(seg, '=', seg_len);
        const char* raw_k   = seg;
        size_t      raw_k_n = eq ? (size_t)(eq - seg) : seg_len;
        const char* raw_v   = eq ? (eq + 1) : "";
        size_t      raw_v_n = eq ? (seg_len - raw_k_n - 1u) : 0u;

        char*  dec_k   = nullptr;
        size_t dec_k_n = 0u;
        char*  dec_v   = nullptr;
        size_t dec_v_n = 0u;
        if (!summa_http_percent_decode(raw_k, raw_k_n, true, &dec_k, &dec_k_n) ||
            !summa_http_percent_decode(raw_v, raw_v_n, true, &dec_v, &dec_v_n)) {
            free(dec_k);
            free(dec_v);
            summa_http_form_params_free(out);
            return false;
        }
        if (!summa_http_form__params_push(out, dec_k, dec_k_n, dec_v, dec_v_n)) {
            free(dec_k);
            free(dec_v);
            summa_http_form_params_free(out);
            return false;
        }
    }
    return true;
}

bool summa_http_request_query_params(const SummaHttpRequest* req, size_t max_fields, SummaHttpFormParams* out) {
    if (!req || !out)
        return false;
    const char* q = req->query ? req->query : "";
    return summa_http_form_parse(q, strlen(q), max_fields, out);
}

bool summa_http_request_form_params(const SummaHttpRequest* req, size_t max_fields, SummaHttpFormParams* out) {
    if (!req || !out)
        return false;
    summa_http_form_params_init(out);
    const char* ct = summa_http_request_header(req, "content-type");
    if (!ct || !summa_http_form__match_media_type(ct, "application/x-www-form-urlencoded", nullptr))
        return false;
    return summa_http_form_parse(req->body ? req->body : "", req->body ? req->body_len : 0u, max_fields, out);
}

const char* summa_http_form_get(const SummaHttpFormParams* p, const char* name) {
    if (!p || !name)
        return nullptr;
    size_t nlen = strlen(name);
    for (size_t i = 0u; i < p->count; ++i) {
        if (p->fields[i].name && p->fields[i].name_len == nlen && memcmp(p->fields[i].name, name, nlen) == 0)
            return p->fields[i].value;
    }
    return nullptr;
}

size_t
summa_http_form_get_all(const SummaHttpFormParams* p, const char* name, const char** out_values, size_t max_out) {
    if (!p || !name)
        return 0u;
    size_t nlen  = strlen(name);
    size_t total = 0u;
    for (size_t i = 0u; i < p->count; ++i) {
        if (p->fields[i].name && p->fields[i].name_len == nlen && memcmp(p->fields[i].name, name, nlen) == 0) {
            if (out_values && total < max_out)
                out_values[total] = p->fields[i].value;
            total++;
        }
    }
    return total;
}

bool summa_http_form_encode(const SummaHttpFormField* fields, size_t count, char** out_str, size_t* out_len) {
    if (out_str)
        *out_str = nullptr;
    if (out_len)
        *out_len = 0u;
    if (!out_str || (!fields && count > 0u))
        return false;

    SummaHttpFormBuf buf = {0};
    if (!summa_http_form__buf_reserve(&buf, 32u))
        return false;
    buf.data[0] = '\0';

    for (size_t i = 0u; i < count; ++i) {
        if (i > 0u && !summa_http_form__buf_putc(&buf, '&')) {
            free(buf.data);
            return false;
        }
        const char* k    = fields[i].name ? fields[i].name : "";
        size_t      klen = fields[i].name ? fields[i].name_len : 0u;
        const char* v    = fields[i].value ? fields[i].value : "";
        size_t      vlen = fields[i].value ? fields[i].value_len : 0u;

        char*  ek    = nullptr;
        size_t eklen = 0u;
        char*  ev    = nullptr;
        size_t evlen = 0u;
        if (!summa_http_percent_encode(k, klen, true, &ek, &eklen) ||
            !summa_http_percent_encode(v, vlen, true, &ev, &evlen)) {
            free(ek);
            free(ev);
            free(buf.data);
            return false;
        }
        bool ok = summa_http_form__buf_append_n(&buf, ek, eklen) && summa_http_form__buf_putc(&buf, '=') &&
                  summa_http_form__buf_append_n(&buf, ev, evlen);
        free(ek);
        free(ev);
        if (!ok) {
            free(buf.data);
            return false;
        }
    }

    *out_str = buf.data;
    if (out_len)
        *out_len = buf.len;
    return true;
}

/* ── Multipart Helpers ────────────────────────────────────────────────────── */

const char* summa_http_multipart_status_name(SummaHttpMultipartStatus status) {
    switch (status) {
    case SUMMA_HTTP_MULTIPART_OK:
        return "ok";
    case SUMMA_HTTP_MULTIPART_ERR_INVALID_CONTENT_TYPE:
        return "invalid multipart/form-data Content-Type";
    case SUMMA_HTTP_MULTIPART_ERR_MALFORMED:
        return "malformed multipart payload";
    case SUMMA_HTTP_MULTIPART_ERR_INCOMPLETE:
        return "incomplete multipart payload";
    case SUMMA_HTTP_MULTIPART_ERR_TOO_MANY_PARTS:
        return "multipart part limit exceeded";
    case SUMMA_HTTP_MULTIPART_ERR_TOO_MANY_HEADERS:
        return "multipart part header count limit exceeded";
    case SUMMA_HTTP_MULTIPART_ERR_HEADER_TOO_LARGE:
        return "multipart part header size limit exceeded";
    case SUMMA_HTTP_MULTIPART_ERR_FIELD_TOO_LARGE:
        return "multipart field size limit exceeded";
    case SUMMA_HTTP_MULTIPART_ERR_FILE_TOO_LARGE:
        return "multipart file size limit exceeded";
    case SUMMA_HTTP_MULTIPART_ERR_ABORTED:
        return "multipart parsing aborted by callback";
    case SUMMA_HTTP_MULTIPART_ERR_MEM:
        return "out of memory";
    default:
        return "unknown multipart error";
    }
}

SummaHttpMultipartOptions summa_http_multipart_options_default(void) {
    return (SummaHttpMultipartOptions){
        .max_parts            = SUMMA_HTTP_MULTIPART_DEFAULT_MAX_PARTS,
        .max_field_bytes      = SUMMA_HTTP_MULTIPART_DEFAULT_MAX_FIELD_BYTES,
        .max_file_bytes       = SUMMA_HTTP_MULTIPART_DEFAULT_MAX_FILE_BYTES,
        .max_headers_per_part = SUMMA_HTTP_MULTIPART_DEFAULT_MAX_HEADERS_PER_PART,
        .max_header_bytes     = SUMMA_HTTP_MULTIPART_DEFAULT_MAX_HEADER_BYTES,
    };
}

static SummaHttpMultipartOptions summa_http_multipart__resolve_opts(const SummaHttpMultipartOptions* opts) {
    SummaHttpMultipartOptions def = summa_http_multipart_options_default();
    if (!opts)
        return def;
    SummaHttpMultipartOptions r = *opts;
    if (r.max_parts == 0u)
        r.max_parts = def.max_parts;
    if (r.max_field_bytes == 0u)
        r.max_field_bytes = def.max_field_bytes;
    if (r.max_file_bytes == 0u)
        r.max_file_bytes = def.max_file_bytes;
    if (r.max_headers_per_part == 0u)
        r.max_headers_per_part = def.max_headers_per_part;
    if (r.max_header_bytes == 0u)
        r.max_header_bytes = def.max_header_bytes;
    return r;
}

static bool summa_http_multipart__is_valid_boundary(const char* b, size_t len) {
    if (!b || len == 0u || len > SUMMA_HTTP_MULTIPART_MAX_BOUNDARY_LEN)
        return false;
    if (b[len - 1u] == ' ')
        return false;
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)b[i];
        if (c < 0x20u || c >= 0x7Fu)
            return false;
    }
    return true;
}

/* Parses one `; key=value` parameter starting at `*io_p` (which points at `;`).
 * Allocates unescaped value into `*out_val` (if non-null) and sets key slice.
 * Returns false on malformed quoted-string or missing `=`. */
static bool summa_http_multipart__next_param(
    const char** io_p, const char** out_key, size_t* out_key_len, char** out_val, size_t* out_val_len) {
    if (out_key)
        *out_key = nullptr;
    if (out_key_len)
        *out_key_len = 0u;
    if (out_val)
        *out_val = nullptr;
    if (out_val_len)
        *out_val_len = 0u;

    const char* p = *io_p;
    while (*p == ';' || summa_http_form__is_ows(*p))
        ++p;
    if (*p == '\0') {
        *io_p = p;
        return false;
    }

    const char* kstart = p;
    while (*p && *p != '=' && *p != ';')
        ++p;
    const char* kend = p;
    while (kend > kstart && summa_http_form__is_ows(kend[-1]))
        --kend;
    if (kend == kstart || *p != '=')
        return false;
    ++p; /* skip '=' */
    while (*p && summa_http_form__is_ows(*p))
        ++p;

    SummaHttpFormBuf vbuf = {0};
    if (!summa_http_form__buf_reserve(&vbuf, 32u))
        return false;
    vbuf.data[0] = '\0';

    if (*p == '"') {
        ++p; /* skip opening quote */
        bool closed = false;
        while (*p) {
            if (*p == '\\') {
                ++p;
                if (!*p) {
                    free(vbuf.data);
                    return false;
                }
                if (!summa_http_form__buf_putc(&vbuf, *p++)) {
                    free(vbuf.data);
                    return false;
                }
            } else if (*p == '"') {
                ++p;
                closed = true;
                break;
            } else {
                if (!summa_http_form__buf_putc(&vbuf, *p++)) {
                    free(vbuf.data);
                    return false;
                }
            }
        }
        if (!closed) {
            free(vbuf.data);
            return false;
        }
        while (*p && summa_http_form__is_ows(*p))
            ++p;
        if (*p != '\0' && *p != ';') {
            free(vbuf.data);
            return false;
        }
    } else {
        const char* vstart = p;
        while (*p && *p != ';')
            ++p;
        const char* vend = p;
        while (vend > vstart && summa_http_form__is_ows(vend[-1]))
            --vend;
        if (!summa_http_form__buf_append_n(&vbuf, vstart, (size_t)(vend - vstart))) {
            free(vbuf.data);
            return false;
        }
    }

    *io_p = p;
    if (out_key)
        *out_key = kstart;
    if (out_key_len)
        *out_key_len = (size_t)(kend - kstart);
    if (out_val)
        *out_val = vbuf.data;
    else
        free(vbuf.data);
    if (out_val_len)
        *out_val_len = vbuf.len;
    return true;
}

bool summa_http_multipart_extract_boundary(const char* content_type,
                                           char*       out_boundary,
                                           size_t      out_cap,
                                           size_t*     out_len) {
    if (out_len)
        *out_len = 0u;
    if (out_boundary && out_cap > 0u)
        out_boundary[0] = '\0';
    if (!content_type || !out_boundary || out_cap == 0u)
        return false;

    const char* p = nullptr;
    if (!summa_http_form__match_media_type(content_type, "multipart/form-data", &p))
        return false;

    bool found = false;
    while (*p) {
        while (*p == ';' || summa_http_form__is_ows(*p))
            ++p;
        if (*p == '\0')
            break;

        const char* k    = nullptr;
        size_t      klen = 0u;
        char*       val  = nullptr;
        size_t      vlen = 0u;
        if (!summa_http_multipart__next_param(&p, &k, &klen, &val, &vlen))
            return false;
        if (summa_http_form__slice_eq_ci(k, klen, "boundary")) {
            if (!summa_http_multipart__is_valid_boundary(val, vlen) || vlen + 1u > out_cap) {
                free(val);
                return false;
            }
            memcpy(out_boundary, val, vlen);
            out_boundary[vlen] = '\0';
            if (out_len)
                *out_len = vlen;
            found = true;
            free(val);
            break;
        }
        free(val);
    }
    return found;
}

/* Decodes RFC 5987 ext-value `charset'lang'percent-encoded`. */
static bool summa_http_multipart__decode_rfc5987(const char* raw, char** out_decoded) {
    if (!raw || !out_decoded)
        return false;
    *out_decoded   = nullptr;
    const char* q1 = strchr(raw, '\'');
    if (!q1)
        return false;
    const char* q2 = strchr(q1 + 1, '\'');
    if (!q2)
        return false;
    const char* enc = q2 + 1;
    return summa_http_percent_decode(enc, strlen(enc), false, out_decoded, nullptr);
}

static bool summa_http_multipart__parse_content_disposition(const char* cd,
                                                            char**      out_name,
                                                            char**      out_filename,
                                                            char**      out_filename_star) {
    *out_name          = nullptr;
    *out_filename      = nullptr;
    *out_filename_star = nullptr;
    if (!cd)
        return false;

    const char* p = nullptr;
    if (!summa_http_form__match_media_type(cd, "form-data", &p))
        return false;

    while (*p) {
        while (*p == ';' || summa_http_form__is_ows(*p))
            ++p;
        if (*p == '\0')
            break;

        const char* k    = nullptr;
        size_t      klen = 0u;
        char*       val  = nullptr;
        size_t      vlen = 0u;
        if (!summa_http_multipart__next_param(&p, &k, &klen, &val, &vlen)) {
            free(*out_name);
            free(*out_filename);
            free(*out_filename_star);
            *out_name = *out_filename = *out_filename_star = nullptr;
            return false;
        }
        if (summa_http_form__slice_eq_ci(k, klen, "name")) {
            free(*out_name);
            *out_name = val;
        } else if (summa_http_form__slice_eq_ci(k, klen, "filename")) {
            free(*out_filename);
            *out_filename = val;
        } else if (summa_http_form__slice_eq_ci(k, klen, "filename*")) {
            char* decoded = nullptr;
            bool  ok      = summa_http_multipart__decode_rfc5987(val, &decoded);
            free(val);
            if (!ok) {
                free(*out_name);
                free(*out_filename);
                free(*out_filename_star);
                *out_name = *out_filename = *out_filename_star = nullptr;
                return false;
            }
            free(*out_filename_star);
            *out_filename_star = decoded;
        } else {
            free(val);
        }
    }

    if (!*out_name) {
        free(*out_filename);
        free(*out_filename_star);
        *out_filename = *out_filename_star = nullptr;
        return false;
    }
    return true;
}

/* ── Streaming Push Parser State Machine ──────────────────────────────────── */

enum {
    SUMMA_MP_STATE_PREAMBLE = 0,
    SUMMA_MP_STATE_FIRST_AFTER_BOUNDARY,
    SUMMA_MP_STATE_PART_HEADERS,
    SUMMA_MP_STATE_PART_DATA,
    SUMMA_MP_STATE_EPILOGUE,
    SUMMA_MP_STATE_ERROR,
};

enum {
    /* Substates for FIRST_AFTER_BOUNDARY */
    SUMMA_MP_FIRST_START = 0,
    SUMMA_MP_FIRST_WS,
    SUMMA_MP_FIRST_CR,
    SUMMA_MP_FIRST_CLOSE_DASH1,
    SUMMA_MP_FIRST_CLOSE_WS,
    SUMMA_MP_FIRST_CLOSE_CR,

    /* Substates for PART_DATA candidate delimiter matching in `hold` */
    SUMMA_MP_DATA_NONE = 0,
    SUMMA_MP_DATA_NL_CR,       /* saw `\r`, waiting for `\n` */
    SUMMA_MP_DATA_MATCH_DASH,  /* matching `--boundary` after `\r\n` or `\n` */
    SUMMA_MP_DATA_AFTER_B,     /* matched `(\r\n|\n)--boundary` */
    SUMMA_MP_DATA_AFTER_WS,    /* saw `[ \t]+` after `--boundary` */
    SUMMA_MP_DATA_AFTER_CR,    /* saw `\r` after `--boundary[ \t]*` */
    SUMMA_MP_DATA_CLOSE_DASH1, /* saw `-` after `--boundary` */
    SUMMA_MP_DATA_CLOSE_WS,    /* saw `--[ \t]*` after `--boundary` */
    SUMMA_MP_DATA_CLOSE_CR,    /* saw `--[ \t]*\r` after `--boundary` */
};

#define SUMMA_MP_MAX_TRANSPORT_PADDING 64u
static_assert(sizeof(((SummaHttpMultipartStream*)nullptr)->hold) >=
                  2u + 2u + SUMMA_HTTP_MULTIPART_MAX_BOUNDARY_LEN + 2u + SUMMA_MP_MAX_TRANSPORT_PADDING + 2u,
              "SummaHttpMultipartStream.hold buffer too small for boundary + transport padding");

static SummaHttpMultipartStatus summa_http_mp__fail(SummaHttpMultipartStream* s, SummaHttpMultipartStatus err) {
    s->state  = SUMMA_MP_STATE_ERROR;
    s->status = err;
    return err;
}

static SummaHttpMultipartStatus summa_http_mp__emit_data(SummaHttpMultipartStream* s, const char* bytes, size_t len) {
    if (len == 0u)
        return SUMMA_HTTP_MULTIPART_OK;
    size_t limit = s->current_part_is_file ? s->opts.max_file_bytes : s->opts.max_field_bytes;
    if (len > limit || s->current_part_bytes > limit - len) {
        return summa_http_mp__fail(s,
                                   s->current_part_is_file ? SUMMA_HTTP_MULTIPART_ERR_FILE_TOO_LARGE
                                                           : SUMMA_HTTP_MULTIPART_ERR_FIELD_TOO_LARGE);
    }
    s->current_part_bytes += len;
    if (s->callbacks.on_part_data) {
        if (!s->callbacks.on_part_data(bytes, len, s->callbacks.ctx))
            return summa_http_mp__fail(s, SUMMA_HTTP_MULTIPART_ERR_ABORTED);
    }
    return SUMMA_HTTP_MULTIPART_OK;
}

static SummaHttpMultipartStatus summa_http_mp__emit_part_end(SummaHttpMultipartStream* s) {
    if (s->callbacks.on_part_end) {
        if (!s->callbacks.on_part_end(s->callbacks.ctx))
            return summa_http_mp__fail(s, SUMMA_HTTP_MULTIPART_ERR_ABORTED);
    }
    return SUMMA_HTTP_MULTIPART_OK;
}

static SummaHttpMultipartStatus summa_http_mp__parse_and_begin_part(SummaHttpMultipartStream* s) {
    if (s->part_count >= s->opts.max_parts)
        return summa_http_mp__fail(s, SUMMA_HTTP_MULTIPART_ERR_TOO_MANY_PARTS);

    /* Reject NUL bytes inside part headers. */
    for (size_t i = 0u; i < s->hdr_line_start; ++i) {
        if (s->hdr_buf[i] == '\0')
            return summa_http_mp__fail(s, SUMMA_HTTP_MULTIPART_ERR_MALFORMED);
    }

    SummaHttpHeader* headers      = nullptr;
    size_t           header_count = 0u;
    size_t           header_cap   = 0u;
    const char*      cd_val       = nullptr;
    const char*      ct_val       = nullptr;

    size_t pos = 0u;
    while (pos < s->hdr_line_start) {
        size_t le = pos;
        while (le < s->hdr_line_start && s->hdr_buf[le] != '\n')
            ++le;
        size_t line_end = (le > pos && s->hdr_buf[le - 1u] == '\r') ? (le - 1u) : le;
        if (line_end > pos) {
            if (header_count >= s->opts.max_headers_per_part) {
                for (size_t i = 0u; i < header_count; ++i) {
                    free(headers[i].name);
                    free(headers[i].value);
                }
                free(headers);
                return summa_http_mp__fail(s, SUMMA_HTTP_MULTIPART_ERR_TOO_MANY_HEADERS);
            }
            const char* colon = memchr(s->hdr_buf + pos, ':', line_end - pos);
            if (!colon || colon == s->hdr_buf + pos) {
                for (size_t i = 0u; i < header_count; ++i) {
                    free(headers[i].name);
                    free(headers[i].value);
                }
                free(headers);
                return summa_http_mp__fail(s, SUMMA_HTTP_MULTIPART_ERR_MALFORMED);
            }
            size_t klen = (size_t)(colon - (s->hdr_buf + pos));
            size_t vs   = (size_t)((colon + 1) - s->hdr_buf);
            size_t ve   = line_end;
            while (vs < ve && summa_http_form__is_ows(s->hdr_buf[vs]))
                ++vs;
            while (ve > vs && summa_http_form__is_ows(s->hdr_buf[ve - 1u]))
                --ve;

            if (header_count == header_cap) {
                size_t           nc = header_cap ? header_cap * 2u : 4u;
                SummaHttpHeader* nh = realloc(headers, nc * sizeof(*nh));
                if (!nh) {
                    for (size_t i = 0u; i < header_count; ++i) {
                        free(headers[i].name);
                        free(headers[i].value);
                    }
                    free(headers);
                    return summa_http_mp__fail(s, SUMMA_HTTP_MULTIPART_ERR_MEM);
                }
                headers    = nh;
                header_cap = nc;
            }
            char* hk = summa_http_form__strdup_lower_n(s->hdr_buf + pos, klen);
            char* hv = summa_http_form__strdup_n(s->hdr_buf + vs, ve - vs);
            if (!hk || !hv) {
                free(hk);
                free(hv);
                for (size_t i = 0u; i < header_count; ++i) {
                    free(headers[i].name);
                    free(headers[i].value);
                }
                free(headers);
                return summa_http_mp__fail(s, SUMMA_HTTP_MULTIPART_ERR_MEM);
            }
            headers[header_count].name  = hk;
            headers[header_count].value = hv;
            if (strcmp(hk, "content-disposition") == 0)
                cd_val = hv;
            else if (strcmp(hk, "content-type") == 0)
                ct_val = hv;
            header_count++;
        }
        pos = (le < s->hdr_line_start) ? (le + 1u) : s->hdr_line_start;
    }

    char* name          = nullptr;
    char* filename      = nullptr;
    char* filename_star = nullptr;
    if (!cd_val || !summa_http_multipart__parse_content_disposition(cd_val, &name, &filename, &filename_star)) {
        for (size_t i = 0u; i < header_count; ++i) {
            free(headers[i].name);
            free(headers[i].value);
        }
        free(headers);
        return summa_http_mp__fail(s, SUMMA_HTTP_MULTIPART_ERR_MALFORMED);
    }

    s->part_count++;
    s->current_part_is_file = (filename != nullptr || filename_star != nullptr);
    s->current_part_bytes   = 0u;
    s->hdr_len              = 0u;
    s->hdr_line_start       = 0u;
    s->hold_len             = 0u;
    s->hold_dash_off        = 0u;
    s->hold_ws_count        = 0u;

    SummaHttpMultipartPartMeta meta = {
        .name          = name,
        .filename      = filename,
        .filename_star = filename_star,
        .content_type  = ct_val,
        .headers       = headers,
        .header_count  = header_count,
    };

    bool cont = true;
    if (s->callbacks.on_part_begin)
        cont = s->callbacks.on_part_begin(&meta, s->callbacks.ctx);

    free(name);
    free(filename);
    free(filename_star);
    for (size_t i = 0u; i < header_count; ++i) {
        free(headers[i].name);
        free(headers[i].value);
    }
    free(headers);

    if (!cont)
        return summa_http_mp__fail(s, SUMMA_HTTP_MULTIPART_ERR_ABORTED);

    s->state    = SUMMA_MP_STATE_PART_DATA;
    s->substate = SUMMA_MP_DATA_NONE;
    return SUMMA_HTTP_MULTIPART_OK;
}

static SummaHttpMultipartStatus summa_http_mp__hdr_append_byte(SummaHttpMultipartStream* s, char c) {
    if (s->hdr_len >= s->opts.max_header_bytes)
        return summa_http_mp__fail(s, SUMMA_HTTP_MULTIPART_ERR_HEADER_TOO_LARGE);
    if (s->hdr_len + 1u > s->hdr_cap) {
        size_t ncap = s->hdr_cap ? s->hdr_cap * 2u : 256u;
        if (ncap > s->opts.max_header_bytes)
            ncap = s->opts.max_header_bytes;
        if (ncap < s->hdr_len + 1u)
            ncap = s->hdr_len + 1u;
        char* nb = realloc(s->hdr_buf, ncap);
        if (!nb)
            return summa_http_mp__fail(s, SUMMA_HTTP_MULTIPART_ERR_MEM);
        s->hdr_buf = nb;
        s->hdr_cap = ncap;
    }
    s->hdr_buf[s->hdr_len++] = c;
    return SUMMA_HTTP_MULTIPART_OK;
}

/* Flushes buffered candidate bytes as genuine part data and resets candidate state. */
static SummaHttpMultipartStatus summa_http_mp__flush_hold(SummaHttpMultipartStream* s) {
    if (s->hold_len == 0u)
        return SUMMA_HTTP_MULTIPART_OK;
    size_t n         = s->hold_len;
    s->hold_len      = 0u;
    s->hold_dash_off = 0u;
    s->hold_ws_count = 0u;
    s->substate      = SUMMA_MP_DATA_NONE;
    return summa_http_mp__emit_data(s, s->hold, n);
}

static void summa_http_mp__hold_push(SummaHttpMultipartStream* s, char c) {
    s->hold[s->hold_len++] = c;
}

SummaHttpMultipartStatus summa_http_multipart_stream_init(SummaHttpMultipartStream*          stream,
                                                          const char*                        content_type,
                                                          const SummaHttpMultipartOptions*   opts,
                                                          const SummaHttpMultipartCallbacks* callbacks) {
    if (!stream)
        return SUMMA_HTTP_MULTIPART_ERR_MALFORMED;
    memset(stream, 0, sizeof(*stream));
    stream->opts = summa_http_multipart__resolve_opts(opts);
    if (callbacks)
        stream->callbacks = *callbacks;

    char   boundary[SUMMA_HTTP_MULTIPART_MAX_BOUNDARY_LEN + 1u];
    size_t blen = 0u;
    if (!summa_http_multipart_extract_boundary(content_type, boundary, sizeof(boundary), &blen))
        return summa_http_mp__fail(stream, SUMMA_HTTP_MULTIPART_ERR_INVALID_CONTENT_TYPE);

    stream->dash_boundary[0] = '-';
    stream->dash_boundary[1] = '-';
    memcpy(stream->dash_boundary + 2u, boundary, blen);
    stream->dash_len                 = blen + 2u;
    stream->dash_boundary[blen + 2u] = '\0';
    stream->state                    = SUMMA_MP_STATE_PREAMBLE;
    stream->substate                 = 0;
    stream->preamble_at_line_start   = true;
    stream->preamble_match_pos       = 0u;
    stream->status                   = SUMMA_HTTP_MULTIPART_OK;
    return SUMMA_HTTP_MULTIPART_OK;
}

SummaHttpMultipartStatus
summa_http_multipart_stream_feed(SummaHttpMultipartStream* stream, const char* data, size_t len) {
    if (!stream)
        return SUMMA_HTTP_MULTIPART_ERR_MALFORMED;
    if (stream->status != SUMMA_HTTP_MULTIPART_OK)
        return stream->status;
    if (!data && len > 0u)
        return summa_http_mp__fail(stream, SUMMA_HTTP_MULTIPART_ERR_MALFORMED);

    size_t i = 0u;
    while (i < len) {
        if (stream->state == SUMMA_MP_STATE_EPILOGUE)
            return SUMMA_HTTP_MULTIPART_OK;
        if (stream->state == SUMMA_MP_STATE_ERROR)
            return stream->status;

        if (stream->state == SUMMA_MP_STATE_PREAMBLE) {
            char c = data[i++];
            if (stream->preamble_at_line_start) {
                if (c == stream->dash_boundary[stream->preamble_match_pos]) {
                    stream->preamble_match_pos++;
                    if (stream->preamble_match_pos == stream->dash_len) {
                        stream->preamble_match_pos = 0u;
                        stream->state              = SUMMA_MP_STATE_FIRST_AFTER_BOUNDARY;
                        stream->substate           = SUMMA_MP_FIRST_START;
                    }
                } else {
                    stream->preamble_match_pos     = 0u;
                    stream->preamble_at_line_start = (c == '\n');
                }
            } else if (c == '\n') {
                stream->preamble_at_line_start = true;
                stream->preamble_match_pos     = 0u;
            }
            continue;
        }

        if (stream->state == SUMMA_MP_STATE_FIRST_AFTER_BOUNDARY) {
            char c = data[i++];
            switch (stream->substate) {
            case SUMMA_MP_FIRST_START:
                if (c == '-') {
                    stream->substate = SUMMA_MP_FIRST_CLOSE_DASH1;
                } else if (c == '\n') {
                    stream->state          = SUMMA_MP_STATE_PART_HEADERS;
                    stream->hdr_len        = 0u;
                    stream->hdr_line_start = 0u;
                } else if (c == '\r') {
                    stream->substate = SUMMA_MP_FIRST_CR;
                } else if (summa_http_form__is_ows(c)) {
                    stream->substate = SUMMA_MP_FIRST_WS;
                } else {
                    /* False boundary prefix inside preamble */
                    stream->state                  = SUMMA_MP_STATE_PREAMBLE;
                    stream->preamble_at_line_start = false;
                    stream->preamble_match_pos     = 0u;
                }
                break;
            case SUMMA_MP_FIRST_WS:
                if (summa_http_form__is_ows(c)) {
                    /* continue skipping transport padding */
                } else if (c == '\n') {
                    stream->state          = SUMMA_MP_STATE_PART_HEADERS;
                    stream->hdr_len        = 0u;
                    stream->hdr_line_start = 0u;
                } else if (c == '\r') {
                    stream->substate = SUMMA_MP_FIRST_CR;
                } else {
                    stream->state                  = SUMMA_MP_STATE_PREAMBLE;
                    stream->preamble_at_line_start = false;
                    stream->preamble_match_pos     = 0u;
                }
                break;
            case SUMMA_MP_FIRST_CR:
                if (c == '\n') {
                    stream->state          = SUMMA_MP_STATE_PART_HEADERS;
                    stream->hdr_len        = 0u;
                    stream->hdr_line_start = 0u;
                } else {
                    stream->state                  = SUMMA_MP_STATE_PREAMBLE;
                    stream->preamble_at_line_start = false;
                    stream->preamble_match_pos     = 0u;
                }
                break;
            case SUMMA_MP_FIRST_CLOSE_DASH1:
                if (c == '-') {
                    stream->substate = SUMMA_MP_FIRST_CLOSE_WS;
                } else {
                    stream->state                  = SUMMA_MP_STATE_PREAMBLE;
                    stream->preamble_at_line_start = (c == '\n');
                    stream->preamble_match_pos     = 0u;
                }
                break;
            case SUMMA_MP_FIRST_CLOSE_WS:
                if (summa_http_form__is_ows(c)) {
                    /* continue */
                } else if (c == '\n') {
                    stream->state = SUMMA_MP_STATE_EPILOGUE;
                } else if (c == '\r') {
                    stream->substate = SUMMA_MP_FIRST_CLOSE_CR;
                } else {
                    stream->state                  = SUMMA_MP_STATE_PREAMBLE;
                    stream->preamble_at_line_start = false;
                    stream->preamble_match_pos     = 0u;
                }
                break;
            case SUMMA_MP_FIRST_CLOSE_CR:
                if (c == '\n') {
                    stream->state = SUMMA_MP_STATE_EPILOGUE;
                } else {
                    stream->state                  = SUMMA_MP_STATE_PREAMBLE;
                    stream->preamble_at_line_start = false;
                    stream->preamble_match_pos     = 0u;
                }
                break;
            default:
                return summa_http_mp__fail(stream, SUMMA_HTTP_MULTIPART_ERR_MALFORMED);
            }
            continue;
        }

        if (stream->state == SUMMA_MP_STATE_PART_HEADERS) {
            char c = data[i++];
            if (c == '\n') {
                size_t line_end    = stream->hdr_len;
                size_t content_end = (line_end > stream->hdr_line_start && stream->hdr_buf[line_end - 1u] == '\r')
                                         ? (line_end - 1u)
                                         : line_end;
                if (content_end == stream->hdr_line_start) {
                    SummaHttpMultipartStatus st = summa_http_mp__parse_and_begin_part(stream);
                    if (st != SUMMA_HTTP_MULTIPART_OK)
                        return st;
                } else {
                    SummaHttpMultipartStatus st = summa_http_mp__hdr_append_byte(stream, '\n');
                    if (st != SUMMA_HTTP_MULTIPART_OK)
                        return st;
                    stream->hdr_line_start = stream->hdr_len;
                }
            } else {
                SummaHttpMultipartStatus st = summa_http_mp__hdr_append_byte(stream, c);
                if (st != SUMMA_HTTP_MULTIPART_OK)
                    return st;
            }
            continue;
        }

        if (stream->state == SUMMA_MP_STATE_PART_DATA) {
            /* Fast path: when no candidate delimiter is pending, emit bulk bytes up to next CR/LF. */
            if (stream->substate == SUMMA_MP_DATA_NONE) {
                size_t scan = i;
                while (scan < len && data[scan] != '\r' && data[scan] != '\n')
                    ++scan;
                if (scan > i) {
                    SummaHttpMultipartStatus st = summa_http_mp__emit_data(stream, data + i, scan - i);
                    if (st != SUMMA_HTTP_MULTIPART_OK)
                        return st;
                    i = scan;
                    if (i >= len)
                        break;
                }
                char c = data[i++];
                if (c == '\r') {
                    summa_http_mp__hold_push(stream, '\r');
                    stream->substate = SUMMA_MP_DATA_NL_CR;
                } else { /* c == '\n' */
                    summa_http_mp__hold_push(stream, '\n');
                    stream->hold_dash_off = 1u;
                    stream->substate      = SUMMA_MP_DATA_MATCH_DASH;
                }
                continue;
            }

            /* Candidate delimiter byte-by-byte state machine; on mismatch, flush `hold` and reprocess `c`. */
            char c = data[i];
            switch (stream->substate) {
            case SUMMA_MP_DATA_NL_CR:
                if (c == '\n') {
                    ++i;
                    summa_http_mp__hold_push(stream, '\n');
                    stream->hold_dash_off = 2u;
                    stream->substate      = SUMMA_MP_DATA_MATCH_DASH;
                } else {
                    SummaHttpMultipartStatus st = summa_http_mp__flush_hold(stream);
                    if (st != SUMMA_HTTP_MULTIPART_OK)
                        return st;
                    /* Do NOT increment i: reprocess `c` from DATA_NONE. */
                }
                break;

            case SUMMA_MP_DATA_MATCH_DASH: {
                size_t matched = stream->hold_len - stream->hold_dash_off;
                if (c == stream->dash_boundary[matched]) {
                    ++i;
                    summa_http_mp__hold_push(stream, c);
                    if (matched + 1u == stream->dash_len) {
                        stream->substate      = SUMMA_MP_DATA_AFTER_B;
                        stream->hold_ws_count = 0u;
                    }
                } else {
                    SummaHttpMultipartStatus st = summa_http_mp__flush_hold(stream);
                    if (st != SUMMA_HTTP_MULTIPART_OK)
                        return st;
                    /* Reprocess `c` from DATA_NONE. */
                }
                break;
            }

            case SUMMA_MP_DATA_AFTER_B:
                if (c == '-') {
                    ++i;
                    summa_http_mp__hold_push(stream, '-');
                    stream->substate = SUMMA_MP_DATA_CLOSE_DASH1;
                } else if (c == '\n') {
                    ++i;
                    stream->hold_len            = 0u;
                    stream->hold_dash_off       = 0u;
                    stream->substate            = SUMMA_MP_DATA_NONE;
                    SummaHttpMultipartStatus st = summa_http_mp__emit_part_end(stream);
                    if (st != SUMMA_HTTP_MULTIPART_OK)
                        return st;
                    stream->state          = SUMMA_MP_STATE_PART_HEADERS;
                    stream->hdr_len        = 0u;
                    stream->hdr_line_start = 0u;
                } else if (c == '\r') {
                    ++i;
                    summa_http_mp__hold_push(stream, '\r');
                    stream->substate = SUMMA_MP_DATA_AFTER_CR;
                } else if (summa_http_form__is_ows(c) && stream->hold_ws_count < SUMMA_MP_MAX_TRANSPORT_PADDING) {
                    ++i;
                    summa_http_mp__hold_push(stream, c);
                    stream->hold_ws_count++;
                    stream->substate = SUMMA_MP_DATA_AFTER_WS;
                } else {
                    SummaHttpMultipartStatus st = summa_http_mp__flush_hold(stream);
                    if (st != SUMMA_HTTP_MULTIPART_OK)
                        return st;
                }
                break;

            case SUMMA_MP_DATA_AFTER_WS:
                if (summa_http_form__is_ows(c) && stream->hold_ws_count < SUMMA_MP_MAX_TRANSPORT_PADDING) {
                    ++i;
                    summa_http_mp__hold_push(stream, c);
                    stream->hold_ws_count++;
                } else if (c == '\n') {
                    ++i;
                    stream->hold_len            = 0u;
                    stream->hold_dash_off       = 0u;
                    stream->substate            = SUMMA_MP_DATA_NONE;
                    SummaHttpMultipartStatus st = summa_http_mp__emit_part_end(stream);
                    if (st != SUMMA_HTTP_MULTIPART_OK)
                        return st;
                    stream->state          = SUMMA_MP_STATE_PART_HEADERS;
                    stream->hdr_len        = 0u;
                    stream->hdr_line_start = 0u;
                } else if (c == '\r') {
                    ++i;
                    summa_http_mp__hold_push(stream, '\r');
                    stream->substate = SUMMA_MP_DATA_AFTER_CR;
                } else {
                    SummaHttpMultipartStatus st = summa_http_mp__flush_hold(stream);
                    if (st != SUMMA_HTTP_MULTIPART_OK)
                        return st;
                }
                break;

            case SUMMA_MP_DATA_AFTER_CR:
                if (c == '\n') {
                    ++i;
                    stream->hold_len            = 0u;
                    stream->hold_dash_off       = 0u;
                    stream->substate            = SUMMA_MP_DATA_NONE;
                    SummaHttpMultipartStatus st = summa_http_mp__emit_part_end(stream);
                    if (st != SUMMA_HTTP_MULTIPART_OK)
                        return st;
                    stream->state          = SUMMA_MP_STATE_PART_HEADERS;
                    stream->hdr_len        = 0u;
                    stream->hdr_line_start = 0u;
                } else {
                    SummaHttpMultipartStatus st = summa_http_mp__flush_hold(stream);
                    if (st != SUMMA_HTTP_MULTIPART_OK)
                        return st;
                }
                break;

            case SUMMA_MP_DATA_CLOSE_DASH1:
                if (c == '-') {
                    ++i;
                    summa_http_mp__hold_push(stream, '-');
                    stream->hold_ws_count = 0u;
                    stream->substate      = SUMMA_MP_DATA_CLOSE_WS;
                } else {
                    SummaHttpMultipartStatus st = summa_http_mp__flush_hold(stream);
                    if (st != SUMMA_HTTP_MULTIPART_OK)
                        return st;
                }
                break;

            case SUMMA_MP_DATA_CLOSE_WS:
                if (summa_http_form__is_ows(c) && stream->hold_ws_count < SUMMA_MP_MAX_TRANSPORT_PADDING) {
                    ++i;
                    summa_http_mp__hold_push(stream, c);
                    stream->hold_ws_count++;
                } else if (c == '\n') {
                    ++i;
                    stream->hold_len            = 0u;
                    stream->hold_dash_off       = 0u;
                    stream->substate            = SUMMA_MP_DATA_NONE;
                    SummaHttpMultipartStatus st = summa_http_mp__emit_part_end(stream);
                    if (st != SUMMA_HTTP_MULTIPART_OK)
                        return st;
                    stream->state = SUMMA_MP_STATE_EPILOGUE;
                } else if (c == '\r') {
                    ++i;
                    summa_http_mp__hold_push(stream, '\r');
                    stream->substate = SUMMA_MP_DATA_CLOSE_CR;
                } else {
                    SummaHttpMultipartStatus st = summa_http_mp__flush_hold(stream);
                    if (st != SUMMA_HTTP_MULTIPART_OK)
                        return st;
                }
                break;

            case SUMMA_MP_DATA_CLOSE_CR:
                if (c == '\n') {
                    ++i;
                    stream->hold_len            = 0u;
                    stream->hold_dash_off       = 0u;
                    stream->substate            = SUMMA_MP_DATA_NONE;
                    SummaHttpMultipartStatus st = summa_http_mp__emit_part_end(stream);
                    if (st != SUMMA_HTTP_MULTIPART_OK)
                        return st;
                    stream->state = SUMMA_MP_STATE_EPILOGUE;
                } else {
                    SummaHttpMultipartStatus st = summa_http_mp__flush_hold(stream);
                    if (st != SUMMA_HTTP_MULTIPART_OK)
                        return st;
                }
                break;

            default:
                return summa_http_mp__fail(stream, SUMMA_HTTP_MULTIPART_ERR_MALFORMED);
            }
        }
    }

    return stream->status;
}

SummaHttpMultipartStatus summa_http_multipart_stream_finish(SummaHttpMultipartStream* stream) {
    if (!stream)
        return SUMMA_HTTP_MULTIPART_ERR_MALFORMED;
    if (stream->status != SUMMA_HTTP_MULTIPART_OK)
        return stream->status;

    if (stream->state == SUMMA_MP_STATE_EPILOGUE)
        return SUMMA_HTTP_MULTIPART_OK;

    /* Closing boundary directly at EOF without trailing CRLF (0-part body `--boundary--`). */
    if (stream->state == SUMMA_MP_STATE_FIRST_AFTER_BOUNDARY && stream->substate == SUMMA_MP_FIRST_CLOSE_WS) {
        stream->state = SUMMA_MP_STATE_EPILOGUE;
        return SUMMA_HTTP_MULTIPART_OK;
    }

    /* Closing boundary directly at EOF after final part (`\r\n--boundary--`). */
    if (stream->state == SUMMA_MP_STATE_PART_DATA && stream->substate == SUMMA_MP_DATA_CLOSE_WS) {
        stream->hold_len            = 0u;
        stream->hold_dash_off       = 0u;
        stream->substate            = SUMMA_MP_DATA_NONE;
        SummaHttpMultipartStatus st = summa_http_mp__emit_part_end(stream);
        if (st != SUMMA_HTTP_MULTIPART_OK)
            return st;
        stream->state = SUMMA_MP_STATE_EPILOGUE;
        return SUMMA_HTTP_MULTIPART_OK;
    }

    return summa_http_mp__fail(stream, SUMMA_HTTP_MULTIPART_ERR_INCOMPLETE);
}

void summa_http_multipart_stream_free(SummaHttpMultipartStream* stream) {
    if (!stream)
        return;
    free(stream->hdr_buf);
    memset(stream, 0, sizeof(*stream));
}

/* ── Buffered Multipart Parser ────────────────────────────────────────────── */

void summa_http_multipart_form_init(SummaHttpMultipartForm* form) {
    if (!form)
        return;
    memset(form, 0, sizeof(*form));
}

static void summa_http_multipart__part_free(SummaHttpMultipartPart* part) {
    if (!part)
        return;
    free(part->name);
    free(part->filename);
    free(part->filename_star);
    free(part->content_type);
    for (size_t i = 0u; i < part->header_count; ++i) {
        free(part->headers[i].name);
        free(part->headers[i].value);
    }
    free(part->headers);
    free(part->data);
    memset(part, 0, sizeof(*part));
}

void summa_http_multipart_form_free(SummaHttpMultipartForm* form) {
    if (!form)
        return;
    for (size_t i = 0u; i < form->part_count; ++i)
        summa_http_multipart__part_free(&form->parts[i]);
    free(form->parts);
    memset(form, 0, sizeof(*form));
}

const SummaHttpMultipartPart* summa_http_multipart_find(const SummaHttpMultipartForm* form, const char* name) {
    if (!form || !name)
        return nullptr;
    for (size_t i = 0u; i < form->part_count; ++i) {
        if (form->parts[i].name && strcmp(form->parts[i].name, name) == 0)
            return &form->parts[i];
    }
    return nullptr;
}

const char* summa_http_multipart_part_header(const SummaHttpMultipartPart* part, const char* name) {
    if (!part || !name)
        return nullptr;
    for (size_t i = 0u; i < part->header_count; ++i) {
        if (summa_http_form__eq_ci(part->headers[i].name, name))
            return part->headers[i].value;
    }
    return nullptr;
}

typedef struct SummaHttpMpBufCtx {
    SummaHttpMultipartForm* form;
    SummaHttpFormBuf        cur_data;
    bool                    oom;
} SummaHttpMpBufCtx;

static bool summa_http_mp__buf_on_begin(const SummaHttpMultipartPartMeta* meta, void* raw_ctx) {
    SummaHttpMpBufCtx*      ctx  = raw_ctx;
    SummaHttpMultipartForm* form = ctx->form;

    if (form->part_count == form->part_capacity) {
        size_t ncap = form->part_capacity ? form->part_capacity * 2u : 4u;
        if (ncap > SIZE_MAX / sizeof(*form->parts)) {
            ctx->oom = true;
            return false;
        }
        SummaHttpMultipartPart* np = realloc(form->parts, ncap * sizeof(*np));
        if (!np) {
            ctx->oom = true;
            return false;
        }
        form->parts         = np;
        form->part_capacity = ncap;
    }

    SummaHttpMultipartPart* part = &form->parts[form->part_count];
    memset(part, 0, sizeof(*part));

    part->name = summa_http_form__strdup_n(meta->name ? meta->name : "", meta->name ? strlen(meta->name) : 0u);
    if (!part->name) {
        ctx->oom = true;
        return false;
    }
    if (meta->filename) {
        part->filename = summa_http_form__strdup_n(meta->filename, strlen(meta->filename));
        if (!part->filename) {
            summa_http_multipart__part_free(part);
            ctx->oom = true;
            return false;
        }
    }
    if (meta->filename_star) {
        part->filename_star = summa_http_form__strdup_n(meta->filename_star, strlen(meta->filename_star));
        if (!part->filename_star) {
            summa_http_multipart__part_free(part);
            ctx->oom = true;
            return false;
        }
    }
    if (meta->content_type) {
        part->content_type = summa_http_form__strdup_n(meta->content_type, strlen(meta->content_type));
        if (!part->content_type) {
            summa_http_multipart__part_free(part);
            ctx->oom = true;
            return false;
        }
    }
    if (meta->header_count > 0u) {
        part->headers = calloc(meta->header_count, sizeof(*part->headers));
        if (!part->headers) {
            summa_http_multipart__part_free(part);
            ctx->oom = true;
            return false;
        }
        for (size_t i = 0u; i < meta->header_count; ++i) {
            part->headers[i].name =
                summa_http_form__strdup_n(meta->headers[i].name ? meta->headers[i].name : "",
                                          meta->headers[i].name ? strlen(meta->headers[i].name) : 0u);
            part->headers[i].value =
                summa_http_form__strdup_n(meta->headers[i].value ? meta->headers[i].value : "",
                                          meta->headers[i].value ? strlen(meta->headers[i].value) : 0u);
            if (!part->headers[i].name || !part->headers[i].value) {
                part->header_count = i + 1u;
                summa_http_multipart__part_free(part);
                ctx->oom = true;
                return false;
            }
        }
        part->header_count = meta->header_count;
    }

    form->part_count++;
    ctx->cur_data.data = nullptr;
    ctx->cur_data.len  = 0u;
    ctx->cur_data.cap  = 0u;
    return true;
}

static bool summa_http_mp__buf_on_data(const char* bytes, size_t len, void* raw_ctx) {
    SummaHttpMpBufCtx* ctx = raw_ctx;
    if (!summa_http_form__buf_append_n(&ctx->cur_data, bytes, len)) {
        ctx->oom = true;
        return false;
    }
    return true;
}

static bool summa_http_mp__buf_on_end(void* raw_ctx) {
    SummaHttpMpBufCtx*      ctx  = raw_ctx;
    SummaHttpMultipartPart* part = &ctx->form->parts[ctx->form->part_count - 1u];
    if (!ctx->cur_data.data) {
        part->data = summa_http_form__strdup_n("", 0u);
        if (!part->data) {
            ctx->oom = true;
            return false;
        }
        part->data_len = 0u;
    } else {
        part->data     = ctx->cur_data.data;
        part->data_len = ctx->cur_data.len;
    }
    ctx->cur_data.data = nullptr;
    ctx->cur_data.len  = 0u;
    ctx->cur_data.cap  = 0u;
    return true;
}

SummaHttpMultipartStatus summa_http_multipart_parse(const char*                      content_type,
                                                    const char*                      body,
                                                    size_t                           body_len,
                                                    const SummaHttpMultipartOptions* opts,
                                                    SummaHttpMultipartForm*          out) {
    if (!out)
        return SUMMA_HTTP_MULTIPART_ERR_MALFORMED;
    summa_http_multipart_form_init(out);
    if (!body && body_len > 0u)
        return SUMMA_HTTP_MULTIPART_ERR_MALFORMED;

    SummaHttpMpBufCtx           ctx = {.form = out};
    SummaHttpMultipartCallbacks cbs = {
        .on_part_begin = summa_http_mp__buf_on_begin,
        .on_part_data  = summa_http_mp__buf_on_data,
        .on_part_end   = summa_http_mp__buf_on_end,
        .ctx           = &ctx,
    };

    SummaHttpMultipartStream stream;
    SummaHttpMultipartStatus st = summa_http_multipart_stream_init(&stream, content_type, opts, &cbs);
    if (st == SUMMA_HTTP_MULTIPART_OK)
        st = summa_http_multipart_stream_feed(&stream, body ? body : "", body_len);
    if (st == SUMMA_HTTP_MULTIPART_OK)
        st = summa_http_multipart_stream_finish(&stream);
    summa_http_multipart_stream_free(&stream);

    if (st != SUMMA_HTTP_MULTIPART_OK) {
        free(ctx.cur_data.data);
        summa_http_multipart_form_free(out);
        if (ctx.oom)
            return SUMMA_HTTP_MULTIPART_ERR_MEM;
        return st;
    }
    return SUMMA_HTTP_MULTIPART_OK;
}

SummaHttpMultipartStatus summa_http_request_multipart(const SummaHttpRequest*          req,
                                                      const SummaHttpMultipartOptions* opts,
                                                      SummaHttpMultipartForm*          out) {
    if (!req || !out)
        return SUMMA_HTTP_MULTIPART_ERR_MALFORMED;
    summa_http_multipart_form_init(out);
    const char* ct = summa_http_request_header(req, "content-type");
    if (!ct)
        return SUMMA_HTTP_MULTIPART_ERR_INVALID_CONTENT_TYPE;
    return summa_http_multipart_parse(ct, req->body ? req->body : "", req->body ? req->body_len : 0u, opts, out);
}

/* ── Multipart Serializer ─────────────────────────────────────────────────── */

static bool summa_http_mp__mem_contains(const char* hay, size_t hlen, const char* needle, size_t nlen) {
    if (nlen == 0u)
        return true;
    if (!hay || hlen < nlen)
        return false;
    for (size_t i = 0u; i + nlen <= hlen; ++i) {
        if (hay[i] == needle[0] && memcmp(hay + i, needle, nlen) == 0)
            return true;
    }
    return false;
}

static bool summa_http_mp__boundary_collides(const SummaHttpMultipartPart* parts, size_t count, const char* boundary) {
    char   dash[SUMMA_HTTP_MULTIPART_MAX_BOUNDARY_LEN + 3u];
    size_t blen = strlen(boundary);
    dash[0]     = '-';
    dash[1]     = '-';
    memcpy(dash + 2u, boundary, blen);
    size_t dlen = blen + 2u;
    for (size_t i = 0u; i < count; ++i) {
        if (parts[i].data && summa_http_mp__mem_contains(parts[i].data, parts[i].data_len, dash, dlen))
            return true;
    }
    return false;
}

static bool summa_http_mp__append_quoted_escaped(SummaHttpFormBuf* buf, const char* s) {
    if (!summa_http_form__buf_putc(buf, '"'))
        return false;
    for (size_t i = 0u; s && s[i] != '\0'; ++i) {
        char c = s[i];
        if (c == '"' || c == '\\') {
            if (!summa_http_form__buf_putc(buf, '\\') || !summa_http_form__buf_putc(buf, c))
                return false;
        } else if (c == '\r' || c == '\n') {
            if (!summa_http_form__buf_putc(buf, ' '))
                return false;
        } else {
            if (!summa_http_form__buf_putc(buf, c))
                return false;
        }
    }
    return summa_http_form__buf_putc(buf, '"');
}

static bool summa_http_mp__append_sanitized_hdr(SummaHttpFormBuf* buf, const char* s) {
    for (size_t i = 0u; s && s[i] != '\0'; ++i) {
        char c = s[i];
        if (!summa_http_form__buf_putc(buf, (c == '\r' || c == '\n') ? ' ' : c))
            return false;
    }
    return true;
}

bool summa_http_multipart_encode(const SummaHttpMultipartPart* parts,
                                 size_t                        part_count,
                                 const char*                   boundary_opt,
                                 char**                        out_boundary,
                                 char**                        out_body,
                                 size_t*                       out_body_len) {
    if (out_boundary)
        *out_boundary = nullptr;
    if (out_body)
        *out_body = nullptr;
    if (out_body_len)
        *out_body_len = 0u;
    if (!out_body || (!parts && part_count > 0u))
        return false;

    char boundary[SUMMA_HTTP_MULTIPART_MAX_BOUNDARY_LEN + 1u];
    if (boundary_opt && boundary_opt[0] != '\0') {
        size_t blen = strlen(boundary_opt);
        if (!summa_http_multipart__is_valid_boundary(boundary_opt, blen))
            return false;
        memcpy(boundary, boundary_opt, blen + 1u);
    } else {
        static atomic_uint_fast64_t seq = 1u;
        bool                        ok  = false;
        for (int attempt = 0; attempt < 64; ++attempt) {
            uint64_t n = atomic_fetch_add(&seq, 1u);
            uint64_t t = (uint64_t)time(nullptr);
            uint64_t p = (uint64_t)(uintptr_t)parts;
            uint64_t m = (n * 0x9E3779B97F4A7C15ULL) ^ (t << 17) ^ (p >> 3) ^ (uint64_t)attempt;
            snprintf(boundary,
                     sizeof(boundary),
                     "----SummaFormBoundary%016llx%08llx",
                     (unsigned long long)m,
                     (unsigned long long)(n & 0xFFFFFFFFULL));
            if (!summa_http_mp__boundary_collides(parts, part_count, boundary)) {
                ok = true;
                break;
            }
        }
        if (!ok)
            return false;
    }

    SummaHttpFormBuf buf = {0};
    if (!summa_http_form__buf_reserve(&buf, 256u))
        return false;
    buf.data[0] = '\0';

    for (size_t i = 0u; i < part_count; ++i) {
        const SummaHttpMultipartPart* part = &parts[i];
        if (!part->name) {
            free(buf.data);
            return false;
        }
        if (!summa_http_form__buf_append(&buf, "--") || !summa_http_form__buf_append(&buf, boundary) ||
            !summa_http_form__buf_append(&buf, "\r\nContent-Disposition: form-data; name=") ||
            !summa_http_mp__append_quoted_escaped(&buf, part->name)) {
            free(buf.data);
            return false;
        }
        if (part->filename) {
            if (!summa_http_form__buf_append(&buf, "; filename=") ||
                !summa_http_mp__append_quoted_escaped(&buf, part->filename)) {
                free(buf.data);
                return false;
            }
        }
        if (part->filename_star) {
            char*  enc    = nullptr;
            size_t enclen = 0u;
            if (!summa_http_percent_encode(part->filename_star, strlen(part->filename_star), false, &enc, &enclen)) {
                free(buf.data);
                return false;
            }
            bool ok = summa_http_form__buf_append(&buf, "; filename*=UTF-8''") &&
                      summa_http_form__buf_append_n(&buf, enc, enclen);
            free(enc);
            if (!ok) {
                free(buf.data);
                return false;
            }
        }
        if (!summa_http_form__buf_append(&buf, "\r\n")) {
            free(buf.data);
            return false;
        }
        if (part->content_type && part->content_type[0] != '\0') {
            if (!summa_http_form__buf_append(&buf, "Content-Type: ") ||
                !summa_http_mp__append_sanitized_hdr(&buf, part->content_type) ||
                !summa_http_form__buf_append(&buf, "\r\n")) {
                free(buf.data);
                return false;
            }
        }
        for (size_t h = 0u; h < part->header_count; ++h) {
            const char* hk = part->headers[h].name;
            const char* hv = part->headers[h].value;
            if (!hk || !*hk || !hv)
                continue;
            if (summa_http_form__eq_ci(hk, "content-disposition"))
                continue;
            if (part->content_type && part->content_type[0] != '\0' && summa_http_form__eq_ci(hk, "content-type"))
                continue;
            if (!summa_http_mp__append_sanitized_hdr(&buf, hk) || !summa_http_form__buf_append(&buf, ": ") ||
                !summa_http_mp__append_sanitized_hdr(&buf, hv) || !summa_http_form__buf_append(&buf, "\r\n")) {
                free(buf.data);
                return false;
            }
        }
        if (!summa_http_form__buf_append(&buf, "\r\n") ||
            !summa_http_form__buf_append_n(&buf, part->data ? part->data : "", part->data ? part->data_len : 0u) ||
            !summa_http_form__buf_append(&buf, "\r\n")) {
            free(buf.data);
            return false;
        }
    }

    if (!summa_http_form__buf_append(&buf, "--") || !summa_http_form__buf_append(&buf, boundary) ||
        !summa_http_form__buf_append(&buf, "--\r\n")) {
        free(buf.data);
        return false;
    }

    if (out_boundary) {
        *out_boundary = summa_http_form__strdup_n(boundary, strlen(boundary));
        if (!*out_boundary) {
            free(buf.data);
            return false;
        }
    }
    *out_body = buf.data;
    if (out_body_len)
        *out_body_len = buf.len;
    return true;
}

#endif /* SUMMA_HTTP_FORM_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_FORM_IMPLEMENTATION */

/* ── Optional Scheme Implementation ───────────────────────────────────────── */
#ifdef SUMMA_HTTP_FORM_SCHEME_IMPLEMENTATION
#ifndef SUMMA_HTTP_FORM_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_FORM_SCHEME_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static bool summa_http_form_scm__eq_ci(const char* a, const char* b) {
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

static bool summa_http_form_scm__key_matches(const SummaSchemeValue* k, const char* target) {
    if (!k)
        return false;
    if (k->type == SummaSchemeSymbolType && k->value.symbol.value)
        return strcmp(k->value.symbol.value->value, target) == 0;
    if (k->type == SummaSchemeStringType && k->value.string.value && k->value.string.value->value)
        return summa_http_form_scm__eq_ci(k->value.string.value->value, target);
    return false;
}

static const SummaSchemeValue* summa_http_form_scm__entry_val(const SummaSchemeValue* entry,
                                                              SummaSchemeValue*       storage) {
    if (!entry || entry->type != SummaSchemePairType || !entry->value.pair)
        return nullptr;
    const SummaSchemeValue* cdr = &entry->value.pair->cdr;
    /* Support both `(key . val)` and `(key val)` forms just like http_scheme.h. */
    if (cdr->type == SummaSchemePairType && cdr->value.pair && cdr->value.pair->cdr.type == SummaSchemeNullType) {
        *storage = cdr->value.pair->car;
        return storage;
    }
    *storage = *cdr;
    return storage;
}

static bool summa_http_form_scm__alist_get(const SummaSchemeValue* alist, const char* key, SummaSchemeValue* out_val) {
    if (!alist || !key || !out_val)
        return false;
    SummaSchemeValue cur = *alist;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type == SummaSchemePairType && entry->value.pair &&
            summa_http_form_scm__key_matches(&entry->value.pair->car, key)) {
            SummaSchemeValue        tmp = {0};
            const SummaSchemeValue* v   = summa_http_form_scm__entry_val(entry, &tmp);
            if (v) {
                *out_val = *v;
                return true;
            }
        }
        cur = cur.value.pair->cdr;
    }
    return false;
}

static bool summa_http_form_scm__val_to_bytes(const SummaSchemeValue* val,
                                              const char**            out_ptr,
                                              size_t*                 out_len,
                                              char**                  out_owned) {
    *out_ptr   = "";
    *out_len   = 0u;
    *out_owned = nullptr;
    if (!val)
        return false;
    if (val->type == SummaSchemeStringType && val->value.string.value) {
        *out_ptr = val->value.string.value->value ? val->value.string.value->value : "";
        *out_len = val->value.string.value->length;
        return true;
    }
    if (val->type == SummaSchemeBytevectorType && val->value.bytevector.value) {
        *out_ptr = (const char*)val->value.bytevector.value->data;
        *out_len = val->value.bytevector.value->length;
        return true;
    }
    if (val->type == SummaSchemeSymbolType && val->value.symbol.value) {
        *out_ptr = val->value.symbol.value->value;
        *out_len = val->value.symbol.value->length;
        return true;
    }
    if (val->type == SummaSchemeIntegerType || val->type == SummaSchemeFloatingType ||
        val->type == SummaSchemeBigIntType || val->type == SummaSchemeRationalType ||
        val->type == SummaSchemeComplexType) {
        char* s = summa_scheme_number_to_cstr(val, 10);
        if (!s)
            return false;
        *out_ptr   = s;
        *out_len   = strlen(s);
        *out_owned = s;
        return true;
    }
    if (val->type == SummaSchemeNullType || (val->type == SummaSchemeBooleanType && !val->value.boolean.value)) {
        *out_ptr = "";
        *out_len = 0u;
        return true;
    }
    return false;
}

static bool
summa_http_form_scm__alist_get_headers(const SummaSchemeValue* alist, const char* key, SummaSchemeValue* out_val) {
    if (!alist || !key || !out_val)
        return false;
    SummaSchemeValue cur = *alist;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type == SummaSchemePairType && entry->value.pair &&
            summa_http_form_scm__key_matches(&entry->value.pair->car, key)) {
            SummaSchemeValue hc = entry->value.pair->cdr;
            /* Unwrap `(headers ((k . v) ...))` or `(headers ())` while keeping `(headers . ((k . v)))` intact. */
            if (hc.type == SummaSchemePairType && hc.value.pair && hc.value.pair->cdr.type == SummaSchemeNullType &&
                (hc.value.pair->car.type == SummaSchemeNullType ||
                 (hc.value.pair->car.type == SummaSchemePairType && hc.value.pair->car.value.pair &&
                  hc.value.pair->car.value.pair->car.type == SummaSchemePairType))) {
                hc = hc.value.pair->car;
            }
            *out_val = hc;
            return true;
        }
        cur = cur.value.pair->cdr;
    }
    return false;
}

static bool summa_http_form_scm__req_header(const SummaSchemeValue* req, const char* name, const char** out_val) {
    *out_val              = nullptr;
    SummaSchemeValue hdrs = {0};
    if (!summa_http_form_scm__alist_get_headers(req, "headers", &hdrs))
        return false;
    while (hdrs.type == SummaSchemePairType && hdrs.value.pair) {
        const SummaSchemeValue* entry = &hdrs.value.pair->car;
        if (entry->type == SummaSchemePairType && entry->value.pair &&
            summa_http_form_scm__key_matches(&entry->value.pair->car, name)) {
            SummaSchemeValue        tmp = {0};
            const SummaSchemeValue* v   = summa_http_form_scm__entry_val(entry, &tmp);
            if (v && v->type == SummaSchemeStringType && v->value.string.value && v->value.string.value->value) {
                *out_val = v->value.string.value->value;
                return true;
            }
        }
        hdrs = hdrs.value.pair->cdr;
    }
    return false;
}

static SummaSchemeValue summa_http_form_scm__make_str_n(const char* s, size_t n) {
    return (SummaSchemeValue){
        .type               = SummaSchemeStringType,
        .value.string.value = summa_scheme_string_make_n(s ? s : "", n),
    };
}

static SummaSchemeValue summa_http_form_scm__params_to_alist(const SummaHttpFormParams* p) {
    SummaSchemeValue acc = summa_make_scheme_null();
    for (size_t i = p->count; i > 0u; --i) {
        const SummaHttpFormField* f = &p->fields[i - 1u];
        SummaSchemeValue          k = summa_http_form_scm__make_str_n(f->name, f->name_len);
        SummaSchemeValue          v = summa_http_form_scm__make_str_n(f->value, f->value_len);
        acc                         = summa_scheme_pair_make(summa_scheme_pair_make(k, v), acc);
    }
    return acc;
}

static SummaSchemeValue summa_http_form_scm__make_assoc(const char* key, SummaSchemeValue val) {
    return summa_scheme_pair_make(summa_make_scheme_symbol(key), val);
}

static SummaSchemeError summa_http_form_scm__native_query_params([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                 const SummaList                               args,
                                                                 [[maybe_unused]] void* userdata,
                                                                 SummaSchemeValue*      out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-request-query-params - expects 1 request argument");
    const SummaSchemeValue* req = &args->value[0];
    if (req->type != SummaSchemePairType && req->type != SummaSchemeNullType)
        return summa_make_error("http-request-query-params - request must be an alist");

    SummaSchemeValue qval = {0};
    const char*      qptr = "";
    size_t           qlen = 0u;
    if (summa_http_form_scm__alist_get(req, "query", &qval)) {
        if (qval.type == SummaSchemeStringType && qval.value.string.value) {
            qptr = qval.value.string.value->value ? qval.value.string.value->value : "";
            qlen = qval.value.string.value->length;
        }
    }

    SummaHttpFormParams params;
    if (!summa_http_form_parse(qptr, qlen, SUMMA_HTTP_FORM_DEFAULT_MAX_FIELDS, &params))
        return summa_make_error("http-request-query-params - malformed query string");

    *out = summa_http_form_scm__params_to_alist(&params);
    summa_http_form_params_free(&params);
    return summa_success();
}

static SummaSchemeError summa_http_form_scm__native_query_param([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                const SummaList                               args,
                                                                [[maybe_unused]] void*                        userdata,
                                                                SummaSchemeValue*                             out) {
    if (!args || (args->length != 2u && args->length != 3u))
        return summa_make_error("http-request-query-param - expects (req name [default])");
    const SummaSchemeValue* req  = &args->value[0];
    const SummaSchemeValue* name = &args->value[1];
    if (req->type != SummaSchemePairType && req->type != SummaSchemeNullType)
        return summa_make_error("http-request-query-param - request must be an alist");
    if (name->type != SummaSchemeStringType || !name->value.string.value)
        return summa_make_error("http-request-query-param - name must be a string");

    SummaSchemeValue qval = {0};
    const char*      qptr = "";
    size_t           qlen = 0u;
    if (summa_http_form_scm__alist_get(req, "query", &qval)) {
        if (qval.type == SummaSchemeStringType && qval.value.string.value) {
            qptr = qval.value.string.value->value ? qval.value.string.value->value : "";
            qlen = qval.value.string.value->length;
        }
    }

    SummaHttpFormParams params;
    if (!summa_http_form_parse(qptr, qlen, SUMMA_HTTP_FORM_DEFAULT_MAX_FIELDS, &params))
        return summa_make_error("http-request-query-param - malformed query string");

    const char* target = name->value.string.value->value ? name->value.string.value->value : "";
    size_t      tlen   = name->value.string.value->length;
    for (size_t i = 0u; i < params.count; ++i) {
        if (params.fields[i].name_len == tlen && memcmp(params.fields[i].name, target, tlen) == 0) {
            *out = summa_http_form_scm__make_str_n(params.fields[i].value, params.fields[i].value_len);
            summa_http_form_params_free(&params);
            return summa_success();
        }
    }
    summa_http_form_params_free(&params);

    if (args->length == 3u)
        return summa_scheme_value_copy(out, &args->value[2]);
    *out = summa_make_scheme_boolean(false);
    return summa_success();
}

static SummaSchemeError summa_http_form_scm__native_request_form([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                 const SummaList                               args,
                                                                 [[maybe_unused]] void* userdata,
                                                                 SummaSchemeValue*      out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-request-form - expects 1 request argument");
    const SummaSchemeValue* req = &args->value[0];
    if (req->type != SummaSchemePairType && req->type != SummaSchemeNullType)
        return summa_make_error("http-request-form - request must be an alist");

    const char* ct = nullptr;
    if (!summa_http_form_scm__req_header(req, "content-type", &ct) || !ct)
        return summa_make_error("http-request-form - missing Content-Type header");

    /* Validate media type via temporary request check without duplicating parser rules. */
    const char* p = ct;
    while (*p == ' ' || *p == '\t')
        ++p;
    const char* end = p;
    while (*end && *end != ';')
        ++end;
    while (end > p && (end[-1] == ' ' || end[-1] == '\t'))
        --end;
    static const char FORM_CT[] = "application/x-www-form-urlencoded";
    size_t            mlen      = (size_t)(end - p);
    bool              ct_ok     = (mlen == sizeof(FORM_CT) - 1u);
    for (size_t i = 0u; ct_ok && i < mlen; ++i) {
        if (tolower((unsigned char)p[i]) != tolower((unsigned char)FORM_CT[i]))
            ct_ok = false;
    }
    if (!ct_ok)
        return summa_make_error("http-request-form - Content-Type is not application/x-www-form-urlencoded");

    SummaSchemeValue bval  = {0};
    const char*      bptr  = "";
    size_t           blen  = 0u;
    char*            owned = nullptr;
    if (summa_http_form_scm__alist_get(req, "body", &bval)) {
        if (!summa_http_form_scm__val_to_bytes(&bval, &bptr, &blen, &owned))
            return summa_make_error("http-request-form - unsupported request body type");
    }

    SummaHttpFormParams params;
    bool                ok = summa_http_form_parse(bptr, blen, SUMMA_HTTP_FORM_DEFAULT_MAX_FIELDS, &params);
    free(owned);
    if (!ok)
        return summa_make_error("http-request-form - malformed URL-encoded form body");

    *out = summa_http_form_scm__params_to_alist(&params);
    summa_http_form_params_free(&params);
    return summa_success();
}

static SummaSchemeError
summa_http_form_scm__native_request_multipart([[maybe_unused]] const SummaSchemeEnvironment env,
                                              const SummaList                               args,
                                              [[maybe_unused]] void*                        userdata,
                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-request-multipart - expects 1 request argument");
    const SummaSchemeValue* req = &args->value[0];
    if (req->type != SummaSchemePairType && req->type != SummaSchemeNullType)
        return summa_make_error("http-request-multipart - request must be an alist");

    const char* ct = nullptr;
    if (!summa_http_form_scm__req_header(req, "content-type", &ct) || !ct)
        return summa_make_error("http-request-multipart - missing Content-Type header");

    SummaSchemeValue bval  = {0};
    const char*      bptr  = "";
    size_t           blen  = 0u;
    char*            owned = nullptr;
    if (summa_http_form_scm__alist_get(req, "body", &bval)) {
        if (!summa_http_form_scm__val_to_bytes(&bval, &bptr, &blen, &owned))
            return summa_make_error("http-request-multipart - unsupported request body type");
    }

    SummaHttpMultipartForm   form;
    SummaHttpMultipartStatus st = summa_http_multipart_parse(ct, bptr, blen, nullptr, &form);
    free(owned);
    if (st != SUMMA_HTTP_MULTIPART_OK)
        return summa_make_error(summa_http_multipart_status_name(st));

    SummaSchemeValue parts_list = summa_make_scheme_null();
    for (size_t i = form.part_count; i > 0u; --i) {
        const SummaHttpMultipartPart* part = &form.parts[i - 1u];

        SummaSchemeValue hdrs = summa_make_scheme_null();
        for (size_t h = part->header_count; h > 0u; --h) {
            const SummaHttpHeader* hh = &part->headers[h - 1u];
            SummaSchemeValue       he = summa_scheme_pair_make(summa_make_scheme_string(hh->name ? hh->name : ""),
                                                               summa_make_scheme_string(hh->value ? hh->value : ""));
            hdrs                      = summa_scheme_pair_make(he, hdrs);
        }

        const char*      fn     = part->filename ? part->filename : part->filename_star;
        SummaSchemeValue fn_val = fn ? summa_make_scheme_string(fn) : summa_make_scheme_boolean(false);
        SummaSchemeValue ct_val =
            part->content_type ? summa_make_scheme_string(part->content_type) : summa_make_scheme_boolean(false);
        SummaSchemeValue data_val = summa_http_form_scm__make_str_n(part->data ? part->data : "", part->data_len);

        SummaSchemeValue fields[5] = {
            summa_http_form_scm__make_assoc("name", summa_make_scheme_string(part->name ? part->name : "")),
            summa_http_form_scm__make_assoc("filename", fn_val),
            summa_http_form_scm__make_assoc("content-type", ct_val),
            summa_http_form_scm__make_assoc("headers", hdrs),
            summa_http_form_scm__make_assoc("data", data_val),
        };
        SummaSchemeValue part_alist = summa_scheme_list_from_array(fields, 5u);
        parts_list                  = summa_scheme_pair_make(part_alist, parts_list);
    }

    summa_http_multipart_form_free(&form);
    *out = parts_list;
    return summa_success();
}

static SummaSchemeError summa_http_form_scm__native_form_encode([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                const SummaList                               args,
                                                                [[maybe_unused]] void*                        userdata,
                                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-form-encode - expects 1 alist argument");

    size_t count = 0u;
    if (!summa_scheme_is_proper_list(&args->value[0], &count))
        return summa_make_error("http-form-encode - argument must be a proper alist");

    SummaHttpFormField* fields  = count > 0u ? calloc(count, sizeof(*fields)) : nullptr;
    char**              owned_k = count > 0u ? calloc(count, sizeof(*owned_k)) : nullptr;
    char**              owned_v = count > 0u ? calloc(count, sizeof(*owned_v)) : nullptr;
    if (count > 0u && (!fields || !owned_k || !owned_v)) {
        free(fields);
        free(owned_k);
        free(owned_v);
        return summa_make_error("http-form-encode - out of memory");
    }

    SummaSchemeValue cur = args->value[0];
    size_t           idx = 0u;
    bool             ok  = true;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type != SummaSchemePairType || !entry->value.pair) {
            ok = false;
            break;
        }
        const char*             kptr = nullptr;
        size_t                  klen = 0u;
        const char*             vptr = nullptr;
        size_t                  vlen = 0u;
        SummaSchemeValue        vtmp = {0};
        const SummaSchemeValue* vval = summa_http_form_scm__entry_val(entry, &vtmp);
        if (!vval || !summa_http_form_scm__val_to_bytes(&entry->value.pair->car, &kptr, &klen, &owned_k[idx]) ||
            !summa_http_form_scm__val_to_bytes(vval, &vptr, &vlen, &owned_v[idx])) {
            ok = false;
            break;
        }
        fields[idx].name      = (char*)(uintptr_t)kptr;
        fields[idx].name_len  = klen;
        fields[idx].value     = (char*)(uintptr_t)vptr;
        fields[idx].value_len = vlen;
        idx++;
        cur = cur.value.pair->cdr;
    }

    char*  encoded = nullptr;
    size_t enc_len = 0u;
    if (ok)
        ok = summa_http_form_encode(fields, idx, &encoded, &enc_len);

    for (size_t i = 0u; i < count; ++i) {
        free(owned_k[i]);
        free(owned_v[i]);
    }
    free(fields);
    free(owned_k);
    free(owned_v);

    if (!ok) {
        free(encoded);
        return summa_make_error("http-form-encode - invalid alist entry or encoding error");
    }

    *out = summa_http_form_scm__make_str_n(encoded, enc_len);
    free(encoded);
    return summa_success();
}

static SummaSchemeError summa_http_form_scm__native_multipart_encode([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                     const SummaList        args,
                                                                     [[maybe_unused]] void* userdata,
                                                                     SummaSchemeValue*      out) {
    if (!args || (args->length != 1u && args->length != 2u))
        return summa_make_error("http-multipart-encode - expects (parts [boundary])");

    const char* boundary_opt = nullptr;
    if (args->length == 2u) {
        if (args->value[1].type != SummaSchemeStringType || !args->value[1].value.string.value ||
            !args->value[1].value.string.value->value) {
            return summa_make_error("http-multipart-encode - boundary must be a string");
        }
        boundary_opt = args->value[1].value.string.value->value;
    }

    size_t count = 0u;
    if (!summa_scheme_is_proper_list(&args->value[0], &count))
        return summa_make_error("http-multipart-encode - parts must be a proper list");

    SummaHttpMultipartPart* parts      = count > 0u ? calloc(count, sizeof(*parts)) : nullptr;
    char**                  owned_data = count > 0u ? calloc(count, sizeof(*owned_data)) : nullptr;
    if (count > 0u && (!parts || !owned_data)) {
        free(parts);
        free(owned_data);
        return summa_make_error("http-multipart-encode - out of memory");
    }

    SummaSchemeValue cur = args->value[0];
    size_t           idx = 0u;
    bool             ok  = true;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* palist = &cur.value.pair->car;
        if (palist->type != SummaSchemePairType) {
            ok = false;
            break;
        }
        SummaSchemeValue v = {0};
        if (!summa_http_form_scm__alist_get(palist, "name", &v) ||
            (v.type != SummaSchemeStringType && v.type != SummaSchemeSymbolType)) {
            ok = false;
            break;
        }
        if (v.type == SummaSchemeStringType && v.value.string.value && v.value.string.value->value)
            parts[idx].name = v.value.string.value->value;
        else if (v.type == SummaSchemeSymbolType && v.value.symbol.value)
            parts[idx].name = (char*)(uintptr_t)v.value.symbol.value->value;
        else {
            ok = false;
            break;
        }

        if (summa_http_form_scm__alist_get(palist, "filename", &v) && v.type == SummaSchemeStringType &&
            v.value.string.value && v.value.string.value->value) {
            parts[idx].filename = v.value.string.value->value;
        }
        if (summa_http_form_scm__alist_get(palist, "filename*", &v) && v.type == SummaSchemeStringType &&
            v.value.string.value && v.value.string.value->value) {
            parts[idx].filename_star = v.value.string.value->value;
        }
        if (summa_http_form_scm__alist_get(palist, "content-type", &v) && v.type == SummaSchemeStringType &&
            v.value.string.value && v.value.string.value->value) {
            parts[idx].content_type = v.value.string.value->value;
        }
        if (summa_http_form_scm__alist_get(palist, "data", &v)) {
            const char* dptr = nullptr;
            size_t      dlen = 0u;
            if (!summa_http_form_scm__val_to_bytes(&v, &dptr, &dlen, &owned_data[idx])) {
                ok = false;
                break;
            }
            parts[idx].data     = (char*)(uintptr_t)dptr;
            parts[idx].data_len = dlen;
        }
        if (summa_http_form_scm__alist_get_headers(palist, "headers", &v) && v.type == SummaSchemePairType) {
            size_t hcount = 0u;
            if (!summa_scheme_is_proper_list(&v, &hcount)) {
                ok = false;
                break;
            }
            if (hcount > 0u) {
                parts[idx].headers = calloc(hcount, sizeof(*parts[idx].headers));
                if (!parts[idx].headers) {
                    ok = false;
                    break;
                }
                SummaSchemeValue hc = v;
                size_t           hi = 0u;
                while (hc.type == SummaSchemePairType && hc.value.pair) {
                    const SummaSchemeValue* he = &hc.value.pair->car;
                    if (he->type == SummaSchemePairType && he->value.pair) {
                        SummaSchemeValue        hvtmp = {0};
                        const SummaSchemeValue* hv    = summa_http_form_scm__entry_val(he, &hvtmp);
                        const SummaSchemeValue* hk    = &he->value.pair->car;
                        const char*             kstr  = nullptr;
                        if (hk->type == SummaSchemeStringType && hk->value.string.value)
                            kstr = hk->value.string.value->value;
                        else if (hk->type == SummaSchemeSymbolType && hk->value.symbol.value)
                            kstr = hk->value.symbol.value->value;
                        if (kstr && hv && hv->type == SummaSchemeStringType && hv->value.string.value) {
                            parts[idx].headers[hi].name  = (char*)(uintptr_t)kstr;
                            parts[idx].headers[hi].value = hv->value.string.value->value;
                            hi++;
                        }
                    }
                    hc = hc.value.pair->cdr;
                }
                parts[idx].header_count = hi;
            }
        }
        idx++;
        cur = cur.value.pair->cdr;
    }

    char*  boundary = nullptr;
    char*  body     = nullptr;
    size_t body_len = 0u;
    if (ok)
        ok = summa_http_multipart_encode(parts, idx, boundary_opt, &boundary, &body, &body_len);

    for (size_t i = 0u; i < count; ++i) {
        free(parts[i].headers);
        free(owned_data[i]);
    }
    free(parts);
    free(owned_data);

    if (!ok) {
        free(boundary);
        free(body);
        return summa_make_error("http-multipart-encode - invalid part specification or encoding error");
    }

    *out = summa_scheme_pair_make(summa_make_scheme_string(boundary), summa_http_form_scm__make_str_n(body, body_len));
    free(boundary);
    free(body);
    return summa_success();
}

bool summa_http_form_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"http-request-query-params", summa_http_form_scm__native_query_params},
        {"http-request-query-param", summa_http_form_scm__native_query_param},
        {"http-request-form", summa_http_form_scm__native_request_form},
        {"http-request-multipart", summa_http_form_scm__native_request_multipart},
        {"http-form-encode", summa_http_form_scm__native_form_encode},
        {"http-multipart-encode", summa_http_form_scm__native_multipart_encode},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }
    return true;
}

#endif /* SUMMA_HTTP_FORM_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_FORM_SCHEME_IMPLEMENTATION */
