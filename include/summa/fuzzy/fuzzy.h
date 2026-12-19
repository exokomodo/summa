#ifndef SUMMA_FUZZY_H
#define SUMMA_FUZZY_H

/*
 * summa/fuzzy/fuzzy.h — Optimal O(P*T) DP fuzzy subsequence matcher & ranker
 * (boundary/camelCase/prefix/consecutive bonuses, smart-case), Levenshtein,
 * OSA Damerau-Levenshtein, Jaro-Winkler, and padded trigram Dice similarity.
 *
 * Zero external dependencies. No <math.h> required. C23.
 * Define SUMMA_FUZZY_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_FUZZY_OK = 0,
    SUMMA_FUZZY_ERR_INVALID_ARG,
    SUMMA_FUZZY_ERR_OOM,
} SummaFuzzyError;

typedef struct {
    bool    case_sensitive;
    bool    smart_case;
    int32_t match_bonus;
    int32_t consecutive_bonus;
    int32_t boundary_bonus;
    int32_t camel_bonus;
    int32_t prefix_bonus;
    int32_t gap_open_penalty;
    int32_t gap_extend_penalty;
    int32_t first_char_multiplier;
} SummaFuzzyOptions;

typedef struct {
    bool    matched;
    int32_t score;
    size_t* positions;
    size_t  pos_count;
} SummaFuzzyMatch;

typedef struct {
    size_t  index;
    int32_t score;
    size_t* positions;
    size_t  pos_count;
} SummaFuzzyRankItem;

typedef struct {
    SummaFuzzyRankItem* items;
    size_t              count;
} SummaFuzzyRankList;

/* ── API ──────────────────────────────────────────────────────────────────── */

const char*       summa_fuzzy_error_str(SummaFuzzyError err);
SummaFuzzyOptions summa_fuzzy_options_default(void);

void summa_fuzzy_match_free(SummaFuzzyMatch* m);
void summa_fuzzy_rank_list_free(SummaFuzzyRankList* list);

SummaFuzzyError summa_fuzzy_match(const char*              pattern,
                                  size_t                   pat_len,
                                  const char*              text,
                                  size_t                   text_len,
                                  const SummaFuzzyOptions* opts,
                                  SummaFuzzyMatch*         out);

SummaFuzzyError
summa_fuzzy_match_cstr(const char* pattern, const char* text, const SummaFuzzyOptions* opts, SummaFuzzyMatch* out);

SummaFuzzyError summa_fuzzy_rank(const char*              pattern,
                                 size_t                   pat_len,
                                 const char* const*       candidates,
                                 const size_t*            cand_lens,
                                 size_t                   cand_count,
                                 const SummaFuzzyOptions* opts,
                                 size_t                   max_results,
                                 SummaFuzzyRankList*      out);

SummaFuzzyError summa_fuzzy_levenshtein(const char* a, size_t alen, const char* b, size_t blen, size_t* out_dist);
SummaFuzzyError
summa_fuzzy_damerau_levenshtein(const char* a, size_t alen, const char* b, size_t blen, size_t* out_dist);

double summa_fuzzy_jaro_winkler(const char* a, size_t alen, const char* b, size_t blen);
double summa_fuzzy_trigram_similarity(const char* a, size_t alen, const char* b, size_t blen);

#endif /* SUMMA_FUZZY_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_FUZZY_IMPLEMENTATION
#ifndef SUMMA_FUZZY_IMPLEMENTATION_ONCE
#define SUMMA_FUZZY_IMPLEMENTATION_ONCE

#include <stdlib.h>
#include <string.h>

/* ── Defaults, Errors & Cleanup ───────────────────────────────────────────── */

const char* summa_fuzzy_error_str(SummaFuzzyError err) {
    switch (err) {
    case SUMMA_FUZZY_OK:
        return "ok";
    case SUMMA_FUZZY_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_FUZZY_ERR_OOM:
        return "out of memory";
    }
    return "unknown error";
}

SummaFuzzyOptions summa_fuzzy_options_default(void) {
    return (SummaFuzzyOptions){
        .case_sensitive        = false,
        .smart_case            = true,
        .match_bonus           = 16,
        .consecutive_bonus     = 24,
        .boundary_bonus        = 12,
        .camel_bonus           = 10,
        .prefix_bonus          = 8,
        .gap_open_penalty      = 4,
        .gap_extend_penalty    = 1,
        .first_char_multiplier = 1,
    };
}

