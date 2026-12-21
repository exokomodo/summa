#include <bred/bred_buffer.h>
#include <bred/bred_highlight.h>
#include <bred/bred_syntax.h>
#include <stdlib.h>
#include <string.h>

void bred_span_list_free(BredSpanList* list) {
    if (!list)
        return;
    free(list->items);
    list->items = nullptr;
    list->count = 0;
    list->cap   = 0;
}

void bred_span_push(BredSpanList* out, size_t start, size_t len, unsigned kind) {
    if (!out || len == 0)
        return;
    if (out->count > 0) {
        BredTokenSpan* prev = &out->items[out->count - 1u];
        if (prev->kind == kind && prev->start + prev->len == start) {
            prev->len += len;
            return;
        }
    }
    if (out->count == out->cap) {
        size_t         next  = out->cap ? out->cap * 2u : 32u;
        BredTokenSpan* grown = realloc(out->items, next * sizeof(BredTokenSpan));
        if (!grown)
            return;
        out->items = grown;
        out->cap   = next;
    }
    out->items[out->count++] = (BredTokenSpan){.start = start, .len = len, .kind = kind};
}

static bool bred_lex_state_eq(BredLexState a, BredLexState b) {
    return a.block_comment_depth == b.block_comment_depth && a.highlighter_state == b.highlighter_state &&
           a.inner_state == b.inner_state && a.inner_depth == b.inner_depth && a.past_first_line == b.past_first_line;
}

void bred_syntax_cache_free(BredSyntaxCache* cache) {
    if (!cache)
        return;
    for (size_t i = 0; i < cache->count; ++i) {
        bred_span_list_free(&cache->lines[i].spans);
    }
    free(cache->lines);
    memset(cache, 0, sizeof(*cache));
}

static bool bred_syntax_cache_ensure_cap(BredSyntaxCache* cache, size_t need) {
    if (need <= cache->cap)
        return true;
    size_t next = cache->cap ? cache->cap : 64u;
    while (next < need)
        next *= 2u;
    BredCachedLine* grown = realloc(cache->lines, next * sizeof(BredCachedLine));
    if (!grown)
        return false;
    memset(&grown[cache->cap], 0, (next - cache->cap) * sizeof(BredCachedLine));
    cache->lines = grown;
    cache->cap   = next;
    return true;
}

