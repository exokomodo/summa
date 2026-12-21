#include <bred/bred_bagit.h>
#include <bred/bred_bible.h>
#include <bred/bred_dbg.h>
#include <bred/bred_dbg_sourcemap.h>
#include <bred/bred_dbg_ui.h>
#include <bred/bred_editor.h>
#include <bred/bred_make.h>
#include <bred/bred_popup.h>
#include <bred/bred_syntax.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/regex/regex.h>
#include <terminal/terminal_kernel.h>

static const char* bred_mini_prompt(const BredEditor* ed) {
    switch (ed->mini_mode) {
    case BRED_MINI_SCHEME:
        return ed->prompt.text;
    case BRED_MINI_MX:
        return "M-x ";
    case BRED_MINI_SWITCH_BUFFER:
        return "Switch to buffer: ";
    case BRED_MINI_FIND_FILE:
        return "Find file: ";
    case BRED_MINI_WRITE_FILE:
        return "Write file: ";
    case BRED_MINI_KILL_BUFFER:
        return "Kill buffer: ";
    case BRED_MINI_DESCRIBE_CMD:
        return "Describe command: ";
    case BRED_MINI_APROPOS:
        return "Apropos: ";
    case BRED_MINI_CONFIRM_QUIT:
        return "Modified buffers exist; exit anyway? (y/n) ";
    case BRED_MINI_CONFIRM_KILL:
        return "Buffer modified; kill anyway? (y/n) ";
    case BRED_MINI_GOTO_LINE:
        return "Goto line: ";
    case BRED_MINI_LOAD_FILE:
        return "Load Scheme file: ";
    case BRED_MINI_EXT_LOAD:
        return "Load extension: ";
    case BRED_MINI_EXT_RELOAD:
        return "Reload extension: ";
    case BRED_MINI_EXT_UNLOAD:
        return "Unload extension: ";
    case BRED_MINI_EVAL_EXPR:
        return "Eval: ";
    case BRED_MINI_DIRED:
        return "Dired (directory): ";
    case BRED_MINI_DIRED_MKDIR:
        return "Create directory: ";
    case BRED_MINI_PROJECT_FIND_FILE:
        return "Find project file: ";
    case BRED_MINI_GREP:
        return "Grep (project): ";
    case BRED_MINI_GREP_REGEXP:
        return "Grep regexp (project): ";
    case BRED_MINI_COMPILE:
        return "Compile command: ";
    case BRED_MINI_COMPILE_DIR:
        return "Compile directory: ";
    case BRED_MINI_CONFIRM_COMPILE_SAVE:
        return "Save modified buffers before compiling? (y/n) ";
    case BRED_MINI_MAKE_VAR:
        return "Make var (VAR=value, or VAR= to unset): ";
    case BRED_MINI_PROJECT_TRANSIENT_DIR:
        return "Transient project dir: ";
    case BRED_MINI_ASYNC_SHELL:
        return "Async shell command: ";
    case BRED_MINI_STRING_RECTANGLE:
        return "String rectangle: ";
    case BRED_MINI_XREF_SELECT:
        return "Select definition: ";
    case BRED_MINI_IMENU:
        return "Imenu: ";
    case BRED_MINI_OCCUR:
        return "Occur: ";
    case BRED_MINI_REGEX_OCCUR:
        return "Regex occur: ";
    case BRED_MINI_QREPL_FROM:
        return ed->qrepl_regex ? "Query replace regexp: " : "Query replace: ";
    case BRED_MINI_DBG_LAUNCH:
        return "Debug launch (program [args] or target): ";
    case BRED_MINI_DBG_ATTACH:
        return "Debug attach PID: ";
    case BRED_MINI_DBG_BP_COND:
        return "BP condition (prefix scm: for Scheme): ";
    case BRED_MINI_DBG_WATCH:
        return "Watch expr: ";
    case BRED_MINI_DBG_SCHEME_WATCH:
        return "Scheme watch expr: ";
    case BRED_MINI_DBG_EVAL:
        return "Debug eval (scm: or C expr): ";
    case BRED_MINI_DBG_MEM_ADDR:
        return "Memory address expr: ";
    case BRED_MINI_DBG_PAIR_ARRAY:
        return "Pair dynamic array (ptr len): ";
    case BRED_MINI_DBG_GOTO_INDEX:
        return "Jump to array index: ";
    case BRED_MINI_DBG_PAGE_SIZE:
        return "Array page size (4-256): ";
    default:
        return "";
    }
}

void bred_minibuffer_prompt(const BredEditor* ed, char* out, size_t cap, bool* out_show_cursor) {
    if (out_show_cursor)
        *out_show_cursor = true;
    if (bred_bagit_is_minibuffer_mode(ed->mini_mode)) {
        bred_bagit_minibuffer_prompt(ed, out, cap, out_show_cursor);
        return;
    }
    if (bred_bible_is_minibuffer_mode(ed->mini_mode)) {
        bred_bible_minibuffer_prompt(ed, out, cap, out_show_cursor);
        return;
    }
    switch (ed->mini_mode) {
    case BRED_MINI_ISEARCH_FWD:
    case BRED_MINI_ISEARCH_BWD: {
        bool        fwd     = (ed->mini_mode == BRED_MINI_ISEARCH_FWD);
        const char* dir_lbl = fwd ? (ed->isearch_regex ? "I-search regexp" : "I-search")
                                  : (ed->isearch_regex ? "I-search regexp backward" : "I-search backward");
        const char* pfx     = "";
        if (ed->mini_input[0]) {
            if (ed->isearch_error)
                pfx = "Invalid regexp ";
            else if (!ed->isearch_found)
                pfx = "Failing ";
            else if (ed->isearch_wrapped)
                pfx = "Wrapped ";
        }
        if (ed->mini_input[0]) {
            snprintf(out, cap, "%s%s [%zu/%zu]: ", pfx, dir_lbl, ed->isearch_match_idx, ed->isearch_match_total);
        } else {
            snprintf(out, cap, "%s: ", dir_lbl);
        }
        break;
    }
    case BRED_MINI_QREPL_TO:
        snprintf(out, cap, "Query replace%s %.40s with: ", ed->qrepl_regex ? " regexp" : "", ed->qrepl_from);
        break;
    case BRED_MINI_QREPL_ACT:
        if (out_show_cursor)
            *out_show_cursor = false;
        snprintf(out,
                 cap,
                 "Replace \"%.32s\" -> \"%.32s\"? (y/n/!/q) [%zu/%zu] ",
                 ed->qrepl_from,
                 ed->qrepl_to,
                 ed->isearch_match_idx,
                 ed->isearch_match_total);
        break;
    case BRED_MINI_CONFIRM_DIRED_DELETE:
        if (out_show_cursor)
            *out_show_cursor = false;
        snprintf(out, cap, "Delete %.96s? (y/n) ", ed->dired_delete_path);
        break;
    case BRED_MINI_COMPILE:
        if (ed->compile_pending_dir[0])
            snprintf(out, cap, "Compile (in %.48s): ", ed->compile_pending_dir);
        else
            snprintf(out, cap, "Compile command: ");
        break;
    case BRED_MINI_MAKE_TARGET:
        if (ed->make_picker_set_compile) {
            snprintf(out, cap, "Make set-compile [%s] (C-t filter): ", bred_make_filter_label(ed->make_picker_filter));
        } else {
            snprintf(out,
                     cap,
                     "Make target [%s] (C-t filter, M-RET compile): ",
                     bred_make_filter_label(ed->make_picker_filter));
        }
        break;
    case BRED_MINI_CONFIRM_COMPILE_SAVE:
        if (out_show_cursor)
            *out_show_cursor = false;
        snprintf(out, cap, "Save modified buffers before compiling? (y/n) ");
        break;
    case BRED_MINI_REG_POINT:
        if (out_show_cursor)
            *out_show_cursor = false;
        snprintf(out, cap, "Point to register: ");
        break;
    case BRED_MINI_REG_JUMP:
        if (out_show_cursor)
            *out_show_cursor = false;
        snprintf(out, cap, "Jump to register: ");
        break;
    case BRED_MINI_REG_COPY:
        if (out_show_cursor)
            *out_show_cursor = false;
        snprintf(out, cap, "Copy to register: ");
        break;
    case BRED_MINI_REG_INSERT:
        if (out_show_cursor)
            *out_show_cursor = false;
        snprintf(out, cap, "Insert register: ");
        break;
    default:
        snprintf(out, cap, "%.127s", bred_mini_prompt(ed));
        break;
    }
}

static int bred_digit_count(size_t n) {
    int d = 0;
    if (n == 0)
        return 1;
    while (n > 0) {
        d++;
        n /= 10u;
    }
    return d;
}

static float bred_measure_n(const BredEditor* ed, const char* s, size_t n, float char_w) {
    if (n == 0 || !s)
        return 0.0f;
    if (!ed || ed->font_id == 0 || !ed->engine)
        return (float)n * char_w;
    char  stack[512];
    char* tmp = n < sizeof(stack) ? stack : malloc(n + 1u);
    if (!tmp)
        return (float)n * char_w;
    memcpy(tmp, s, n);
    tmp[n]   = '\0';
    float wx = km_font_measure_text(&ed->engine->fonts, ed->font_id, tmp).x;
    if (tmp != stack)
        free(tmp);
    return wx;
}

