#ifndef SUMMA_SEMVER_H
#define SUMMA_SEMVER_H

/*
 * summa/semver/semver.h — Strict SemVer 2.0.0 parser, §11 precedence
 * comparator, formatter, bump helpers, sort, and npm-style range evaluator.
 *
 * Zero external dependencies. C23.
 * Define SUMMA_SEMVER_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_SEMVER_OK = 0,
    SUMMA_SEMVER_ERR_INVALID_ARG,
    SUMMA_SEMVER_ERR_OOM,
    SUMMA_SEMVER_ERR_SYNTAX,
    SUMMA_SEMVER_ERR_OVERFLOW,
} SummaSemverError;

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
} SummaSemverBuffer;

typedef struct {
    char*    text;
    size_t   len;
    bool     is_numeric;
    uint64_t num;
} SummaSemverIdent;

typedef struct {
    uint64_t          major;
    uint64_t          minor;
    uint64_t          patch;
    SummaSemverIdent* prerelease;
    size_t            prerelease_count;
    char**            build;
    size_t*           build_lens;
    size_t            build_count;
} SummaSemver;

typedef struct SummaSemverRange SummaSemverRange;

/* ── API ──────────────────────────────────────────────────────────────────── */

const char* summa_semver_error_str(SummaSemverError err);

void summa_semver_buffer_free(SummaSemverBuffer* buf);
void summa_semver_free(SummaSemver* v);

SummaSemverError summa_semver_clone(const SummaSemver* src, SummaSemver* dst);

SummaSemverError summa_semver_parse(const char* s, size_t len, SummaSemver* out);
SummaSemverError summa_semver_parse_cstr(const char* s, SummaSemver* out);
SummaSemverError summa_semver_parse_lenient(const char* s, size_t len, SummaSemver* out);

int  summa_semver_compare(const SummaSemver* a, const SummaSemver* b);
bool summa_semver_equal_with_build(const SummaSemver* a, const SummaSemver* b);

SummaSemverError summa_semver_format(const SummaSemver* v, SummaSemverBuffer* out);

SummaSemverError summa_semver_bump_major(const SummaSemver* v, SummaSemver* out);
SummaSemverError summa_semver_bump_minor(const SummaSemver* v, SummaSemver* out);
SummaSemverError summa_semver_bump_patch(const SummaSemver* v, SummaSemver* out);

void summa_semver_sort(SummaSemver* arr, size_t count);

SummaSemverError summa_semver_range_parse(const char* src, size_t len, SummaSemverRange** out);
void             summa_semver_range_free(SummaSemverRange* r);

bool   summa_semver_range_satisfies(const SummaSemverRange* r, const SummaSemver* v);
bool   summa_semver_range_satisfies_ex(const SummaSemverRange* r, const SummaSemver* v, bool include_prerelease);
bool   summa_semver_satisfies_cstr(const char* version, const char* range);
size_t summa_semver_max_satisfying(const SummaSemver*      versions,
                                   size_t                  count,
                                   const SummaSemverRange* r,
                                   bool                    include_prerelease);

#endif /* SUMMA_SEMVER_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_SEMVER_IMPLEMENTATION
#ifndef SUMMA_SEMVER_IMPLEMENTATION_ONCE
#define SUMMA_SEMVER_IMPLEMENTATION_ONCE

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Helpers ──────────────────────────────────────────────────────────────── */

const char* summa_semver_error_str(SummaSemverError err) {
    switch (err) {
    case SUMMA_SEMVER_OK:
        return "ok";
    case SUMMA_SEMVER_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_SEMVER_ERR_OOM:
        return "out of memory";
    case SUMMA_SEMVER_ERR_SYNTAX:
        return "invalid semver syntax";
    case SUMMA_SEMVER_ERR_OVERFLOW:
        return "integer overflow";
    }
    return "unknown error";
}

static char* summa_semver__dup_n(const char* s, size_t n) {
    char* p = (char*)malloc(n + 1u);
    if (!p) {
        return nullptr;
    }
    if (n > 0u) {
        memcpy(p, s, n);
    }
    p[n] = '\0';
    return p;
}

static bool summa_semver__buf_reserve(SummaSemverBuffer* b, size_t extra) {
    if (extra > SIZE_MAX - b->len - 1u) {
        return false;
    }
    size_t need = b->len + extra + 1u;
    if (need <= b->cap) {
        return true;
    }
    size_t ncap = b->cap ? b->cap : 64u;
    while (ncap < need) {
        if (ncap > SIZE_MAX / 2u) {
            ncap = need;
            break;
        }
        ncap *= 2u;
    }
    char* p = (char*)realloc(b->data, ncap);
    if (!p) {
        return false;
    }
    b->data = p;
    b->cap  = ncap;
    return true;
}

static bool summa_semver__buf_append(SummaSemverBuffer* b, const char* s, size_t n) {
    if (!summa_semver__buf_reserve(b, n)) {
        return false;
    }
    if (n > 0u) {
        memcpy(b->data + b->len, s, n);
        b->len += n;
    }
    b->data[b->len] = '\0';
    return true;
}

static bool summa_semver__buf_append_ch(SummaSemverBuffer* b, char c) {
    return summa_semver__buf_append(b, &c, 1u);
}

void summa_semver_buffer_free(SummaSemverBuffer* buf) {
    if (!buf) {
        return;
    }
    free(buf->data);
    buf->data = nullptr;
    buf->len  = 0u;
    buf->cap  = 0u;
}

void summa_semver_free(SummaSemver* v) {
    if (!v) {
        return;
    }
    for (size_t i = 0u; i < v->prerelease_count; ++i) {
        free(v->prerelease[i].text);
    }
    free(v->prerelease);
    for (size_t i = 0u; i < v->build_count; ++i) {
        free(v->build[i]);
    }
    free(v->build);
    free(v->build_lens);
    *v = (SummaSemver){0};
}

