#ifndef BRED_BRED_SYNTAX_H
#define BRED_BRED_SYNTAX_H

/*
 * bred/bred_syntax.h — language modes, stateful per-line tokenizers, theme tokens, and paren matching.
 */

#include <komodo/km_types.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct BredBuffer BredBuffer;

/* Index of a mode in the registry of bred_mode.h, which starts with these built-in ones. */
typedef unsigned BredMajorMode;

enum {
    BRED_MODE_FUNDAMENTAL = 0,
    BRED_MODE_SCHEME,
    BRED_MODE_C,
    BRED_MODE_DAYBREAK,
    BRED_MODE_DRON,
    BRED_MODE_MARKDOWN,
    BRED_MODE_BAZEL,
    BRED_MODE_CLOJURE,
    BRED_MODE_RUST,
    BRED_MODE_GO,
    BRED_MODE_TYPESCRIPT,
    BRED_MODE_JAVASCRIPT,
    BRED_MODE_HTML,
    BRED_MODE_CSS,
    BRED_MODE_JSON,
    BRED_MODE_YAML,
    BRED_MODE_TOML,
    BRED_MODE_SHELL,
    BRED_MODE_MAKEFILE,
    BRED_MODE_BUILTIN_COUNT,
    BRED_MODE_NONE = 0x7fffffff,
};

/* Token kinds are the ids of the built-in faces, see bred_face.h. */
typedef enum {
    BRED_TOK_DEFAULT = 0,
    BRED_TOK_COMMENT,
    BRED_TOK_KEYWORD,
    BRED_TOK_BUILTIN,
    BRED_TOK_TYPE,
    BRED_TOK_STRING,
    BRED_TOK_NUMBER,
    BRED_TOK_CONSTANT,
    BRED_TOK_PREPROC,
    BRED_TOK_OPERATOR,
} BredTokKind;

typedef struct {
    size_t   start;
    size_t   len;
    unsigned kind; /* face id: a BredTokKind, or any face of a highlighter defined in Scheme */
} BredTokenSpan;

typedef struct {
    BredTokenSpan* items;
    size_t         count;
    size_t         cap;
} BredSpanList;

typedef struct {
    uint16_t block_comment_depth;
    bool     in_string;
    char     string_delim;
    bool     in_triple_quote;
    bool     in_code_fence;
    bool     in_preproc_cont;
    bool     in_raw_string;
    uint8_t  raw_delim_hashes;
    bool     in_tag;
    uint8_t  frontmatter_state;
    int64_t  highlighter_state; /* see bred_highlight.h */
    int64_t  inner_state;       /* highlighter_state of the highlighter inside an #:inner region */
    uint16_t inner_depth;       /* its block_comment_depth */
    bool     past_first_line;   /* set by highlighters after any line, for #:first-line */
} BredLexState;

typedef struct {
    BredLexState end_state;
    BredSpanList spans;
    bool         valid;
    bool         has_prev_end;
} BredCachedLine;

typedef struct {
    BredCachedLine* lines;
    size_t          count;
    size_t          cap;
    size_t          dirty_from;
    size_t          dirty_to;
    size_t          lexed_end;
    bool            has_dirty;
    BredMajorMode   cached_mode;        /* language, see bred_buffer_language() */
    uint64_t        cached_highlighter; /* its id, or 0 */
    size_t          last_relexed_count;
} BredSyntaxCache;

typedef struct {
    KmColor bg;
    KmColor bg_inactive;
    KmColor gutter_bg;
    KmColor gutter_fg;
    KmColor fg;
    KmColor accent;
    KmColor cursor_bg;
    KmColor cursor_fg;
    KmColor modeline_active_bg;
    KmColor modeline_inactive_bg;
    KmColor modeline_fg;
    KmColor border;

    KmColor comment_fg;
    KmColor keyword_fg;
    KmColor builtin_fg;
    KmColor type_fg;
    KmColor string_fg;
    KmColor number_fg;
    KmColor constant_fg;
    KmColor preproc_fg;
    KmColor operator_fg;

    KmColor paren_match_bg;
    KmColor paren_mismatch_bg;
    KmColor current_line_bg;
    KmColor region_bg;
    KmColor search_match_bg;
    KmColor search_cur_bg;
    KmColor scrollbar_bg;
    KmColor scrollbar_fg;

    KmColor diag_error_fg;
    KmColor diag_error_bg;
    KmColor diag_warn_fg;
    KmColor diag_warn_bg;
    KmColor diag_info_fg;
    KmColor diag_info_bg;

    KmColor dbg_bp_fg;
    KmColor dbg_bp_disabled_fg;
    KmColor dbg_bp_cond_fg;
    KmColor dbg_pc_bg;
    KmColor dbg_pc_fg;
    KmColor dbg_frame_bg;
    KmColor dbg_changed_fg;
} BredTheme;

void bred_span_list_free(BredSpanList* list);
void bred_span_push(BredSpanList* out, size_t start, size_t len, unsigned kind);
void bred_syntax_tokenize_line(
    BredMajorMode mode, const char* text, size_t len, BredLexState* state, BredSpanList* out);
void bred_syntax_cache_free(BredSyntaxCache* cache);
void bred_syntax_cache_invalidate(BredBuffer* buf, size_t from_line, size_t to_line, ptrdiff_t line_delta);
void bred_syntax_cache_prepare(BredBuffer* buf, size_t up_to_line);
const BredSpanList* bred_syntax_cache_get_line(BredBuffer* buf, size_t line_idx);

BredTheme bred_theme_default(bool dark);
/* Finds the offset in BredTheme of the color called `name`, such as "comment-fg". */
bool bred_theme_slot(const char* name, size_t* out_offset);

bool bred_syntax_find_matching_paren(const BredBuffer* buf,
                                     size_t            line,
                                     size_t            col,
                                     size_t*           out_src_line,
                                     size_t*           out_src_col,
                                     size_t*           out_dst_line,
                                     size_t*           out_dst_col,
                                     bool*             out_mismatch);

#endif /* BRED_BRED_SYNTAX_H */