BredGutterMetrics bred_editor_gutter_metrics(const BredEditor* ed, const BredBuffer* buf) {
    BredGutterMetrics m = {0};
    m.scale             = (ed && ed->font_scale > 0.5f) ? ed->font_scale : 2.0f;
    const KmFont* ttf =
        (ed && ed->font_id != 0 && ed->engine) ? km_font_get(&ed->engine->fonts, ed->font_id) : nullptr;
    m.char_w = ttf ? bred_measure_n(ed, " ", 1u, 10.0f) : (6.0f * m.scale);
    if (m.char_w < 4.0f)
        m.char_w = 8.0f;
    m.line_h     = ttf ? (ttf->line_height > 4.0f ? ttf->line_height + 2.0f : 18.0f) : (9.0f * m.scale);
    m.glyph_h    = ttf ? (ttf->pixel_height > 4.0f ? ttf->pixel_height : 14.0f) : (7.0f * m.scale);
    m.modeline_h = m.line_h > 20.0f ? m.line_h + 4.0f : 22.0f;

    int digits = bred_digit_count(buf ? buf->line_count : 1u);
    if (digits < 3)
        digits = 3;
    if (digits > 20)
        digits = 20;
    m.digits = digits;

    /* Reserve 1px for the left pane border, then symmetric breathing room around the breakpoint circle. */
    const float border_w = 1.0f;
    float       bp_r     = m.glyph_h * 0.25f;
    if (bp_r < 2.5f)
        bp_r = 2.5f;
    float bp_pad = bp_r;
    if (bp_pad < 4.0f)
        bp_pad = 4.0f;

    float right_w = 1.5f * m.char_w;
    if (right_w < 14.0f)
        right_w = 14.0f;

    m.bp_r       = bp_r;
    m.bp_pad     = bp_pad;
    m.bp_cx_off  = border_w + bp_pad + bp_r;
    m.bp_col_w   = border_w + bp_pad + 2.0f * bp_r + bp_pad;
    m.lnum_x_off = m.bp_col_w;
    m.diag_x_off = m.lnum_x_off + ((float)digits + 0.25f) * m.char_w;
    m.gutter_w   = m.lnum_x_off + (float)digits * m.char_w + right_w;
    return m;
}

static void bred_draw_str_n(
    const BredEditor* ed, KmDrawList* dl, const char* s, size_t len, float x, float y, float scale, KmColor col) {
    if (!s || len == 0)
        return;
    if (ed && ed->font_id != 0)
        km_draw_text_font_n(dl, ed->font_id, s, len, x, y, col);
    else
        km_draw_text_n(dl, s, len, x, y, scale, col);
}

static void
bred_draw_str(const BredEditor* ed, KmDrawList* dl, const char* s, float x, float y, float scale, KmColor col) {
    if (!s)
        return;
    bred_draw_str_n(ed, dl, s, strlen(s), x, y, scale, col);
}

/* Where a column of a line is drawn when `col_start` is at `text_x`. Hidden text has no width. */
static float bred_col_x(const BredEditor* ed,
                        const BredBuffer* buf,
                        size_t            line_idx,
                        size_t            col_start,
                        size_t            target_col,
                        float             text_x,
                        float             char_w) {
    const BredLine* line = &buf->lines[line_idx];
    const size_t    stop = target_col < line->len ? target_col : line->len;
    size_t          col  = col_start;
    float           x    = text_x;
    while (col < stop) {
        bool         hidden = false;
        const size_t run    = bred_buffer_visible_run(buf, line_idx, col, &hidden);
        const size_t end    = run < stop ? run : stop;
        x += hidden ? 0.0f : bred_measure_n(ed, line->text + col, end - col, char_w);
        col = end;
    }
    return target_col > col ? x + (float)(target_col - col) * char_w : x;
}

float bred_pane_top_inset(const BredEditor* ed, const BredPane* pane, const BredBuffer* buf) {
    const float bar = bred_bagit_top_bar_height(ed, buf);
    if (!buf || !buf->header_line || buf->kind == BRED_BUF_BAGIT || buf->kind == BRED_BUF_BIBLE)
        return bar;
    const BredGutterMetrics gm = bred_editor_gutter_metrics(ed, buf);
    return pane->rect.h > bar + 2.0f * gm.modeline_h + gm.line_h ? bar + gm.modeline_h : bar;
}

KmRect bred_pane_point_rect(const BredEditor* ed, const BredPane* pane) {
    const BredBuffer*       buf  = &ed->buffers[pane->buffer_idx < ed->buffer_count ? pane->buffer_idx : 0];
    const BredGutterMetrics gm   = bred_editor_gutter_metrics(ed, buf);
    const size_t            line = pane->cursor_line < buf->line_count ? pane->cursor_line : 0u;
    const float             tx   = pane->rect.x + gm.gutter_w + 8.0f;
    const float             ty   = pane->rect.y + bred_pane_top_inset(ed, pane, buf) + 4.0f;
    size_t                  row  = 0;
    size_t                  left = pane->scroll_col;
    if (ed->soft_wrap && pane->visible_cols > 0) {
        for (size_t i = pane->scroll_line; i < line; ++i) {
            if (bred_buffer_line_hidden(buf, i))
                continue;
            const size_t len = buf->lines[i].len;
            row += len == 0 ? 1u : (len + pane->visible_cols - 1u) / pane->visible_cols;
        }
        row += pane->cursor_col / pane->visible_cols;
        left = pane->cursor_col - pane->cursor_col % pane->visible_cols;
    } else {
        for (size_t i = pane->scroll_line; i < line; ++i)
            row += !bred_buffer_line_hidden(buf, i);
    }
    const float x = bred_col_x(ed, buf, line, left, pane->cursor_col, tx, gm.char_w);
    return (KmRect){x, ty + (float)row * gm.line_h, gm.char_w, gm.line_h};
}

static void bred_draw_buttons(const BredEditor* ed,
                              KmDrawList*       dl,
                              const BredTheme*  th,
                              const BredBuffer* buf,
                              size_t            line_idx,
                              size_t            col_start,
                              size_t            col_end,
                              float             text_x,
                              float             ly,
                              float             char_w,
                              float             glyph_h) {
    for (size_t i = 0; i < buf->button_count; ++i) {
        const BredButton* b = &buf->buttons[i];
        const size_t      s = b->start > col_start ? b->start : col_start;
        const size_t      e = b->end < col_end ? b->end : col_end;
        if (b->line != line_idx || s >= e)
            continue;
        const float x0 = bred_col_x(ed, buf, line_idx, col_start, s, text_x, char_w);
        const float x1 = bred_col_x(ed, buf, line_idx, col_start, e, text_x, char_w);
        km_draw_rect(dl, (KmRect){x0, ly + glyph_h + 1.0f, x1 - x0, 1.0f}, th->accent);
    }
}

/* The style of the text at `col`: overlays, latest first, then its face property, then the highlighting. Returns where
 * it may change next. `near` holds the ranges that touch the line, properties before overlays. */
static size_t bred_text_style(const BredEditor*      ed,
                              const BredProp* const* near,
                              size_t                 near_count,
                              size_t                 line_idx,
                              size_t                 col,
                              size_t                 end,
                              unsigned               face,
                              BredFaceAttrs*         attrs,
                              bool*                  hidden) {
    *attrs  = (BredFaceAttrs){0};
    *hidden = false;
    for (size_t i = near_count; i > 0; --i) {
        const BredProp* p  = near[i - 1u];
        const size_t    c0 = p->l0 < line_idx ? 0u : p->c0;
        const size_t    c1 = p->l1 > line_idx ? SIZE_MAX : p->c1;
        if (col >= c1)
            continue;
        const size_t change = col < c0 ? c0 : c1;
        end                 = change < end ? change : end;
        if (col >= c0 && p->kind == BRED_PROP_INVISIBLE)
            *hidden = true;
        else if (col >= c0)
            bred_face_apply(&ed->faces, p->face, ed->dark_theme, attrs);
    }
    bred_face_apply(&ed->faces, face, ed->dark_theme, attrs);
    return end;
}

enum {
    BRED_ITALIC_BANDS = 4,
};

/* No font has bold or slanted glyphs here: bold is drawn twice, and italic in bands that lean to the right. */
static void bred_draw_styled(const BredEditor*    ed,
                             KmDrawList*          dl,
                             const char*          text,
                             size_t               len,
                             const BredFaceAttrs* attrs,
                             KmRect               r,
                             float                scale,
                             KmColor              fg) {
    for (float bold = 0.0f; bold <= (attrs->bold > 0 ? 1.0f : 0.0f); bold += 1.0f) {
        if (attrs->italic <= 0) {
            bred_draw_str_n(ed, dl, text, len, r.x + bold, r.y, scale, fg);
            continue;
        }
        const float band = r.h / (float)BRED_ITALIC_BANDS;
        for (int i = 0; i < BRED_ITALIC_BANDS; ++i) {
            const float  lean  = (float)(BRED_ITALIC_BANDS - 1 - i);
            const float  above = i == 0 ? 4.0f : 0.0f; /* accents and descenders reach out of the cell */
            const float  below = i == BRED_ITALIC_BANDS - 1 ? 6.0f : 0.0f;
            const KmRect clip  = {r.x, r.y + (float)i * band - above, r.w + 5.0f, band + above + below};
            km_draw_push_clip(dl, clip);
            bred_draw_str_n(ed, dl, text, len, r.x + lean + bold, r.y, scale, fg);
            km_draw_pop_clip(dl);
        }
    }
    if (attrs->underline > 0)
        km_draw_rect(dl, (KmRect){r.x, r.y + r.h, r.w, 1.0f}, fg);
}

