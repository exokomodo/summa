#ifndef SUMMA_MARKDOWN_H
#define SUMMA_MARKDOWN_H

/*
 * summa/markdown/markdown.h — CommonMark & GFM Markdown AST parser, safe HTML5,
 * ANSI terminal, and plain-text renderers with TOC extraction.
 *
 * Zero external dependencies. C23.
 * Define SUMMA_MARKDOWN_IMPLEMENTATION in one translation unit before including.
 */

#include <stdbool.h>
#include <stddef.h>

/* ── Types ────────────────────────────────────────────────────────────────── */

typedef enum {
    SUMMA_MD_OK = 0,
    SUMMA_MD_ERR_INVALID_ARG,
    SUMMA_MD_ERR_OOM,
    SUMMA_MD_ERR_DEPTH_LIMIT,
} SummaMdError;

typedef enum {
    SUMMA_MD_ALIGN_NONE = 0,
    SUMMA_MD_ALIGN_LEFT,
    SUMMA_MD_ALIGN_CENTER,
    SUMMA_MD_ALIGN_RIGHT,
} SummaMdAlign;

typedef enum {
    /* Block nodes */
    SUMMA_MD_DOCUMENT = 0,
    SUMMA_MD_HEADING,
    SUMMA_MD_PARAGRAPH,
    SUMMA_MD_THEMATIC_BREAK,
    SUMMA_MD_BLOCKQUOTE,
    SUMMA_MD_CODE_BLOCK,
    SUMMA_MD_LIST,
    SUMMA_MD_LIST_ITEM,
    SUMMA_MD_TABLE,
    SUMMA_MD_TABLE_HEAD,
    SUMMA_MD_TABLE_BODY,
    SUMMA_MD_TABLE_ROW,
    SUMMA_MD_TABLE_CELL,
    /* Inline nodes */
    SUMMA_MD_TEXT,
    SUMMA_MD_SOFTBREAK,
    SUMMA_MD_LINEBREAK,
    SUMMA_MD_CODE_SPAN,
    SUMMA_MD_EMPH,
    SUMMA_MD_STRONG,
    SUMMA_MD_STRIKETHROUGH,
    SUMMA_MD_LINK,
    SUMMA_MD_IMAGE,
} SummaMdNodeType;

typedef struct SummaMdNode {
    SummaMdNodeType      type;
    char*                text;
    size_t               text_len;
    char*                info;
    size_t               info_len;
    char*                url;
    size_t               url_len;
    char*                title;
    size_t               title_len;
    int                  level;
    bool                 ordered;
    bool                 tight;
    bool                 is_task;
    bool                 task_checked;
    bool                 is_header;
    bool                 is_raw_html;
    SummaMdAlign         align;
    struct SummaMdNode** children;
    size_t               child_count;
    size_t               child_cap;
} SummaMdNode;

typedef struct {
    bool   gfm_tables;
    bool   gfm_strikethrough;
    bool   gfm_tasklists;
    bool   gfm_autolinks;
    size_t max_depth;
} SummaMdParseOptions;

typedef struct {
    bool safe_urls;
    bool escape_raw_html;
    bool hard_breaks;
    bool heading_ids;
} SummaMdHtmlOptions;

typedef struct {
    bool   use_color;
    size_t wrap_width;
} SummaMdAnsiOptions;

typedef struct {
    char*  data;
    size_t len;
    size_t cap;
} SummaMdBuffer;

typedef struct {
    int    level;
    char*  text;
    size_t text_len;
    char*  slug;
    size_t slug_len;
} SummaMdTocEntry;

typedef struct {
    SummaMdTocEntry* entries;
    size_t           count;
    size_t           cap;
} SummaMdToc;

/* ── API ──────────────────────────────────────────────────────────────────── */

#define SUMMA_MD_DEFAULT_MAX_DEPTH 64u

SummaMdParseOptions summa_md_parse_options_default(void);
SummaMdHtmlOptions  summa_md_html_options_default(void);
SummaMdAnsiOptions  summa_md_ansi_options_default(void);

const char* summa_md_error_str(SummaMdError err);
const char* summa_md_node_type_str(SummaMdNodeType type);

void summa_md_buffer_free(SummaMdBuffer* buf);
void summa_md_node_free(SummaMdNode* node);
void summa_md_toc_free(SummaMdToc* toc);

bool summa_md_url_is_safe(const char* url, size_t len);

SummaMdError summa_md_parse(const char* input, size_t len, const SummaMdParseOptions* opts, SummaMdNode** out_doc);

SummaMdError summa_md_extract_toc(const SummaMdNode* doc, SummaMdToc* out_toc);

SummaMdError summa_md_render_html(const SummaMdNode* doc, const SummaMdHtmlOptions* opts, SummaMdBuffer* out);

SummaMdError summa_md_render_ansi(const SummaMdNode* doc, const SummaMdAnsiOptions* opts, SummaMdBuffer* out);

SummaMdError summa_md_render_plain(const SummaMdNode* doc, SummaMdBuffer* out);

SummaMdError summa_md_to_html(const char*                input,
                              size_t                     len,
                              const SummaMdParseOptions* popts,
                              const SummaMdHtmlOptions*  hopts,
                              SummaMdBuffer*             out);

SummaMdError summa_md_to_ansi(const char*                input,
                              size_t                     len,
                              const SummaMdParseOptions* popts,
                              const SummaMdAnsiOptions*  aopts,
                              SummaMdBuffer*             out);

#endif /* SUMMA_MARKDOWN_H */

/* ── Implementation ───────────────────────────────────────────────────────── */
#ifdef SUMMA_MARKDOWN_IMPLEMENTATION
#ifndef SUMMA_MARKDOWN_IMPLEMENTATION_ONCE
#define SUMMA_MARKDOWN_IMPLEMENTATION_ONCE

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── Defaults & Error Strings ─────────────────────────────────────────────── */

SummaMdParseOptions summa_md_parse_options_default(void) {
    return (SummaMdParseOptions){
        .gfm_tables        = true,
        .gfm_strikethrough = true,
        .gfm_tasklists     = true,
        .gfm_autolinks     = true,
        .max_depth         = SUMMA_MD_DEFAULT_MAX_DEPTH,
    };
}

SummaMdHtmlOptions summa_md_html_options_default(void) {
    return (SummaMdHtmlOptions){
        .safe_urls       = true,
        .escape_raw_html = true,
        .hard_breaks     = false,
        .heading_ids     = true,
    };
}

SummaMdAnsiOptions summa_md_ansi_options_default(void) {
    return (SummaMdAnsiOptions){
        .use_color  = true,
        .wrap_width = 0u,
    };
}

const char* summa_md_error_str(SummaMdError err) {
    switch (err) {
    case SUMMA_MD_OK:
        return "ok";
    case SUMMA_MD_ERR_INVALID_ARG:
        return "invalid argument";
    case SUMMA_MD_ERR_OOM:
        return "out of memory";
    case SUMMA_MD_ERR_DEPTH_LIMIT:
        return "nesting depth limit exceeded";
    }
    return "unknown error";
}

const char* summa_md_node_type_str(SummaMdNodeType type) {
    switch (type) {
    case SUMMA_MD_DOCUMENT:
        return "document";
    case SUMMA_MD_HEADING:
        return "heading";
    case SUMMA_MD_PARAGRAPH:
        return "paragraph";
    case SUMMA_MD_THEMATIC_BREAK:
        return "thematic_break";
    case SUMMA_MD_BLOCKQUOTE:
        return "blockquote";
    case SUMMA_MD_CODE_BLOCK:
        return "code_block";
    case SUMMA_MD_LIST:
        return "list";
    case SUMMA_MD_LIST_ITEM:
        return "list_item";
    case SUMMA_MD_TABLE:
        return "table";
    case SUMMA_MD_TABLE_HEAD:
        return "table_head";
    case SUMMA_MD_TABLE_BODY:
        return "table_body";
    case SUMMA_MD_TABLE_ROW:
        return "table_row";
    case SUMMA_MD_TABLE_CELL:
        return "table_cell";
    case SUMMA_MD_TEXT:
        return "text";
    case SUMMA_MD_SOFTBREAK:
        return "softbreak";
    case SUMMA_MD_LINEBREAK:
        return "linebreak";
    case SUMMA_MD_CODE_SPAN:
        return "code_span";
    case SUMMA_MD_EMPH:
        return "emph";
    case SUMMA_MD_STRONG:
        return "strong";
    case SUMMA_MD_STRIKETHROUGH:
        return "strikethrough";
    case SUMMA_MD_LINK:
        return "link";
    case SUMMA_MD_IMAGE:
        return "image";
    }
    return "unknown";
}

/* ── Buffer & Memory Helpers ──────────────────────────────────────────────── */

