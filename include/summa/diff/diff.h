#ifndef SUMMA_DIFF_H
#define SUMMA_DIFF_H

/*
 * summa/diff/diff.h — Zero-dependency C23 Myers/Patience diff, unified patch codec & 3-way merge
 * Single-file STB-style C23 library. No external dependencies.
 *
 * Define SUMMA_DIFF_IMPLEMENTATION in exactly one translation unit before
 * including this header.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_DIFF_OK = 0,
    SUMMA_DIFF_ERR_INVALID_ARG,
    SUMMA_DIFF_ERR_NOMEM,
    SUMMA_DIFF_ERR_PARSE,
    SUMMA_DIFF_ERR_REJECT,
} SummaDiffError;

typedef enum {
    SUMMA_DIFF_ALGO_MYERS    = 0,
    SUMMA_DIFF_ALGO_PATIENCE = 1,
} SummaDiffAlgo;

typedef enum {
    SUMMA_DIFF_EQUAL  = 0,
    SUMMA_DIFF_DELETE = 1,
    SUMMA_DIFF_INSERT = 2,
} SummaDiffOp;

typedef struct {
    SummaDiffAlgo algo;
    size_t        context_lines;
    bool          ignore_trailing_ws;
    bool          ignore_crlf;
} SummaDiffOptions;

typedef struct {
    SummaDiffOp op;
    size_t      old_line;
    size_t      new_line;
    const char* text;
    size_t      len;
    bool        has_newline;
} SummaDiffEdit;

typedef struct {
    SummaDiffEdit* edits;
    size_t         count;
    size_t         cap;
    char*          old_copy;
    char*          new_copy;
} SummaDiffScript;

typedef struct {
    size_t equal_lines;
    size_t inserted_lines;
    size_t deleted_lines;
    size_t hunk_count;
} SummaDiffStats;

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
} SummaDiffBuffer;

typedef struct {
    SummaDiffOp op;
    char*       text;
    size_t      len;
    bool        has_newline;
} SummaDiffPatchLine;

typedef struct {
    size_t              old_start;
    size_t              old_count;
    size_t              new_start;
    size_t              new_count;
    SummaDiffPatchLine* lines;
    size_t              line_count;
} SummaDiffHunk;

typedef struct {
    char*          old_label;
    char*          new_label;
    SummaDiffHunk* hunks;
    size_t         hunk_count;
} SummaDiffPatch;

typedef struct {
    SummaDiffAlgo algo;
    const char*   ours_label;
    const char*   base_label;
    const char*   theirs_label;
    bool          diff3_style;
} SummaDiffMergeOptions;

typedef struct {
    SummaDiffBuffer output;
    size_t          conflict_count;
    bool            has_conflicts;
} SummaDiffMergeResult;

/* ── API ──────────────────────────────────────────────────────────────────── */

const char*           summa_diff_error_str(SummaDiffError err);
SummaDiffOptions      summa_diff_options_default(void);
SummaDiffMergeOptions summa_diff_merge_options_default(void);

void summa_diff_buffer_free(SummaDiffBuffer* buf);
void summa_diff_script_free(SummaDiffScript* script);
void summa_diff_patch_free(SummaDiffPatch* patch);
void summa_diff_merge_result_free(SummaDiffMergeResult* res);

SummaDiffError summa_diff_lines(const char*             old_text,
                                size_t                  old_len,
                                const char*             new_text,
                                size_t                  new_len,
                                const SummaDiffOptions* opts,
                                SummaDiffScript*        out);

SummaDiffStats summa_diff_stats(const SummaDiffScript* script, size_t context_lines);

SummaDiffError summa_diff_unified(const char*             old_text,
                                  size_t                  old_len,
                                  const char*             new_text,
                                  size_t                  new_len,
                                  const char*             old_label,
                                  const char*             new_label,
                                  const SummaDiffOptions* opts,
                                  SummaDiffBuffer*        out);

SummaDiffError summa_diff_parse_patch(const char* patch_text, size_t patch_len, SummaDiffPatch* out);
SummaDiffError summa_diff_apply_patch(
    const char* orig_text, size_t orig_len, const SummaDiffPatch* patch, bool reverse, SummaDiffBuffer* out);
SummaDiffError summa_diff_apply_unified(const char*      orig_text,
                                        size_t           orig_len,
                                        const char*      patch_text,
                                        size_t           patch_len,
                                        bool             reverse,
                                        SummaDiffBuffer* out);

SummaDiffError summa_diff_merge3(const char*                  base_text,
                                 size_t                       base_len,
                                 const char*                  ours_text,
                                 size_t                       ours_len,
                                 const char*                  theirs_text,
                                 size_t                       theirs_len,
                                 const SummaDiffMergeOptions* opts,
                                 SummaDiffMergeResult*        out);

#endif /* SUMMA_DIFF_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_DIFF_IMPLEMENTATION
#ifndef SUMMA_DIFF_IMPLEMENTATION_ONCE
#define SUMMA_DIFF_IMPLEMENTATION_ONCE

#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* ── Buffer & String Helpers ──────────────────────────────────────────────── */

static bool summa_diff__buf_reserve(SummaDiffBuffer* buf, size_t add) {
    if (add > SIZE_MAX - buf->len - 1u) {
        return false;
    }
    size_t needed = buf->len + add + 1u;
    if (needed <= buf->cap) {
        return true;
    }
    size_t new_cap = buf->cap == 0u ? 256u : buf->cap;
    while (new_cap < needed) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = needed;
            break;
        }
        new_cap *= 2u;
    }
    char* next = (char*)realloc(buf->data, new_cap);
    if (!next) {
        return false;
    }
    buf->data = next;
    buf->cap  = new_cap;
    return true;
}

static bool summa_diff__buf_append(SummaDiffBuffer* buf, const char* s, size_t len) {
    if (!summa_diff__buf_reserve(buf, len)) {
        return false;
    }
    if (len > 0u) {
        memcpy(buf->data + buf->len, s, len);
        buf->len += len;
    }
    buf->data[buf->len] = '\0';
    return true;
}

static bool summa_diff__buf_append_cstr(SummaDiffBuffer* buf, const char* s) {
    return summa_diff__buf_append(buf, s, strlen(s));
}

static bool summa_diff__buf_append_char(SummaDiffBuffer* buf, char ch) {
    return summa_diff__buf_append(buf, &ch, 1u);
}

static bool summa_diff__buf_append_usize(SummaDiffBuffer* buf, size_t val) {
    char   tmp[32];
    size_t n = 0u;
    if (val == 0u) {
        return summa_diff__buf_append_char(buf, '0');
    }
    while (val > 0u) {
        tmp[n++] = (char)('0' + (val % 10u));
        val /= 10u;
    }
    char rev[32];
    for (size_t i = 0u; i < n; ++i) {
        rev[i] = tmp[n - 1u - i];
    }
    return summa_diff__buf_append(buf, rev, n);
}

static char* summa_diff__strndup(const char* s, size_t n) {
    char* copy = (char*)malloc(n + 1u);
    if (!copy) {
        return nullptr;
    }
    if (n > 0u) {
        memcpy(copy, s, n);
    }
    copy[n] = '\0';
    return copy;
}

/* ── Line Table ───────────────────────────────────────────────────────────── */

typedef struct {
    const char* text;
    size_t      len;
    size_t      cmp_len;
    uint64_t    hash;
    bool        has_newline;
} SummaDiffLine;

typedef struct {
    SummaDiffLine* items;
    size_t         count;
    size_t         cap;
} SummaDiffLineList;

static size_t summa_diff__cmp_len(const char* text, size_t len, bool ignore_crlf, bool ignore_trailing_ws) {
    size_t n = len;
    if (ignore_crlf && n > 0u && text[n - 1u] == '\r') {
        --n;
    }
    if (ignore_trailing_ws) {
        while (n > 0u && (text[n - 1u] == ' ' || text[n - 1u] == '\t' || (ignore_crlf && text[n - 1u] == '\r'))) {
            --n;
        }
    }
    return n;
}

static uint64_t summa_diff__hash_bytes(const char* s, size_t len) {
    uint64_t h = UINT64_C(14695981039346656037);
    for (size_t i = 0u; i < len; ++i) {
        h ^= (uint64_t)(unsigned char)s[i];
        h *= UINT64_C(1099511628211);
    }
    return h;
}