/* Draws the text of a line, or only what is behind it, so that the region and search matches can go in between. */
static void bred_draw_runs(const BredEditor*   ed,
                           KmDrawList*         dl,
                           const BredTheme*    th,
                           const BredBuffer*   buf,
                           size_t              line_idx,
                           const BredSpanList* spans,
                           size_t              col_start,
                           size_t              col_end,
                           float               text_x,
                           float               ly,
                           float               scale,
                           float               char_w,
                           float               glyph_h,
                           bool                behind) {
    const BredPropList* const lists[] = {&buf->props, &buf->overlays};
    const BredProp*           few[32];
    const BredProp**          near  = few;
    size_t                    count = 0;
    size_t                    cap   = sizeof(few) / sizeof(few[0]);
    for (size_t l = 0; l < 2u; ++l) {
        for (size_t i = 0; i < lists[l]->count; ++i) {
            const BredProp* p = &lists[l]->items[i];
            if ((p->kind != BRED_PROP_FACE && p->kind != BRED_PROP_INVISIBLE) || p->l0 > line_idx || p->l1 < line_idx)
                continue;
            if (count == cap) {
                const BredProp** grown = realloc(near == few ? nullptr : near, 2u * cap * sizeof(*grown));
                if (!grown)
                    break;
                if (near == few)
                    memcpy(grown, few, sizeof(few));
                near = grown;
                cap *= 2u;
            }
            near[count++] = p;
        }
    }
    const char* text = buf->lines[line_idx].text;
    for (size_t s = 0; s < spans->count && spans->items[s].start < col_end; ++s) {
        const BredTokenSpan sp   = spans->items[s];
        const size_t        stop = sp.start + sp.len < col_end ? sp.start + sp.len : col_end;
        size_t              col  = sp.start > col_start ? sp.start : col_start;
        while (col < stop) {
            BredFaceAttrs attrs  = {0};
            bool          hidden = false;
            const size_t  end    = bred_text_style(ed, near, count, line_idx, col, stop, sp.kind, &attrs, &hidden);
            if (!hidden && (!behind || attrs.bg.kind != BRED_COLOR_UNSET)) {
                const float  x = bred_col_x(ed, buf, line_idx, col_start, col, text_x, char_w);
                const float  w = bred_measure_n(ed, text + col, end - col, char_w);
                const KmRect r = {x, ly, w, glyph_h};
                if (behind)
                    km_draw_rect(
                        dl, (KmRect){x, ly - 1.0f, w, glyph_h + 2.0f}, bred_face_color(&attrs.bg, th, th->bg));
                else
                    bred_draw_styled(
                        ed, dl, text + col, end - col, &attrs, r, scale, bred_face_color(&attrs.fg, th, th->fg));
            }
            col = end;
        }
    }
    if (near != few)
        free(near);
}

static void bred_draw_line_slice(const BredEditor*   ed,
                                 KmDrawList*         dl,
                                 const BredTheme*    th,
                                 const BredBuffer*   buf,
                                 const BredSpanList* spans,
                                 size_t              col_start,
                                 size_t              col_end,
                                 float               text_x,
                                 float               ly,
                                 float               scale,
                                 float               char_w,
                                 float               glyph_h,
                                 bool                has_region,
                                 size_t              rl0,
                                 size_t              rc0,
                                 size_t              rl1,
                                 size_t              rc1,
                                 bool                has_paren,
                                 bool                p_mismatch,
                                 size_t              line_idx,
                                 size_t              p_src_line,
                                 size_t              p_src_col,
                                 size_t              p_dst_line,
                                 size_t              p_dst_col,
                                 bool                draw_cursor,
                                 bool                active,
                                 size_t              cursor_col,
                                 bool                has_dbg_span,
                                 size_t              dbg_col0,
                                 size_t              dbg_col1,
                                 bool                dbg_span_top,
                                 const SummaRegex*   search_re) {
    const BredLine* line = &buf->lines[line_idx];
    bred_draw_runs(ed, dl, th, buf, line_idx, spans, col_start, col_end, text_x, ly, scale, char_w, glyph_h, true);
    if (has_dbg_span && dbg_col1 > dbg_col0) {
        size_t ds = dbg_col0 < col_start ? col_start : dbg_col0;
        size_t de = dbg_col1 > col_end ? col_end : dbg_col1;
        if (de > ds) {
            float   x0  = bred_col_x(ed, buf, line_idx, col_start, ds, text_x, char_w);
            float   x1  = bred_col_x(ed, buf, line_idx, col_start, de, text_x, char_w);
            KmColor sbg = dbg_span_top ? km_color_lerp(th->dbg_pc_bg, th->dbg_pc_fg, 0.35f) : th->dbg_frame_bg;
            km_draw_rect(dl, (KmRect){x0, ly - 1.0f, x1 - x0, glyph_h + 2.0f}, sbg);
            km_draw_rect(dl, (KmRect){x0, ly + glyph_h, x1 - x0, 1.5f}, dbg_span_top ? th->dbg_pc_fg : th->accent);
        }
    }
    if (has_region && line_idx >= rl0 && line_idx <= rl1) {
        size_t sel_s = (line_idx == rl0) ? rc0 : 0u;
        size_t sel_e = (line_idx == rl1) ? rc1 : (line->len + 1u);
        if (sel_s < col_start)
            sel_s = col_start;
        if (sel_e > col_end)
            sel_e = col_end;
        if (sel_e > sel_s) {
            float x0 = bred_col_x(ed, buf, line_idx, col_start, sel_s, text_x, char_w);
            float x1 = bred_col_x(ed, buf, line_idx, col_start, sel_e, text_x, char_w);
            km_draw_rect(dl, (KmRect){x0, ly - 1.0f, x1 - x0, glyph_h + 2.0f}, th->region_bg);
        }
    }
    if (active && (ed->mini_mode == BRED_MINI_ISEARCH_FWD || ed->mini_mode == BRED_MINI_ISEARCH_BWD ||
                   ed->mini_mode == BRED_MINI_QREPL_ACT)) {
        const char* sq     = (ed->mini_mode == BRED_MINI_QREPL_ACT) ? ed->qrepl_from : ed->mini_input;
        bool        use_rx = (ed->mini_mode == BRED_MINI_QREPL_ACT) ? ed->qrepl_regex : ed->isearch_regex;
        if (use_rx && search_re) {
            size_t          pos = 0;
            SummaRegexMatch rm  = {0};
            while (pos <= line->len && summa_regex_find_at(search_re, line->text, line->len, pos, nullptr, 0, &rm) &&
                   rm.matched) {
                size_t mlen = rm.end - rm.start;
                if (mlen > 0) {
                    size_t ms = rm.start < col_start ? col_start : rm.start;
                    size_t me = rm.end > col_end ? col_end : rm.end;
                    if (me > ms) {
                        bool    is_cur = (ed->isearch_found && line_idx == ed->isearch_match_line &&
                                          rm.start == ed->isearch_match_col);
                        KmColor mbg    = is_cur ? th->search_cur_bg : th->search_match_bg;
                        float   x0     = bred_col_x(ed, buf, line_idx, col_start, ms, text_x, char_w);
                        float   x1     = bred_col_x(ed, buf, line_idx, col_start, me, text_x, char_w);
                        km_draw_rect(dl, (KmRect){x0, ly - 1.0f, x1 - x0, glyph_h + 2.0f}, mbg);
                    }
                    pos = rm.end;
                } else {
                    pos = rm.start + 1u;
                }
            }
        } else if (!use_rx) {
            size_t qlen = strlen(sq);
            if (qlen > 0) {
                size_t pos = 0;
                size_t mc  = 0;
                while (bred_search_find_on_line(line->text, line->len, sq, pos, &mc)) {
                    size_t ms = mc;
                    size_t me = mc + qlen;
                    if (ms < col_start)
                        ms = col_start;
                    if (me > col_end)
                        me = col_end;
                    if (me > ms) {
                        bool is_cur =
                            (ed->isearch_found && line_idx == ed->isearch_match_line && mc == ed->isearch_match_col);
                        KmColor mbg = is_cur ? th->search_cur_bg : th->search_match_bg;
                        float   x0  = bred_col_x(ed, buf, line_idx, col_start, ms, text_x, char_w);
                        float   x1  = bred_col_x(ed, buf, line_idx, col_start, me, text_x, char_w);
                        km_draw_rect(dl, (KmRect){x0, ly - 1.0f, x1 - x0, glyph_h + 2.0f}, mbg);
                    }
                    pos = mc + qlen;
                }
            }
        }
    }
    if (has_paren) {
        KmColor pbg = p_mismatch ? th->paren_mismatch_bg : th->paren_match_bg;
        if (line_idx == p_src_line && p_src_col >= col_start && p_src_col < col_end) {
            float x0 = bred_col_x(ed, buf, line_idx, col_start, p_src_col, text_x, char_w);
            float x1 = bred_col_x(ed, buf, line_idx, col_start, p_src_col + 1u, text_x, char_w);
            km_draw_rect(dl, (KmRect){x0, ly - 1.0f, x1 - x0, glyph_h + 2.0f}, pbg);
        }
        if (!p_mismatch && line_idx == p_dst_line && p_dst_col >= col_start && p_dst_col < col_end) {
            float x0 = bred_col_x(ed, buf, line_idx, col_start, p_dst_col, text_x, char_w);
            float x1 = bred_col_x(ed, buf, line_idx, col_start, p_dst_col + 1u, text_x, char_w);
            km_draw_rect(dl, (KmRect){x0, ly - 1.0f, x1 - x0, glyph_h + 2.0f}, pbg);
        }
    }

    bred_draw_runs(ed, dl, th, buf, line_idx, spans, col_start, col_end, text_x, ly, scale, char_w, glyph_h, false);

    if (draw_cursor) {
        float cx = bred_col_x(ed, buf, line_idx, col_start, cursor_col, text_x, char_w);
        float cw = (ed->font_id != 0 && cursor_col < line->len)
                       ? bred_measure_n(ed, line->text + cursor_col, 1u, char_w)
                       : char_w;
        if (cw < 4.0f)
            cw = char_w;
        KmRect cursor_r = {cx, ly - 1.0f, cw, glyph_h + 2.0f};
        if (active && !ed->pane_unfocused) {
            km_draw_rect(dl, cursor_r, th->cursor_bg);
            if (cursor_col < line->len && !bred_buffer_property_at(buf, line_idx, cursor_col, "invisible")) {
                bred_draw_str_n(ed, dl, line->text + cursor_col, 1u, cx, ly, scale, th->cursor_fg);
            }
        } else {
            km_draw_rect_lines(dl, cursor_r, 1.5f, th->cursor_bg);
        }
    }
}