static bool summa_md__buf_reserve(SummaMdBuffer* b, size_t extra) {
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

static bool summa_md__buf_append(SummaMdBuffer* b, const char* s, size_t n) {
    if (!summa_md__buf_reserve(b, n)) {
        return false;
    }
    if (n > 0u) {
        memcpy(b->data + b->len, s, n);
        b->len += n;
    }
    b->data[b->len] = '\0';
    return true;
}

static bool summa_md__buf_append_cstr(SummaMdBuffer* b, const char* s) {
    return summa_md__buf_append(b, s, strlen(s));
}

static bool summa_md__buf_append_ch(SummaMdBuffer* b, char c) {
    return summa_md__buf_append(b, &c, 1u);
}

void summa_md_buffer_free(SummaMdBuffer* buf) {
    if (!buf) {
        return;
    }
    free(buf->data);
    buf->data = nullptr;
    buf->len  = 0u;
    buf->cap  = 0u;
}

static char* summa_md__dup_n(const char* s, size_t n) {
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

static SummaMdNode* summa_md__node_new(SummaMdNodeType type) {
    SummaMdNode* n = (SummaMdNode*)calloc(1u, sizeof(SummaMdNode));
    if (n) {
        n->type = type;
    }
    return n;
}

static bool summa_md__node_push(SummaMdNode* parent, SummaMdNode* child) {
    if (!parent || !child) {
        return false;
    }
    if (parent->child_count == parent->child_cap) {
        size_t ncap = parent->child_cap ? parent->child_cap * 2u : 8u;
        if (ncap < parent->child_cap || ncap > SIZE_MAX / sizeof(SummaMdNode*)) {
            return false;
        }
        SummaMdNode** arr = (SummaMdNode**)realloc(parent->children, ncap * sizeof(SummaMdNode*));
        if (!arr) {
            return false;
        }
        parent->children  = arr;
        parent->child_cap = ncap;
    }
    parent->children[parent->child_count++] = child;
    return true;
}

static bool summa_md__node_set_text(char** dst, size_t* dst_len, const char* s, size_t n) {
    char* p = summa_md__dup_n(s ? s : "", n);
    if (!p) {
        return false;
    }
    free(*dst);
    *dst     = p;
    *dst_len = n;
    return true;
}

void summa_md_node_free(SummaMdNode* node) {
    if (!node) {
        return;
    }
    for (size_t i = 0u; i < node->child_count; ++i) {
        summa_md_node_free(node->children[i]);
    }
    free(node->children);
    free(node->text);
    free(node->info);
    free(node->url);
    free(node->title);
    free(node);
}

void summa_md_toc_free(SummaMdToc* toc) {
    if (!toc) {
        return;
    }
    for (size_t i = 0u; i < toc->count; ++i) {
        free(toc->entries[i].text);
        free(toc->entries[i].slug);
    }
    free(toc->entries);
    toc->entries = nullptr;
    toc->count   = 0u;
    toc->cap     = 0u;
}

/* ── ASCII Character Helpers ──────────────────────────────────────────────── */

static bool summa_md__is_ascii_alpha(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static bool summa_md__is_ascii_digit(unsigned char c) {
    return c >= '0' && c <= '9';
}

static bool summa_md__is_ascii_alnum(unsigned char c) {
    return summa_md__is_ascii_alpha(c) || summa_md__is_ascii_digit(c);
}

static unsigned char summa_md__ascii_lower(unsigned char c) {
    if (c >= 'A' && c <= 'Z') {
        return (unsigned char)(c + ('a' - 'A'));
    }
    return c;
}

static bool summa_md__is_space_tab(char c) {
    return c == ' ' || c == '\t';
}

static bool summa_md__is_ws(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

static bool summa_md__is_ascii_punct(char c) {
    static const char PUNCT[] = "!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~";
    return c != '\0' && strchr(PUNCT, c) != nullptr;
}

static bool summa_md__eq_ci(const char* a, size_t alen, const char* b) {
    size_t blen = strlen(b);
    if (alen != blen) {
        return false;
    }
    for (size_t i = 0u; i < alen; ++i) {
        if (summa_md__ascii_lower((unsigned char)a[i]) != summa_md__ascii_lower((unsigned char)b[i])) {
            return false;
        }
    }
    return true;
}

static bool summa_md__starts_with_ci(const char* s, size_t len, const char* prefix) {
    size_t plen = strlen(prefix);
    if (len < plen) {
        return false;
    }
    for (size_t i = 0u; i < plen; ++i) {
        if (summa_md__ascii_lower((unsigned char)s[i]) != summa_md__ascii_lower((unsigned char)prefix[i])) {
            return false;
        }
    }
    return true;
}

/* ── URL Safety ───────────────────────────────────────────────────────────── */

bool summa_md_url_is_safe(const char* url, size_t len) {
    if (!url) {
        return len == 0u;
    }
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)url[i];
        if (c < 0x20u || c == 0x7Fu) {
            return false;
        }
    }
    size_t start = 0u;
    while (start < len && url[start] == ' ') {
        ++start;
    }
    if (start >= len) {
        return true;
    }
    if (url[start] == '#' || url[start] == '/' || url[start] == '?') {
        return true;
    }
    if (url[start] == '.' && (start + 1u == len || url[start + 1u] == '/' ||
                              (url[start + 1u] == '.' && (start + 2u == len || url[start + 2u] == '/')))) {
        return true;
    }
    size_t colon = SIZE_MAX;
    for (size_t i = start; i < len; ++i) {
        char c = url[i];
        if (c == '/' || c == '?' || c == '#') {
            break;
        }
        if (c == ':') {
            colon = i;
            break;
        }
    }
    if (colon == SIZE_MAX) {
        return true;
    }
    const char* scheme = url + start;
    size_t      slen   = colon - start;
    if (summa_md__eq_ci(scheme, slen, "http") || summa_md__eq_ci(scheme, slen, "https") ||
        summa_md__eq_ci(scheme, slen, "mailto")) {
        return true;
    }
    if (summa_md__eq_ci(scheme, slen, "data")) {
        const char* rest = url + colon + 1u;
        size_t      rlen = len - (colon + 1u);
        return summa_md__starts_with_ci(rest, rlen, "image/png;") ||
               summa_md__starts_with_ci(rest, rlen, "image/jpeg;") ||
               summa_md__starts_with_ci(rest, rlen, "image/gif;") ||
               summa_md__starts_with_ci(rest, rlen, "image/webp;");
    }
    return false;
}

/* ── Reference Definitions & Parser Context ───────────────────────────────── */

typedef struct {
    const char* ptr;
    size_t      len;
} SummaMdLine;

typedef struct {
    char*  label;
    size_t label_len;
    char*  url;
    size_t url_len;
    char*  title;
    size_t title_len;
} SummaMdRefDef;

typedef struct {
    SummaMdParseOptions opts;
    SummaMdRefDef*      refs;
    size_t              ref_count;
    size_t              ref_cap;
} SummaMdParser;

static void summa_md__parser_free(SummaMdParser* p) {
    for (size_t i = 0u; i < p->ref_count; ++i) {
        free(p->refs[i].label);
        free(p->refs[i].url);
        free(p->refs[i].title);
    }
    free(p->refs);
    p->refs      = nullptr;
    p->ref_count = 0u;
    p->ref_cap   = 0u;
}

static bool summa_md__normalize_label(const char* s, size_t len, SummaMdBuffer* out) {
    size_t start = 0u;
    while (start < len && summa_md__is_ws(s[start])) {
        ++start;
    }
    size_t end = len;
    while (end > start && summa_md__is_ws(s[end - 1u])) {
        --end;
    }
    bool in_ws = false;
    for (size_t i = start; i < end; ++i) {
        if (summa_md__is_ws(s[i])) {
            if (!in_ws) {
                if (!summa_md__buf_append_ch(out, ' ')) {
                    return false;
                }
                in_ws = true;
            }
        } else {
            in_ws = false;
            if (!summa_md__buf_append_ch(out, (char)summa_md__ascii_lower((unsigned char)s[i]))) {
                return false;
            }
        }
    }
    if (!out->data) {
        return summa_md__buf_append(out, "", 0u);
    }
    return true;
}

static const SummaMdRefDef* summa_md__find_ref(const SummaMdParser* p, const char* raw, size_t raw_len) {
    SummaMdBuffer norm = {0};
    if (!summa_md__normalize_label(raw, raw_len, &norm)) {
        return nullptr;
    }
    const SummaMdRefDef* found = nullptr;
    if (norm.len > 0u) {
        for (size_t i = 0u; i < p->ref_count; ++i) {
            if (p->refs[i].label_len == norm.len && memcmp(p->refs[i].label, norm.data, norm.len) == 0) {
                found = &p->refs[i];
                break;
            }
        }
    }
    summa_md_buffer_free(&norm);
    return found;
}

static SummaMdError summa_md__add_ref(SummaMdParser* p,
                                      const char*    label,
                                      size_t         label_len,
                                      const char*    url,
                                      size_t         url_len,
                                      const char*    title,
                                      size_t         tlen) {
    SummaMdBuffer norm = {0};
    if (!summa_md__normalize_label(label, label_len, &norm)) {
        return SUMMA_MD_ERR_OOM;
    }
    if (norm.len == 0u) {
        summa_md_buffer_free(&norm);
        return SUMMA_MD_OK;
    }
    for (size_t i = 0u; i < p->ref_count; ++i) {
        if (p->refs[i].label_len == norm.len && memcmp(p->refs[i].label, norm.data, norm.len) == 0) {
            summa_md_buffer_free(&norm);
            return SUMMA_MD_OK; /* First definition wins */
        }
    }
    if (p->ref_count == p->ref_cap) {
        size_t ncap = p->ref_cap ? p->ref_cap * 2u : 8u;
        if (ncap < p->ref_cap || ncap > SIZE_MAX / sizeof(SummaMdRefDef)) {
            summa_md_buffer_free(&norm);
            return SUMMA_MD_ERR_OOM;
        }
        SummaMdRefDef* arr = (SummaMdRefDef*)realloc(p->refs, ncap * sizeof(SummaMdRefDef));
        if (!arr) {
            summa_md_buffer_free(&norm);
            return SUMMA_MD_ERR_OOM;
        }
        p->refs    = arr;
        p->ref_cap = ncap;
    }
    char* ucopy = summa_md__dup_n(url ? url : "", url_len);
    char* tcopy = tlen > 0u ? summa_md__dup_n(title, tlen) : nullptr;
    if (!ucopy || (tlen > 0u && !tcopy)) {
        free(ucopy);
        free(tcopy);
        summa_md_buffer_free(&norm);
        return SUMMA_MD_ERR_OOM;
    }
    p->refs[p->ref_count++] = (SummaMdRefDef){
        .label     = norm.data,
        .label_len = norm.len,
        .url       = ucopy,
        .url_len   = url_len,
        .title     = tcopy,
        .title_len = tlen,
    };
    return SUMMA_MD_OK;
}

/* ── Line & Block Inspection Helpers ──────────────────────────────────────── */

static size_t summa_md__count_indent_cols(const char* s, size_t len, size_t* out_idx) {
    size_t col = 0u;
    size_t i   = 0u;
    while (i < len) {
        if (s[i] == ' ') {
            ++col;
            ++i;
        } else if (s[i] == '\t') {
            col += 4u - (col % 4u);
            ++i;
        } else {
            break;
        }
    }
    if (out_idx) {
        *out_idx = i;
    }
    return col;
}

static size_t summa_md__skip_cols(const char* s, size_t len, size_t max_cols, size_t* out_extra_spaces) {
    size_t col = 0u;
    size_t i   = 0u;
    if (out_extra_spaces) {
        *out_extra_spaces = 0u;
    }
    while (i < len && col < max_cols) {
        if (s[i] == ' ') {
            ++col;
            ++i;
        } else if (s[i] == '\t') {
            size_t adv = 4u - (col % 4u);
            if (col + adv > max_cols) {
                if (out_extra_spaces) {
                    *out_extra_spaces = (col + adv) - max_cols;
                }
                ++i;
                break;
            }
            col += adv;
            ++i;
        } else {
            break;
        }
    }
    return i;
}

static bool summa_md__is_blank(const char* s, size_t len) {
    for (size_t i = 0u; i < len; ++i) {
        if (!summa_md__is_space_tab(s[i])) {
            return false;
        }
    }
    return true;
}

static bool summa_md__is_thematic_break(const char* s, size_t len) {
    size_t idx  = 0u;
    size_t cols = summa_md__count_indent_cols(s, len, &idx);
    if (cols > 3u || idx >= len) {
        return false;
    }
    char marker = s[idx];
    if (marker != '-' && marker != '_' && marker != '*') {
        return false;
    }
    size_t count = 0u;
    for (size_t i = idx; i < len; ++i) {
        if (s[i] == marker) {
            ++count;
        } else if (!summa_md__is_space_tab(s[i])) {
            return false;
        }
    }
    return count >= 3u;
}

static int summa_md__parse_atx_heading(const char* s, size_t len, const char** out_content, size_t* out_len) {
    size_t idx  = 0u;
    size_t cols = summa_md__count_indent_cols(s, len, &idx);
    if (cols > 3u || idx >= len || s[idx] != '#') {
        return 0;
    }
    int level = 0;
    while (idx < len && s[idx] == '#') {
        ++level;
        ++idx;
        if (level > 6) {
            return 0;
        }
    }
    if (idx < len && !summa_md__is_space_tab(s[idx])) {
        return 0;
    }
    while (idx < len && summa_md__is_space_tab(s[idx])) {
        ++idx;
    }
    size_t end = len;
    while (end > idx && summa_md__is_space_tab(s[end - 1u])) {
        --end;
    }
    /* Optional closing hash sequence preceded by space/tab or start of content. */
    size_t h_end = end;
    while (h_end > idx && s[h_end - 1u] == '#') {
        --h_end;
    }
    if (h_end < end && (h_end == idx || summa_md__is_space_tab(s[h_end - 1u]))) {
        end = h_end;
        while (end > idx && summa_md__is_space_tab(s[end - 1u])) {
            --end;
        }
    }
    *out_content = s + idx;
    *out_len     = end - idx;
    return level;
}

static int summa_md__parse_setext_underline(const char* s, size_t len) {
    size_t idx  = 0u;
    size_t cols = summa_md__count_indent_cols(s, len, &idx);
    if (cols > 3u || idx >= len) {
        return 0;
    }
    char ch = s[idx];
    if (ch != '=' && ch != '-') {
        return 0;
    }
    size_t i = idx;
    while (i < len && s[i] == ch) {
        ++i;
    }
    while (i < len && summa_md__is_space_tab(s[i])) {
        ++i;
    }
    if (i != len) {
        return 0;
    }
    return ch == '=' ? 1 : 2;
}

static bool summa_md__is_fence_open(const char*  s,
                                    size_t       len,
                                    char*        out_char,
                                    size_t*      out_fence_len,
                                    size_t*      out_indent,
                                    const char** out_info,
                                    size_t*      out_info_len) {
    size_t idx  = 0u;
    size_t cols = summa_md__count_indent_cols(s, len, &idx);
    if (cols > 3u || idx >= len) {
        return false;
    }
    char ch = s[idx];
    if (ch != '`' && ch != '~') {
        return false;
    }
    size_t flen = 0u;
    size_t i    = idx;
    while (i < len && s[i] == ch) {
        ++flen;
        ++i;
    }
    if (flen < 3u) {
        return false;
    }
    if (ch == '`') {
        for (size_t j = i; j < len; ++j) {
            if (s[j] == '`') {
                return false;
            }
        }
    }
    size_t istart = i;
    while (istart < len && summa_md__is_space_tab(s[istart])) {
        ++istart;
    }
    size_t iend = len;
    while (iend > istart && summa_md__is_space_tab(s[iend - 1u])) {
        --iend;
    }
    *out_char      = ch;
    *out_fence_len = flen;
    *out_indent    = cols;
    *out_info      = s + istart;
    *out_info_len  = iend - istart;
    return true;
}

static bool summa_md__is_fence_close(const char* s, size_t len, char open_char, size_t open_len) {
    size_t idx  = 0u;
    size_t cols = summa_md__count_indent_cols(s, len, &idx);
    if (cols > 3u || idx >= len || s[idx] != open_char) {
        return false;
    }
    size_t flen = 0u;
    size_t i    = idx;
    while (i < len && s[i] == open_char) {
        ++flen;
        ++i;
    }
    if (flen < open_len) {
        return false;
    }
    while (i < len && summa_md__is_space_tab(s[i])) {
        ++i;
    }
    return i == len;
}

static bool summa_md__is_blockquote(const char* s, size_t len, size_t* out_after_marker) {
    size_t idx  = 0u;
    size_t cols = summa_md__count_indent_cols(s, len, &idx);
    if (cols > 3u || idx >= len || s[idx] != '>') {
        return false;
    }
    size_t next = idx + 1u;
    if (next < len && s[next] == ' ') {
        ++next;
    }
    if (out_after_marker) {
        *out_after_marker = next;
    }
    return true;
}

static bool summa_md__parse_list_marker(const char* s,
                                        size_t      len,
                                        bool*       out_ordered,
                                        char*       out_marker,
                                        int*        out_start,
                                        size_t*     out_content_col,
                                        size_t*     out_after_idx) {
    size_t idx  = 0u;
    size_t cols = summa_md__count_indent_cols(s, len, &idx);
    if (cols > 3u || idx >= len) {
        return false;
    }
    if (s[idx] == '-' || s[idx] == '+' || s[idx] == '*') {
        size_t after = idx + 1u;
        if (after < len && !summa_md__is_space_tab(s[after])) {
            return false;
        }
        size_t sp_col = cols + 1u;
        size_t j      = after;
        size_t nsp    = 0u;
        while (j < len && summa_md__is_space_tab(s[j])) {
            if (s[j] == ' ') {
                ++nsp;
            } else {
                nsp += 4u - ((sp_col + nsp) % 4u);
            }
            ++j;
        }
        size_t content_col = (j == len || nsp > 4u) ? (sp_col + 1u) : (sp_col + nsp);
        if (j == len) {
            j = after;
        }
        *out_ordered     = false;
        *out_marker      = s[idx];
        *out_start       = 1;
        *out_content_col = content_col;
        *out_after_idx   = (nsp > 4u) ? (after + 1u) : j;
        return true;
    }
    if (summa_md__is_ascii_digit((unsigned char)s[idx])) {
        size_t d_start = idx;
        size_t j       = idx;
        long   val     = 0;
        while (j < len && summa_md__is_ascii_digit((unsigned char)s[j])) {
            if (j - d_start >= 9u) {
                return false;
            }
            val = val * 10 + (s[j] - '0');
            ++j;
        }
        if (j >= len || (s[j] != '.' && s[j] != ')')) {
            return false;
        }
        char   delim = s[j];
        size_t after = j + 1u;
        if (after < len && !summa_md__is_space_tab(s[after])) {
            return false;
        }
        size_t sp_col = cols + (after - d_start);
        size_t k      = after;
        size_t nsp    = 0u;
        while (k < len && summa_md__is_space_tab(s[k])) {
            if (s[k] == ' ') {
                ++nsp;
            } else {
                nsp += 4u - ((sp_col + nsp) % 4u);
            }
            ++k;
        }
        size_t content_col = (k == len || nsp > 4u) ? (sp_col + 1u) : (sp_col + nsp);
        if (k == len) {
            k = after;
        }
        *out_ordered     = true;
        *out_marker      = delim;
        *out_start       = (val > INT_MAX) ? 1 : (int)val;
        *out_content_col = content_col;
        *out_after_idx   = (nsp > 4u) ? (after + 1u) : k;
        return true;
    }
    return false;
}

/* ── GFM Table Helpers ────────────────────────────────────────────────────── */

typedef struct {
    const char* ptr;
    size_t      len;
} SummaMdSpan;

static bool summa_md__split_table_row(const char* s, size_t len, SummaMdSpan** out_cells, size_t* out_count) {
    *out_cells = nullptr;
    *out_count = 0u;

    size_t start = 0u;
    while (start < len && summa_md__is_space_tab(s[start])) {
        ++start;
    }
    size_t end = len;
    while (end > start && summa_md__is_space_tab(s[end - 1u])) {
        --end;
    }
    if (start >= end) {
        return false;
    }
    bool saw_pipe = false;
    if (s[start] == '|') {
        saw_pipe = true;
        ++start;
    }
    if (end > start && s[end - 1u] == '|') {
        /* Make sure trailing pipe is not escaped by an odd number of backslashes. */
        size_t bs = 0u;
        size_t k  = end - 1u;
        while (k > start && s[k - 1u] == '\\') {
            ++bs;
            --k;
        }
        if ((bs % 2u) == 0u) {
            saw_pipe = true;
            --end;
        }
    }
    size_t       cap   = 4u;
    size_t       count = 0u;
    SummaMdSpan* cells = (SummaMdSpan*)malloc(cap * sizeof(SummaMdSpan));
    if (!cells) {
        return false;
    }
    size_t cell_start = start;
    bool   in_code    = false;
    size_t code_ticks = 0u;
    for (size_t i = start; i <= end; ++i) {
        bool split = (i == end);
        if (i < end) {
            if (s[i] == '\\' && i + 1u < end) {
                ++i;
                continue;
            }
            if (s[i] == '`') {
                size_t ticks = 0u;
                while (i + ticks < end && s[i + ticks] == '`') {
                    ++ticks;
                }
                if (!in_code) {
                    in_code    = true;
                    code_ticks = ticks;
                } else if (ticks == code_ticks) {
                    in_code    = false;
                    code_ticks = 0u;
                }
                i += ticks - 1u;
                continue;
            }
            if (!in_code && s[i] == '|') {
                saw_pipe = true;
                split    = true;
            }
        }
        if (split) {
            size_t cs = cell_start;
            size_t ce = i;
            while (cs < ce && summa_md__is_space_tab(s[cs])) {
                ++cs;
            }
            while (ce > cs && summa_md__is_space_tab(s[ce - 1u])) {
                --ce;
            }
            if (count == cap) {
                size_t       ncap = cap * 2u;
                SummaMdSpan* tmp  = (SummaMdSpan*)realloc(cells, ncap * sizeof(SummaMdSpan));
                if (!tmp) {
                    free(cells);
                    return false;
                }
                cells = tmp;
                cap   = ncap;
            }
            cells[count++] = (SummaMdSpan){.ptr = s + cs, .len = ce - cs};
            cell_start     = i + 1u;
        }
    }
    if (!saw_pipe || count == 0u) {
        free(cells);
        return false;
    }
    *out_cells = cells;
    *out_count = count;
    return true;
}

static bool summa_md__parse_table_delim(const char* s, size_t len, SummaMdAlign** out_aligns, size_t* out_count) {
    *out_aligns        = nullptr;
    *out_count         = 0u;
    SummaMdSpan* cells = nullptr;
    size_t       count = 0u;
    if (!summa_md__split_table_row(s, len, &cells, &count)) {
        return false;
    }
    SummaMdAlign* aligns = (SummaMdAlign*)malloc(count * sizeof(SummaMdAlign));
    if (!aligns) {
        free(cells);
        return false;
    }
    for (size_t i = 0u; i < count; ++i) {
        const char* c    = cells[i].ptr;
        size_t      clen = cells[i].len;
        if (clen == 0u) {
            free(cells);
            free(aligns);
            return false;
        }
        bool   left_colon  = (c[0] == ':');
        bool   right_colon = (c[clen - 1u] == ':');
        size_t ds          = left_colon ? 1u : 0u;
        size_t de          = right_colon ? clen - 1u : clen;
        if (de <= ds) {
            free(cells);
            free(aligns);
            return false;
        }
        for (size_t j = ds; j < de; ++j) {
            if (c[j] != '-') {
                free(cells);
                free(aligns);
                return false;
            }
        }
        if (left_colon && right_colon) {
            aligns[i] = SUMMA_MD_ALIGN_CENTER;
        } else if (left_colon) {
            aligns[i] = SUMMA_MD_ALIGN_LEFT;
        } else if (right_colon) {
            aligns[i] = SUMMA_MD_ALIGN_RIGHT;
        } else {
            aligns[i] = SUMMA_MD_ALIGN_NONE;
        }
    }
    free(cells);
    *out_aligns = aligns;
    *out_count  = count;
    return true;
}

/* ── Reference Definition Pass 1 ──────────────────────────────────────────── */

static bool summa_md__parse_link_dest_title(const char* s,
                                            size_t      len,
                                            size_t*     pos,
                                            bool        allow_empty,
                                            char**      out_url,
                                            size_t*     out_url_len,
                                            char**      out_title,
                                            size_t*     out_title_len) {
    size_t i = *pos;
    while (i < len && summa_md__is_ws(s[i])) {
        ++i;
    }
    SummaMdBuffer url   = {0};
    SummaMdBuffer title = {0};
    bool          ok    = false;

    if (i < len && s[i] == '<') {
        ++i;
        while (i < len && s[i] != '>') {
            if (s[i] == '\n' || s[i] == '<') {
                goto done;
            }
            if (s[i] == '\\' && i + 1u < len && summa_md__is_ascii_punct(s[i + 1u])) {
                ++i;
            }
            if (!summa_md__buf_append_ch(&url, s[i++])) {
                goto done;
            }
        }
        if (i >= len || s[i] != '>') {
            goto done;
        }
        ++i;
    } else {
        size_t parens = 0u;
        while (i < len && !summa_md__is_ws(s[i])) {
            if (s[i] == '\\' && i + 1u < len && summa_md__is_ascii_punct(s[i + 1u])) {
                ++i;
                if (!summa_md__buf_append_ch(&url, s[i++])) {
                    goto done;
                }
                continue;
            }
            if (s[i] == '(') {
                ++parens;
            } else if (s[i] == ')') {
                if (parens == 0u) {
                    break;
                }
                --parens;
            }
            if (!summa_md__buf_append_ch(&url, s[i++])) {
                goto done;
            }
        }
        if (parens != 0u || (!allow_empty && url.len == 0u)) {
            goto done;
        }
    }

    size_t after_url = i;
    bool   had_ws    = false;
    while (i < len && summa_md__is_ws(s[i])) {
        had_ws = true;
        ++i;
    }
    if (had_ws && i < len && (s[i] == '"' || s[i] == '\'' || s[i] == '(')) {
        char close = (s[i] == '(') ? ')' : s[i];
        ++i;
        while (i < len && s[i] != close) {
            if (s[i] == '\\' && i + 1u < len && summa_md__is_ascii_punct(s[i + 1u])) {
                ++i;
            }
            if (!summa_md__buf_append_ch(&title, s[i++])) {
                goto done;
            }
        }
        if (i >= len || s[i] != close) {
            goto done;
        }
        ++i;
    } else {
        i = after_url;
    }

    if (!url.data && !summa_md__buf_append(&url, "", 0u)) {
        goto done;
    }
    *out_url       = url.data;
    *out_url_len   = url.len;
    *out_title     = title.data;
    *out_title_len = title.len;
    *pos           = i;
    url.data       = nullptr;
    title.data     = nullptr;
    ok             = true;

done:
    summa_md_buffer_free(&url);
    summa_md_buffer_free(&title);
    return ok;
}

static bool summa_md__try_parse_ref_def(
    SummaMdParser* p, const SummaMdLine* lines, size_t nlines, size_t i, size_t* out_consumed) {
    const char* s    = lines[i].ptr;
    size_t      len  = lines[i].len;
    size_t      idx  = 0u;
    size_t      cols = summa_md__count_indent_cols(s, len, &idx);
    if (cols > 3u || idx >= len || s[idx] != '[') {
        return false;
    }
    size_t close = idx + 1u;
    while (close < len && s[close] != ']') {
        if (s[close] == '[') {
            return false;
        }
        if (s[close] == '\\' && close + 1u < len) {
            ++close;
        }
        ++close;
    }
    if (close >= len || s[close] != ']' || close + 1u >= len || s[close + 1u] != ':') {
        return false;
    }
    const char* label     = s + idx + 1u;
    size_t      label_len = close - (idx + 1u);
    size_t      pos       = close + 2u;
    while (pos < len && summa_md__is_space_tab(s[pos])) {
        ++pos;
    }
    if (pos >= len) {
        return false;
    }

    char*  url      = nullptr;
    size_t url_len  = 0u;
    char*  title    = nullptr;
    size_t tlen     = 0u;
    size_t consumed = 1u;

    if (!summa_md__parse_link_dest_title(s, len, &pos, false, &url, &url_len, &title, &tlen)) {
        return false;
    }
    while (pos < len && summa_md__is_space_tab(s[pos])) {
        ++pos;
    }
    if (pos != len) {
        free(url);
        free(title);
        return false;
    }
    /* Optional title on next line if none on current line. */
    if (tlen == 0u && i + 1u < nlines) {
        const char* ns   = lines[i + 1u].ptr;
        size_t      nlen = lines[i + 1u].len;
        size_t      ni   = 0u;
        while (ni < nlen && summa_md__is_space_tab(ns[ni])) {
            ++ni;
        }
        if (ni < nlen && (ns[ni] == '"' || ns[ni] == '\'' || ns[ni] == '(')) {
            char          close_t = (ns[ni] == '(') ? ')' : ns[ni];
            SummaMdBuffer tbuf    = {0};
            ++ni;
            while (ni < nlen && ns[ni] != close_t) {
                if (ns[ni] == '\\' && ni + 1u < nlen && summa_md__is_ascii_punct(ns[ni + 1u])) {
                    ++ni;
                }
                if (!summa_md__buf_append_ch(&tbuf, ns[ni++])) {
                    summa_md_buffer_free(&tbuf);
                    free(url);
                    free(title);
                    return false;
                }
            }
            if (ni < nlen && ns[ni] == close_t) {
                ++ni;
                while (ni < nlen && summa_md__is_space_tab(ns[ni])) {
                    ++ni;
                }
                if (ni == nlen) {
                    free(title);
                    title     = tbuf.data;
                    tlen      = tbuf.len;
                    tbuf.data = nullptr;
                    consumed  = 2u;
                }
            }
            summa_md_buffer_free(&tbuf);
        }
    }

    (void)summa_md__add_ref(p, label, label_len, url, url_len, title, tlen);
    free(url);
    free(title);
    *out_consumed = consumed;
    return true;
}

/* ── Inline Parser ────────────────────────────────────────────────────────── */

static SummaMdError summa_md__flush_text(SummaMdNode* parent, SummaMdBuffer* txt) {
    if (txt->len == 0u) {
        return SUMMA_MD_OK;
    }
    SummaMdNode* node = summa_md__node_new(SUMMA_MD_TEXT);
    if (!node) {
        return SUMMA_MD_ERR_OOM;
    }
    if (!summa_md__node_set_text(&node->text, &node->text_len, txt->data, txt->len) ||
        !summa_md__node_push(parent, node)) {
        summa_md_node_free(node);
        return SUMMA_MD_ERR_OOM;
    }
    txt->len = 0u;
    if (txt->data) {
        txt->data[0] = '\0';
    }
    return SUMMA_MD_OK;
}

static size_t summa_md__find_matching_bracket(const char* s, size_t len, size_t open_pos) {
    size_t depth = 1u;
    for (size_t i = open_pos + 1u; i < len; ++i) {
        if (s[i] == '\\' && i + 1u < len) {
            ++i;
            continue;
        }
        if (s[i] == '`') {
            size_t ticks = 0u;
            while (i + ticks < len && s[i + ticks] == '`') {
                ++ticks;
            }
            size_t j = i + ticks;
            while (j < len) {
                if (s[j] == '`') {
                    size_t ct = 0u;
                    while (j + ct < len && s[j + ct] == '`') {
                        ++ct;
                    }
                    if (ct == ticks) {
                        i = j + ct - 1u;
                        break;
                    }
                    j += ct;
                } else {
                    ++j;
                }
            }
            continue;
        }
        if (s[i] == '[') {
            ++depth;
        } else if (s[i] == ']') {
            --depth;
            if (depth == 0u) {
                return i;
            }
        }
    }
    return SIZE_MAX;
}

static size_t summa_md__find_delim_close(const char* s, size_t len, size_t start, char ch, size_t count) {
    for (size_t i = start; i < len; ++i) {
        if (s[i] == '\\' && i + 1u < len) {
            ++i;
            continue;
        }
        if (s[i] == '`') {
            size_t ticks = 0u;
            while (i + ticks < len && s[i + ticks] == '`') {
                ++ticks;
            }
            size_t j = i + ticks;
            while (j < len) {
                if (s[j] == '`') {
                    size_t ct = 0u;
                    while (j + ct < len && s[j + ct] == '`') {
                        ++ct;
                    }
                    if (ct == ticks) {
                        i = j + ct - 1u;
                        break;
                    }
                    j += ct;
                } else {
                    ++j;
                }
            }
            continue;
        }
        if (s[i] == ch) {
            size_t run = 0u;
            while (i + run < len && s[i + run] == ch) {
                ++run;
            }
            bool prev_ws    = (i > 0u && summa_md__is_ws(s[i - 1u]));
            bool next_alnum = (i + run < len && summa_md__is_ascii_alnum((unsigned char)s[i + run]));
            bool can_close  = !prev_ws && (ch != '_' || !next_alnum);
            if (can_close && run == count) {
                return i;
            }
            if (can_close && run >= count) {
                /* For *** inside **a ***b**? Match exact tail if run == 3 and count <= 2. */
                if (run == 3u && count <= 2u) {
                    return i + (run - count);
                }
            }
            i += run - 1u;
        }
    }
    return SIZE_MAX;
}

static bool summa_md__is_email_autolink(const char* s, size_t len) {
    size_t at = SIZE_MAX;
    for (size_t i = 0u; i < len; ++i) {
        if (s[i] == '@') {
            if (at != SIZE_MAX) {
                return false;
            }
            at = i;
        } else if (summa_md__is_ws(s[i]) || s[i] == '<' || s[i] == '>') {
            return false;
        }
    }
    if (at == SIZE_MAX || at == 0u || at + 1u >= len) {
        return false;
    }
    bool dot = false;
    for (size_t i = at + 1u; i < len; ++i) {
        if (s[i] == '.') {
            dot = (i > at + 1u && i + 1u < len);
        }
    }
    return dot;
}

static bool summa_md__is_uri_autolink(const char* s, size_t len) {
    size_t colon = SIZE_MAX;
    for (size_t i = 0u; i < len; ++i) {
        if (summa_md__is_ws(s[i]) || s[i] == '<' || s[i] == '>') {
            return false;
        }
        if (s[i] == ':' && colon == SIZE_MAX) {
            colon = i;
        }
    }
    if (colon == SIZE_MAX || colon < 2u || colon + 1u >= len) {
        return false;
    }
    if (!summa_md__is_ascii_alpha((unsigned char)s[0])) {
        return false;
    }
    for (size_t i = 1u; i < colon; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (!summa_md__is_ascii_alnum(c) && c != '+' && c != '.' && c != '-') {
            return false;
        }
    }
    return true;
}

static bool summa_md__is_raw_html_inline(const char* s, size_t len, size_t start, size_t* out_end) {
    if (start + 2u >= len || s[start] != '<') {
        return false;
    }
    /* HTML comment <!-- ... --> */
    if (start + 6u < len && memcmp(s + start, "<!--", 4u) == 0) {
        for (size_t i = start + 4u; i + 2u < len; ++i) {
            if (s[i] == '-' && s[i + 1u] == '-' && s[i + 2u] == '>') {
                *out_end = i + 3u;
                return true;
            }
        }
        return false;
    }
    size_t j = start + 1u;
    if (s[j] == '/') {
        ++j;
    }
    if (j >= len || !summa_md__is_ascii_alpha((unsigned char)s[j])) {
        return false;
    }
    while (j < len && (summa_md__is_ascii_alnum((unsigned char)s[j]) || s[j] == '-')) {
        ++j;
    }
    if (j < len && !summa_md__is_ws(s[j]) && s[j] != '>' && s[j] != '/') {
        return false;
    }
    while (j < len && s[j] != '>') {
        if (s[j] == '<') {
            return false;
        }
        if (s[j] == '"' || s[j] == '\'') {
            char q = s[j++];
            while (j < len && s[j] != q) {
                ++j;
            }
            if (j >= len) {
                return false;
            }
        }
        ++j;
    }
    if (j < len && s[j] == '>') {
        *out_end = j + 1u;
        return true;
    }
    return false;
}

static SummaMdError
summa_md__parse_inlines(const SummaMdParser* p, SummaMdNode* parent, const char* s, size_t len, size_t depth) {
    if (depth > p->opts.max_depth) {
        return SUMMA_MD_ERR_DEPTH_LIMIT;
    }
    SummaMdBuffer txt = {0};
    SummaMdError  err = SUMMA_MD_OK;
    size_t        i   = 0u;

    while (i < len) {
        char c = s[i];

        /* Backslash escape or hard break. */
        if (c == '\\' && i + 1u < len) {
            if (s[i + 1u] == '\n') {
                err = summa_md__flush_text(parent, &txt);
                if (err != SUMMA_MD_OK) {
                    goto cleanup;
                }
                SummaMdNode* br = summa_md__node_new(SUMMA_MD_LINEBREAK);
                if (!br || !summa_md__node_push(parent, br)) {
                    summa_md_node_free(br);
                    err = SUMMA_MD_ERR_OOM;
                    goto cleanup;
                }
                i += 2u;
                while (i < len && summa_md__is_space_tab(s[i])) {
                    ++i;
                }
                continue;
            }
            if (summa_md__is_ascii_punct(s[i + 1u])) {
                if (!summa_md__buf_append_ch(&txt, s[i + 1u])) {
                    err = SUMMA_MD_ERR_OOM;
                    goto cleanup;
                }
                i += 2u;
                continue;
            }
        }

        /* Soft or hard line break. */
        if (c == '\n') {
            size_t trail_spaces = 0u;
            while (trail_spaces < txt.len && txt.data[txt.len - 1u - trail_spaces] == ' ') {
                ++trail_spaces;
            }
            bool is_hard = (trail_spaces >= 2u);
            while (txt.len > 0u && (txt.data[txt.len - 1u] == ' ' || txt.data[txt.len - 1u] == '\t')) {
                txt.data[--txt.len] = '\0';
            }
            err = summa_md__flush_text(parent, &txt);
            if (err != SUMMA_MD_OK) {
                goto cleanup;
            }
            SummaMdNode* br = summa_md__node_new(is_hard ? SUMMA_MD_LINEBREAK : SUMMA_MD_SOFTBREAK);
            if (!br || !summa_md__node_push(parent, br)) {
                summa_md_node_free(br);
                err = SUMMA_MD_ERR_OOM;
                goto cleanup;
            }
            ++i;
            while (i < len && summa_md__is_space_tab(s[i])) {
                ++i;
            }
            continue;
        }

        /* Multi-backtick code span. */
        if (c == '`') {
            size_t ticks = 0u;
            while (i + ticks < len && s[i + ticks] == '`') {
                ++ticks;
            }
            size_t j     = i + ticks;
            size_t close = SIZE_MAX;
            while (j < len) {
                if (s[j] == '`') {
                    size_t ct = 0u;
                    while (j + ct < len && s[j + ct] == '`') {
                        ++ct;
                    }
                    if (ct == ticks) {
                        close = j;
                        break;
                    }
                    j += ct;
                } else {
                    ++j;
                }
            }
            if (close != SIZE_MAX) {
                err = summa_md__flush_text(parent, &txt);
                if (err != SUMMA_MD_OK) {
                    goto cleanup;
                }
                SummaMdBuffer code = {0};
                for (size_t k = i + ticks; k < close; ++k) {
                    char ch = (s[k] == '\n') ? ' ' : s[k];
                    if (!summa_md__buf_append_ch(&code, ch)) {
                        summa_md_buffer_free(&code);
                        err = SUMMA_MD_ERR_OOM;
                        goto cleanup;
                    }
                }
                const char* cptr   = code.data ? code.data : "";
                size_t      clen   = code.len;
                bool        all_sp = true;
                for (size_t k = 0u; k < clen; ++k) {
                    if (cptr[k] != ' ') {
                        all_sp = false;
                        break;
                    }
                }
                if (clen >= 2u && !all_sp && cptr[0] == ' ' && cptr[clen - 1u] == ' ') {
                    ++cptr;
                    clen -= 2u;
                }
                SummaMdNode* cn = summa_md__node_new(SUMMA_MD_CODE_SPAN);
                if (!cn || !summa_md__node_set_text(&cn->text, &cn->text_len, cptr, clen) ||
                    !summa_md__node_push(parent, cn)) {
                    summa_md_node_free(cn);
                    summa_md_buffer_free(&code);
                    err = SUMMA_MD_ERR_OOM;
                    goto cleanup;
                }
                summa_md_buffer_free(&code);
                i = close + ticks;
                continue;
            }
            if (!summa_md__buf_append(&txt, s + i, ticks)) {
                err = SUMMA_MD_ERR_OOM;
                goto cleanup;
            }
            i += ticks;
            continue;
        }

        /* Angle-bracket autolink or raw HTML inline. */
        if (c == '<') {
            size_t gt = i + 1u;
            while (gt < len && s[gt] != '>' && s[gt] != '<' && !summa_md__is_ws(s[gt])) {
                ++gt;
            }
            if (gt < len && s[gt] == '>') {
                const char* inner    = s + i + 1u;
                size_t      ilen     = gt - (i + 1u);
                bool        is_uri   = summa_md__is_uri_autolink(inner, ilen);
                bool        is_email = !is_uri && summa_md__is_email_autolink(inner, ilen);
                if (is_uri || is_email) {
                    err = summa_md__flush_text(parent, &txt);
                    if (err != SUMMA_MD_OK) {
                        goto cleanup;
                    }
                    SummaMdNode*  ln = summa_md__node_new(SUMMA_MD_LINK);
                    SummaMdNode*  tn = summa_md__node_new(SUMMA_MD_TEXT);
                    SummaMdBuffer ub = {0};
                    if (is_email && !summa_md__buf_append_cstr(&ub, "mailto:")) {
                        summa_md_node_free(ln);
                        summa_md_node_free(tn);
                        err = SUMMA_MD_ERR_OOM;
                        goto cleanup;
                    }
                    if (!summa_md__buf_append(&ub, inner, ilen) || !ln || !tn ||
                        !summa_md__node_set_text(&ln->url, &ln->url_len, ub.data, ub.len) ||
                        !summa_md__node_set_text(&tn->text, &tn->text_len, inner, ilen) ||
                        !summa_md__node_push(ln, tn) || !summa_md__node_push(parent, ln)) {
                        summa_md_buffer_free(&ub);
                        summa_md_node_free(tn);
                        summa_md_node_free(ln);
                        err = SUMMA_MD_ERR_OOM;
                        goto cleanup;
                    }
                    summa_md_buffer_free(&ub);
                    i = gt + 1u;
                    continue;
                }
            }
            size_t html_end = 0u;
            if (summa_md__is_raw_html_inline(s, len, i, &html_end)) {
                err = summa_md__flush_text(parent, &txt);
                if (err != SUMMA_MD_OK) {
                    goto cleanup;
                }
                SummaMdNode* rn = summa_md__node_new(SUMMA_MD_TEXT);
                if (!rn || !summa_md__node_set_text(&rn->text, &rn->text_len, s + i, html_end - i) ||
                    !summa_md__node_push(parent, rn)) {
                    summa_md_node_free(rn);
                    err = SUMMA_MD_ERR_OOM;
                    goto cleanup;
                }
                rn->is_raw_html = true;
                i               = html_end;
                continue;
            }
        }

        /* GFM bare URL autolink. */
        if (p->opts.gfm_autolinks && (c == 'h' || c == 'H') &&
            (i == 0u || !summa_md__is_ascii_alnum((unsigned char)s[i - 1u])) &&
            (summa_md__starts_with_ci(s + i, len - i, "https://") ||
             summa_md__starts_with_ci(s + i, len - i, "http://"))) {
            size_t j = i;
            while (j < len && !summa_md__is_ws(s[j]) && s[j] != '<' && s[j] != '>') {
                ++j;
            }
            /* Trim trailing punctuation and unmatched closing parens. */
            while (j > i) {
                char last = s[j - 1u];
                if (last == '.' || last == ',' || last == ';' || last == ':' || last == '!' || last == '?' ||
                    last == '\'' || last == '"') {
                    --j;
                    continue;
                }
                if (last == ')') {
                    size_t opens  = 0u;
                    size_t closes = 0u;
                    for (size_t k = i; k < j; ++k) {
                        if (s[k] == '(') {
                            ++opens;
                        } else if (s[k] == ')') {
                            ++closes;
                        }
                    }
                    if (closes > opens) {
                        --j;
                        continue;
                    }
                }
                break;
            }
            size_t scheme_len = summa_md__starts_with_ci(s + i, len - i, "https://") ? 8u : 7u;
            if (j > i + scheme_len) {
                err = summa_md__flush_text(parent, &txt);
                if (err != SUMMA_MD_OK) {
                    goto cleanup;
                }
                SummaMdNode* ln = summa_md__node_new(SUMMA_MD_LINK);
                SummaMdNode* tn = summa_md__node_new(SUMMA_MD_TEXT);
                if (!ln || !tn || !summa_md__node_set_text(&ln->url, &ln->url_len, s + i, j - i) ||
                    !summa_md__node_set_text(&tn->text, &tn->text_len, s + i, j - i) || !summa_md__node_push(ln, tn) ||
                    !summa_md__node_push(parent, ln)) {
                    summa_md_node_free(tn);
                    summa_md_node_free(ln);
                    err = SUMMA_MD_ERR_OOM;
                    goto cleanup;
                }
                i = j;
                continue;
            }
        }

        /* Image ![alt](url) or Link [text](url) / [text][ref] / [ref]. */
        if ((c == '!' && i + 1u < len && s[i + 1u] == '[') || c == '[') {
            bool   is_img   = (c == '!');
            size_t open_br  = is_img ? i + 1u : i;
            size_t close_br = summa_md__find_matching_bracket(s, len, open_br);
            if (close_br != SIZE_MAX) {
                const char* label     = s + open_br + 1u;
                size_t      label_len = close_br - (open_br + 1u);
                size_t      next      = close_br + 1u;
                char*       url       = nullptr;
                size_t      url_len   = 0u;
                char*       title     = nullptr;
                size_t      title_len = 0u;
                bool        matched   = false;

                if (next < len && s[next] == '(') {
                    size_t pos = next + 1u;
                    if (summa_md__parse_link_dest_title(s, len, &pos, true, &url, &url_len, &title, &title_len)) {
                        while (pos < len && summa_md__is_ws(s[pos])) {
                            ++pos;
                        }
                        if (pos < len && s[pos] == ')') {
                            next    = pos + 1u;
                            matched = true;
                        } else {
                            free(url);
                            free(title);
                            url   = nullptr;
                            title = nullptr;
                        }
                    }
                } else if (next < len && s[next] == '[') {
                    size_t rclose = summa_md__find_matching_bracket(s, len, next);
                    if (rclose != SIZE_MAX) {
                        const char*          rptr = s + next + 1u;
                        size_t               rlen = rclose - (next + 1u);
                        const SummaMdRefDef* ref =
                            rlen == 0u ? summa_md__find_ref(p, label, label_len) : summa_md__find_ref(p, rptr, rlen);
                        if (ref) {
                            url       = summa_md__dup_n(ref->url, ref->url_len);
                            url_len   = ref->url_len;
                            title     = ref->title_len ? summa_md__dup_n(ref->title, ref->title_len) : nullptr;
                            title_len = ref->title_len;
                            if (url && (ref->title_len == 0u || title)) {
                                next    = rclose + 1u;
                                matched = true;
                            } else {
                                free(url);
                                free(title);
                                url   = nullptr;
                                title = nullptr;
                            }
                        }
                    }
                } else {
                    const SummaMdRefDef* ref = summa_md__find_ref(p, label, label_len);
                    if (ref) {
                        url       = summa_md__dup_n(ref->url, ref->url_len);
                        url_len   = ref->url_len;
                        title     = ref->title_len ? summa_md__dup_n(ref->title, ref->title_len) : nullptr;
                        title_len = ref->title_len;
                        if (url && (ref->title_len == 0u || title)) {
                            matched = true;
                        } else {
                            free(url);
                            free(title);
                            url   = nullptr;
                            title = nullptr;
                        }
                    }
                }

                if (matched) {
                    err = summa_md__flush_text(parent, &txt);
                    if (err != SUMMA_MD_OK) {
                        free(url);
                        free(title);
                        goto cleanup;
                    }
                    SummaMdNode* node = summa_md__node_new(is_img ? SUMMA_MD_IMAGE : SUMMA_MD_LINK);
                    if (!node) {
                        free(url);
                        free(title);
                        err = SUMMA_MD_ERR_OOM;
                        goto cleanup;
                    }
                    node->url       = url;
                    node->url_len   = url_len;
                    node->title     = title;
                    node->title_len = title_len;
                    err             = summa_md__parse_inlines(p, node, label, label_len, depth + 1u);
                    if (err != SUMMA_MD_OK || !summa_md__node_push(parent, node)) {
                        summa_md_node_free(node);
                        if (err == SUMMA_MD_OK) {
                            err = SUMMA_MD_ERR_OOM;
                        }
                        goto cleanup;
                    }
                    i = next;
                    continue;
                }
            }
        }

        /* GFM strikethrough ~~...~~. */
        if (p->opts.gfm_strikethrough && c == '~' && i + 1u < len && s[i + 1u] == '~' &&
            (i + 2u < len && !summa_md__is_ws(s[i + 2u]) && s[i + 2u] != '~')) {
            size_t close = summa_md__find_delim_close(s, len, i + 2u, '~', 2u);
            if (close != SIZE_MAX) {
                err = summa_md__flush_text(parent, &txt);
                if (err != SUMMA_MD_OK) {
                    goto cleanup;
                }
                SummaMdNode* node = summa_md__node_new(SUMMA_MD_STRIKETHROUGH);
                if (!node) {
                    err = SUMMA_MD_ERR_OOM;
                    goto cleanup;
                }
                err = summa_md__parse_inlines(p, node, s + i + 2u, close - (i + 2u), depth + 1u);
                if (err != SUMMA_MD_OK || !summa_md__node_push(parent, node)) {
                    summa_md_node_free(node);
                    if (err == SUMMA_MD_OK) {
                        err = SUMMA_MD_ERR_OOM;
                    }
                    goto cleanup;
                }
                i = close + 2u;
                continue;
            }
        }

        /* Emphasis (*) and (_) with strong (**) / (__) and combined (***). */
        if (c == '*' || c == '_') {
            size_t run = 0u;
            while (i + run < len && s[i + run] == c) {
                ++run;
            }
            bool prev_alnum = (i > 0u && summa_md__is_ascii_alnum((unsigned char)s[i - 1u]));
            bool next_ws    = (i + run >= len || summa_md__is_ws(s[i + run]));
            bool can_open   = !next_ws && (c != '_' || !prev_alnum);

            if (can_open && run >= 1u && run <= 3u) {
                if (run == 3u) {
                    size_t close = summa_md__find_delim_close(s, len, i + 3u, c, 3u);
                    if (close != SIZE_MAX) {
                        err = summa_md__flush_text(parent, &txt);
                        if (err != SUMMA_MD_OK) {
                            goto cleanup;
                        }
                        SummaMdNode* strong = summa_md__node_new(SUMMA_MD_STRONG);
                        SummaMdNode* emph   = summa_md__node_new(SUMMA_MD_EMPH);
                        if (!strong || !emph) {
                            summa_md_node_free(strong);
                            summa_md_node_free(emph);
                            err = SUMMA_MD_ERR_OOM;
                            goto cleanup;
                        }
                        err = summa_md__parse_inlines(p, emph, s + i + 3u, close - (i + 3u), depth + 1u);
                        if (err != SUMMA_MD_OK || !summa_md__node_push(strong, emph)) {
                            summa_md_node_free(emph);
                            summa_md_node_free(strong);
                            if (err == SUMMA_MD_OK) {
                                err = SUMMA_MD_ERR_OOM;
                            }
                            goto cleanup;
                        }
                        if (!summa_md__node_push(parent, strong)) {
                            summa_md_node_free(strong);
                            err = SUMMA_MD_ERR_OOM;
                            goto cleanup;
                        }
                        i = close + 3u;
                        continue;
                    }
                }
                size_t try_count = (run >= 2u) ? 2u : 1u;
                size_t close     = summa_md__find_delim_close(s, len, i + try_count, c, try_count);
                if (close == SIZE_MAX && run == 2u) {
                    try_count = 1u;
                    close     = summa_md__find_delim_close(s, len, i + 1u, c, 1u);
                }
                if (close != SIZE_MAX) {
                    err = summa_md__flush_text(parent, &txt);
                    if (err != SUMMA_MD_OK) {
                        goto cleanup;
                    }
                    SummaMdNode* node = summa_md__node_new(try_count == 2u ? SUMMA_MD_STRONG : SUMMA_MD_EMPH);
                    if (!node) {
                        err = SUMMA_MD_ERR_OOM;
                        goto cleanup;
                    }
                    err = summa_md__parse_inlines(p, node, s + i + try_count, close - (i + try_count), depth + 1u);
                    if (err != SUMMA_MD_OK || !summa_md__node_push(parent, node)) {
                        summa_md_node_free(node);
                        if (err == SUMMA_MD_OK) {
                            err = SUMMA_MD_ERR_OOM;
                        }
                        goto cleanup;
                    }
                    i = close + try_count;
                    continue;
                }
            }
            if (!summa_md__buf_append(&txt, s + i, run)) {
                err = SUMMA_MD_ERR_OOM;
                goto cleanup;
            }
            i += run;
            continue;
        }

        if (!summa_md__buf_append_ch(&txt, c)) {
            err = SUMMA_MD_ERR_OOM;
            goto cleanup;
        }
        ++i;
    }

    err = summa_md__flush_text(parent, &txt);

cleanup:
    summa_md_buffer_free(&txt);
    return err;
}

/* ── Block Parser ─────────────────────────────────────────────────────────── */

static bool summa_md__line_starts_table(const SummaMdParser* p, const SummaMdLine* lines, size_t nlines, size_t i) {
    if (!p->opts.gfm_tables || i + 1u >= nlines) {
        return false;
    }
    SummaMdSpan*  hcells = nullptr;
    size_t        hcount = 0u;
    SummaMdAlign* aligns = nullptr;
    size_t        acount = 0u;
    bool ok = summa_md__split_table_row(lines[i].ptr, lines[i].len, &hcells, &hcount) &&
              summa_md__parse_table_delim(lines[i + 1u].ptr, lines[i + 1u].len, &aligns, &acount) && hcount == acount;
    free(hcells);
    free(aligns);
    return ok;
}

static bool summa_md__interrupts_paragraph(const SummaMdParser* p, const SummaMdLine* lines, size_t nlines, size_t i) {
    const char* s   = lines[i].ptr;
    size_t      len = lines[i].len;
    if (summa_md__is_blank(s, len)) {
        return true;
    }
    const char* dummy_ptr = nullptr;
    size_t      dummy_len = 0u;
    size_t      dummy_ind = 0u;
    char        dummy_ch  = '\0';
    bool        dummy_ord = false;
    int         dummy_st  = 0;
    size_t      dummy_col = 0u;
    size_t      dummy_aft = 0u;
    if (summa_md__parse_atx_heading(s, len, &dummy_ptr, &dummy_len) > 0) {
        return true;
    }
    if (summa_md__is_thematic_break(s, len)) {
        return true;
    }
    if (summa_md__is_fence_open(s, len, &dummy_ch, &dummy_len, &dummy_ind, &dummy_ptr, &dummy_col)) {
        return true;
    }
    if (summa_md__is_blockquote(s, len, &dummy_aft)) {
        return true;
    }
    if (summa_md__line_starts_table(p, lines, nlines, i)) {
        return true;
    }
    if (summa_md__parse_list_marker(s, len, &dummy_ord, &dummy_ch, &dummy_st, &dummy_col, &dummy_aft) &&
        dummy_aft < len && !summa_md__is_blank(s + dummy_aft, len - dummy_aft)) {
        return true;
    }
    return false;
}

static SummaMdError summa_md__parse_blocks(
    const SummaMdParser* p, SummaMdNode* parent, const SummaMdLine* lines, size_t nlines, size_t depth) {
    if (depth > p->opts.max_depth) {
        return SUMMA_MD_ERR_DEPTH_LIMIT;
    }
    size_t i = 0u;
    while (i < nlines) {
        const char* s   = lines[i].ptr;
        size_t      len = lines[i].len;

        if (summa_md__is_blank(s, len)) {
            ++i;
            continue;
        }

        /* Thematic break. */
        if (summa_md__is_thematic_break(s, len)) {
            SummaMdNode* hr = summa_md__node_new(SUMMA_MD_THEMATIC_BREAK);
            if (!hr || !summa_md__node_push(parent, hr)) {
                summa_md_node_free(hr);
                return SUMMA_MD_ERR_OOM;
            }
            ++i;
            continue;
        }

        /* ATX heading. */
        const char* hcontent = nullptr;
        size_t      hlen     = 0u;
        int         hlevel   = summa_md__parse_atx_heading(s, len, &hcontent, &hlen);
        if (hlevel > 0) {
            SummaMdNode* hn = summa_md__node_new(SUMMA_MD_HEADING);
            if (!hn) {
                return SUMMA_MD_ERR_OOM;
            }
            hn->level        = hlevel;
            SummaMdError err = summa_md__parse_inlines(p, hn, hcontent, hlen, depth + 1u);
            if (err != SUMMA_MD_OK || !summa_md__node_push(parent, hn)) {
                summa_md_node_free(hn);
                return err == SUMMA_MD_OK ? SUMMA_MD_ERR_OOM : err;
            }
            ++i;
            continue;
        }

        /* Fenced code block. */
        char        fch     = '\0';
        size_t      flen    = 0u;
        size_t      findent = 0u;
        const char* finfo   = nullptr;
        size_t      filen   = 0u;
        if (summa_md__is_fence_open(s, len, &fch, &flen, &findent, &finfo, &filen)) {
            SummaMdBuffer code = {0};
            ++i;
            while (i < nlines) {
                if (summa_md__is_fence_close(lines[i].ptr, lines[i].len, fch, flen)) {
                    ++i;
                    break;
                }
                size_t extra_sp = 0u;
                size_t skip     = summa_md__skip_cols(lines[i].ptr, lines[i].len, findent, &extra_sp);
                for (size_t sp = 0u; sp < extra_sp; ++sp) {
                    if (!summa_md__buf_append_ch(&code, ' ')) {
                        summa_md_buffer_free(&code);
                        return SUMMA_MD_ERR_OOM;
                    }
                }
                if (!summa_md__buf_append(&code, lines[i].ptr + skip, lines[i].len - skip) ||
                    !summa_md__buf_append_ch(&code, '\n')) {
                    summa_md_buffer_free(&code);
                    return SUMMA_MD_ERR_OOM;
                }
                ++i;
            }
            SummaMdNode* cn = summa_md__node_new(SUMMA_MD_CODE_BLOCK);
            if (!cn || (filen > 0u && !summa_md__node_set_text(&cn->info, &cn->info_len, finfo, filen)) ||
                !summa_md__node_set_text(&cn->text, &cn->text_len, code.data ? code.data : "", code.len) ||
                !summa_md__node_push(parent, cn)) {
                summa_md_node_free(cn);
                summa_md_buffer_free(&code);
                return SUMMA_MD_ERR_OOM;
            }
            summa_md_buffer_free(&code);
            continue;
        }

        /* Indented code block. */
        size_t cols = summa_md__count_indent_cols(s, len, nullptr);
        if (cols >= 4u) {
            SummaMdBuffer code     = {0};
            size_t        last_non = 0u;
            while (i < nlines) {
                if (summa_md__is_blank(lines[i].ptr, lines[i].len)) {
                    if (!summa_md__buf_append_ch(&code, '\n')) {
                        summa_md_buffer_free(&code);
                        return SUMMA_MD_ERR_OOM;
                    }
                    ++i;
                    continue;
                }
                size_t lcols = summa_md__count_indent_cols(lines[i].ptr, lines[i].len, nullptr);
                if (lcols < 4u) {
                    break;
                }
                size_t extra_sp = 0u;
                size_t skip     = summa_md__skip_cols(lines[i].ptr, lines[i].len, 4u, &extra_sp);
                for (size_t sp = 0u; sp < extra_sp; ++sp) {
                    if (!summa_md__buf_append_ch(&code, ' ')) {
                        summa_md_buffer_free(&code);
                        return SUMMA_MD_ERR_OOM;
                    }
                }
                if (!summa_md__buf_append(&code, lines[i].ptr + skip, lines[i].len - skip) ||
                    !summa_md__buf_append_ch(&code, '\n')) {
                    summa_md_buffer_free(&code);
                    return SUMMA_MD_ERR_OOM;
                }
                last_non = code.len;
                ++i;
            }
            code.len = last_non;
            if (code.data) {
                code.data[code.len] = '\0';
            }
            SummaMdNode* cn = summa_md__node_new(SUMMA_MD_CODE_BLOCK);
            if (!cn || !summa_md__node_set_text(&cn->text, &cn->text_len, code.data ? code.data : "", code.len) ||
                !summa_md__node_push(parent, cn)) {
                summa_md_node_free(cn);
                summa_md_buffer_free(&code);
                return SUMMA_MD_ERR_OOM;
            }
            summa_md_buffer_free(&code);
            continue;
        }

        /* Blockquote. */
        size_t bq_after = 0u;
        if (summa_md__is_blockquote(s, len, &bq_after)) {
            SummaMdLine* sub     = nullptr;
            size_t       sub_len = 0u;
            size_t       sub_cap = 0u;
            while (i < nlines) {
                size_t am = 0u;
                if (!summa_md__is_blockquote(lines[i].ptr, lines[i].len, &am)) {
                    break;
                }
                if (sub_len == sub_cap) {
                    size_t       ncap = sub_cap ? sub_cap * 2u : 8u;
                    SummaMdLine* tmp  = (SummaMdLine*)realloc(sub, ncap * sizeof(SummaMdLine));
                    if (!tmp) {
                        free(sub);
                        return SUMMA_MD_ERR_OOM;
                    }
                    sub     = tmp;
                    sub_cap = ncap;
                }
                sub[sub_len++] = (SummaMdLine){.ptr = lines[i].ptr + am, .len = lines[i].len - am};
                ++i;
            }
            SummaMdNode* bq = summa_md__node_new(SUMMA_MD_BLOCKQUOTE);
            if (!bq) {
                free(sub);
                return SUMMA_MD_ERR_OOM;
            }
            SummaMdError err = summa_md__parse_blocks(p, bq, sub, sub_len, depth + 1u);
            free(sub);
            if (err != SUMMA_MD_OK || !summa_md__node_push(parent, bq)) {
                summa_md_node_free(bq);
                return err == SUMMA_MD_OK ? SUMMA_MD_ERR_OOM : err;
            }
            continue;
        }

        /* GFM pipe table. */
        if (p->opts.gfm_tables && i + 1u < nlines) {
            SummaMdSpan*  hcells = nullptr;
            size_t        hcount = 0u;
            SummaMdAlign* aligns = nullptr;
            size_t        acount = 0u;
            if (summa_md__split_table_row(s, len, &hcells, &hcount) &&
                summa_md__parse_table_delim(lines[i + 1u].ptr, lines[i + 1u].len, &aligns, &acount) &&
                hcount == acount) {
                SummaMdNode* table = summa_md__node_new(SUMMA_MD_TABLE);
                SummaMdNode* thead = summa_md__node_new(SUMMA_MD_TABLE_HEAD);
                SummaMdNode* hrow  = summa_md__node_new(SUMMA_MD_TABLE_ROW);
                if (!table || !thead || !hrow) {
                    summa_md_node_free(table);
                    summa_md_node_free(thead);
                    summa_md_node_free(hrow);
                    free(hcells);
                    free(aligns);
                    return SUMMA_MD_ERR_OOM;
                }
                SummaMdError err = SUMMA_MD_OK;
                for (size_t c = 0u; c < hcount; ++c) {
                    SummaMdNode* cell = summa_md__node_new(SUMMA_MD_TABLE_CELL);
                    if (!cell) {
                        err = SUMMA_MD_ERR_OOM;
                        break;
                    }
                    cell->is_header = true;
                    cell->align     = aligns[c];
                    err             = summa_md__parse_inlines(p, cell, hcells[c].ptr, hcells[c].len, depth + 1u);
                    if (err != SUMMA_MD_OK || !summa_md__node_push(hrow, cell)) {
                        summa_md_node_free(cell);
                        if (err == SUMMA_MD_OK) {
                            err = SUMMA_MD_ERR_OOM;
                        }
                        break;
                    }
                }
                free(hcells);
                if (err != SUMMA_MD_OK || !summa_md__node_push(thead, hrow) || !summa_md__node_push(table, thead)) {
                    summa_md_node_free(hrow);
                    summa_md_node_free(thead);
                    summa_md_node_free(table);
                    free(aligns);
                    return err == SUMMA_MD_OK ? SUMMA_MD_ERR_OOM : err;
                }

                i += 2u;
                SummaMdNode* tbody = nullptr;
                while (i < nlines) {
                    if (summa_md__is_blank(lines[i].ptr, lines[i].len) ||
                        summa_md__is_thematic_break(lines[i].ptr, lines[i].len)) {
                        break;
                    }
                    const char* dptr = nullptr;
                    size_t      dlen = 0u;
                    size_t      dind = 0u;
                    char        dch  = '\0';
                    size_t      daft = 0u;
                    if (summa_md__parse_atx_heading(lines[i].ptr, lines[i].len, &dptr, &dlen) > 0 ||
                        summa_md__is_fence_open(lines[i].ptr, lines[i].len, &dch, &dlen, &dind, &dptr, &daft) ||
                        summa_md__is_blockquote(lines[i].ptr, lines[i].len, &daft)) {
                        break;
                    }
                    SummaMdSpan* rcells = nullptr;
                    size_t       rcount = 0u;
                    if (!summa_md__split_table_row(lines[i].ptr, lines[i].len, &rcells, &rcount)) {
                        break;
                    }
                    if (!tbody) {
                        tbody = summa_md__node_new(SUMMA_MD_TABLE_BODY);
                        if (!tbody || !summa_md__node_push(table, tbody)) {
                            summa_md_node_free(tbody);
                            free(rcells);
                            err = SUMMA_MD_ERR_OOM;
                            break;
                        }
                    }
                    SummaMdNode* row = summa_md__node_new(SUMMA_MD_TABLE_ROW);
                    if (!row) {
                        free(rcells);
                        err = SUMMA_MD_ERR_OOM;
                        break;
                    }
                    for (size_t c = 0u; c < acount; ++c) {
                        SummaMdNode* cell = summa_md__node_new(SUMMA_MD_TABLE_CELL);
                        if (!cell) {
                            err = SUMMA_MD_ERR_OOM;
                            break;
                        }
                        cell->is_header = false;
                        cell->align     = aligns[c];
                        if (c < rcount) {
                            err = summa_md__parse_inlines(p, cell, rcells[c].ptr, rcells[c].len, depth + 1u);
                        }
                        if (err != SUMMA_MD_OK || !summa_md__node_push(row, cell)) {
                            summa_md_node_free(cell);
                            if (err == SUMMA_MD_OK) {
                                err = SUMMA_MD_ERR_OOM;
                            }
                            break;
                        }
                    }
                    free(rcells);
                    if (err != SUMMA_MD_OK || !summa_md__node_push(tbody, row)) {
                        summa_md_node_free(row);
                        if (err == SUMMA_MD_OK) {
                            err = SUMMA_MD_ERR_OOM;
                        }
                        break;
                    }
                    ++i;
                }
                free(aligns);
                if (err != SUMMA_MD_OK || !summa_md__node_push(parent, table)) {
                    summa_md_node_free(table);
                    return err == SUMMA_MD_OK ? SUMMA_MD_ERR_OOM : err;
                }
                continue;
            }
            free(hcells);
            free(aligns);
        }

        /* Ordered or unordered list (+ GFM task list items). */
        bool   ordered     = false;
        char   marker      = '\0';
        int    start_num   = 1;
        size_t content_col = 0u;
        size_t after_idx   = 0u;
        if (summa_md__parse_list_marker(s, len, &ordered, &marker, &start_num, &content_col, &after_idx)) {
            SummaMdNode* list = summa_md__node_new(SUMMA_MD_LIST);
            if (!list) {
                return SUMMA_MD_ERR_OOM;
            }
            list->ordered          = ordered;
            list->level            = ordered ? start_num : 1;
            list->tight            = true;
            bool saw_blank_between = false;
            bool first_item        = true;

            while (i < nlines) {
                if (summa_md__is_blank(lines[i].ptr, lines[i].len)) {
                    size_t peek = i;
                    while (peek < nlines && summa_md__is_blank(lines[peek].ptr, lines[peek].len)) {
                        ++peek;
                    }
                    if (peek < nlines && !summa_md__is_thematic_break(lines[peek].ptr, lines[peek].len)) {
                        bool   po = false;
                        char   pm = '\0';
                        int    ps = 1;
                        size_t pc = 0u;
                        size_t pa = 0u;
                        if (summa_md__parse_list_marker(lines[peek].ptr, lines[peek].len, &po, &pm, &ps, &pc, &pa) &&
                            po == ordered && pm == marker) {
                            saw_blank_between = true;
                            i                 = peek;
                            continue;
                        }
                    }
                    break;
                }
                if (summa_md__is_thematic_break(lines[i].ptr, lines[i].len)) {
                    break;
                }
                bool   io = false;
                char   im = '\0';
                int    is = 1;
                size_t ic = 0u;
                size_t ia = 0u;
                if (!summa_md__parse_list_marker(lines[i].ptr, lines[i].len, &io, &im, &is, &ic, &ia) ||
                    io != ordered || im != marker) {
                    break;
                }
                if (!first_item && saw_blank_between) {
                    list->tight = false;
                }
                first_item        = false;
                saw_blank_between = false;

                SummaMdNode* item = summa_md__node_new(SUMMA_MD_LIST_ITEM);
                if (!item) {
                    summa_md_node_free(list);
                    return SUMMA_MD_ERR_OOM;
                }
                const char* first_ptr = lines[i].ptr + ia;
                size_t      first_len = lines[i].len - ia;
                if (p->opts.gfm_tasklists && first_len >= 3u && first_ptr[0] == '[' &&
                    (first_ptr[1] == ' ' || first_ptr[1] == 'x' || first_ptr[1] == 'X') && first_ptr[2] == ']' &&
                    (first_len == 3u || summa_md__is_space_tab(first_ptr[3]))) {
                    item->is_task      = true;
                    item->task_checked = (first_ptr[1] == 'x' || first_ptr[1] == 'X');
                    first_ptr += (first_len >= 4u ? 4u : 3u);
                    first_len -= (first_len >= 4u ? 4u : 3u);
                }

                SummaMdLine* ilines = (SummaMdLine*)malloc(8u * sizeof(SummaMdLine));
                size_t       ilen   = 0u;
                size_t       icap   = 8u;
                if (!ilines) {
                    summa_md_node_free(item);
                    summa_md_node_free(list);
                    return SUMMA_MD_ERR_OOM;
                }
                ilines[ilen++] = (SummaMdLine){.ptr = first_ptr, .len = first_len};
                ++i;

                bool item_saw_blank = false;
                while (i < nlines) {
                    if (summa_md__is_blank(lines[i].ptr, lines[i].len)) {
                        size_t peek = i;
                        while (peek < nlines && summa_md__is_blank(lines[peek].ptr, lines[peek].len)) {
                            ++peek;
                        }
                        if (peek < nlines &&
                            summa_md__count_indent_cols(lines[peek].ptr, lines[peek].len, nullptr) >= ic) {
                            item_saw_blank = true;
                            while (i < peek) {
                                if (ilen == icap) {
                                    size_t       ncap = icap * 2u;
                                    SummaMdLine* tmp  = (SummaMdLine*)realloc(ilines, ncap * sizeof(SummaMdLine));
                                    if (!tmp) {
                                        free(ilines);
                                        summa_md_node_free(item);
                                        summa_md_node_free(list);
                                        return SUMMA_MD_ERR_OOM;
                                    }
                                    ilines = tmp;
                                    icap   = ncap;
                                }
                                ilines[ilen++] = (SummaMdLine){.ptr = "", .len = 0u};
                                ++i;
                            }
                            continue;
                        }
                        break;
                    }
                    size_t lcols = summa_md__count_indent_cols(lines[i].ptr, lines[i].len, nullptr);
                    if (lcols < ic) {
                        break;
                    }
                    size_t skip = summa_md__skip_cols(lines[i].ptr, lines[i].len, ic, nullptr);
                    if (ilen == icap) {
                        size_t       ncap = icap * 2u;
                        SummaMdLine* tmp  = (SummaMdLine*)realloc(ilines, ncap * sizeof(SummaMdLine));
                        if (!tmp) {
                            free(ilines);
                            summa_md_node_free(item);
                            summa_md_node_free(list);
                            return SUMMA_MD_ERR_OOM;
                        }
                        ilines = tmp;
                        icap   = ncap;
                    }
                    ilines[ilen++] = (SummaMdLine){.ptr = lines[i].ptr + skip, .len = lines[i].len - skip};
                    ++i;
                }
                if (item_saw_blank) {
                    list->tight = false;
                }
                SummaMdError err = summa_md__parse_blocks(p, item, ilines, ilen, depth + 1u);
                free(ilines);
                if (err != SUMMA_MD_OK || !summa_md__node_push(list, item)) {
                    summa_md_node_free(item);
                    summa_md_node_free(list);
                    return err == SUMMA_MD_OK ? SUMMA_MD_ERR_OOM : err;
                }
            }
            if (!summa_md__node_push(parent, list)) {
                summa_md_node_free(list);
                return SUMMA_MD_ERR_OOM;
            }
            continue;
        }

        /* Paragraph or Setext heading. */
        SummaMdBuffer para   = {0};
        int           setext = 0;
        while (i < nlines) {
            if (para.len > 0u) {
                int sl = summa_md__parse_setext_underline(lines[i].ptr, lines[i].len);
                if (sl > 0) {
                    setext = sl;
                    ++i;
                    break;
                }
                if (summa_md__interrupts_paragraph(p, lines, nlines, i)) {
                    break;
                }
            }
            const char* ls   = lines[i].ptr;
            size_t      llen = lines[i].len;
            size_t      lidx = 0u;
            while (lidx < llen && summa_md__is_space_tab(ls[lidx])) {
                ++lidx;
            }
            if (para.len > 0u && !summa_md__buf_append_ch(&para, '\n')) {
                summa_md_buffer_free(&para);
                return SUMMA_MD_ERR_OOM;
            }
            if (!summa_md__buf_append(&para, ls + lidx, llen - lidx)) {
                summa_md_buffer_free(&para);
                return SUMMA_MD_ERR_OOM;
            }
            ++i;
        }
        /* Trim trailing spaces on final line of paragraph / Setext heading. */
        while (para.len > 0u && summa_md__is_space_tab(para.data[para.len - 1u])) {
            para.data[--para.len] = '\0';
        }
        SummaMdNode* bn = summa_md__node_new(setext > 0 ? SUMMA_MD_HEADING : SUMMA_MD_PARAGRAPH);
        if (!bn) {
            summa_md_buffer_free(&para);
            return SUMMA_MD_ERR_OOM;
        }
        if (setext > 0) {
            bn->level = setext;
        }
        SummaMdError err = summa_md__parse_inlines(p, bn, para.data ? para.data : "", para.len, depth + 1u);
        summa_md_buffer_free(&para);
        if (err != SUMMA_MD_OK || !summa_md__node_push(parent, bn)) {
            summa_md_node_free(bn);
            return err == SUMMA_MD_OK ? SUMMA_MD_ERR_OOM : err;
        }
    }
    return SUMMA_MD_OK;
}

SummaMdError summa_md_parse(const char* input, size_t len, const SummaMdParseOptions* opts, SummaMdNode** out_doc) {
    if (!out_doc || (!input && len > 0u)) {
        return SUMMA_MD_ERR_INVALID_ARG;
    }
    *out_doc = nullptr;

    SummaMdParser parser = {
        .opts = opts ? *opts : summa_md_parse_options_default(),
    };
    if (parser.opts.max_depth == 0u) {
        parser.opts.max_depth = SUMMA_MD_DEFAULT_MAX_DEPTH;
    }

    /* Normalize CRLF / CR -> LF into a single buffer. */
    SummaMdBuffer norm = {0};
    if (!summa_md__buf_reserve(&norm, len)) {
        return SUMMA_MD_ERR_OOM;
    }
    for (size_t i = 0u; i < len; ++i) {
        if (input[i] == '\r') {
            if (!summa_md__buf_append_ch(&norm, '\n')) {
                summa_md_buffer_free(&norm);
                return SUMMA_MD_ERR_OOM;
            }
            if (i + 1u < len && input[i + 1u] == '\n') {
                ++i;
            }
        } else if (input[i] == '\0') {
            /* Replace NUL bytes with U+FFFD per CommonMark security rule. */
            if (!summa_md__buf_append(&norm, "\xEF\xBF\xBD", 3u)) {
                summa_md_buffer_free(&norm);
                return SUMMA_MD_ERR_OOM;
            }
        } else {
            if (!summa_md__buf_append_ch(&norm, input[i])) {
                summa_md_buffer_free(&norm);
                return SUMMA_MD_ERR_OOM;
            }
        }
    }
    if (!norm.data && !summa_md__buf_append(&norm, "", 0u)) {
        return SUMMA_MD_ERR_OOM;
    }

    /* Split into line slices. */
    SummaMdLine* lines    = nullptr;
    size_t       line_cnt = 0u;
    size_t       line_cap = 0u;
    size_t       lstart   = 0u;
    for (size_t i = 0u; i <= norm.len; ++i) {
        if (i == norm.len || norm.data[i] == '\n') {
            if (i == norm.len && lstart == norm.len) {
                break;
            }
            if (line_cnt == line_cap) {
                size_t       ncap = line_cap ? line_cap * 2u : 16u;
                SummaMdLine* tmp  = (SummaMdLine*)realloc(lines, ncap * sizeof(SummaMdLine));
                if (!tmp) {
                    free(lines);
                    summa_md_buffer_free(&norm);
                    return SUMMA_MD_ERR_OOM;
                }
                lines    = tmp;
                line_cap = ncap;
            }
            lines[line_cnt++] = (SummaMdLine){.ptr = norm.data + lstart, .len = i - lstart};
            lstart            = i + 1u;
        }
    }

    /* Pass 1: extract reference link definitions outside fenced/indented code blocks. */
    SummaMdLine* body_lines = nullptr;
    size_t       body_cnt   = 0u;
    if (line_cnt > 0u) {
        body_lines = (SummaMdLine*)malloc(line_cnt * sizeof(SummaMdLine));
        if (!body_lines) {
            free(lines);
            summa_md_buffer_free(&norm);
            return SUMMA_MD_ERR_OOM;
        }
    }
    bool   in_fence  = false;
    char   fence_ch  = '\0';
    size_t fence_len = 0u;
    size_t i         = 0u;
    while (i < line_cnt) {
        if (in_fence) {
            body_lines[body_cnt++] = lines[i];
            if (summa_md__is_fence_close(lines[i].ptr, lines[i].len, fence_ch, fence_len)) {
                in_fence = false;
            }
            ++i;
            continue;
        }
        char        fch   = '\0';
        size_t      fl    = 0u;
        size_t      find  = 0u;
        const char* finfo = nullptr;
        size_t      fil   = 0u;
        if (summa_md__is_fence_open(lines[i].ptr, lines[i].len, &fch, &fl, &find, &finfo, &fil)) {
            in_fence               = true;
            fence_ch               = fch;
            fence_len              = fl;
            body_lines[body_cnt++] = lines[i++];
            continue;
        }
        size_t consumed = 0u;
        if (summa_md__try_parse_ref_def(&parser, lines, line_cnt, i, &consumed)) {
            i += consumed;
            continue;
        }
        body_lines[body_cnt++] = lines[i++];
    }

    SummaMdNode* doc = summa_md__node_new(SUMMA_MD_DOCUMENT);
    SummaMdError err = doc ? summa_md__parse_blocks(&parser, doc, body_lines, body_cnt, 0u) : SUMMA_MD_ERR_OOM;

    free(body_lines);
    free(lines);
    summa_md_buffer_free(&norm);
    summa_md__parser_free(&parser);

    if (err != SUMMA_MD_OK) {
        summa_md_node_free(doc);
        return err;
    }
    *out_doc = doc;
    return SUMMA_MD_OK;
}

/* ── Plain Text Extraction & Slug Deduplication ───────────────────────────── */

static bool summa_md__collect_text(const SummaMdNode* node, SummaMdBuffer* out) {
    if (!node) {
        return true;
    }
    switch (node->type) {
    case SUMMA_MD_TEXT:
    case SUMMA_MD_CODE_SPAN:
    case SUMMA_MD_CODE_BLOCK:
        return summa_md__buf_append(out, node->text ? node->text : "", node->text_len);
    case SUMMA_MD_SOFTBREAK:
    case SUMMA_MD_LINEBREAK:
        return summa_md__buf_append_ch(out, ' ');
    default:
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__collect_text(node->children[i], out)) {
                return false;
            }
        }
        return true;
    }
}

