#ifndef SUMMA_HTTP_JSON_H
#define SUMMA_HTTP_JSON_H

/*
 * summa/http/http_json.h — HTTP JSON request/response parsing, serialization,
 *                          and optional (summa http) Scheme JSON bridge built on
 *                          summa/http and summa/json.
 * Single-file STB-style C23 library. Zero external dependencies.
 *
 * Define SUMMA_HTTP_JSON_IMPLEMENTATION in exactly one translation unit before
 * including this header for the C API.
 * Optionally define SUMMA_HTTP_JSON_SCHEME_IMPLEMENTATION in one translation unit
 * for the Scheme (summa http) JSON bridge (`summa_http_json_scheme_register`).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <summa/http/http.h>
#include <summa/json/json.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

#define SUMMA_HTTP_JSON_CONTENT_TYPE "application/json; charset=utf-8"

typedef enum {
    SUMMA_HTTP_JSON_OK = 0,
    SUMMA_HTTP_JSON_ERR_MISSING_CONTENT_TYPE,
    SUMMA_HTTP_JSON_ERR_UNSUPPORTED_MEDIA_TYPE,
    SUMMA_HTTP_JSON_ERR_INVALID_JSON,
    SUMMA_HTTP_JSON_ERR_MEM,
} SummaHttpJsonStatus;

/* ── C HTTP + JSON API ────────────────────────────────────────────────────── */

/* Returns true iff `content_type` has media type `application/json` or
 * `<type>/<subtype>+json` (case-insensitive, ignoring `; param=...` parameters). */
bool summa_http_media_type_is_json(const char* content_type);

/* Returns true iff `req` carries a JSON `Content-Type` header. */
bool summa_http_request_is_json(const SummaHttpRequest* req);

/* Maps `status` to the appropriate HTTP status code (415 / 400 on QUERY missing
 * Content-Type per RFC 10008 §2, 415 on unsupported media type, 400 on invalid JSON,
 * 500 on out-of-memory). `req` may be nullptr. */
int summa_http_json_status_http_code(SummaHttpJsonStatus status, const SummaHttpRequest* req);

/* Returns a human-readable message describing `status`. */
const char* summa_http_json_status_message(SummaHttpJsonStatus status);

/* Validates `req`'s `Content-Type` header and parses `req->body` / `req->body_len`
 * via `summa_json_parse_opts`. Populates `out->value` on `SUMMA_HTTP_JSON_OK`
 * (caller must free via `summa_json_free(&out->value)`) or `out->error` on failure. */
SummaHttpJsonStatus
summa_http_request_parse_json(const SummaHttpRequest* req, const SummaJsonParseOptions* opts, SummaJsonResult* out);

/* Sets `Content-Type: application/json; charset=utf-8` and serializes `val`
 * into `resp->body` (compact when `pretty == false`, indented when `pretty == true`). */
bool summa_http_response_set_json_pretty(SummaHttpResponse* resp, const SummaJsonValue* val, bool pretty);
bool summa_http_response_set_json(SummaHttpResponse* resp, const SummaJsonValue* val);

/* Sets `resp->status`, `Content-Type: application/json; charset=utf-8`, and a JSON
 * error body `{"error":"<error_msg>","status":<status>}`. */
bool summa_http_response_set_json_error(SummaHttpResponse* resp, int status, const char* error_msg);

#endif /* SUMMA_HTTP_JSON_H */

/* ── Optional Scheme Bridge Declarations ──────────────────────────────────── */
#if defined(SUMMA_HTTP_JSON_SCHEME) || defined(SUMMA_HTTP_JSON_SCHEME_IMPLEMENTATION) || defined(SUMMA_SCHEME_H)
#ifndef SUMMA_HTTP_JSON_SCHEME_H
#define SUMMA_HTTP_JSON_SCHEME_H

#ifndef SUMMA_SCHEME_H
#include <summa/scheme/scheme.h>
#endif

/* Converts a `SummaJsonValue` into a `SummaSchemeValue` (objects -> string-keyed
 * alists, arrays -> lists, exact int64 numbers -> integers, other numbers -> floats,
 * booleans -> #t/#f, null -> 'null). Caller owns `*out` on success. */
bool summa_http_json_to_scheme(const SummaJsonValue* val, SummaSchemeValue* out);

/* Converts a `SummaSchemeValue` into a `SummaJsonValue` (alists with string or symbol
 * keys -> objects, proper lists and vectors -> arrays, integers/reals -> numbers,
 * booleans -> bools, 'null -> null). Caller owns `*out` on success. */
bool summa_http_json_from_scheme(const SummaSchemeValue* val, SummaJsonValue* out, char* err_buf, size_t err_cap);

/* Registers JSON conversion and HTTP JSON request/response procedures into `env`. */
bool summa_http_json_scheme_register(SummaSchemeEnvironment env);

#endif /* SUMMA_HTTP_JSON_SCHEME_H */
#endif