static bool summa_semver__is_digit(char c) {
    return c >= '0' && c <= '9';
}

static bool summa_semver__is_ident_char(char c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-';
}

static bool summa_semver__is_ws(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}

static SummaSemverError summa_semver__parse_u64(const char* s, size_t len, uint64_t* out) {
    if (len == 0u) {
        return SUMMA_SEMVER_ERR_SYNTAX;
    }
    if (len > 1u && s[0] == '0') {
        return SUMMA_SEMVER_ERR_SYNTAX; /* Leading zero forbidden by SemVer 2.0.0. */
    }
    uint64_t acc = 0u;
    for (size_t i = 0u; i < len; ++i) {
        if (!summa_semver__is_digit(s[i])) {
            return SUMMA_SEMVER_ERR_SYNTAX;
        }
        uint64_t d = (uint64_t)(s[i] - '0');
        if (acc > (UINT64_MAX - d) / 10u) {
            return SUMMA_SEMVER_ERR_OVERFLOW;
        }
        acc = acc * 10u + d;
    }
    *out = acc;
    return SUMMA_SEMVER_OK;
}

static SummaSemverError
summa_semver__parse_prerelease(const char* s, size_t len, SummaSemverIdent** out_arr, size_t* out_count) {
    if (len == 0u) {
        return SUMMA_SEMVER_ERR_SYNTAX;
    }
    size_t            count = 0u;
    size_t            cap   = 0u;
    SummaSemverIdent* arr   = nullptr;
    size_t            start = 0u;
    for (size_t i = 0u; i <= len; ++i) {
        if (i == len || s[i] == '.') {
            size_t slen = i - start;
            if (slen == 0u) {
                goto syntax_err;
            }
            bool all_digits = true;
            for (size_t j = start; j < i; ++j) {
                if (!summa_semver__is_ident_char(s[j])) {
                    goto syntax_err;
                }
                if (!summa_semver__is_digit(s[j])) {
                    all_digits = false;
                }
            }
            uint64_t num = 0u;
            if (all_digits) {
                SummaSemverError nerr = summa_semver__parse_u64(s + start, slen, &num);
                if (nerr != SUMMA_SEMVER_OK) {
                    for (size_t k = 0u; k < count; ++k) {
                        free(arr[k].text);
                    }
                    free(arr);
                    return nerr;
                }
            }
            if (count == cap) {
                size_t            ncap = cap ? cap * 2u : 4u;
                SummaSemverIdent* tmp  = (SummaSemverIdent*)realloc(arr, ncap * sizeof(SummaSemverIdent));
                if (!tmp) {
                    for (size_t k = 0u; k < count; ++k) {
                        free(arr[k].text);
                    }
                    free(arr);
                    return SUMMA_SEMVER_ERR_OOM;
                }
                arr = tmp;
                cap = ncap;
            }
            char* dup = summa_semver__dup_n(s + start, slen);
            if (!dup) {
                for (size_t k = 0u; k < count; ++k) {
                    free(arr[k].text);
                }
                free(arr);
                return SUMMA_SEMVER_ERR_OOM;
            }
            arr[count++] = (SummaSemverIdent){
                .text       = dup,
                .len        = slen,
                .is_numeric = all_digits,
                .num        = num,
            };
            start = i + 1u;
        }
    }
    *out_arr   = arr;
    *out_count = count;
    return SUMMA_SEMVER_OK;

syntax_err:
    for (size_t k = 0u; k < count; ++k) {
        free(arr[k].text);
    }
    free(arr);
    return SUMMA_SEMVER_ERR_SYNTAX;
}

static SummaSemverError
summa_semver__parse_build(const char* s, size_t len, char*** out_arr, size_t** out_lens, size_t* out_count) {
    if (len == 0u) {
        return SUMMA_SEMVER_ERR_SYNTAX;
    }
    size_t  count = 0u;
    size_t  cap   = 0u;
    char**  arr   = nullptr;
    size_t* lens  = nullptr;
    size_t  start = 0u;
    for (size_t i = 0u; i <= len; ++i) {
        if (i == len || s[i] == '.') {
            size_t slen = i - start;
            if (slen == 0u) {
                goto syntax_err;
            }
            for (size_t j = start; j < i; ++j) {
                if (!summa_semver__is_ident_char(s[j])) {
                    goto syntax_err;
                }
            }
            if (count == cap) {
                size_t  ncap = cap ? cap * 2u : 4u;
                char**  na   = (char**)realloc(arr, ncap * sizeof(char*));
                size_t* nl   = (size_t*)realloc(lens, ncap * sizeof(size_t));
                if (!na || !nl) {
                    if (na) {
                        arr = na;
                    }
                    if (nl) {
                        lens = nl;
                    }
                    for (size_t k = 0u; k < count; ++k) {
                        free(arr[k]);
                    }
                    free(arr);
                    free(lens);
                    return SUMMA_SEMVER_ERR_OOM;
                }
                arr  = na;
                lens = nl;
                cap  = ncap;
            }
            char* dup = summa_semver__dup_n(s + start, slen);
            if (!dup) {
                for (size_t k = 0u; k < count; ++k) {
                    free(arr[k]);
                }
                free(arr);
                free(lens);
                return SUMMA_SEMVER_ERR_OOM;
            }
            arr[count]  = dup;
            lens[count] = slen;
            ++count;
            start = i + 1u;
        }
    }
    *out_arr   = arr;
    *out_lens  = lens;
    *out_count = count;
    return SUMMA_SEMVER_OK;

syntax_err:
    for (size_t k = 0u; k < count; ++k) {
        free(arr[k]);
    }
    free(arr);
    free(lens);
    return SUMMA_SEMVER_ERR_SYNTAX;
}

/* ── Core SemVer API ──────────────────────────────────────────────────────── */

