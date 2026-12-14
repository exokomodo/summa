#include <bred/bred_editor.h>
#include <bred/bred_scheme.h>
#include <math.h>
#include <stdio.h>

static int bred_input_digit_count(size_t n) {
    int d = 0;
    if (n == 0)
        return 1;
    while (n > 0) {
        d++;
        n /= 10u;
    }
    return d;
}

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

static float bred_pane_gutter_w(const BredEditor* ed, const BredPane* pane, const BredBuffer* buf) {
    if (pane->gutter_w > 0.0f)
        return pane->gutter_w;
    float scale  = ed->font_scale > 0.5f ? ed->font_scale : 2.0f;
    float char_w = 6.0f * scale;
    int   digits = bred_input_digit_count(buf ? buf->line_count : 1u);
    if (digits < 3)
        digits = 3;
    return (float)(digits + 2) * char_w;
}

static size_t bred_pane_vis_lines_est(const BredEditor* ed, const BredPane* pane) {
    if (pane->visible_lines > 0)
        return pane->visible_lines;
    float scale      = ed->font_scale > 0.5f ? ed->font_scale : 2.0f;
    float line_h     = 9.0f * scale;
    float modeline_h = 22.0f;
    float h          = pane->rect.h - modeline_h;
    if (h < line_h)
        h = line_h;
    size_t vis = (size_t)(h / line_h);
    return vis > 0 ? vis : 1u;
}

static void bred_hit_test_pane_pos(const BredEditor* ed,
                                   const BredPane*   pane,
                                   const BredBuffer* buf,
                                   float             mx,
                                   float             my,
                                   size_t*           out_line,
                                   size_t*           out_col) {
    if (!buf || buf->line_count == 0) {
        *out_line = 0;
        *out_col  = 0;
        return;
    }

    float scale    = ed->font_scale > 0.5f ? ed->font_scale : 2.0f;
    float char_w   = 6.0f * scale;
    float line_h   = 9.0f * scale;
    float gutter_w = bred_pane_gutter_w(ed, pane, buf);
    float text_x   = pane->rect.x + gutter_w + 8.0f;
    float text_y   = pane->rect.y + 4.0f;

    size_t vis_row = (my <= text_y) ? 0u : (size_t)((my - text_y) / line_h);
    size_t col_off = (mx <= text_x) ? 0u : (size_t)((mx - text_x + char_w * 0.5f) / char_w);

    if (!ed->soft_wrap) {
        size_t line = pane->scroll_line + vis_row;
        if (line >= buf->line_count)
            line = buf->line_count - 1u;
        size_t col = pane->scroll_col + col_off;
        if (col > buf->lines[line].len)
            col = buf->lines[line].len;
        *out_line = line;
        *out_col  = col;
        return;
    }

    float  sb_w   = 6.0f;
    float  text_w = pane->rect.w - gutter_w - 8.0f - sb_w - 4.0f;
    size_t visible_cols =
        pane->visible_cols > 0 ? pane->visible_cols : (text_w >= char_w ? (size_t)(text_w / char_w) : 1u);
    if (visible_cols == 0)
        visible_cols = 1;

    size_t cur_row = 0;
    for (size_t li = pane->scroll_line; li < buf->line_count; ++li) {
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
            return;
        }
        cur_row += chunks;
    }

    size_t last = buf->line_count - 1u;
    *out_line   = last;
    *out_col    = buf->lines[last].len;
}

