#ifndef SUMMA_REGEX_H
#define SUMMA_REGEX_H

/*
 * summa/regex/regex.h — Guaranteed linear-time PikeVM regular expression engine.
 * Single-file STB-style C23 library. No external dependencies.
 * Define SUMMA_REGEX_IMPLEMENTATION in exactly one translation unit before
 * including this header.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef SUMMA_REGEX_MAX_GROUPS
#define SUMMA_REGEX_MAX_GROUPS 32u
#endif

#ifndef SUMMA_REGEX_DEFAULT_MAX_STATES
#define SUMMA_REGEX_DEFAULT_MAX_STATES 65536u
#endif

#ifndef SUMMA_REGEX_DEFAULT_MAX_REPEAT
#define SUMMA_REGEX_DEFAULT_MAX_REPEAT 1024u
#endif

#ifndef SUMMA_REGEX_DEFAULT_MAX_DEPTH
#define SUMMA_REGEX_DEFAULT_MAX_DEPTH 128u
#endif

/* ── Types ───────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_REGEX_NONE      = 0u,
    SUMMA_REGEX_ICASE     = 1u << 0,
    SUMMA_REGEX_MULTILINE = 1u << 1,
    SUMMA_REGEX_DOTALL    = 1u << 2,
} SummaRegexFlags;

typedef struct {
    uint32_t flags;
    size_t   max_states;
    size_t   max_repeat;
    size_t   max_depth;
} SummaRegexCompileOptions;

typedef struct {
    bool   ok;
    size_t offset;
    char   message[128];
} SummaRegexError;

typedef struct {
    bool   matched;
    size_t start;
    size_t end;
} SummaRegexCapture;

typedef struct {
    bool              matched;
    size_t            start;
    size_t            end;
    size_t            group_count;
    SummaRegexCapture groups[SUMMA_REGEX_MAX_GROUPS];
} SummaRegexMatch;

typedef struct SummaRegex SummaRegex;

/* ── API ─────────────────────────────────────────────────────────────────── */

SummaRegexCompileOptions summa_regex_default_compile_options(void);
SummaRegex* summa_regex_compile_opts(const char* pattern, const SummaRegexCompileOptions* opts, SummaRegexError* err);
SummaRegex* summa_regex_compile(const char* pattern, uint32_t flags, SummaRegexError* err);
void        summa_regex_free(SummaRegex* re);
size_t      summa_regex_group_count(const SummaRegex* re);

bool   summa_regex_is_match(const SummaRegex* re, const char* text, size_t len);
bool   summa_regex_find(const SummaRegex*  re,
                        const char*        text,
                        size_t             len,
                        SummaRegexCapture* caps,
                        size_t             max_caps,
                        SummaRegexMatch*   out);
bool   summa_regex_find_at(const SummaRegex*  re,
                           const char*        text,
                           size_t             len,
                           size_t             start_offset,
                           SummaRegexCapture* caps,
                           size_t             max_caps,
                           SummaRegexMatch*   out);
bool   summa_regex_full_match(const SummaRegex*  re,
                              const char*        text,
                              size_t             len,
                              SummaRegexCapture* caps,
                              size_t             max_caps,
                              SummaRegexMatch*   out);
size_t summa_regex_find_all(
    const SummaRegex* re, const char* text, size_t len, SummaRegexMatch* out_matches, size_t max_matches);
char* summa_regex_replace_all(
    const SummaRegex* re, const char* text, size_t len, const char* replacement, bool* out_ok);
void summa_regex_free_string(char* str);

#endif /* SUMMA_REGEX_H */

/* ── Implementation ──────────────────────────────────────────────────────── */
#ifdef SUMMA_REGEX_IMPLEMENTATION
#ifndef SUMMA_REGEX_IMPLEMENTATION_ONCE
#define SUMMA_REGEX_IMPLEMENTATION_ONCE

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SUMMA_REGEX__NO_NODE UINT32_MAX
#define SUMMA_REGEX__REPEAT_INF UINT32_MAX
#define SUMMA_REGEX__NO_PATCH UINT32_MAX
#define SUMMA_REGEX__UNSET SIZE_MAX

#define SUMMA_REGEX__INLINE_STATES 128u
#define SUMMA_REGEX__INLINE_SLOTS 64u
#define SUMMA_REGEX__INLINE_CAPS_LEN 512u
#define SUMMA_REGEX__INLINE_DFS_LEN 260u

/* ── Internal Types ──────────────────────────────────────────────────────── */

typedef struct {
    uint64_t bits[4];
} SummaRegexCharClass;

typedef enum {
    SUMMA_REGEX__OP_BYTE = 0,
    SUMMA_REGEX__OP_BYTE_ICASE,
    SUMMA_REGEX__OP_ANY,
    SUMMA_REGEX__OP_ANY_ALL,
    SUMMA_REGEX__OP_CLASS,
    SUMMA_REGEX__OP_ASSERT,
    SUMMA_REGEX__OP_SAVE,
    SUMMA_REGEX__OP_JMP,
    SUMMA_REGEX__OP_SPLIT,
    SUMMA_REGEX__OP_MATCH,
} SummaRegexOp;

typedef enum {
    SUMMA_REGEX__ASSERT_START_TEXT = 0,
    SUMMA_REGEX__ASSERT_END_TEXT,
    SUMMA_REGEX__ASSERT_START_LINE,
    SUMMA_REGEX__ASSERT_END_LINE,
    SUMMA_REGEX__ASSERT_WORD_BOUNDARY,
    SUMMA_REGEX__ASSERT_NON_WORD_BOUNDARY,
} SummaRegexAssertKind;

typedef struct {
    uint8_t  op;
    uint8_t  byte;
    uint32_t x;
    uint32_t y;
} SummaRegexInst;

struct SummaRegex {
    SummaRegexInst*      prog;
    uint32_t             prog_len;
    SummaRegexCharClass* classes;
    uint32_t             class_len;
    uint32_t             group_count;
    uint32_t             flags;
    bool                 has_first; /* every match starts with a byte in `first` */
    SummaRegexCharClass  first;
    bool                 has_first_byte; /* there is only one such byte */
    uint8_t              first_byte;
    bool                 starts_with_start_text;
};

typedef enum {
    SUMMA_REGEX__AST_EMPTY = 0,
    SUMMA_REGEX__AST_BYTE,
    SUMMA_REGEX__AST_ANY,
    SUMMA_REGEX__AST_CLASS,
    SUMMA_REGEX__AST_ASSERT,
    SUMMA_REGEX__AST_CONCAT,
    SUMMA_REGEX__AST_ALT,
    SUMMA_REGEX__AST_GROUP,
    SUMMA_REGEX__AST_REPEAT,
} SummaRegexAstKind;

typedef struct {
    SummaRegexAstKind kind;
    uint8_t           byte;
    bool              lazy;
    uint32_t          first;
    uint32_t          second;
    uint32_t          third;
    uint32_t          next;
} SummaRegexAst;

typedef struct {
    const char*              pat;
    size_t                   len;
    size_t                   pos;
    SummaRegexCompileOptions opts;
    SummaRegexError*         err;

    SummaRegexAst* nodes;
    uint32_t       node_len;
    uint32_t       node_cap;

    SummaRegexCharClass* classes;
    uint32_t             class_len;
    uint32_t             class_cap;

    uint32_t group_count;
} SummaRegexParser;

typedef struct {
    const SummaRegexParser* parser;
    SummaRegexInst*         prog;
    uint32_t                prog_len;
    uint32_t                prog_cap;
    size_t                  max_states;
    SummaRegexError*        err;
    size_t                  error_offset;
} SummaRegexCompiler;

typedef struct {
    uint32_t* pcs;
    size_t*   caps;
    uint32_t  len;
} SummaRegexThreadList;

typedef struct {
    bool     is_undo;
    uint32_t pc_or_slot;
    size_t   old_val;
} SummaRegexDfsFrame;

typedef struct {
    uint32_t prog_len;
    uint32_t num_slots;
    bool     use_heap;

    uint32_t           inline_curr_pcs[SUMMA_REGEX__INLINE_STATES];
    uint32_t           inline_next_pcs[SUMMA_REGEX__INLINE_STATES];
    size_t             inline_curr_caps[SUMMA_REGEX__INLINE_CAPS_LEN];
    size_t             inline_next_caps[SUMMA_REGEX__INLINE_CAPS_LEN];
    size_t             inline_work_caps[SUMMA_REGEX__INLINE_SLOTS];
    size_t             inline_init_caps[SUMMA_REGEX__INLINE_SLOTS];
    size_t             inline_best_caps[SUMMA_REGEX__INLINE_SLOTS];
    uint32_t           inline_seen_gen[SUMMA_REGEX__INLINE_STATES];
    SummaRegexDfsFrame inline_dfs[SUMMA_REGEX__INLINE_DFS_LEN];

    uint32_t*           heap_pcs;
    size_t*             heap_caps;
    uint32_t*           heap_seen_gen;
    SummaRegexDfsFrame* heap_dfs;

    uint32_t*           curr_pcs;
    uint32_t*           next_pcs;
    size_t*             curr_caps;
    size_t*             next_caps;
    size_t*             work_caps;
    size_t*             init_caps;
    size_t*             best_caps;
    uint32_t*           seen_gen;
    SummaRegexDfsFrame* dfs;
    uint32_t            dfs_cap;
    uint32_t            gen;
} SummaRegexVm;

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
} SummaRegexWriter;

/* ── Checked Arithmetic & Error Helpers ──────────────────────────────────── */

static bool summa_regex__mul_size(const size_t a, const size_t b, size_t* const out) {
    if (a != 0u && b > SIZE_MAX / a) {
        return false;
    }
    *out = a * b;
    return true;
}

static bool summa_regex__add_size(const size_t a, const size_t b, size_t* const out) {
    if (a > SIZE_MAX - b) {
        return false;
    }
    *out = a + b;
    return true;
}

