#include <bred/bred_dbg.h>
#include <bred/bred_dbg_sourcemap.h>
#include <bred/bred_dbg_ui.h>
#include <bred/bred_editor.h>
#include <bred/bred_syntax.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <summa/regex/regex.h>
#include <terminal/terminal_kernel.h>

static const char* bred_mini_prompt(const BredEditor* ed) {
    switch (ed->mini_mode) {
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
    default:
        return "";
    }
}

static void bred_format_mini_prompt(const BredEditor* ed, char* out, size_t cap, bool* out_show_cursor) {
    if (out_show_cursor)
        *out_show_cursor = true;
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

static float bred_col_x(
    const BredEditor* ed, const BredLine* line, size_t col_start, size_t target_col, float text_x, float char_w) {
    if (target_col <= col_start)
        return text_x;
    size_t span_len = target_col - col_start;
    if (!ed || ed->font_id == 0 || !ed->engine || col_start >= line->len)
        return text_x + (float)span_len * char_w;
    size_t clamped = target_col <= line->len ? (target_col - col_start) : (line->len - col_start);
    float  px      = bred_measure_n(ed, line->text + col_start, clamped, char_w);
    if (target_col > line->len)
        px += (float)(target_col - line->len) * char_w;
    return text_x + px;
}

static void bred_draw_line_slice(const BredEditor*   ed,
                                 KmDrawList*         dl,
                                 const BredTheme*    th,
                                 const BredLine*     line,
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
    if (has_dbg_span && dbg_col1 > dbg_col0) {
        size_t ds = dbg_col0 < col_start ? col_start : dbg_col0;
        size_t de = dbg_col1 > col_end ? col_end : dbg_col1;
        if (de > ds) {
            float   x0  = bred_col_x(ed, line, col_start, ds, text_x, char_w);
            float   x1  = bred_col_x(ed, line, col_start, de, text_x, char_w);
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
            float x0 = bred_col_x(ed, line, col_start, sel_s, text_x, char_w);
            float x1 = bred_col_x(ed, line, col_start, sel_e, text_x, char_w);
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
                        float   x0     = bred_col_x(ed, line, col_start, ms, text_x, char_w);
                        float   x1     = bred_col_x(ed, line, col_start, me, text_x, char_w);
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
                        float   x0  = bred_col_x(ed, line, col_start, ms, text_x, char_w);
                        float   x1  = bred_col_x(ed, line, col_start, me, text_x, char_w);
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
            float x0 = bred_col_x(ed, line, col_start, p_src_col, text_x, char_w);
            float x1 = bred_col_x(ed, line, col_start, p_src_col + 1u, text_x, char_w);
            km_draw_rect(dl, (KmRect){x0, ly - 1.0f, x1 - x0, glyph_h + 2.0f}, pbg);
        }
        if (!p_mismatch && line_idx == p_dst_line && p_dst_col >= col_start && p_dst_col < col_end) {
            float x0 = bred_col_x(ed, line, col_start, p_dst_col, text_x, char_w);
            float x1 = bred_col_x(ed, line, col_start, p_dst_col + 1u, text_x, char_w);
            km_draw_rect(dl, (KmRect){x0, ly - 1.0f, x1 - x0, glyph_h + 2.0f}, pbg);
        }
    }

    for (size_t s = 0; s < spans->count; ++s) {
        BredTokenSpan sp = spans->items[s];
        if (sp.len == 0)
            continue;
        size_t sp_end = sp.start + sp.len;
        if (sp_end <= col_start || sp.start >= col_end)
            continue;
        size_t vs = sp.start > col_start ? sp.start : col_start;
        size_t ve = sp_end < col_end ? sp_end : col_end;
        if (ve > vs) {
            float   sx  = bred_col_x(ed, line, col_start, vs, text_x, char_w);
            KmColor col = bred_theme_tok_color(th, sp.kind);
            bred_draw_str_n(ed, dl, line->text + vs, ve - vs, sx, ly, scale, col);
        }
    }

    if (draw_cursor) {
        float cx = bred_col_x(ed, line, col_start, cursor_col, text_x, char_w);
        float cw = (ed->font_id != 0 && cursor_col < line->len)
                       ? bred_measure_n(ed, line->text + cursor_col, 1u, char_w)
                       : char_w;
        if (cw < 4.0f)
            cw = char_w;
        KmRect cursor_r = {cx, ly - 1.0f, cw, glyph_h + 2.0f};
        if (active && !ed->pane_unfocused) {
            km_draw_rect(dl, cursor_r, th->cursor_bg);
            if (cursor_col < line->len) {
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
        if (pane->cursor_line >= pane->scroll_line + visible_lines)
            pane->scroll_line = pane->cursor_line - visible_lines + 1u;

        if (ed->soft_wrap) {
            pane->scroll_col = 0;
        } else {
            if (pane->cursor_col < pane->scroll_col)
                pane->scroll_col = pane->cursor_col;
            if (pane->cursor_col >= pane->scroll_col + visible_cols)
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
            size_t col_end      = col_start + visible_cols + 1u;
            bool   draw_cursor  = (line_idx == pane->cursor_line && pane->cursor_col >= col_start &&
                                   pane->cursor_col <= col_start + visible_cols);
            bred_draw_line_slice(ed,
                                 dl,
                                 th,
                                 line,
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
            vis_row++;
        } else {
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
                bred_draw_line_slice(ed,
                                     dl,
                                     th,
                                     line,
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
    char status[256];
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
                        : bred_mode_name(buf->mode)),
             ed->kmacro_recording ? " [Def]" : "");
    bred_draw_str(ed, dl, status, ml.x + 8.0f, ml.y + 4.0f, 2.0f, th->modeline_fg);
    km_draw_pop_clip(dl);

    km_draw_rect_lines(dl, rect, 1.0f, active ? th->accent : th->border);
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

    bred_dbg_toolbar_render(ed, dl, &th);
    bred_dbg_sidebar_render(ed, dl, &th);

    if ((ed->mini_mode == BRED_MINI_PROJECT_FIND_FILE || ed->mini_mode == BRED_MINI_XREF_SELECT ||
         ed->mini_mode == BRED_MINI_IMENU) &&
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

    KmRect echo_r = {x0, y0 + h - echo_h, w, echo_h};
    km_draw_rect(dl, echo_r, th.gutter_bg);
    if (ed->mini_mode != BRED_MINI_NONE) {
        char prompt[128];
        bool show_cursor = true;
        bred_format_mini_prompt(ed, prompt, sizeof(prompt), &show_cursor);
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