void summa_fuzzy_match_free(SummaFuzzyMatch* m) {
    if (!m) {
        return;
    }
    free(m->positions);
    *m = (SummaFuzzyMatch){0};
}

void summa_fuzzy_rank_list_free(SummaFuzzyRankList* list) {
    if (!list) {
        return;
    }
    for (size_t i = 0u; i < list->count; ++i) {
        free(list->items[i].positions);
    }
    free(list->items);
    *list = (SummaFuzzyRankList){0};
}

/* ── Character Helpers ────────────────────────────────────────────────────── */

static unsigned char summa_fuzzy__lower(unsigned char c) {
    return (c >= 'A' && c <= 'Z') ? (unsigned char)(c + ('a' - 'A')) : c;
}

static bool summa_fuzzy__is_upper(unsigned char c) {
    return c >= 'A' && c <= 'Z';
}

static bool summa_fuzzy__is_lower(unsigned char c) {
    return c >= 'a' && c <= 'z';
}

static bool summa_fuzzy__is_delim(unsigned char c) {
    return c == '/' || c == '\\' || c == '_' || c == '-' || c == '.' || c == ' ' || c == '\t' || c == ':';
}

static bool summa_fuzzy__has_upper(const char* s, size_t len) {
    for (size_t i = 0u; i < len; ++i) {
        if (summa_fuzzy__is_upper((unsigned char)s[i])) {
            return true;
        }
    }
    return false;
}

static bool summa_fuzzy__ch_eq(char a, char b, bool cs) {
    if (cs) {
        return a == b;
    }
    return summa_fuzzy__lower((unsigned char)a) == summa_fuzzy__lower((unsigned char)b);
}

static int32_t summa_fuzzy__pos_bonus(const char* text, size_t j, const SummaFuzzyOptions* o) {
    int32_t bonus = o->match_bonus;
    if (j == 0u) {
        bonus += o->prefix_bonus + o->boundary_bonus;
    } else {
        unsigned char prev = (unsigned char)text[j - 1u];
        unsigned char cur  = (unsigned char)text[j];
        if (summa_fuzzy__is_delim(prev)) {
            bonus += o->boundary_bonus;
        } else if (summa_fuzzy__is_lower(prev) && summa_fuzzy__is_upper(cur)) {
            bonus += o->camel_bonus;
        }
    }
    return bonus;
}

/* ── Optimal O(P*T) DP Fuzzy Subsequence Matcher ──────────────────────────── */