typedef struct {
    char**  items;
    size_t* lens;
    size_t  count;
    size_t  cap;
} SummaMdSlugSet;

static void summa_md__slug_set_free(SummaMdSlugSet* set) {
    for (size_t i = 0u; i < set->count; ++i) {
        free(set->items[i]);
    }
    free(set->items);
    free(set->lens);
    set->items = nullptr;
    set->lens  = nullptr;
    set->count = 0u;
    set->cap   = 0u;
}

static bool summa_md__slug_set_has(const SummaMdSlugSet* set, const char* s, size_t len) {
    for (size_t i = 0u; i < set->count; ++i) {
        if (set->lens[i] == len && memcmp(set->items[i], s, len) == 0) {
            return true;
        }
    }
    return false;
}

static bool summa_md__slug_set_add(SummaMdSlugSet* set, const char* s, size_t len) {
    if (set->count == set->cap) {
        size_t  ncap = set->cap ? set->cap * 2u : 8u;
        char**  ni   = (char**)realloc(set->items, ncap * sizeof(char*));
        size_t* nl   = (size_t*)realloc(set->lens, ncap * sizeof(size_t));
        if (!ni || !nl) {
            if (ni) {
                set->items = ni;
            }
            if (nl) {
                set->lens = nl;
            }
            return false;
        }
        set->items = ni;
        set->lens  = nl;
        set->cap   = ncap;
    }
    char* dup = summa_md__dup_n(s, len);
    if (!dup) {
        return false;
    }
    set->items[set->count] = dup;
    set->lens[set->count]  = len;
    set->count++;
    return true;
}