static void summa_regex__set_ok(SummaRegexError* const err) {
    if (!err) {
        return;
    }
    err->ok         = true;
    err->offset     = 0u;
    err->message[0] = '\0';
}

static void summa_regex__set_error(SummaRegexError* const err, const size_t offset, const char* const msg) {
    if (!err) {
        return;
    }
    err->ok     = false;
    err->offset = offset;
    if (!msg) {
        err->message[0] = '\0';
        return;
    }
    size_t n = strlen(msg);
    if (n >= sizeof(err->message)) {
        n = sizeof(err->message) - 1u;
    }
    if (n > 0u) {
        memcpy(err->message, msg, n);
    }
    err->message[n] = '\0';
}

/* ── ASCII Character Helpers ─────────────────────────────────────────────── */

static uint8_t summa_regex__ascii_lower(const uint8_t c) {
    if (c >= (uint8_t)'A' && c <= (uint8_t)'Z') {
        return (uint8_t)(c + ((uint8_t)'a' - (uint8_t)'A'));
    }
    return c;
}

static uint8_t summa_regex__ascii_upper(const uint8_t c) {
    if (c >= (uint8_t)'a' && c <= (uint8_t)'z') {
        return (uint8_t)(c - ((uint8_t)'a' - (uint8_t)'A'));
    }
    return c;
}

static bool summa_regex__is_digit(const uint8_t c) {
    return c >= (uint8_t)'0' && c <= (uint8_t)'9';
}

static bool summa_regex__is_alpha(const uint8_t c) {
    return (c >= (uint8_t)'a' && c <= (uint8_t)'z') || (c >= (uint8_t)'A' && c <= (uint8_t)'Z');
}

static bool summa_regex__is_word(const uint8_t c) {
    return summa_regex__is_alpha(c) || summa_regex__is_digit(c) || c == (uint8_t)'_';
}

static bool summa_regex__is_space(const uint8_t c) {
    return c == (uint8_t)' ' || c == (uint8_t)'\t' || c == (uint8_t)'\n' || c == (uint8_t)'\r' || c == (uint8_t)'\f' ||
           c == (uint8_t)'\v';
}

static int summa_regex__hex_val(const uint8_t c) {
    if (c >= (uint8_t)'0' && c <= (uint8_t)'9') {
        return (int)(c - (uint8_t)'0');
    }
    if (c >= (uint8_t)'a' && c <= (uint8_t)'f') {
        return (int)(c - (uint8_t)'a' + 10u);
    }
    if (c >= (uint8_t)'A' && c <= (uint8_t)'F') {
        return (int)(c - (uint8_t)'A' + 10u);
    }
    return -1;
}

static void summa_regex__cc_add(SummaRegexCharClass* const cc, const uint8_t c) {
    cc->bits[c >> 6u] |= UINT64_C(1) << (c & 63u);
}

static void summa_regex__cc_add_icase(SummaRegexCharClass* const cc, const uint8_t c, const bool icase) {
    summa_regex__cc_add(cc, c);
    if (icase) {
        summa_regex__cc_add(cc, summa_regex__ascii_lower(c));
        summa_regex__cc_add(cc, summa_regex__ascii_upper(c));
    }
}

static bool summa_regex__cc_has(const SummaRegexCharClass* const cc, const uint8_t c) {
    return (cc->bits[c >> 6u] & (UINT64_C(1) << (c & 63u))) != 0u;
}

static void summa_regex__cc_or(SummaRegexCharClass* const dst, const SummaRegexCharClass* const src) {
    for (size_t i = 0u; i < 4u; i++) {
        dst->bits[i] |= src->bits[i];
    }
}

static void summa_regex__cc_invert(SummaRegexCharClass* const cc) {
    for (size_t i = 0u; i < 4u; i++) {
        cc->bits[i] = ~cc->bits[i];
    }
}

static bool summa_regex__make_shorthand_class(const uint8_t code, SummaRegexCharClass* const out) {
    *out            = (SummaRegexCharClass){};
    bool    negated = false;
    uint8_t kind    = code;
    switch (code) {
    case 'D':
        negated = true;
        kind    = 'd';
        break;
    case 'W':
        negated = true;
        kind    = 'w';
        break;
    case 'S':
        negated = true;
        kind    = 's';
        break;
    case 'd':
    case 'w':
    case 's':
        break;
    default:
        return false;
    }

    for (uint32_t b = 0u; b <= 255u; b++) {
        const uint8_t c     = (uint8_t)b;
        bool          match = false;
        if (kind == 'd') {
            match = summa_regex__is_digit(c);
        } else if (kind == 'w') {
            match = summa_regex__is_word(c);
        } else {
            match = summa_regex__is_space(c);
        }
        if (match) {
            summa_regex__cc_add(out, c);
        }
    }
    if (negated) {
        summa_regex__cc_invert(out);
    }
    return true;
}

/* ── Parser Helpers ──────────────────────────────────────────────────────── */

static uint32_t summa_regex__new_node(SummaRegexParser* const p, const SummaRegexAst ast) {
    if (p->node_len == p->node_cap) {
        if (p->node_cap >= UINT32_MAX / 2u) {
            summa_regex__set_error(p->err, p->pos, "regex AST exceeds capacity");
            return SUMMA_REGEX__NO_NODE;
        }
        const uint32_t new_cap = p->node_cap == 0u ? 32u : p->node_cap * 2u;
        size_t         alloc_bytes;
        if (!summa_regex__mul_size((size_t)new_cap, sizeof(SummaRegexAst), &alloc_bytes)) {
            summa_regex__set_error(p->err, p->pos, "out of memory");
            return SUMMA_REGEX__NO_NODE;
        }
        SummaRegexAst* resized = (SummaRegexAst*)realloc(p->nodes, alloc_bytes);
        if (!resized) {
            summa_regex__set_error(p->err, p->pos, "out of memory");
            return SUMMA_REGEX__NO_NODE;
        }
        p->nodes    = resized;
        p->node_cap = new_cap;
    }
    const uint32_t idx = p->node_len++;
    p->nodes[idx]      = ast;
    return idx;
}

static uint32_t summa_regex__add_class(SummaRegexParser* const p, const SummaRegexCharClass cc) {
    if (p->class_len == p->class_cap) {
        if (p->class_cap >= UINT32_MAX / 2u) {
            summa_regex__set_error(p->err, p->pos, "too many character classes");
            return SUMMA_REGEX__NO_NODE;
        }
        const uint32_t new_cap = p->class_cap == 0u ? 8u : p->class_cap * 2u;
        size_t         alloc_bytes;
        if (!summa_regex__mul_size((size_t)new_cap, sizeof(SummaRegexCharClass), &alloc_bytes)) {
            summa_regex__set_error(p->err, p->pos, "out of memory");
            return SUMMA_REGEX__NO_NODE;
        }
        SummaRegexCharClass* resized = (SummaRegexCharClass*)realloc(p->classes, alloc_bytes);
        if (!resized) {
            summa_regex__set_error(p->err, p->pos, "out of memory");
            return SUMMA_REGEX__NO_NODE;
        }
        p->classes   = resized;
        p->class_cap = new_cap;
    }
    const uint32_t idx = p->class_len++;
    p->classes[idx]    = cc;
    return idx;
}

static bool summa_regex__is_quantifier_char(const uint8_t c) {
    return c == (uint8_t)'*' || c == (uint8_t)'+' || c == (uint8_t)'?' || c == (uint8_t)'{';
}

static bool summa_regex__parse_hex2(SummaRegexParser* const p, const size_t esc_pos, uint8_t* const out_byte) {
    if (p->pos + 2u > p->len) {
        summa_regex__set_error(p->err, esc_pos, "incomplete hex escape sequence");
        return false;
    }
    const int hi = summa_regex__hex_val((uint8_t)p->pat[p->pos]);
    const int lo = summa_regex__hex_val((uint8_t)p->pat[p->pos + 1u]);
    if (hi < 0 || lo < 0) {
        summa_regex__set_error(p->err, esc_pos, "invalid hex escape sequence");
        return false;
    }
    p->pos += 2u;
    *out_byte = (uint8_t)((hi << 4) | lo);
    return true;
}

static bool summa_regex__parse_class_escape(SummaRegexParser* const    p,
                                            bool* const                out_is_shorthand,
                                            SummaRegexCharClass* const out_cc,
                                            uint8_t* const             out_byte) {
    const size_t esc_pos = p->pos;
    p->pos++; /* consume '\' */
    if (p->pos >= p->len) {
        summa_regex__set_error(p->err, esc_pos, "trailing backslash in character class");
        return false;
    }
    const uint8_t c   = (uint8_t)p->pat[p->pos++];
    *out_is_shorthand = false;

    if (summa_regex__make_shorthand_class(c, out_cc)) {
        *out_is_shorthand = true;
        return true;
    }

    switch (c) {
    case 'n':
        *out_byte = (uint8_t)'\n';
        return true;
    case 'r':
        *out_byte = (uint8_t)'\r';
        return true;
    case 't':
        *out_byte = (uint8_t)'\t';
        return true;
    case 'f':
        *out_byte = (uint8_t)'\f';
        return true;
    case 'v':
        *out_byte = (uint8_t)'\v';
        return true;
    case 'b':
        *out_byte = (uint8_t)'\b';
        return true;
    case '0':
        *out_byte = 0u;
        return true;
    case 'x':
        return summa_regex__parse_hex2(p, esc_pos, out_byte);
    default:
        if (summa_regex__is_digit(c)) {
            summa_regex__set_error(p->err, esc_pos, "backreferences are not supported");
            return false;
        }
        if (summa_regex__is_alpha(c)) {
            summa_regex__set_error(p->err, esc_pos, "unsupported escape sequence in character class");
            return false;
        }
        *out_byte = c;
        return true;
    }
}