SummaFuzzyError summa_fuzzy_match(const char*              pattern,
                                  size_t                   pat_len,
                                  const char*              text,
                                  size_t                   text_len,
                                  const SummaFuzzyOptions* opts,
                                  SummaFuzzyMatch*         out) {
    if (!out || (!pattern && pat_len > 0u) || (!text && text_len > 0u)) {
        return SUMMA_FUZZY_ERR_INVALID_ARG;
    }
    *out = (SummaFuzzyMatch){0};
    if (pat_len == 0u) {
        out->matched = true;
        out->score   = 0;
        return SUMMA_FUZZY_OK;
    }
    if (pat_len > text_len) {
        return SUMMA_FUZZY_OK;
    }

    SummaFuzzyOptions o  = opts ? *opts : summa_fuzzy_options_default();
    bool              cs = o.case_sensitive || (o.smart_case && summa_fuzzy__has_upper(pattern, pat_len));

    /* Zero-allocation O(T) subsequence pre-check. */
    size_t pi = 0u;
    for (size_t ti = 0u; ti < text_len && pi < pat_len; ++ti) {
        if (summa_fuzzy__ch_eq(pattern[pi], text[ti], cs)) {
            ++pi;
        }
    }
    if (pi != pat_len) {
        return SUMMA_FUZZY_OK;
    }

    if (pat_len > SIZE_MAX / text_len || pat_len * text_len > SIZE_MAX / sizeof(size_t)) {
        return SUMMA_FUZZY_ERR_OOM;
    }

    int32_t* prev_row   = (int32_t*)calloc(text_len, sizeof(int32_t));
    int32_t* cur_row    = (int32_t*)calloc(text_len, sizeof(int32_t));
    bool*    prev_valid = (bool*)calloc(text_len, sizeof(bool));
    bool*    cur_valid  = (bool*)calloc(text_len, sizeof(bool));
    size_t*  parent     = (size_t*)malloc(pat_len * text_len * sizeof(size_t));
    if (!prev_row || !cur_row || !prev_valid || !cur_valid || !parent) {
        free(prev_row);
        free(cur_row);
        free(prev_valid);
        free(cur_valid);
        free(parent);
        return SUMMA_FUZZY_ERR_OOM;
    }

    /* Row 0: first pattern character. */
    for (size_t j = 0u; j < text_len; ++j) {
        if (summa_fuzzy__ch_eq(pattern[0], text[j], cs)) {
            int32_t lead_pen = (int32_t)((j < 12u ? j : 12u) * (size_t)o.gap_extend_penalty);
            cur_row[j]       = summa_fuzzy__pos_bonus(text, j, &o) * o.first_char_multiplier - lead_pen;
            cur_valid[j]     = true;
            parent[j]        = j;
        }
    }

    for (size_t i = 1u; i < pat_len; ++i) {
        int32_t* tmp_r = prev_row;
        prev_row       = cur_row;
        cur_row        = tmp_r;
        bool* tmp_v    = prev_valid;
        prev_valid     = cur_valid;
        cur_valid      = tmp_v;
        memset(cur_valid, 0, text_len * sizeof(bool));

        bool    gap_valid = false;
        int32_t best_gap  = 0;
        size_t  gap_idx   = 0u;

        for (size_t j = i; j < text_len; ++j) {
            if (gap_valid) {
                best_gap -= o.gap_extend_penalty;
            }
            if (j >= 2u && prev_valid[j - 2u]) {
                int32_t cand = prev_row[j - 2u] - o.gap_open_penalty;
                if (!gap_valid || cand > best_gap) {
                    gap_valid = true;
                    best_gap  = cand;
                    gap_idx   = j - 2u;
                }
            }
            if (!summa_fuzzy__ch_eq(pattern[i], text[j], cs)) {
                continue;
            }

            bool    have_best = false;
            int32_t best_sc   = 0;
            size_t  best_prev = 0u;

            /* Option A: consecutive match from j - 1. */
            if (prev_valid[j - 1u]) {
                best_sc   = prev_row[j - 1u] + o.match_bonus + o.consecutive_bonus;
                best_prev = j - 1u;
                have_best = true;
            }

            /* Option B: gap match from best earlier k <= j - 2. */
            if (gap_valid) {
                int32_t sc = best_gap + summa_fuzzy__pos_bonus(text, j, &o);
                if (!have_best || sc > best_sc) {
                    best_sc   = sc;
                    best_prev = gap_idx;
                    have_best = true;
                }
            }

            if (have_best) {
                cur_row[j]               = best_sc;
                cur_valid[j]             = true;
                parent[i * text_len + j] = best_prev;
            }
        }
    }

    size_t  best_j = 0u;
    int32_t best   = 0;
    bool    found  = false;
    for (size_t j = pat_len - 1u; j < text_len; ++j) {
        if (cur_valid[j] && (!found || cur_row[j] > best)) {
            found  = true;
            best   = cur_row[j];
            best_j = j;
        }
    }

    free(prev_row);
    free(cur_row);
    free(prev_valid);
    free(cur_valid);

    if (!found) {
        free(parent);
        return SUMMA_FUZZY_OK;
    }

    size_t* pos = (size_t*)malloc(pat_len * sizeof(size_t));
    if (!pos) {
        free(parent);
        return SUMMA_FUZZY_ERR_OOM;
    }
    size_t j = best_j;
    for (size_t i = pat_len; i > 0u; --i) {
        pos[i - 1u] = j;
        j           = parent[(i - 1u) * text_len + j];
    }
    free(parent);

    out->matched   = true;
    out->score     = best;
    out->positions = pos;
    out->pos_count = pat_len;
    return SUMMA_FUZZY_OK;
}

SummaFuzzyError
summa_fuzzy_match_cstr(const char* pattern, const char* text, const SummaFuzzyOptions* opts, SummaFuzzyMatch* out) {
    if (!pattern || !text || !out) {
        return SUMMA_FUZZY_ERR_INVALID_ARG;
    }
    return summa_fuzzy_match(pattern, strlen(pattern), text, strlen(text), opts, out);
}

