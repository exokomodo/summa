#ifndef SUMMA_GLOB_H
#define SUMMA_GLOB_H

/*
 * summa/glob/glob.h — Polynomial-time glob matcher (doublestar, char/POSIX
 * classes), brace/range expander, and .gitignore rule evaluator.
 *
 * Zero external dependencies. C23.
 * Define SUMMA_GLOB_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Types & Constants ────────────────────────────────────────────────────── */

enum {
    SUMMA_GLOB_NONE             = 0u,
    SUMMA_GLOB_CASE_INSENSITIVE = 1u << 0,
    SUMMA_GLOB_PATHNAME         = 1u << 1,
    SUMMA_GLOB_NOESCAPE         = 1u << 2,
    SUMMA_GLOB_PERIOD           = 1u << 3,
    SUMMA_GLOB_BRACES           = 1u << 4,
    SUMMA_GLOB_DEFAULT          = SUMMA_GLOB_PATHNAME | SUMMA_GLOB_BRACES,
};

#define SUMMA_GLOB_DEFAULT_MAX_EXPANSIONS 1024u

typedef enum {
    SUMMA_GLOB_OK = 0,
    SUMMA_GLOB_ERR_INVALID_ARG,
    SUMMA_GLOB_ERR_OOM,
    SUMMA_GLOB_ERR_SYNTAX,
    SUMMA_GLOB_ERR_LIMIT,
} SummaGlobError;

typedef struct {
    char**  items;
    size_t* lens;
    size_t  count;
    size_t  cap;
} SummaGlobList;

typedef struct SummaGlob SummaGlob;

typedef enum {
    SUMMA_GITIGNORE_NOMATCH = 0,
    SUMMA_GITIGNORE_IGNORED,
    SUMMA_GITIGNORE_UNIGNORED,
} SummaGitignoreDecision;

typedef struct {
    SummaGlob* pattern;
    bool       negated;
    bool       dir_only;
} SummaGitignoreRule;

typedef struct {
    SummaGitignoreRule* rules;
    size_t              count;
    size_t              cap;
} SummaGitignore;

/* ── API ──────────────────────────────────────────────────────────────────── */

const char* summa_glob_error_str(SummaGlobError err);

void           summa_glob_list_free(SummaGlobList* list);
SummaGlobError summa_glob_expand(const char* pattern, size_t len, size_t max_results, SummaGlobList* out);

SummaGlobError summa_glob_compile(const char* pattern, size_t len, unsigned flags, SummaGlob** out);
void           summa_glob_free(SummaGlob* g);

bool summa_glob_match_compiled(const SummaGlob* g, const char* text, size_t text_len);
bool summa_glob_match(const char* pattern, size_t pat_len, const char* text, size_t text_len, unsigned flags);
bool summa_glob_match_cstr(const char* pattern, const char* text, unsigned flags);

void                   summa_gitignore_init(SummaGitignore* gi);
void                   summa_gitignore_free(SummaGitignore* gi);
SummaGlobError         summa_gitignore_add_rule(SummaGitignore* gi, const char* line, size_t len);
SummaGlobError         summa_gitignore_parse(SummaGitignore* gi, const char* content, size_t len);
SummaGitignoreDecision summa_gitignore_check(const SummaGitignore* gi, const char* path, size_t len, bool is_dir);
bool                   summa_gitignore_is_ignored(const SummaGitignore* gi, const char* path, size_t len, bool is_dir);

#endif /* SUMMA_GLOB_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_GLOB_IMPLEMENTATION
#ifndef SUMMA_GLOB_IMPLEMENTATION_ONCE
#define SUMMA_GLOB_IMPLEMENTATION_ONCE

#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Helpers ──────────────────────────────────────────────────────────────── */

const char* summa_glob_error_str(SummaGlobError err) {
    switch (err) {
    case SUMMA_GLOB_OK:
        return "ok";
    case SUMMA_GLOB_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_GLOB_ERR_OOM:
        return "out of memory";
    case SUMMA_GLOB_ERR_SYNTAX:
        return "invalid glob syntax";
    case SUMMA_GLOB_ERR_LIMIT:
        return "brace expansion limit exceeded";
    }
    return "unknown error";
}

static unsigned char summa_glob__lower(unsigned char c) {
    if (c >= 'A' && c <= 'Z') {
        return (unsigned char)(c + ('a' - 'A'));
    }
    return c;
}

static unsigned char summa_glob__upper(unsigned char c) {
    if (c >= 'a' && c <= 'z') {
        return (unsigned char)(c - ('a' - 'A'));
    }
    return c;
}