static uint32_t summa_regex__parse_char_class(SummaRegexParser* const p) {
    const size_t class_start = p->pos;
    const bool   icase       = (p->opts.flags & SUMMA_REGEX_ICASE) != 0u;
    p->pos++; /* consume '[' */

    bool negated = false;
    if (p->pos < p->len && p->pat[p->pos] == '^') {
        negated = true;
        p->pos++;
    }

    SummaRegexCharClass cc            = {};
    bool                has_prev_char = false;
    uint8_t             prev_char     = 0u;
    bool                pending_dash  = false;
    size_t              dash_pos      = 0u;
    bool                closed        = false;

    if (p->pos < p->len && p->pat[p->pos] == ']') {
        summa_regex__cc_add_icase(&cc, (uint8_t)']', icase);
        has_prev_char = true;
        prev_char     = (uint8_t)']';
        p->pos++;
    }

    while (p->pos < p->len) {
        const uint8_t c = (uint8_t)p->pat[p->pos];
        if (c == (uint8_t)']') {
            if (pending_dash) {
                summa_regex__cc_add_icase(&cc, (uint8_t)'-', icase);
            }
            p->pos++;
            closed = true;
            break;
        }

        if (c == (uint8_t)'-' && has_prev_char && !pending_dash) {
            pending_dash = true;
            dash_pos     = p->pos;
            p->pos++;
            continue;
        }

        bool                is_shorthand = false;
        SummaRegexCharClass sub_cc       = {};
        uint8_t             lit          = 0u;

        if (c == (uint8_t)'\\') {
            if (!summa_regex__parse_class_escape(p, &is_shorthand, &sub_cc, &lit)) {
                return SUMMA_REGEX__NO_NODE;
            }
        } else {
            lit = c;
            p->pos++;
        }

        if (is_shorthand) {
            if (pending_dash) {
                summa_regex__set_error(p->err, dash_pos, "invalid character range");
                return SUMMA_REGEX__NO_NODE;
            }
            summa_regex__cc_or(&cc, &sub_cc);
            has_prev_char = false;
        } else if (pending_dash) {
            if (prev_char > lit) {
                summa_regex__set_error(p->err, dash_pos, "invalid character range (out of order)");
                return SUMMA_REGEX__NO_NODE;
            }
            for (uint32_t b = prev_char; b <= (uint32_t)lit; b++) {
                summa_regex__cc_add_icase(&cc, (uint8_t)b, icase);
            }
            pending_dash  = false;
            has_prev_char = false;
        } else {
            summa_regex__cc_add_icase(&cc, lit, icase);
            has_prev_char = true;
            prev_char     = lit;
        }
    }

    if (!closed) {
        summa_regex__set_error(p->err, class_start, "unclosed character class");
        return SUMMA_REGEX__NO_NODE;
    }

    if (negated) {
        summa_regex__cc_invert(&cc);
    }

    const uint32_t class_idx = summa_regex__add_class(p, cc);
    if (class_idx == SUMMA_REGEX__NO_NODE) {
        return SUMMA_REGEX__NO_NODE;
    }
    return summa_regex__new_node(p,
                                 (SummaRegexAst){
                                     .kind  = SUMMA_REGEX__AST_CLASS,
                                     .first = class_idx,
                                     .next  = SUMMA_REGEX__NO_NODE,
                                 });
}

static uint32_t summa_regex__parse_escape(SummaRegexParser* const p) {
    const size_t esc_pos = p->pos;
    p->pos++; /* consume '\' */
    if (p->pos >= p->len) {
        summa_regex__set_error(p->err, esc_pos, "trailing backslash");
        return SUMMA_REGEX__NO_NODE;
    }

    const uint8_t       c  = (uint8_t)p->pat[p->pos++];
    SummaRegexCharClass cc = {};
    if (summa_regex__make_shorthand_class(c, &cc)) {
        const uint32_t class_idx = summa_regex__add_class(p, cc);
        if (class_idx == SUMMA_REGEX__NO_NODE) {
            return SUMMA_REGEX__NO_NODE;
        }
        return summa_regex__new_node(p,
                                     (SummaRegexAst){
                                         .kind  = SUMMA_REGEX__AST_CLASS,
                                         .first = class_idx,
                                         .next  = SUMMA_REGEX__NO_NODE,
                                     });
    }

    switch (c) {
    case 'b':
        return summa_regex__new_node(p,
                                     (SummaRegexAst){
                                         .kind  = SUMMA_REGEX__AST_ASSERT,
                                         .first = SUMMA_REGEX__ASSERT_WORD_BOUNDARY,
                                         .next  = SUMMA_REGEX__NO_NODE,
                                     });
    case 'B':
        return summa_regex__new_node(p,
                                     (SummaRegexAst){
                                         .kind  = SUMMA_REGEX__AST_ASSERT,
                                         .first = SUMMA_REGEX__ASSERT_NON_WORD_BOUNDARY,
                                         .next  = SUMMA_REGEX__NO_NODE,
                                     });
    case 'A':
        return summa_regex__new_node(p,
                                     (SummaRegexAst){
                                         .kind  = SUMMA_REGEX__AST_ASSERT,
                                         .first = SUMMA_REGEX__ASSERT_START_TEXT,
                                         .next  = SUMMA_REGEX__NO_NODE,
                                     });
    case 'z':
        return summa_regex__new_node(p,
                                     (SummaRegexAst){
                                         .kind  = SUMMA_REGEX__AST_ASSERT,
                                         .first = SUMMA_REGEX__ASSERT_END_TEXT,
                                         .next  = SUMMA_REGEX__NO_NODE,
                                     });
    case 'n':
        return summa_regex__new_node(p,
                                     (SummaRegexAst){
                                         .kind = SUMMA_REGEX__AST_BYTE,
                                         .byte = (uint8_t)'\n',
                                         .next = SUMMA_REGEX__NO_NODE,
                                     });
    case 'r':
        return summa_regex__new_node(p,
                                     (SummaRegexAst){
                                         .kind = SUMMA_REGEX__AST_BYTE,
                                         .byte = (uint8_t)'\r',
                                         .next = SUMMA_REGEX__NO_NODE,
                                     });
    case 't':
        return summa_regex__new_node(p,
                                     (SummaRegexAst){
                                         .kind = SUMMA_REGEX__AST_BYTE,
                                         .byte = (uint8_t)'\t',
                                         .next = SUMMA_REGEX__NO_NODE,
                                     });
    case 'f':
        return summa_regex__new_node(p,
                                     (SummaRegexAst){
                                         .kind = SUMMA_REGEX__AST_BYTE,
                                         .byte = (uint8_t)'\f',
                                         .next = SUMMA_REGEX__NO_NODE,
                                     });
    case 'v':
        return summa_regex__new_node(p,
                                     (SummaRegexAst){
                                         .kind = SUMMA_REGEX__AST_BYTE,
                                         .byte = (uint8_t)'\v',
                                         .next = SUMMA_REGEX__NO_NODE,
                                     });
    case '0':
        return summa_regex__new_node(p,
                                     (SummaRegexAst){
                                         .kind = SUMMA_REGEX__AST_BYTE,
                                         .byte = 0u,
                                         .next = SUMMA_REGEX__NO_NODE,
                                     });
    case 'x': {
        uint8_t byte_val = 0u;
        if (!summa_regex__parse_hex2(p, esc_pos, &byte_val)) {
            return SUMMA_REGEX__NO_NODE;
        }
        return summa_regex__new_node(p,
                                     (SummaRegexAst){
                                         .kind = SUMMA_REGEX__AST_BYTE,
                                         .byte = byte_val,
                                         .next = SUMMA_REGEX__NO_NODE,
                                     });
    }
    default:
        if (summa_regex__is_digit(c)) {
            summa_regex__set_error(p->err, esc_pos, "backreferences are not supported");
            return SUMMA_REGEX__NO_NODE;
        }
        if (summa_regex__is_alpha(c)) {
            summa_regex__set_error(p->err, esc_pos, "unsupported escape sequence");
            return SUMMA_REGEX__NO_NODE;
        }
        return summa_regex__new_node(p,
                                     (SummaRegexAst){
                                         .kind = SUMMA_REGEX__AST_BYTE,
                                         .byte = c,
                                         .next = SUMMA_REGEX__NO_NODE,
                                     });
    }
}

static bool summa_regex__parse_repeat_uint(SummaRegexParser* const p, const size_t q_pos, uint32_t* const out_val) {
    if (p->pos >= p->len || !summa_regex__is_digit((uint8_t)p->pat[p->pos])) {
        summa_regex__set_error(p->err, p->pos, "expected digit in repetition quantifier");
        return false;
    }
    size_t val = 0u;
    while (p->pos < p->len && summa_regex__is_digit((uint8_t)p->pat[p->pos])) {
        const size_t d = (size_t)((uint8_t)p->pat[p->pos] - (uint8_t)'0');
        if (val > (SIZE_MAX - d) / 10u) {
            summa_regex__set_error(p->err, q_pos, "repetition count overflow");
            return false;
        }
        val = val * 10u + d;
        if (val > p->opts.max_repeat) {
            summa_regex__set_error(p->err, q_pos, "repetition count exceeds max_repeat");
            return false;
        }
        p->pos++;
    }
    *out_val = (uint32_t)val;
    return true;
}

static bool
summa_regex__parse_braced_repeat(SummaRegexParser* const p, uint32_t* const out_min, uint32_t* const out_max) {
    const size_t q_pos = p->pos;
    p->pos++; /* consume '{' */

    uint32_t min_val = 0u;
    if (!summa_regex__parse_repeat_uint(p, q_pos, &min_val)) {
        return false;
    }
    if (p->pos >= p->len) {
        summa_regex__set_error(p->err, q_pos, "unclosed repetition brace");
        return false;
    }
    if (p->pat[p->pos] == '}') {
        p->pos++;
        *out_min = min_val;
        *out_max = min_val;
        return true;
    }
    if (p->pat[p->pos] != ',') {
        summa_regex__set_error(p->err, p->pos, "invalid repetition syntax");
        return false;
    }
    p->pos++; /* consume ',' */
    if (p->pos >= p->len) {
        summa_regex__set_error(p->err, q_pos, "unclosed repetition brace");
        return false;
    }
    if (p->pat[p->pos] == '}') {
        p->pos++;
        *out_min = min_val;
        *out_max = SUMMA_REGEX__REPEAT_INF;
        return true;
    }

    uint32_t max_val = 0u;
    if (!summa_regex__parse_repeat_uint(p, q_pos, &max_val)) {
        return false;
    }
    if (p->pos >= p->len || p->pat[p->pos] != '}') {
        summa_regex__set_error(p->err, q_pos, "unclosed repetition brace");
        return false;
    }
    p->pos++;
    if (min_val > max_val) {
        summa_regex__set_error(p->err, q_pos, "invalid repetition range (min > max)");
        return false;
    }
    *out_min = min_val;
    *out_max = max_val;
    return true;
}