static bool summa_md__make_slug(const char* text, size_t len, SummaMdSlugSet* seen, SummaMdBuffer* out) {
    SummaMdBuffer base     = {0};
    bool          prev_hyp = false;
    for (size_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (summa_md__is_ascii_alnum(c) || c == '_') {
            if (!summa_md__buf_append_ch(&base, (char)summa_md__ascii_lower(c))) {
                summa_md_buffer_free(&base);
                return false;
            }
            prev_hyp = false;
        } else if (c == ' ' || c == '\t' || c == '-') {
            if (base.len > 0u && !prev_hyp) {
                if (!summa_md__buf_append_ch(&base, '-')) {
                    summa_md_buffer_free(&base);
                    return false;
                }
                prev_hyp = true;
            }
        }
    }
    while (base.len > 0u && base.data[base.len - 1u] == '-') {
        base.data[--base.len] = '\0';
    }
    if (base.len == 0u && !summa_md__buf_append_cstr(&base, "section")) {
        summa_md_buffer_free(&base);
        return false;
    }
    bool ok = summa_md__buf_append(out, base.data, base.len);
    if (ok && seen) {
        size_t suffix = 1u;
        while (summa_md__slug_set_has(seen, out->data, out->len)) {
            char num[32];
            int  n   = snprintf(num, sizeof(num), "-%zu", suffix++);
            out->len = 0u;
            if (!summa_md__buf_append(out, base.data, base.len) ||
                !summa_md__buf_append(out, num, n > 0 ? (size_t)n : 0u)) {
                ok = false;
                break;
            }
        }
        if (ok) {
            ok = summa_md__slug_set_add(seen, out->data, out->len);
        }
    }
    summa_md_buffer_free(&base);
    return ok;
}

