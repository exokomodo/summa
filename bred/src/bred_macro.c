#include <bred/bred_editor.h>
#include <bred/bred_macro.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char* bred_macro_strdup_n(const char* s, size_t n) {
    if (n > (size_t)PTRDIFF_MAX - 1u)
        return nullptr;
    char* copy = malloc(n + 1u);
    if (!copy)
        return nullptr;
    if (s && n > 0)
        memcpy(copy, s, n);
    copy[n] = '\0';
    return copy;
}

static void bred_macro_free_lines(char** lines, size_t count) {
    if (!lines)
        return;
    for (size_t i = 0; i < count; ++i)
        free(lines[i]);
    free(lines);
}

/* ── Keyboard Macros ───────────────────────────────────────────────────────── */

void bred_kmacro_record_input(BredEditor* ed, const KmInputState* input) {
    if (!ed || !input || !ed->kmacro_recording || ed->kmacro_replaying || ed->describe_key_mode)
        return;

    int first_key = -1;
    for (int k = 0; k < KM_KEY_COUNT; ++k) {
        if (input->keys_pressed[k]) {
            first_key = k;
            break;
        }
    }

    size_t tlen = input->text_len;
    if (tlen >= KM_INPUT_TEXT_CAP)
        tlen = KM_INPUT_TEXT_CAP - 1u;

    if (first_key < 0 && tlen == 0)
        return;

    if (ed->kmacro_rec_len == ed->kmacro_rec_cap) {
        size_t next = ed->kmacro_rec_cap ? ed->kmacro_rec_cap * 2u : 64u;
        if (next > (size_t)PTRDIFF_MAX / sizeof(BredMacroEvent))
            return;
        BredMacroEvent* grown = realloc(ed->kmacro_rec, next * sizeof(BredMacroEvent));
        if (!grown)
            return;
        ed->kmacro_rec     = grown;
        ed->kmacro_rec_cap = next;
    }

    BredMacroEvent ev = {
        .key      = first_key,
        .mods     = input->mods,
        .text_len = tlen,
    };
    if (tlen > 0) {
        memcpy(ev.text, input->text_input, tlen);
    }
    ev.text[tlen]                        = '\0';
    ed->kmacro_rec[ed->kmacro_rec_len++] = ev;
}

bool bred_kmacro_start(BredEditor* ed) {
    if (!ed)
        return false;
    if (ed->kmacro_replaying) {
        snprintf(ed->echo, sizeof(ed->echo), "Cannot start keyboard macro during replay");
        ed->bell_triggered = true;
        return false;
    }
    if (ed->kmacro_recording) {
        snprintf(ed->echo, sizeof(ed->echo), "Already defining keyboard macro");
        ed->bell_triggered = true;
        return false;
    }
    ed->kmacro_recording  = true;
    ed->kmacro_rec_len    = 0;
    ed->kmacro_pre_mx_len = 0;
    snprintf(ed->echo, sizeof(ed->echo), "Defining keyboard macro...");
    return true;
}

bool bred_kmacro_end(BredEditor* ed) {
    if (!ed)
        return false;
    if (!ed->kmacro_recording) {
        snprintf(ed->echo, sizeof(ed->echo), "Not defining keyboard macro");
        ed->bell_triggered = true;
        return false;
    }

    if (ed->kmacro_from_mx) {
        if (ed->kmacro_pre_mx_len <= ed->kmacro_rec_len)
            ed->kmacro_rec_len = ed->kmacro_pre_mx_len;
    } else if (ed->kmacro_trigger_strokes > 0) {
        size_t drop = ed->kmacro_trigger_strokes;
        if (drop > ed->kmacro_rec_len)
            drop = ed->kmacro_rec_len;
        ed->kmacro_rec_len -= drop;
    }

    BredMacroEvent* saved = nullptr;
    if (ed->kmacro_rec_len > 0) {
        if (ed->kmacro_rec_len > (size_t)PTRDIFF_MAX / sizeof(BredMacroEvent)) {
            ed->kmacro_recording = false;
            ed->bell_triggered   = true;
            return false;
        }
        saved = malloc(ed->kmacro_rec_len * sizeof(BredMacroEvent));
        if (!saved) {
            ed->kmacro_recording = false;
            ed->bell_triggered   = true;
            return false;
        }
        memcpy(saved, ed->kmacro_rec, ed->kmacro_rec_len * sizeof(BredMacroEvent));
    }

    free(ed->kmacro_saved);
    ed->kmacro_saved     = saved;
    ed->kmacro_saved_len = ed->kmacro_rec_len;
    ed->kmacro_recording = false;
    snprintf(ed->echo, sizeof(ed->echo), "Keyboard macro defined (%zu event(s))", ed->kmacro_saved_len);
    return true;
}