static uint32_t summa_regex__parse_alt(SummaRegexParser* p, size_t depth);

static uint32_t summa_regex__parse_group(SummaRegexParser* const p, const size_t depth) {
    const size_t paren_pos = p->pos;
    if (depth + 1u > p->opts.max_depth) {
        summa_regex__set_error(p->err, paren_pos, "group nesting depth exceeds max_depth");
        return SUMMA_REGEX__NO_NODE;
    }
    p->pos++; /* consume '(' */

    uint32_t group_id = 0u;
    if (p->pos < p->len && p->pat[p->pos] == '?') {
        const size_t q_pos = p->pos;
        p->pos++;
        if (p->pos < p->len && p->pat[p->pos] == ':') {
            p->pos++;
        } else {
            summa_regex__set_error(p->err, q_pos, "unsupported group modifier");
            return SUMMA_REGEX__NO_NODE;
        }
    } else {
        if (p->group_count >= SUMMA_REGEX_MAX_GROUPS) {
            summa_regex__set_error(p->err, paren_pos, "too many capturing groups");
            return SUMMA_REGEX__NO_NODE;
        }
        group_id = p->group_count++;
    }

    const uint32_t inner = summa_regex__parse_alt(p, depth + 1u);
    if (inner == SUMMA_REGEX__NO_NODE) {
        return SUMMA_REGEX__NO_NODE;
    }
    if (p->pos >= p->len || p->pat[p->pos] != ')') {
        summa_regex__set_error(p->err, paren_pos, "unclosed group parenthesis");
        return SUMMA_REGEX__NO_NODE;
    }
    p->pos++;

    if (group_id == 0u) {
        return inner;
    }
    return summa_regex__new_node(p,
                                 (SummaRegexAst){
                                     .kind   = SUMMA_REGEX__AST_GROUP,
                                     .first  = inner,
                                     .second = group_id,
                                     .next   = SUMMA_REGEX__NO_NODE,
                                 });
}

static uint32_t summa_regex__parse_atom(SummaRegexParser* const p, const size_t depth) {
    const uint8_t c = (uint8_t)p->pat[p->pos];
    if (summa_regex__is_quantifier_char(c)) {
        summa_regex__set_error(p->err, p->pos, "nothing to repeat");
        return SUMMA_REGEX__NO_NODE;
    }

    switch (c) {
    case '(':
        return summa_regex__parse_group(p, depth);
    case '[':
        return summa_regex__parse_char_class(p);
    case '\\':
        return summa_regex__parse_escape(p);
    case '.':
        p->pos++;
        return summa_regex__new_node(p,
                                     (SummaRegexAst){
                                         .kind = SUMMA_REGEX__AST_ANY,
                                         .next = SUMMA_REGEX__NO_NODE,
                                     });
    case '^':
        p->pos++;
        return summa_regex__new_node(p,
                                     (SummaRegexAst){
                                         .kind  = SUMMA_REGEX__AST_ASSERT,
                                         .first = (p->opts.flags & SUMMA_REGEX_MULTILINE) != 0u
                                                      ? SUMMA_REGEX__ASSERT_START_LINE
                                                      : SUMMA_REGEX__ASSERT_START_TEXT,
                                         .next  = SUMMA_REGEX__NO_NODE,
                                     });
    case '$':
        p->pos++;
        return summa_regex__new_node(p,
                                     (SummaRegexAst){
                                         .kind  = SUMMA_REGEX__AST_ASSERT,
                                         .first = (p->opts.flags & SUMMA_REGEX_MULTILINE) != 0u
                                                      ? SUMMA_REGEX__ASSERT_END_LINE
                                                      : SUMMA_REGEX__ASSERT_END_TEXT,
                                         .next  = SUMMA_REGEX__NO_NODE,
                                     });
    default:
        p->pos++;
        return summa_regex__new_node(p,
                                     (SummaRegexAst){
                                         .kind = SUMMA_REGEX__AST_BYTE,
                                         .byte = c,
                                         .next = SUMMA_REGEX__NO_NODE,
                                     });
    }
}

static uint32_t summa_regex__parse_quantified(SummaRegexParser* const p, const size_t depth) {
    uint32_t atom = summa_regex__parse_atom(p, depth);
    if (atom == SUMMA_REGEX__NO_NODE) {
        return SUMMA_REGEX__NO_NODE;
    }

    if (p->pos < p->len && summa_regex__is_quantifier_char((uint8_t)p->pat[p->pos])) {
        uint32_t      min_val = 0u;
        uint32_t      max_val = 0u;
        const uint8_t q       = (uint8_t)p->pat[p->pos];

        if (q == (uint8_t)'*') {
            p->pos++;
            min_val = 0u;
            max_val = SUMMA_REGEX__REPEAT_INF;
        } else if (q == (uint8_t)'+') {
            p->pos++;
            min_val = 1u;
            max_val = SUMMA_REGEX__REPEAT_INF;
        } else if (q == (uint8_t)'?') {
            p->pos++;
            min_val = 0u;
            max_val = 1u;
        } else {
            if (!summa_regex__parse_braced_repeat(p, &min_val, &max_val)) {
                return SUMMA_REGEX__NO_NODE;
            }
        }

        bool lazy = false;
        if (p->pos < p->len && p->pat[p->pos] == '?') {
            lazy = true;
            p->pos++;
        }

        if (p->pos < p->len && summa_regex__is_quantifier_char((uint8_t)p->pat[p->pos])) {
            summa_regex__set_error(p->err, p->pos, "cannot stack quantifiers without grouping");
            return SUMMA_REGEX__NO_NODE;
        }

        atom = summa_regex__new_node(p,
                                     (SummaRegexAst){
                                         .kind   = SUMMA_REGEX__AST_REPEAT,
                                         .lazy   = lazy,
                                         .first  = atom,
                                         .second = min_val,
                                         .third  = max_val,
                                         .next   = SUMMA_REGEX__NO_NODE,
                                     });
    }
    return atom;
}

static uint32_t summa_regex__parse_concat(SummaRegexParser* const p, const size_t depth) {
    uint32_t head = SUMMA_REGEX__NO_NODE;
    uint32_t tail = SUMMA_REGEX__NO_NODE;

    while (p->pos < p->len && p->pat[p->pos] != '|' && p->pat[p->pos] != ')') {
        const uint32_t item = summa_regex__parse_quantified(p, depth);
        if (item == SUMMA_REGEX__NO_NODE) {
            return SUMMA_REGEX__NO_NODE;
        }
        if (head == SUMMA_REGEX__NO_NODE) {
            head = item;
            tail = item;
        } else {
            p->nodes[tail].next = item;
            tail                = item;
        }
    }

    if (head == SUMMA_REGEX__NO_NODE) {
        return summa_regex__new_node(p,
                                     (SummaRegexAst){
                                         .kind = SUMMA_REGEX__AST_EMPTY,
                                         .next = SUMMA_REGEX__NO_NODE,
                                     });
    }
    if (p->nodes[head].next == SUMMA_REGEX__NO_NODE) {
        return head;
    }
    return summa_regex__new_node(p,
                                 (SummaRegexAst){
                                     .kind  = SUMMA_REGEX__AST_CONCAT,
                                     .first = head,
                                     .next  = SUMMA_REGEX__NO_NODE,
                                 });
}

static uint32_t summa_regex__parse_alt(SummaRegexParser* const p, const size_t depth) {
    uint32_t head = summa_regex__parse_concat(p, depth);
    if (head == SUMMA_REGEX__NO_NODE) {
        return SUMMA_REGEX__NO_NODE;
    }
    if (p->pos >= p->len || p->pat[p->pos] != '|') {
        return head;
    }

    uint32_t tail = head;
    while (p->pos < p->len && p->pat[p->pos] == '|') {
        p->pos++;
        const uint32_t branch = summa_regex__parse_concat(p, depth);
        if (branch == SUMMA_REGEX__NO_NODE) {
            return SUMMA_REGEX__NO_NODE;
        }
        p->nodes[tail].next = branch;
        tail                = branch;
    }

    return summa_regex__new_node(p,
                                 (SummaRegexAst){
                                     .kind  = SUMMA_REGEX__AST_ALT,
                                     .first = head,
                                     .next  = SUMMA_REGEX__NO_NODE,
                                 });
}

/* ── Bytecode Compiler ───────────────────────────────────────────────────── */

static bool summa_regex__emit(SummaRegexCompiler* const c,
                              const SummaRegexOp        op,
                              const uint8_t             byte,
                              const uint32_t            x,
                              const uint32_t            y,
                              uint32_t* const           out_pc) {
    if ((size_t)c->prog_len >= c->max_states) {
        summa_regex__set_error(c->err, c->error_offset, "compiled NFA exceeds max_states");
        return false;
    }
    if (c->prog_len == c->prog_cap) {
        const size_t max_cap = c->max_states;
        size_t       new_cap = c->prog_cap == 0u ? 32u : (size_t)c->prog_cap * 2u;
        if (new_cap > max_cap) {
            new_cap = max_cap;
        }
        size_t alloc_bytes;
        if (!summa_regex__mul_size(new_cap, sizeof(SummaRegexInst), &alloc_bytes)) {
            summa_regex__set_error(c->err, c->error_offset, "out of memory");
            return false;
        }
        SummaRegexInst* resized = (SummaRegexInst*)realloc(c->prog, alloc_bytes);
        if (!resized) {
            summa_regex__set_error(c->err, c->error_offset, "out of memory");
            return false;
        }
        c->prog     = resized;
        c->prog_cap = (uint32_t)new_cap;
    }
    const uint32_t pc = c->prog_len++;
    c->prog[pc]       = (SummaRegexInst){
        .op   = (uint8_t)op,
        .byte = byte,
        .x    = x,
        .y    = y,
    };
    if (out_pc) {
        *out_pc = pc;
    }
    return true;
}