/* ── C Implementation ─────────────────────────────────────────────────────── */
#ifdef SUMMA_HTTP_JSON_IMPLEMENTATION
#ifndef SUMMA_HTTP_JSON_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_JSON_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <string.h>

static bool summa_http_json__is_tchar(unsigned char c) {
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

static bool summa_http_json__eq_ci_n(const char* a, size_t a_len, const char* b, size_t b_len) {
    if (a_len != b_len)
        return false;
    for (size_t i = 0u; i < a_len; ++i) {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i]))
            return false;
    }
    return true;
}

static bool summa_http_json__is_blank(const char* s) {
    if (!s)
        return true;
    while (*s == ' ' || *s == '\t')
        ++s;
    return *s == '\0';
}

static void summa_http_json__set_error(SummaJsonError* err, const char* msg) {
    if (!err)
        return;
    err->offset = 0u;
    err->line   = 0u;
    err->col    = 0u;
    if (!msg) {
        err->message[0] = '\0';
        return;
    }
    size_t len = strlen(msg);
    if (len >= sizeof(err->message))
        len = sizeof(err->message) - 1u;
    if (len > 0u)
        memcpy(err->message, msg, len);
    err->message[len] = '\0';
}

bool summa_http_media_type_is_json(const char* content_type) {
    if (!content_type)
        return false;

    const char* p = content_type;
    while (*p == ' ' || *p == '\t')
        ++p;

    const char* end = p;
    while (*end != '\0' && *end != ';')
        ++end;

    while (end > p && (end[-1] == ' ' || end[-1] == '\t'))
        --end;

    size_t len = (size_t)(end - p);
    if (len == 0u)
        return false;

    const char* slash = memchr(p, '/', len);
    if (!slash || slash == p)
        return false;

    const char* type     = p;
    size_t      type_len = (size_t)(slash - p);
    const char* sub      = slash + 1;
    size_t      sub_len  = (size_t)(end - sub);
    if (sub_len == 0u)
        return false;

    for (size_t i = 0u; i < type_len; ++i) {
        if (!summa_http_json__is_tchar((unsigned char)type[i]))
            return false;
    }
    for (size_t i = 0u; i < sub_len; ++i) {
        if (!summa_http_json__is_tchar((unsigned char)sub[i]))
            return false;
    }

    if (summa_http_json__eq_ci_n(type, type_len, "application", 11u) &&
        summa_http_json__eq_ci_n(sub, sub_len, "json", 4u)) {
        return true;
    }

    /* RFC 6839 structured syntax suffix: <type>/<subtype>+json */
    if (sub_len > 5u && summa_http_json__eq_ci_n(sub + (sub_len - 5u), 5u, "+json", 5u)) {
        return true;
    }

    return false;
}

bool summa_http_request_is_json(const SummaHttpRequest* req) {
    if (!req)
        return false;
    const char* ct = summa_http_request_header(req, "content-type");
    return summa_http_media_type_is_json(ct);
}

int summa_http_json_status_http_code(SummaHttpJsonStatus status, const SummaHttpRequest* req) {
    switch (status) {
    case SUMMA_HTTP_JSON_OK:
        return 200;
    case SUMMA_HTTP_JSON_ERR_MISSING_CONTENT_TYPE:
        if (req &&
            (req->method_kind == SUMMA_HTTP_METHOD_QUERY || (req->method && strcmp(req->method, "QUERY") == 0))) {
            return 400;
        }
        return 415;
    case SUMMA_HTTP_JSON_ERR_UNSUPPORTED_MEDIA_TYPE:
        return 415;
    case SUMMA_HTTP_JSON_ERR_INVALID_JSON:
        return 400;
    case SUMMA_HTTP_JSON_ERR_MEM:
        return 500;
    }
    return 500;
}

const char* summa_http_json_status_message(SummaHttpJsonStatus status) {
    switch (status) {
    case SUMMA_HTTP_JSON_OK:
        return "ok";
    case SUMMA_HTTP_JSON_ERR_MISSING_CONTENT_TYPE:
        return "missing Content-Type header";
    case SUMMA_HTTP_JSON_ERR_UNSUPPORTED_MEDIA_TYPE:
        return "unsupported media type; expected application/json";
    case SUMMA_HTTP_JSON_ERR_INVALID_JSON:
        return "invalid JSON payload";
    case SUMMA_HTTP_JSON_ERR_MEM:
        return "out of memory";
    }
    return "unknown JSON error";
}