SummaSemverError summa_semver_clone(const SummaSemver* src, SummaSemver* dst) {
    if (!src || !dst) {
        return SUMMA_SEMVER_ERR_INVALID_ARG;
    }
    *dst = (SummaSemver){
        .major = src->major,
        .minor = src->minor,
        .patch = src->patch,
    };
    if (src->prerelease_count > 0u) {
        dst->prerelease = (SummaSemverIdent*)calloc(src->prerelease_count, sizeof(SummaSemverIdent));
        if (!dst->prerelease) {
            return SUMMA_SEMVER_ERR_OOM;
        }
        for (size_t i = 0u; i < src->prerelease_count; ++i) {
            char* dup = summa_semver__dup_n(src->prerelease[i].text, src->prerelease[i].len);
            if (!dup) {
                summa_semver_free(dst);
                return SUMMA_SEMVER_ERR_OOM;
            }
            dst->prerelease[i] = (SummaSemverIdent){
                .text       = dup,
                .len        = src->prerelease[i].len,
                .is_numeric = src->prerelease[i].is_numeric,
                .num        = src->prerelease[i].num,
            };
            dst->prerelease_count++;
        }
    }
    if (src->build_count > 0u) {
        dst->build      = (char**)calloc(src->build_count, sizeof(char*));
        dst->build_lens = (size_t*)calloc(src->build_count, sizeof(size_t));
        if (!dst->build || !dst->build_lens) {
            summa_semver_free(dst);
            return SUMMA_SEMVER_ERR_OOM;
        }
        for (size_t i = 0u; i < src->build_count; ++i) {
            char* dup = summa_semver__dup_n(src->build[i], src->build_lens[i]);
            if (!dup) {
                summa_semver_free(dst);
                return SUMMA_SEMVER_ERR_OOM;
            }
            dst->build[i]      = dup;
            dst->build_lens[i] = src->build_lens[i];
            dst->build_count++;
        }
    }
    return SUMMA_SEMVER_OK;
}

SummaSemverError summa_semver_parse(const char* s, size_t len, SummaSemver* out) {
    if (!out || (!s && len > 0u)) {
        return SUMMA_SEMVER_ERR_INVALID_ARG;
    }
    *out = (SummaSemver){0};
    if (len == 0u) {
        return SUMMA_SEMVER_ERR_SYNTAX;
    }

    size_t plus = len;
    for (size_t i = 0u; i < len; ++i) {
        if (s[i] == '+') {
            plus = i;
            break;
        }
    }
    size_t dash = plus;
    for (size_t i = 0u; i < plus; ++i) {
        if (s[i] == '-') {
            dash = i;
            break;
        }
    }

    const char* core     = s;
    size_t      core_len = dash;
    size_t      d1       = SIZE_MAX;
    size_t      d2       = SIZE_MAX;
    for (size_t i = 0u; i < core_len; ++i) {
        if (core[i] == '.') {
            if (d1 == SIZE_MAX) {
                d1 = i;
            } else if (d2 == SIZE_MAX) {
                d2 = i;
            } else {
                return SUMMA_SEMVER_ERR_SYNTAX;
            }
        }
    }
    if (d1 == SIZE_MAX || d2 == SIZE_MAX) {
        return SUMMA_SEMVER_ERR_SYNTAX;
    }

    SummaSemver      v   = {0};
    SummaSemverError err = summa_semver__parse_u64(core, d1, &v.major);
    if (err != SUMMA_SEMVER_OK) {
        return err;
    }
    err = summa_semver__parse_u64(core + d1 + 1u, d2 - d1 - 1u, &v.minor);
    if (err != SUMMA_SEMVER_OK) {
        return err;
    }
    err = summa_semver__parse_u64(core + d2 + 1u, core_len - d2 - 1u, &v.patch);
    if (err != SUMMA_SEMVER_OK) {
        return err;
    }

    if (dash < plus) {
        err = summa_semver__parse_prerelease(s + dash + 1u, plus - dash - 1u, &v.prerelease, &v.prerelease_count);
        if (err != SUMMA_SEMVER_OK) {
            summa_semver_free(&v);
            return err;
        }
    }
    if (plus < len) {
        err = summa_semver__parse_build(s + plus + 1u, len - plus - 1u, &v.build, &v.build_lens, &v.build_count);
        if (err != SUMMA_SEMVER_OK) {
            summa_semver_free(&v);
            return err;
        }
    }
    *out = v;
    return SUMMA_SEMVER_OK;
}

SummaSemverError summa_semver_parse_cstr(const char* s, SummaSemver* out) {
    if (!s || !out) {
        return SUMMA_SEMVER_ERR_INVALID_ARG;
    }
    return summa_semver_parse(s, strlen(s), out);
}

SummaSemverError summa_semver_parse_lenient(const char* s, size_t len, SummaSemver* out) {
    if (!out || (!s && len > 0u)) {
        return SUMMA_SEMVER_ERR_INVALID_ARG;
    }
    while (len > 0u && summa_semver__is_ws(*s)) {
        ++s;
        --len;
    }
    while (len > 0u && summa_semver__is_ws(s[len - 1u])) {
        --len;
    }
    if (len > 0u && (*s == 'v' || *s == 'V' || *s == '=')) {
        ++s;
        --len;
    }
    return summa_semver_parse(s, len, out);
}