static bool summa_regex__compile_node(SummaRegexCompiler* c, uint32_t node_idx);

static bool summa_regex__compile_repeat(SummaRegexCompiler* const c, const SummaRegexAst* const node) {
    const uint32_t min_val = node->second;
    const uint32_t max_val = node->third;
    const bool     lazy    = node->lazy;

    if (max_val == SUMMA_REGEX__REPEAT_INF) {
        if (min_val == 0u) {
            const uint32_t loop_pc  = c->prog_len;
            uint32_t       split_pc = 0u;
            if (!summa_regex__emit(c, SUMMA_REGEX__OP_SPLIT, 0u, 0u, 0u, &split_pc)) {
                return false;
            }
            const uint32_t body_pc = c->prog_len;
            if (!summa_regex__compile_node(c, node->first)) {
                return false;
            }
            if (!summa_regex__emit(c, SUMMA_REGEX__OP_JMP, 0u, loop_pc, 0u, nullptr)) {
                return false;
            }
            const uint32_t end_pc = c->prog_len;
            if (!lazy) {
                c->prog[split_pc].x = body_pc;
                c->prog[split_pc].y = end_pc;
            } else {
                c->prog[split_pc].x = end_pc;
                c->prog[split_pc].y = body_pc;
            }
            return true;
        }

        for (uint32_t i = 0u; i + 1u < min_val; i++) {
            if (!summa_regex__compile_node(c, node->first)) {
                return false;
            }
        }
        const uint32_t body_pc = c->prog_len;
        if (!summa_regex__compile_node(c, node->first)) {
            return false;
        }
        uint32_t split_pc = 0u;
        if (!summa_regex__emit(c, SUMMA_REGEX__OP_SPLIT, 0u, 0u, 0u, &split_pc)) {
            return false;
        }
        const uint32_t end_pc = c->prog_len;
        if (!lazy) {
            c->prog[split_pc].x = body_pc;
            c->prog[split_pc].y = end_pc;
        } else {
            c->prog[split_pc].x = end_pc;
            c->prog[split_pc].y = body_pc;
        }
        return true;
    }

    for (uint32_t i = 0u; i < min_val; i++) {
        if (!summa_regex__compile_node(c, node->first)) {
            return false;
        }
    }

    const uint32_t opt_count  = max_val - min_val;
    uint32_t       patch_head = SUMMA_REGEX__NO_PATCH;
    for (uint32_t i = 0u; i < opt_count; i++) {
        uint32_t split_pc = 0u;
        if (!summa_regex__emit(c, SUMMA_REGEX__OP_SPLIT, 0u, 0u, 0u, &split_pc)) {
            return false;
        }
        if (!lazy) {
            c->prog[split_pc].x = c->prog_len;
            c->prog[split_pc].y = patch_head;
        } else {
            c->prog[split_pc].x = patch_head;
            c->prog[split_pc].y = c->prog_len;
        }
        patch_head = split_pc;
        if (!summa_regex__compile_node(c, node->first)) {
            return false;
        }
    }

    const uint32_t end_pc = c->prog_len;
    while (patch_head != SUMMA_REGEX__NO_PATCH) {
        uint32_t next_patch;
        if (!lazy) {
            next_patch            = c->prog[patch_head].y;
            c->prog[patch_head].y = end_pc;
        } else {
            next_patch            = c->prog[patch_head].x;
            c->prog[patch_head].x = end_pc;
        }
        patch_head = next_patch;
    }
    return true;
}

static bool summa_regex__compile_node(SummaRegexCompiler* const c, const uint32_t node_idx) {
    const SummaRegexAst* const node = &c->parser->nodes[node_idx];
    switch (node->kind) {
    case SUMMA_REGEX__AST_EMPTY:
        return true;

    case SUMMA_REGEX__AST_BYTE: {
        const uint8_t b     = node->byte;
        const bool    icase = (c->parser->opts.flags & SUMMA_REGEX_ICASE) != 0u && summa_regex__is_alpha(b);
        if (icase) {
            return summa_regex__emit(c, SUMMA_REGEX__OP_BYTE_ICASE, summa_regex__ascii_lower(b), 0u, 0u, nullptr);
        }
        return summa_regex__emit(c, SUMMA_REGEX__OP_BYTE, b, 0u, 0u, nullptr);
    }

    case SUMMA_REGEX__AST_ANY: {
        const SummaRegexOp op =
            (c->parser->opts.flags & SUMMA_REGEX_DOTALL) != 0u ? SUMMA_REGEX__OP_ANY_ALL : SUMMA_REGEX__OP_ANY;
        return summa_regex__emit(c, op, 0u, 0u, 0u, nullptr);
    }

    case SUMMA_REGEX__AST_CLASS:
        return summa_regex__emit(c, SUMMA_REGEX__OP_CLASS, 0u, node->first, 0u, nullptr);

    case SUMMA_REGEX__AST_ASSERT:
        return summa_regex__emit(c, SUMMA_REGEX__OP_ASSERT, (uint8_t)node->first, 0u, 0u, nullptr);

    case SUMMA_REGEX__AST_CONCAT: {
        uint32_t cur = node->first;
        while (cur != SUMMA_REGEX__NO_NODE) {
            if (!summa_regex__compile_node(c, cur)) {
                return false;
            }
            cur = c->parser->nodes[cur].next;
        }
        return true;
    }

    case SUMMA_REGEX__AST_ALT: {
        uint32_t jmp_head = SUMMA_REGEX__NO_PATCH;
        uint32_t cur      = node->first;
        while (cur != SUMMA_REGEX__NO_NODE) {
            const uint32_t next_branch = c->parser->nodes[cur].next;
            if (next_branch != SUMMA_REGEX__NO_NODE) {
                uint32_t split_pc = 0u;
                if (!summa_regex__emit(c, SUMMA_REGEX__OP_SPLIT, 0u, 0u, 0u, &split_pc)) {
                    return false;
                }
                c->prog[split_pc].x = c->prog_len;
                if (!summa_regex__compile_node(c, cur)) {
                    return false;
                }
                uint32_t jmp_pc = 0u;
                if (!summa_regex__emit(c, SUMMA_REGEX__OP_JMP, 0u, jmp_head, 0u, &jmp_pc)) {
                    return false;
                }
                jmp_head            = jmp_pc;
                c->prog[split_pc].y = c->prog_len;
            } else {
                if (!summa_regex__compile_node(c, cur)) {
                    return false;
                }
            }
            cur = next_branch;
        }
        const uint32_t end_pc = c->prog_len;
        while (jmp_head != SUMMA_REGEX__NO_PATCH) {
            const uint32_t next_jmp = c->prog[jmp_head].x;
            c->prog[jmp_head].x     = end_pc;
            jmp_head                = next_jmp;
        }
        return true;
    }

    case SUMMA_REGEX__AST_GROUP: {
        const uint32_t slot_start = node->second * 2u;
        const uint32_t slot_end   = slot_start + 1u;
        if (!summa_regex__emit(c, SUMMA_REGEX__OP_SAVE, 0u, slot_start, 0u, nullptr)) {
            return false;
        }
        if (!summa_regex__compile_node(c, node->first)) {
            return false;
        }
        return summa_regex__emit(c, SUMMA_REGEX__OP_SAVE, 0u, slot_end, 0u, nullptr);
    }

    case SUMMA_REGEX__AST_REPEAT:
        return summa_regex__compile_repeat(c, node);
    }
    return false;
}

/* Collects the bytes a match can start with, by walking the program up to its first consuming instructions. */
static void summa_regex__analyze_prefix(SummaRegex* const re) {
    uint32_t pc = 0u;
    while (pc < re->prog_len && re->prog[pc].op == SUMMA_REGEX__OP_SAVE) {
        pc++;
    }
    if (pc < re->prog_len && re->prog[pc].op == SUMMA_REGEX__OP_ASSERT &&
        re->prog[pc].byte == SUMMA_REGEX__ASSERT_START_TEXT) {
        re->starts_with_start_text = true;
        return;
    }

    bool* const     seen  = calloc(re->prog_len, sizeof(*seen));
    uint32_t* const stack = malloc(((size_t)re->prog_len * 2u + 1u) * sizeof(*stack));
    bool            known = seen && stack;
    uint32_t        sp    = 0u;
    if (known) {
        stack[sp++] = 0u;
    }
    while (known && sp > 0u) {
        pc = stack[--sp];
        if (seen[pc]) {
            continue;
        }
        seen[pc]                  = true;
        const SummaRegexInst inst = re->prog[pc];
        switch (inst.op) {
        case SUMMA_REGEX__OP_JMP:
            stack[sp++] = inst.x;
            break;
        case SUMMA_REGEX__OP_SPLIT:
            stack[sp++] = inst.x;
            stack[sp++] = inst.y;
            break;
        case SUMMA_REGEX__OP_SAVE:
        case SUMMA_REGEX__OP_ASSERT: /* may fail, which only makes the set larger than it has to be */
            stack[sp++] = pc + 1u;
            break;
        case SUMMA_REGEX__OP_BYTE:
        case SUMMA_REGEX__OP_BYTE_ICASE:
        case SUMMA_REGEX__OP_CLASS:
            for (uint32_t b = 0u; b < 256u; b++) {
                const uint8_t byte =
                    inst.op == SUMMA_REGEX__OP_BYTE_ICASE ? summa_regex__ascii_lower((uint8_t)b) : (uint8_t)b;
                if (inst.op == SUMMA_REGEX__OP_CLASS ? summa_regex__cc_has(&re->classes[inst.x], byte)
                                                     : byte == inst.byte) {
                    re->first.bits[b / 64u] |= UINT64_C(1) << (b % 64u);
                }
            }
            break;
        default: /* matches the empty string, or nearly any byte */
            known = false;
            break;
        }
    }
    free(seen);
    free(stack);
    re->has_first  = known;
    uint32_t count = 0u;
    for (uint32_t b = 0u; known && b < 256u; b++) {
        if (summa_regex__cc_has(&re->first, (uint8_t)b)) {
            re->first_byte = (uint8_t)b;
            count++;
        }
    }
    re->has_first_byte = count == 1u;
}