static bool bred_handle_mouse(BredEditor* ed, const KmInputState* input) {
    float mx         = input->mouse_x;
    float my         = input->mouse_y;
    float modeline_h = 22.0f;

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
            bred_editor_sync_buf_from_pane(ed);
            ed->active_pane        = p_idx;
            ed->has_prefix         = false;
            ed->prefix_cx          = false;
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
                size_t line = 0;
                size_t col  = 0;
                bred_hit_test_pane_pos(ed, p, buf, mx, my, &line, &col);
                if (clicks == 1u) {
                    p->cursor_line             = line;
                    p->cursor_col              = col;
                    p->mark_active             = false;
                    p->mark_from_shift         = false;
                    ed->mouse_dragging_text    = true;
                    ed->mouse_drag_pane_id     = p->id;
                    ed->mouse_drag_anchor_line = line;
                    ed->mouse_drag_anchor_col  = col;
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

    if (input->scroll_y != 0.0f) {
        size_t p_idx = bred_pane_at_pos(ed, mx, my);
        if (p_idx != BRED_INVALID_IDX) {
            BredPane*         p   = &ed->panes[p_idx];
            const BredBuffer* buf = p->buffer_idx < ed->buffer_count ? &ed->buffers[p->buffer_idx] : nullptr;
            if (buf && buf->line_count > 0) {
                size_t vis        = bred_pane_vis_lines_est(ed, p);
                size_t max_scroll = buf->line_count > vis ? (buf->line_count - vis) : 0u;
                int    delta      = (int)(input->scroll_y * 3.0f);
                if (delta == 0)
                    delta = input->scroll_y > 0.0f ? 1 : -1;
                if (delta > 0) {
                    size_t up      = (size_t)delta;
                    p->scroll_line = p->scroll_line > up ? (p->scroll_line - up) : 0u;
                } else {
                    size_t down = (size_t)(-delta);
                    p->scroll_line += down;
                    if (p->scroll_line > max_scroll)
                        p->scroll_line = max_scroll;
                }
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
    if (!ed->describe_key_has_prefix && bred_keymap_is_prefix(ed->binds, ed->bind_count, st)) {
        ed->describe_key_prefix     = st;
        ed->describe_key_has_prefix = true;
        char pstr[48];
        bred_key_format_stroke(st, pstr, sizeof(pstr));
        snprintf(ed->echo, sizeof(ed->echo), "Describe key: %s-", pstr);
        return true;
    }

    BredKeyChord chord = {0};
    const char*  cname = nullptr;
    if (ed->describe_key_has_prefix) {
        chord.len        = 2;
        chord.strokes[0] = ed->describe_key_prefix;
        chord.strokes[1] = st;
        cname = bred_keymap_lookup_prefix(ed->binds, ed->bind_count, ed->describe_key_prefix, pressed_k, input->mods);
    } else {
        chord.len        = 1;
        chord.strokes[0] = st;
        cname            = bred_keymap_lookup_single(ed->binds, ed->bind_count, pressed_k, input->mods);
    }
    ed->describe_key_mode       = false;
    ed->describe_key_has_prefix = false;

    const BredCommand* cmd = cname ? bred_cmd_find(ed->cmds, ed->cmd_count, cname) : nullptr;
    char*              txt = bred_help_build_key(chord, cname, cmd, ed->binds, ed->bind_count);
    char               cstr[64];
    bred_key_format_chord(chord, cstr, sizeof(cstr));
    snprintf(ed->echo, sizeof(ed->echo), "%s -> %s", cstr, cname ? cname : "(undefined)");
    bred_show_help_text(ed, txt);
    return true;
}

void bred_editor_update(BredEditor* ed, const KmInputState* input) {
    if (!ed || !input)
        return;
    ed->update_tick++;
    bred_editor_ensure_layout(ed);

    if (ed->describe_key_mode) {
        bred_handle_describe_key(ed, input);
        return;
    }

    if (ed->mini_mode != BRED_MINI_NONE) {
        bred_minibuffer_handle(ed, input);
        return;
    }

    bool mouse_consumed = bred_handle_mouse(ed, input);

    bool ctrl = (input->mods & KM_MOD_CTRL) != 0;
    bool alt  = (input->mods & KM_MOD_ALT) != 0;
    bool gui  = (input->mods & KM_MOD_GUI) != 0;

    if (ctrl && input->keys_pressed['g']) {
        bred_editor_exec_command(ed, "keyboard-quit");
        return;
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
    if (bred_repl_handle_key(ed, input))
        return;

    size_t blines = buf->line_count;
    size_t bline  = buf->cursor_line;
    size_t bcol   = buf->cursor_col;
    size_t bllen  = buf->lines[bline].len;

    for (int k = 0; k < KM_KEY_COUNT; ++k) {
        if (!input->keys_pressed[k])
            continue;

        if (ed->has_prefix) {
            const char* cmd = bred_keymap_lookup_prefix(ed->binds, ed->bind_count, ed->pending_prefix, k, input->mods);
            BredKeyStroke pfx = ed->pending_prefix;
            ed->has_prefix    = false;
            ed->prefix_cx     = false;
            if (cmd) {
                bred_editor_exec_command(ed, cmd);
            } else {
                char pstr[48], kstr[48];
                bred_key_format_stroke(pfx, pstr, sizeof(pstr));
                bred_key_format_stroke((BredKeyStroke){.key = k, .mods = input->mods}, kstr, sizeof(kstr));
                snprintf(ed->echo, sizeof(ed->echo), "%.48s %.48s is undefined", pstr, kstr);
            }
            bred_editor_finish_edit_step(ed, pane_id, buf_idx, blines, bline, bcol, bllen);
            return;
        }

        bool has_mod    = (ctrl || alt || gui);
        bool is_special = (k < 32 || k >= 127);

        if (buf->read_only && !has_mod && k == 'q') {
            bred_editor_exec_command(ed, "quit-window");
            return;
        }

        if (has_mod || is_special) {
            BredKeyStroke st = {.key = k, .mods = input->mods};
            if (bred_keymap_is_prefix(ed->binds, ed->bind_count, st)) {
                ed->has_prefix     = true;
                ed->pending_prefix = st;
                ed->prefix_cx      = (k == 'x' && ctrl);
                char pstr[48];
                bred_key_format_stroke(st, pstr, sizeof(pstr));
                snprintf(ed->echo, sizeof(ed->echo), "%s-", pstr);
                return;
            }
            const char* cmd = bred_keymap_lookup_single(ed->binds, ed->bind_count, k, input->mods);
            if (cmd) {
                bred_editor_exec_command(ed, cmd);
                bred_editor_finish_edit_step(ed, pane_id, buf_idx, blines, bline, bcol, bllen);
                return;
            }
        }
    }

    if (!mouse_consumed && !ctrl && !alt && !gui && !ed->has_prefix && input->text_len > 0) {
        if (buf->read_only) {
            snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
            return;
        }
        bool inserted = false;
        for (size_t i = 0; i < input->text_len; ++i) {
            unsigned char ch = (unsigned char)input->text_input[i];
            if (ch >= 32 && ch < 127) {
                if (bred_buffer_insert_char(buf, (char)ch, true))
                    inserted = true;
            }
        }
        if (inserted) {
            ed->last_cmd_was_kill = false;
            ed->last_cmd_was_yank = false;
            bred_editor_finish_edit_step(ed, pane_id, buf_idx, blines, bline, bcol, bllen);
        }
    }
}