bool bred_kmacro_end_and_call(BredEditor* ed) {
    if (!ed)
        return false;
    if (ed->kmacro_replaying) {
        snprintf(ed->echo, sizeof(ed->echo), "Cannot replay keyboard macro recursively");
        ed->bell_triggered = true;
        return false;
    }

    bool   had_arg = false;
    size_t repeat  = bred_uarg_take(ed, &had_arg);
    if (had_arg && repeat == 0) {
        if (ed->kmacro_recording && !bred_kmacro_end(ed))
            return false;
        snprintf(ed->echo, sizeof(ed->echo), "Macro repeated 0 times");
        return true;
    }

    if (ed->kmacro_recording) {
        if (!bred_kmacro_end(ed))
            return false;
    }

    if (ed->kmacro_saved_len == 0 || !ed->kmacro_saved) {
        snprintf(ed->echo, sizeof(ed->echo), "No keyboard macro defined");
        ed->bell_triggered = true;
        return false;
    }

    ed->kmacro_replaying = true;
    size_t completed     = 0;
    for (size_t iter = 0; iter < repeat; ++iter) {
        ed->bell_triggered = false;
        for (size_t i = 0; i < ed->kmacro_saved_len; ++i) {
            const BredMacroEvent* ev  = &ed->kmacro_saved[i];
            KmInputState          syn = {};
            syn.mods                  = ev->mods;
            if (ev->key >= 0 && ev->key < KM_KEY_COUNT) {
                syn.keys_pressed[ev->key] = true;
                syn.keys_down[ev->key]    = true;
            }
            if (ev->text_len > 0) {
                size_t copy_len = ev->text_len < KM_INPUT_TEXT_CAP ? ev->text_len : (KM_INPUT_TEXT_CAP - 1u);
                memcpy(syn.text_input, ev->text, copy_len);
                syn.text_input[copy_len] = '\0';
                syn.text_len             = copy_len;
            }
            bred_editor_update(ed, &syn);
            if (ed->bell_triggered) {
                ed->pending_len      = 0;
                ed->has_prefix       = false;
                ed->prefix_cx        = false;
                ed->kmacro_replaying = false;
                snprintf(ed->echo, sizeof(ed->echo), "Keyboard macro aborted on error/bell");
                return false;
            }
        }
        completed++;
    }
    ed->kmacro_replaying = false;
    snprintf(ed->echo, sizeof(ed->echo), "Executed keyboard macro (%zu time(s))", completed);
    return true;
}

void bred_kmacro_abort_recording(BredEditor* ed) {
    if (!ed)
        return;
    ed->kmacro_recording  = false;
    ed->kmacro_rec_len    = 0;
    ed->kmacro_pre_mx_len = 0;
}

/* ── Universal Prefix Argument (C-u) ───────────────────────────────────────── */

bool bred_uarg_command(BredEditor* ed) {
    if (!ed)
        return false;
    if (!ed->uarg_active) {
        ed->uarg_active         = true;
        ed->uarg_reading_digits = true;
        ed->uarg_has_digits     = false;
        ed->uarg_count          = 4;
    } else if (!ed->uarg_has_digits) {
        size_t next = ed->uarg_count * 4u;
        if (next > 100000u)
            next = 100000u;
        ed->uarg_count          = next;
        ed->uarg_reading_digits = true;
    } else {
        ed->uarg_reading_digits = false;
    }
    snprintf(ed->echo, sizeof(ed->echo), "C-u %zu-", ed->uarg_count);
    return true;
}

size_t bred_uarg_take(BredEditor* ed, bool* out_had_arg) {
    if (!ed || !ed->uarg_active) {
        if (out_had_arg)
            *out_had_arg = false;
        return 1u;
    }
    if (out_had_arg)
        *out_had_arg = true;
    size_t count = ed->uarg_count;
    bred_uarg_reset(ed);
    return count;
}

void bred_uarg_reset(BredEditor* ed) {
    if (!ed)
        return;
    ed->uarg_active         = false;
    ed->uarg_reading_digits = false;
    ed->uarg_has_digits     = false;
    ed->uarg_count          = 0;
}

/* ── Rectangle Editing ─────────────────────────────────────────────────────── */