static SummaMdError summa_md__extract_toc_walk(const SummaMdNode* node, SummaMdSlugSet* seen, SummaMdToc* toc) {
    if (!node) {
        return SUMMA_MD_OK;
    }
    if (node->type == SUMMA_MD_HEADING) {
        SummaMdBuffer text = {0};
        SummaMdBuffer slug = {0};
        if (!summa_md__collect_text(node, &text) ||
            !summa_md__make_slug(text.data ? text.data : "", text.len, seen, &slug)) {
            summa_md_buffer_free(&text);
            summa_md_buffer_free(&slug);
            return SUMMA_MD_ERR_OOM;
        }
        if (toc->count == toc->cap) {
            size_t           ncap = toc->cap ? toc->cap * 2u : 8u;
            SummaMdTocEntry* tmp  = (SummaMdTocEntry*)realloc(toc->entries, ncap * sizeof(SummaMdTocEntry));
            if (!tmp) {
                summa_md_buffer_free(&text);
                summa_md_buffer_free(&slug);
                return SUMMA_MD_ERR_OOM;
            }
            toc->entries = tmp;
            toc->cap     = ncap;
        }
        if (!text.data && !summa_md__buf_append(&text, "", 0u)) {
            summa_md_buffer_free(&text);
            summa_md_buffer_free(&slug);
            return SUMMA_MD_ERR_OOM;
        }
        toc->entries[toc->count++] = (SummaMdTocEntry){
            .level    = node->level,
            .text     = text.data,
            .text_len = text.len,
            .slug     = slug.data,
            .slug_len = slug.len,
        };
        return SUMMA_MD_OK;
    }
    for (size_t i = 0u; i < node->child_count; ++i) {
        SummaMdError err = summa_md__extract_toc_walk(node->children[i], seen, toc);
        if (err != SUMMA_MD_OK) {
            return err;
        }
    }
    return SUMMA_MD_OK;
}

