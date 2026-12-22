#include <bred/bred_dbg.h>
#include <bred/bred_dbg_sourcemap.h>
#include <bred/bred_dbg_ui.h>
#include <bred/bred_editor.h>
#include <bred/bred_extension.h>
#include <bred/bred_popup.h>
#include <bred/bred_process.h>
#include <bred/bred_scheme.h>
#include <bred/bred_timer.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <terminal/terminal_kernel.h>

static bool bred_rect_contains(KmRect r, float x, float y) {
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static size_t bred_pane_at_pos(const BredEditor* ed, float x, float y) {
    for (size_t i = 0; i < ed->pane_count; ++i) {
        if (bred_rect_contains(ed->panes[i].rect, x, y))
            return i;
    }
    return BRED_INVALID_IDX;
}

static void
bred_input_font_metrics(const BredEditor* ed, float* out_char_w, float* out_line_h, float* out_modeline_h) {
    BredGutterMetrics gm = bred_editor_gutter_metrics(ed, nullptr);
    if (out_char_w)
        *out_char_w = gm.char_w;
    if (out_line_h)
        *out_line_h = gm.line_h;
    if (out_modeline_h)
        *out_modeline_h = gm.modeline_h;
}

static float bred_pane_gutter_w(const BredEditor* ed, const BredPane* pane, const BredBuffer* buf) {
    (void)pane;
    return bred_editor_gutter_metrics(ed, buf).gutter_w;
}

static size_t bred_pane_vis_lines_est(const BredEditor* ed, const BredPane* pane) {
    if (pane->visible_lines > 0)
        return pane->visible_lines;
    float line_h     = 18.0f;
    float modeline_h = 22.0f;
    bred_input_font_metrics(ed, nullptr, &line_h, &modeline_h);
    const BredBuffer* buf = pane->buffer_idx < ed->buffer_count ? &ed->buffers[pane->buffer_idx] : nullptr;
    float             h   = pane->rect.h - modeline_h - bred_pane_top_inset(ed, pane, buf);
    if (h < line_h)
        h = line_h;
    size_t vis = (size_t)(h / line_h);
    return vis > 0 ? vis : 1u;
}

/* False when the position is past the last line; the outputs are clamped to it. */
static bool bred_hit_test_pane_pos(const BredEditor* ed,
                                   const BredPane*   pane,
                                   const BredBuffer* buf,
                                   float             mx,
                                   float             my,
                                   size_t*           out_line,
                                   size_t*           out_col) {
    if (!buf || buf->line_count == 0) {
        *out_line = 0;
        *out_col  = 0;
        return false;
    }

    float char_w = 12.0f;
    float line_h = 18.0f;
    bred_input_font_metrics(ed, &char_w, &line_h, nullptr);
    float gutter_w = bred_pane_gutter_w(ed, pane, buf);
    float text_x   = pane->rect.x + gutter_w + 8.0f;
    float text_y   = pane->rect.y + bred_pane_top_inset(ed, pane, buf) + 4.0f;

    size_t vis_row = (my <= text_y) ? 0u : (size_t)((my - text_y) / line_h);
    size_t col_off = (mx <= text_x) ? 0u : (size_t)((mx - text_x + char_w * 0.5f) / char_w);

    if (!ed->soft_wrap) {
        size_t     line    = 0;
        const bool on_line = bred_buffer_line_at_row(buf, pane->scroll_line, vis_row, &line);
        size_t     col     = bred_buffer_visible_col(buf, line, pane->scroll_col, col_off);
        if (col > buf->lines[line].len)
            col = buf->lines[line].len;
        *out_line = line;
        *out_col  = col;
        return on_line;
    }

    float  sb_w   = 6.0f;
    float  text_w = pane->rect.w - gutter_w - 8.0f - sb_w - 4.0f;
    size_t visible_cols =
        pane->visible_cols > 0 ? pane->visible_cols : (text_w >= char_w ? (size_t)(text_w / char_w) : 1u);
    if (visible_cols == 0)
        visible_cols = 1;

    size_t cur_row = 0;
    for (size_t li = pane->scroll_line; li < buf->line_count; ++li) {
        if (bred_buffer_line_hidden(buf, li))
            continue;
        const BredLine* ln     = &buf->lines[li];
        size_t          chunks = (ln->len == 0) ? 1u : ((ln->len + visible_cols - 1u) / visible_cols);
        if (vis_row < cur_row + chunks) {
            size_t ch    = vis_row - cur_row;
            size_t cbase = ch * visible_cols;
            size_t cend  = cbase + visible_cols;
            if (cend > ln->len)
                cend = ln->len;
            size_t col = cbase + col_off;
            if (col > cend)
                col = cend;
            *out_line = li;
            *out_col  = col;
            return true;
        }
        cur_row += chunks;
    }

    size_t last = buf->line_count - 1u;
    *out_line   = last;
    *out_col    = buf->lines[last].len;
    return false;
}

static const BredButton* bred_button_at_mouse(
    const BredEditor* ed, const BredPane* pane, const BredBuffer* buf, float mx, float my, size_t* line, size_t* col) {
    if (buf->button_count == 0 || my < pane->rect.y + bred_pane_top_inset(ed, pane, buf))
        return nullptr;
    /* Hit testing rounds to the nearest gap between characters; half a cell left of the mouse is the one under it. */
    const BredGutterMetrics gm = bred_editor_gutter_metrics(ed, buf);
    if (mx < pane->rect.x + gm.gutter_w + 8.0f ||
        !bred_hit_test_pane_pos(ed, pane, buf, mx - gm.char_w * 0.5f, my, line, col))
        return nullptr;
    return bred_buffer_button_at(buf, *line, *col);
}

/* May run arbitrary Scheme: buffer, pane and button pointers are stale afterwards. */
static void bred_press_button(BredEditor* ed, const BredButton* button) {
    char err[256] = {0};
    if (bred_scheme_run_action(ed, &button->action, err, sizeof(err)))
        return;
    snprintf(ed->echo, sizeof(ed->echo), "Button error: %.200s", err);
    bred_editor_log(ed, ed->echo);
    ed->bell_triggered = true;
}

static void
bred_apply_scrollbar_drag(const BredEditor* ed, BredPane* p, const BredBuffer* buf, float my, float modeline_h) {
    if (!ed || !p || !buf)
        return;
    size_t vis = bred_pane_vis_lines_est(ed, p);
    if (buf->line_count <= vis) {
        p->scroll_line = 0u;
        return;
    }
    const float top    = bred_pane_top_inset(ed, p, buf);
    float       text_h = p->rect.h - modeline_h - top;
    if (text_h < 8.0f)
        text_h = 8.0f;
    float frac = (my - p->rect.y - top) / text_h;
    if (frac < 0.0f)
        frac = 0.0f;
    if (frac > 1.0f)
        frac = 1.0f;
    size_t max_scroll = buf->line_count - vis;
    p->scroll_line    = (size_t)(frac * (float)max_scroll + 0.5f);
    if (p->scroll_line > max_scroll)
        p->scroll_line = max_scroll;
    p->ensure_cursor_visible = false;
}

static bool bred_tab_bar_handle_mouse(BredEditor* ed, const KmInputState* input) {
    if (!ed || !input)
        return false;
    if (ed->mouse_dragging_scrollbar || ed->mouse_drag_divider || ed->mouse_dragging_text)
        return false;

    ed->tab_bar_hover_idx   = BRED_INVALID_IDX;
    ed->tab_bar_hover_close = false;

    KmRect bar = {0};
    if (!bred_tab_bar_rect(ed, &bar))
        return false;

    float mx = input->mouse_x;
    float my = input->mouse_y;
    if (!bred_rect_contains(bar, mx, my))
        return false;

    KmRect left_btn  = {0};
    KmRect right_btn = {0};
    if (bred_tab_bar_scroll_buttons(ed, &left_btn, &right_btn) && input->mouse_pressed[KM_MOUSE_LEFT]) {
        if (bred_rect_contains(left_btn, mx, my)) {
            bred_tab_bar_scroll_by(ed, -120.0f);
            return true;
        }
        if (bred_rect_contains(right_btn, mx, my)) {
            bred_tab_bar_scroll_by(ed, 120.0f);
            return true;
        }
    }

    if (input->scroll_y != 0.0f) {
        bred_tab_bar_scroll_by(ed, -input->scroll_y * 48.0f);
        return true;
    }

    for (size_t i = 0u; i < ed->buffer_count; ++i) {
        BredTabRect tab = {0};
        if (!bred_tab_bar_item_rect(ed, i, &tab) || !tab.visible)
            continue;
        if (!bred_rect_contains(tab.rect, mx, my))
            continue;

        ed->tab_bar_hover_idx = i;
        bool on_close =
            (tab.close_rect.w > 0.0f && tab.close_rect.h > 0.0f && bred_rect_contains(tab.close_rect, mx, my));
        ed->tab_bar_hover_close = on_close;

        if (input->mouse_pressed[KM_MOUSE_MIDDLE] || (input->mouse_pressed[KM_MOUSE_LEFT] && on_close)) {
            if (ed->dbg)
                ed->dbg->sidebar_focused = false;
            ed->has_prefix  = false;
            ed->prefix_cx   = false;
            ed->pending_len = 0;
            bred_uarg_reset(ed);
            bred_editor_close_tab(ed, i);
            return true;
        }
        if (input->mouse_pressed[KM_MOUSE_LEFT]) {
            if (ed->dbg)
                ed->dbg->sidebar_focused = false;
            ed->has_prefix  = false;
            ed->prefix_cx   = false;
            ed->pending_len = 0;
            bred_uarg_reset(ed);
            bred_editor_sync_buf_from_pane(ed);
            const BredPane* before  = bred_editor_active_pane(ed);
            const size_t    pane_id = before ? before->id : 0u;
            const uint64_t  prev_id = before ? bred_editor_buffer_id(ed, before->buffer_idx) : 0u;
            if (bred_editor_switch_to_buffer_idx(ed, i)) {
                snprintf(ed->echo, sizeof(ed->echo), "Buffer: %.63s", ed->buffers[i].name);
            }
            const BredPane* after       = bred_editor_active_pane(ed);
            ed->tab_drag_armed          = true;
            ed->tab_drag_active         = false;
            ed->tab_drag_buffer_id      = bred_editor_buffer_id(ed, i);
            ed->tab_drag_prev_buffer_id = (after && after->id == pane_id) ? prev_id : 0u;
            ed->tab_drag_start_x        = mx;
            ed->tab_drag_start_y        = my;
            ed->tab_drop_zone           = BRED_DROP_NONE;
            return true;
        }
        break;
    }

    if (input->mouse_pressed[KM_MOUSE_LEFT] || input->mouse_pressed[KM_MOUSE_MIDDLE] ||
        input->mouse_pressed[KM_MOUSE_RIGHT]) {
        return true;
    }
    return false;
}

static void bred_tab_drag_reset(BredEditor* ed) {
    ed->tab_drag_armed  = false;
    ed->tab_drag_active = false;
    ed->tab_drop_zone   = BRED_DROP_NONE;
}

/* The edge strip of an ordinary window under the point, or its center; the nearest edge wins. */
static BredDropZone bred_drop_zone_at(const BredEditor* ed, float x, float y, size_t* out_pane_id) {
    const size_t idx = bred_pane_at_pos(ed, x, y);
    if (idx == BRED_INVALID_IDX || ed->panes[idx].side != BRED_SIDE_NONE)
        return BRED_DROP_NONE;
    const KmRect r = ed->panes[idx].rect;
    if (r.w <= 0.0f || r.h <= 0.0f)
        return BRED_DROP_NONE;
    *out_pane_id                = ed->panes[idx].id;
    const float        fx       = (x - r.x) / r.w;
    const float        fy       = (y - r.y) / r.h;
    const float        dist[4]  = {fx, 1.0f - fx, fy, 1.0f - fy};
    const BredDropZone zones[4] = {BRED_DROP_LEFT, BRED_DROP_RIGHT, BRED_DROP_TOP, BRED_DROP_BOTTOM};
    size_t             best     = 0u;
    for (size_t i = 1u; i < 4u; ++i) {
        if (dist[i] < dist[best])
            best = i;
    }
    return dist[best] < 0.25f ? zones[best] : BRED_DROP_CENTER;
}

/* Follows a tab pressed in an earlier frame. True when the frame belongs to the drag, so nothing else reads it. */
static bool bred_tab_drag_handle(BredEditor* ed, const KmInputState* input) {
    if (!ed->tab_drag_armed)
        return false;
    const bool was_active = ed->tab_drag_active;
    if (!was_active && input->mouse_pressed[KM_MOUSE_LEFT]) { /* missed the release: this is a fresh press */
        bred_tab_drag_reset(ed);
        return false;
    }
    if (input->keys_pressed[KM_KEY_ESCAPE]) {
        bred_tab_drag_reset(ed);
        return was_active;
    }
    const float mx = input->mouse_x;
    const float my = input->mouse_y;
    if (!input->mouse_down[KM_MOUSE_LEFT]) {
        size_t             pane_id = 0u;
        const BredDropZone zone    = was_active ? bred_drop_zone_at(ed, mx, my, &pane_id) : BRED_DROP_NONE;
        const size_t       buf_idx = bred_editor_buffer_index(ed, ed->tab_drag_buffer_id);
        bred_tab_drag_reset(ed);
        if (zone != BRED_DROP_NONE && buf_idx != BRED_INVALID_IDX)
            bred_editor_drop_buffer(ed, buf_idx, pane_id, zone);
        return was_active;
    }
    if (!was_active) {
        if (fabsf(mx - ed->tab_drag_start_x) < 6.0f && fabsf(my - ed->tab_drag_start_y) < 6.0f)
            return false;
        ed->tab_drag_active = true;
        /* A drag carries the tab elsewhere, so the window it was pressed in goes back to what it showed. */
        const size_t prev = bred_editor_buffer_index(ed, ed->tab_drag_prev_buffer_id);
        if (prev != BRED_INVALID_IDX)
            bred_editor_switch_to_buffer_idx(ed, prev);
    }
    ed->tab_drop_zone = bred_drop_zone_at(ed, mx, my, &ed->tab_drop_pane_id);
    return true;
}

static bool bred_handle_mouse(BredEditor* ed, const KmInputState* input) {
    float mx         = input->mouse_x;
    float my         = input->mouse_y;
    float modeline_h = 22.0f;
    bred_input_font_metrics(ed, nullptr, nullptr, &modeline_h);

    if (bred_dbg_toolbar_handle_mouse(ed, input))
        return true;
    if (bred_dbg_sidebar_handle_mouse(ed, input))
        return true;
    if (bred_tab_bar_handle_mouse(ed, input))
        return true;

    if (ed->mouse_dragging_scrollbar) {
        if (input->mouse_down[KM_MOUSE_LEFT]) {
            size_t            p_idx = bred_editor_pane_index_by_id(ed, ed->mouse_scroll_pane_id);
            BredPane*         p     = p_idx < ed->pane_count ? &ed->panes[p_idx] : nullptr;
            const BredBuffer* buf   = (p && p->buffer_idx < ed->buffer_count) ? &ed->buffers[p->buffer_idx] : nullptr;
            if (p && p->id == ed->mouse_scroll_pane_id && buf) {
                bred_apply_scrollbar_drag(ed, p, buf, my, modeline_h);
            }
            return true;
        }
        ed->mouse_dragging_scrollbar = false;
    }

    if (ed->mouse_drag_divider) {
        if (input->mouse_down[KM_MOUSE_LEFT]) {
            BredSplitNode* d = ed->mouse_drag_divider;
            float          r = d->ratio;
            if (d->dir == BRED_SPLIT_RIGHT && d->rect.w > 1.0f) {
                r = (mx - d->rect.x) / d->rect.w;
            } else if (d->dir == BRED_SPLIT_BELOW && d->rect.h > 1.0f) {
                r = (my - d->rect.y) / d->rect.h;
            }
            if (r < 0.15f)
                r = 0.15f;
            if (r > 0.85f)
                r = 0.85f;
            d->ratio = r;
            bred_editor_ensure_layout(ed);
            return true;
        }
        ed->mouse_drag_divider = nullptr;
    }

    if (input->mouse_pressed[KM_MOUSE_LEFT]) {
        BredSplitNode* div = bred_split_hit_divider(ed->split_root, mx, my, 5.0f);
        if (div) {
            ed->mouse_drag_divider  = div;
            ed->mouse_dragging_text = false;
            return true;
        }

        size_t p_idx = bred_pane_at_pos(ed, mx, my);
        if (p_idx != BRED_INVALID_IDX) {
            if (ed->dbg)
                ed->dbg->sidebar_focused = false;
            bred_editor_sync_buf_from_pane(ed);
            ed->active_pane = p_idx;
            ed->has_prefix  = false;
            ed->prefix_cx   = false;
            ed->pending_len = 0;
            bred_uarg_reset(ed);
            ed->mouse_drag_pane_id = ed->panes[p_idx].id;

            BredPane*         p       = &ed->panes[p_idx];
            size_t            b_idx   = p->buffer_idx < ed->buffer_count ? p->buffer_idx : 0;
            const BredBuffer* buf     = ed->buffer_count > 0 ? &ed->buffers[b_idx] : nullptr;
            bool              in_text = (my < p->rect.y + p->rect.h - modeline_h);

            uint8_t clicks = input->mouse_clicks[KM_MOUSE_LEFT];
            if (clicks < 2u) {
                if ((ed->update_tick - ed->last_click_tick) <= 25u && fabsf(mx - ed->last_click_x) <= 6.0f &&
                    fabsf(my - ed->last_click_y) <= 6.0f) {
                    ed->click_streak = (uint8_t)((ed->click_streak % 3u) + 1u);
                } else {
                    ed->click_streak = 1u;
                }
                clicks = ed->click_streak;
            } else {
                ed->click_streak = clicks > 3u ? 3u : clicks;
            }
            ed->last_click_tick = ed->update_tick;
            ed->last_click_x    = mx;
            ed->last_click_y    = my;

            if (buf && in_text) {
                if (buf->kind == BRED_BUF_TERM) {
                    ed->mouse_dragging_text = false;
                    bred_editor_load_pane_cursor(ed);
                    return false;
                }
                float gutter_w = bred_pane_gutter_w(ed, p, buf);
                if (mx < p->rect.x + gutter_w && buf->kind == BRED_BUF_NORMAL) {
                    size_t      gl = 0;
                    size_t      gc = 0;
                    const char* fp = buf->path[0] ? buf->path : buf->name;
                    bred_hit_test_pane_pos(ed, p, buf, mx, my, &gl, &gc);
                    if ((input->mods & KM_MOD_SHIFT) != 0u) {
                        const BredDbgBreakpoint* ex =
                            ed->dbg ? bred_dbg_breakpoint_at_line(ed->dbg, fp, gl + 1u) : nullptr;
                        if (ex)
                            bred_dbg_set_breakpoint_enabled(ed, ex->id, !ex->enabled);
                    } else {
                        bool added = bred_dbg_toggle_breakpoint(ed, fp, gl + 1u);
                        snprintf(ed->echo,
                                 sizeof(ed->echo),
                                 "%s breakpoint at %s:%zu",
                                 added ? "Breakpoint toggled" : "Breakpoint unchanged",
                                 buf->name,
                                 gl + 1u);
                    }
                    ed->mouse_dragging_text = false;
                    return true;
                }
                size_t vis_lines = bred_pane_vis_lines_est(ed, p);
                if (buf->line_count > vis_lines && mx >= p->rect.x + p->rect.w - 10.0f) {
                    ed->mouse_dragging_scrollbar = true;
                    ed->mouse_scroll_pane_id     = p->id;
                    ed->mouse_dragging_text      = false;
                    bred_apply_scrollbar_drag(ed, p, buf, my, modeline_h);
                    return true;
                }
                size_t            line   = 0;
                size_t            col    = 0;
                const BredButton* button = bred_button_at_mouse(ed, p, buf, mx, my, &line, &col);
                if (button) {
                    p->cursor_line          = line;
                    p->cursor_col           = col;
                    p->goal_col             = col;
                    p->mark_active          = false;
                    ed->mouse_dragging_text = false;
                    bred_editor_load_pane_cursor(ed);
                    bred_press_button(ed, button);
                    return true;
                }
                bred_hit_test_pane_pos(ed, p, buf, mx, my, &line, &col);
                bool shift_click = (input->mods & KM_MOD_SHIFT) != 0u;
                if (clicks == 1u) {
                    if (shift_click) {
                        if (!p->mark_active) {
                            p->mark_line = p->cursor_line;
                            p->mark_col  = p->cursor_col;
                        }
                        p->cursor_line             = line;
                        p->cursor_col              = col;
                        p->mark_active             = true;
                        p->mark_from_shift         = true;
                        ed->mouse_drag_anchor_line = p->mark_line;
                        ed->mouse_drag_anchor_col  = p->mark_col;
                    } else {
                        p->cursor_line             = line;
                        p->cursor_col              = col;
                        p->mark_active             = false;
                        p->mark_from_shift         = false;
                        ed->mouse_drag_anchor_line = line;
                        ed->mouse_drag_anchor_col  = col;
                    }
                    ed->mouse_dragging_text = true;
                    ed->mouse_drag_pane_id  = p->id;
                } else if (clicks == 2u) {
                    size_t ws = 0;
                    size_t we = 0;
                    bred_buffer_word_bounds_at(buf, line, col, &ws, &we);
                    if (we > ws) {
                        p->mark_active     = true;
                        p->mark_from_shift = false;
                        p->mark_line       = line;
                        p->mark_col        = ws;
                        p->cursor_line     = line;
                        p->cursor_col      = we;
                    } else {
                        p->mark_active     = false;
                        p->mark_from_shift = false;
                        p->cursor_line     = line;
                        p->cursor_col      = col;
                    }
                    ed->mouse_dragging_text = false;
                } else {
                    p->mark_active     = true;
                    p->mark_from_shift = false;
                    p->mark_line       = line;
                    p->mark_col        = 0;
                    if (line + 1u < buf->line_count) {
                        p->cursor_line = line + 1u;
                        p->cursor_col  = 0;
                    } else {
                        p->cursor_line = line;
                        p->cursor_col  = buf->lines[line].len;
                    }
                    ed->mouse_dragging_text = false;
                }
                p->goal_col              = p->cursor_col;
                p->ensure_cursor_visible = true;
            }
            bred_editor_load_pane_cursor(ed);
            if (!bred_project_echo_diagnostic_at_point(ed))
                (void)bred_dbg_preview_at_point(ed);
            return true;
        }
    }

    if (ed->mouse_dragging_text) {
        if (input->mouse_down[KM_MOUSE_LEFT]) {
            size_t            p_idx = bred_editor_pane_index_by_id(ed, ed->mouse_drag_pane_id);
            BredPane*         p     = p_idx < ed->pane_count ? &ed->panes[p_idx] : nullptr;
            const BredBuffer* buf   = (p && p->buffer_idx < ed->buffer_count) ? &ed->buffers[p->buffer_idx] : nullptr;
            if (p && p->id == ed->mouse_drag_pane_id && buf) {
                size_t line = 0;
                size_t col  = 0;
                bred_hit_test_pane_pos(ed, p, buf, mx, my, &line, &col);
                if (line != ed->mouse_drag_anchor_line || col != ed->mouse_drag_anchor_col) {
                    p->mark_active           = true;
                    p->mark_from_shift       = false;
                    p->mark_line             = ed->mouse_drag_anchor_line;
                    p->mark_col              = ed->mouse_drag_anchor_col;
                    p->cursor_line           = line;
                    p->cursor_col            = col;
                    p->goal_col              = col;
                    p->ensure_cursor_visible = true;
                    bred_editor_load_pane_cursor(ed);
                }
            }
        } else {
            ed->mouse_dragging_text = false;
        }
    }

    if (input->mouse_pressed[KM_MOUSE_RIGHT]) {
        size_t p_idx = bred_pane_at_pos(ed, mx, my);
        if (p_idx != BRED_INVALID_IDX) {
            BredPane*         p   = &ed->panes[p_idx];
            const BredBuffer* buf = p->buffer_idx < ed->buffer_count ? &ed->buffers[p->buffer_idx] : nullptr;
            if (buf && buf->kind == BRED_BUF_NORMAL && my < p->rect.y + p->rect.h - modeline_h) {
                float gutter_w = bred_pane_gutter_w(ed, p, buf);
                if (mx < p->rect.x + gutter_w) {
                    size_t      gl = 0;
                    size_t      gc = 0;
                    const char* fp = buf->path[0] ? buf->path : buf->name;
                    bred_hit_test_pane_pos(ed, p, buf, mx, my, &gl, &gc);
                    const BredDbgBreakpoint* ex =
                        ed->dbg ? bred_dbg_breakpoint_at_line(ed->dbg, fp, gl + 1u) : nullptr;
                    if (!ex) {
                        (void)bred_dbg_add_breakpoint(ed, fp, gl + 1u, nullptr);
                        ex = bred_dbg_breakpoint_at_line(ed->dbg, fp, gl + 1u);
                    }
                    if (ex) {
                        ed->dbg_cond_bp_id = ex->id;
                        char init[BRED_DBG_VALUE_CAP + 8u];
                        if (ex->is_scheme_cond && ex->condition[0])
                            snprintf(init, sizeof(init), "scm:%s", ex->condition);
                        else
                            snprintf(init, sizeof(init), "%s", ex->condition);
                        bred_minibuffer_open(ed, BRED_MINI_DBG_BP_COND, init);
                    }
                    return true;
                }
            }
        }
    }

    if (input->scroll_y != 0.0f) {
        size_t p_idx = bred_pane_at_pos(ed, mx, my);
        if (p_idx != BRED_INVALID_IDX) {
            BredPane*         p   = &ed->panes[p_idx];
            const BredBuffer* buf = p->buffer_idx < ed->buffer_count ? &ed->buffers[p->buffer_idx] : nullptr;
            if (buf && buf->kind == BRED_BUF_TERM)
                return false;
            if (buf && buf->line_count > 0) {
                size_t vis = bred_pane_vis_lines_est(ed, p);
                size_t max_scroll =
                    bred_buffer_visible_line(buf, buf->line_count - 1u, 1 - (long)(vis > 0 ? vis : 1u));
                int delta = (int)(input->scroll_y * 3.0f);
                if (delta == 0)
                    delta = input->scroll_y > 0.0f ? 1 : -1;
                const size_t from = p->scroll_line < buf->line_count ? p->scroll_line : buf->line_count - 1u;
                p->scroll_line    = bred_buffer_visible_line(buf, from, -(long)delta);
                if (delta < 0 && p->scroll_line > max_scroll)
                    p->scroll_line = max_scroll;
                p->ensure_cursor_visible = false;
            }
            return true;
        }
    }

    return false;
}

static bool bred_handle_describe_key(BredEditor* ed, const KmInputState* input) {
    int pressed_k = -1;
    for (int k = 0; k < KM_KEY_COUNT; ++k) {
        if (input->keys_pressed[k]) {
            pressed_k = k;
            break;
        }
    }
    if (pressed_k < 0)
        return false;

    BredKeyStroke st = {.key = pressed_k, .mods = input->mods};
    if (ed->describe_key_len < BRED_KEY_CHORD_MAX) {
        ed->describe_key_strokes[ed->describe_key_len++] = st;
    }
    const char*        cname = nullptr;
    BredKeyLayer       layer = {.binds = ed->binds, .count = ed->bind_count};
    const BredKeyMatch match = bred_key_resolve(ed, ed->describe_key_strokes, ed->describe_key_len, &cname, &layer);
    if (match == BRED_KEY_PREFIX) {
        ed->describe_key_has_prefix = true;
        ed->describe_key_prefix     = ed->describe_key_strokes[0];
        BredKeyChord pfx_chord      = {.len = ed->describe_key_len};
        for (uint8_t i = 0; i < ed->describe_key_len; ++i)
            pfx_chord.strokes[i] = ed->describe_key_strokes[i];
        char pstr[96] = {};
        bred_key_format_chord(pfx_chord, pstr, sizeof(pstr));
        snprintf(ed->echo, sizeof(ed->echo), "Describe key: %.80s-", pstr);
        return true;
    }

    BredKeyChord chord = {.len = ed->describe_key_len};
    for (uint8_t i = 0; i < ed->describe_key_len; ++i)
        chord.strokes[i] = ed->describe_key_strokes[i];
    ed->describe_key_mode       = false;
    ed->describe_key_has_prefix = false;
    ed->describe_key_len        = 0;

    const BredCommand* cmd      = cname ? bred_cmd_find(ed->cmds, ed->cmd_count, cname) : nullptr;
    char*              txt      = bred_help_build_key(chord, cname, cmd, layer.binds, layer.count);
    char               cstr[96] = {};
    bred_key_format_chord(chord, cstr, sizeof(cstr));
    snprintf(ed->echo, sizeof(ed->echo), "%.96s -> %.96s", cstr, cname ? cname : "(undefined)");
    bred_show_help_text(ed, txt);
    return true;
}

static void bred_dispatch_prefix_stroke(BredEditor*   ed,
                                        BredKeyStroke st,
                                        size_t        pane_id,
                                        size_t        buf_idx,
                                        size_t        blines,
                                        size_t        bline,
                                        size_t        bcol,
                                        size_t        bllen) {
    BredKeyStroke seq[BRED_KEY_CHORD_MAX] = {};
    uint8_t       seq_len                 = ed->pending_len < BRED_KEY_CHORD_MAX ? ed->pending_len : 0u;
    for (uint8_t i = 0; i < seq_len; ++i)
        seq[i] = ed->pending_strokes[i];
    if (seq_len < BRED_KEY_CHORD_MAX)
        seq[seq_len++] = st;

    const char*  cmd   = nullptr;
    BredKeyLayer layer = {0};
    if (bred_key_resolve(ed, seq, seq_len, &cmd, &layer) == BRED_KEY_PREFIX) {
        for (uint8_t i = 0; i < seq_len; ++i)
            ed->pending_strokes[i] = seq[i];
        ed->pending_len    = seq_len;
        ed->pending_prefix = seq[0];
        ed->has_prefix     = true;
        ed->prefix_cx      = (seq[0].key == 'x' && (seq[0].mods & KM_MOD_CTRL) != 0);
        BredKeyChord pc    = {.len = seq_len};
        for (uint8_t i = 0; i < seq_len; ++i)
            pc.strokes[i] = seq[i];
        char pstr[96] = {};
        bred_key_format_chord(pc, pstr, sizeof(pstr));
        snprintf(ed->echo, sizeof(ed->echo), "%.80s-", pstr);
        return;
    }

    ed->pending_len = 0;
    ed->has_prefix  = false;
    ed->prefix_cx   = false;
    if (cmd) {
        ed->kmacro_trigger_strokes = seq_len;
        bred_editor_exec_command(ed, cmd);
        ed->kmacro_trigger_strokes = 0;
    } else {
        BredKeyChord ch = {.len = seq_len};
        for (uint8_t i = 0; i < seq_len; ++i)
            ch.strokes[i] = seq[i];
        char cstr[96] = {};
        bred_key_format_chord(ch, cstr, sizeof(cstr));
        snprintf(ed->echo, sizeof(ed->echo), "%.96s is undefined", cstr);
        ed->bell_triggered = true;
        bred_uarg_reset(ed);
    }
    bred_editor_finish_edit_step(ed, pane_id, buf_idx, blines, bline, bcol, bllen);
}

/* True when the pressed key belongs to a minor mode, whose keys come before those of built-in special buffers. */
static bool bred_minor_mode_claims(BredEditor* ed, const KmInputState* input) {
    if (bred_editor_active_buffer(ed)->minor_count == 0)
        return false;
    int k = 0;
    while (k < KM_KEY_COUNT && !input->keys_pressed[k])
        k++;
    BredKeyStroke seq[BRED_KEY_CHORD_MAX] = {};
    const uint8_t pending                 = ed->has_prefix ? ed->pending_len : 0u;
    if (k == KM_KEY_COUNT || pending >= BRED_KEY_CHORD_MAX)
        return false;
    memcpy(seq, ed->pending_strokes, pending * sizeof(*seq));
    seq[pending]       = (BredKeyStroke){.key = k, .mods = input->mods};
    const char*  cmd   = nullptr;
    BredKeyLayer layer = {0};
    return bred_key_resolve(ed, seq, (uint8_t)(pending + 1u), &cmd, &layer) != BRED_KEY_UNBOUND && layer.minor;
}

void bred_editor_poll(BredEditor* ed) {
    if (!ed)
        return;
    bred_process_poll(ed);
    bred_timer_poll(ed);
    bred_dbg_poll(ed);
    bred_ext_poll(ed);
    for (size_t i = 0; i < ed->buffer_count; ++i) {
        if (ed->buffers[i].kind == BRED_BUF_TERM && ed->buffers[i].term != nullptr)
            terminal_kernel_pump(ed->buffers[i].term);
    }
}

static void bred_update_step(BredEditor* ed, const KmInputState* input) {
    ed->update_tick++;
    bred_editor_poll(ed);
    bred_editor_ensure_layout(ed);
    bred_kmacro_record_input(ed, input);

    if (bred_tab_drag_handle(ed, input))
        return;

    if (ed->describe_key_mode) {
        bred_handle_describe_key(ed, input);
        return;
    }

    if (ed->mini_mode != BRED_MINI_NONE) {
        bred_minibuffer_handle(ed, input);
        return;
    }

    if (bred_popup_handle_input(ed, input))
        return;

    bool mouse_consumed = bred_handle_mouse(ed, input);

    bool ctrl = (input->mods & KM_MOD_CTRL) != 0;
    bool alt  = (input->mods & KM_MOD_ALT) != 0;
    bool gui  = (input->mods & KM_MOD_GUI) != 0;

    BredBuffer* chk_buf = bred_editor_active_buffer(ed);
    if (ctrl && input->keys_pressed['g'] && (!chk_buf || chk_buf->kind != BRED_BUF_TERM)) {
        bred_editor_exec_command(ed, "keyboard-quit");
        return;
    }

    if (ed->uarg_active && ed->uarg_reading_digits && !ed->has_prefix && !ctrl && !alt && !gui) {
        int digit = -1;
        for (int d = '0'; d <= '9'; ++d) {
            if (input->keys_pressed[d]) {
                digit = d - '0';
                break;
            }
        }
        if (digit >= 0) {
            size_t base = ed->uarg_has_digits ? ed->uarg_count : 0u;
            size_t next = base * 10u + (size_t)digit;
            if (next > 100000u)
                next = 100000u;
            ed->uarg_count      = next;
            ed->uarg_has_digits = true;
            snprintf(ed->echo, sizeof(ed->echo), "C-u %zu-", ed->uarg_count);
            return;
        }
        if (input->text_len > 0) {
            bool all_digits = true;
            for (size_t i = 0; i < input->text_len; ++i) {
                if (input->text_input[i] < '0' || input->text_input[i] > '9') {
                    all_digits = false;
                    break;
                }
            }
            if (all_digits) {
                for (size_t i = 0; i < input->text_len; ++i) {
                    size_t base = ed->uarg_has_digits ? ed->uarg_count : 0u;
                    size_t next = base * 10u + (size_t)(input->text_input[i] - '0');
                    if (next > 100000u)
                        next = 100000u;
                    ed->uarg_count      = next;
                    ed->uarg_has_digits = true;
                }
                snprintf(ed->echo, sizeof(ed->echo), "C-u %zu-", ed->uarg_count);
                return;
            }
        }
    }

    bred_editor_sync_buf_from_pane(ed);
    BredBuffer* buf     = bred_editor_active_buffer(ed);
    BredPane*   ap      = bred_editor_active_pane(ed);
    size_t      pane_id = ap ? ap->id : 0;
    size_t      buf_idx = ap ? ap->buffer_idx : 0;
    if (!buf)
        return;
    if (ed->engine) {
        bred_buffer_set_time_ms(buf, (uint64_t)(ed->engine->elapsed * 1000.0));
    }
    const bool claimed = bred_minor_mode_claims(ed, input);
    if (!claimed && (bred_repl_handle_key(ed, input) || bred_dbg_sidebar_handle_key(ed, input) ||
                     bred_dbg_console_handle_key(ed, input)))
        return;
    if (!claimed && buf->kind == BRED_BUF_TERM && buf->term != nullptr) {
        bool allow_bred = ed->has_prefix || (ctrl && input->keys_pressed['x']) || (alt && input->keys_pressed['x']) ||
                          (ctrl && input->keys_pressed[KM_KEY_TAB]) ||
                          (gui && !ctrl && !alt && input->keys_pressed['w']);
        if (!allow_bred && !mouse_consumed) {
            bool shift       = (input->mods & KM_MOD_SHIFT) != 0;
            bool key_v       = input->keys_pressed['v'] || input->keys_pressed['V'];
            bool want_paste  = ((gui && !ctrl && !alt) || (ctrl && shift && !gui && !alt)) && key_v;
            bool synced_clip = false;
            if (want_paste && ed->engine && ed->engine->clipboard_get) {
                char* clip = km_engine_clipboard_get(ed->engine);
                terminal_kernel_set_clipboard_snapshot(buf->term, clip);
                free(clip);
                synced_clip = true;
            }
            terminal_kernel_handle_input(buf->term, input);
            if (synced_clip)
                terminal_kernel_set_clipboard_snapshot(buf->term, nullptr);
            char* copied = terminal_kernel_take_clipboard_copy(buf->term);
            if (copied) {
                if (ed->engine)
                    km_engine_clipboard_set(ed->engine, copied);
                free(copied);
            }
            terminal_kernel_pump(buf->term);
            return;
        }
    }
    if (!claimed && bred_project_handle_special_key(ed, input))
        return;

    size_t blines        = buf->line_count;
    size_t bline         = buf->cursor_line;
    size_t bcol          = buf->cursor_col;
    size_t bllen         = buf->lines[bline].len;
    bool   text_inserted = false;

    for (int k = 0; k < KM_KEY_COUNT; ++k) {
        if (!input->keys_pressed[k])
            continue;

        if (ed->has_prefix) {
            bred_dispatch_prefix_stroke(
                ed, (BredKeyStroke){.key = k, .mods = input->mods}, pane_id, buf_idx, blines, bline, bcol, bllen);
            return;
        }

        bool has_mod    = (ctrl || alt || gui);
        bool is_special = (k < 32 || k >= 127);

        BredKeyStroke      st    = {.key = k, .mods = input->mods};
        const char*        cmd   = nullptr;
        BredKeyLayer       layer = {0};
        const BredKeyMatch match = bred_key_resolve(ed, &st, 1u, &cmd, &layer);

        if (buf->read_only && !has_mod && k == 'q' && !layer.mode) {
            bred_editor_exec_command(ed, "quit-window");
            return;
        }
        const BredButton* button =
            (buf->read_only && !has_mod && k == KM_KEY_ENTER) ? bred_buffer_button_at(buf, bline, bcol) : nullptr;
        if (button) {
            bred_press_button(ed, button);
            return;
        }

        /* The keymap of a mode may bind plain letters; the global one leaves them for typing. */
        if (has_mod || is_special || layer.mode) {
            if (match == BRED_KEY_PREFIX) {
                ed->pending_strokes[0] = st;
                ed->pending_len        = 1;
                ed->has_prefix         = true;
                ed->pending_prefix     = st;
                ed->prefix_cx          = (k == 'x' && ctrl);
                if (ed->uarg_active)
                    ed->uarg_reading_digits = false;
                char pstr[48] = {};
                bred_key_format_stroke(st, pstr, sizeof(pstr));
                snprintf(ed->echo, sizeof(ed->echo), "%s-", pstr);
                return;
            }
            if (cmd) {
                /* Flush printable text from the same frame before executing Enter/Tab */
                if (!text_inserted && !has_mod && (k == KM_KEY_ENTER || k == KM_KEY_TAB) && input->text_len > 0 &&
                    !buf->read_only) {
                    for (size_t i = 0; i < input->text_len; ++i) {
                        unsigned char ch = (unsigned char)input->text_input[i];
                        if (ch >= 32 && ch < 127 && bred_buffer_insert_char(buf, (char)ch, true))
                            text_inserted = true;
                    }
                }
                ed->kmacro_trigger_strokes = 1;
                bred_editor_exec_command(ed, cmd);
                ed->kmacro_trigger_strokes = 0;
                bred_editor_finish_edit_step(ed, pane_id, buf_idx, blines, bline, bcol, bllen);
                return;
            }
        }
    }

    if (ed->has_prefix && !ctrl && !alt && !gui && input->text_len == 1) {
        unsigned char ch = (unsigned char)input->text_input[0];
        if (ch >= 32 && ch < 127) {
            bred_dispatch_prefix_stroke(
                ed, (BredKeyStroke){.key = (int)ch, .mods = 0}, pane_id, buf_idx, blines, bline, bcol, bllen);
            return;
        }
    }

    if (!text_inserted && !mouse_consumed && !ctrl && !alt && !gui && !ed->has_prefix && input->text_len > 0) {
        /* A character whose key event did not match, as on layouts that shift differently. */
        if (input->text_len == 1u && input->text_input[0] > ' ' && input->text_input[0] < 127) {
            const char          ch    = input->text_input[0];
            const bool          upper = ch >= 'A' && ch <= 'Z';
            const BredKeyStroke st    = {.key = upper ? ch - 'A' + 'a' : ch, .mods = upper ? KM_MOD_SHIFT : 0u};
            const char*         cmd   = nullptr;
            BredKeyLayer        layer = {0};
            if (bred_key_resolve(ed, &st, 1u, &cmd, &layer) != BRED_KEY_UNBOUND && layer.mode) {
                ed->pending_len = 0;
                bred_dispatch_prefix_stroke(ed, st, pane_id, buf_idx, blines, bline, bcol, bllen);
                return;
            }
        }
        if (buf->read_only) {
            snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
            ed->bell_triggered = true;
            return;
        }
        bool has_printable = false;
        for (size_t i = 0; i < input->text_len; ++i) {
            unsigned char ch = (unsigned char)input->text_input[i];
            if (ch >= 32 && ch < 127) {
                has_printable = true;
                break;
            }
        }
        bool   replaced_group = false;
        size_t l0 = 0, c0 = 0, l1 = 0, c1 = 0;
        if (has_printable && ap && bred_pane_ordered_region(ap, &l0, &c0, &l1, &c1) && !(l0 == l1 && c0 == c1)) {
            bred_buffer_undo_begin_group(buf);
            replaced_group = true;
            if (!bred_buffer_delete_range(buf, l0, c0, l1, c1, true)) {
                bred_buffer_undo_end_group(buf);
                return;
            }
            ap->mark_active     = false;
            ap->mark_from_shift = false;
        }
        bool inserted = false;
        for (size_t i = 0; i < input->text_len; ++i) {
            unsigned char ch = (unsigned char)input->text_input[i];
            if (ch >= 32 && ch < 127) {
                if (bred_buffer_insert_char(buf, (char)ch, true))
                    inserted = true;
            }
        }
        if (replaced_group)
            bred_buffer_undo_end_group(buf);
        if (inserted) {
            bred_uarg_reset(ed);
            ed->last_cmd_was_kill = false;
            ed->last_cmd_was_yank = false;
            ed->last_command[0]   = '\0';
            bred_editor_finish_edit_step(ed, pane_id, buf_idx, blines, bline, bcol, bllen);
        }
    }
}

void bred_editor_update(BredEditor* ed, const KmInputState* input) {
    if (!ed || !input)
        return;
    bred_timer_note_input(ed, input);
    bred_update_step(ed, input);
    bred_scheme_run_pending_hooks(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (buf && buf->edit_refused) {
        buf->edit_refused = false;
        snprintf(ed->echo, sizeof(ed->echo), "Text is read-only");
        ed->bell_triggered = true;
    }
}