/* ── Candidate Ranker ─────────────────────────────────────────────────────── */

typedef struct {
    SummaFuzzyRankItem item;
    size_t             cand_len;
} SummaFuzzySortEntry;

static int summa_fuzzy__rank_cmp(const void* a, const void* b) {
    const SummaFuzzySortEntry* ea = (const SummaFuzzySortEntry*)a;
    const SummaFuzzySortEntry* eb = (const SummaFuzzySortEntry*)b;
    if (ea->item.score != eb->item.score) {
        return (ea->item.score > eb->item.score) ? -1 : 1;
    }
    if (ea->cand_len != eb->cand_len) {
        return (ea->cand_len < eb->cand_len) ? -1 : 1;
    }
    if (ea->item.index != eb->item.index) {
        return (ea->item.index < eb->item.index) ? -1 : 1;
    }
    return 0;
}

SummaFuzzyError summa_fuzzy_rank(const char*              pattern,
                                 size_t                   pat_len,
                                 const char* const*       candidates,
                                 const size_t*            cand_lens,
                                 size_t                   cand_count,
                                 const SummaFuzzyOptions* opts,
                                 size_t                   max_results,
                                 SummaFuzzyRankList*      out) {
    if (!out || (!pattern && pat_len > 0u) || (!candidates && cand_count > 0u)) {
        return SUMMA_FUZZY_ERR_INVALID_ARG;
    }
    *out = (SummaFuzzyRankList){0};
    if (cand_count == 0u) {
        return SUMMA_FUZZY_OK;
    }

    SummaFuzzySortEntry* entries = (SummaFuzzySortEntry*)calloc(cand_count, sizeof(SummaFuzzySortEntry));
    if (!entries) {
        return SUMMA_FUZZY_ERR_OOM;
    }
    size_t matched = 0u;
    for (size_t i = 0u; i < cand_count; ++i) {
        const char*     cs  = candidates[i] ? candidates[i] : "";
        size_t          cl  = cand_lens ? cand_lens[i] : strlen(cs);
        SummaFuzzyMatch m   = {0};
        SummaFuzzyError err = summa_fuzzy_match(pattern, pat_len, cs, cl, opts, &m);
        if (err != SUMMA_FUZZY_OK) {
            for (size_t k = 0u; k < matched; ++k) {
                free(entries[k].item.positions);
            }
            free(entries);
            return err;
        }
        if (m.matched) {
            entries[matched++] = (SummaFuzzySortEntry){
                .item =
                    {
                        .index     = i,
                        .score     = m.score,
                        .positions = m.positions,
                        .pos_count = m.pos_count,
                    },
                .cand_len = cl,
            };
        }
    }

    if (matched == 0u) {
        free(entries);
        return SUMMA_FUZZY_OK;
    }
    qsort(entries, matched, sizeof(SummaFuzzySortEntry), summa_fuzzy__rank_cmp);

    size_t keep = (max_results > 0u && max_results < matched) ? max_results : matched;
    for (size_t i = keep; i < matched; ++i) {
        free(entries[i].item.positions);
    }

    SummaFuzzyRankItem* items = (SummaFuzzyRankItem*)malloc(keep * sizeof(SummaFuzzyRankItem));
    if (!items) {
        for (size_t i = 0u; i < keep; ++i) {
            free(entries[i].item.positions);
        }
        free(entries);
        return SUMMA_FUZZY_ERR_OOM;
    }
    for (size_t i = 0u; i < keep; ++i) {
        items[i] = entries[i].item;
    }
    free(entries);
    out->items = items;
    out->count = keep;
    return SUMMA_FUZZY_OK;
}

/* ── Edit Distances & Similarity Metrics ──────────────────────────────────── */