static void bred_draw_gutter_decorations(const BredEditor*        ed,
                                         KmDrawList*              dl,
                                         const BredTheme*         th,
                                         const BredGutterMetrics* gm,
                                         float                    text_area_x,
                                         float                    ly,
                                         size_t                   line_idx,
                                         const BredDbgBreakpoint* dbg_bp,
                                         bool                     is_pc_top,
                                         bool                     is_pc_caller,
                                         bool                     has_diag,
                                         const char*              diag_mark,
                                         KmColor                  diag_fg) {
    char lnum[32];
    snprintf(lnum, sizeof(lnum), "%*zu", gm->digits, line_idx + 1u);
    bred_draw_str(ed, dl, lnum, text_area_x + gm->lnum_x_off, ly, gm->scale, has_diag ? diag_fg : th->gutter_fg);
    if (dbg_bp) {
        float   bx = text_area_x + gm->bp_cx_off;
        float   by = ly + gm->glyph_h * 0.5f;
        float   br = gm->bp_r;
        KmColor bc = !dbg_bp->enabled
                         ? th->dbg_bp_disabled_fg
                         : (dbg_bp->condition[0] ? th->dbg_bp_cond_fg
                                                 : (dbg_bp->verified ? th->dbg_bp_fg : th->dbg_bp_disabled_fg));
        if (dbg_bp->enabled)
            km_draw_circle(dl, bx, by, br, bc);
        else
            km_draw_circle_lines(dl, bx, by, br, 1.5f, bc);
    }
    if (is_pc_top || is_pc_caller) {
        float   ax = text_area_x + gm->gutter_w - 8.0f;
        float   ay = ly + gm->glyph_h * 0.5f;
        KmColor ac = is_pc_top ? th->dbg_pc_fg : th->accent;
        km_draw_triangle(dl, ax - 4.0f, ay - 4.0f, ax + 3.0f, ay, ax - 4.0f, ay + 4.0f, ac);
    }
    if (has_diag) {
        bred_draw_str(ed, dl, diag_mark, text_area_x + gm->diag_x_off, ly, gm->scale, diag_fg);
    }
}

