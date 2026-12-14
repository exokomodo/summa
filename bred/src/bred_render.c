#include <bred/bred_editor.h>
#include <bred/bred_syntax.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
    default:
        return "";
    }
}

static void bred_render_pane(
    BredEditor* ed, KmDrawList* dl, const BredTheme* th, size_t pane_idx, KmRect rect, BredSpanList* spans) {
    BredPane*         pane    = &ed->panes[pane_idx];
    size_t            buf_idx = pane->buffer_idx < ed->buffer_count ? pane->buffer_idx : 0;
    const BredBuffer* buf     = &ed->buffers[buf_idx];
    bool              active  = (pane_idx == ed->active_pane);
    bred_pane_clamp_cursor(buf, pane);

    const float scale      = 2.0f;
    const float char_w     = 6.0f * scale;
    const float line_h     = 9.0f * scale;
    const float modeline_h = 22.0f;
    const float gutter_w   = 50.0f;
    pane->gutter_w         = gutter_w;
    KmRect text_area       = {rect.x, rect.y, rect.w, rect.h - modeline_h};
    if (text_area.h < line_h)
        text_area.h = line_h;

    size_t visible_lines = (size_t)(text_area.h / line_h);
    if (visible_lines < 1)
        visible_lines = 1;
    pane->visible_lines = visible_lines;
    if (active) {
        if (pane->cursor_line < pane->scroll_line)
            pane->scroll_line = pane->cursor_line;
        if (pane->cursor_line >= pane->scroll_line + visible_lines)
            pane->scroll_line = pane->cursor_line - visible_lines + 1u;
    }

    size_t p_src_line = 0, p_src_col = 0, p_dst_line = 0, p_dst_col = 0;
    bool   p_mismatch = false;
    bool   has_paren =
        active && ed->show_paren_mode &&
        bred_syntax_find_matching_paren(
            buf, pane->cursor_line, pane->cursor_col, &p_src_line, &p_src_col, &p_dst_line, &p_dst_col, &p_mismatch);

    km_draw_rect(dl, text_area, active ? th->bg : th->bg_inactive);
    km_draw_rect(dl, (KmRect){text_area.x, text_area.y, gutter_w, text_area.h}, th->gutter_bg);

    BredLexState lex_st = {0};
    for (size_t i = 0; i < pane->scroll_line && i < buf->line_count; ++i) {
        bred_syntax_tokenize_line(buf->mode, buf->lines[i].text, buf->lines[i].len, &lex_st, nullptr);
    }

    km_draw_push_clip(dl, text_area);
    for (size_t row = 0; row < visible_lines; ++row) {
        size_t line_idx = pane->scroll_line + row;
        if (line_idx >= buf->line_count)
            break;
        float ly = text_area.y + 4.0f + (float)row * line_h;

        char lnum[32];
        snprintf(lnum, sizeof(lnum), "%3zu", line_idx + 1u);
        km_draw_text(dl, lnum, text_area.x + 6.0f, ly, scale, th->gutter_fg);

        const BredLine* line = &buf->lines[line_idx];
        float           tx   = text_area.x + gutter_w + 8.0f;

        if (has_paren) {
            KmColor pbg = p_mismatch ? th->paren_mismatch_bg : th->paren_match_bg;
            if (line_idx == p_src_line) {
                km_draw_rect(
                    dl, (KmRect){tx + (float)p_src_col * char_w, ly - 1.0f, char_w, 7.0f * scale + 2.0f}, pbg);
            }
            if (!p_mismatch && line_idx == p_dst_line) {
                km_draw_rect(
                    dl, (KmRect){tx + (float)p_dst_col * char_w, ly - 1.0f, char_w, 7.0f * scale + 2.0f}, pbg);
            }
        }

        bred_syntax_tokenize_line(buf->mode, line->text, line->len, &lex_st, spans);
        for (size_t s = 0; s < spans->count; ++s) {
            BredTokenSpan sp = spans->items[s];
            if (sp.len == 0)
                continue;
            float   sx  = tx + (float)sp.start * char_w;
            KmColor col = bred_theme_tok_color(th, sp.kind);
            km_draw_text_n(dl, line->text + sp.start, sp.len, sx, ly, scale, col);
        }

        if (line_idx == pane->cursor_line) {
            float  cx       = tx + (float)pane->cursor_col * char_w;
            KmRect cursor_r = {cx, ly - 1.0f, char_w, 7.0f * scale + 2.0f};
            if (active) {
                km_draw_rect(dl, cursor_r, th->cursor_bg);
                if (pane->cursor_col < line->len) {
                    km_draw_text_n(dl, line->text + pane->cursor_col, 1, cx, ly, scale, th->cursor_fg);
                }
            } else {
                km_draw_rect_lines(dl, cursor_r, 1.5f, th->cursor_bg);
            }
        }
    }
    km_draw_pop_clip(dl);

    KmRect ml = {rect.x, rect.y + rect.h - modeline_h, rect.w, modeline_h};
    km_draw_rect(dl, ml, active ? th->modeline_active_bg : th->modeline_inactive_bg);
    char status[256];
    snprintf(status,
             sizeof(status),
             "-uu-%s- %.64s  L%zu C%zu  (%s)",
             buf->read_only ? "%" : (buf->dirty ? "*" : "-"),
             buf->name,
             pane->cursor_line + 1u,
             pane->cursor_col,
             bred_mode_name(buf->mode));
    km_draw_text(dl, status, ml.x + 8.0f, ml.y + 4.0f, 2.0f, th->modeline_fg);

    km_draw_rect_lines(dl, rect, 1.0f, active ? th->accent : th->border);
}