int summa_semver_compare(const SummaSemver* a, const SummaSemver* b) {
    if (a->major != b->major) {
        return (a->major < b->major) ? -1 : 1;
    }
    if (a->minor != b->minor) {
        return (a->minor < b->minor) ? -1 : 1;
    }
    if (a->patch != b->patch) {
        return (a->patch < b->patch) ? -1 : 1;
    }
    if (a->prerelease_count == 0u && b->prerelease_count == 0u) {
        return 0;
    }
    if (a->prerelease_count == 0u) {
        return 1; /* Release has higher precedence than prerelease. */
    }
    if (b->prerelease_count == 0u) {
        return -1;
    }
    size_t n = (a->prerelease_count < b->prerelease_count) ? a->prerelease_count : b->prerelease_count;
    for (size_t i = 0u; i < n; ++i) {
        const SummaSemverIdent* ia = &a->prerelease[i];
        const SummaSemverIdent* ib = &b->prerelease[i];
        if (ia->is_numeric && ib->is_numeric) {
            if (ia->num != ib->num) {
                return (ia->num < ib->num) ? -1 : 1;
            }
        } else if (ia->is_numeric != ib->is_numeric) {
            return ia->is_numeric ? -1 : 1;
        } else {
            size_t ml  = (ia->len < ib->len) ? ia->len : ib->len;
            int    cmp = memcmp(ia->text, ib->text, ml);
            if (cmp != 0) {
                return (cmp < 0) ? -1 : 1;
            }
            if (ia->len != ib->len) {
                return (ia->len < ib->len) ? -1 : 1;
            }
        }
    }
    if (a->prerelease_count != b->prerelease_count) {
        return (a->prerelease_count < b->prerelease_count) ? -1 : 1;
    }
    return 0;
}

bool summa_semver_equal_with_build(const SummaSemver* a, const SummaSemver* b) {
    if (!a || !b || summa_semver_compare(a, b) != 0) {
        return false;
    }
    if (a->build_count != b->build_count) {
        return false;
    }
    for (size_t i = 0u; i < a->build_count; ++i) {
        if (a->build_lens[i] != b->build_lens[i] || memcmp(a->build[i], b->build[i], a->build_lens[i]) != 0) {
            return false;
        }
    }
    return true;
}

SummaSemverError summa_semver_format(const SummaSemver* v, SummaSemverBuffer* out) {
    if (!v || !out) {
        return SUMMA_SEMVER_ERR_INVALID_ARG;
    }
    *out = (SummaSemverBuffer){0};
    char core[96];
    int  n = snprintf(core, sizeof(core), "%" PRIu64 ".%" PRIu64 ".%" PRIu64, v->major, v->minor, v->patch);
    if (n <= 0 || (size_t)n >= sizeof(core) || !summa_semver__buf_append(out, core, (size_t)n)) {
        summa_semver_buffer_free(out);
        return SUMMA_SEMVER_ERR_OOM;
    }
    for (size_t i = 0u; i < v->prerelease_count; ++i) {
        if (!summa_semver__buf_append_ch(out, i == 0u ? '-' : '.') ||
            !summa_semver__buf_append(out, v->prerelease[i].text, v->prerelease[i].len)) {
            summa_semver_buffer_free(out);
            return SUMMA_SEMVER_ERR_OOM;
        }
    }
    for (size_t i = 0u; i < v->build_count; ++i) {
        if (!summa_semver__buf_append_ch(out, i == 0u ? '+' : '.') ||
            !summa_semver__buf_append(out, v->build[i], v->build_lens[i])) {
            summa_semver_buffer_free(out);
            return SUMMA_SEMVER_ERR_OOM;
        }
    }
    return SUMMA_SEMVER_OK;
}

SummaSemverError summa_semver_bump_major(const SummaSemver* v, SummaSemver* out) {
    if (!v || !out) {
        return SUMMA_SEMVER_ERR_INVALID_ARG;
    }
    if (v->prerelease_count > 0u && v->minor == 0u && v->patch == 0u) {
        *out = (SummaSemver){.major = v->major, .minor = 0u, .patch = 0u};
        return SUMMA_SEMVER_OK;
    }
    if (v->major == UINT64_MAX) {
        return SUMMA_SEMVER_ERR_OVERFLOW;
    }
    *out = (SummaSemver){.major = v->major + 1u, .minor = 0u, .patch = 0u};
    return SUMMA_SEMVER_OK;
}

SummaSemverError summa_semver_bump_minor(const SummaSemver* v, SummaSemver* out) {
    if (!v || !out) {
        return SUMMA_SEMVER_ERR_INVALID_ARG;
    }
    if (v->prerelease_count > 0u && v->patch == 0u) {
        *out = (SummaSemver){.major = v->major, .minor = v->minor, .patch = 0u};
        return SUMMA_SEMVER_OK;
    }
    if (v->minor == UINT64_MAX) {
        return SUMMA_SEMVER_ERR_OVERFLOW;
    }
    *out = (SummaSemver){.major = v->major, .minor = v->minor + 1u, .patch = 0u};
    return SUMMA_SEMVER_OK;
}

SummaSemverError summa_semver_bump_patch(const SummaSemver* v, SummaSemver* out) {
    if (!v || !out) {
        return SUMMA_SEMVER_ERR_INVALID_ARG;
    }
    if (v->prerelease_count > 0u) {
        *out = (SummaSemver){.major = v->major, .minor = v->minor, .patch = v->patch};
        return SUMMA_SEMVER_OK;
    }
    if (v->patch == UINT64_MAX) {
        return SUMMA_SEMVER_ERR_OVERFLOW;
    }
    *out = (SummaSemver){.major = v->major, .minor = v->minor, .patch = v->patch + 1u};
    return SUMMA_SEMVER_OK;
}

static int summa_semver__qsort_cmp(const void* a, const void* b) {
    return summa_semver_compare((const SummaSemver*)a, (const SummaSemver*)b);
}

void summa_semver_sort(SummaSemver* arr, size_t count) {
    if (!arr || count < 2u) {
        return;
    }
    qsort(arr, count, sizeof(SummaSemver), summa_semver__qsort_cmp);
}

/* ── Range Parser & Evaluator ─────────────────────────────────────────────── */

typedef enum {
    SUMMA_SEMVER_OP_EQ = 0,
    SUMMA_SEMVER_OP_GT,
    SUMMA_SEMVER_OP_GE,
    SUMMA_SEMVER_OP_LT,
    SUMMA_SEMVER_OP_LE,
} SummaSemverOp;

typedef struct {
    SummaSemverOp op;
    SummaSemver   ver;
    bool          is_zero_pre_bound;
    bool          has_explicit_pre;
} SummaSemverComp;