static void bred_render_pane(
    BredEditor* ed, KmDrawList* dl, const BredTheme* th, size_t pane_idx, KmRect rect, BredSpanList* spans) {
    BredPane*         pane    = &ed->panes[pane_idx];
    size_t            buf_idx = pane->buffer_idx < ed->buffer_count ? pane->buffer_idx : 0;
    const BredBuffer* buf     = &ed->buffers[buf_idx];
    bool              active  = (pane_idx == ed->active_pane);
    bred_pane_clamp_cursor(buf, pane);

    if (buf->kind == BRED_BUF_BAGIT) {
        bred_bagit_render_pane(ed, dl, th, pane_idx, rect);
        return;
    }
    if (buf->kind == BRED_BUF_BIBLE) {
        bred_bible_render_pane(ed, dl, th, pane_idx, rect);
        return;
    }

    const BredGutterMetrics gm         = bred_editor_gutter_metrics(ed, buf);
    const float             scale      = gm.scale;
    const float             char_w     = gm.char_w;
    const float             line_h     = gm.line_h;
    const float             glyph_h    = gm.glyph_h;
    const float             modeline_h = gm.modeline_h;
    const float             sb_w       = 6.0f;
    const float             gutter_w   = gm.gutter_w;
    pane->gutter_w                     = gutter_w;

    KmRect text_area = {rect.x, rect.y, rect.w, rect.h - modeline_h};
    if (text_area.h < line_h)
        text_area.h = line_h;

    if (buf->kind == BRED_BUF_BAGIT_COMMIT) {
        float top_h = bred_bagit_top_bar_height(ed, buf);
        if (top_h > 0.0f && text_area.h > top_h + line_h) {
            bred_bagit_render_commit_bar(ed, dl, th, pane, (KmRect){text_area.x, text_area.y, text_area.w, top_h});
            text_area.y += top_h;
            text_area.h -= top_h;
        }
    }
    if (buf->header_line && bred_pane_top_inset(ed, pane, buf) > bred_bagit_top_bar_height(ed, buf)) {
        const KmRect hl = {text_area.x, text_area.y, text_area.w, modeline_h};
        km_draw_push_clip(dl, hl);
        km_draw_rect(dl, hl, th->modeline_inactive_bg);
        bred_draw_str(ed, dl, buf->header_line, hl.x + 8.0f, hl.y + 4.0f, 2.0f, th->modeline_fg);
        km_draw_pop_clip(dl);
        text_area.y += modeline_h;
        text_area.h -= modeline_h;
    }

    size_t visible_lines = (size_t)(text_area.h / line_h);
    if (visible_lines < 1)
        visible_lines = 1;
    pane->visible_lines = visible_lines;

    float  text_x       = text_area.x + gutter_w + 8.0f;
    float  text_w       = text_area.w - gutter_w - 8.0f - sb_w - 4.0f;
    size_t visible_cols = text_w >= char_w ? (size_t)(text_w / char_w) : 1u;
    pane->visible_cols  = visible_cols;

    if (active && pane->ensure_cursor_visible) {
        if (pane->cursor_line < pane->scroll_line)
            pane->scroll_line = pane->cursor_line;
        const size_t top = bred_buffer_visible_line(buf, pane->cursor_line, 1 - (long)visible_lines);
        if (pane->scroll_line < top)
            pane->scroll_line = top;

        if (ed->soft_wrap) {
            pane->scroll_col = 0;
        } else {
            if (pane->cursor_col < pane->scroll_col)
                pane->scroll_col = pane->cursor_col;
            if (pane->cursor_col >= bred_buffer_visible_col(buf, pane->cursor_line, pane->scroll_col, visible_cols))
                pane->scroll_col = pane->cursor_col - visible_cols + 1u;
        }
        pane->ensure_cursor_visible = false;
    } else if (ed->soft_wrap) {
        pane->scroll_col = 0;
    }

    size_t rl0 = 0, rc0 = 0, rl1 = 0, rc1 = 0;
    bool   has_region = bred_pane_ordered_region(pane, &rl0, &rc0, &rl1, &rc1);

    size_t p_src_line = 0, p_src_col = 0, p_dst_line = 0, p_dst_col = 0;
    bool   p_mismatch = false;
    bool   has_paren =
        active && ed->show_paren_mode &&
        bred_syntax_find_matching_paren(
            buf, pane->cursor_line, pane->cursor_col, &p_src_line, &p_src_col, &p_dst_line, &p_dst_col, &p_mismatch);

    if (buf->kind == BRED_BUF_TERM && buf->term != nullptr) {
        km_draw_push_clip(dl, text_area);
        terminal_kernel_pump_and_render(buf->term,
                                        dl,
                                        ed->engine ? &ed->engine->fonts : nullptr,
                                        ed->font_id,
                                        text_area,
                                        nullptr,
                                        active && !ed->pane_unfocused,
                                        1.0f / 60.0f);
        km_draw_pop_clip(dl);
        goto draw_modeline;
    }

    km_draw_rect(dl, text_area, active ? th->bg : th->bg_inactive);
    km_draw_rect(dl, (KmRect){text_area.x, text_area.y, gutter_w, text_area.h}, th->gutter_bg);

    if (buf->line_count > 0) {
        size_t prep_end = pane->scroll_line + visible_lines;
        if (prep_end >= buf->line_count)
            prep_end = buf->line_count - 1u;
        bred_syntax_cache_prepare((BredBuffer*)buf, prep_end);
    }

    SummaRegex* search_re = nullptr;
    if (active && (ed->mini_mode == BRED_MINI_ISEARCH_FWD || ed->mini_mode == BRED_MINI_ISEARCH_BWD ||
                   ed->mini_mode == BRED_MINI_QREPL_ACT)) {
        const char* sq     = (ed->mini_mode == BRED_MINI_QREPL_ACT) ? ed->qrepl_from : ed->mini_input;
        bool        use_rx = (ed->mini_mode == BRED_MINI_QREPL_ACT) ? ed->qrepl_regex : ed->isearch_regex;
        if (use_rx && sq && *sq) {
            uint32_t rflags = 0;
            bool     has_up = false;
            for (const char* p = sq; *p; ++p) {
                if (isupper((unsigned char)*p)) {
                    has_up = true;
                    break;
                }
            }
            if (!has_up)
                rflags |= SUMMA_REGEX_ICASE;
            search_re = summa_regex_compile(sq, rflags, nullptr);
        }
    }

    km_draw_push_clip(dl, text_area);
    size_t vis_row = 0;
    for (size_t line_idx = pane->scroll_line; line_idx < buf->line_count && vis_row < visible_lines; ++line_idx) {
        if (bred_buffer_line_hidden(buf, line_idx))
            continue;
        const BredLine*     line      = &buf->lines[line_idx];
        const BredErrorLoc* diag      = bred_diagnostic_at_line(ed, buf, line_idx);
        KmColor             diag_fg   = th->diag_info_fg;
        KmColor             diag_bg   = th->diag_info_bg;
        const char*         diag_mark = "*";
        if (diag) {
            if (diag->severity == BRED_DIAG_ERROR) {
                diag_fg   = th->diag_error_fg;
                diag_bg   = th->diag_error_bg;
                diag_mark = "E";
            } else if (diag->severity == BRED_DIAG_WARNING) {
                diag_fg   = th->diag_warn_fg;
                diag_bg   = th->diag_warn_bg;
                diag_mark = "W";
            }
        }
        const BredSpanList* line_spans = bred_syntax_cache_get_line((BredBuffer*)buf, line_idx);
        if (!line_spans) {
            spans->count = 0;
            line_spans   = spans;
        }

        if (!ed->soft_wrap) {
            float                    ly           = text_area.y + 4.0f + (float)vis_row * line_h;
            bool                     is_pc_top    = false;
            bool                     is_pc_caller = false;
            const BredDbgBreakpoint* dbg_bp =
                ed->dbg ? bred_dbg_breakpoint_at_line(ed->dbg, buf->path[0] ? buf->path : buf->name, line_idx + 1u)
                        : nullptr;
            if (ed->dbg) {
                (void)bred_dbg_buffer_line_role(ed->dbg, buf, line_idx + 1u, &is_pc_top, &is_pc_caller);
            }
            if (diag) {
                km_draw_rect(
                    dl, (KmRect){text_area.x + gutter_w, ly - 1.0f, text_area.w - gutter_w - sb_w, line_h}, diag_bg);
                km_draw_rect(dl, (KmRect){text_area.x, ly - 1.0f, 3.0f, line_h}, diag_fg);
            }
            if (is_pc_top) {
                km_draw_rect(dl,
                             (KmRect){text_area.x + gutter_w, ly - 1.0f, text_area.w - gutter_w - sb_w, line_h},
                             th->dbg_pc_bg);
            } else if (is_pc_caller) {
                km_draw_rect(dl,
                             (KmRect){text_area.x + gutter_w, ly - 1.0f, text_area.w - gutter_w - sb_w, line_h},
                             th->dbg_frame_bg);
            }
            if (active && line_idx == pane->cursor_line) {
                km_draw_rect(dl,
                             (KmRect){text_area.x + gutter_w, ly - 1.0f, text_area.w - gutter_w - sb_w, line_h},
                             th->current_line_bg);
            }
            bred_draw_gutter_decorations(ed,
                                         dl,
                                         th,
                                         &gm,
                                         text_area.x,
                                         ly,
                                         line_idx,
                                         dbg_bp,
                                         is_pc_top,
                                         is_pc_caller,
                                         diag != nullptr,
                                         diag_mark,
                                         diag_fg);

            size_t dbg_col0     = 0u;
            size_t dbg_col1     = 0u;
            bool   dbg_span_top = false;
            bool   has_dbg_span = ed->dbg && bred_dbg_buffer_active_span(
                                                 ed->dbg, buf, line_idx + 1u, &dbg_col0, &dbg_col1, &dbg_span_top);
            size_t col_start    = pane->scroll_col;
            size_t col_end      = bred_buffer_visible_col(buf, line_idx, col_start, visible_cols) + 1u;
            bool   draw_cursor =
                (line_idx == pane->cursor_line && pane->cursor_col >= col_start && pane->cursor_col < col_end);
            if (buf->kind == BRED_BUF_BAGIT_VIEW) {
                KmColor vfg     = th->fg;
                KmColor vbg     = th->bg;
                bool    has_vbg = false;
                bred_bagit_view_line_color(th, line->text, line->len, &vfg, &has_vbg, &vbg);
                if (has_vbg && !(active && line_idx == pane->cursor_line)) {
                    km_draw_rect(
                        dl, (KmRect){text_area.x + gutter_w, ly - 1.0f, text_area.w - gutter_w - sb_w, line_h}, vbg);
                }
                size_t vs = col_start < line->len ? col_start : line->len;
                size_t ve = col_end < line->len ? col_end : line->len;
                if (ve > vs)
                    bred_draw_str_n(ed, dl, line->text + vs, ve - vs, text_x, ly, scale, vfg);
                if (draw_cursor) {
                    float  cx       = bred_col_x(ed, buf, line_idx, col_start, pane->cursor_col, text_x, char_w);
                    KmRect cursor_r = {cx, ly - 1.0f, char_w, glyph_h + 2.0f};
                    if (active && !ed->pane_unfocused)
                        km_draw_rect(dl, cursor_r, th->cursor_bg);
                    else
                        km_draw_rect_lines(dl, cursor_r, 1.5f, th->cursor_bg);
                }
                vis_row++;
                continue;
            }
            bred_draw_line_slice(ed,
                                 dl,
                                 th,
                                 buf,
                                 line_spans,
                                 col_start,
                                 col_end,
                                 text_x,
                                 ly,
                                 scale,
                                 char_w,
                                 glyph_h,
                                 has_region,
                                 rl0,
                                 rc0,
                                 rl1,
                                 rc1,
                                 has_paren,
                                 p_mismatch,
                                 line_idx,
                                 p_src_line,
                                 p_src_col,
                                 p_dst_line,
                                 p_dst_col,
                                 draw_cursor,
                                 active,
                                 pane->cursor_col,
                                 has_dbg_span,
                                 dbg_col0,
                                 dbg_col1,
                                 dbg_span_top,
                                 search_re);
            bred_draw_buttons(ed, dl, th, buf, line_idx, col_start, col_end, text_x, ly, char_w, glyph_h);
            vis_row++;
        } else {
            /* ponytail: rows are cut by byte count, so hidden text inside a wrapped line leaves its row short. */
            size_t chunks = (line->len == 0) ? 1u : ((line->len + visible_cols - 1u) / visible_cols);
            if (line_idx == pane->cursor_line && pane->cursor_col == line->len && line->len > 0 &&
                (line->len % visible_cols) == 0) {
                chunks++;
            }
            for (size_t ch = 0; ch < chunks && vis_row < visible_lines; ++ch) {
                float                    ly           = text_area.y + 4.0f + (float)vis_row * line_h;
                bool                     is_pc_top    = false;
                bool                     is_pc_caller = false;
                const BredDbgBreakpoint* dbg_bp =
                    (ch == 0 && ed->dbg)
                        ? bred_dbg_breakpoint_at_line(ed->dbg, buf->path[0] ? buf->path : buf->name, line_idx + 1u)
                        : nullptr;
                if (ed->dbg) {
                    (void)bred_dbg_buffer_line_role(ed->dbg, buf, line_idx + 1u, &is_pc_top, &is_pc_caller);
                }
                if (diag) {
                    km_draw_rect(dl,
                                 (KmRect){text_area.x + gutter_w, ly - 1.0f, text_area.w - gutter_w - sb_w, line_h},
                                 diag_bg);
                    km_draw_rect(dl, (KmRect){text_area.x, ly - 1.0f, 3.0f, line_h}, diag_fg);
                }
                if (is_pc_top) {
                    km_draw_rect(dl,
                                 (KmRect){text_area.x + gutter_w, ly - 1.0f, text_area.w - gutter_w - sb_w, line_h},
                                 th->dbg_pc_bg);
                } else if (is_pc_caller) {
                    km_draw_rect(dl,
                                 (KmRect){text_area.x + gutter_w, ly - 1.0f, text_area.w - gutter_w - sb_w, line_h},
                                 th->dbg_frame_bg);
                }
                if (active && line_idx == pane->cursor_line) {
                    km_draw_rect(dl,
                                 (KmRect){text_area.x + gutter_w, ly - 1.0f, text_area.w - gutter_w - sb_w, line_h},
                                 th->current_line_bg);
                }
                if (ch == 0) {
                    bred_draw_gutter_decorations(ed,
                                                 dl,
                                                 th,
                                                 &gm,
                                                 text_area.x,
                                                 ly,
                                                 line_idx,
                                                 dbg_bp,
                                                 is_pc_top,
                                                 is_pc_caller,
                                                 diag != nullptr,
                                                 diag_mark,
                                                 diag_fg);
                }
                size_t dbg_col0     = 0u;
                size_t dbg_col1     = 0u;
                bool   dbg_span_top = false;
                bool   has_dbg_span = ed->dbg && bred_dbg_buffer_active_span(
                                                     ed->dbg, buf, line_idx + 1u, &dbg_col0, &dbg_col1, &dbg_span_top);
                size_t col_start    = ch * visible_cols;
                size_t col_end      = col_start + visible_cols;
                bool   is_last      = (ch + 1u == chunks);
                bool   draw_cursor  = (line_idx == pane->cursor_line && pane->cursor_col >= col_start &&
                                       (pane->cursor_col < col_end || (is_last && pane->cursor_col == col_end)));
                if (buf->kind == BRED_BUF_BAGIT_VIEW) {
                    KmColor vfg     = th->fg;
                    KmColor vbg     = th->bg;
                    bool    has_vbg = false;
                    bred_bagit_view_line_color(th, line->text, line->len, &vfg, &has_vbg, &vbg);
                    if (has_vbg && !(active && line_idx == pane->cursor_line)) {
                        km_draw_rect(
                            dl,
                            (KmRect){text_area.x + gutter_w, ly - 1.0f, text_area.w - gutter_w - sb_w, line_h},
                            vbg);
                    }
                    size_t vs = col_start < line->len ? col_start : line->len;
                    size_t ve = col_end < line->len ? col_end : line->len;
                    if (ve > vs)
                        bred_draw_str_n(ed, dl, line->text + vs, ve - vs, text_x, ly, scale, vfg);
                    if (draw_cursor) {
                        float  cx       = bred_col_x(ed, buf, line_idx, col_start, pane->cursor_col, text_x, char_w);
                        KmRect cursor_r = {cx, ly - 1.0f, char_w, glyph_h + 2.0f};
                        if (active && !ed->pane_unfocused)
                            km_draw_rect(dl, cursor_r, th->cursor_bg);
                        else
                            km_draw_rect_lines(dl, cursor_r, 1.5f, th->cursor_bg);
                    }
                    vis_row++;
                    continue;
                }
                bred_draw_line_slice(ed,
                                     dl,
                                     th,
                                     buf,
                                     line_spans,
                                     col_start,
                                     col_end,
                                     text_x,
                                     ly,
                                     scale,
                                     char_w,
                                     glyph_h,
                                     has_region,
                                     rl0,
                                     rc0,
                                     rl1,
                                     rc1,
                                     has_paren,
                                     p_mismatch,
                                     line_idx,
                                     p_src_line,
                                     p_src_col,
                                     p_dst_line,
                                     p_dst_col,
                                     draw_cursor,
                                     active,
                                     pane->cursor_col,
                                     has_dbg_span,
                                     dbg_col0,
                                     dbg_col1,
                                     dbg_span_top,
                                     search_re);
                bred_draw_buttons(ed, dl, th, buf, line_idx, col_start, col_end, text_x, ly, char_w, glyph_h);
                vis_row++;
            }
        }
    }
    if (search_re)
        summa_regex_free(search_re);
    km_draw_pop_clip(dl);

    if (buf->line_count > visible_lines) {
        KmRect sb_track = {text_area.x + text_area.w - sb_w, text_area.y, sb_w, text_area.h};
        km_draw_rect(dl, sb_track, th->scrollbar_bg);
        float ratio_h = (float)visible_lines / (float)buf->line_count;
        float thumb_h = text_area.h * ratio_h;
        if (thumb_h < 16.0f)
            thumb_h = 16.0f;
        if (thumb_h > text_area.h)
            thumb_h = text_area.h;
        size_t max_scroll = buf->line_count - visible_lines;
        float  frac       = max_scroll > 0 ? (float)pane->scroll_line / (float)max_scroll : 0.0f;
        if (frac > 1.0f)
            frac = 1.0f;
        float thumb_y = text_area.y + (text_area.h - thumb_h) * frac;
        km_draw_rect(dl, (KmRect){sb_track.x + 1.0f, thumb_y, sb_w - 2.0f, thumb_h}, th->scrollbar_fg);
    }

draw_modeline:;
    KmRect ml = {rect.x, rect.y + rect.h - modeline_h, rect.w, modeline_h};
    km_draw_push_clip(dl, ml);
    km_draw_rect(dl, ml, active ? th->modeline_active_bg : th->modeline_inactive_bg);
    const char* mode_name = bred_mode_get(buf->modes, buf->mode)->name;
    char        status[256];
    snprintf(status,
             sizeof(status),
             "-uu-%s- %.64s  L%zu C%zu  (%s)%s",
             buf->read_only ? "%" : (buf->dirty ? "*" : "-"),
             buf->name,
             pane->cursor_line + 1u,
             pane->cursor_col,
             buf->kind == BRED_BUF_TERM
                 ? "Term"
                 : (buf->kind == BRED_BUF_COMPILE
                        ? (bred_project_compile_is_running(ed) ? "Compilation:run" : "Compilation")
                        : (buf->kind == BRED_BUF_BAGIT_COMMIT
                               ? "Bagit-Commit"
                               : (buf->kind == BRED_BUF_BAGIT_VIEW
                                      ? "Bagit-View"
                                      : (buf->kind == BRED_BUF_BIBLE_SEARCH ? "Bible-Search" : mode_name)))),
             ed->kmacro_recording ? " [Def]" : "");
    bred_draw_str(ed, dl, buf->mode_line ? buf->mode_line : status, ml.x + 8.0f, ml.y + 4.0f, 2.0f, th->modeline_fg);
    km_draw_pop_clip(dl);

    km_draw_rect_lines(dl, rect, 1.0f, active ? th->accent : th->border);
}