static bool
bred_rect_bounds(BredEditor* ed, size_t* out_min_l, size_t* out_max_l, size_t* out_min_c, size_t* out_max_c) {
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf || buf->line_count == 0)
        return false;
    if (buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        ed->bell_triggered = true;
        return false;
    }
    if (!ap->mark_active) {
        snprintf(ed->echo, sizeof(ed->echo), "The mark is not set now");
        ed->bell_triggered = true;
        return false;
    }

    size_t l0 = ap->mark_line < buf->line_count ? ap->mark_line : (buf->line_count - 1u);
    size_t l1 = ap->cursor_line < buf->line_count ? ap->cursor_line : (buf->line_count - 1u);
    size_t c0 = ap->mark_col;
    size_t c1 = ap->cursor_col;

    *out_min_l = l0 < l1 ? l0 : l1;
    *out_max_l = l0 > l1 ? l0 : l1;
    *out_min_c = c0 < c1 ? c0 : c1;
    *out_max_c = c0 > c1 ? c0 : c1;
    return true;
}

static bool bred_insert_spaces_at(BredBuffer* buf, size_t line, size_t col, size_t count) {
    if (count == 0)
        return true;
    if (count > (size_t)PTRDIFF_MAX - 1u)
        return false;
    char* spaces = malloc(count + 1u);
    if (!spaces)
        return false;
    memset(spaces, ' ', count);
    spaces[count]    = '\0';
    buf->cursor_line = line;
    buf->cursor_col  = col;
    bool ok          = bred_buffer_insert_text(buf, spaces, count, true);
    free(spaces);
    return ok;
}

static void bred_clamp_other_panes(BredEditor* ed, size_t buf_idx) {
    if (!ed || buf_idx >= ed->buffer_count)
        return;
    const BredBuffer* buf    = &ed->buffers[buf_idx];
    const BredPane*   active = bred_editor_active_pane(ed);
    for (size_t i = 0; i < ed->pane_count; ++i) {
        if (&ed->panes[i] != active && ed->panes[i].buffer_idx == buf_idx) {
            bred_pane_clamp_cursor(buf, &ed->panes[i]);
        }
    }
}

bool bred_rect_kill(BredEditor* ed) {
    size_t min_l = 0, max_l = 0, min_c = 0, max_c = 0;
    if (!bred_rect_bounds(ed, &min_l, &max_l, &min_c, &max_c))
        return false;

    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    size_t      cnt = max_l - min_l + 1u;
    if (cnt > (size_t)PTRDIFF_MAX / sizeof(char*))
        return false;

    char** killed = calloc(cnt, sizeof(char*));
    if (!killed)
        return false;

    bred_buffer_undo_begin_group(buf);
    for (size_t i = 0; i < cnt; ++i) {
        size_t          li  = min_l + i;
        const BredLine* ln  = &buf->lines[li];
        size_t          s   = min_c < ln->len ? min_c : ln->len;
        size_t          e   = max_c < ln->len ? max_c : ln->len;
        size_t          seg = (e > s) ? (e - s) : 0u;
        killed[i]           = bred_macro_strdup_n(seg > 0 ? (ln->text + s) : "", seg);
        if (!killed[i]) {
            bred_buffer_undo_end_group(buf);
            bred_macro_free_lines(killed, cnt);
            return false;
        }
        if (e > s) {
            bred_buffer_delete_range(buf, li, s, li, e, true);
        }
    }
    bred_buffer_undo_end_group(buf);

    bred_macro_free_lines(ed->rect_kill_lines, ed->rect_kill_count);
    ed->rect_kill_lines = killed;
    ed->rect_kill_count = cnt;

    ap->mark_active     = false;
    ap->mark_from_shift = false;
    buf->cursor_line    = min_l;
    buf->cursor_col     = min_c < buf->lines[min_l].len ? min_c : buf->lines[min_l].len;
    buf->goal_col       = buf->cursor_col;
    bred_editor_sync_pane_from_buf(ed);
    bred_clamp_other_panes(ed, ap->buffer_idx);

    snprintf(ed->echo, sizeof(ed->echo), "Killed rectangle (%zu line(s))", cnt);
    return true;
}

bool bred_rect_yank(BredEditor* ed) {
    if (!ed)
        return false;
    bred_editor_sync_buf_from_pane(ed);
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf || buf->line_count == 0)
        return false;
    if (buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        ed->bell_triggered = true;
        return false;
    }
    if (ed->rect_kill_count == 0 || !ed->rect_kill_lines) {
        snprintf(ed->echo, sizeof(ed->echo), "Rectangle kill buffer is empty");
        ed->bell_triggered = true;
        return false;
    }

    size_t start_l = buf->cursor_line;
    size_t col     = buf->cursor_col;

    bred_buffer_undo_begin_group(buf);
    for (size_t i = 0; i < ed->rect_kill_count; ++i) {
        size_t li = start_l + i;
        while (li >= buf->line_count) {
            bred_buffer_move_eob(buf);
            if (!bred_buffer_insert_char(buf, '\n', true))
                break;
        }
        if (li >= buf->line_count)
            break;
        size_t cur_len = buf->lines[li].len;
        if (cur_len < col) {
            bred_insert_spaces_at(buf, li, cur_len, col - cur_len);
        }
        const char* ins  = ed->rect_kill_lines[i] ? ed->rect_kill_lines[i] : "";
        size_t      ilen = strlen(ins);
        buf->cursor_line = li;
        buf->cursor_col  = col < buf->lines[li].len ? col : buf->lines[li].len;
        if (ilen > 0) {
            bred_buffer_insert_text(buf, ins, ilen, true);
        }
    }
    bred_buffer_undo_end_group(buf);

    ap->mark_active     = false;
    ap->mark_from_shift = false;
    bred_editor_sync_pane_from_buf(ed);
    bred_clamp_other_panes(ed, ap->buffer_idx);

    snprintf(ed->echo, sizeof(ed->echo), "Yanked rectangle (%zu line(s))", ed->rect_kill_count);
    return true;
}