void bred_syntax_cache_invalidate(BredBuffer* buf, size_t from_line, size_t to_line, ptrdiff_t line_delta) {
    if (!buf)
        return;
    BredSyntaxCache*       c  = &buf->syntax_cache;
    const BredHighlighter* hl = bred_buffer_highlighter(buf);
    if (c->count == 0 || c->cached_mode != bred_buffer_language(buf) ||
        c->cached_highlighter != bred_highlighter_id(hl)) {
        bred_syntax_cache_free(c);
        return;
    }

    size_t old_count = c->count;
    size_t new_count = buf->line_count;
    if (line_delta < 0) {
        size_t del_cnt = (size_t)(-line_delta);
        size_t rem_s   = from_line + 1u;
        size_t rem_e   = rem_s + del_cnt;
        if (rem_e > old_count)
            rem_e = old_count;
        for (size_t i = rem_s; i < rem_e; ++i) {
            bred_span_list_free(&c->lines[i].spans);
            memset(&c->lines[i], 0, sizeof(c->lines[i]));
        }
        if (rem_e < old_count && rem_s < old_count) {
            memmove(&c->lines[rem_s], &c->lines[rem_e], (old_count - rem_e) * sizeof(BredCachedLine));
            size_t cleared = old_count - (rem_s + (old_count - rem_e));
            if (cleared > 0)
                memset(&c->lines[old_count - cleared], 0, cleared * sizeof(BredCachedLine));
        }
        c->count = new_count;
        if (c->lexed_end > from_line + 1u) {
            c->lexed_end = (c->lexed_end > del_cnt) ? (c->lexed_end - del_cnt) : 0u;
        }
    } else if (line_delta > 0) {
        size_t ins_cnt = (size_t)line_delta;
        if (!bred_syntax_cache_ensure_cap(c, new_count)) {
            bred_syntax_cache_free(c);
            return;
        }
        size_t ins_at = from_line + 1u;
        if (ins_at < old_count) {
            memmove(&c->lines[ins_at + ins_cnt], &c->lines[ins_at], (old_count - ins_at) * sizeof(BredCachedLine));
        }
        for (size_t i = ins_at; i < ins_at + ins_cnt && i < new_count; ++i) {
            memset(&c->lines[i], 0, sizeof(c->lines[i]));
        }
        c->count = new_count;
        if (c->lexed_end > ins_at) {
            c->lexed_end += ins_cnt;
        }
    } else if (new_count != old_count) {
        bred_syntax_cache_free(c);
        return;
    }

    size_t new_to = (line_delta >= 0) ? (to_line + (size_t)line_delta) : from_line;
    if (new_to >= new_count && new_count > 0)
        new_to = new_count - 1u;

    if (from_line < c->lexed_end) {
        if (!c->has_dirty) {
            c->dirty_from = from_line;
            c->dirty_to   = new_to;
            c->has_dirty  = true;
        } else {
            if (from_line < c->dirty_from)
                c->dirty_from = from_line;
            if (c->dirty_to < from_line)
                c->dirty_to = from_line;
            if (line_delta != 0 && c->dirty_to >= from_line) {
                ptrdiff_t shifted = (ptrdiff_t)c->dirty_to + line_delta;
                c->dirty_to       = shifted > 0 ? (size_t)shifted : 0u;
            }
            if (new_to > c->dirty_to)
                c->dirty_to = new_to;
        }
        if (c->dirty_to >= new_count && new_count > 0)
            c->dirty_to = new_count - 1u;
    }
    if (c->lexed_end > new_count)
        c->lexed_end = new_count;
}

void bred_syntax_cache_prepare(BredBuffer* buf, size_t up_to_line) {
    if (!buf || buf->line_count == 0)
        return;
    BredSyntaxCache* c  = &buf->syntax_cache;
    BredHighlighter* hl = bred_buffer_highlighter(buf);
    if (c->cached_mode != bred_buffer_language(buf) || c->cached_highlighter != bred_highlighter_id(hl) ||
        c->count != buf->line_count) {
        bred_syntax_cache_free(c);
        if (!bred_syntax_cache_ensure_cap(c, buf->line_count))
            return;
        c->count              = buf->line_count;
        c->cached_mode        = bred_buffer_language(buf);
        c->cached_highlighter = bred_highlighter_id(hl);
        c->lexed_end          = 0;
        c->has_dirty          = false;
    }

    size_t target = up_to_line < buf->line_count ? up_to_line : (buf->line_count - 1u);
    if (!c->has_dirty && target < c->lexed_end)
        return;

    c->last_relexed_count = 0;
    size_t li             = c->has_dirty ? c->dirty_from : c->lexed_end;
    if (li > c->lexed_end)
        li = c->lexed_end;

    BredLexState st = {0};
    if (li > 0 && c->lines[li - 1u].valid)
        st = c->lines[li - 1u].end_state;

    while (li < buf->line_count) {
        if (!c->has_dirty && li > target)
            break;

        BredCachedLine* entry   = &c->lines[li];
        BredLexState    old_end = entry->end_state;
        bool            had_old = entry->has_prev_end;

        if (hl) {
            bred_highlighter_line(hl, buf->lines[li].text, buf->lines[li].len, &st, &entry->spans);
        } else {
            entry->spans.count = 0u;
            bred_span_push(&entry->spans, 0u, buf->lines[li].len, BRED_TOK_DEFAULT);
        }
        entry->end_state    = st;
        entry->valid        = true;
        entry->has_prev_end = true;
        c->last_relexed_count++;
        if (li + 1u > c->lexed_end)
            c->lexed_end = li + 1u;

        if (c->has_dirty && li >= c->dirty_to && had_old && bred_lex_state_eq(old_end, st)) {
            c->has_dirty = false;
            if (target < c->lexed_end)
                break;
            li = c->lexed_end;
            if (li > 0 && li <= buf->line_count && c->lines[li - 1u].valid)
                st = c->lines[li - 1u].end_state;
            continue;
        }
        li++;
    }
    if (c->has_dirty && li >= c->lexed_end) {
        c->has_dirty = false;
    }
}