static const float BRED_TAB_PAD_L        = 8.0f;
static const float BRED_TAB_PAD_R        = 6.0f;
static const float BRED_TAB_CLOSE_W      = 16.0f;
static const float BRED_TAB_CLOSE_GAP    = 4.0f;
static const float BRED_TAB_MIN_W        = 72.0f;
static const float BRED_TAB_MAX_W        = 200.0f;
static const float BRED_TAB_GAP          = 1.0f;
static const float BRED_TAB_SCROLL_BTN_W = 20.0f;

static float bred_tab_text_w(const BredEditor* ed, const char* s, size_t n) {
    if (!s || n == 0u)
        return 0.0f;
    if (ed && ed->font_id != 0u && ed->engine)
        return bred_measure_n(ed, s, n, 10.0f);
    return (float)n * 12.0f;
}

static float bred_tab_width_for_buf(const BredEditor* ed, const BredBuffer* b) {
    size_t nlen = b ? strlen(b->name) : 0u;
    float  w    = bred_tab_text_w(ed, b ? b->name : "", nlen);
    if (b && b->dirty)
        w += bred_tab_text_w(ed, " *", 2u);
    w += BRED_TAB_PAD_L + BRED_TAB_CLOSE_GAP + BRED_TAB_CLOSE_W + BRED_TAB_PAD_R;
    if (w < BRED_TAB_MIN_W)
        w = BRED_TAB_MIN_W;
    if (w > BRED_TAB_MAX_W)
        w = BRED_TAB_MAX_W;
    return w;
}

typedef struct {
    KmRect bar;
    KmRect strip;
    KmRect left_btn;
    KmRect right_btn;
    float  total_w;
    float  max_scroll;
    float  scroll_x;
    bool   has_scroll;
} BredTabBarLayout;

static bool bred_tab_bar_compute_layout(const BredEditor* ed, BredTabBarLayout* out) {
    if (out)
        memset(out, 0, sizeof(*out));
    if (!ed || !ed->show_tab_bar || ed->tab_bar_rect.w <= 0.0f || ed->tab_bar_rect.h <= 0.0f)
        return false;

    KmRect bar     = ed->tab_bar_rect;
    float  total_w = 0.0f;
    for (size_t i = 0u; i < ed->buffer_count; ++i) {
        total_w += bred_tab_width_for_buf(ed, &ed->buffers[i]);
        if (i + 1u < ed->buffer_count)
            total_w += BRED_TAB_GAP;
    }

    bool   has_scroll = (total_w > bar.w) && (bar.w > BRED_TAB_SCROLL_BTN_W * 2.0f + 40.0f);
    KmRect strip      = bar;
    KmRect left_btn   = {0};
    KmRect right_btn  = {0};
    if (has_scroll) {
        left_btn  = (KmRect){bar.x, bar.y, BRED_TAB_SCROLL_BTN_W, bar.h};
        right_btn = (KmRect){bar.x + bar.w - BRED_TAB_SCROLL_BTN_W, bar.y, BRED_TAB_SCROLL_BTN_W, bar.h};
        strip     = (KmRect){bar.x + BRED_TAB_SCROLL_BTN_W, bar.y, bar.w - BRED_TAB_SCROLL_BTN_W * 2.0f, bar.h};
    }

    float max_scroll = total_w > strip.w ? (total_w - strip.w) : 0.0f;
    float scroll_x   = ed->tab_bar_scroll_x;
    if (scroll_x < 0.0f)
        scroll_x = 0.0f;
    if (scroll_x > max_scroll)
        scroll_x = max_scroll;

    if (out) {
        out->bar        = bar;
        out->strip      = strip;
        out->left_btn   = left_btn;
        out->right_btn  = right_btn;
        out->total_w    = total_w;
        out->max_scroll = max_scroll;
        out->scroll_x   = scroll_x;
        out->has_scroll = has_scroll;
    }
    return true;
}

static KmRect bred_clip_rect_h(KmRect r, float min_x, float max_x) {
    float x0 = r.x < min_x ? min_x : r.x;
    float x1 = (r.x + r.w) > max_x ? max_x : (r.x + r.w);
    if (x1 <= x0)
        return (KmRect){0};
    return (KmRect){x0, r.y, x1 - x0, r.h};
}

static void
bred_tab_format_truncated_name(const BredEditor* ed, const char* name, float max_w, char* out, size_t cap) {
    if (!out || cap == 0u)
        return;
    out[0] = '\0';
    if (!name || max_w <= 0.0f)
        return;
    size_t len = strlen(name);
    if (len >= cap)
        len = cap - 1u;
    if (bred_tab_text_w(ed, name, len) <= max_w) {
        memcpy(out, name, len);
        out[len] = '\0';
        return;
    }
    static const char ELLIPSIS[] = "...";
    const size_t      ell_len    = 3u;
    if (cap <= ell_len + 1u) {
        size_t copy = cap - 1u;
        memcpy(out, ELLIPSIS, copy);
        out[copy] = '\0';
        return;
    }
    float ell_w = bred_tab_text_w(ed, ELLIPSIS, ell_len);
    if (ell_w >= max_w) {
        memcpy(out, ELLIPSIS, ell_len);
        out[ell_len] = '\0';
        return;
    }
    size_t fit = 0u;
    while (fit < len && fit + ell_len + 1u < cap) {
        if (bred_tab_text_w(ed, name, fit + 1u) + ell_w > max_w)
            break;
        fit++;
    }
    if (fit > 0u)
        memcpy(out, name, fit);
    memcpy(out + fit, ELLIPSIS, ell_len);
    out[fit + ell_len] = '\0';
}