/* The first position from `pos` on where a match can start, or SUMMA_REGEX__UNSET when there is none. */
static size_t
summa_regex__next_start(const SummaRegex* const re, const char* const text, const size_t len, size_t pos) {
    if (!re->has_first) {
        return pos;
    }
    if (re->has_first_byte) {
        const char* const hit = pos < len ? (const char*)memchr(text + pos, re->first_byte, len - pos) : nullptr;
        return hit ? (size_t)(hit - text) : SUMMA_REGEX__UNSET;
    }
    while (pos < len && !summa_regex__cc_has(&re->first, (uint8_t)text[pos])) {
        pos++;
    }
    return pos < len ? pos : SUMMA_REGEX__UNSET;
}

/* ── Compilation API ─────────────────────────────────────────────────────── */

SummaRegexCompileOptions summa_regex_default_compile_options(void) {
    return (SummaRegexCompileOptions){
        .flags      = SUMMA_REGEX_NONE,
        .max_states = SUMMA_REGEX_DEFAULT_MAX_STATES,
        .max_repeat = SUMMA_REGEX_DEFAULT_MAX_REPEAT,
        .max_depth  = SUMMA_REGEX_DEFAULT_MAX_DEPTH,
    };
}

SummaRegex* summa_regex_compile_opts(const char* const                     pattern,
                                     const SummaRegexCompileOptions* const opts,
                                     SummaRegexError* const                err) {
    summa_regex__set_ok(err);
    if (!pattern) {
        summa_regex__set_error(err, 0u, "null pattern");
        return nullptr;
    }

    SummaRegexCompileOptions eff = summa_regex_default_compile_options();
    if (opts) {
        eff.flags = opts->flags;
        if (opts->max_states > 0u) {
            eff.max_states = opts->max_states;
        }
        if (opts->max_repeat > 0u) {
            eff.max_repeat = opts->max_repeat;
        }
        if (opts->max_depth > 0u) {
            eff.max_depth = opts->max_depth;
        }
    }
    if (eff.max_states > (size_t)(UINT32_MAX - 1u)) {
        eff.max_states = (size_t)(UINT32_MAX - 1u);
    }
    if (eff.max_repeat > (size_t)(UINT32_MAX - 1u)) {
        eff.max_repeat = (size_t)(UINT32_MAX - 1u);
    }

    const size_t     pat_len = strlen(pattern);
    SummaRegexParser parser  = {
        .pat         = pattern,
        .len         = pat_len,
        .pos         = 0u,
        .opts        = eff,
        .err         = err,
        .nodes       = nullptr,
        .node_len    = 0u,
        .node_cap    = 0u,
        .classes     = nullptr,
        .class_len   = 0u,
        .class_cap   = 0u,
        .group_count = 1u,
    };

    const uint32_t root = summa_regex__parse_alt(&parser, 0u);
    if (root == SUMMA_REGEX__NO_NODE) {
        free(parser.nodes);
        free(parser.classes);
        return nullptr;
    }
    if (parser.pos < parser.len) {
        if (parser.pat[parser.pos] == ')') {
            summa_regex__set_error(err, parser.pos, "unmatched closing parenthesis");
        } else {
            summa_regex__set_error(err, parser.pos, "unexpected trailing token");
        }
        free(parser.nodes);
        free(parser.classes);
        return nullptr;
    }

    SummaRegexCompiler compiler = {
        .parser       = &parser,
        .prog         = nullptr,
        .prog_len     = 0u,
        .prog_cap     = 0u,
        .max_states   = eff.max_states,
        .err          = err,
        .error_offset = pat_len,
    };

    const bool ok = summa_regex__emit(&compiler, SUMMA_REGEX__OP_SAVE, 0u, 0u, 0u, nullptr) &&
                    summa_regex__compile_node(&compiler, root) &&
                    summa_regex__emit(&compiler, SUMMA_REGEX__OP_SAVE, 0u, 1u, 0u, nullptr) &&
                    summa_regex__emit(&compiler, SUMMA_REGEX__OP_MATCH, 0u, 0u, 0u, nullptr);

    free(parser.nodes);
    parser.nodes = nullptr;

    if (!ok) {
        free(compiler.prog);
        free(parser.classes);
        return nullptr;
    }

    SummaRegex* const re = (SummaRegex*)calloc(1u, sizeof(SummaRegex));
    if (!re) {
        free(compiler.prog);
        free(parser.classes);
        summa_regex__set_error(err, pat_len, "out of memory");
        return nullptr;
    }

    re->prog        = compiler.prog;
    re->prog_len    = compiler.prog_len;
    re->classes     = parser.classes;
    re->class_len   = parser.class_len;
    re->group_count = parser.group_count;
    re->flags       = eff.flags;
    summa_regex__analyze_prefix(re);
    return re;
}

SummaRegex* summa_regex_compile(const char* const pattern, const uint32_t flags, SummaRegexError* const err) {
    SummaRegexCompileOptions opts = summa_regex_default_compile_options();
    opts.flags                    = flags;
    return summa_regex_compile_opts(pattern, &opts, err);
}

void summa_regex_free(SummaRegex* const re) {
    if (!re) {
        return;
    }
    free(re->prog);
    free(re->classes);
    free(re);
}

size_t summa_regex_group_count(const SummaRegex* const re) {
    return re ? (size_t)re->group_count : 0u;
}

/* ── PikeVM Execution Engine ─────────────────────────────────────────────── */

static void summa_regex__vm_free(SummaRegexVm* const vm) {
    if (!vm->use_heap) {
        return;
    }
    free(vm->heap_pcs);
    free(vm->heap_caps);
    free(vm->heap_seen_gen);
    free(vm->heap_dfs);
    vm->heap_pcs      = nullptr;
    vm->heap_caps     = nullptr;
    vm->heap_seen_gen = nullptr;
    vm->heap_dfs      = nullptr;
    vm->use_heap      = false;
}

static bool summa_regex__vm_init(SummaRegexVm* const vm, const SummaRegex* const re, const bool need_caps) {
    const uint32_t p_len = re->prog_len;
    const uint32_t slots = need_caps ? re->group_count * 2u : 0u;
    vm->prog_len         = p_len;
    vm->num_slots        = slots;
    vm->gen              = 0u;

    size_t list_caps_len = 0u;
    if (!summa_regex__mul_size((size_t)p_len, (size_t)slots, &list_caps_len)) {
        return false;
    }
    const size_t dfs_cap = (size_t)p_len * 2u + 2u;

    if (p_len <= SUMMA_REGEX__INLINE_STATES && slots <= SUMMA_REGEX__INLINE_SLOTS &&
        list_caps_len <= SUMMA_REGEX__INLINE_CAPS_LEN && dfs_cap <= SUMMA_REGEX__INLINE_DFS_LEN) {
        /* The other arrays are written before they are read, and too big to clear for every call. */
        memset(vm->inline_seen_gen, 0, (size_t)p_len * sizeof(uint32_t));
        vm->use_heap  = false;
        vm->curr_pcs  = vm->inline_curr_pcs;
        vm->next_pcs  = vm->inline_next_pcs;
        vm->curr_caps = vm->inline_curr_caps;
        vm->next_caps = vm->inline_next_caps;
        vm->work_caps = vm->inline_work_caps;
        vm->init_caps = vm->inline_init_caps;
        vm->best_caps = vm->inline_best_caps;
        vm->seen_gen  = vm->inline_seen_gen;
        vm->dfs       = vm->inline_dfs;
        vm->dfs_cap   = (uint32_t)dfs_cap;
        return true;
    }

    vm->use_heap  = true;
    vm->heap_caps = nullptr;
    vm->curr_caps = nullptr;
    vm->next_caps = nullptr;
    vm->work_caps = nullptr;
    vm->init_caps = nullptr;
    vm->best_caps = nullptr;
    size_t total_pcs_count;
    if (!summa_regex__mul_size((size_t)p_len, 2u, &total_pcs_count)) {
        return false;
    }
    size_t pcs_bytes;
    size_t seen_bytes;
    size_t dfs_bytes;
    if (!summa_regex__mul_size(total_pcs_count, sizeof(uint32_t), &pcs_bytes) ||
        !summa_regex__mul_size((size_t)p_len, sizeof(uint32_t), &seen_bytes) ||
        !summa_regex__mul_size(dfs_cap, sizeof(SummaRegexDfsFrame), &dfs_bytes)) {
        return false;
    }

    vm->heap_pcs      = (uint32_t*)malloc(pcs_bytes);
    vm->heap_seen_gen = (uint32_t*)calloc((size_t)p_len, sizeof(uint32_t));
    vm->heap_dfs      = (SummaRegexDfsFrame*)malloc(dfs_bytes);
    if (!vm->heap_pcs || !vm->heap_seen_gen || !vm->heap_dfs) {
        summa_regex__vm_free(vm);
        return false;
    }

    if (need_caps) {
        size_t two_lists;
        size_t extra_slots;
        size_t total_caps;
        size_t caps_bytes;
        if (!summa_regex__mul_size(list_caps_len, 2u, &two_lists) ||
            !summa_regex__mul_size((size_t)slots, 3u, &extra_slots) ||
            !summa_regex__add_size(two_lists, extra_slots, &total_caps) ||
            !summa_regex__mul_size(total_caps, sizeof(size_t), &caps_bytes)) {
            summa_regex__vm_free(vm);
            return false;
        }
        vm->heap_caps = (size_t*)malloc(caps_bytes);
        if (!vm->heap_caps) {
            summa_regex__vm_free(vm);
            return false;
        }
        vm->curr_caps = vm->heap_caps;
        vm->next_caps = vm->heap_caps + list_caps_len;
        vm->work_caps = vm->heap_caps + two_lists;
        vm->init_caps = vm->work_caps + slots;
        vm->best_caps = vm->init_caps + slots;
    }

    vm->curr_pcs = vm->heap_pcs;
    vm->next_pcs = vm->heap_pcs + p_len;
    vm->seen_gen = vm->heap_seen_gen;
    vm->dfs      = vm->heap_dfs;
    vm->dfs_cap  = (uint32_t)dfs_cap;
    return true;
}