static bool summa_diff__lines_eq(const SummaDiffLine* a, const SummaDiffLine* b) {
    return a->has_newline == b->has_newline && a->hash == b->hash && a->cmp_len == b->cmp_len &&
           (a->cmp_len == 0u || memcmp(a->text, b->text, a->cmp_len) == 0);
}

static bool summa_diff__split_lines(
    const char* text, size_t len, bool ignore_crlf, bool ignore_trailing_ws, SummaDiffLineList* out) {
    memset(out, 0, sizeof(*out));
    if (len == 0u) {
        return true;
    }
    size_t pos = 0u;
    while (pos < len) {
        const char* nl     = (const char*)memchr(text + pos, '\n', len - pos);
        size_t      ln_len = nl ? (size_t)(nl - (text + pos)) : (len - pos);
        bool        has_nl = (nl != nullptr);

        if (out->count == out->cap) {
            size_t new_cap = out->cap == 0u ? 16u : out->cap * 2u;
            if (new_cap > SIZE_MAX / sizeof(SummaDiffLine)) {
                free(out->items);
                memset(out, 0, sizeof(*out));
                return false;
            }
            SummaDiffLine* next = (SummaDiffLine*)realloc(out->items, new_cap * sizeof(SummaDiffLine));
            if (!next) {
                free(out->items);
                memset(out, 0, sizeof(*out));
                return false;
            }
            out->items = next;
            out->cap   = new_cap;
        }
        size_t clen              = summa_diff__cmp_len(text + pos, ln_len, ignore_crlf, ignore_trailing_ws);
        out->items[out->count++] = (SummaDiffLine){
            .text        = text + pos,
            .len         = ln_len,
            .cmp_len     = clen,
            .hash        = summa_diff__hash_bytes(text + pos, clen),
            .has_newline = has_nl,
        };
        pos += ln_len + (has_nl ? 1u : 0u);
    }
    return true;
}

static void summa_diff__line_list_free(SummaDiffLineList* list) {
    free(list->items);
    memset(list, 0, sizeof(*list));
}

static bool summa_diff__append_line_buf(SummaDiffBuffer* buf, const SummaDiffLine* line) {
    if (!summa_diff__buf_append(buf, line->text, line->len)) {
        return false;
    }
    if (line->has_newline && !summa_diff__buf_append_char(buf, '\n')) {
        return false;
    }
    return true;
}

/* ── Edit Script Builder ──────────────────────────────────────────────────── */

static bool
summa_diff__script_push(SummaDiffScript* sc, SummaDiffOp op, const SummaDiffLine* line, size_t oi, size_t ni) {
    if (sc->count == sc->cap) {
        size_t new_cap = sc->cap == 0u ? 32u : sc->cap * 2u;
        if (new_cap > SIZE_MAX / sizeof(SummaDiffEdit)) {
            return false;
        }
        SummaDiffEdit* next = (SummaDiffEdit*)realloc(sc->edits, new_cap * sizeof(SummaDiffEdit));
        if (!next) {
            return false;
        }
        sc->edits = next;
        sc->cap   = new_cap;
    }
    sc->edits[sc->count++] = (SummaDiffEdit){
        .op          = op,
        .old_line    = oi,
        .new_line    = ni,
        .text        = line->text,
        .len         = line->len,
        .has_newline = line->has_newline,
    };
    return true;
}

/* ── Linear-Space Myers (Hirschberg Divide & Conquer) ─────────────────────── */

typedef struct {
    const SummaDiffLine* a;
    const SummaDiffLine* b;
    ptrdiff_t*           vf;
    ptrdiff_t*           vb;
    ptrdiff_t            v_off;
    SummaDiffScript*     out;
} SummaDiffCtx;

typedef struct {
    size_t x0;
    size_t y0;
    size_t x1;
    size_t y1;
} SummaDiffSnake;