typedef struct {
    SummaSemverComp* comps;
    size_t           count;
    size_t           cap;
} SummaSemverCompSet;

struct SummaSemverRange {
    SummaSemverCompSet* sets;
    size_t              count;
    size_t              cap;
};

static void summa_semver__comp_set_free(SummaSemverCompSet* s) {
    for (size_t i = 0u; i < s->count; ++i) {
        summa_semver_free(&s->comps[i].ver);
    }
    free(s->comps);
    s->comps = nullptr;
    s->count = 0u;
    s->cap   = 0u;
}

void summa_semver_range_free(SummaSemverRange* r) {
    if (!r) {
        return;
    }
    for (size_t i = 0u; i < r->count; ++i) {
        summa_semver__comp_set_free(&r->sets[i]);
    }
    free(r->sets);
    free(r);
}

static SummaSemverError summa_semver__push_comp(SummaSemverCompSet* set,
                                                SummaSemverOp       op,
                                                uint64_t            maj,
                                                uint64_t            min,
                                                uint64_t            pat,
                                                bool                zero_pre,
                                                const SummaSemver*  opt_full) {
    if (set->count == set->cap) {
        size_t           ncap = set->cap ? set->cap * 2u : 4u;
        SummaSemverComp* arr  = (SummaSemverComp*)realloc(set->comps, ncap * sizeof(SummaSemverComp));
        if (!arr) {
            return SUMMA_SEMVER_ERR_OOM;
        }
        set->comps = arr;
        set->cap   = ncap;
    }
    SummaSemver      v   = {0};
    bool             exp = false;
    SummaSemverError err = SUMMA_SEMVER_OK;
    if (opt_full) {
        err = summa_semver_clone(opt_full, &v);
        exp = (opt_full->prerelease_count > 0u);
    } else {
        v = (SummaSemver){.major = maj, .minor = min, .patch = pat};
        if (zero_pre) {
            err = summa_semver__parse_prerelease("0", 1u, &v.prerelease, &v.prerelease_count);
        }
    }
    if (err != SUMMA_SEMVER_OK) {
        summa_semver_free(&v);
        return err;
    }
    set->comps[set->count++] = (SummaSemverComp){
        .op                = op,
        .ver               = v,
        .is_zero_pre_bound = zero_pre,
        .has_explicit_pre  = exp,
    };
    return SUMMA_SEMVER_OK;
}

typedef struct {
    bool        has_major;
    bool        has_minor;
    bool        has_patch;
    bool        wild_major;
    uint64_t    major;
    uint64_t    minor;
    uint64_t    patch;
    SummaSemver full;
    bool        has_full;
} SummaSemverPartial;

static bool summa_semver__is_wild(const char* s, size_t len) {
    return len == 0u || (len == 1u && (s[0] == '*' || s[0] == 'x' || s[0] == 'X'));
}

static SummaSemverError summa_semver__parse_partial(const char* s, size_t len, SummaSemverPartial* out) {
    *out = (SummaSemverPartial){0};
    if (len > 0u && (*s == 'v' || *s == 'V')) {
        ++s;
        --len;
    }
    if (summa_semver__is_wild(s, len)) {
        out->wild_major = true;
        return SUMMA_SEMVER_OK;
    }
    /* First try strict full SemVer (handles prerelease/build). */
    if (summa_semver_parse(s, len, &out->full) == SUMMA_SEMVER_OK) {
        out->has_major = true;
        out->has_minor = true;
        out->has_patch = true;
        out->major     = out->full.major;
        out->minor     = out->full.minor;
        out->patch     = out->full.patch;
        out->has_full  = true;
        return SUMMA_SEMVER_OK;
    }
    /* Reject prerelease/build tails on partial x-ranges unless full parsed above. */
    for (size_t i = 0u; i < len; ++i) {
        if (s[i] == '-' || s[i] == '+') {
            return SUMMA_SEMVER_ERR_SYNTAX;
        }
    }
    const char* parts[3] = {nullptr, nullptr, nullptr};
    size_t      plens[3] = {0u, 0u, 0u};
    size_t      pcount   = 0u;
    size_t      start    = 0u;
    for (size_t i = 0u; i <= len; ++i) {
        if (i == len || s[i] == '.') {
            if (pcount >= 3u) {
                return SUMMA_SEMVER_ERR_SYNTAX;
            }
            parts[pcount] = s + start;
            plens[pcount] = i - start;
            if (plens[pcount] == 0u) {
                return SUMMA_SEMVER_ERR_SYNTAX;
            }
            ++pcount;
            start = i + 1u;
        }
    }
    if (summa_semver__is_wild(parts[0], plens[0])) {
        out->wild_major = true;
        return SUMMA_SEMVER_OK;
    }
    SummaSemverError err = summa_semver__parse_u64(parts[0], plens[0], &out->major);
    if (err != SUMMA_SEMVER_OK) {
        return err;
    }
    out->has_major = true;
    if (pcount >= 2u && !summa_semver__is_wild(parts[1], plens[1])) {
        err = summa_semver__parse_u64(parts[1], plens[1], &out->minor);
        if (err != SUMMA_SEMVER_OK) {
            return err;
        }
        out->has_minor = true;
    }
    if (pcount >= 3u && !summa_semver__is_wild(parts[2], plens[2])) {
        if (!out->has_minor) {
            return SUMMA_SEMVER_ERR_SYNTAX;
        }
        err = summa_semver__parse_u64(parts[2], plens[2], &out->patch);
        if (err != SUMMA_SEMVER_OK) {
            return err;
        }
        out->has_patch = true;
    }
    return SUMMA_SEMVER_OK;
}