static uint32_t summa_regex__vm_next_gen(SummaRegexVm* const vm) {
    if (vm->gen == UINT32_MAX) {
        memset(vm->seen_gen, 0, (size_t)vm->prog_len * sizeof(uint32_t));
        vm->gen = 0u;
    }
    vm->gen++;
    return vm->gen;
}

static bool summa_regex__eval_assert(const uint8_t kind, const char* const text, const size_t len, const size_t pos) {
    switch (kind) {
    case SUMMA_REGEX__ASSERT_START_TEXT:
        return pos == 0u;
    case SUMMA_REGEX__ASSERT_END_TEXT:
        return pos == len;
    case SUMMA_REGEX__ASSERT_START_LINE:
        return pos == 0u || text[pos - 1u] == '\n';
    case SUMMA_REGEX__ASSERT_END_LINE:
        return pos == len || text[pos] == '\n';
    case SUMMA_REGEX__ASSERT_WORD_BOUNDARY: {
        const bool lw = pos > 0u && summa_regex__is_word((uint8_t)text[pos - 1u]);
        const bool rw = pos < len && summa_regex__is_word((uint8_t)text[pos]);
        return lw != rw;
    }
    case SUMMA_REGEX__ASSERT_NON_WORD_BOUNDARY: {
        const bool lw = pos > 0u && summa_regex__is_word((uint8_t)text[pos - 1u]);
        const bool rw = pos < len && summa_regex__is_word((uint8_t)text[pos]);
        return lw == rw;
    }
    default:
        return false;
    }
}

static void summa_regex__add_thread(SummaRegexVm* const         vm,
                                    const SummaRegex* const     re,
                                    SummaRegexThreadList* const list,
                                    const uint32_t              start_pc,
                                    const size_t* const         in_caps,
                                    const char* const           text,
                                    const size_t                len,
                                    const size_t                pos,
                                    const uint32_t              gen,
                                    const bool                  need_caps) {
    if (vm->seen_gen[start_pc] == gen) {
        return;
    }
    if (need_caps && vm->num_slots > 0u) {
        memcpy(vm->work_caps, in_caps, (size_t)vm->num_slots * sizeof(size_t));
    }

    uint32_t sp   = 0u;
    vm->dfs[sp++] = (SummaRegexDfsFrame){.is_undo = false, .pc_or_slot = start_pc, .old_val = 0u};

    while (sp > 0u) {
        const SummaRegexDfsFrame f = vm->dfs[--sp];
        if (f.is_undo) {
            vm->work_caps[f.pc_or_slot] = f.old_val;
            continue;
        }
        const uint32_t pc = f.pc_or_slot;
        if (vm->seen_gen[pc] == gen) {
            continue;
        }
        vm->seen_gen[pc] = gen;

        const SummaRegexInst inst = re->prog[pc];
        switch (inst.op) {
        case SUMMA_REGEX__OP_JMP:
            vm->dfs[sp++] = (SummaRegexDfsFrame){.is_undo = false, .pc_or_slot = inst.x, .old_val = 0u};
            break;

        case SUMMA_REGEX__OP_SPLIT:
            vm->dfs[sp++] = (SummaRegexDfsFrame){.is_undo = false, .pc_or_slot = inst.y, .old_val = 0u};
            vm->dfs[sp++] = (SummaRegexDfsFrame){.is_undo = false, .pc_or_slot = inst.x, .old_val = 0u};
            break;

        case SUMMA_REGEX__OP_SAVE:
            if (need_caps) {
                vm->dfs[sp++] = (SummaRegexDfsFrame){
                    .is_undo    = true,
                    .pc_or_slot = inst.x,
                    .old_val    = vm->work_caps[inst.x],
                };
                vm->work_caps[inst.x] = pos;
            }
            vm->dfs[sp++] = (SummaRegexDfsFrame){.is_undo = false, .pc_or_slot = pc + 1u, .old_val = 0u};
            break;

        case SUMMA_REGEX__OP_ASSERT:
            if (summa_regex__eval_assert(inst.byte, text, len, pos)) {
                vm->dfs[sp++] = (SummaRegexDfsFrame){.is_undo = false, .pc_or_slot = pc + 1u, .old_val = 0u};
            }
            break;

        default: {
            const uint32_t idx = list->len++;
            list->pcs[idx]     = pc;
            if (need_caps && vm->num_slots > 0u) {
                memcpy(&list->caps[(size_t)idx * (size_t)vm->num_slots],
                       vm->work_caps,
                       (size_t)vm->num_slots * sizeof(size_t));
            }
            break;
        }
        }
    }
}

static bool summa_regex__exec_vm(SummaRegexVm* const     vm,
                                 const SummaRegex* const re,
                                 const char* const       text,
                                 const size_t            len,
                                 const size_t            start_offset,
                                 const bool              anchored_start_in,
                                 const bool              anchored_end,
                                 const bool              need_caps,
                                 SummaRegexMatch* const  out) {
    bool anchored_start = anchored_start_in;
    if (re->starts_with_start_text && !anchored_start) {
        if (start_offset > 0u) {
            return false;
        }
        anchored_start = true;
    }

    if (need_caps) {
        for (uint32_t s = 0u; s < vm->num_slots; s++) {
            vm->init_caps[s] = SUMMA_REGEX__UNSET;
            vm->best_caps[s] = SUMMA_REGEX__UNSET;
        }
    }

    SummaRegexThreadList curr = {.pcs = vm->curr_pcs, .caps = vm->curr_caps, .len = 0u};
    SummaRegexThreadList next = {.pcs = vm->next_pcs, .caps = vm->next_caps, .len = 0u};

    size_t pos = start_offset;
    if (!anchored_start) {
        pos = summa_regex__next_start(re, text, len, pos);
        if (pos == SUMMA_REGEX__UNSET) {
            return false;
        }
    }

    uint32_t curr_gen = summa_regex__vm_next_gen(vm);
    bool     matched  = false;

    for (; pos <= len; pos++) {
        if (!matched && (!anchored_start || pos == start_offset)) {
            if (!anchored_start && curr.len == 0u) {
                const size_t start = summa_regex__next_start(re, text, len, pos);
                if (start == SUMMA_REGEX__UNSET) {
                    break;
                }
                pos = start;
            }
            summa_regex__add_thread(vm, re, &curr, 0u, vm->init_caps, text, len, pos, curr_gen, need_caps);
        }

        if (curr.len == 0u && (matched || anchored_start)) {
            break;
        }

        next.len                = 0u;
        const uint32_t next_gen = summa_regex__vm_next_gen(vm);
        const uint8_t  ch       = pos < len ? (uint8_t)text[pos] : 0u;

        for (uint32_t i = 0u; i < curr.len; i++) {
            const uint32_t       pc   = curr.pcs[i];
            const SummaRegexInst inst = re->prog[pc];

            if (inst.op == SUMMA_REGEX__OP_MATCH) {
                if (anchored_end && pos != len) {
                    continue;
                }
                matched = true;
                if (!need_caps) {
                    return true;
                }
                if (vm->num_slots > 0u) {
                    memcpy(vm->best_caps,
                           &curr.caps[(size_t)i * (size_t)vm->num_slots],
                           (size_t)vm->num_slots * sizeof(size_t));
                }
                break;
            }

            if (pos >= len) {
                continue;
            }

            bool byte_ok = false;
            switch (inst.op) {
            case SUMMA_REGEX__OP_BYTE:
                byte_ok = (ch == inst.byte);
                break;
            case SUMMA_REGEX__OP_BYTE_ICASE:
                byte_ok = (summa_regex__ascii_lower(ch) == inst.byte);
                break;
            case SUMMA_REGEX__OP_ANY:
                byte_ok = (ch != (uint8_t)'\n');
                break;
            case SUMMA_REGEX__OP_ANY_ALL:
                byte_ok = true;
                break;
            case SUMMA_REGEX__OP_CLASS:
                byte_ok = summa_regex__cc_has(&re->classes[inst.x], ch);
                break;
            default:
                break;
            }

            if (byte_ok) {
                const size_t* const tcaps = need_caps ? &curr.caps[(size_t)i * (size_t)vm->num_slots] : nullptr;
                summa_regex__add_thread(vm, re, &next, pc + 1u, tcaps, text, len, pos + 1u, next_gen, need_caps);
            }
        }

        const SummaRegexThreadList tmp = curr;
        curr                           = next;
        next                           = tmp;
        curr_gen                       = next_gen;

        if (curr.len == 0u && (matched || anchored_start)) {
            break;
        }
    }

    if (!matched) {
        return false;
    }

    if (out) {
        *out             = (SummaRegexMatch){};
        out->matched     = true;
        out->start       = vm->best_caps[0];
        out->end         = vm->best_caps[1];
        out->group_count = re->group_count;
        for (uint32_t g = 0u; g < re->group_count; g++) {
            const size_t s = vm->best_caps[g * 2u];
            const size_t e = vm->best_caps[g * 2u + 1u];
            if (s != SUMMA_REGEX__UNSET && e != SUMMA_REGEX__UNSET) {
                out->groups[g] = (SummaRegexCapture){
                    .matched = true,
                    .start   = s,
                    .end     = e,
                };
            }
        }
    }
    return true;
}