SummaMdError summa_md_extract_toc(const SummaMdNode* doc, SummaMdToc* out_toc) {
    if (!doc || !out_toc) {
        return SUMMA_MD_ERR_INVALID_ARG;
    }
    *out_toc            = (SummaMdToc){0};
    SummaMdSlugSet seen = {0};
    SummaMdError   err  = summa_md__extract_toc_walk(doc, &seen, out_toc);
    summa_md__slug_set_free(&seen);
    if (err != SUMMA_MD_OK) {
        summa_md_toc_free(out_toc);
    }
    return err;
}

/* ── HTML5 Renderer ───────────────────────────────────────────────────────── */

static bool summa_md__append_html_escaped(SummaMdBuffer* out, const char* s, size_t len) {
    for (size_t i = 0u; i < len; ++i) {
        switch (s[i]) {
        case '&':
            if (!summa_md__buf_append_cstr(out, "&amp;")) {
                return false;
            }
            break;
        case '<':
            if (!summa_md__buf_append_cstr(out, "&lt;")) {
                return false;
            }
            break;
        case '>':
            if (!summa_md__buf_append_cstr(out, "&gt;")) {
                return false;
            }
            break;
        case '"':
            if (!summa_md__buf_append_cstr(out, "&quot;")) {
                return false;
            }
            break;
        case '\'':
            if (!summa_md__buf_append_cstr(out, "&#39;")) {
                return false;
            }
            break;
        default:
            if (!summa_md__buf_append_ch(out, s[i])) {
                return false;
            }
            break;
        }
    }
    return true;
}