static SummaSemverError summa_semver__add_token(SummaSemverCompSet* set, const char* tok, size_t len) {
    if (len == 0u) {
        return SUMMA_SEMVER_OK;
    }
    char   prefix = '\0';
    bool   is_ge  = false;
    bool   is_le  = false;
    bool   is_eq  = false;
    size_t off    = 0u;

    if (len >= 2u && tok[0] == '>' && tok[1] == '=') {
        is_ge = true;
        off   = 2u;
    } else if (len >= 2u && tok[0] == '<' && tok[1] == '=') {
        is_le = true;
        off   = 2u;
    } else if (len >= 2u && tok[0] == '=' && tok[1] == '=') {
        is_eq = true;
        off   = 2u;
    } else if (tok[0] == '>' || tok[0] == '<' || tok[0] == '=' || tok[0] == '^' || tok[0] == '~') {
        prefix = tok[0];
        off    = 1u;
    }

    SummaSemverPartial p   = {0};
    SummaSemverError   err = summa_semver__parse_partial(tok + off, len - off, &p);
    if (err != SUMMA_SEMVER_OK) {
        return err;
    }

    if (prefix == '^') {
        if (p.wild_major) {
            err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_GE, 0u, 0u, 0u, false, nullptr);
        } else if (!p.has_minor) {
            if (p.major == UINT64_MAX) {
                err = SUMMA_SEMVER_ERR_OVERFLOW;
            } else {
                err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_GE, p.major, 0u, 0u, false, nullptr);
                if (err == SUMMA_SEMVER_OK) {
                    err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_LT, p.major + 1u, 0u, 0u, true, nullptr);
                }
            }
        } else if (!p.has_patch) {
            if (p.major == 0u) {
                if (p.minor == UINT64_MAX) {
                    err = SUMMA_SEMVER_ERR_OVERFLOW;
                } else {
                    err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_GE, 0u, p.minor, 0u, false, nullptr);
                    if (err == SUMMA_SEMVER_OK) {
                        err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_LT, 0u, p.minor + 1u, 0u, true, nullptr);
                    }
                }
            } else if (p.major == UINT64_MAX) {
                err = SUMMA_SEMVER_ERR_OVERFLOW;
            } else {
                err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_GE, p.major, p.minor, 0u, false, nullptr);
                if (err == SUMMA_SEMVER_OK) {
                    err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_LT, p.major + 1u, 0u, 0u, true, nullptr);
                }
            }
        } else {
            err = summa_semver__push_comp(
                set, SUMMA_SEMVER_OP_GE, p.major, p.minor, p.patch, false, p.has_full ? &p.full : nullptr);
            if (err == SUMMA_SEMVER_OK) {
                if (p.major > 0u) {
                    if (p.major == UINT64_MAX) {
                        err = SUMMA_SEMVER_ERR_OVERFLOW;
                    } else {
                        err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_LT, p.major + 1u, 0u, 0u, true, nullptr);
                    }
                } else if (p.minor > 0u) {
                    if (p.minor == UINT64_MAX) {
                        err = SUMMA_SEMVER_ERR_OVERFLOW;
                    } else {
                        err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_LT, 0u, p.minor + 1u, 0u, true, nullptr);
                    }
                } else {
                    if (p.patch == UINT64_MAX) {
                        err = SUMMA_SEMVER_ERR_OVERFLOW;
                    } else {
                        err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_LT, 0u, 0u, p.patch + 1u, true, nullptr);
                    }
                }
            }
        }
        summa_semver_free(&p.full);
        return err;
    }

    if (prefix == '~') {
        if (p.wild_major) {
            err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_GE, 0u, 0u, 0u, false, nullptr);
        } else if (!p.has_minor) {
            if (p.major == UINT64_MAX) {
                err = SUMMA_SEMVER_ERR_OVERFLOW;
            } else {
                err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_GE, p.major, 0u, 0u, false, nullptr);
                if (err == SUMMA_SEMVER_OK) {
                    err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_LT, p.major + 1u, 0u, 0u, true, nullptr);
                }
            }
        } else {
            if (p.minor == UINT64_MAX) {
                err = SUMMA_SEMVER_ERR_OVERFLOW;
            } else {
                err = summa_semver__push_comp(
                    set, SUMMA_SEMVER_OP_GE, p.major, p.minor, p.patch, false, p.has_full ? &p.full : nullptr);
                if (err == SUMMA_SEMVER_OK) {
                    err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_LT, p.major, p.minor + 1u, 0u, true, nullptr);
                }
            }
        }
        summa_semver_free(&p.full);
        return err;
    }

    /* Comparison or bare/wildcard token. */
    if (p.wild_major) {
        if (is_ge || is_le || is_eq || prefix == '=' || prefix == '\0') {
            err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_GE, 0u, 0u, 0u, false, nullptr);
        } else {
            err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_LT, 0u, 0u, 0u, true, nullptr);
        }
    } else if (p.has_full) {
        SummaSemverOp op = SUMMA_SEMVER_OP_EQ;
        if (is_ge) {
            op = SUMMA_SEMVER_OP_GE;
        } else if (is_le) {
            op = SUMMA_SEMVER_OP_LE;
        } else if (prefix == '>') {
            op = SUMMA_SEMVER_OP_GT;
        } else if (prefix == '<') {
            op = SUMMA_SEMVER_OP_LT;
        }
        err = summa_semver__push_comp(set, op, 0u, 0u, 0u, false, &p.full);
    } else if (!p.has_minor) {
        if (is_ge) {
            err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_GE, p.major, 0u, 0u, false, nullptr);
        } else if (prefix == '>') {
            err = (p.major == UINT64_MAX)
                      ? SUMMA_SEMVER_ERR_OVERFLOW
                      : summa_semver__push_comp(set, SUMMA_SEMVER_OP_GE, p.major + 1u, 0u, 0u, false, nullptr);
        } else if (prefix == '<') {
            err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_LT, p.major, 0u, 0u, true, nullptr);
        } else if (is_le) {
            err = (p.major == UINT64_MAX)
                      ? SUMMA_SEMVER_ERR_OVERFLOW
                      : summa_semver__push_comp(set, SUMMA_SEMVER_OP_LT, p.major + 1u, 0u, 0u, true, nullptr);
        } else {
            if (p.major == UINT64_MAX) {
                err = SUMMA_SEMVER_ERR_OVERFLOW;
            } else {
                err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_GE, p.major, 0u, 0u, false, nullptr);
                if (err == SUMMA_SEMVER_OK) {
                    err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_LT, p.major + 1u, 0u, 0u, true, nullptr);
                }
            }
        }
    } else {
        if (is_ge) {
            err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_GE, p.major, p.minor, 0u, false, nullptr);
        } else if (prefix == '>') {
            err = (p.minor == UINT64_MAX)
                      ? SUMMA_SEMVER_ERR_OVERFLOW
                      : summa_semver__push_comp(set, SUMMA_SEMVER_OP_GE, p.major, p.minor + 1u, 0u, false, nullptr);
        } else if (prefix == '<') {
            err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_LT, p.major, p.minor, 0u, true, nullptr);
        } else if (is_le) {
            err = (p.minor == UINT64_MAX)
                      ? SUMMA_SEMVER_ERR_OVERFLOW
                      : summa_semver__push_comp(set, SUMMA_SEMVER_OP_LT, p.major, p.minor + 1u, 0u, true, nullptr);
        } else {
            if (p.minor == UINT64_MAX) {
                err = SUMMA_SEMVER_ERR_OVERFLOW;
            } else {
                err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_GE, p.major, p.minor, 0u, false, nullptr);
                if (err == SUMMA_SEMVER_OK) {
                    err = summa_semver__push_comp(set, SUMMA_SEMVER_OP_LT, p.major, p.minor + 1u, 0u, true, nullptr);
                }
            }
        }
    }

    summa_semver_free(&p.full);
    return err;
}