SummaFuzzyError summa_fuzzy_levenshtein(const char* a, size_t alen, const char* b, size_t blen, size_t* out_dist) {
    if (!out_dist || (!a && alen > 0u) || (!b && blen > 0u)) {
        return SUMMA_FUZZY_ERR_INVALID_ARG;
    }
    if (alen > blen) {
        const char* ts = a;
        a              = b;
        b              = ts;
        size_t tl      = alen;
        alen           = blen;
        blen           = tl;
    }
    if (alen == 0u) {
        *out_dist = blen;
        return SUMMA_FUZZY_OK;
    }
    size_t* prev = (size_t*)malloc((alen + 1u) * sizeof(size_t));
    size_t* cur  = (size_t*)malloc((alen + 1u) * sizeof(size_t));
    if (!prev || !cur) {
        free(prev);
        free(cur);
        return SUMMA_FUZZY_ERR_OOM;
    }
    for (size_t i = 0u; i <= alen; ++i) {
        prev[i] = i;
    }
    for (size_t j = 1u; j <= blen; ++j) {
        cur[0] = j;
        for (size_t i = 1u; i <= alen; ++i) {
            size_t cost = (a[i - 1u] == b[j - 1u]) ? 0u : 1u;
            size_t del  = prev[i] + 1u;
            size_t ins  = cur[i - 1u] + 1u;
            size_t sub  = prev[i - 1u] + cost;
            size_t m    = del < ins ? del : ins;
            cur[i]      = sub < m ? sub : m;
        }
        size_t* tmp = prev;
        prev        = cur;
        cur         = tmp;
    }
    *out_dist = prev[alen];
    free(prev);
    free(cur);
    return SUMMA_FUZZY_OK;
}

SummaFuzzyError
summa_fuzzy_damerau_levenshtein(const char* a, size_t alen, const char* b, size_t blen, size_t* out_dist) {
    if (!out_dist || (!a && alen > 0u) || (!b && blen > 0u)) {
        return SUMMA_FUZZY_ERR_INVALID_ARG;
    }
    if (alen == 0u) {
        *out_dist = blen;
        return SUMMA_FUZZY_OK;
    }
    if (blen == 0u) {
        *out_dist = alen;
        return SUMMA_FUZZY_OK;
    }
    size_t* prev2 = (size_t*)calloc(blen + 1u, sizeof(size_t));
    size_t* prev1 = (size_t*)malloc((blen + 1u) * sizeof(size_t));
    size_t* cur   = (size_t*)malloc((blen + 1u) * sizeof(size_t));
    if (!prev2 || !prev1 || !cur) {
        free(prev2);
        free(prev1);
        free(cur);
        return SUMMA_FUZZY_ERR_OOM;
    }
    for (size_t j = 0u; j <= blen; ++j) {
        prev1[j] = j;
    }
    for (size_t i = 1u; i <= alen; ++i) {
        cur[0] = i;
        for (size_t j = 1u; j <= blen; ++j) {
            size_t cost = (a[i - 1u] == b[j - 1u]) ? 0u : 1u;
            size_t del  = prev1[j] + 1u;
            size_t ins  = cur[j - 1u] + 1u;
            size_t sub  = prev1[j - 1u] + cost;
            size_t m    = del < ins ? del : ins;
            if (sub < m) {
                m = sub;
            }
            if (i > 1u && j > 1u && a[i - 1u] == b[j - 2u] && a[i - 2u] == b[j - 1u]) {
                size_t tr = prev2[j - 2u] + 1u;
                if (tr < m) {
                    m = tr;
                }
            }
            cur[j] = m;
        }
        size_t* tmp = prev2;
        prev2       = prev1;
        prev1       = cur;
        cur         = tmp;
    }
    *out_dist = prev1[blen];
    free(prev2);
    free(prev1);
    free(cur);
    return SUMMA_FUZZY_OK;
}