static bool summa_md__render_html_node(const SummaMdNode*        node,
                                       const SummaMdHtmlOptions* opts,
                                       SummaMdSlugSet*           seen,
                                       bool                      tight_para,
                                       SummaMdBuffer*            out) {
    switch (node->type) {
    case SUMMA_MD_DOCUMENT:
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_html_node(node->children[i], opts, seen, false, out)) {
                return false;
            }
        }
        return true;

    case SUMMA_MD_HEADING: {
        char tag[64];
        int  lvl = (node->level >= 1 && node->level <= 6) ? node->level : 1;
        if (opts->heading_ids) {
            SummaMdBuffer text = {0};
            SummaMdBuffer slug = {0};
            bool          ok   = summa_md__collect_text(node, &text) &&
                                 summa_md__make_slug(text.data ? text.data : "", text.len, seen, &slug);
            summa_md_buffer_free(&text);
            if (!ok) {
                summa_md_buffer_free(&slug);
                return false;
            }
            int n = snprintf(tag, sizeof(tag), "<h%d id=\"", lvl);
            ok    = n > 0 && summa_md__buf_append(out, tag, (size_t)n) &&
                    summa_md__append_html_escaped(out, slug.data, slug.len) && summa_md__buf_append_cstr(out, "\">");
            summa_md_buffer_free(&slug);
            if (!ok) {
                return false;
            }
        } else {
            int n = snprintf(tag, sizeof(tag), "<h%d>", lvl);
            if (n <= 0 || !summa_md__buf_append(out, tag, (size_t)n)) {
                return false;
            }
        }
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_html_node(node->children[i], opts, seen, false, out)) {
                return false;
            }
        }
        int n = snprintf(tag, sizeof(tag), "</h%d>\n", lvl);
        return n > 0 && summa_md__buf_append(out, tag, (size_t)n);
    }

    case SUMMA_MD_PARAGRAPH:
        if (!tight_para && !summa_md__buf_append_cstr(out, "<p>")) {
            return false;
        }
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_html_node(node->children[i], opts, seen, false, out)) {
                return false;
            }
        }
        return tight_para ? summa_md__buf_append_ch(out, '\n') : summa_md__buf_append_cstr(out, "</p>\n");

    case SUMMA_MD_THEMATIC_BREAK:
        return summa_md__buf_append_cstr(out, "<hr>\n");

    case SUMMA_MD_BLOCKQUOTE:
        if (!summa_md__buf_append_cstr(out, "<blockquote>\n")) {
            return false;
        }
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_html_node(node->children[i], opts, seen, false, out)) {
                return false;
            }
        }
        return summa_md__buf_append_cstr(out, "</blockquote>\n");

    case SUMMA_MD_CODE_BLOCK: {
        if (!summa_md__buf_append_cstr(out, "<pre><code")) {
            return false;
        }
        if (node->info_len > 0u) {
            size_t lang_len = 0u;
            while (lang_len < node->info_len && !summa_md__is_space_tab(node->info[lang_len])) {
                ++lang_len;
            }
            if (lang_len > 0u) {
                if (!summa_md__buf_append_cstr(out, " class=\"language-") ||
                    !summa_md__append_html_escaped(out, node->info, lang_len) || !summa_md__buf_append_ch(out, '"')) {
                    return false;
                }
            }
        }
        return summa_md__buf_append_ch(out, '>') &&
               summa_md__append_html_escaped(out, node->text ? node->text : "", node->text_len) &&
               summa_md__buf_append_cstr(out, "</code></pre>\n");
    }

    case SUMMA_MD_LIST: {
        if (node->ordered) {
            if (node->level != 1) {
                char buf[48];
                int  n = snprintf(buf, sizeof(buf), "<ol start=\"%d\">\n", node->level);
                if (n <= 0 || !summa_md__buf_append(out, buf, (size_t)n)) {
                    return false;
                }
            } else if (!summa_md__buf_append_cstr(out, "<ol>\n")) {
                return false;
            }
        } else if (!summa_md__buf_append_cstr(out, "<ul>\n")) {
            return false;
        }
        for (size_t i = 0u; i < node->child_count; ++i) {
            SummaMdNode* item = node->children[i];
            if (!summa_md__buf_append_cstr(out, "<li>")) {
                return false;
            }
            if (item->is_task) {
                const char* cb = item->task_checked ? "<input type=\"checkbox\" checked disabled> "
                                                    : "<input type=\"checkbox\" disabled> ";
                if (!summa_md__buf_append_cstr(out, cb)) {
                    return false;
                }
            }
            for (size_t j = 0u; j < item->child_count; ++j) {
                bool is_tight_p = node->tight && item->children[j]->type == SUMMA_MD_PARAGRAPH;
                if (!summa_md__render_html_node(item->children[j], opts, seen, is_tight_p, out)) {
                    return false;
                }
            }
            if (!summa_md__buf_append_cstr(out, "</li>\n")) {
                return false;
            }
        }
        return summa_md__buf_append_cstr(out, node->ordered ? "</ol>\n" : "</ul>\n");
    }

    case SUMMA_MD_LIST_ITEM:
        if (!summa_md__buf_append_cstr(out, "<li>")) {
            return false;
        }
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_html_node(node->children[i], opts, seen, false, out)) {
                return false;
            }
        }
        return summa_md__buf_append_cstr(out, "</li>\n");

    case SUMMA_MD_TABLE:
        if (!summa_md__buf_append_cstr(out, "<table>\n")) {
            return false;
        }
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_html_node(node->children[i], opts, seen, false, out)) {
                return false;
            }
        }
        return summa_md__buf_append_cstr(out, "</table>\n");

    case SUMMA_MD_TABLE_HEAD:
        if (!summa_md__buf_append_cstr(out, "<thead>\n")) {
            return false;
        }
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_html_node(node->children[i], opts, seen, false, out)) {
                return false;
            }
        }
        return summa_md__buf_append_cstr(out, "</thead>\n");

    case SUMMA_MD_TABLE_BODY:
        if (!summa_md__buf_append_cstr(out, "<tbody>\n")) {
            return false;
        }
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_html_node(node->children[i], opts, seen, false, out)) {
                return false;
            }
        }
        return summa_md__buf_append_cstr(out, "</tbody>\n");

    case SUMMA_MD_TABLE_ROW:
        if (!summa_md__buf_append_cstr(out, "<tr>\n")) {
            return false;
        }
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_html_node(node->children[i], opts, seen, false, out)) {
                return false;
            }
        }
        return summa_md__buf_append_cstr(out, "</tr>\n");

    case SUMMA_MD_TABLE_CELL: {
        const char* tag = node->is_header ? "th" : "td";
        if (!summa_md__buf_append_ch(out, '<') || !summa_md__buf_append_cstr(out, tag)) {
            return false;
        }
        if (node->align == SUMMA_MD_ALIGN_LEFT && !summa_md__buf_append_cstr(out, " style=\"text-align:left\"")) {
            return false;
        } else if (node->align == SUMMA_MD_ALIGN_CENTER &&
                   !summa_md__buf_append_cstr(out, " style=\"text-align:center\"")) {
            return false;
        } else if (node->align == SUMMA_MD_ALIGN_RIGHT &&
                   !summa_md__buf_append_cstr(out, " style=\"text-align:right\"")) {
            return false;
        }
        if (!summa_md__buf_append_ch(out, '>')) {
            return false;
        }
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_html_node(node->children[i], opts, seen, false, out)) {
                return false;
            }
        }
        return summa_md__buf_append_cstr(out, "</") && summa_md__buf_append_cstr(out, tag) &&
               summa_md__buf_append_cstr(out, ">\n");
    }

    case SUMMA_MD_TEXT:
        if (node->is_raw_html && !opts->escape_raw_html) {
            return summa_md__buf_append(out, node->text ? node->text : "", node->text_len);
        }
        return summa_md__append_html_escaped(out, node->text ? node->text : "", node->text_len);

    case SUMMA_MD_SOFTBREAK:
        return summa_md__buf_append_cstr(out, opts->hard_breaks ? "<br>\n" : "\n");

    case SUMMA_MD_LINEBREAK:
        return summa_md__buf_append_cstr(out, "<br>\n");

    case SUMMA_MD_CODE_SPAN:
        return summa_md__buf_append_cstr(out, "<code>") &&
               summa_md__append_html_escaped(out, node->text ? node->text : "", node->text_len) &&
               summa_md__buf_append_cstr(out, "</code>");

    case SUMMA_MD_EMPH:
        if (!summa_md__buf_append_cstr(out, "<em>")) {
            return false;
        }
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_html_node(node->children[i], opts, seen, false, out)) {
                return false;
            }
        }
        return summa_md__buf_append_cstr(out, "</em>");

    case SUMMA_MD_STRONG:
        if (!summa_md__buf_append_cstr(out, "<strong>")) {
            return false;
        }
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_html_node(node->children[i], opts, seen, false, out)) {
                return false;
            }
        }
        return summa_md__buf_append_cstr(out, "</strong>");

    case SUMMA_MD_STRIKETHROUGH:
        if (!summa_md__buf_append_cstr(out, "<del>")) {
            return false;
        }
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_html_node(node->children[i], opts, seen, false, out)) {
                return false;
            }
        }
        return summa_md__buf_append_cstr(out, "</del>");

    case SUMMA_MD_LINK: {
        bool safe = !opts->safe_urls || summa_md_url_is_safe(node->url, node->url_len);
        if (!summa_md__buf_append_cstr(out, "<a")) {
            return false;
        }
        if (safe && (!summa_md__buf_append_cstr(out, " href=\"") ||
                     !summa_md__append_html_escaped(out, node->url ? node->url : "", node->url_len) ||
                     !summa_md__buf_append_ch(out, '"'))) {
            return false;
        }
        if (node->title_len > 0u && (!summa_md__buf_append_cstr(out, " title=\"") ||
                                     !summa_md__append_html_escaped(out, node->title, node->title_len) ||
                                     !summa_md__buf_append_ch(out, '"'))) {
            return false;
        }
        if (!summa_md__buf_append_ch(out, '>')) {
            return false;
        }
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_html_node(node->children[i], opts, seen, false, out)) {
                return false;
            }
        }
        return summa_md__buf_append_cstr(out, "</a>");
    }

    case SUMMA_MD_IMAGE: {
        bool          safe = !opts->safe_urls || summa_md_url_is_safe(node->url, node->url_len);
        SummaMdBuffer alt  = {0};
        if (!summa_md__collect_text(node, &alt)) {
            return false;
        }
        bool ok = summa_md__buf_append_cstr(out, "<img");
        if (ok && safe) {
            ok = summa_md__buf_append_cstr(out, " src=\"") &&
                 summa_md__append_html_escaped(out, node->url ? node->url : "", node->url_len) &&
                 summa_md__buf_append_ch(out, '"');
        }
        if (ok) {
            ok = summa_md__buf_append_cstr(out, " alt=\"") &&
                 summa_md__append_html_escaped(out, alt.data ? alt.data : "", alt.len) &&
                 summa_md__buf_append_ch(out, '"');
        }
        if (ok && node->title_len > 0u) {
            ok = summa_md__buf_append_cstr(out, " title=\"") &&
                 summa_md__append_html_escaped(out, node->title, node->title_len) && summa_md__buf_append_ch(out, '"');
        }
        summa_md_buffer_free(&alt);
        return ok && summa_md__buf_append_ch(out, '>');
    }
    }
    return false;
}