float bred_tab_bar_height(const BredEditor* ed) {
    if (!ed || !ed->show_tab_bar)
        return 0.0f;
    const KmFont* ttf = (ed->font_id != 0u && ed->engine) ? km_font_get(&ed->engine->fonts, ed->font_id) : nullptr;
    return (ttf && ttf->line_height > 18.0f) ? (ttf->line_height + 8.0f) : 26.0f;
}

bool bred_tab_bar_rect(const BredEditor* ed, KmRect* out_rect) {
    if (!ed || !ed->show_tab_bar || ed->tab_bar_rect.w <= 0.0f || ed->tab_bar_rect.h <= 0.0f)
        return false;
    if (out_rect)
        *out_rect = ed->tab_bar_rect;
    return true;
}

bool bred_tab_bar_scroll_buttons(const BredEditor* ed, KmRect* out_left_btn, KmRect* out_right_btn) {
    BredTabBarLayout lay = {0};
    if (!bred_tab_bar_compute_layout(ed, &lay) || !lay.has_scroll)
        return false;
    if (out_left_btn)
        *out_left_btn = lay.left_btn;
    if (out_right_btn)
        *out_right_btn = lay.right_btn;
    return true;
}

bool bred_tab_bar_item_rect(const BredEditor* ed, size_t buf_idx, BredTabRect* out_tab) {
    if (out_tab)
        memset(out_tab, 0, sizeof(*out_tab));
    if (!ed || buf_idx >= ed->buffer_count)
        return false;
    BredTabBarLayout lay = {0};
    if (!bred_tab_bar_compute_layout(ed, &lay))
        return false;

    float x = lay.strip.x - lay.scroll_x;
    for (size_t i = 0u; i < buf_idx; ++i) {
        x += bred_tab_width_for_buf(ed, &ed->buffers[i]) + BRED_TAB_GAP;
    }
    const BredBuffer* b          = &ed->buffers[buf_idx];
    float             tw         = bred_tab_width_for_buf(ed, b);
    KmRect            full_r     = {x, lay.strip.y, tw, lay.strip.h};
    KmRect            full_close = {
        full_r.x + full_r.w - BRED_TAB_PAD_R - BRED_TAB_CLOSE_W,
        full_r.y + (full_r.h - BRED_TAB_CLOSE_W) * 0.5f,
        BRED_TAB_CLOSE_W,
        BRED_TAB_CLOSE_W,
    };

    float  strip_max_x = lay.strip.x + lay.strip.w;
    KmRect vis_r       = bred_clip_rect_h(full_r, lay.strip.x, strip_max_x);
    KmRect vis_close   = bred_clip_rect_h(full_close, lay.strip.x, strip_max_x);
    size_t active_idx =
        (ed->pane_count > 0u && ed->active_pane < ed->pane_count) ? ed->panes[ed->active_pane].buffer_idx : 0u;

    if (out_tab) {
        out_tab->buf_idx    = buf_idx;
        out_tab->rect       = vis_r;
        out_tab->close_rect = vis_close;
        out_tab->active     = (buf_idx == active_idx);
        out_tab->modified   = b->dirty;
        out_tab->visible    = (vis_r.w > 0.0f && vis_r.h > 0.0f);
    }
    return true;
}

void bred_tab_bar_scroll_by(BredEditor* ed, float delta_x) {
    BredTabBarLayout lay = {0};
    if (!bred_tab_bar_compute_layout(ed, &lay))
        return;
    float next = lay.scroll_x + delta_x;
    if (next < 0.0f)
        next = 0.0f;
    if (next > lay.max_scroll)
        next = lay.max_scroll;
    ed->tab_bar_scroll_x = next;
}

void bred_tab_bar_ensure_active_visible(BredEditor* ed) {
    BredTabBarLayout lay = {0};
    if (!bred_tab_bar_compute_layout(ed, &lay) || ed->buffer_count == 0u)
        return;
    size_t active_idx =
        (ed->pane_count > 0u && ed->active_pane < ed->pane_count) ? ed->panes[ed->active_pane].buffer_idx : 0u;
    if (active_idx >= ed->buffer_count)
        active_idx = 0u;
    float cx0 = 0.0f;
    for (size_t i = 0u; i < active_idx; ++i) {
        cx0 += bred_tab_width_for_buf(ed, &ed->buffers[i]) + BRED_TAB_GAP;
    }
    float cx1  = cx0 + bred_tab_width_for_buf(ed, &ed->buffers[active_idx]);
    float next = lay.scroll_x;
    if (cx0 < next)
        next = cx0;
    else if (cx1 > next + lay.strip.w)
        next = cx1 - lay.strip.w;
    if (next < 0.0f)
        next = 0.0f;
    if (next > lay.max_scroll)
        next = lay.max_scroll;
    ed->tab_bar_scroll_x = next;
}

static void bred_tab_bar_render(BredEditor* ed, KmDrawList* dl, const BredTheme* th) {
    BredTabBarLayout lay = {0};
    if (!bred_tab_bar_compute_layout(ed, &lay))
        return;
    ed->tab_bar_scroll_x = lay.scroll_x;

    const KmFont* ttf    = (ed->font_id != 0u && ed->engine) ? km_font_get(&ed->engine->fonts, ed->font_id) : nullptr;
    const float   text_h = (ttf && ttf->line_height > 4.0f) ? ttf->line_height : 14.0f;
    const float   text_y = lay.bar.y + (lay.bar.h - text_h) * 0.5f;
    const size_t  active_idx =
        (ed->pane_count > 0u && ed->active_pane < ed->pane_count) ? ed->panes[ed->active_pane].buffer_idx : 0u;
    const KmColor inactive_bg = th->modeline_inactive_bg;
    const KmColor inactive_fg = km_color_lerp(th->fg, th->gutter_fg, 0.45f);

    km_draw_push_clip(dl, lay.bar);
    km_draw_rect(dl, lay.bar, th->gutter_bg);
    km_draw_rect(dl, (KmRect){lay.bar.x, lay.bar.y + lay.bar.h - 1.0f, lay.bar.w, 1.0f}, th->border);

    km_draw_push_clip(dl, lay.strip);
    float x           = lay.strip.x - lay.scroll_x;
    float strip_max_x = lay.strip.x + lay.strip.w;
    for (size_t i = 0u; i < ed->buffer_count; ++i) {
        const BredBuffer* b      = &ed->buffers[i];
        float             tw     = bred_tab_width_for_buf(ed, b);
        KmRect            full_r = {x, lay.strip.y, tw, lay.strip.h};
        x += tw + BRED_TAB_GAP;
        if (full_r.x + full_r.w <= lay.strip.x || full_r.x >= strip_max_x)
            continue;

        bool    act = (i == active_idx);
        bool    hov = (ed->tab_bar_hover_idx == i);
        KmColor bg  = act ? th->bg : (hov ? km_color_lerp(inactive_bg, th->bg, 0.55f) : inactive_bg);
        km_draw_rect(dl, full_r, bg);
        if (act) {
            km_draw_rect(dl, (KmRect){full_r.x, full_r.y, full_r.w, 2.0f}, th->accent);
            km_draw_rect(dl, (KmRect){full_r.x, full_r.y + full_r.h - 1.0f, full_r.w, 1.0f}, th->bg);
        }
        km_draw_rect(dl, (KmRect){full_r.x + full_r.w - 1.0f, full_r.y, 1.0f, full_r.h}, th->border);

        KmRect full_close = {
            full_r.x + full_r.w - BRED_TAB_PAD_R - BRED_TAB_CLOSE_W,
            full_r.y + (full_r.h - BRED_TAB_CLOSE_W) * 0.5f,
            BRED_TAB_CLOSE_W,
            BRED_TAB_CLOSE_W,
        };
        float label_x = full_r.x + BRED_TAB_PAD_L;
        float label_w = (full_close.x - BRED_TAB_CLOSE_GAP) - label_x;
        if (label_w > 0.0f) {
            float badge_w = b->dirty ? bred_tab_text_w(ed, " *", 2u) : 0.0f;
            float name_w  = label_w > badge_w ? (label_w - badge_w) : 0.0f;
            char  disp[BRED_NAME_CAP];
            bred_tab_format_truncated_name(ed, b->name, name_w, disp, sizeof(disp));
            km_draw_push_clip(dl, (KmRect){label_x, full_r.y, label_w, full_r.h});
            bred_draw_str(ed, dl, disp, label_x, text_y, 2.0f, act ? th->fg : inactive_fg);
            if (b->dirty) {
                float star_x = label_x + bred_tab_text_w(ed, disp, strlen(disp)) + bred_tab_text_w(ed, " ", 1u);
                bred_draw_str_n(ed, dl, "*", 1u, star_x, text_y, 2.0f, th->cursor_bg);
            }
            km_draw_pop_clip(dl);
        }

        if (hov && ed->tab_bar_hover_close) {
            km_draw_rect(dl, full_close, km_color_lerp(bg, th->border, 0.55f));
        }
        KmColor xcol = (hov && ed->tab_bar_hover_close) ? th->fg : (act ? th->gutter_fg : inactive_fg);
        float   cx   = full_close.x + full_close.w * 0.5f;
        float   cy   = full_close.y + full_close.h * 0.5f;
        float   hr   = 3.5f;
        km_draw_line(dl, cx - hr, cy - hr, cx + hr, cy + hr, 1.4f, xcol);
        km_draw_line(dl, cx + hr, cy - hr, cx - hr, cy + hr, 1.4f, xcol);
    }
    km_draw_pop_clip(dl);

    if (lay.has_scroll) {
        KmColor lcol = (lay.scroll_x > 0.5f) ? th->fg : th->gutter_fg;
        KmColor rcol = (lay.scroll_x + 0.5f < lay.max_scroll) ? th->fg : th->gutter_fg;
        km_draw_rect(dl, lay.left_btn, th->gutter_bg);
        km_draw_rect(
            dl, (KmRect){lay.left_btn.x + lay.left_btn.w - 1.0f, lay.left_btn.y, 1.0f, lay.left_btn.h}, th->border);
        km_draw_rect(
            dl, (KmRect){lay.left_btn.x, lay.left_btn.y + lay.left_btn.h - 1.0f, lay.left_btn.w, 1.0f}, th->border);
        float lx = lay.left_btn.x + lay.left_btn.w * 0.5f;
        float ly = lay.left_btn.y + lay.left_btn.h * 0.5f;
        km_draw_line(dl, lx + 2.5f, ly - 4.5f, lx - 2.5f, ly, 1.6f, lcol);
        km_draw_line(dl, lx - 2.5f, ly, lx + 2.5f, ly + 4.5f, 1.6f, lcol);

        km_draw_rect(dl, lay.right_btn, th->gutter_bg);
        km_draw_rect(dl, (KmRect){lay.right_btn.x, lay.right_btn.y, 1.0f, lay.right_btn.h}, th->border);
        km_draw_rect(dl,
                     (KmRect){lay.right_btn.x, lay.right_btn.y + lay.right_btn.h - 1.0f, lay.right_btn.w, 1.0f},
                     th->border);
        float rx = lay.right_btn.x + lay.right_btn.w * 0.5f;
        float ry = lay.right_btn.y + lay.right_btn.h * 0.5f;
        km_draw_line(dl, rx - 2.5f, ry - 4.5f, rx + 2.5f, ry, 1.6f, rcol);
        km_draw_line(dl, rx + 2.5f, ry, rx - 2.5f, ry + 4.5f, 1.6f, rcol);
    }

    km_draw_pop_clip(dl);
}