SummaHttpJsonStatus
summa_http_request_parse_json(const SummaHttpRequest* req, const SummaJsonParseOptions* opts, SummaJsonResult* out) {
    if (out) {
        *out = (SummaJsonResult){
            .ok    = false,
            .value = summa_json_null(),
            .error = {.offset = 0u, .line = 0u, .col = 0u, .message = {}},
        };
    }
    if (!req || !out) {
        if (out)
            summa_http_json__set_error(&out->error, "null HTTP request");
        return SUMMA_HTTP_JSON_ERR_INVALID_JSON;
    }

    const char* ct = summa_http_request_header(req, "content-type");
    if (summa_http_json__is_blank(ct)) {
        summa_http_json__set_error(&out->error,
                                   summa_http_json_status_message(SUMMA_HTTP_JSON_ERR_MISSING_CONTENT_TYPE));
        return SUMMA_HTTP_JSON_ERR_MISSING_CONTENT_TYPE;
    }
    if (!summa_http_media_type_is_json(ct)) {
        summa_http_json__set_error(&out->error,
                                   summa_http_json_status_message(SUMMA_HTTP_JSON_ERR_UNSUPPORTED_MEDIA_TYPE));
        return SUMMA_HTTP_JSON_ERR_UNSUPPORTED_MEDIA_TYPE;
    }

    const char*     body   = (req->body || req->body_len > 0u) ? req->body : "";
    SummaJsonResult parsed = summa_json_parse_opts(body, req->body_len, opts);
    *out                   = parsed;
    if (parsed.ok)
        return SUMMA_HTTP_JSON_OK;
    if (strcmp(parsed.error.message, "out of memory") == 0)
        return SUMMA_HTTP_JSON_ERR_MEM;
    return SUMMA_HTTP_JSON_ERR_INVALID_JSON;
}

bool summa_http_response_set_json_pretty(SummaHttpResponse* resp, const SummaJsonValue* val, bool pretty) {
    if (!resp || !val)
        return false;
    SummaJsonStringResult sr = summa_json_stringify(val, pretty);
    if (!sr.ok) {
        summa_json_free_string(&sr);
        return false;
    }
    bool ok = summa_http_response_set_header(resp, "Content-Type", SUMMA_HTTP_JSON_CONTENT_TYPE) &&
              summa_http_response_set_body(resp, sr.data ? sr.data : "", sr.len);
    summa_json_free_string(&sr);
    return ok;
}

bool summa_http_response_set_json(SummaHttpResponse* resp, const SummaJsonValue* val) {
    return summa_http_response_set_json_pretty(resp, val, false);
}

bool summa_http_response_set_json_error(SummaHttpResponse* resp, int status, const char* error_msg) {
    if (!resp)
        return false;
    int         code = (status >= 100 && status <= 599) ? status : 500;
    const char* msg  = (error_msg && *error_msg) ? error_msg : summa_http_status_reason(code);

    SummaJsonValue obj     = summa_json_object();
    SummaJsonValue err_str = summa_json_string(msg);
    if (err_str.type != SUMMA_JSON_STRING) {
        summa_json_free(&obj);
        return false;
    }
    if (!summa_json_object_set(&obj, "error", err_str)) {
        summa_json_free(&err_str);
        summa_json_free(&obj);
        return false;
    }
    if (!summa_json_object_set(&obj, "status", summa_json_number((double)code))) {
        summa_json_free(&obj);
        return false;
    }

    bool ok = summa_http_response_set_json(resp, &obj);
    summa_json_free(&obj);
    if (ok)
        resp->status = code;
    return ok;
}

#endif /* SUMMA_HTTP_JSON_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_JSON_IMPLEMENTATION */

/* ── Optional Scheme Implementation ───────────────────────────────────────── */
#ifdef SUMMA_HTTP_JSON_SCHEME_IMPLEMENTATION
#ifndef SUMMA_HTTP_JSON_SCHEME_IMPLEMENTATION_ONCE
#define SUMMA_HTTP_JSON_SCHEME_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define SUMMA_HTTP_JSON_SCM_MAX_DEPTH 512u

static _Thread_local char SUMMA_HTTP_JSON_SCM_ERR[512];

static void summa_http_json_scm__set_err(char* buf, size_t cap, const char* msg) {
    if (!buf || cap == 0u)
        return;
    snprintf(buf, cap, "%s", msg ? msg : "JSON conversion error");
}