void bred_editor_render(BredEditor* ed, KmEngine* engine) {
    if (!ed || !engine)
        return;
    bred_editor_sync_for_render(ed);
    bred_editor_ensure_layout(ed);
    BredTheme   th     = bred_theme_default(ed->dark_theme);
    float       w      = (float)engine->width;
    float       h      = (float)engine->height;
    const float echo_h = 24.0f;

    km_clear(&engine->draw, th.bg);

    BredSpanList spans = {0};
    if (ed->pane_count > 0 && ed->split_root) {
        size_t* order = malloc(ed->pane_count * sizeof(size_t));
        if (order) {
            size_t n = bred_split_collect_order(ed->split_root, order, ed->pane_count);
            for (size_t i = 0; i < n; ++i) {
                size_t p_idx = bred_editor_pane_index_by_id(ed, order[i]);
                bred_render_pane(ed, &engine->draw, &th, p_idx, ed->panes[p_idx].rect, &spans);
            }
            free(order);
        }
    }
    bred_span_list_free(&spans);

    if (ed->mini_mode != BRED_MINI_NONE && ed->mini_cand_count > 0) {
        KmRect cand_r = {0.0f, h - echo_h - 22.0f, w, 22.0f};
        km_draw_rect(&engine->draw, cand_r, th.modeline_inactive_bg);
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
        km_draw_text(&engine->draw, cbar, 8.0f, cand_r.y + 4.0f, 2.0f, th.fg);
    }

    KmRect echo_r = {0.0f, h - echo_h, w, echo_h};
    km_draw_rect(&engine->draw, echo_r, th.gutter_bg);
    if (ed->mini_mode != BRED_MINI_NONE) {
        const char* prompt = bred_mini_prompt(ed);
        char        line[640];
        snprintf(line, sizeof(line), "%.64s%.511s", prompt, ed->mini_input);
        km_draw_text(&engine->draw, line, 8.0f, echo_r.y + 5.0f, 2.0f, th.fg);
        float cx = 8.0f + (float)(strlen(prompt) + ed->mini_cursor) * 12.0f;
        km_draw_rect(&engine->draw, (KmRect){cx, echo_r.y + 4.0f, 3.0f, 16.0f}, th.cursor_bg);
    } else {
        km_draw_text(&engine->draw, ed->echo, 8.0f, echo_r.y + 5.0f, 2.0f, th.fg);
    }
}