double summa_fuzzy_jaro_winkler(const char* a, size_t alen, const char* b, size_t blen) {
    if (alen == 0u && blen == 0u) {
        return 1.0;
    }
    if (!a || !b || alen == 0u || blen == 0u) {
        return 0.0;
    }
    size_t max_len    = alen > blen ? alen : blen;
    size_t half       = max_len / 2u;
    size_t match_dist = half > 0u ? (half - 1u) : 0u;

    bool* a_match = (bool*)calloc(alen, sizeof(bool));
    bool* b_match = (bool*)calloc(blen, sizeof(bool));
    if (!a_match || !b_match) {
        free(a_match);
        free(b_match);
        return 0.0;
    }

    size_t matches = 0u;
    for (size_t i = 0u; i < alen; ++i) {
        size_t lo = (i > match_dist) ? (i - match_dist) : 0u;
        size_t hi = (i + match_dist + 1u < blen) ? (i + match_dist + 1u) : blen;
        for (size_t j = lo; j < hi; ++j) {
            if (!b_match[j] && a[i] == b[j]) {
                a_match[i] = true;
                b_match[j] = true;
                ++matches;
                break;
            }
        }
    }
    if (matches == 0u) {
        free(a_match);
        free(b_match);
        return 0.0;
    }

    size_t t = 0u;
    size_t k = 0u;
    for (size_t i = 0u; i < alen; ++i) {
        if (!a_match[i]) {
            continue;
        }
        while (!b_match[k]) {
            ++k;
        }
        if (a[i] != b[k]) {
            ++t;
        }
        ++k;
    }
    free(a_match);
    free(b_match);

    double m    = (double)matches;
    double jaro = (m / (double)alen + m / (double)blen + (m - (double)t / 2.0) / m) / 3.0;
    if (jaro < 0.7) {
        return jaro;
    }
    size_t prefix = 0u;
    size_t pmax   = (alen < blen ? alen : blen);
    if (pmax > 4u) {
        pmax = 4u;
    }
    while (prefix < pmax && a[prefix] == b[prefix]) {
        ++prefix;
    }
    return jaro + (double)prefix * 0.1 * (1.0 - jaro);
}

static int summa_fuzzy__u32_cmp(const void* a, const void* b) {
    uint32_t x = *(const uint32_t*)a;
    uint32_t y = *(const uint32_t*)b;
    return (x < y) ? -1 : ((x > y) ? 1 : 0);
}

static size_t summa_fuzzy__build_trigrams(const char* s, size_t len, uint32_t** out) {
    *out = nullptr;
    if (len == 0u) {
        return 0u;
    }
    size_t    plen = len + 3u; /* "  " + s + " " */
    uint8_t*  pad  = (uint8_t*)malloc(plen);
    size_t    cnt  = plen - 2u;
    uint32_t* arr  = (uint32_t*)malloc(cnt * sizeof(uint32_t));
    if (!pad || !arr) {
        free(pad);
        free(arr);
        return 0u;
    }
    pad[0] = ' ';
    pad[1] = ' ';
    for (size_t i = 0u; i < len; ++i) {
        pad[2u + i] = summa_fuzzy__lower((unsigned char)s[i]);
    }
    pad[2u + len] = ' ';
    for (size_t i = 0u; i < cnt; ++i) {
        arr[i] = ((uint32_t)pad[i] << 16) | ((uint32_t)pad[i + 1u] << 8) | (uint32_t)pad[i + 2u];
    }
    free(pad);
    qsort(arr, cnt, sizeof(uint32_t), summa_fuzzy__u32_cmp);
    size_t uniq = 0u;
    for (size_t i = 0u; i < cnt; ++i) {
        if (i == 0u || arr[i] != arr[uniq - 1u]) {
            arr[uniq++] = arr[i];
        }
    }
    *out = arr;
    return uniq;
}

double summa_fuzzy_trigram_similarity(const char* a, size_t alen, const char* b, size_t blen) {
    if (alen == 0u && blen == 0u) {
        return 1.0;
    }
    if (!a || !b || alen == 0u || blen == 0u) {
        return 0.0;
    }
    uint32_t* ta = nullptr;
    uint32_t* tb = nullptr;
    size_t    na = summa_fuzzy__build_trigrams(a, alen, &ta);
    size_t    nb = summa_fuzzy__build_trigrams(b, blen, &tb);
    if (na == 0u || nb == 0u) {
        free(ta);
        free(tb);
        return 0.0;
    }
    size_t i     = 0u;
    size_t j     = 0u;
    size_t inter = 0u;
    while (i < na && j < nb) {
        if (ta[i] == tb[j]) {
            ++inter;
            ++i;
            ++j;
        } else if (ta[i] < tb[j]) {
            ++i;
        } else {
            ++j;
        }
    }
    free(ta);
    free(tb);
    return (2.0 * (double)inter) / (double)(na + nb);
}

#endif /* SUMMA_FUZZY_IMPLEMENTATION_ONCE */
#endif /* SUMMA_FUZZY_IMPLEMENTATION */