static SummaSemverError summa_semver__parse_comp_set(const char* s, size_t len, SummaSemverCompSet* out) {
    *out = (SummaSemverCompSet){0};
    struct {
        const char* ptr;
        size_t      len;
    }*     toks   = nullptr;
    size_t tcount = 0u;
    size_t tcap   = 0u;

    size_t i = 0u;
    while (i < len) {
        while (i < len && (summa_semver__is_ws(s[i]) || s[i] == ',')) {
            ++i;
        }
        if (i >= len) {
            break;
        }
        size_t start = i;
        while (i < len && !summa_semver__is_ws(s[i]) && s[i] != ',') {
            ++i;
        }
        size_t tlen = i - start;
        /* Fold spaced operator like ">= 1.2.3" into the next token. */
        if ((tlen == 1u &&
             (s[start] == '>' || s[start] == '<' || s[start] == '=' || s[start] == '^' || s[start] == '~')) ||
            (tlen == 2u && ((s[start] == '>' && s[start + 1u] == '=') || (s[start] == '<' && s[start + 1u] == '=') ||
                            (s[start] == '=' && s[start + 1u] == '=')))) {
            while (i < len && summa_semver__is_ws(s[i])) {
                ++i;
            }
            if (i >= len || s[i] == ',') {
                free(toks);
                return SUMMA_SEMVER_ERR_SYNTAX;
            }
            size_t vstart = i;
            while (i < len && !summa_semver__is_ws(s[i]) && s[i] != ',') {
                ++i;
            }
            /* Re-stitch into temporary token handled below using compact check. */
            char combined[256];
            if (tlen + (i - vstart) >= sizeof(combined)) {
                free(toks);
                return SUMMA_SEMVER_ERR_SYNTAX;
            }
            memcpy(combined, s + start, tlen);
            memcpy(combined + tlen, s + vstart, i - vstart);
            SummaSemverError err = summa_semver__add_token(out, combined, tlen + (i - vstart));
            if (err != SUMMA_SEMVER_OK) {
                free(toks);
                summa_semver__comp_set_free(out);
                return err;
            }
            continue;
        }
        if (tcount == tcap) {
            size_t ncap = tcap ? tcap * 2u : 4u;
            void*  tmp  = realloc(toks, ncap * sizeof(*toks));
            if (!tmp) {
                free(toks);
                summa_semver__comp_set_free(out);
                return SUMMA_SEMVER_ERR_OOM;
            }
            toks = tmp;
            tcap = ncap;
        }
        toks[tcount].ptr = s + start;
        toks[tcount].len = tlen;
        ++tcount;
    }

    if (tcount == 0u && out->count == 0u) {
        free(toks);
        return summa_semver__push_comp(out, SUMMA_SEMVER_OP_GE, 0u, 0u, 0u, false, nullptr);
    }

    SummaSemverError err = SUMMA_SEMVER_OK;
    for (size_t k = 0u; k < tcount; ++k) {
        if (k + 2u < tcount && toks[k + 1u].len == 1u && toks[k + 1u].ptr[0] == '-') {
            SummaSemverPartial lo = {0};
            SummaSemverPartial hi = {0};
            err                   = summa_semver__parse_partial(toks[k].ptr, toks[k].len, &lo);
            if (err == SUMMA_SEMVER_OK) {
                err = summa_semver__parse_partial(toks[k + 2u].ptr, toks[k + 2u].len, &hi);
            }
            if (err == SUMMA_SEMVER_OK) {
                if (lo.wild_major) {
                    err = summa_semver__push_comp(out, SUMMA_SEMVER_OP_GE, 0u, 0u, 0u, false, nullptr);
                } else {
                    err = summa_semver__push_comp(out,
                                                  SUMMA_SEMVER_OP_GE,
                                                  lo.major,
                                                  lo.minor,
                                                  lo.patch,
                                                  false,
                                                  lo.has_full ? &lo.full : nullptr);
                }
            }
            if (err == SUMMA_SEMVER_OK && !hi.wild_major) {
                if (hi.has_full) {
                    err = summa_semver__push_comp(out, SUMMA_SEMVER_OP_LE, 0u, 0u, 0u, false, &hi.full);
                } else if (!hi.has_minor) {
                    err = (hi.major == UINT64_MAX)
                              ? SUMMA_SEMVER_ERR_OVERFLOW
                              : summa_semver__push_comp(out, SUMMA_SEMVER_OP_LT, hi.major + 1u, 0u, 0u, true, nullptr);
                } else {
                    err = (hi.minor == UINT64_MAX)
                              ? SUMMA_SEMVER_ERR_OVERFLOW
                              : summa_semver__push_comp(
                                    out, SUMMA_SEMVER_OP_LT, hi.major, hi.minor + 1u, 0u, true, nullptr);
                }
            }
            summa_semver_free(&lo.full);
            summa_semver_free(&hi.full);
            if (err != SUMMA_SEMVER_OK) {
                break;
            }
            k += 2u;
            continue;
        }
        err = summa_semver__add_token(out, toks[k].ptr, toks[k].len);
        if (err != SUMMA_SEMVER_OK) {
            break;
        }
    }
    free(toks);
    if (err != SUMMA_SEMVER_OK) {
        summa_semver__comp_set_free(out);
    }
    return err;
}