const BredSpanList* bred_syntax_cache_get_line(BredBuffer* buf, size_t line_idx) {
    if (!buf || line_idx >= buf->line_count)
        return nullptr;
    bred_syntax_cache_prepare(buf, line_idx);
    if (line_idx < buf->syntax_cache.count && buf->syntax_cache.lines[line_idx].valid) {
        return &buf->syntax_cache.lines[line_idx].spans;
    }
    return nullptr;
}

BredTheme bred_theme_default(bool dark) {
    if (dark) {
        return (BredTheme){
            .bg                   = km_color_rgb(18, 20, 28),
            .bg_inactive          = km_color_rgb(15, 17, 24),
            .gutter_bg            = km_color_rgb(24, 27, 37),
            .gutter_fg            = km_color_rgb(98, 108, 130),
            .fg                   = km_color_rgb(228, 234, 244),
            .accent               = km_color_rgb(92, 184, 255),
            .cursor_bg            = km_color_rgb(255, 198, 92),
            .cursor_fg            = km_color_rgb(18, 20, 28),
            .modeline_active_bg   = km_color_rgb(44, 58, 84),
            .modeline_inactive_bg = km_color_rgb(30, 34, 46),
            .modeline_fg          = km_color_rgb(235, 240, 248),
            .border               = km_color_rgb(66, 76, 98),
            .comment_fg           = km_color_rgb(116, 152, 132),
            .keyword_fg           = km_color_rgb(198, 138, 255),
            .builtin_fg           = km_color_rgb(98, 184, 255),
            .type_fg              = km_color_rgb(110, 220, 198),
            .string_fg            = km_color_rgb(162, 214, 132),
            .number_fg            = km_color_rgb(245, 178, 112),
            .constant_fg          = km_color_rgb(255, 148, 168),
            .preproc_fg           = km_color_rgb(236, 156, 104),
            .operator_fg          = km_color_rgb(168, 182, 206),
            .paren_match_bg       = km_color_rgba(92, 184, 255, 96),
            .paren_mismatch_bg    = km_color_rgba(240, 78, 96, 140),
            .current_line_bg      = km_color_rgba(255, 255, 255, 14),
            .region_bg            = km_color_rgba(74, 128, 212, 115),
            .search_match_bg      = km_color_rgba(128, 168, 92, 110),
            .search_cur_bg        = km_color_rgba(255, 198, 92, 150),
            .scrollbar_bg         = km_color_rgb(24, 27, 37),
            .scrollbar_fg         = km_color_rgb(76, 88, 116),
            .diag_error_fg        = km_color_rgb(245, 92, 108),
            .diag_error_bg        = km_color_rgba(245, 92, 108, 34),
            .diag_warn_fg         = km_color_rgb(248, 196, 84),
            .diag_warn_bg         = km_color_rgba(248, 196, 84, 28),
            .diag_info_fg         = km_color_rgb(96, 192, 255),
            .diag_info_bg         = km_color_rgba(96, 192, 255, 24),
            .dbg_bp_fg            = km_color_rgb(236, 78, 88),
            .dbg_bp_disabled_fg   = km_color_rgb(122, 130, 148),
            .dbg_bp_cond_fg       = km_color_rgb(245, 184, 72),
            .dbg_pc_bg            = km_color_rgba(72, 136, 78, 72),
            .dbg_pc_fg            = km_color_rgb(112, 224, 128),
            .dbg_frame_bg         = km_color_rgba(92, 148, 220, 48),
            .dbg_changed_fg       = km_color_rgb(255, 196, 92),
        };
    }
    return (BredTheme){
        .bg                   = km_color_rgb(246, 247, 250),
        .bg_inactive          = km_color_rgb(236, 238, 243),
        .gutter_bg            = km_color_rgb(228, 232, 239),
        .gutter_fg            = km_color_rgb(120, 130, 148),
        .fg                   = km_color_rgb(28, 32, 42),
        .accent               = km_color_rgb(32, 108, 204),
        .cursor_bg            = km_color_rgb(224, 92, 64),
        .cursor_fg            = km_color_rgb(255, 255, 255),
        .modeline_active_bg   = km_color_rgb(64, 104, 164),
        .modeline_inactive_bg = km_color_rgb(198, 205, 218),
        .modeline_fg          = km_color_rgb(250, 252, 255),
        .border               = km_color_rgb(172, 180, 196),
        .comment_fg           = km_color_rgb(76, 128, 86),
        .keyword_fg           = km_color_rgb(138, 44, 178),
        .builtin_fg           = km_color_rgb(28, 102, 196),
        .type_fg              = km_color_rgb(16, 128, 128),
        .string_fg            = km_color_rgb(44, 132, 62),
        .number_fg            = km_color_rgb(184, 94, 24),
        .constant_fg          = km_color_rgb(188, 42, 74),
        .preproc_fg           = km_color_rgb(164, 82, 28),
        .operator_fg          = km_color_rgb(84, 94, 116),
        .paren_match_bg       = km_color_rgba(32, 108, 204, 72),
        .paren_mismatch_bg    = km_color_rgba(220, 56, 72, 110),
        .current_line_bg      = km_color_rgba(0, 0, 0, 12),
        .region_bg            = km_color_rgba(64, 128, 224, 80),
        .search_match_bg      = km_color_rgba(92, 172, 92, 85),
        .search_cur_bg        = km_color_rgba(240, 164, 48, 140),
        .scrollbar_bg         = km_color_rgb(228, 232, 239),
        .scrollbar_fg         = km_color_rgb(156, 168, 188),
        .diag_error_fg        = km_color_rgb(208, 42, 58),
        .diag_error_bg        = km_color_rgba(220, 56, 72, 26),
        .diag_warn_fg         = km_color_rgb(196, 128, 16),
        .diag_warn_bg         = km_color_rgba(214, 152, 24, 26),
        .diag_info_fg         = km_color_rgb(32, 118, 212),
        .diag_info_bg         = km_color_rgba(48, 128, 224, 22),
        .dbg_bp_fg            = km_color_rgb(212, 48, 56),
        .dbg_bp_disabled_fg   = km_color_rgb(138, 146, 160),
        .dbg_bp_cond_fg       = km_color_rgb(196, 124, 12),
        .dbg_pc_bg            = km_color_rgba(88, 188, 98, 60),
        .dbg_pc_fg            = km_color_rgb(32, 132, 48),
        .dbg_frame_bg         = km_color_rgba(52, 112, 198, 40),
        .dbg_changed_fg       = km_color_rgb(192, 108, 12),
    };
}