bool bred_rect_string_prompt(BredEditor* ed) {
    size_t min_l = 0, max_l = 0, min_c = 0, max_c = 0;
    if (!bred_rect_bounds(ed, &min_l, &max_l, &min_c, &max_c))
        return false;
    ed->rect_min_line = min_l;
    ed->rect_max_line = max_l;
    ed->rect_min_col  = min_c;
    ed->rect_max_col  = max_c;
    bred_minibuffer_open(ed, BRED_MINI_STRING_RECTANGLE, "");
    return true;
}

bool bred_rect_string_apply(BredEditor* ed, const char* replacement) {
    if (!ed)
        return false;
    BredPane*   ap  = bred_editor_active_pane(ed);
    BredBuffer* buf = bred_editor_active_buffer(ed);
    if (!ap || !buf || buf->line_count == 0)
        return false;
    if (buf->read_only) {
        snprintf(ed->echo, sizeof(ed->echo), "Buffer is read-only");
        ed->bell_triggered = true;
        return false;
    }

    size_t min_l = ed->rect_min_line;
    size_t max_l = ed->rect_max_line;
    size_t min_c = ed->rect_min_col;
    size_t max_c = ed->rect_max_col;
    if (min_l >= buf->line_count)
        min_l = buf->line_count - 1u;
    if (max_l >= buf->line_count)
        max_l = buf->line_count - 1u;
    if (min_l > max_l) {
        size_t t = min_l;
        min_l    = max_l;
        max_l    = t;
    }
    if (min_c > max_c) {
        size_t t = min_c;
        min_c    = max_c;
        max_c    = t;
    }

    const char* rep     = replacement ? replacement : "";
    size_t      rep_len = strlen(rep);

    bred_buffer_undo_begin_group(buf);
    for (size_t li = min_l; li <= max_l; ++li) {
        size_t llen = buf->lines[li].len;
        if (llen < min_c) {
            if (rep_len > 0) {
                bred_insert_spaces_at(buf, li, llen, min_c - llen);
                buf->cursor_line = li;
                buf->cursor_col  = min_c < buf->lines[li].len ? min_c : buf->lines[li].len;
                bred_buffer_insert_text(buf, rep, rep_len, true);
            }
        } else {
            size_t del_end = max_c < llen ? max_c : llen;
            if (del_end > min_c) {
                bred_buffer_delete_range(buf, li, min_c, li, del_end, true);
            }
            if (rep_len > 0) {
                buf->cursor_line = li;
                buf->cursor_col  = min_c < buf->lines[li].len ? min_c : buf->lines[li].len;
                bred_buffer_insert_text(buf, rep, rep_len, true);
            }
        }
    }
    bred_buffer_undo_end_group(buf);

    ap->mark_active     = false;
    ap->mark_from_shift = false;
    buf->cursor_line    = max_l;
    size_t target_col   = min_c + rep_len;
    buf->cursor_col     = target_col < buf->lines[max_l].len ? target_col : buf->lines[max_l].len;
    buf->goal_col       = buf->cursor_col;
    bred_editor_sync_pane_from_buf(ed);
    bred_clamp_other_panes(ed, ap->buffer_idx);

    snprintf(ed->echo, sizeof(ed->echo), "Replaced rectangle on %zu line(s)", max_l - min_l + 1u);
    return true;
}

void bred_macro_free(struct BredEditor* ed) {
    if (!ed)
        return;
    free(ed->kmacro_rec);
    ed->kmacro_rec     = nullptr;
    ed->kmacro_rec_len = 0;
    ed->kmacro_rec_cap = 0;
    free(ed->kmacro_saved);
    ed->kmacro_saved     = nullptr;
    ed->kmacro_saved_len = 0;
    bred_macro_free_lines(ed->rect_kill_lines, ed->rect_kill_count);
    ed->rect_kill_lines = nullptr;
    ed->rect_kill_count = 0;
}