SummaMdError summa_md_render_html(const SummaMdNode* doc, const SummaMdHtmlOptions* opts, SummaMdBuffer* out) {
    if (!doc || !out) {
        return SUMMA_MD_ERR_INVALID_ARG;
    }
    *out                     = (SummaMdBuffer){0};
    SummaMdHtmlOptions hopts = opts ? *opts : summa_md_html_options_default();
    SummaMdSlugSet     seen  = {0};
    bool               ok    = summa_md__render_html_node(doc, &hopts, &seen, false, out);
    summa_md__slug_set_free(&seen);
    if (!ok) {
        summa_md_buffer_free(out);
        return SUMMA_MD_ERR_OOM;
    }
    if (!out->data && !summa_md__buf_append(out, "", 0u)) {
        return SUMMA_MD_ERR_OOM;
    }
    return SUMMA_MD_OK;
}

/* ── ANSI & Plain-Text Renderers ──────────────────────────────────────────── */

static bool summa_md__append_ansi_wrapped(SummaMdBuffer* out, const char* s, size_t len, size_t wrap_width) {
    if (wrap_width == 0u || len <= wrap_width) {
        return summa_md__buf_append(out, s, len);
    }
    size_t col = 0u;
    size_t i   = 0u;
    while (i < len) {
        if (s[i] == '\033') {
            /* Pass SGR escape sequences through without advancing visual column. */
            size_t j = i + 1u;
            if (j < len && s[j] == '[') {
                ++j;
                while (j < len && s[j] != 'm') {
                    ++j;
                }
                if (j < len) {
                    ++j;
                }
            }
            if (!summa_md__buf_append(out, s + i, j - i)) {
                return false;
            }
            i = j;
            continue;
        }
        if (s[i] == '\n') {
            if (!summa_md__buf_append_ch(out, '\n')) {
                return false;
            }
            col = 0u;
            ++i;
            continue;
        }
        if (s[i] == ' ' && col >= wrap_width) {
            if (!summa_md__buf_append_ch(out, '\n')) {
                return false;
            }
            col = 0u;
            ++i;
            continue;
        }
        if (!summa_md__buf_append_ch(out, s[i])) {
            return false;
        }
        ++col;
        ++i;
    }
    return true;
}

static bool summa_md__render_ansi_node(
    const SummaMdNode* node, bool color, size_t wrap_width, bool plain_only, size_t indent, SummaMdBuffer* out) {
    switch (node->type) {
    case SUMMA_MD_DOCUMENT:
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_ansi_node(node->children[i], color, wrap_width, plain_only, indent, out)) {
                return false;
            }
        }
        return true;

    case SUMMA_MD_HEADING: {
        if (color && !plain_only && !summa_md__buf_append_cstr(out, "\033[1;36m")) {
            return false;
        }
        if (!plain_only) {
            for (int h = 0; h < node->level; ++h) {
                if (!summa_md__buf_append_ch(out, '#')) {
                    return false;
                }
            }
            if (!summa_md__buf_append_ch(out, ' ')) {
                return false;
            }
        }
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_ansi_node(node->children[i], color, 0u, plain_only, indent, out)) {
                return false;
            }
        }
        if (color && !plain_only && !summa_md__buf_append_cstr(out, "\033[0m")) {
            return false;
        }
        return summa_md__buf_append_cstr(out, "\n\n");
    }

    case SUMMA_MD_PARAGRAPH: {
        SummaMdBuffer pbuf = {0};
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_ansi_node(node->children[i], color, 0u, plain_only, indent, &pbuf)) {
                summa_md_buffer_free(&pbuf);
                return false;
            }
        }
        bool ok =
            summa_md__append_ansi_wrapped(out, pbuf.data ? pbuf.data : "", pbuf.len, plain_only ? 0u : wrap_width);
        summa_md_buffer_free(&pbuf);
        return ok && summa_md__buf_append_ch(out, '\n');
    }

    case SUMMA_MD_THEMATIC_BREAK:
        if (color && !plain_only) {
            return summa_md__buf_append_cstr(out, "\033[2m--------------------------------\033[0m\n");
        }
        return plain_only ? summa_md__buf_append_ch(out, '\n')
                          : summa_md__buf_append_cstr(out, "--------------------------------\n");

    case SUMMA_MD_BLOCKQUOTE: {
        SummaMdBuffer inner = {0};
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_ansi_node(node->children[i], color, wrap_width, plain_only, indent, &inner)) {
                summa_md_buffer_free(&inner);
                return false;
            }
        }
        size_t pos = 0u;
        while (pos < inner.len) {
            size_t nl = pos;
            while (nl < inner.len && inner.data[nl] != '\n') {
                ++nl;
            }
            if (!plain_only) {
                if (color && !summa_md__buf_append_cstr(out, "\033[2m> \033[0m")) {
                    summa_md_buffer_free(&inner);
                    return false;
                }
                if (!color && !summa_md__buf_append_cstr(out, "> ")) {
                    summa_md_buffer_free(&inner);
                    return false;
                }
            }
            if (!summa_md__buf_append(out, inner.data + pos, nl - pos) || !summa_md__buf_append_ch(out, '\n')) {
                summa_md_buffer_free(&inner);
                return false;
            }
            pos = nl + 1u;
        }
        summa_md_buffer_free(&inner);
        return true;
    }

    case SUMMA_MD_CODE_BLOCK:
        if (color && !plain_only && !summa_md__buf_append_cstr(out, "\033[2m")) {
            return false;
        }
        if (!summa_md__buf_append(out, node->text ? node->text : "", node->text_len)) {
            return false;
        }
        if (color && !plain_only && !summa_md__buf_append_cstr(out, "\033[0m")) {
            return false;
        }
        return true;

    case SUMMA_MD_LIST:
        for (size_t i = 0u; i < node->child_count; ++i) {
            SummaMdNode* item = node->children[i];
            for (size_t sp = 0u; sp < indent; ++sp) {
                if (!summa_md__buf_append_ch(out, ' ')) {
                    return false;
                }
            }
            if (node->ordered) {
                char num[32];
                int  n = snprintf(num, sizeof(num), "%d. ", node->level + (int)i);
                if (n <= 0 || !summa_md__buf_append(out, num, (size_t)n)) {
                    return false;
                }
            } else if (!summa_md__buf_append_cstr(out, "- ")) {
                return false;
            }
            if (item->is_task && !summa_md__buf_append_cstr(out, item->task_checked ? "[x] " : "[ ] ")) {
                return false;
            }
            for (size_t j = 0u; j < item->child_count; ++j) {
                if (!summa_md__render_ansi_node(item->children[j], color, wrap_width, plain_only, indent + 2u, out)) {
                    return false;
                }
            }
        }
        return true;

    case SUMMA_MD_LIST_ITEM:
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_ansi_node(node->children[i], color, wrap_width, plain_only, indent, out)) {
                return false;
            }
        }
        return true;

    case SUMMA_MD_TABLE:
    case SUMMA_MD_TABLE_HEAD:
    case SUMMA_MD_TABLE_BODY:
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_ansi_node(node->children[i], color, wrap_width, plain_only, indent, out)) {
                return false;
            }
        }
        return true;

    case SUMMA_MD_TABLE_ROW:
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (i > 0u && !summa_md__buf_append_cstr(out, " | ")) {
                return false;
            }
            if (!summa_md__render_ansi_node(node->children[i], color, 0u, plain_only, indent, out)) {
                return false;
            }
        }
        return summa_md__buf_append_ch(out, '\n');

    case SUMMA_MD_TABLE_CELL:
        if (node->is_header && color && !plain_only && !summa_md__buf_append_cstr(out, "\033[1m")) {
            return false;
        }
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_ansi_node(node->children[i], color, 0u, plain_only, indent, out)) {
                return false;
            }
        }
        if (node->is_header && color && !plain_only && !summa_md__buf_append_cstr(out, "\033[0m")) {
            return false;
        }
        return true;

    case SUMMA_MD_TEXT:
        return summa_md__buf_append(out, node->text ? node->text : "", node->text_len);

    case SUMMA_MD_SOFTBREAK:
    case SUMMA_MD_LINEBREAK:
        return summa_md__buf_append_ch(out, '\n');

    case SUMMA_MD_CODE_SPAN:
        if (color && !plain_only) {
            return summa_md__buf_append_cstr(out, "\033[33m") &&
                   summa_md__buf_append(out, node->text ? node->text : "", node->text_len) &&
                   summa_md__buf_append_cstr(out, "\033[0m");
        }
        return summa_md__buf_append(out, node->text ? node->text : "", node->text_len);

    case SUMMA_MD_EMPH:
        if (color && !plain_only && !summa_md__buf_append_cstr(out, "\033[3m")) {
            return false;
        }
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_ansi_node(node->children[i], color, 0u, plain_only, indent, out)) {
                return false;
            }
        }
        return !(color && !plain_only) || summa_md__buf_append_cstr(out, "\033[0m");

    case SUMMA_MD_STRONG:
        if (color && !plain_only && !summa_md__buf_append_cstr(out, "\033[1m")) {
            return false;
        }
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_ansi_node(node->children[i], color, 0u, plain_only, indent, out)) {
                return false;
            }
        }
        return !(color && !plain_only) || summa_md__buf_append_cstr(out, "\033[0m");

    case SUMMA_MD_STRIKETHROUGH:
        if (color && !plain_only && !summa_md__buf_append_cstr(out, "\033[9m")) {
            return false;
        }
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_ansi_node(node->children[i], color, 0u, plain_only, indent, out)) {
                return false;
            }
        }
        return !(color && !plain_only) || summa_md__buf_append_cstr(out, "\033[0m");

    case SUMMA_MD_LINK:
        if (color && !plain_only && !summa_md__buf_append_cstr(out, "\033[4;34m")) {
            return false;
        }
        for (size_t i = 0u; i < node->child_count; ++i) {
            if (!summa_md__render_ansi_node(node->children[i], color, 0u, plain_only, indent, out)) {
                return false;
            }
        }
        if (color && !plain_only && !summa_md__buf_append_cstr(out, "\033[0m")) {
            return false;
        }
        if (!plain_only && node->url_len > 0u && summa_md_url_is_safe(node->url, node->url_len)) {
            return summa_md__buf_append_cstr(out, " (") && summa_md__buf_append(out, node->url, node->url_len) &&
                   summa_md__buf_append_ch(out, ')');
        }
        return true;

    case SUMMA_MD_IMAGE: {
        SummaMdBuffer alt = {0};
        if (!summa_md__collect_text(node, &alt)) {
            return false;
        }
        bool ok = plain_only ? summa_md__buf_append(out, alt.data ? alt.data : "", alt.len)
                             : (summa_md__buf_append_cstr(out, "[image: ") &&
                                summa_md__buf_append(out, alt.data ? alt.data : "", alt.len) &&
                                summa_md__buf_append_ch(out, ']'));
        summa_md_buffer_free(&alt);
        return ok;
    }
    }
    return false;
}

SummaMdError summa_md_render_ansi(const SummaMdNode* doc, const SummaMdAnsiOptions* opts, SummaMdBuffer* out) {
    if (!doc || !out) {
        return SUMMA_MD_ERR_INVALID_ARG;
    }
    *out                     = (SummaMdBuffer){0};
    SummaMdAnsiOptions aopts = opts ? *opts : summa_md_ansi_options_default();
    if (!summa_md__render_ansi_node(doc, aopts.use_color, aopts.wrap_width, false, 0u, out)) {
        summa_md_buffer_free(out);
        return SUMMA_MD_ERR_OOM;
    }
    if (!out->data && !summa_md__buf_append(out, "", 0u)) {
        return SUMMA_MD_ERR_OOM;
    }
    return SUMMA_MD_OK;
}

SummaMdError summa_md_render_plain(const SummaMdNode* doc, SummaMdBuffer* out) {
    if (!doc || !out) {
        return SUMMA_MD_ERR_INVALID_ARG;
    }
    *out = (SummaMdBuffer){0};
    if (!summa_md__render_ansi_node(doc, false, 0u, true, 0u, out)) {
        summa_md_buffer_free(out);
        return SUMMA_MD_ERR_OOM;
    }
    if (!out->data && !summa_md__buf_append(out, "", 0u)) {
        return SUMMA_MD_ERR_OOM;
    }
    return SUMMA_MD_OK;
}

/* ── One-Shot Convenience Helpers ─────────────────────────────────────────── */

SummaMdError summa_md_to_html(const char*                input,
                              size_t                     len,
                              const SummaMdParseOptions* popts,
                              const SummaMdHtmlOptions*  hopts,
                              SummaMdBuffer*             out) {
    if (!out) {
        return SUMMA_MD_ERR_INVALID_ARG;
    }
    SummaMdNode* doc = nullptr;
    SummaMdError err = summa_md_parse(input, len, popts, &doc);
    if (err != SUMMA_MD_OK) {
        return err;
    }
    err = summa_md_render_html(doc, hopts, out);
    summa_md_node_free(doc);
    return err;
}

SummaMdError summa_md_to_ansi(const char*                input,
                              size_t                     len,
                              const SummaMdParseOptions* popts,
                              const SummaMdAnsiOptions*  aopts,
                              SummaMdBuffer*             out) {
    if (!out) {
        return SUMMA_MD_ERR_INVALID_ARG;
    }
    SummaMdNode* doc = nullptr;
    SummaMdError err = summa_md_parse(input, len, popts, &doc);
    if (err != SUMMA_MD_OK) {
        return err;
    }
    err = summa_md_render_ansi(doc, aopts, out);
    summa_md_node_free(doc);
    return err;
}

#endif /* SUMMA_MARKDOWN_IMPLEMENTATION_ONCE */
#endif /* SUMMA_MARKDOWN_IMPLEMENTATION */