SummaSemverError summa_semver_range_parse(const char* src, size_t len, SummaSemverRange** out) {
    if (!out || (!src && len > 0u)) {
        return SUMMA_SEMVER_ERR_INVALID_ARG;
    }
    *out = nullptr;

    SummaSemverRange* r = (SummaSemverRange*)calloc(1u, sizeof(SummaSemverRange));
    if (!r) {
        return SUMMA_SEMVER_ERR_OOM;
    }

    size_t start = 0u;
    for (size_t i = 0u; i <= len; ++i) {
        bool split = (i == len) || (i + 1u < len && src[i] == '|' && src[i + 1u] == '|');
        if (split) {
            SummaSemverCompSet set = {0};
            SummaSemverError   err = summa_semver__parse_comp_set(src + start, i - start, &set);
            if (err != SUMMA_SEMVER_OK) {
                summa_semver_range_free(r);
                return err;
            }
            if (r->count == r->cap) {
                size_t              ncap = r->cap ? r->cap * 2u : 4u;
                SummaSemverCompSet* arr  = (SummaSemverCompSet*)realloc(r->sets, ncap * sizeof(SummaSemverCompSet));
                if (!arr) {
                    summa_semver__comp_set_free(&set);
                    summa_semver_range_free(r);
                    return SUMMA_SEMVER_ERR_OOM;
                }
                r->sets = arr;
                r->cap  = ncap;
            }
            r->sets[r->count++] = set;
            if (i < len) {
                ++i; /* skip second '|' */
            }
            start = i + 1u;
        }
    }
    *out = r;
    return SUMMA_SEMVER_OK;
}

static bool summa_semver__comp_matches(const SummaSemverComp* c, const SummaSemver* v) {
    int cmp = summa_semver_compare(v, &c->ver);
    switch (c->op) {
    case SUMMA_SEMVER_OP_EQ:
        return cmp == 0;
    case SUMMA_SEMVER_OP_GT:
        return cmp > 0;
    case SUMMA_SEMVER_OP_GE:
        return cmp >= 0;
    case SUMMA_SEMVER_OP_LT:
        return cmp < 0;
    case SUMMA_SEMVER_OP_LE:
        return cmp <= 0;
    }
    return false;
}

static bool summa_semver__set_matches(const SummaSemverCompSet* set, const SummaSemver* v, bool include_prerelease) {
    if (v->prerelease_count > 0u && !include_prerelease) {
        bool allowed = false;
        for (size_t i = 0u; i < set->count; ++i) {
            const SummaSemverComp* c = &set->comps[i];
            if (c->has_explicit_pre && c->ver.major == v->major && c->ver.minor == v->minor &&
                c->ver.patch == v->patch) {
                allowed = true;
                break;
            }
        }
        if (!allowed) {
            return false;
        }
    }
    for (size_t i = 0u; i < set->count; ++i) {
        if (!summa_semver__comp_matches(&set->comps[i], v)) {
            return false;
        }
    }
    return true;
}

bool summa_semver_range_satisfies_ex(const SummaSemverRange* r, const SummaSemver* v, bool include_prerelease) {
    if (!r || !v) {
        return false;
    }
    for (size_t i = 0u; i < r->count; ++i) {
        if (summa_semver__set_matches(&r->sets[i], v, include_prerelease)) {
            return true;
        }
    }
    return false;
}

bool summa_semver_range_satisfies(const SummaSemverRange* r, const SummaSemver* v) {
    return summa_semver_range_satisfies_ex(r, v, false);
}

bool summa_semver_satisfies_cstr(const char* version, const char* range) {
    if (!version || !range) {
        return false;
    }
    SummaSemver       v = {0};
    SummaSemverRange* r = nullptr;
    if (summa_semver_parse_cstr(version, &v) != SUMMA_SEMVER_OK) {
        return false;
    }
    if (summa_semver_range_parse(range, strlen(range), &r) != SUMMA_SEMVER_OK) {
        summa_semver_free(&v);
        return false;
    }
    bool ok = summa_semver_range_satisfies(r, &v);
    summa_semver_range_free(r);
    summa_semver_free(&v);
    return ok;
}

size_t summa_semver_max_satisfying(const SummaSemver*      versions,
                                   size_t                  count,
                                   const SummaSemverRange* r,
                                   bool                    include_prerelease) {
    if (!versions || !r) {
        return SIZE_MAX;
    }
    size_t best = SIZE_MAX;
    for (size_t i = 0u; i < count; ++i) {
        if (summa_semver_range_satisfies_ex(r, &versions[i], include_prerelease)) {
            if (best == SIZE_MAX || summa_semver_compare(&versions[i], &versions[best]) > 0) {
                best = i;
            }
        }
    }
    return best;
}

#endif /* SUMMA_SEMVER_IMPLEMENTATION_ONCE */
#endif /* SUMMA_SEMVER_IMPLEMENTATION */