static void
summa_regex__clear_match_outputs(SummaRegexCapture* const caps, const size_t max_caps, SummaRegexMatch* const out) {
    if (caps) {
        for (size_t i = 0u; i < max_caps; i++) {
            caps[i] = (SummaRegexCapture){};
        }
    }
    if (out) {
        *out = (SummaRegexMatch){};
    }
}

static bool summa_regex__find_internal(const SummaRegex* const  re,
                                       const char* const        text,
                                       const size_t             len,
                                       const size_t             start_offset,
                                       const bool               anchored_start,
                                       const bool               anchored_end,
                                       SummaRegexCapture* const caps,
                                       const size_t             max_caps,
                                       SummaRegexMatch* const   out) {
    summa_regex__clear_match_outputs(caps, max_caps, out);
    if (!re || (!text && len > 0u) || len == SIZE_MAX || start_offset > len) {
        return false;
    }
    /* Setting up the machine costs more than ruling out most texts. */
    if (!anchored_start && summa_regex__next_start(re, text, len, start_offset) == SUMMA_REGEX__UNSET) {
        return false;
    }

    SummaRegexVm vm;
    if (!summa_regex__vm_init(&vm, re, true)) {
        return false;
    }

    SummaRegexMatch m = {};
    const bool hit    = summa_regex__exec_vm(&vm, re, text, len, start_offset, anchored_start, anchored_end, true, &m);
    summa_regex__vm_free(&vm);

    if (!hit) {
        return false;
    }
    if (out) {
        *out = m;
    }
    if (caps && max_caps > 0u) {
        const size_t copy_n = m.group_count < max_caps ? m.group_count : max_caps;
        for (size_t i = 0u; i < copy_n; i++) {
            caps[i] = m.groups[i];
        }
    }
    return true;
}

/* ── Matching & Replacement API ──────────────────────────────────────────── */

bool summa_regex_is_match(const SummaRegex* const re, const char* const text, const size_t len) {
    if (!re || (!text && len > 0u) || len == SIZE_MAX) {
        return false;
    }
    SummaRegexVm vm;
    if (!summa_regex__vm_init(&vm, re, false)) {
        return false;
    }
    const bool hit = summa_regex__exec_vm(&vm, re, text, len, 0u, false, false, false, nullptr);
    summa_regex__vm_free(&vm);
    return hit;
}

bool summa_regex_find(const SummaRegex* const  re,
                      const char* const        text,
                      const size_t             len,
                      SummaRegexCapture* const caps,
                      const size_t             max_caps,
                      SummaRegexMatch* const   out) {
    return summa_regex__find_internal(re, text, len, 0u, false, false, caps, max_caps, out);
}

bool summa_regex_find_at(const SummaRegex* const  re,
                         const char* const        text,
                         const size_t             len,
                         const size_t             start_offset,
                         SummaRegexCapture* const caps,
                         const size_t             max_caps,
                         SummaRegexMatch* const   out) {
    return summa_regex__find_internal(re, text, len, start_offset, false, false, caps, max_caps, out);
}

bool summa_regex_full_match(const SummaRegex* const  re,
                            const char* const        text,
                            const size_t             len,
                            SummaRegexCapture* const caps,
                            const size_t             max_caps,
                            SummaRegexMatch* const   out) {
    return summa_regex__find_internal(re, text, len, 0u, true, true, caps, max_caps, out);
}

size_t summa_regex_find_all(const SummaRegex* const re,
                            const char* const       text,
                            const size_t            len,
                            SummaRegexMatch* const  out_matches,
                            const size_t            max_matches) {
    if (!re || (!text && len > 0u) || len == SIZE_MAX) {
        return 0u;
    }

    SummaRegexVm vm;
    if (!summa_regex__vm_init(&vm, re, true)) {
        return 0u;
    }

    size_t pos   = 0u;
    size_t count = 0u;
    while (pos <= len) {
        SummaRegexMatch m = {};
        if (!summa_regex__exec_vm(&vm, re, text, len, pos, false, false, true, &m)) {
            break;
        }
        if (out_matches && count < max_matches) {
            out_matches[count] = m;
        }
        count++;
        if (m.end > m.start) {
            pos = m.end;
        } else {
            if (m.end >= len) {
                break;
            }
            pos = m.end + 1u;
        }
    }

    summa_regex__vm_free(&vm);
    return count;
}

/* ── Writer & Replace All ────────────────────────────────────────────────── */

static bool summa_regex__writer_reserve(SummaRegexWriter* const w, const size_t extra) {
    if (extra > SIZE_MAX - w->len) {
        return false;
    }
    const size_t needed = w->len + extra;
    if (needed <= w->cap) {
        return true;
    }
    size_t new_cap = w->cap == 0u ? 64u : w->cap;
    while (new_cap < needed) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = needed;
            break;
        }
        new_cap *= 2u;
    }
    char* resized = (char*)realloc(w->data, new_cap);
    if (!resized) {
        return false;
    }
    w->data = resized;
    w->cap  = new_cap;
    return true;
}

static bool summa_regex__writer_byte(SummaRegexWriter* const w, const char b) {
    if (!summa_regex__writer_reserve(w, 1u)) {
        return false;
    }
    w->data[w->len++] = b;
    return true;
}

static bool summa_regex__writer_bytes(SummaRegexWriter* const w, const char* const src, const size_t len) {
    if (len == 0u) {
        return true;
    }
    if (!summa_regex__writer_reserve(w, len)) {
        return false;
    }
    memcpy(w->data + w->len, src, len);
    w->len += len;
    return true;
}

static bool summa_regex__append_group(SummaRegexWriter* const      w,
                                      const SummaRegexMatch* const m,
                                      const char* const            text,
                                      const size_t                 group_idx) {
    if (group_idx < m->group_count && m->groups[group_idx].matched) {
        const size_t s = m->groups[group_idx].start;
        const size_t e = m->groups[group_idx].end;
        return summa_regex__writer_bytes(w, text + s, e - s);
    }
    return true;
}

static bool summa_regex__append_replacement(SummaRegexWriter* const      w,
                                            const SummaRegexMatch* const m,
                                            const char* const            text,
                                            const char* const            replacement) {
    const char* r = replacement;
    while (*r != '\0') {
        if (*r != '$') {
            if (!summa_regex__writer_byte(w, *r)) {
                return false;
            }
            r++;
            continue;
        }

        const char next = r[1];
        if (next == '\0') {
            if (!summa_regex__writer_byte(w, '$')) {
                return false;
            }
            r++;
        } else if (next == '$') {
            if (!summa_regex__writer_byte(w, '$')) {
                return false;
            }
            r += 2;
        } else if (next == '&') {
            if (!summa_regex__append_group(w, m, text, 0u)) {
                return false;
            }
            r += 2;
        } else if (summa_regex__is_digit((uint8_t)next)) {
            const size_t idx = (size_t)((uint8_t)next - (uint8_t)'0');
            if (!summa_regex__append_group(w, m, text, idx)) {
                return false;
            }
            r += 2;
        } else if (next == '{' && summa_regex__is_digit((uint8_t)r[2])) {
            const char* p        = r + 2;
            size_t      idx      = 0u;
            bool        overflow = false;
            while (summa_regex__is_digit((uint8_t)*p)) {
                const size_t d = (size_t)((uint8_t)*p - (uint8_t)'0');
                if (idx > (SIZE_MAX - d) / 10u) {
                    overflow = true;
                    break;
                }
                idx = idx * 10u + d;
                p++;
            }
            if (!overflow && *p == '}') {
                if (!summa_regex__append_group(w, m, text, idx)) {
                    return false;
                }
                r = p + 1;
            } else {
                if (!summa_regex__writer_byte(w, '$')) {
                    return false;
                }
                r++;
            }
        } else {
            if (!summa_regex__writer_byte(w, '$')) {
                return false;
            }
            r++;
        }
    }
    return true;
}

char* summa_regex_replace_all(const SummaRegex* const re,
                              const char* const       text,
                              const size_t            len,
                              const char* const       replacement,
                              bool* const             out_ok) {
    if (out_ok) {
        *out_ok = false;
    }
    if (!re || (!text && len > 0u) || !replacement || len == SIZE_MAX) {
        return nullptr;
    }

    SummaRegexVm vm;
    if (!summa_regex__vm_init(&vm, re, true)) {
        return nullptr;
    }

    SummaRegexWriter w           = {};
    size_t           pos         = 0u;
    size_t           last_copied = 0u;
    bool             ok          = true;

    while (pos <= len) {
        SummaRegexMatch m = {};
        if (!summa_regex__exec_vm(&vm, re, text, len, pos, false, false, true, &m)) {
            break;
        }
        if (m.start > last_copied) {
            if (!summa_regex__writer_bytes(&w, text + last_copied, m.start - last_copied)) {
                ok = false;
                break;
            }
        }
        if (!summa_regex__append_replacement(&w, &m, text, replacement)) {
            ok = false;
            break;
        }
        last_copied = m.end;
        if (m.end > m.start) {
            pos = m.end;
        } else {
            if (m.end >= len) {
                break;
            }
            pos = m.end + 1u;
        }
    }

    summa_regex__vm_free(&vm);

    if (ok && last_copied < len) {
        ok = summa_regex__writer_bytes(&w, text + last_copied, len - last_copied);
    }
    if (ok) {
        ok = summa_regex__writer_byte(&w, '\0');
    }
    if (!ok) {
        free(w.data);
        return nullptr;
    }
    if (out_ok) {
        *out_ok = true;
    }
    return w.data;
}

void summa_regex_free_string(char* const str) {
    free(str);
}

#endif /* SUMMA_REGEX_IMPLEMENTATION_ONCE */
#endif /* SUMMA_REGEX_IMPLEMENTATION */