static bool summa_http_json_scm__eq_ci(const char* a, const char* b) {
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

static bool summa_http_json_scm__to_scheme_depth(const SummaJsonValue* val, SummaSchemeValue* out, size_t depth) {
    if (!val || !out || depth > SUMMA_HTTP_JSON_SCM_MAX_DEPTH)
        return false;

    switch (val->type) {
    case SUMMA_JSON_NULL:
        *out = summa_make_scheme_symbol("null");
        return true;

    case SUMMA_JSON_BOOL:
        *out = summa_make_scheme_boolean(val->as.boolean);
        return true;

    case SUMMA_JSON_NUMBER: {
        double d = val->as.number;
        /* Exact int64 check without UB on 2^63 boundary; preserve -0.0 as double. */
        if (isfinite(d) && trunc(d) == d && !(d == 0.0 && signbit(d)) && d >= -9223372036854775808.0 &&
            d < 9223372036854775808.0) {
            int64_t iv = (int64_t)d;
            if ((double)iv == d) {
                *out = summa_make_scheme_integer(iv);
                return true;
            }
        }
        *out = summa_make_scheme_floating(d);
        return true;
    }

    case SUMMA_JSON_STRING: {
        SummaString s = summa_scheme_string_make_n(val->as.string.data ? val->as.string.data : "", val->as.string.len);
        if (!s)
            return false;
        *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = s}};
        return true;
    }

    case SUMMA_JSON_ARRAY: {
        SummaSchemeValue list = summa_make_scheme_null();
        for (size_t i = val->as.array.len; i > 0u; --i) {
            SummaSchemeValue elem = summa_make_scheme_null();
            if (!summa_http_json_scm__to_scheme_depth(&val->as.array.items[i - 1u], &elem, depth + 1u)) {
                summa_scheme_value_free(&list);
                return false;
            }
            list = summa_scheme_pair_make(elem, list);
        }
        *out = list;
        return true;
    }

    case SUMMA_JSON_OBJECT: {
        SummaSchemeValue alist = summa_make_scheme_null();
        for (size_t i = val->as.object.len; i > 0u; --i) {
            const SummaJsonMember* m    = &val->as.object.entries[i - 1u];
            SummaString            kstr = summa_scheme_string_make_n(m->key ? m->key : "", m->key_len);
            if (!kstr) {
                summa_scheme_value_free(&alist);
                return false;
            }
            SummaSchemeValue vval = summa_make_scheme_null();
            if (!summa_http_json_scm__to_scheme_depth(&m->value, &vval, depth + 1u)) {
                summa_scheme_string_release(kstr);
                summa_scheme_value_free(&alist);
                return false;
            }
            SummaSchemeValue kval  = {.type = SummaSchemeStringType, .value.string = {.value = kstr}};
            SummaSchemeValue entry = summa_scheme_pair_make(kval, vval);
            alist                  = summa_scheme_pair_make(entry, alist);
        }
        *out = alist;
        return true;
    }
    }
    return false;
}

bool summa_http_json_to_scheme(const SummaJsonValue* val, SummaSchemeValue* out) {
    return summa_http_json_scm__to_scheme_depth(val, out, 0u);
}

static bool summa_http_json_scm__is_alist(const SummaSchemeValue* val) {
    if (!val || val->type != SummaSchemePairType || !val->value.pair)
        return false;

    SummaSchemeValue cur = *val;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* elem = &cur.value.pair->car;
        if (elem->type != SummaSchemePairType || !elem->value.pair)
            return false;
        const SummaSchemeValue* k = &elem->value.pair->car;
        if (k->type == SummaSchemeStringType && k->value.string.value) {
            /* valid string key */
        } else if (k->type == SummaSchemeSymbolType && k->value.symbol.value) {
            /* Treat '(null ...) with proper-list cdr as an array element, not object key "null". */
            if (strcmp(k->value.symbol.value->value, "null") == 0 &&
                summa_scheme_is_proper_list(&elem->value.pair->cdr, nullptr)) {
                return false;
            }
        } else {
            return false;
        }
        cur = cur.value.pair->cdr;
    }
    return cur.type == SummaSchemeNullType;
}