static char* summa_glob__dup_n(const char* s, size_t n) {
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

void summa_glob_list_free(SummaGlobList* list) {
    if (!list) {
        return;
    }
    for (size_t i = 0u; i < list->count; ++i) {
        free(list->items[i]);
    }
    free(list->items);
    free(list->lens);
    list->items = nullptr;
    list->lens  = nullptr;
    list->count = 0u;
    list->cap   = 0u;
}

static SummaGlobError summa_glob__list_push(SummaGlobList* list, const char* s, size_t len, size_t max_results) {
    if (list->count >= max_results) {
        return SUMMA_GLOB_ERR_LIMIT;
    }
    if (list->count == list->cap) {
        size_t ncap = list->cap ? list->cap * 2u : 8u;
        if (ncap > max_results) {
            ncap = max_results;
        }
        if (ncap < list->cap || ncap > SIZE_MAX / sizeof(char*)) {
            return SUMMA_GLOB_ERR_OOM;
        }
        char**  ni = (char**)realloc(list->items, ncap * sizeof(char*));
        size_t* nl = (size_t*)realloc(list->lens, ncap * sizeof(size_t));
        if (!ni || !nl) {
            if (ni) {
                list->items = ni;
            }
            if (nl) {
                list->lens = nl;
            }
            return SUMMA_GLOB_ERR_OOM;
        }
        list->items = ni;
        list->lens  = nl;
        list->cap   = ncap;
    }
    char* dup = summa_glob__dup_n(s ? s : "", len);
    if (!dup) {
        return SUMMA_GLOB_ERR_OOM;
    }
    list->items[list->count] = dup;
    list->lens[list->count]  = len;
    list->count++;
    return SUMMA_GLOB_OK;
}

static SummaGlobError
summa_glob__cartesian_append(SummaGlobList* dst, const SummaGlobList* a, const SummaGlobList* b, size_t max_results) {
    SummaGlobList out = {0};
    for (size_t i = 0u; i < a->count; ++i) {
        for (size_t j = 0u; j < b->count; ++j) {
            if (a->lens[i] > SIZE_MAX - b->lens[j]) {
                summa_glob_list_free(&out);
                return SUMMA_GLOB_ERR_OOM;
            }
            size_t total = a->lens[i] + b->lens[j];
            char*  buf   = (char*)malloc(total + 1u);
            if (!buf) {
                summa_glob_list_free(&out);
                return SUMMA_GLOB_ERR_OOM;
            }
            if (a->lens[i] > 0u) {
                memcpy(buf, a->items[i], a->lens[i]);
            }
            if (b->lens[j] > 0u) {
                memcpy(buf + a->lens[i], b->items[j], b->lens[j]);
            }
            buf[total]         = '\0';
            SummaGlobError err = summa_glob__list_push(&out, buf, total, max_results);
            free(buf);
            if (err != SUMMA_GLOB_OK) {
                summa_glob_list_free(&out);
                return err;
            }
        }
    }
    summa_glob_list_free(dst);
    *dst = out;
    return SUMMA_GLOB_OK;
}

/* ── Brace & Range Expansion ──────────────────────────────────────────────── */

static bool summa_glob__parse_int64(const char* s, size_t len, int64_t* out, size_t* out_pad_width) {
    if (len == 0u) {
        return false;
    }
    size_t i   = 0u;
    bool   neg = false;
    if (s[i] == '-') {
        neg = true;
        ++i;
    } else if (s[i] == '+') {
        ++i;
    }
    if (i >= len) {
        return false;
    }
    size_t   digits_start = i;
    bool     leading_zero = (s[i] == '0' && (len - i) >= 2u);
    uint64_t acc          = 0u;
    while (i < len) {
        if (s[i] < '0' || s[i] > '9') {
            return false;
        }
        uint64_t d = (uint64_t)(s[i] - '0');
        if (acc > (uint64_t)INT64_MAX / 10u || (acc == (uint64_t)INT64_MAX / 10u && d > (neg ? 8u : 7u))) {
            return false;
        }
        acc = acc * 10u + d;
        ++i;
    }
    if (neg && acc == (uint64_t)INT64_MAX + 1u) {
        *out = INT64_MIN;
    } else {
        *out = neg ? -(int64_t)acc : (int64_t)acc;
    }
    *out_pad_width = leading_zero ? (len - digits_start) : 0u;
    return true;
}

static bool summa_glob__try_expand_range(const char* inner, size_t len, size_t max_results, SummaGlobList* out) {
    /* Split on ".." (2 or 3 parts). */
    const char* parts[3] = {nullptr, nullptr, nullptr};
    size_t      plens[3] = {0u, 0u, 0u};
    size_t      pcount   = 0u;
    size_t      start    = 0u;
    for (size_t i = 0u; i + 1u < len; ++i) {
        if (inner[i] == '.' && inner[i + 1u] == '.') {
            if (pcount >= 2u) {
                return false;
            }
            parts[pcount] = inner + start;
            plens[pcount] = i - start;
            ++pcount;
            ++i;
            start = i + 1u;
        }
    }
    if (pcount == 0u) {
        return false;
    }
    parts[pcount] = inner + start;
    plens[pcount] = len - start;
    ++pcount;

    /* Numeric range: {start..end[..step]} */
    int64_t a = 0, b = 0, step = 1;
    size_t  pwid_a = 0u, pwid_b = 0u, pwid_s = 0u;
    if (summa_glob__parse_int64(parts[0], plens[0], &a, &pwid_a) &&
        summa_glob__parse_int64(parts[1], plens[1], &b, &pwid_b)) {
        if (pcount == 3u) {
            if (!summa_glob__parse_int64(parts[2], plens[2], &step, &pwid_s) || step == 0) {
                return false;
            }
            if (step < 0) {
                step = -step;
            }
        }
        size_t pad = (pwid_a > pwid_b) ? pwid_a : pwid_b;
        bool   asc = (a <= b);
        for (int64_t cur = a;;) {
            char buf[64];
            int  n = 0;
            if (pad > 0u) {
                if (cur < 0) {
                    int      w   = (pad > 30u) ? 30 : (int)pad;
                    uint64_t mag = (cur == INT64_MIN) ? ((uint64_t)INT64_MAX + 1u) : (uint64_t)(-cur);
                    n            = snprintf(buf, sizeof(buf), "-%0*" PRIu64, w, mag);
                } else {
                    int w = (pad > 30u) ? 30 : (int)pad;
                    n     = snprintf(buf, sizeof(buf), "%0*" PRId64, w, cur);
                }
            } else {
                n = snprintf(buf, sizeof(buf), "%" PRId64, cur);
            }
            if (n <= 0 || (size_t)n >= sizeof(buf)) {
                summa_glob_list_free(out);
                return false;
            }
            if (summa_glob__list_push(out, buf, (size_t)n, max_results) != SUMMA_GLOB_OK) {
                /* Signal caller via count=0 + limit handled separately. */
                return true;
            }
            if (asc) {
                if ((uint64_t)b - (uint64_t)cur < (uint64_t)step) {
                    break;
                }
                cur = (int64_t)((uint64_t)cur + (uint64_t)step);
            } else {
                if ((uint64_t)cur - (uint64_t)b < (uint64_t)step) {
                    break;
                }
                cur = (int64_t)((uint64_t)cur - (uint64_t)step);
            }
        }
        return true;
    }

    /* Alpha range: {a..e[..step]} */
    if (plens[0] == 1u && plens[1] == 1u) {
        char c0 = parts[0][0];
        char c1 = parts[1][0];
        bool lo = (c0 >= 'a' && c0 <= 'z' && c1 >= 'a' && c1 <= 'z');
        bool hi = (c0 >= 'A' && c0 <= 'Z' && c1 >= 'A' && c1 <= 'Z');
        if (lo || hi) {
            int64_t astep = 1;
            if (pcount == 3u) {
                size_t dummy = 0u;
                if (!summa_glob__parse_int64(parts[2], plens[2], &astep, &dummy) || astep == 0) {
                    return false;
                }
                if (astep < 0) {
                    astep = -astep;
                }
            }
            bool asc = (c0 <= c1);
            for (int cur = (int)c0;;) {
                char ch = (char)cur;
                if (summa_glob__list_push(out, &ch, 1u, max_results) != SUMMA_GLOB_OK) {
                    return true;
                }
                if (asc) {
                    if (cur + astep > (int)c1) {
                        break;
                    }
                    cur += (int)astep;
                } else {
                    if (cur - astep < (int)c1) {
                        break;
                    }
                    cur -= (int)astep;
                }
            }
            return true;
        }
    }
    return false;
}

static size_t summa_glob__find_matching_brace(const char* s, size_t len, size_t open_pos, bool* out_has_comma) {
    size_t depth     = 1u;
    bool   has_comma = false;
    for (size_t i = open_pos + 1u; i < len; ++i) {
        if (s[i] == '\\' && i + 1u < len) {
            ++i;
            continue;
        }
        if (s[i] == '{') {
            ++depth;
        } else if (s[i] == '}') {
            --depth;
            if (depth == 0u) {
                *out_has_comma = has_comma;
                return i;
            }
        } else if (s[i] == ',' && depth == 1u) {
            has_comma = true;
        }
    }
    *out_has_comma = false;
    return SIZE_MAX;
}

static SummaGlobError summa_glob__expand_rec(const char* pat, size_t len, size_t max_results, SummaGlobList* out) {
    SummaGlobList  acc = {0};
    SummaGlobError err = summa_glob__list_push(&acc, "", 0u, max_results);
    if (err != SUMMA_GLOB_OK) {
        return err;
    }

    size_t i = 0u;
    while (i < len) {
        size_t open = SIZE_MAX;
        for (size_t j = i; j < len; ++j) {
            if (pat[j] == '\\' && j + 1u < len) {
                ++j;
                continue;
            }
            if (pat[j] == '{') {
                open = j;
                break;
            }
        }
        if (open == SIZE_MAX) {
            SummaGlobList tail = {0};
            err                = summa_glob__list_push(&tail, pat + i, len - i, max_results);
            if (err == SUMMA_GLOB_OK) {
                err = summa_glob__cartesian_append(&acc, &acc, &tail, max_results);
            }
            summa_glob_list_free(&tail);
            if (err != SUMMA_GLOB_OK) {
                summa_glob_list_free(&acc);
                return err;
            }
            break;
        }

        if (open > i) {
            SummaGlobList pref = {0};
            err                = summa_glob__list_push(&pref, pat + i, open - i, max_results);
            if (err == SUMMA_GLOB_OK) {
                err = summa_glob__cartesian_append(&acc, &acc, &pref, max_results);
            }
            summa_glob_list_free(&pref);
            if (err != SUMMA_GLOB_OK) {
                summa_glob_list_free(&acc);
                return err;
            }
        }

        bool   has_comma = false;
        size_t close     = summa_glob__find_matching_brace(pat, len, open, &has_comma);
        if (close == SIZE_MAX) {
            SummaGlobList lit = {0};
            err               = summa_glob__list_push(&lit, "{", 1u, max_results);
            if (err == SUMMA_GLOB_OK) {
                err = summa_glob__cartesian_append(&acc, &acc, &lit, max_results);
            }
            summa_glob_list_free(&lit);
            if (err != SUMMA_GLOB_OK) {
                summa_glob_list_free(&acc);
                return err;
            }
            i = open + 1u;
            continue;
        }

        const char* inner     = pat + open + 1u;
        size_t      inner_len = close - (open + 1u);

        if (has_comma) {
            SummaGlobList alts  = {0};
            size_t        start = 0u;
            size_t        depth = 0u;
            for (size_t j = 0u; j <= inner_len; ++j) {
                bool split = (j == inner_len);
                if (j < inner_len) {
                    if (inner[j] == '\\' && j + 1u < inner_len) {
                        ++j;
                        continue;
                    }
                    if (inner[j] == '{') {
                        ++depth;
                    } else if (inner[j] == '}') {
                        if (depth > 0u) {
                            --depth;
                        }
                    } else if (inner[j] == ',' && depth == 0u) {
                        split = true;
                    }
                }
                if (split) {
                    SummaGlobList sub = {0};
                    err               = summa_glob__expand_rec(inner + start, j - start, max_results, &sub);
                    if (err != SUMMA_GLOB_OK) {
                        summa_glob_list_free(&sub);
                        summa_glob_list_free(&alts);
                        summa_glob_list_free(&acc);
                        return err;
                    }
                    for (size_t k = 0u; k < sub.count; ++k) {
                        err = summa_glob__list_push(&alts, sub.items[k], sub.lens[k], max_results);
                        if (err != SUMMA_GLOB_OK) {
                            summa_glob_list_free(&sub);
                            summa_glob_list_free(&alts);
                            summa_glob_list_free(&acc);
                            return err;
                        }
                    }
                    summa_glob_list_free(&sub);
                    start = j + 1u;
                }
            }
            err = summa_glob__cartesian_append(&acc, &acc, &alts, max_results);
            summa_glob_list_free(&alts);
            if (err != SUMMA_GLOB_OK) {
                summa_glob_list_free(&acc);
                return err;
            }
            i = close + 1u;
            continue;
        }

        /* Try numeric/alpha range expansion. */
        SummaGlobList range     = {0};
        size_t        probe_max = (max_results == SIZE_MAX) ? SIZE_MAX : (max_results + 1u);
        if (summa_glob__try_expand_range(inner, inner_len, probe_max, &range)) {
            if (range.count == 0u || range.count > max_results) {
                summa_glob_list_free(&range);
                summa_glob_list_free(&acc);
                return SUMMA_GLOB_ERR_LIMIT;
            }
            err = summa_glob__cartesian_append(&acc, &acc, &range, max_results);
            summa_glob_list_free(&range);
            if (err != SUMMA_GLOB_OK) {
                summa_glob_list_free(&acc);
                return err;
            }
            i = close + 1u;
            continue;
        }
        summa_glob_list_free(&range);

        /* No comma and not a valid range -> keep braces literal. */
        SummaGlobList lit = {0};
        err               = summa_glob__list_push(&lit, pat + open, (close - open) + 1u, max_results);
        if (err == SUMMA_GLOB_OK) {
            err = summa_glob__cartesian_append(&acc, &acc, &lit, max_results);
        }
        summa_glob_list_free(&lit);
        if (err != SUMMA_GLOB_OK) {
            summa_glob_list_free(&acc);
            return err;
        }
        i = close + 1u;
    }

    *out = acc;
    return SUMMA_GLOB_OK;
}

SummaGlobError summa_glob_expand(const char* pattern, size_t len, size_t max_results, SummaGlobList* out) {
    if (!out || (!pattern && len > 0u)) {
        return SUMMA_GLOB_ERR_INVALID_ARG;
    }
    *out = (SummaGlobList){0};
    if (max_results == 0u) {
        max_results = SUMMA_GLOB_DEFAULT_MAX_EXPANSIONS;
    }
    return summa_glob__expand_rec(pattern ? pattern : "", len, max_results, out);
}

/* ── Compiled Pattern & Polynomial-Time Matcher ───────────────────────────── */

typedef enum {
    SUMMA_GLOB_TOK_LIT = 0,
    SUMMA_GLOB_TOK_ANY,
    SUMMA_GLOB_TOK_STAR,
    SUMMA_GLOB_TOK_DOUBLESTAR,
    SUMMA_GLOB_TOK_CLASS,
} SummaGlobTokKind;

typedef struct {
    SummaGlobTokKind kind;
    unsigned char    ch;
    bool             consume_slash;
    bool             negated;
    uint8_t          bits[32];
} SummaGlobTok;

typedef struct {
    SummaGlobTok* toks;
    size_t        count;
    size_t        cap;
} SummaGlobProg;

struct SummaGlob {
    unsigned       flags;
    SummaGlobProg* progs;
    size_t         prog_count;
};

static void summa_glob__bit_set(uint8_t bits[32], unsigned char c, bool ci) {
    bits[c >> 3] |= (uint8_t)(1u << (c & 7u));
    if (ci) {
        unsigned char lo = summa_glob__lower(c);
        unsigned char up = summa_glob__upper(c);
        bits[lo >> 3] |= (uint8_t)(1u << (lo & 7u));
        bits[up >> 3] |= (uint8_t)(1u << (up & 7u));
    }
}

static bool summa_glob__bit_test(const uint8_t bits[32], unsigned char c) {
    return (bits[c >> 3] & (uint8_t)(1u << (c & 7u))) != 0u;
}

static bool summa_glob__apply_posix_class(uint8_t bits[32], const char* name, size_t len, bool ci) {
    bool is_alpha  = (len == 5u && memcmp(name, "alpha", 5u) == 0);
    bool is_digit  = (len == 5u && memcmp(name, "digit", 5u) == 0);
    bool is_alnum  = (len == 5u && memcmp(name, "alnum", 5u) == 0);
    bool is_xdigit = (len == 6u && memcmp(name, "xdigit", 6u) == 0);
    bool is_space  = (len == 5u && memcmp(name, "space", 5u) == 0);
    bool is_blank  = (len == 5u && memcmp(name, "blank", 5u) == 0);
    bool is_lower  = (len == 5u && memcmp(name, "lower", 5u) == 0);
    bool is_upper  = (len == 5u && memcmp(name, "upper", 5u) == 0);
    bool is_punct  = (len == 5u && memcmp(name, "punct", 5u) == 0);
    if (!is_alpha && !is_digit && !is_alnum && !is_xdigit && !is_space && !is_blank && !is_lower && !is_upper &&
        !is_punct) {
        return false;
    }
    for (int i = 0; i < 128; ++i) {
        unsigned char c   = (unsigned char)i;
        bool          hit = false;
        if ((is_lower || is_alpha || is_alnum) && c >= 'a' && c <= 'z') {
            hit = true;
        }
        if ((is_upper || is_alpha || is_alnum) && c >= 'A' && c <= 'Z') {
            hit = true;
        }
        if ((is_digit || is_alnum || is_xdigit) && c >= '0' && c <= '9') {
            hit = true;
        }
        if (is_xdigit && ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
            hit = true;
        }
        if (is_blank && (c == ' ' || c == '\t')) {
            hit = true;
        }
        if (is_space && (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v')) {
            hit = true;
        }
        if (is_punct && c >= 0x21u && c <= 0x7Eu &&
            !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) {
            hit = true;
        }
        if (hit) {
            summa_glob__bit_set(bits, c, ci);
        }
    }
    return true;
}

static bool summa_glob__prog_push(SummaGlobProg* prog, SummaGlobTok tok) {
    if (prog->count == prog->cap) {
        size_t        ncap = prog->cap ? prog->cap * 2u : 16u;
        SummaGlobTok* arr  = (SummaGlobTok*)realloc(prog->toks, ncap * sizeof(SummaGlobTok));
        if (!arr) {
            return false;
        }
        prog->toks = arr;
        prog->cap  = ncap;
    }
    prog->toks[prog->count++] = tok;
    return true;
}

static SummaGlobError summa_glob__compile_prog(const char* pat, size_t len, unsigned flags, SummaGlobProg* out) {
    *out          = (SummaGlobProg){0};
    bool pathname = (flags & SUMMA_GLOB_PATHNAME) != 0u;
    bool noescape = (flags & SUMMA_GLOB_NOESCAPE) != 0u;
    bool ci       = (flags & SUMMA_GLOB_CASE_INSENSITIVE) != 0u;

    size_t i = 0u;
    while (i < len) {
        char c = pat[i];

        if (!noescape && c == '\\' && i + 1u < len) {
            unsigned char lit = (unsigned char)pat[i + 1u];
            if (!summa_glob__prog_push(
                    out, (SummaGlobTok){.kind = SUMMA_GLOB_TOK_LIT, .ch = ci ? summa_glob__lower(lit) : lit})) {
                free(out->toks);
                *out = (SummaGlobProg){0};
                return SUMMA_GLOB_ERR_OOM;
            }
            i += 2u;
            continue;
        }

        if (c == '*') {
            bool   seg_start = (i == 0u || pat[i - 1u] == '/');
            size_t run       = 0u;
            while (i + run < len && pat[i + run] == '*') {
                ++run;
            }
            bool seg_end = (i + run == len || pat[i + run] == '/');
            if (pathname && run >= 2u && seg_start && seg_end) {
                bool consume_slash = (i + run < len && pat[i + run] == '/');
                if (!summa_glob__prog_push(
                        out, (SummaGlobTok){.kind = SUMMA_GLOB_TOK_DOUBLESTAR, .consume_slash = consume_slash})) {
                    free(out->toks);
                    *out = (SummaGlobProg){0};
                    return SUMMA_GLOB_ERR_OOM;
                }
                i += run + (consume_slash ? 1u : 0u);
                continue;
            }
            if (out->count == 0u || out->toks[out->count - 1u].kind != SUMMA_GLOB_TOK_STAR) {
                if (!summa_glob__prog_push(out, (SummaGlobTok){.kind = SUMMA_GLOB_TOK_STAR})) {
                    free(out->toks);
                    *out = (SummaGlobProg){0};
                    return SUMMA_GLOB_ERR_OOM;
                }
            }
            i += run;
            continue;
        }

        if (c == '?') {
            if (!summa_glob__prog_push(out, (SummaGlobTok){.kind = SUMMA_GLOB_TOK_ANY})) {
                free(out->toks);
                *out = (SummaGlobProg){0};
                return SUMMA_GLOB_ERR_OOM;
            }
            ++i;
            continue;
        }

        if (c == '[') {
            SummaGlobTok tok = {.kind = SUMMA_GLOB_TOK_CLASS};
            size_t       j   = i + 1u;
            if (j < len && (pat[j] == '!' || pat[j] == '^')) {
                tok.negated = true;
                ++j;
            }
            bool first  = true;
            bool closed = false;
            while (j < len) {
                if (!first && pat[j] == ']') {
                    closed = true;
                    ++j;
                    break;
                }
                first = false;
                if (pat[j] == '[' && j + 1u < len && pat[j + 1u] == ':') {
                    size_t end = j + 2u;
                    while (end + 1u < len && !(pat[end] == ':' && pat[end + 1u] == ']')) {
                        ++end;
                    }
                    if (end + 1u < len && summa_glob__apply_posix_class(tok.bits, pat + j + 2u, end - (j + 2u), ci)) {
                        j = end + 2u;
                        continue;
                    }
                }
                unsigned char ch = (unsigned char)pat[j++];
                if (!noescape && ch == '\\' && j < len) {
                    ch = (unsigned char)pat[j++];
                }
                if (j + 1u < len && pat[j] == '-' && pat[j + 1u] != ']') {
                    ++j;
                    unsigned char hi = (unsigned char)pat[j++];
                    if (!noescape && hi == '\\' && j < len) {
                        hi = (unsigned char)pat[j++];
                    }
                    if (ch <= hi) {
                        for (unsigned int k = ch; k <= hi; ++k) {
                            summa_glob__bit_set(tok.bits, (unsigned char)k, ci);
                        }
                    }
                } else {
                    summa_glob__bit_set(tok.bits, ch, ci);
                }
            }
            if (!closed) {
                free(out->toks);
                *out = (SummaGlobProg){0};
                return SUMMA_GLOB_ERR_SYNTAX;
            }
            if (tok.negated) {
                for (size_t b = 0u; b < 32u; ++b) {
                    tok.bits[b] = (uint8_t)(~tok.bits[b]);
                }
                tok.negated = false;
            }
            if (pathname) {
                tok.bits[(unsigned char)'/' >> 3] &= (uint8_t)~(1u << ((unsigned char)'/' & 7u));
            }
            if (!summa_glob__prog_push(out, tok)) {
                free(out->toks);
                *out = (SummaGlobProg){0};
                return SUMMA_GLOB_ERR_OOM;
            }
            i = j;
            continue;
        }

        unsigned char lit = (unsigned char)c;
        if (!summa_glob__prog_push(
                out, (SummaGlobTok){.kind = SUMMA_GLOB_TOK_LIT, .ch = ci ? summa_glob__lower(lit) : lit})) {
            free(out->toks);
            *out = (SummaGlobProg){0};
            return SUMMA_GLOB_ERR_OOM;
        }
        ++i;
    }
    return SUMMA_GLOB_OK;
}

SummaGlobError summa_glob_compile(const char* pattern, size_t len, unsigned flags, SummaGlob** out) {
    if (!out || (!pattern && len > 0u)) {
        return SUMMA_GLOB_ERR_INVALID_ARG;
    }
    *out = nullptr;

    SummaGlobList expanded = {0};
    if ((flags & SUMMA_GLOB_BRACES) != 0u) {
        SummaGlobError err =
            summa_glob_expand(pattern ? pattern : "", len, SUMMA_GLOB_DEFAULT_MAX_EXPANSIONS, &expanded);
        if (err != SUMMA_GLOB_OK) {
            return err;
        }
    } else {
        SummaGlobError err = summa_glob__list_push(&expanded, pattern ? pattern : "", len, 1u);
        if (err != SUMMA_GLOB_OK) {
            return err;
        }
    }

    SummaGlob* g = (SummaGlob*)calloc(1u, sizeof(SummaGlob));
    if (!g) {
        summa_glob_list_free(&expanded);
        return SUMMA_GLOB_ERR_OOM;
    }
    g->flags      = flags;
    g->prog_count = expanded.count;
    g->progs      = (SummaGlobProg*)calloc(expanded.count, sizeof(SummaGlobProg));
    if (!g->progs) {
        free(g);
        summa_glob_list_free(&expanded);
        return SUMMA_GLOB_ERR_OOM;
    }

    for (size_t i = 0u; i < expanded.count; ++i) {
        SummaGlobError err = summa_glob__compile_prog(expanded.items[i], expanded.lens[i], flags, &g->progs[i]);
        if (err != SUMMA_GLOB_OK) {
            summa_glob_free(g);
            summa_glob_list_free(&expanded);
            return err;
        }
    }
    summa_glob_list_free(&expanded);
    *out = g;
    return SUMMA_GLOB_OK;
}

void summa_glob_free(SummaGlob* g) {
    if (!g) {
        return;
    }
    for (size_t i = 0u; i < g->prog_count; ++i) {
        free(g->progs[i].toks);
    }
    free(g->progs);
    free(g);
}

typedef struct {
    size_t pi;
    size_t ti;
} SummaGlobState;

static bool summa_glob__is_seg_start(const char* text, size_t ti, bool pathname) {
    return ti == 0u || (pathname && text[ti - 1u] == '/');
}

static bool summa_glob__match_prog(const SummaGlobProg* prog, const char* text, size_t tlen, unsigned flags) {
    bool   pathname = (flags & SUMMA_GLOB_PATHNAME) != 0u;
    bool   period   = (flags & SUMMA_GLOB_PERIOD) != 0u;
    bool   ci       = (flags & SUMMA_GLOB_CASE_INSENSITIVE) != 0u;
    size_t plen     = prog->count;

    if (plen == 0u) {
        return tlen == 0u;
    }

    size_t          stride = tlen + 1u;
    size_t          nbits  = (plen + 1u) * stride;
    size_t          nbytes = (nbits + 7u) / 8u;
    uint8_t*        vis    = (uint8_t*)calloc(nbytes, 1u);
    SummaGlobState* stk    = (SummaGlobState*)malloc((plen + 1u) * 2u * sizeof(SummaGlobState));
    if (!vis || !stk) {
        free(vis);
        free(stk);
        return false;
    }
    size_t scap = (plen + 1u) * 2u;
    size_t slen = 0u;

    vis[0]       = 1u;
    stk[slen++]  = (SummaGlobState){.pi = 0u, .ti = 0u};
    bool matched = false;

    while (slen > 0u) {
        SummaGlobState st = stk[--slen];
        size_t         pi = st.pi;
        size_t         ti = st.ti;
        if (pi == plen && ti == tlen) {
            matched = true;
            break;
        }
        if (pi == plen) {
            continue;
        }

        const SummaGlobTok* tok = &prog->toks[pi];
        SummaGlobState      nexts[2];
        size_t              ncount = 0u;

        switch (tok->kind) {
        case SUMMA_GLOB_TOK_LIT:
            if (ti < tlen) {
                unsigned char tc = (unsigned char)text[ti];
                if (ci) {
                    tc = summa_glob__lower(tc);
                }
                if (tc == tok->ch) {
                    nexts[ncount++] = (SummaGlobState){.pi = pi + 1u, .ti = ti + 1u};
                }
            }
            break;

        case SUMMA_GLOB_TOK_ANY:
            if (ti < tlen) {
                char tc = text[ti];
                if (!(pathname && tc == '/') &&
                    !(period && tc == '.' && summa_glob__is_seg_start(text, ti, pathname))) {
                    nexts[ncount++] = (SummaGlobState){.pi = pi + 1u, .ti = ti + 1u};
                }
            }
            break;

        case SUMMA_GLOB_TOK_CLASS:
            if (ti < tlen) {
                unsigned char tc = (unsigned char)text[ti];
                if (!(period && tc == '.' && summa_glob__is_seg_start(text, ti, pathname)) &&
                    summa_glob__bit_test(tok->bits, tc)) {
                    nexts[ncount++] = (SummaGlobState){.pi = pi + 1u, .ti = ti + 1u};
                }
            }
            break;

        case SUMMA_GLOB_TOK_STAR:
            /* Branch 1: match 0 more chars. */
            nexts[ncount++] = (SummaGlobState){.pi = pi + 1u, .ti = ti};
            /* Branch 2: consume 1 char and stay at '*'. */
            if (ti < tlen) {
                char tc = text[ti];
                if (!(pathname && tc == '/') &&
                    !(period && tc == '.' && summa_glob__is_seg_start(text, ti, pathname))) {
                    nexts[ncount++] = (SummaGlobState){.pi = pi, .ti = ti + 1u};
                }
            }
            break;

        case SUMMA_GLOB_TOK_DOUBLESTAR:
            if (tok->consume_slash) {
                /* Branch 1: match 0 directory segments. */
                nexts[ncount++] = (SummaGlobState){.pi = pi + 1u, .ti = ti};
                /* Branch 2: consume 1 non-hidden directory segment + trailing '/'. */
                if (ti < tlen && !(period && text[ti] == '.')) {
                    size_t sl = ti;
                    while (sl < tlen && text[sl] != '/') {
                        ++sl;
                    }
                    if (sl < tlen && text[sl] == '/') {
                        nexts[ncount++] = (SummaGlobState){.pi = pi, .ti = sl + 1u};
                    }
                }
            } else {
                /* Trailing '**': accept end, or advance 1 char respecting PERIOD. */
                if (ti == tlen) {
                    nexts[ncount++] = (SummaGlobState){.pi = pi + 1u, .ti = ti};
                } else {
                    char tc = text[ti];
                    if (!(period && tc == '.' && summa_glob__is_seg_start(text, ti, true))) {
                        nexts[ncount++] = (SummaGlobState){.pi = pi, .ti = ti + 1u};
                    }
                }
            }
            break;
        }

        for (size_t k = 0u; k < ncount; ++k) {
            size_t idx = nexts[k].pi * stride + nexts[k].ti;
            if ((vis[idx >> 3] & (uint8_t)(1u << (idx & 7u))) == 0u) {
                vis[idx >> 3] |= (uint8_t)(1u << (idx & 7u));
                if (slen == scap) {
                    size_t          ncap = scap * 2u;
                    SummaGlobState* tmp  = (SummaGlobState*)realloc(stk, ncap * sizeof(SummaGlobState));
                    if (!tmp) {
                        free(vis);
                        free(stk);
                        return false;
                    }
                    stk  = tmp;
                    scap = ncap;
                }
                stk[slen++] = nexts[k];
            }
        }
    }

    free(vis);
    free(stk);
    return matched;
}

bool summa_glob_match_compiled(const SummaGlob* g, const char* text, size_t text_len) {
    if (!g || (!text && text_len > 0u)) {
        return false;
    }
    const char* t = text ? text : "";
    for (size_t i = 0u; i < g->prog_count; ++i) {
        if (summa_glob__match_prog(&g->progs[i], t, text_len, g->flags)) {
            return true;
        }
    }
    return false;
}

bool summa_glob_match(const char* pattern, size_t pat_len, const char* text, size_t text_len, unsigned flags) {
    SummaGlob* g = nullptr;
    if (summa_glob_compile(pattern, pat_len, flags, &g) != SUMMA_GLOB_OK) {
        return false;
    }
    bool ok = summa_glob_match_compiled(g, text, text_len);
    summa_glob_free(g);
    return ok;
}

bool summa_glob_match_cstr(const char* pattern, const char* text, unsigned flags) {
    if (!pattern || !text) {
        return false;
    }
    return summa_glob_match(pattern, strlen(pattern), text, strlen(text), flags);
}

/* ── .gitignore Evaluator ─────────────────────────────────────────────────── */

void summa_gitignore_init(SummaGitignore* gi) {
    if (!gi) {
        return;
    }
    gi->rules = nullptr;
    gi->count = 0u;
    gi->cap   = 0u;
}

void summa_gitignore_free(SummaGitignore* gi) {
    if (!gi) {
        return;
    }
    for (size_t i = 0u; i < gi->count; ++i) {
        summa_glob_free(gi->rules[i].pattern);
    }
    free(gi->rules);
    gi->rules = nullptr;
    gi->count = 0u;
    gi->cap   = 0u;
}

SummaGlobError summa_gitignore_add_rule(SummaGitignore* gi, const char* line, size_t len) {
    if (!gi || (!line && len > 0u)) {
        return SUMMA_GLOB_ERR_INVALID_ARG;
    }
    while (len > 0u && line[len - 1u] == '\r') {
        --len;
    }
    if (len == 0u || line[0] == '#') {
        return SUMMA_GLOB_OK;
    }

    /* Strip unescaped trailing spaces/tabs. */
    while (len > 0u && (line[len - 1u] == ' ' || line[len - 1u] == '\t')) {
        size_t bs = 0u;
        size_t k  = len - 1u;
        while (k > 0u && line[k - 1u] == '\\') {
            ++bs;
            --k;
        }
        if ((bs % 2u) == 1u) {
            break;
        }
        --len;
    }
    if (len == 0u) {
        return SUMMA_GLOB_OK;
    }

    bool        negated = false;
    const char* p       = line;
    size_t      plen    = len;
    if (p[0] == '!') {
        negated = true;
        ++p;
        --plen;
    } else if (plen >= 2u && p[0] == '\\' && (p[1] == '#' || p[1] == '!')) {
        ++p;
        --plen;
    }
    if (plen == 0u) {
        return SUMMA_GLOB_OK;
    }

    bool dir_only = false;
    if (p[plen - 1u] == '/') {
        dir_only = true;
        while (plen > 0u && p[plen - 1u] == '/') {
            --plen;
        }
    }
    if (plen == 0u) {
        return SUMMA_GLOB_OK;
    }

    bool anchored = false;
    if (p[0] == '/') {
        anchored = true;
        ++p;
        --plen;
    } else {
        for (size_t i = 0u; i < plen; ++i) {
            if (p[i] == '/') {
                anchored = true;
                break;
            }
        }
    }
    if (plen == 0u) {
        return SUMMA_GLOB_OK;
    }

    SummaGlob*     compiled = nullptr;
    SummaGlobError err      = SUMMA_GLOB_OK;
    if (anchored) {
        err = summa_glob_compile(p, plen, SUMMA_GLOB_PATHNAME, &compiled);
    } else {
        size_t full_len = plen + 3u;
        char*  full     = (char*)malloc(full_len + 1u);
        if (!full) {
            return SUMMA_GLOB_ERR_OOM;
        }
        memcpy(full, "**/", 3u);
        memcpy(full + 3u, p, plen);
        full[full_len] = '\0';
        err            = summa_glob_compile(full, full_len, SUMMA_GLOB_PATHNAME, &compiled);
        free(full);
    }
    if (err != SUMMA_GLOB_OK) {
        return err;
    }

    if (gi->count == gi->cap) {
        size_t              ncap = gi->cap ? gi->cap * 2u : 8u;
        SummaGitignoreRule* arr  = (SummaGitignoreRule*)realloc(gi->rules, ncap * sizeof(SummaGitignoreRule));
        if (!arr) {
            summa_glob_free(compiled);
            return SUMMA_GLOB_ERR_OOM;
        }
        gi->rules = arr;
        gi->cap   = ncap;
    }
    gi->rules[gi->count++] = (SummaGitignoreRule){
        .pattern  = compiled,
        .negated  = negated,
        .dir_only = dir_only,
    };
    return SUMMA_GLOB_OK;
}

SummaGlobError summa_gitignore_parse(SummaGitignore* gi, const char* content, size_t len) {
    if (!gi || (!content && len > 0u)) {
        return SUMMA_GLOB_ERR_INVALID_ARG;
    }
    size_t start = 0u;
    for (size_t i = 0u; i <= len; ++i) {
        if (i == len || content[i] == '\n') {
            SummaGlobError err = summa_gitignore_add_rule(gi, content + start, i - start);
            if (err != SUMMA_GLOB_OK) {
                return err;
            }
            start = i + 1u;
        }
    }
    return SUMMA_GLOB_OK;
}

SummaGitignoreDecision summa_gitignore_check(const SummaGitignore* gi, const char* path, size_t len, bool is_dir) {
    if (!gi || (!path && len > 0u)) {
        return SUMMA_GITIGNORE_NOMATCH;
    }
    while (len > 0u && path[0] == '/') {
        ++path;
        --len;
    }
    while (len > 0u && path[len - 1u] == '/') {
        is_dir = true;
        --len;
    }
    if (len == 0u) {
        return SUMMA_GITIGNORE_NOMATCH;
    }
    SummaGitignoreDecision decision = SUMMA_GITIGNORE_NOMATCH;
    for (size_t i = 0u; i < gi->count; ++i) {
        const SummaGitignoreRule* rule = &gi->rules[i];
        if (rule->dir_only && !is_dir) {
            continue;
        }
        if (summa_glob_match_compiled(rule->pattern, path, len)) {
            decision = rule->negated ? SUMMA_GITIGNORE_UNIGNORED : SUMMA_GITIGNORE_IGNORED;
        }
    }
    return decision;
}

bool summa_gitignore_is_ignored(const SummaGitignore* gi, const char* path, size_t len, bool is_dir) {
    if (!gi || (!path && len > 0u)) {
        return false;
    }
    while (len > 0u && path[0] == '/') {
        ++path;
        --len;
    }
    while (len > 0u && path[len - 1u] == '/') {
        is_dir = true;
        --len;
    }
    if (len == 0u) {
        return false;
    }
    /* Ancestor directory pruning: if any parent directory is ignored, descendants are ignored. */
    for (size_t i = 0u; i < len; ++i) {
        if (path[i] == '/') {
            if (summa_gitignore_check(gi, path, i, true) == SUMMA_GITIGNORE_IGNORED) {
                return true;
            }
        }
    }
    return summa_gitignore_check(gi, path, len, is_dir) == SUMMA_GITIGNORE_IGNORED;
}

#endif /* SUMMA_GLOB_IMPLEMENTATION_ONCE */
#endif /* SUMMA_GLOB_IMPLEMENTATION */