void bred_editor_render_to_list(BredEditor* ed, KmEngine* engine, KmDrawList* dl, KmRect bounds) {
    if (!ed || !engine || !dl)
        return;
    ed->has_viewport_bounds = true;
    ed->viewport_bounds     = bounds;
    bred_editor_sync_for_render(ed);
    bred_editor_ensure_layout(ed);
    BredTheme     th     = ed->has_custom_theme ? (ed->dark_theme ? ed->custom_dark : ed->custom_light)
                                                : bred_theme_default(ed->dark_theme);
    float         x0     = bounds.x;
    float         y0     = bounds.y;
    float         w      = bounds.w;
    float         h      = bounds.h;
    const KmFont* ttf    = ed->font_id != 0 ? km_font_get(&engine->fonts, ed->font_id) : nullptr;
    const float   echo_h = (ttf && ttf->line_height > 20.0f) ? ttf->line_height + 6.0f : 24.0f;

    km_draw_rect(dl, bounds, th.bg);

    BredSpanList spans = {0};
    if (ed->pane_count > 0 && ed->split_root) {
        size_t* order = malloc(ed->pane_count * sizeof(size_t));
        if (order) {
            size_t n = bred_split_collect_order(ed->split_root, order, ed->pane_count);
            for (size_t i = 0; i < n; ++i) {
                size_t p_idx = bred_editor_pane_index_by_id(ed, order[i]);
                bred_render_pane(ed, dl, &th, p_idx, ed->panes[p_idx].rect, &spans);
            }
            free(order);
        }
    }
    bred_span_list_free(&spans);

    bred_tab_bar_render(ed, dl, &th);
    bred_dbg_toolbar_render(ed, dl, &th);
    bred_dbg_sidebar_render(ed, dl, &th);

    if ((ed->mini_mode == BRED_MINI_PROJECT_FIND_FILE || ed->mini_mode == BRED_MINI_XREF_SELECT ||
         ed->mini_mode == BRED_MINI_IMENU || ed->mini_mode == BRED_MINI_MAKE_TARGET) &&
        ed->mini_cand_count > 0) {
        size_t max_rows = 6u;
        size_t rows     = ed->mini_cand_count < max_rows ? ed->mini_cand_count : max_rows;
        size_t start    = 0;
        if (ed->mini_cand_index >= rows)
            start = ed->mini_cand_index - rows + 1u;
        if (start + rows > ed->mini_cand_count)
            start = ed->mini_cand_count - rows;

        const float row_h = (ttf && ttf->line_height > 18.0f) ? (ttf->line_height + 4.0f) : 20.0f;
        float       top_y = y0 + h - echo_h - (float)rows * row_h;
        if (top_y < y0)
            top_y = y0;
        KmRect popup_r = {x0, top_y, w, (float)rows * row_h};
        km_draw_rect(dl, popup_r, th.modeline_inactive_bg);
        for (size_t r = 0; r < rows; ++r) {
            size_t idx = start + r;
            float  ry  = top_y + (float)r * row_h;
            bool   sel = (idx == ed->mini_cand_index);
            if (sel) {
                km_draw_rect(dl, (KmRect){x0, ry, w, row_h}, th.search_cur_bg);
            }
            char row_buf[320] = {};
            snprintf(row_buf,
                     sizeof(row_buf),
                     "%s [%zu/%zu] %.240s",
                     sel ? ">" : " ",
                     idx + 1u,
                     ed->mini_cand_count,
                     ed->mini_candidates[idx]);
            bred_draw_str(ed, dl, row_buf, x0 + 8.0f, ry + 3.0f, 2.0f, th.fg);
        }
    } else if (ed->mini_mode != BRED_MINI_NONE && ed->mini_cand_count > 0) {
        const float cand_h = (ttf && ttf->line_height > 18.0f) ? (ttf->line_height + 4.0f) : 22.0f;
        KmRect      cand_r = {x0, y0 + h - echo_h - cand_h, w, cand_h};
        km_draw_rect(dl, cand_r, th.modeline_inactive_bg);
        char   cbar[512];
        size_t pos = 0;
        int    hdr = snprintf(cbar, sizeof(cbar), "[%zu/%zu] ", ed->mini_cand_index + 1u, ed->mini_cand_count);
        if (hdr > 0)
            pos = (size_t)hdr;
        size_t start = ed->mini_cand_index > 2u ? ed->mini_cand_index - 2u : 0;
        for (size_t i = start; i < ed->mini_cand_count && i < start + 6u; ++i) {
            int cw = snprintf(cbar + pos,
                              sizeof(cbar) - pos,
                              "%s%s%s ",
                              (i == ed->mini_cand_index) ? ">" : "",
                              ed->mini_candidates[i],
                              (i == ed->mini_cand_index) ? "<" : "");
            if (cw <= 0 || pos + (size_t)cw >= sizeof(cbar))
                break;
            pos += (size_t)cw;
        }
        bred_draw_str(ed, dl, cbar, x0 + 8.0f, cand_r.y + 4.0f, 2.0f, th.fg);
    }

    if (bred_bagit_popup_active(ed)) {
        bred_bagit_render_popup(ed, dl, &th, bounds, echo_h);
    }
    bred_popup_render(ed, dl, &th);

    KmRect echo_r = {x0, y0 + h - echo_h, w, echo_h};
    km_draw_rect(dl, echo_r, th.gutter_bg);
    if (ed->mini_mode != BRED_MINI_NONE) {
        char prompt[128];
        bool show_cursor = true;
        bred_minibuffer_prompt(ed, prompt, sizeof(prompt), &show_cursor);
        float p_px =
            (ed->font_id != 0) ? bred_measure_n(ed, prompt, strlen(prompt), 12.0f) : (float)strlen(prompt) * 12.0f;
        float glyph_h = (ttf && ttf->pixel_height > 4.0f) ? ttf->pixel_height : 16.0f;
        if (ed->mini_select_all && ed->mini_mode != BRED_MINI_QREPL_ACT && ed->mini_input[0] != '\0') {
            float sel_w = (ed->font_id != 0) ? bred_measure_n(ed, ed->mini_input, strlen(ed->mini_input), 12.0f)
                                             : (float)strlen(ed->mini_input) * 12.0f;
            km_draw_rect(dl, (KmRect){x0 + 8.0f + p_px, echo_r.y + 4.0f, sel_w, glyph_h + 2.0f}, th.region_bg);
        }
        char line[700];
        if (ed->mini_mode == BRED_MINI_QREPL_ACT) {
            snprintf(line, sizeof(line), "%.127s", prompt);
        } else {
            snprintf(line, sizeof(line), "%.127s%.511s", prompt, ed->mini_input);
        }
        bred_draw_str(ed, dl, line, x0 + 8.0f, echo_r.y + 5.0f, 2.0f, th.fg);
        if (show_cursor) {
            float plen_px = p_px + ((ed->font_id != 0) ? bred_measure_n(ed, ed->mini_input, ed->mini_cursor, 12.0f)
                                                       : (float)ed->mini_cursor * 12.0f);
            float cx      = x0 + 8.0f + plen_px;
            km_draw_rect(dl, (KmRect){cx, echo_r.y + 4.0f, 3.0f, glyph_h}, th.cursor_bg);
        }
    } else {
        bred_draw_str(ed, dl, ed->echo, x0 + 8.0f, echo_r.y + 5.0f, 2.0f, th.fg);
    }
}

void bred_editor_render(BredEditor* ed, KmEngine* engine) {
    if (!ed || !engine)
        return;
    BredTheme th = ed->has_custom_theme ? (ed->dark_theme ? ed->custom_dark : ed->custom_light)
                                        : bred_theme_default(ed->dark_theme);
    km_clear(&engine->draw, th.bg);
    bred_editor_render_to_list(
        ed, engine, &engine->draw, (KmRect){0.0f, 0.0f, (float)engine->width, (float)engine->height});
    ed->has_viewport_bounds = false;
}