static bool bred_is_open_delim(char ch) {
    return ch == '(' || ch == '[' || ch == '{';
}
static bool bred_is_close_delim(char ch) {
    return ch == ')' || ch == ']' || ch == '}';
}
static char bred_matching_delim(char ch) {
    switch (ch) {
    case '(':
        return ')';
    case ')':
        return '(';
    case '[':
        return ']';
    case ']':
        return '[';
    case '{':
        return '}';
    case '}':
        return '{';
    default:
        return '\0';
    }
}

typedef struct {
    char   ch;
    size_t line;
    size_t col;
} BredParenEntry;

bool bred_syntax_find_matching_paren(const BredBuffer* buf,
                                     size_t            line,
                                     size_t            col,
                                     size_t*           out_src_line,
                                     size_t*           out_src_col,
                                     size_t*           out_dst_line,
                                     size_t*           out_dst_col,
                                     bool*             out_mismatch) {
    if (!buf || buf->line_count == 0 || line >= buf->line_count)
        return false;
    const BredLine* ln = &buf->lines[line];

    size_t sl   = line;
    size_t sc   = col;
    char   ch   = (col < ln->len) ? ln->text[col] : '\0';
    bool   have = bred_is_open_delim(ch) || bred_is_close_delim(ch);
    if (!have && col > 0 && col <= ln->len && bred_is_close_delim(ln->text[col - 1u])) {
        sc   = col - 1u;
        ch   = ln->text[sc];
        have = true;
    }
    if (!have)
        return false;

    /* The rules of a highlighter need not mention parentheses for them to count. */
    BredParenEntry* stack = nullptr;
    size_t          sp    = 0;
    size_t          scap  = 0;

    bool   src_is_delim  = false;
    bool   found         = false;
    size_t dst_line      = sl;
    size_t dst_col       = sc;
    bool   tracking_open = false;
    size_t open_depth    = 0;

    for (size_t li = 0; li < buf->line_count && !found; ++li) {
        const BredLine*     cur       = &buf->lines[li];
        const BredSpanList* cached_sp = bred_syntax_cache_get_line((BredBuffer*)buf, li);
        if (!cached_sp)
            continue;
        for (size_t s = 0; s < cached_sp->count && !found; ++s) {
            BredTokenSpan span = cached_sp->items[s];
            if (span.kind != BRED_TOK_OPERATOR && span.kind != BRED_TOK_DEFAULT)
                continue;
            for (size_t c = span.start; c < span.start + span.len; ++c) {
                char d = cur->text[c];
                if (!bred_is_open_delim(d) && !bred_is_close_delim(d))
                    continue;
                if (li == sl && c == sc) {
                    src_is_delim = true;
                    if (bred_is_open_delim(d)) {
                        tracking_open = true;
                        open_depth    = 1;
                        continue;
                    }
                    char want = bred_matching_delim(d);
                    for (size_t k = sp; k > 0; --k) {
                        if (stack[k - 1u].ch == want) {
                            dst_line = stack[k - 1u].line;
                            dst_col  = stack[k - 1u].col;
                            found    = true;
                            break;
                        }
                    }
                    goto done;
                }
                if (tracking_open) {
                    if (d == ch) {
                        open_depth++;
                    } else if (d == bred_matching_delim(ch)) {
                        open_depth--;
                        if (open_depth == 0) {
                            dst_line = li;
                            dst_col  = c;
                            found    = true;
                            break;
                        }
                    }
                } else if (bred_is_open_delim(d)) {
                    if (sp == scap) {
                        size_t          next  = scap ? scap * 2u : 64u;
                        BredParenEntry* grown = realloc(stack, next * sizeof(BredParenEntry));
                        if (!grown)
                            goto done;
                        stack = grown;
                        scap  = next;
                    }
                    stack[sp++] = (BredParenEntry){.ch = d, .line = li, .col = c};
                } else if (sp > 0 && stack[sp - 1u].ch == bred_matching_delim(d)) {
                    sp--;
                }
            }
        }
    }

done:
    free(stack);
    if (!src_is_delim)
        return false;
    if (out_src_line)
        *out_src_line = sl;
    if (out_src_col)
        *out_src_col = sc;
    if (out_dst_line)
        *out_dst_line = dst_line;
    if (out_dst_col)
        *out_dst_col = dst_col;
    if (out_mismatch)
        *out_mismatch = !found;
    return true;
}