static bool summa_http_json_scm__from_scheme_depth(
    const SummaSchemeValue* val, SummaJsonValue* out, char* err_buf, size_t err_cap, size_t depth) {
    if (!val || !out) {
        summa_http_json_scm__set_err(err_buf, err_cap, "null argument");
        return false;
    }
    if (depth > SUMMA_HTTP_JSON_SCM_MAX_DEPTH) {
        summa_http_json_scm__set_err(err_buf, err_cap, "maximum JSON encoding depth exceeded");
        return false;
    }

    switch (val->type) {
    case SummaSchemeNullType:
        *out = summa_json_array();
        return true;

    case SummaSchemeBooleanType:
        *out = summa_json_bool(val->value.boolean.value);
        return true;

    case SummaSchemeIntegerType:
        *out = summa_json_number((double)val->value.integer.value);
        return true;

    case SummaSchemeFloatingType:
        if (!isfinite(val->value.floating.value)) {
            summa_http_json_scm__set_err(err_buf, err_cap, "cannot encode non-finite number as JSON");
            return false;
        }
        *out = summa_json_number(val->value.floating.value);
        return true;

    case SummaSchemeBigIntType:
    case SummaSchemeRationalType: {
        double d = 0.0;
        if (!summa_scheme_number_to_double(val, &d) || !isfinite(d)) {
            summa_http_json_scm__set_err(err_buf, err_cap, "cannot encode number as finite JSON number");
            return false;
        }
        *out = summa_json_number(d);
        return true;
    }

    case SummaSchemeStringType: {
        SummaString    s    = val->value.string.value;
        SummaJsonValue jstr = summa_json_string_n((s && s->value) ? s->value : "", s ? s->length : 0u);
        if (jstr.type != SUMMA_JSON_STRING) {
            summa_http_json_scm__set_err(err_buf, err_cap, "out of memory");
            return false;
        }
        *out = jstr;
        return true;
    }

    case SummaSchemeSymbolType:
        if (val->value.symbol.value && strcmp(val->value.symbol.value->value, "null") == 0) {
            *out = summa_json_null();
            return true;
        }
        summa_http_json_scm__set_err(err_buf, err_cap, "unsupported symbol in JSON value (only 'null is allowed)");
        return false;

    case SummaSchemeVectorType: {
        SummaList      vec = val->value.vector.value;
        SummaJsonValue arr = summa_json_array();
        size_t         len = vec ? vec->length : 0u;
        for (size_t i = 0u; i < len; ++i) {
            SummaJsonValue item = summa_json_null();
            if (!summa_http_json_scm__from_scheme_depth(&vec->value[i], &item, err_buf, err_cap, depth + 1u)) {
                summa_json_free(&arr);
                return false;
            }
            if (!summa_json_array_push(&arr, item)) {
                summa_json_free(&item);
                summa_json_free(&arr);
                summa_http_json_scm__set_err(err_buf, err_cap, "out of memory");
                return false;
            }
        }
        *out = arr;
        return true;
    }

    case SummaSchemePairType: {
        if (!summa_scheme_is_proper_list(val, nullptr)) {
            summa_http_json_scm__set_err(err_buf, err_cap, "cannot encode improper or circular list as JSON");
            return false;
        }
        if (summa_http_json_scm__is_alist(val)) {
            SummaJsonValue   obj = summa_json_object();
            SummaSchemeValue cur = *val;
            while (cur.type == SummaSchemePairType && cur.value.pair) {
                const SummaSchemeValue* entry = &cur.value.pair->car;
                const SummaSchemeValue* k     = &entry->value.pair->car;
                const SummaSchemeValue* v     = &entry->value.pair->cdr;
                const char*             kdata = "";
                size_t                  klen  = 0u;
                if (k->type == SummaSchemeStringType && k->value.string.value) {
                    kdata = k->value.string.value->value ? k->value.string.value->value : "";
                    klen  = k->value.string.value->length;
                } else if (k->type == SummaSchemeSymbolType && k->value.symbol.value) {
                    kdata = k->value.symbol.value->value;
                    klen  = k->value.symbol.value->length;
                }
                SummaJsonValue jv = summa_json_null();
                if (!summa_http_json_scm__from_scheme_depth(v, &jv, err_buf, err_cap, depth + 1u)) {
                    summa_json_free(&obj);
                    return false;
                }
                if (!summa_json_object_set_n(&obj, kdata, klen, jv)) {
                    summa_json_free(&jv);
                    summa_json_free(&obj);
                    summa_http_json_scm__set_err(err_buf, err_cap, "out of memory");
                    return false;
                }
                cur = cur.value.pair->cdr;
            }
            *out = obj;
            return true;
        }

        SummaJsonValue   arr = summa_json_array();
        SummaSchemeValue cur = *val;
        while (cur.type == SummaSchemePairType && cur.value.pair) {
            SummaJsonValue item = summa_json_null();
            if (!summa_http_json_scm__from_scheme_depth(&cur.value.pair->car, &item, err_buf, err_cap, depth + 1u)) {
                summa_json_free(&arr);
                return false;
            }
            if (!summa_json_array_push(&arr, item)) {
                summa_json_free(&item);
                summa_json_free(&arr);
                summa_http_json_scm__set_err(err_buf, err_cap, "out of memory");
                return false;
            }
            cur = cur.value.pair->cdr;
        }
        *out = arr;
        return true;
    }

    default:
        summa_http_json_scm__set_err(err_buf, err_cap, "unsupported Scheme value for JSON encoding");
        return false;
    }
}

bool summa_http_json_from_scheme(const SummaSchemeValue* val, SummaJsonValue* out, char* err_buf, size_t err_cap) {
    return summa_http_json_scm__from_scheme_depth(val, out, err_buf, err_cap, 0u);
}

/* ── Scheme Request Extraction Helpers ────────────────────────────────────── */

static bool summa_http_json_scm__key_matches(const SummaSchemeValue* k, const char* target) {
    if (!k)
        return false;
    if (k->type == SummaSchemeSymbolType && k->value.symbol.value)
        return summa_http_json_scm__eq_ci(k->value.symbol.value->value, target);
    if (k->type == SummaSchemeStringType && k->value.string.value && k->value.string.value->value)
        return summa_http_json_scm__eq_ci(k->value.string.value->value, target);
    return false;
}