static bool summa_diff__find_middle_snake(
    const SummaDiffCtx* ctx, size_t a0, size_t a1, size_t b0, size_t b1, SummaDiffSnake* out) {
    ptrdiff_t  n     = (ptrdiff_t)(a1 - a0);
    ptrdiff_t  m     = (ptrdiff_t)(b1 - b0);
    ptrdiff_t  delta = n - m;
    bool       odd   = (delta & 1) != 0;
    ptrdiff_t  max_d = (n + m + 1) / 2;
    ptrdiff_t* vf    = ctx->vf;
    ptrdiff_t* vb    = ctx->vb;
    ptrdiff_t  off   = ctx->v_off;

    vf[off + 1] = 0;
    vb[off + 1] = 0;

    for (ptrdiff_t d = 0; d <= max_d; ++d) {
        /* Forward search */
        for (ptrdiff_t k = -d; k <= d; k += 2) {
            ptrdiff_t x;
            if (k == -d || (k != d && vf[off + k - 1] < vf[off + k + 1])) {
                x = vf[off + k + 1];
            } else {
                x = vf[off + k - 1] + 1;
            }
            ptrdiff_t y  = x - k;
            ptrdiff_t x0 = x;
            ptrdiff_t y0 = y;
            while (x < n && y < m && summa_diff__lines_eq(&ctx->a[a0 + (size_t)x], &ctx->b[b0 + (size_t)y])) {
                ++x;
                ++y;
            }
            vf[off + k] = x;

            if (odd) {
                ptrdiff_t c = delta - k;
                if (c >= -(d - 1) && c <= (d - 1)) {
                    ptrdiff_t u = vb[off + c];
                    if (x + u >= n) {
                        *out = (SummaDiffSnake){
                            .x0 = (size_t)x0,
                            .y0 = (size_t)y0,
                            .x1 = (size_t)x,
                            .y1 = (size_t)y,
                        };
                        return true;
                    }
                }
            }
        }

        /* Backward search */
        for (ptrdiff_t c = -d; c <= d; c += 2) {
            ptrdiff_t u;
            if (c == -d || (c != d && vb[off + c - 1] < vb[off + c + 1])) {
                u = vb[off + c + 1];
            } else {
                u = vb[off + c - 1] + 1;
            }
            ptrdiff_t v  = u - c;
            ptrdiff_t u0 = u;
            ptrdiff_t v0 = v;
            while (u < n && v < m &&
                   summa_diff__lines_eq(&ctx->a[a0 + (size_t)(n - 1 - u)], &ctx->b[b0 + (size_t)(m - 1 - v)])) {
                ++u;
                ++v;
            }
            vb[off + c] = u;

            if (!odd) {
                ptrdiff_t k = delta - c;
                if (k >= -d && k <= d) {
                    ptrdiff_t x = vf[off + k];
                    if (x + u >= n) {
                        *out = (SummaDiffSnake){
                            .x0 = (size_t)(n - u),
                            .y0 = (size_t)(m - v),
                            .x1 = (size_t)(n - u0),
                            .y1 = (size_t)(m - v0),
                        };
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

static bool summa_diff__myers_rec(SummaDiffCtx* ctx, size_t a0, size_t a1, size_t b0, size_t b1) {
    /* Trim common prefix */
    while (a0 < a1 && b0 < b1 && summa_diff__lines_eq(&ctx->a[a0], &ctx->b[b0])) {
        if (!summa_diff__script_push(ctx->out, SUMMA_DIFF_EQUAL, &ctx->a[a0], a0 + 1u, b0 + 1u)) {
            return false;
        }
        ++a0;
        ++b0;
    }

    /* Trim common suffix (emit after middle recursion) */
    size_t suffix = 0u;
    while (a1 - suffix > a0 && b1 - suffix > b0 &&
           summa_diff__lines_eq(&ctx->a[a1 - suffix - 1u], &ctx->b[b1 - suffix - 1u])) {
        ++suffix;
    }
    size_t ma1 = a1 - suffix;
    size_t mb1 = b1 - suffix;

    if (a0 == ma1) {
        for (size_t j = b0; j < mb1; ++j) {
            if (!summa_diff__script_push(ctx->out, SUMMA_DIFF_INSERT, &ctx->b[j], 0u, j + 1u)) {
                return false;
            }
        }
    } else if (b0 == mb1) {
        for (size_t i = a0; i < ma1; ++i) {
            if (!summa_diff__script_push(ctx->out, SUMMA_DIFF_DELETE, &ctx->a[i], i + 1u, 0u)) {
                return false;
            }
        }
    } else {
        SummaDiffSnake s;
        if (!summa_diff__find_middle_snake(ctx, a0, ma1, b0, mb1, &s)) {
            return false;
        }
        size_t n = ma1 - a0;
        size_t m = mb1 - b0;
        if (s.x0 == 0u && s.y0 == 0u && s.x1 == n && s.y1 == m) {
            for (size_t k = 0u; k < s.x1; ++k) {
                if (!summa_diff__script_push(ctx->out, SUMMA_DIFF_EQUAL, &ctx->a[a0 + k], a0 + k + 1u, b0 + k + 1u)) {
                    return false;
                }
            }
        } else {
            if (!summa_diff__myers_rec(ctx, a0, a0 + s.x0, b0, b0 + s.y0)) {
                return false;
            }
            for (size_t k = s.x0; k < s.x1; ++k) {
                size_t dy = s.y0 + (k - s.x0);
                if (!summa_diff__script_push(ctx->out, SUMMA_DIFF_EQUAL, &ctx->a[a0 + k], a0 + k + 1u, b0 + dy + 1u)) {
                    return false;
                }
            }
            if (!summa_diff__myers_rec(ctx, a0 + s.x1, ma1, b0 + s.y1, mb1)) {
                return false;
            }
        }
    }

    for (size_t k = 0u; k < suffix; ++k) {
        size_t ai = ma1 + k;
        size_t bi = mb1 + k;
        if (!summa_diff__script_push(ctx->out, SUMMA_DIFF_EQUAL, &ctx->a[ai], ai + 1u, bi + 1u)) {
            return false;
        }
    }
    return true;
}

/* ── Patience Diff ────────────────────────────────────────────────────────── */

typedef struct {
    uint64_t    hash;
    size_t      cmp_len;
    const char* text;
    size_t      a_idx;
    size_t      b_idx;
    size_t      a_count;
    size_t      b_count;
    bool        has_newline;
    bool        used;
} SummaDiffPatSlot;

typedef struct {
    size_t a_idx;
    size_t b_idx;
} SummaDiffAnchor;

static bool summa_diff__patience_slot_match(const SummaDiffPatSlot* s, const SummaDiffLine* ln) {
    return s->has_newline == ln->has_newline && s->hash == ln->hash && s->cmp_len == ln->cmp_len &&
           (s->cmp_len == 0u || memcmp(s->text, ln->text, s->cmp_len) == 0);
}

static bool summa_diff__patience_anchors(const SummaDiffCtx* ctx,
                                         size_t              a0,
                                         size_t              a1,
                                         size_t              b0,
                                         size_t              b1,
                                         SummaDiffAnchor**   out_anchors,
                                         size_t*             out_n) {
    *out_anchors = nullptr;
    *out_n       = 0u;
    size_t na    = a1 - a0;
    size_t nb    = b1 - b0;
    if (na == 0u || nb == 0u) {
        return true;
    }

    size_t cap = 16u;
    while (cap < (na + nb) * 2u) {
        if (cap > SIZE_MAX / 2u) {
            return false;
        }
        cap *= 2u;
    }
    SummaDiffPatSlot* slots = (SummaDiffPatSlot*)calloc(cap, sizeof(SummaDiffPatSlot));
    if (!slots) {
        return false;
    }
    size_t mask = cap - 1u;

    for (size_t i = a0; i < a1; ++i) {
        const SummaDiffLine* ln = &ctx->a[i];
        size_t               h  = (size_t)ln->hash & mask;
        while (slots[h].used && !summa_diff__patience_slot_match(&slots[h], ln)) {
            h = (h + 1u) & mask;
        }
        if (!slots[h].used) {
            slots[h] = (SummaDiffPatSlot){
                .hash        = ln->hash,
                .cmp_len     = ln->cmp_len,
                .text        = ln->text,
                .a_idx       = i,
                .a_count     = 1u,
                .has_newline = ln->has_newline,
                .used        = true,
            };
        } else {
            slots[h].a_count++;
        }
    }

    for (size_t j = b0; j < b1; ++j) {
        const SummaDiffLine* ln = &ctx->b[j];
        size_t               h  = (size_t)ln->hash & mask;
        while (slots[h].used && !summa_diff__patience_slot_match(&slots[h], ln)) {
            h = (h + 1u) & mask;
        }
        if (slots[h].used) {
            if (slots[h].b_count == 0u) {
                slots[h].b_idx = j;
            }
            slots[h].b_count++;
        }
    }

    SummaDiffAnchor* cand  = nullptr;
    size_t           ncand = 0u;
    for (size_t i = a0; i < a1; ++i) {
        const SummaDiffLine* ln = &ctx->a[i];
        size_t               h  = (size_t)ln->hash & mask;
        while (slots[h].used && !summa_diff__patience_slot_match(&slots[h], ln)) {
            h = (h + 1u) & mask;
        }
        if (slots[h].used && slots[h].a_count == 1u && slots[h].b_count == 1u) {
            if (!cand) {
                cand = (SummaDiffAnchor*)malloc(na * sizeof(SummaDiffAnchor));
                if (!cand) {
                    free(slots);
                    return false;
                }
            }
            cand[ncand++] = (SummaDiffAnchor){.a_idx = slots[h].a_idx, .b_idx = slots[h].b_idx};
        }
    }
    free(slots);

    if (ncand == 0u) {
        free(cand);
        return true;
    }

    /* Patience LIS on b_idx */
    size_t* tails = (size_t*)malloc(ncand * sizeof(size_t));
    size_t* prev  = (size_t*)malloc(ncand * sizeof(size_t));
    if (!tails || !prev) {
        free(tails);
        free(prev);
        free(cand);
        return false;
    }

    size_t ntails = 0u;
    for (size_t i = 0u; i < ncand; ++i) {
        size_t lo = 0u;
        size_t hi = ntails;
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2u;
            if (cand[tails[mid]].b_idx < cand[i].b_idx) {
                lo = mid + 1u;
            } else {
                hi = mid;
            }
        }
        prev[i]   = (lo > 0u) ? tails[lo - 1u] : SIZE_MAX;
        tails[lo] = i;
        if (lo == ntails) {
            ++ntails;
        }
    }

    SummaDiffAnchor* lis = (SummaDiffAnchor*)malloc(ntails * sizeof(SummaDiffAnchor));
    if (!lis) {
        free(tails);
        free(prev);
        free(cand);
        return false;
    }
    size_t idx = tails[ntails - 1u];
    for (size_t k = ntails; k > 0u; --k) {
        lis[k - 1u] = cand[idx];
        idx         = prev[idx];
    }

    free(tails);
    free(prev);
    free(cand);
    *out_anchors = lis;
    *out_n       = ntails;
    return true;
}

static bool summa_diff__patience_rec(SummaDiffCtx* ctx, size_t a0, size_t a1, size_t b0, size_t b1) {
    while (a0 < a1 && b0 < b1 && summa_diff__lines_eq(&ctx->a[a0], &ctx->b[b0])) {
        if (!summa_diff__script_push(ctx->out, SUMMA_DIFF_EQUAL, &ctx->a[a0], a0 + 1u, b0 + 1u)) {
            return false;
        }
        ++a0;
        ++b0;
    }
    size_t suffix = 0u;
    while (a1 - suffix > a0 && b1 - suffix > b0 &&
           summa_diff__lines_eq(&ctx->a[a1 - suffix - 1u], &ctx->b[b1 - suffix - 1u])) {
        ++suffix;
    }
    size_t ma1 = a1 - suffix;
    size_t mb1 = b1 - suffix;

    if (a0 == ma1) {
        for (size_t j = b0; j < mb1; ++j) {
            if (!summa_diff__script_push(ctx->out, SUMMA_DIFF_INSERT, &ctx->b[j], 0u, j + 1u)) {
                return false;
            }
        }
    } else if (b0 == mb1) {
        for (size_t i = a0; i < ma1; ++i) {
            if (!summa_diff__script_push(ctx->out, SUMMA_DIFF_DELETE, &ctx->a[i], i + 1u, 0u)) {
                return false;
            }
        }
    } else {
        SummaDiffAnchor* anchors = nullptr;
        size_t           nanc    = 0u;
        if (!summa_diff__patience_anchors(ctx, a0, ma1, b0, mb1, &anchors, &nanc)) {
            return false;
        }
        if (nanc == 0u) {
            if (!summa_diff__myers_rec(ctx, a0, ma1, b0, mb1)) {
                return false;
            }
        } else {
            size_t ca = a0;
            size_t cb = b0;
            for (size_t k = 0u; k < nanc; ++k) {
                if (!summa_diff__patience_rec(ctx, ca, anchors[k].a_idx, cb, anchors[k].b_idx)) {
                    free(anchors);
                    return false;
                }
                if (!summa_diff__script_push(ctx->out,
                                             SUMMA_DIFF_EQUAL,
                                             &ctx->a[anchors[k].a_idx],
                                             anchors[k].a_idx + 1u,
                                             anchors[k].b_idx + 1u)) {
                    free(anchors);
                    return false;
                }
                ca = anchors[k].a_idx + 1u;
                cb = anchors[k].b_idx + 1u;
            }
            bool ok = summa_diff__patience_rec(ctx, ca, ma1, cb, mb1);
            free(anchors);
            if (!ok) {
                return false;
            }
        }
    }

    for (size_t k = 0u; k < suffix; ++k) {
        size_t ai = ma1 + k;
        size_t bi = mb1 + k;
        if (!summa_diff__script_push(ctx->out, SUMMA_DIFF_EQUAL, &ctx->a[ai], ai + 1u, bi + 1u)) {
            return false;
        }
    }
    return true;
}

/* ── Public Lifecycle & Defaults ──────────────────────────────────────────── */

const char* summa_diff_error_str(SummaDiffError err) {
    switch (err) {
    case SUMMA_DIFF_OK:
        return "ok";
    case SUMMA_DIFF_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_DIFF_ERR_NOMEM:
        return "out of memory";
    case SUMMA_DIFF_ERR_PARSE:
        return "invalid unified patch";
    case SUMMA_DIFF_ERR_REJECT:
        return "patch hunk failed to apply";
    }
    return "unknown diff error";
}

SummaDiffOptions summa_diff_options_default(void) {
    return (SummaDiffOptions){
        .algo               = SUMMA_DIFF_ALGO_MYERS,
        .context_lines      = 3u,
        .ignore_trailing_ws = false,
        .ignore_crlf        = false,
    };
}

SummaDiffMergeOptions summa_diff_merge_options_default(void) {
    return (SummaDiffMergeOptions){
        .algo         = SUMMA_DIFF_ALGO_MYERS,
        .ours_label   = "ours",
        .base_label   = "base",
        .theirs_label = "theirs",
        .diff3_style  = false,
    };
}

void summa_diff_buffer_free(SummaDiffBuffer* buf) {
    if (!buf) {
        return;
    }
    free(buf->data);
    memset(buf, 0, sizeof(*buf));
}

void summa_diff_script_free(SummaDiffScript* script) {
    if (!script) {
        return;
    }
    free(script->edits);
    free(script->old_copy);
    free(script->new_copy);
    memset(script, 0, sizeof(*script));
}

void summa_diff_patch_free(SummaDiffPatch* patch) {
    if (!patch) {
        return;
    }
    free(patch->old_label);
    free(patch->new_label);
    for (size_t i = 0u; i < patch->hunk_count; ++i) {
        SummaDiffHunk* h = &patch->hunks[i];
        for (size_t j = 0u; j < h->line_count; ++j) {
            free(h->lines[j].text);
        }
        free(h->lines);
    }
    free(patch->hunks);
    memset(patch, 0, sizeof(*patch));
}

void summa_diff_merge_result_free(SummaDiffMergeResult* res) {
    if (!res) {
        return;
    }
    summa_diff_buffer_free(&res->output);
    res->conflict_count = 0u;
    res->has_conflicts  = false;
}

/* ── Diff Computation ─────────────────────────────────────────────────────── */

SummaDiffError summa_diff_lines(const char*             old_text,
                                size_t                  old_len,
                                const char*             new_text,
                                size_t                  new_len,
                                const SummaDiffOptions* opts,
                                SummaDiffScript*        out) {
    if ((!old_text && old_len > 0u) || (!new_text && new_len > 0u) || !out) {
        return SUMMA_DIFF_ERR_INVALID_ARG;
    }
    SummaDiffOptions eff = opts ? *opts : summa_diff_options_default();
    SummaDiffScript  sc;
    memset(&sc, 0, sizeof(sc));

    sc.old_copy = summa_diff__strndup(old_text ? old_text : "", old_len);
    sc.new_copy = summa_diff__strndup(new_text ? new_text : "", new_len);
    if (!sc.old_copy || !sc.new_copy) {
        summa_diff_script_free(&sc);
        return SUMMA_DIFF_ERR_NOMEM;
    }

    SummaDiffLineList a_lines = {0};
    SummaDiffLineList b_lines = {0};
    if (!summa_diff__split_lines(sc.old_copy, old_len, eff.ignore_crlf, eff.ignore_trailing_ws, &a_lines) ||
        !summa_diff__split_lines(sc.new_copy, new_len, eff.ignore_crlf, eff.ignore_trailing_ws, &b_lines)) {
        summa_diff__line_list_free(&a_lines);
        summa_diff__line_list_free(&b_lines);
        summa_diff_script_free(&sc);
        return SUMMA_DIFF_ERR_NOMEM;
    }

    size_t v_len = 2u * (a_lines.count + b_lines.count) + 5u;
    if (v_len > SIZE_MAX / sizeof(ptrdiff_t)) {
        summa_diff__line_list_free(&a_lines);
        summa_diff__line_list_free(&b_lines);
        summa_diff_script_free(&sc);
        return SUMMA_DIFF_ERR_NOMEM;
    }
    ptrdiff_t* vf = (ptrdiff_t*)calloc(v_len, sizeof(ptrdiff_t));
    ptrdiff_t* vb = (ptrdiff_t*)calloc(v_len, sizeof(ptrdiff_t));
    if (!vf || !vb) {
        free(vf);
        free(vb);
        summa_diff__line_list_free(&a_lines);
        summa_diff__line_list_free(&b_lines);
        summa_diff_script_free(&sc);
        return SUMMA_DIFF_ERR_NOMEM;
    }

    SummaDiffCtx ctx = {
        .a     = a_lines.items,
        .b     = b_lines.items,
        .vf    = vf,
        .vb    = vb,
        .v_off = (ptrdiff_t)(a_lines.count + b_lines.count + 2u),
        .out   = &sc,
    };

    bool ok = (eff.algo == SUMMA_DIFF_ALGO_PATIENCE)
                  ? summa_diff__patience_rec(&ctx, 0u, a_lines.count, 0u, b_lines.count)
                  : summa_diff__myers_rec(&ctx, 0u, a_lines.count, 0u, b_lines.count);

    free(vf);
    free(vb);
    summa_diff__line_list_free(&a_lines);
    summa_diff__line_list_free(&b_lines);

    if (!ok) {
        summa_diff_script_free(&sc);
        return SUMMA_DIFF_ERR_NOMEM;
    }
    *out = sc;
    return SUMMA_DIFF_OK;
}

/* ── Stats & Unified Diff Formatting ──────────────────────────────────────── */

typedef struct {
    size_t start;
    size_t end;
} SummaDiffSpan;

static size_t summa_diff__collect_hunks(const SummaDiffScript* sc, size_t ctx_lines, SummaDiffSpan** out_spans) {
    if (out_spans) {
        *out_spans = nullptr;
    }
    size_t         count = 0u;
    size_t         cap   = 0u;
    SummaDiffSpan* spans = nullptr;

    size_t i = 0u;
    while (i < sc->count) {
        if (sc->edits[i].op == SUMMA_DIFF_EQUAL) {
            ++i;
            continue;
        }
        size_t h_start = i > ctx_lines ? (i - ctx_lines) : 0u;
        size_t last_ch = i;
        ++i;
        while (i < sc->count) {
            if (sc->edits[i].op != SUMMA_DIFF_EQUAL) {
                last_ch = i;
                ++i;
            } else {
                size_t gap_end = i;
                while (gap_end < sc->count && sc->edits[gap_end].op == SUMMA_DIFF_EQUAL) {
                    ++gap_end;
                }
                if (gap_end < sc->count && (gap_end - i) <= ctx_lines * 2u) {
                    last_ch = gap_end;
                    i       = gap_end + 1u;
                } else {
                    break;
                }
            }
        }
        size_t h_end = (last_ch + 1u + ctx_lines <= sc->count) ? (last_ch + 1u + ctx_lines) : sc->count;
        if (out_spans) {
            if (count == cap) {
                size_t         new_cap = cap == 0u ? 8u : cap * 2u;
                SummaDiffSpan* next    = (SummaDiffSpan*)realloc(spans, new_cap * sizeof(SummaDiffSpan));
                if (!next) {
                    free(spans);
                    return 0u;
                }
                spans = next;
                cap   = new_cap;
            }
            spans[count] = (SummaDiffSpan){.start = h_start, .end = h_end};
        }
        ++count;
        i = h_end;
    }
    if (out_spans) {
        *out_spans = spans;
    }
    return count;
}

SummaDiffStats summa_diff_stats(const SummaDiffScript* script, size_t context_lines) {
    SummaDiffStats st = {0};
    if (!script) {
        return st;
    }
    for (size_t i = 0u; i < script->count; ++i) {
        switch (script->edits[i].op) {
        case SUMMA_DIFF_EQUAL:
            st.equal_lines++;
            break;
        case SUMMA_DIFF_DELETE:
            st.deleted_lines++;
            break;
        case SUMMA_DIFF_INSERT:
            st.inserted_lines++;
            break;
        }
    }
    st.hunk_count = summa_diff__collect_hunks(script, context_lines, nullptr);
    return st;
}

SummaDiffError summa_diff_unified(const char*             old_text,
                                  size_t                  old_len,
                                  const char*             new_text,
                                  size_t                  new_len,
                                  const char*             old_label,
                                  const char*             new_label,
                                  const SummaDiffOptions* opts,
                                  SummaDiffBuffer*        out) {
    if ((!old_text && old_len > 0u) || (!new_text && new_len > 0u) || !out) {
        return SUMMA_DIFF_ERR_INVALID_ARG;
    }
    SummaDiffOptions eff = opts ? *opts : summa_diff_options_default();
    SummaDiffScript  sc;
    SummaDiffError   err = summa_diff_lines(old_text, old_len, new_text, new_len, &eff, &sc);
    if (err != SUMMA_DIFF_OK) {
        return err;
    }

    SummaDiffBuffer buf = {0};
    if (!summa_diff__buf_append(&buf, "", 0u)) {
        summa_diff_script_free(&sc);
        return SUMMA_DIFF_ERR_NOMEM;
    }

    SummaDiffSpan* hunks = nullptr;
    size_t         nhunk = summa_diff__collect_hunks(&sc, eff.context_lines, &hunks);
    if (nhunk == 0u) {
        free(hunks);
        summa_diff_script_free(&sc);
        *out = buf;
        return SUMMA_DIFF_OK;
    }

    const char* ol = old_label ? old_label : "a";
    const char* nl = new_label ? new_label : "b";
    if (!summa_diff__buf_append_cstr(&buf, "--- ") || !summa_diff__buf_append_cstr(&buf, ol) ||
        !summa_diff__buf_append_char(&buf, '\n') || !summa_diff__buf_append_cstr(&buf, "+++ ") ||
        !summa_diff__buf_append_cstr(&buf, nl) || !summa_diff__buf_append_char(&buf, '\n')) {
        free(hunks);
        summa_diff_buffer_free(&buf);
        summa_diff_script_free(&sc);
        return SUMMA_DIFF_ERR_NOMEM;
    }

    for (size_t hi = 0u; hi < nhunk; ++hi) {
        size_t s = hunks[hi].start;
        size_t e = hunks[hi].end;

        size_t old_before = 0u;
        size_t new_before = 0u;
        for (size_t k = 0u; k < s; ++k) {
            if (sc.edits[k].op != SUMMA_DIFF_INSERT) {
                ++old_before;
            }
            if (sc.edits[k].op != SUMMA_DIFF_DELETE) {
                ++new_before;
            }
        }
        size_t old_count = 0u;
        size_t new_count = 0u;
        for (size_t k = s; k < e; ++k) {
            if (sc.edits[k].op != SUMMA_DIFF_INSERT) {
                ++old_count;
            }
            if (sc.edits[k].op != SUMMA_DIFF_DELETE) {
                ++new_count;
            }
        }
        size_t old_start = old_count == 0u ? old_before : (old_before + 1u);
        size_t new_start = new_count == 0u ? new_before : (new_before + 1u);

        bool ok = summa_diff__buf_append_cstr(&buf, "@@ -") && summa_diff__buf_append_usize(&buf, old_start);
        if (ok && old_count != 1u) {
            ok = summa_diff__buf_append_char(&buf, ',') && summa_diff__buf_append_usize(&buf, old_count);
        }
        ok = ok && summa_diff__buf_append_cstr(&buf, " +") && summa_diff__buf_append_usize(&buf, new_start);
        if (ok && new_count != 1u) {
            ok = summa_diff__buf_append_char(&buf, ',') && summa_diff__buf_append_usize(&buf, new_count);
        }
        ok = ok && summa_diff__buf_append_cstr(&buf, " @@\n");
        if (!ok) {
            free(hunks);
            summa_diff_buffer_free(&buf);
            summa_diff_script_free(&sc);
            return SUMMA_DIFF_ERR_NOMEM;
        }

        for (size_t k = s; k < e; ++k) {
            const SummaDiffEdit* ed  = &sc.edits[k];
            char                 pfx = (ed->op == SUMMA_DIFF_EQUAL) ? ' ' : (ed->op == SUMMA_DIFF_DELETE ? '-' : '+');
            if (!summa_diff__buf_append_char(&buf, pfx) || !summa_diff__buf_append(&buf, ed->text, ed->len) ||
                !summa_diff__buf_append_char(&buf, '\n')) {
                free(hunks);
                summa_diff_buffer_free(&buf);
                summa_diff_script_free(&sc);
                return SUMMA_DIFF_ERR_NOMEM;
            }
            if (!ed->has_newline && !summa_diff__buf_append_cstr(&buf, "\\ No newline at end of file\n")) {
                free(hunks);
                summa_diff_buffer_free(&buf);
                summa_diff_script_free(&sc);
                return SUMMA_DIFF_ERR_NOMEM;
            }
        }
    }

    free(hunks);
    summa_diff_script_free(&sc);
    *out = buf;
    return SUMMA_DIFF_OK;
}

/* ── Unified Patch Parsing & Application ──────────────────────────────────── */

static bool summa_diff__parse_range(const char** pp, const char* end, size_t* out_start, size_t* out_count) {
    const char* p = *pp;
    if (p >= end || *p < '0' || *p > '9') {
        return false;
    }
    size_t start = 0u;
    while (p < end && *p >= '0' && *p <= '9') {
        size_t d = (size_t)(*p - '0');
        if (start > (SIZE_MAX - d) / 10u) {
            return false;
        }
        start = start * 10u + d;
        ++p;
    }
    size_t count = 1u;
    if (p < end && *p == ',') {
        ++p;
        if (p >= end || *p < '0' || *p > '9') {
            return false;
        }
        count = 0u;
        while (p < end && *p >= '0' && *p <= '9') {
            size_t d = (size_t)(*p - '0');
            if (count > (SIZE_MAX - d) / 10u) {
                return false;
            }
            count = count * 10u + d;
            ++p;
        }
    }
    *out_start = start;
    *out_count = count;
    *pp        = p;
    return true;
}

static bool summa_diff__parse_hunk_header(const char* line, size_t len, SummaDiffHunk* out) {
    if (len < 9u || memcmp(line, "@@ -", 4u) != 0) {
        return false;
    }
    const char* p   = line + 4u;
    const char* end = line + len;
    size_t      os = 0u, oc = 0u, ns = 0u, nc = 0u;
    if (!summa_diff__parse_range(&p, end, &os, &oc)) {
        return false;
    }
    if (p + 2 > end || p[0] != ' ' || p[1] != '+') {
        return false;
    }
    p += 2;
    if (!summa_diff__parse_range(&p, end, &ns, &nc)) {
        return false;
    }
    if (p + 3 > end || p[0] != ' ' || p[1] != '@' || p[2] != '@') {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->old_start = os;
    out->old_count = oc;
    out->new_start = ns;
    out->new_count = nc;
    return true;
}

SummaDiffError summa_diff_parse_patch(const char* patch_text, size_t patch_len, SummaDiffPatch* out) {
    if ((!patch_text && patch_len > 0u) || !out) {
        return SUMMA_DIFF_ERR_INVALID_ARG;
    }
    SummaDiffPatch patch;
    memset(&patch, 0, sizeof(patch));
    SummaDiffLineList lines = {0};
    if (!summa_diff__split_lines(patch_text ? patch_text : "", patch_len, false, false, &lines)) {
        return SUMMA_DIFF_ERR_NOMEM;
    }

    size_t i = 0u;
    while (i < lines.count) {
        const SummaDiffLine* ln = &lines.items[i];
        if (ln->len >= 4u && memcmp(ln->text, "--- ", 4u) == 0 && !patch.old_label) {
            patch.old_label = summa_diff__strndup(ln->text + 4u, ln->len - 4u);
            if (!patch.old_label) {
                summa_diff__line_list_free(&lines);
                summa_diff_patch_free(&patch);
                return SUMMA_DIFF_ERR_NOMEM;
            }
            ++i;
            continue;
        }
        if (ln->len >= 4u && memcmp(ln->text, "+++ ", 4u) == 0 && !patch.new_label) {
            patch.new_label = summa_diff__strndup(ln->text + 4u, ln->len - 4u);
            if (!patch.new_label) {
                summa_diff__line_list_free(&lines);
                summa_diff_patch_free(&patch);
                return SUMMA_DIFF_ERR_NOMEM;
            }
            ++i;
            continue;
        }
        if (ln->len >= 2u && memcmp(ln->text, "@@", 2u) == 0) {
            SummaDiffHunk h;
            if (!summa_diff__parse_hunk_header(ln->text, ln->len, &h)) {
                summa_diff__line_list_free(&lines);
                summa_diff_patch_free(&patch);
                return SUMMA_DIFF_ERR_PARSE;
            }
            ++i;

            size_t cap   = 0u;
            size_t old_n = 0u;
            size_t new_n = 0u;
            while (i < lines.count && (old_n < h.old_count || new_n < h.new_count ||
                                       (lines.items[i].len > 0u && lines.items[i].text[0] == '\\'))) {
                const SummaDiffLine* bl = &lines.items[i];
                if (bl->len > 0u && bl->text[0] == '\\') {
                    if (h.line_count > 0u) {
                        h.lines[h.line_count - 1u].has_newline = false;
                    }
                    ++i;
                    continue;
                }
                if (bl->len == 0u || (bl->text[0] != ' ' && bl->text[0] != '-' && bl->text[0] != '+')) {
                    for (size_t j = 0u; j < h.line_count; ++j) {
                        free(h.lines[j].text);
                    }
                    free(h.lines);
                    summa_diff__line_list_free(&lines);
                    summa_diff_patch_free(&patch);
                    return SUMMA_DIFF_ERR_PARSE;
                }
                SummaDiffOp op = bl->text[0] == ' ' ? SUMMA_DIFF_EQUAL
                                                    : (bl->text[0] == '-' ? SUMMA_DIFF_DELETE : SUMMA_DIFF_INSERT);
                if (op != SUMMA_DIFF_INSERT) {
                    ++old_n;
                }
                if (op != SUMMA_DIFF_DELETE) {
                    ++new_n;
                }
                if (h.line_count == cap) {
                    size_t              new_cap = cap == 0u ? 16u : cap * 2u;
                    SummaDiffPatchLine* next =
                        (SummaDiffPatchLine*)realloc(h.lines, new_cap * sizeof(SummaDiffPatchLine));
                    if (!next) {
                        for (size_t j = 0u; j < h.line_count; ++j) {
                            free(h.lines[j].text);
                        }
                        free(h.lines);
                        summa_diff__line_list_free(&lines);
                        summa_diff_patch_free(&patch);
                        return SUMMA_DIFF_ERR_NOMEM;
                    }
                    h.lines = next;
                    cap     = new_cap;
                }
                char* txt = summa_diff__strndup(bl->text + 1u, bl->len - 1u);
                if (!txt) {
                    for (size_t j = 0u; j < h.line_count; ++j) {
                        free(h.lines[j].text);
                    }
                    free(h.lines);
                    summa_diff__line_list_free(&lines);
                    summa_diff_patch_free(&patch);
                    return SUMMA_DIFF_ERR_NOMEM;
                }
                h.lines[h.line_count++] = (SummaDiffPatchLine){
                    .op          = op,
                    .text        = txt,
                    .len         = bl->len - 1u,
                    .has_newline = true,
                };
                ++i;
            }

            if (old_n != h.old_count || new_n != h.new_count) {
                for (size_t j = 0u; j < h.line_count; ++j) {
                    free(h.lines[j].text);
                }
                free(h.lines);
                summa_diff__line_list_free(&lines);
                summa_diff_patch_free(&patch);
                return SUMMA_DIFF_ERR_PARSE;
            }

            SummaDiffHunk* next_h =
                (SummaDiffHunk*)realloc(patch.hunks, (patch.hunk_count + 1u) * sizeof(SummaDiffHunk));
            if (!next_h) {
                for (size_t j = 0u; j < h.line_count; ++j) {
                    free(h.lines[j].text);
                }
                free(h.lines);
                summa_diff__line_list_free(&lines);
                summa_diff_patch_free(&patch);
                return SUMMA_DIFF_ERR_NOMEM;
            }
            patch.hunks                     = next_h;
            patch.hunks[patch.hunk_count++] = h;
            continue;
        }
        ++i;
    }

    summa_diff__line_list_free(&lines);
    *out = patch;
    return SUMMA_DIFF_OK;
}

static bool
summa_diff__hunk_matches_at(const SummaDiffLineList* orig, const SummaDiffHunk* h, bool reverse, size_t pos) {
    size_t idx = pos;
    for (size_t i = 0u; i < h->line_count; ++i) {
        SummaDiffOp op = h->lines[i].op;
        if (reverse) {
            if (op == SUMMA_DIFF_DELETE) {
                op = SUMMA_DIFF_INSERT;
            } else if (op == SUMMA_DIFF_INSERT) {
                op = SUMMA_DIFF_DELETE;
            }
        }
        if (op == SUMMA_DIFF_INSERT) {
            continue;
        }
        if (idx >= orig->count) {
            return false;
        }
        const SummaDiffLine* ol = &orig->items[idx];
        if (ol->len != h->lines[i].len || ol->has_newline != h->lines[i].has_newline ||
            (ol->len > 0u && memcmp(ol->text, h->lines[i].text, ol->len) != 0)) {
            return false;
        }
        ++idx;
    }
    return true;
}

SummaDiffError summa_diff_apply_patch(
    const char* orig_text, size_t orig_len, const SummaDiffPatch* patch, bool reverse, SummaDiffBuffer* out) {
    if ((!orig_text && orig_len > 0u) || !patch || !out) {
        return SUMMA_DIFF_ERR_INVALID_ARG;
    }
    SummaDiffLineList orig = {0};
    if (!summa_diff__split_lines(orig_text ? orig_text : "", orig_len, false, false, &orig)) {
        return SUMMA_DIFF_ERR_NOMEM;
    }

    SummaDiffBuffer buf = {0};
    if (!summa_diff__buf_append(&buf, "", 0u)) {
        summa_diff__line_list_free(&orig);
        return SUMMA_DIFF_ERR_NOMEM;
    }

    size_t cursor = 0u;
    for (size_t hi = 0u; hi < patch->hunk_count; ++hi) {
        const SummaDiffHunk* h         = &patch->hunks[hi];
        size_t               src_start = reverse ? h->new_start : h->old_start;
        size_t               src_count = reverse ? h->new_count : h->old_count;
        size_t               expected  = (src_count == 0u) ? src_start : (src_start > 0u ? src_start - 1u : 0u);
        if (expected < cursor) {
            expected = cursor;
        }
        if (expected > orig.count) {
            expected = orig.count;
        }

        size_t match_pos = SIZE_MAX;
        if (summa_diff__hunk_matches_at(&orig, h, reverse, expected)) {
            match_pos = expected;
        } else {
            /* Nearest exact line-content match at or after cursor. */
            size_t max_off = orig.count - cursor;
            for (size_t dist = 1u; dist <= max_off; ++dist) {
                if (expected + dist <= orig.count && summa_diff__hunk_matches_at(&orig, h, reverse, expected + dist)) {
                    match_pos = expected + dist;
                    break;
                }
                if (expected >= cursor + dist && summa_diff__hunk_matches_at(&orig, h, reverse, expected - dist)) {
                    match_pos = expected - dist;
                    break;
                }
            }
        }
        if (match_pos == SIZE_MAX) {
            summa_diff_buffer_free(&buf);
            summa_diff__line_list_free(&orig);
            return SUMMA_DIFF_ERR_REJECT;
        }

        for (size_t k = cursor; k < match_pos; ++k) {
            if (!summa_diff__append_line_buf(&buf, &orig.items[k])) {
                summa_diff_buffer_free(&buf);
                summa_diff__line_list_free(&orig);
                return SUMMA_DIFF_ERR_NOMEM;
            }
        }

        size_t consumed = 0u;
        for (size_t i = 0u; i < h->line_count; ++i) {
            SummaDiffOp op = h->lines[i].op;
            if (reverse) {
                if (op == SUMMA_DIFF_DELETE) {
                    op = SUMMA_DIFF_INSERT;
                } else if (op == SUMMA_DIFF_INSERT) {
                    op = SUMMA_DIFF_DELETE;
                }
            }
            if (op != SUMMA_DIFF_INSERT) {
                ++consumed;
            }
            if (op != SUMMA_DIFF_DELETE) {
                if (!summa_diff__buf_append(&buf, h->lines[i].text, h->lines[i].len) ||
                    (h->lines[i].has_newline && !summa_diff__buf_append_char(&buf, '\n'))) {
                    summa_diff_buffer_free(&buf);
                    summa_diff__line_list_free(&orig);
                    return SUMMA_DIFF_ERR_NOMEM;
                }
            }
        }
        cursor = match_pos + consumed;
    }

    for (size_t k = cursor; k < orig.count; ++k) {
        if (!summa_diff__append_line_buf(&buf, &orig.items[k])) {
            summa_diff_buffer_free(&buf);
            summa_diff__line_list_free(&orig);
            return SUMMA_DIFF_ERR_NOMEM;
        }
    }

    summa_diff__line_list_free(&orig);
    *out = buf;
    return SUMMA_DIFF_OK;
}

SummaDiffError summa_diff_apply_unified(const char*      orig_text,
                                        size_t           orig_len,
                                        const char*      patch_text,
                                        size_t           patch_len,
                                        bool             reverse,
                                        SummaDiffBuffer* out) {
    SummaDiffPatch patch;
    SummaDiffError err = summa_diff_parse_patch(patch_text, patch_len, &patch);
    if (err != SUMMA_DIFF_OK) {
        return err;
    }
    err = summa_diff_apply_patch(orig_text, orig_len, &patch, reverse, out);
    summa_diff_patch_free(&patch);
    return err;
}

/* ── 3-Way Merge ──────────────────────────────────────────────────────────── */

typedef struct {
    size_t b0;
    size_t b1;
    size_t s0;
    size_t s1;
} SummaDiffChange;

typedef struct {
    SummaDiffChange* items;
    size_t           count;
    size_t           cap;
} SummaDiffChangeList;

static bool summa_diff__changes_from_script(const SummaDiffScript* sc, SummaDiffChangeList* out) {
    memset(out, 0, sizeof(*out));
    size_t bi = 0u;
    size_t si = 0u;
    size_t i  = 0u;
    while (i < sc->count) {
        if (sc->edits[i].op == SUMMA_DIFF_EQUAL) {
            ++bi;
            ++si;
            ++i;
            continue;
        }
        size_t b0 = bi;
        size_t s0 = si;
        while (i < sc->count && sc->edits[i].op != SUMMA_DIFF_EQUAL) {
            if (sc->edits[i].op == SUMMA_DIFF_DELETE) {
                ++bi;
            } else {
                ++si;
            }
            ++i;
        }
        if (out->count == out->cap) {
            size_t           new_cap = out->cap == 0u ? 8u : out->cap * 2u;
            SummaDiffChange* next    = (SummaDiffChange*)realloc(out->items, new_cap * sizeof(SummaDiffChange));
            if (!next) {
                free(out->items);
                memset(out, 0, sizeof(*out));
                return false;
            }
            out->items = next;
            out->cap   = new_cap;
        }
        out->items[out->count++] = (SummaDiffChange){.b0 = b0, .b1 = bi, .s0 = s0, .s1 = si};
    }
    return true;
}

static bool summa_diff__changes_overlap(SummaDiffChange a, SummaDiffChange b) {
    if (a.b0 == a.b1 && b.b0 == b.b1) {
        return a.b0 == b.b0;
    }
    if (a.b0 == a.b1) {
        return b.b0 < a.b0 && a.b0 < b.b1;
    }
    if (b.b0 == b.b1) {
        return a.b0 < b.b0 && b.b0 < a.b1;
    }
    return a.b0 < b.b1 && b.b0 < a.b1;
}

static bool summa_diff__emit_side_range(SummaDiffBuffer*           buf,
                                        const SummaDiffLineList*   base,
                                        const SummaDiffLineList*   side,
                                        const SummaDiffChangeList* changes,
                                        size_t                     first_idx,
                                        size_t                     end_idx,
                                        size_t                     b_start,
                                        size_t                     b_end) {
    size_t cur = b_start;
    for (size_t k = first_idx; k < end_idx; ++k) {
        SummaDiffChange c = changes->items[k];
        for (size_t b = cur; b < c.b0; ++b) {
            if (!summa_diff__append_line_buf(buf, &base->items[b])) {
                return false;
            }
        }
        for (size_t s = c.s0; s < c.s1; ++s) {
            if (!summa_diff__append_line_buf(buf, &side->items[s])) {
                return false;
            }
        }
        cur = c.b1;
    }
    for (size_t b = cur; b < b_end; ++b) {
        if (!summa_diff__append_line_buf(buf, &base->items[b])) {
            return false;
        }
    }
    return true;
}

static bool summa_diff__ensure_trailing_nl(SummaDiffBuffer* buf) {
    if (buf->len > 0u && buf->data[buf->len - 1u] != '\n') {
        return summa_diff__buf_append_char(buf, '\n');
    }
    return true;
}

SummaDiffError summa_diff_merge3(const char*                  base_text,
                                 size_t                       base_len,
                                 const char*                  ours_text,
                                 size_t                       ours_len,
                                 const char*                  theirs_text,
                                 size_t                       theirs_len,
                                 const SummaDiffMergeOptions* opts,
                                 SummaDiffMergeResult*        out) {
    if ((!base_text && base_len > 0u) || (!ours_text && ours_len > 0u) || (!theirs_text && theirs_len > 0u) || !out) {
        return SUMMA_DIFF_ERR_INVALID_ARG;
    }
    SummaDiffMergeOptions eff = opts ? *opts : summa_diff_merge_options_default();
    const char*           ol  = eff.ours_label ? eff.ours_label : "ours";
    const char*           bl  = eff.base_label ? eff.base_label : "base";
    const char*           tl  = eff.theirs_label ? eff.theirs_label : "theirs";

    SummaDiffOptions dopts = summa_diff_options_default();
    dopts.algo             = eff.algo;

    SummaDiffScript     s_ours = {0}, s_theirs = {0};
    SummaDiffChangeList c_ours = {0}, c_theirs = {0};
    SummaDiffLineList   l_base = {0}, l_ours = {0}, l_theirs = {0};
    SummaDiffBuffer     buf       = {0};
    size_t              conflicts = 0u;
    SummaDiffError      err       = SUMMA_DIFF_OK;

    err = summa_diff_lines(base_text, base_len, ours_text, ours_len, &dopts, &s_ours);
    if (err != SUMMA_DIFF_OK) {
        goto cleanup;
    }
    err = summa_diff_lines(base_text, base_len, theirs_text, theirs_len, &dopts, &s_theirs);
    if (err != SUMMA_DIFF_OK) {
        goto cleanup;
    }
    if (!summa_diff__changes_from_script(&s_ours, &c_ours) || !summa_diff__changes_from_script(&s_theirs, &c_theirs) ||
        !summa_diff__split_lines(base_text ? base_text : "", base_len, false, false, &l_base) ||
        !summa_diff__split_lines(ours_text ? ours_text : "", ours_len, false, false, &l_ours) ||
        !summa_diff__split_lines(theirs_text ? theirs_text : "", theirs_len, false, false, &l_theirs) ||
        !summa_diff__buf_append(&buf, "", 0u)) {
        err = SUMMA_DIFF_ERR_NOMEM;
        goto cleanup;
    }

    size_t oi = 0u, ti = 0u, bcur = 0u;
    while (oi < c_ours.count || ti < c_theirs.count) {
        bool pick_ours;
        if (oi == c_ours.count) {
            pick_ours = false;
        } else if (ti == c_theirs.count) {
            pick_ours = true;
        } else if (c_ours.items[oi].b0 != c_theirs.items[ti].b0) {
            pick_ours = c_ours.items[oi].b0 < c_theirs.items[ti].b0;
        } else {
            pick_ours = true;
        }

        if (pick_ours &&
            (ti == c_theirs.count || !summa_diff__changes_overlap(c_ours.items[oi], c_theirs.items[ti]))) {
            SummaDiffChange c = c_ours.items[oi++];
            for (size_t b = bcur; b < c.b0; ++b) {
                if (!summa_diff__append_line_buf(&buf, &l_base.items[b])) {
                    err = SUMMA_DIFF_ERR_NOMEM;
                    goto cleanup;
                }
            }
            for (size_t s = c.s0; s < c.s1; ++s) {
                if (!summa_diff__append_line_buf(&buf, &l_ours.items[s])) {
                    err = SUMMA_DIFF_ERR_NOMEM;
                    goto cleanup;
                }
            }
            bcur = c.b1;
            continue;
        }
        if (!pick_ours && (oi == c_ours.count || !summa_diff__changes_overlap(c_ours.items[oi], c_theirs.items[ti]))) {
            SummaDiffChange c = c_theirs.items[ti++];
            for (size_t b = bcur; b < c.b0; ++b) {
                if (!summa_diff__append_line_buf(&buf, &l_base.items[b])) {
                    err = SUMMA_DIFF_ERR_NOMEM;
                    goto cleanup;
                }
            }
            for (size_t s = c.s0; s < c.s1; ++s) {
                if (!summa_diff__append_line_buf(&buf, &l_theirs.items[s])) {
                    err = SUMMA_DIFF_ERR_NOMEM;
                    goto cleanup;
                }
            }
            bcur = c.b1;
            continue;
        }

        /* Overlapping cluster: expand to maximal overlapping base interval [cs, ce]. */
        size_t o_start = oi, t_start = ti;
        size_t cs = c_ours.items[oi].b0 < c_theirs.items[ti].b0 ? c_ours.items[oi].b0 : c_theirs.items[ti].b0;
        size_t ce = c_ours.items[oi].b1 > c_theirs.items[ti].b1 ? c_ours.items[oi].b1 : c_theirs.items[ti].b1;
        ++oi;
        ++ti;
        bool grew = true;
        while (grew) {
            grew                = false;
            SummaDiffChange win = {.b0 = cs, .b1 = ce};
            while (oi < c_ours.count && summa_diff__changes_overlap(win, c_ours.items[oi])) {
                if (c_ours.items[oi].b1 > ce) {
                    ce = c_ours.items[oi].b1;
                }
                ++oi;
                grew = true;
            }
            win.b1 = ce;
            while (ti < c_theirs.count && summa_diff__changes_overlap(win, c_theirs.items[ti])) {
                if (c_theirs.items[ti].b1 > ce) {
                    ce = c_theirs.items[ti].b1;
                }
                ++ti;
                grew = true;
            }
        }

        for (size_t b = bcur; b < cs; ++b) {
            if (!summa_diff__append_line_buf(&buf, &l_base.items[b])) {
                err = SUMMA_DIFF_ERR_NOMEM;
                goto cleanup;
            }
        }

        SummaDiffBuffer ours_buf = {0}, theirs_buf = {0};
        if (!summa_diff__buf_append(&ours_buf, "", 0u) || !summa_diff__buf_append(&theirs_buf, "", 0u) ||
            !summa_diff__emit_side_range(&ours_buf, &l_base, &l_ours, &c_ours, o_start, oi, cs, ce) ||
            !summa_diff__emit_side_range(&theirs_buf, &l_base, &l_theirs, &c_theirs, t_start, ti, cs, ce)) {
            summa_diff_buffer_free(&ours_buf);
            summa_diff_buffer_free(&theirs_buf);
            err = SUMMA_DIFF_ERR_NOMEM;
            goto cleanup;
        }

        if (ours_buf.len == theirs_buf.len &&
            (ours_buf.len == 0u || memcmp(ours_buf.data, theirs_buf.data, ours_buf.len) == 0)) {
            /* Convergent edit: both sides agree identically. */
            if (!summa_diff__buf_append(&buf, ours_buf.data, ours_buf.len)) {
                summa_diff_buffer_free(&ours_buf);
                summa_diff_buffer_free(&theirs_buf);
                err = SUMMA_DIFF_ERR_NOMEM;
                goto cleanup;
            }
        } else {
            ++conflicts;
            bool ok = summa_diff__buf_append_cstr(&buf, "<<<<<<< ") && summa_diff__buf_append_cstr(&buf, ol) &&
                      summa_diff__buf_append_char(&buf, '\n') &&
                      summa_diff__buf_append(&buf, ours_buf.data, ours_buf.len) &&
                      summa_diff__ensure_trailing_nl(&buf);
            if (ok && eff.diff3_style) {
                ok = summa_diff__buf_append_cstr(&buf, "||||||| ") && summa_diff__buf_append_cstr(&buf, bl) &&
                     summa_diff__buf_append_char(&buf, '\n');
                for (size_t b = cs; ok && b < ce; ++b) {
                    ok = summa_diff__append_line_buf(&buf, &l_base.items[b]);
                }
                ok = ok && summa_diff__ensure_trailing_nl(&buf);
            }
            ok = ok && summa_diff__buf_append_cstr(&buf, "=======\n") &&
                 summa_diff__buf_append(&buf, theirs_buf.data, theirs_buf.len) &&
                 summa_diff__ensure_trailing_nl(&buf) && summa_diff__buf_append_cstr(&buf, ">>>>>>> ") &&
                 summa_diff__buf_append_cstr(&buf, tl) && summa_diff__buf_append_char(&buf, '\n');
            if (!ok) {
                summa_diff_buffer_free(&ours_buf);
                summa_diff_buffer_free(&theirs_buf);
                err = SUMMA_DIFF_ERR_NOMEM;
                goto cleanup;
            }
        }
        summa_diff_buffer_free(&ours_buf);
        summa_diff_buffer_free(&theirs_buf);
        bcur = ce;
    }

    for (size_t b = bcur; b < l_base.count; ++b) {
        if (!summa_diff__append_line_buf(&buf, &l_base.items[b])) {
            err = SUMMA_DIFF_ERR_NOMEM;
            goto cleanup;
        }
    }

    *out = (SummaDiffMergeResult){
        .output         = buf,
        .conflict_count = conflicts,
        .has_conflicts  = conflicts > 0u,
    };
    buf = (SummaDiffBuffer){0};

cleanup:
    summa_diff_buffer_free(&buf);
    summa_diff__line_list_free(&l_base);
    summa_diff__line_list_free(&l_ours);
    summa_diff__line_list_free(&l_theirs);
    free(c_ours.items);
    free(c_theirs.items);
    summa_diff_script_free(&s_ours);
    summa_diff_script_free(&s_theirs);
    return err;
}

#endif /* SUMMA_DIFF_IMPLEMENTATION_ONCE */
#endif /* SUMMA_DIFF_IMPLEMENTATION */