static const SummaSchemeValue* summa_http_json_scm__entry_val(const SummaSchemeValue* entry,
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

static bool summa_http_json_scm__req_extract(const SummaSchemeValue* req,
                                             const char**            out_method,
                                             const char**            out_ct,
                                             const char**            out_body,
                                             size_t*                 out_body_len) {
    *out_method   = "";
    *out_ct       = nullptr;
    *out_body     = "";
    *out_body_len = 0u;

    if (!req)
        return false;
    if (req->type == SummaSchemeNullType)
        return true;
    if (req->type != SummaSchemePairType || !req->value.pair)
        return false;

    SummaSchemeValue cur = *req;
    while (cur.type == SummaSchemePairType && cur.value.pair) {
        const SummaSchemeValue* entry = &cur.value.pair->car;
        if (entry->type == SummaSchemePairType && entry->value.pair) {
            const SummaSchemeValue* key = &entry->value.pair->car;
            SummaSchemeValue        tmp = {0};
            const SummaSchemeValue* v   = summa_http_json_scm__entry_val(entry, &tmp);
            if (v && summa_http_json_scm__key_matches(key, "method")) {
                if (v->type == SummaSchemeStringType && v->value.string.value && v->value.string.value->value)
                    *out_method = v->value.string.value->value;
            } else if (v && summa_http_json_scm__key_matches(key, "body")) {
                if (v->type == SummaSchemeStringType && v->value.string.value) {
                    *out_body     = v->value.string.value->value ? v->value.string.value->value : "";
                    *out_body_len = v->value.string.value->length;
                } else if (v->type == SummaSchemeBytevectorType && v->value.bytevector.value) {
                    *out_body     = (const char*)v->value.bytevector.value->data;
                    *out_body_len = v->value.bytevector.value->length;
                }
            } else if (summa_http_json_scm__key_matches(key, "headers")) {
                SummaSchemeValue hc = entry->value.pair->cdr;
                if (hc.type == SummaSchemePairType && hc.value.pair &&
                    hc.value.pair->cdr.type == SummaSchemeNullType &&
                    (hc.value.pair->car.type == SummaSchemeNullType ||
                     (hc.value.pair->car.type == SummaSchemePairType && hc.value.pair->car.value.pair &&
                      hc.value.pair->car.value.pair->car.type == SummaSchemePairType))) {
                    hc = hc.value.pair->car;
                }
                while (hc.type == SummaSchemePairType && hc.value.pair) {
                    const SummaSchemeValue* he = &hc.value.pair->car;
                    if (he->type == SummaSchemePairType && he->value.pair &&
                        summa_http_json_scm__key_matches(&he->value.pair->car, "content-type")) {
                        SummaSchemeValue        hvs = {0};
                        const SummaSchemeValue* hv  = summa_http_json_scm__entry_val(he, &hvs);
                        if (hv && hv->type == SummaSchemeStringType && hv->value.string.value &&
                            hv->value.string.value->value) {
                            *out_ct = hv->value.string.value->value;
                            break;
                        }
                    }
                    hc = hc.value.pair->cdr;
                }
            }
        }
        cur = cur.value.pair->cdr;
    }
    return true;
}

static bool summa_http_json_scm__parse_req(
    const SummaSchemeValue* req, SummaSchemeValue* out_data, int* out_status, char* err_buf, size_t err_cap) {
    const char* method   = "";
    const char* ct       = nullptr;
    const char* body     = "";
    size_t      body_len = 0u;
    if (!summa_http_json_scm__req_extract(req, &method, &ct, &body, &body_len)) {
        *out_status = 400;
        snprintf(err_buf, err_cap, "invalid HTTP request alist");
        return false;
    }

    /* Check Content-Type presence and media type */
    bool ct_blank = true;
    if (ct) {
        const char* p = ct;
        while (*p == ' ' || *p == '\t')
            ++p;
        ct_blank = (*p == '\0');
    }
    if (ct_blank) {
        *out_status = (strcmp(method, "QUERY") == 0) ? 400 : 415;
        snprintf(err_buf, err_cap, "%s", summa_http_json_status_message(SUMMA_HTTP_JSON_ERR_MISSING_CONTENT_TYPE));
        return false;
    }
    if (!summa_http_media_type_is_json(ct)) {
        *out_status = 415;
        snprintf(err_buf, err_cap, "%s", summa_http_json_status_message(SUMMA_HTTP_JSON_ERR_UNSUPPORTED_MEDIA_TYPE));
        return false;
    }

    SummaJsonResult parsed = summa_json_parse_opts(body ? body : "", body_len, nullptr);
    if (!parsed.ok) {
        *out_status = (strcmp(parsed.error.message, "out of memory") == 0) ? 500 : 400;
        snprintf(err_buf,
                 err_cap,
                 "invalid JSON at line %zu, col %zu: %s",
                 parsed.error.line,
                 parsed.error.col,
                 parsed.error.message);
        return false;
    }

    bool ok = summa_http_json_to_scheme(&parsed.value, out_data);
    summa_json_free(&parsed.value);
    if (!ok) {
        *out_status = 500;
        snprintf(err_buf, err_cap, "failed converting parsed JSON to Scheme value");
        return false;
    }
    *out_status = 200;
    return true;
}

/* ── Native Scheme Procedures ─────────────────────────────────────────────── */

static SummaSchemeError summa_http_json_native_string_to_json([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              [[maybe_unused]] void*                        userdata,
                                                              SummaSchemeValue*                             out) {
    if (!args || args->length != 1u || args->value[0].type != SummaSchemeStringType ||
        !args->value[0].value.string.value) {
        return summa_make_error("string->json - expects 1 string argument");
    }
    SummaString     s      = args->value[0].value.string.value;
    SummaJsonResult parsed = summa_json_parse_opts(s->value ? s->value : "", s->length, nullptr);
    if (!parsed.ok) {
        snprintf(SUMMA_HTTP_JSON_SCM_ERR,
                 sizeof(SUMMA_HTTP_JSON_SCM_ERR),
                 "string->json - line %zu, col %zu: %s",
                 parsed.error.line,
                 parsed.error.col,
                 parsed.error.message);
        return summa_make_error(SUMMA_HTTP_JSON_SCM_ERR);
    }
    SummaSchemeValue val = summa_make_scheme_null();
    bool             ok  = summa_http_json_to_scheme(&parsed.value, &val);
    summa_json_free(&parsed.value);
    if (!ok)
        return summa_make_error("string->json - failed converting JSON to Scheme value");
    *out = val;
    return summa_success();
}

static SummaSchemeError summa_http_json_native_json_to_string([[maybe_unused]] const SummaSchemeEnvironment env,
                                                              const SummaList                               args,
                                                              [[maybe_unused]] void*                        userdata,
                                                              SummaSchemeValue*                             out) {
    if (!args || (args->length != 1u && args->length != 2u))
        return summa_make_error("json->string - expects 1 or 2 arguments (val [pretty?])");

    bool pretty = (args->length == 2u) ? summa_scheme_truthy(&args->value[1]) : false;

    SummaJsonValue jval     = summa_json_null();
    char           err[256] = {0};
    if (!summa_http_json_from_scheme(&args->value[0], &jval, err, sizeof(err))) {
        snprintf(SUMMA_HTTP_JSON_SCM_ERR, sizeof(SUMMA_HTTP_JSON_SCM_ERR), "json->string - %s", err);
        return summa_make_error(SUMMA_HTTP_JSON_SCM_ERR);
    }

    SummaJsonStringResult sr = summa_json_stringify(&jval, pretty);
    summa_json_free(&jval);
    if (!sr.ok) {
        summa_json_free_string(&sr);
        return summa_make_error("json->string - failed serializing JSON value");
    }

    SummaString s = summa_scheme_string_make_n(sr.data ? sr.data : "", sr.len);
    summa_json_free_string(&sr);
    if (!s)
        return summa_make_error("json->string - out of memory");
    *out = (SummaSchemeValue){.type = SummaSchemeStringType, .value.string = {.value = s}};
    return summa_success();
}

static SummaSchemeError summa_http_json_native_media_type_is_json([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                  const SummaList                               args,
                                                                  [[maybe_unused]] void* userdata,
                                                                  SummaSchemeValue*      out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-media-type-json? - expects 1 argument");
    if (args->value[0].type != SummaSchemeStringType || !args->value[0].value.string.value ||
        !args->value[0].value.string.value->value) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    *out = summa_make_scheme_boolean(summa_http_media_type_is_json(args->value[0].value.string.value->value));
    return summa_success();
}

static SummaSchemeError summa_http_json_native_request_is_json([[maybe_unused]] const SummaSchemeEnvironment env,
                                                               const SummaList                               args,
                                                               [[maybe_unused]] void*                        userdata,
                                                               SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-request-json? - expects 1 request argument");
    const char* method   = "";
    const char* ct       = nullptr;
    const char* body     = "";
    size_t      body_len = 0u;
    if (!summa_http_json_scm__req_extract(&args->value[0], &method, &ct, &body, &body_len)) {
        *out = summa_make_scheme_boolean(false);
        return summa_success();
    }
    *out = summa_make_scheme_boolean(summa_http_media_type_is_json(ct));
    return summa_success();
}

static SummaSchemeError summa_http_json_native_request_json([[maybe_unused]] const SummaSchemeEnvironment env,
                                                            const SummaList                               args,
                                                            [[maybe_unused]] void*                        userdata,
                                                            SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-request-json - expects 1 request argument");
    if (args->value[0].type != SummaSchemePairType && args->value[0].type != SummaSchemeNullType)
        return summa_make_error("http-request-json - expects request alist");

    SummaSchemeValue data     = summa_make_scheme_null();
    int              status   = 0;
    char             err[384] = {0};
    if (!summa_http_json_scm__parse_req(&args->value[0], &data, &status, err, sizeof(err))) {
        snprintf(
            SUMMA_HTTP_JSON_SCM_ERR, sizeof(SUMMA_HTTP_JSON_SCM_ERR), "http-request-json - HTTP %d: %s", status, err);
        return summa_make_error(SUMMA_HTTP_JSON_SCM_ERR);
    }
    *out = data;
    return summa_success();
}

static SummaSchemeError summa_http_json_native_request_try_json([[maybe_unused]] const SummaSchemeEnvironment env,
                                                                const SummaList                               args,
                                                                [[maybe_unused]] void*                        userdata,
                                                                SummaSchemeValue*                             out) {
    if (!args || args->length != 1u)
        return summa_make_error("http-request-try-json - expects 1 request argument");
    if (args->value[0].type != SummaSchemePairType && args->value[0].type != SummaSchemeNullType)
        return summa_make_error("http-request-try-json - expects request alist");

    SummaSchemeValue data     = summa_make_scheme_null();
    int              status   = 0;
    char             err[384] = {0};
    if (!summa_http_json_scm__parse_req(&args->value[0], &data, &status, err, sizeof(err))) {
        SummaSchemeValue err_tail =
            summa_scheme_pair_make(summa_make_scheme_integer((int64_t)status), summa_make_scheme_string(err));
        *out = summa_scheme_pair_make(summa_make_scheme_boolean(false), err_tail);
        return summa_success();
    }
    *out = summa_scheme_pair_make(summa_make_scheme_boolean(true), data);
    return summa_success();
}

static const char* const SUMMA_HTTP_JSON_SCHEME_PRELUDES[] = {
    "(define (summa-http-json-has-ct? hdrs)\n"
    "  (let loop ((hs hdrs))\n"
    "    (cond\n"
    "      ((not (pair? hs)) #f)\n"
    "      ((and (pair? (car hs))\n"
    "            (string? (caar hs))\n"
    "            (string-ci=? (caar hs) \"content-type\"))\n"
    "       #t)\n"
    "      ((and (pair? (car hs))\n"
    "            (symbol? (caar hs))\n"
    "            (string-ci=? (symbol->string (caar hs)) \"content-type\"))\n"
    "       #t)\n"
    "      (else (loop (cdr hs))))))\n"
    "\n"
    "(define (http-response-json data . rest)\n"
    "  (when (and (pair? rest) (pair? (cdr rest)) (pair? (cddr rest)))\n"
    "    (error \"http-response-json - expects 1 to 3 arguments\"))\n"
    "  (let* ((status (if (pair? rest) (car rest) 200))\n"
    "         (extra (if (and (pair? rest) (pair? (cdr rest))) (cadr rest) '())))\n"
    "    (unless (and (integer? status) (>= status 100) (<= status 599))\n"
    "      (error \"http-response-json - status must be an integer between 100 and 599\"))\n"
    "    (unless (or (null? extra) (pair? extra))\n"
    "      (error \"http-response-json - headers must be a list\"))\n"
    "    (let ((body (json->string data))\n"
    "          (headers (if (summa-http-json-has-ct? extra)\n"
    "                       extra\n"
    "                       (cons (cons \"Content-Type\" \"application/json; charset=utf-8\")\n"
    "                             extra))))\n"
    "      (list (cons 'status status)\n"
    "            (cons 'headers headers)\n"
    "            (cons 'body body)))))\n",
};

bool summa_http_json_scheme_register(SummaSchemeEnvironment env) {
    if (!env)
        return false;

    static const struct {
        const char*         name;
        SummaSchemeNativeFn fn;
    } NATIVES[] = {
        {"string->json", summa_http_json_native_string_to_json},
        {"json->string", summa_http_json_native_json_to_string},
        {"http-media-type-json?", summa_http_json_native_media_type_is_json},
        {"http-request-json?", summa_http_json_native_request_is_json},
        {"http-request-json", summa_http_json_native_request_json},
        {"http-request-try-json", summa_http_json_native_request_try_json},
    };
    for (size_t i = 0u; i < sizeof(NATIVES) / sizeof(NATIVES[0]); ++i) {
        SummaSchemeError err = summa_scheme_environment_define_native(env, NATIVES[i].name, NATIVES[i].fn, nullptr);
        if (err.had)
            return false;
    }

    for (size_t i = 0u; i < sizeof(SUMMA_HTTP_JSON_SCHEME_PRELUDES) / sizeof(SUMMA_HTTP_JSON_SCHEME_PRELUDES[0]);
         ++i) {
        SummaSchemeValue res = summa_make_scheme_unspecified();
        SummaSchemeError err = summa_scheme_eval_cstr(env, SUMMA_HTTP_JSON_SCHEME_PRELUDES[i], &res);
        summa_scheme_value_free(&res);
        if (err.had)
            return false;
    }
    return true;
}

#endif /* SUMMA_HTTP_JSON_SCHEME_IMPLEMENTATION_ONCE */
#endif /* SUMMA_HTTP_JSON_SCHEME_IMPLEMENTATION */
